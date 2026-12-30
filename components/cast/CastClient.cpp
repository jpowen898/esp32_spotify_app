/**
 * @file CastClient.cpp
 * @brief Cast v2 framing, heartbeats and receiver namespace requests
 */

#include "CastClient.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include "esp_log.h"

using json = nlohmann::json;

namespace
{
const char* TAG = "CastClient";

const char* NS_CONNECTION = "urn:x-cast:com.google.cast.tp.connection";
const char* NS_HEARTBEAT  = "urn:x-cast:com.google.cast.tp.heartbeat";
const char* NS_RECEIVER   = "urn:x-cast:com.google.cast.receiver";
const char* SENDER_ID     = "sender-0";
const char* RECEIVER_ID   = "receiver-0";

const size_t MAX_FRAME_BYTES  = 64 * 1024;
const int    PING_INTERVAL_MS = 5000;
const int    LINK_TIMEOUT_MS  = 20000; ///< Silence from the receiver that means the link is dead
const int    REPLY_TIMEOUT_MS = 3000;  ///< Longest a request may go unanswered

// CastMessage field numbers
const uint32_t FIELD_SOURCE      = 2;
const uint32_t FIELD_DESTINATION = 3;
const uint32_t FIELD_NAMESPACE   = 4;
const uint32_t FIELD_PAYLOAD     = 6;

int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void appendVarint(std::string& out, uint32_t value)
{
    while (value >= 0x80)
    {
        out += static_cast<char>(value | 0x80);
        value >>= 7;
    }
    out += static_cast<char>(value);
}

void appendString(std::string& out, uint32_t field, const std::string& value)
{
    appendVarint(out, (field << 3) | 2);
    appendVarint(out, value.size());
    out += value;
}

bool readVarint(const uint8_t*& p, const uint8_t* end, uint64_t& value)
{
    value = 0;
    for (int shift = 0; shift < 64 && p < end; shift += 7)
    {
        uint8_t byte = *p++;
        value |= static_cast<uint64_t>(byte & 0x7F) << shift;
        if (!(byte & 0x80))
            return true;
    }
    return false;
}

/// Pull the namespace and JSON payload out of a serialized CastMessage.
bool decodeMessage(const uint8_t* p, size_t len, std::string& ns, std::string& payload)
{
    const uint8_t* end = p + len;
    ns.clear();
    payload.clear();
    while (p < end)
    {
        uint64_t key;
        if (!readVarint(p, end, key))
            return false;
        switch (key & 0x7)
        {
            case 0: // varint
            {
                uint64_t ignored;
                if (!readVarint(p, end, ignored))
                    return false;
                break;
            }
            case 1: // 64-bit
                if (end - p < 8)
                    return false;
                p += 8;
                break;
            case 2: // length-delimited
            {
                uint64_t size;
                if (!readVarint(p, end, size) || size > static_cast<uint64_t>(end - p))
                    return false;
                if ((key >> 3) == FIELD_NAMESPACE)
                    ns.assign(reinterpret_cast<const char*>(p), size);
                else if ((key >> 3) == FIELD_PAYLOAD)
                    payload.assign(reinterpret_cast<const char*>(p), size);
                p += size;
                break;
            }
            case 5: // 32-bit
                if (end - p < 4)
                    return false;
                p += 4;
                break;
            default:
                return false;
        }
    }
    return true;
}

// Typed lookups that tolerate missing or mistyped fields (JSON exceptions are disabled).
std::string stringField(const json& obj, const char* key)
{
    auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

float numberField(const json& obj, const char* key, float fallback)
{
    auto it = obj.find(key);
    return (it != obj.end() && it->is_number()) ? it->get<float>() : fallback;
}

bool boolField(const json& obj, const char* key, bool fallback)
{
    auto it = obj.find(key);
    return (it != obj.end() && it->is_boolean()) ? it->get<bool>() : fallback;
}
} // namespace

bool CastClient::connect(const std::string& host, int timeout_ms)
{
    disconnect();
    if (!m_transport.open(host, PORT, timeout_ms))
    {
        ESP_LOGW(TAG, "Could not reach %s", host.c_str());
        return false;
    }
    m_lastRxMs = m_lastPingMs = nowMs();
    return send(NS_CONNECTION, R"({"type":"CONNECT"})");
}

void CastClient::disconnect()
{
    m_transport.close();
    m_rx.clear();
    m_hasStatus       = false;
    m_unansweredSince = 0;
}

bool CastClient::send(const char* ns, const std::string& payload)
{
    std::string frame(4, '\0'); // length prefix, filled in below
    frame += '\x08';            // protocol_version = CASTV2_1_0
    frame += '\0';
    appendString(frame, FIELD_SOURCE, SENDER_ID);
    appendString(frame, FIELD_DESTINATION, RECEIVER_ID);
    appendString(frame, FIELD_NAMESPACE, ns);
    frame += '\x28'; // payload_type = STRING
    frame += '\0';
    appendString(frame, FIELD_PAYLOAD, payload);

    const uint32_t len = frame.size() - 4;
    frame[0]           = static_cast<char>(len >> 24);
    frame[1]           = static_cast<char>(len >> 16);
    frame[2]           = static_cast<char>(len >> 8);
    frame[3]           = static_cast<char>(len);

    if (!m_transport.write(reinterpret_cast<const uint8_t*>(frame.data()), frame.size()))
    {
        ESP_LOGW(TAG, "Send failed, dropping the link");
        disconnect();
        return false;
    }
    return true;
}

/// Read one message. Returns 1 when ns and payload were filled, 0 on timeout, -1 on link loss.
int CastClient::receive(int timeout_ms, std::string& ns, std::string& payload)
{
    const int64_t deadline = nowMs() + timeout_ms;
    while (true)
    {
        if (m_rx.size() >= 4)
        {
            const uint8_t* head = reinterpret_cast<const uint8_t*>(m_rx.data());
            const size_t   len =
                (static_cast<size_t>(head[0]) << 24) | (head[1] << 16) | (head[2] << 8) | head[3];
            if (len > MAX_FRAME_BYTES)
            {
                ESP_LOGW(TAG, "Oversized frame (%u bytes), dropping the link", (unsigned) len);
                disconnect();
                return -1;
            }
            if (m_rx.size() >= 4 + len)
            {
                const bool ok = decodeMessage(head + 4, len, ns, payload);
                m_rx.erase(0, 4 + len);
                if (!ok)
                {
                    ESP_LOGW(TAG, "Malformed frame, dropping the link");
                    disconnect();
                    return -1;
                }
                return 1;
            }
        }

        if (!isConnected())
            return -1;
        uint8_t   buf[512];
        const int remaining = static_cast<int>(std::max<int64_t>(0, deadline - nowMs()));
        const int got       = m_transport.read(buf, sizeof(buf), remaining);
        if (got < 0)
        {
            ESP_LOGW(TAG, "Link closed by the receiver");
            disconnect();
            return -1;
        }
        if (got == 0)
            return 0;
        m_rx.append(reinterpret_cast<const char*>(buf), got);
    }
}

/**
 * Handle incoming messages until one answers request_id, the timeout expires or the link drops.
 * With request_id 0 this only drains what arrives within the timeout and reports link health.
 */
bool CastClient::pump(int timeout_ms, int request_id)
{
    const int64_t deadline = nowMs() + timeout_ms;
    std::string   ns;
    std::string   payload;
    while (true)
    {
        const int remaining = static_cast<int>(std::max<int64_t>(0, deadline - nowMs()));
        const int got       = receive(remaining, ns, payload);
        if (got < 0)
            return false;
        if (got == 0)
            return request_id == 0;

        m_lastRxMs     = nowMs();
        const json msg = json::parse(payload, nullptr, false);
        if (!msg.is_object())
            continue;
        const std::string type = stringField(msg, "type");

        if (ns == NS_HEARTBEAT)
        {
            if (type == "PING" && !send(NS_HEARTBEAT, R"({"type":"PONG"})"))
                return false;
            continue;
        }
        if (ns == NS_CONNECTION)
        {
            if (type == "CLOSE")
            {
                ESP_LOGW(TAG, "Receiver closed the connection");
                disconnect();
                return false;
            }
            continue;
        }
        if (ns != NS_RECEIVER)
            continue;

        if (type == "RECEIVER_STATUS")
            parseStatus(msg);

        auto id = msg.find("requestId");
        if (id == msg.end() || !id->is_number_integer() || id->get<int>() == 0)
            continue; // broadcast
        // Replies arrive in order, so anything older than the latest request restarts the clock.
        m_unansweredSince = (id->get<int>() == m_requestId) ? 0 : m_lastRxMs;
        if (request_id != 0 && id->get<int>() == request_id)
        {
            if (type == "RECEIVER_STATUS")
                return true;
            ESP_LOGW(TAG, "Request rejected: %s", payload.c_str());
            return false;
        }
    }
}

void CastClient::parseStatus(const json& msg)
{
    auto status = msg.find("status");
    if (status == msg.end() || !status->is_object())
        return;

    ReceiverStatus parsed;
    parsed.level         = m_status.level;
    parsed.muted         = m_status.muted;
    parsed.step_interval = m_status.step_interval;

    auto volume = status->find("volume");
    if (volume != status->end() && volume->is_object())
    {
        parsed.level         = numberField(*volume, "level", parsed.level);
        parsed.muted         = boolField(*volume, "muted", parsed.muted);
        parsed.step_interval = numberField(*volume, "stepInterval", parsed.step_interval);
    }
    parsed.standby = boolField(*status, "isStandBy", false);

    auto apps = status->find("applications");
    if (apps != status->end() && apps->is_array() && !apps->empty() && apps->front().is_object())
    {
        const json& app         = apps->front();
        parsed.app_id           = stringField(app, "appId");
        parsed.universal_app_id = stringField(app, "universalAppId");
        parsed.app_type         = stringField(app, "appType");
        parsed.app_name         = stringField(app, "displayName");
    }

    m_status    = parsed;
    m_hasStatus = true;
}

bool CastClient::sendRequest(json body, int& request_id)
{
    if (!isConnected())
        return false;
    request_id        = ++m_requestId;
    body["requestId"] = request_id;
    if (!send(NS_RECEIVER, body.dump()))
        return false;
    if (m_unansweredSince == 0)
        m_unansweredSince = nowMs();
    return true;
}

bool CastClient::request(json body, ReceiverStatus& status, int timeout_ms)
{
    int request_id;
    if (!sendRequest(std::move(body), request_id))
        return false;
    if (!pump(timeout_ms, request_id))
    {
        // A receiver that stays silent is of no use; start over with a fresh link next time.
        disconnect();
        return false;
    }
    status = m_status;
    return true;
}

bool CastClient::getStatus(ReceiverStatus& status, int timeout_ms)
{
    json body;
    body["type"] = "GET_STATUS";
    return request(std::move(body), status, timeout_ms);
}

bool CastClient::launch(const std::string& app_id, ReceiverStatus& status, int timeout_ms)
{
    json body;
    body["type"]  = "LAUNCH";
    body["appId"] = app_id;
    // Without this a TV starts the app's web receiver, which is not signed in to any account,
    // instead of the app that is installed on it.
    body["supportedAppTypes"] = json::array({"ANDROID_TV", "WEB"});
    return request(std::move(body), status, timeout_ms);
}

bool CastClient::sendVolume(float level)
{
    json body;
    body["type"]            = "SET_VOLUME";
    body["volume"]["level"] = std::round(std::clamp(level, 0.0f, 1.0f) * 1000.0) / 1000.0;
    int request_id;
    return sendRequest(std::move(body), request_id);
}

bool CastClient::sendStatusRequest()
{
    json body;
    body["type"] = "GET_STATUS";
    int request_id;
    return sendRequest(std::move(body), request_id);
}

bool CastClient::poll(int timeout_ms)
{
    if (!isConnected() || !pump(timeout_ms, 0))
        return false;

    const int64_t now = nowMs();
    if (now - m_lastRxMs > LINK_TIMEOUT_MS ||
        (m_unansweredSince != 0 && now - m_unansweredSince > REPLY_TIMEOUT_MS))
    {
        ESP_LOGW(TAG, "Receiver stopped responding, dropping the link");
        disconnect();
        return false;
    }
    if (now - m_lastPingMs >= PING_INTERVAL_MS)
    {
        m_lastPingMs = now;
        return send(NS_HEARTBEAT, R"({"type":"PING"})");
    }
    return true;
}
