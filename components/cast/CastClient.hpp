/**
 * @file CastClient.hpp
 * @brief Minimal Google Cast v2 sender for receiver-level control
 *
 * CastClient speaks the Cast v2 wire format (length-prefixed protobuf CastMessage frames that
 * carry JSON) over a CastTransport and covers the receiver namespace: status, volume and app
 * launch. Apart from logging it has no ESP-IDF dependencies, so the same code runs over esp-tls
 * on the knob (CastTlsTransport) and over OpenSSL in host_test.
 */

#ifndef __CASTCLIENT_HPP__
#define __CASTCLIENT_HPP__

#include <cstddef>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>

/**
 * @class CastTransport
 * @brief Encrypted byte stream to a Cast receiver
 */
class CastTransport
{
public:
    virtual ~CastTransport() = default;

    virtual bool open(const std::string& host, int port, int timeout_ms) = 0;
    virtual void close()                                                 = 0;
    virtual bool isOpen() const                                          = 0;

    /**
     * @brief Read up to len bytes, waiting at most timeout_ms for the first one
     * @return Bytes read, 0 on timeout, negative when the link is down
     */
    virtual int read(uint8_t* buf, size_t len, int timeout_ms) = 0;

    /**
     * @brief Write all len bytes
     * @return false when the link is down
     */
    virtual bool write(const uint8_t* buf, size_t len) = 0;
};

/**
 * @class CastClient
 * @brief One sender connection to the receiver ("receiver-0") of a Cast device
 *
 * Not thread safe: use each instance from a single task. Call poll() regularly while connected
 * so heartbeats are answered and status broadcasts are absorbed.
 */
class CastClient
{
public:
    static constexpr int PORT               = 8009;
    static constexpr int REQUEST_TIMEOUT_MS = 2000;
    static constexpr int LAUNCH_TIMEOUT_MS  = 15000;

    struct ReceiverStatus
    {
        float       level         = 0.0f;  ///< Volume level from 0.0 to 1.0
        bool        muted         = false; ///< Whether the receiver is muted
        float       step_interval = 0.0f;  ///< Volume step the receiver asks senders to use
        bool        standby       = false; ///< Whether the receiver reports being in standby
        std::string app_id;                ///< Id of the running app, empty when idle
        std::string universal_app_id;      ///< Cast id of a running native app, when it has one
        std::string app_type; ///< "WEB" for a web receiver, "ANDROID_TV" for an installed app
        std::string app_name; ///< Display name of the running app

        bool isRunning(const std::string& id) const
        {
            return !id.empty() && (app_id == id || universal_app_id == id);
        }
    };

    explicit CastClient(CastTransport& transport) : m_transport(transport) {}

    /**
     * @brief Open the link and the virtual connection to the receiver
     * @return true once the receiver can be sent requests
     */
    bool connect(const std::string& host, int timeout_ms);
    void disconnect();
    bool isConnected() const
    {
        return m_transport.isOpen();
    }

    /**
     * @brief Ask for the receiver status and wait for the reply
     * @return true if status was filled in from the reply
     */
    bool getStatus(ReceiverStatus& status, int timeout_ms = REQUEST_TIMEOUT_MS);

    /**
     * @brief Launch an app, preferring the one installed on the receiver over its web receiver,
     * and wait for the receiver to confirm
     * @return true if the receiver answered with its new status
     */
    bool launch(const std::string& app_id, ReceiverStatus& status,
                int timeout_ms = LAUNCH_TIMEOUT_MS);

    /**
     * @brief Send a volume level (0.0 to 1.0) without waiting for the reply
     * @return false when the link is down
     */
    bool sendVolume(float level);

    /**
     * @brief Ask for the receiver status without waiting; the reply updates status()
     * @return false when the link is down
     */
    bool sendStatusRequest();

    /**
     * @brief Service the link: answer heartbeats, absorb replies and broadcasts, ping when due
     * @param timeout_ms How long to wait for incoming messages (0 only drains what is there)
     * @return false once the link is down
     */
    bool poll(int timeout_ms = 0);

    /// Latest status reported by the receiver; valid once hasStatus() is true
    const ReceiverStatus& status() const
    {
        return m_status;
    }
    bool hasStatus() const
    {
        return m_hasStatus;
    }

private:
    bool send(const char* ns, const std::string& payload);
    bool sendRequest(nlohmann::json body, int& request_id);
    bool request(nlohmann::json body, ReceiverStatus& status, int timeout_ms);
    int  receive(int timeout_ms, std::string& ns, std::string& payload);
    bool pump(int timeout_ms, int request_id);
    void parseStatus(const nlohmann::json& msg);

    CastTransport& m_transport;
    std::string    m_rx;     ///< Bytes received but not yet framed
    ReceiverStatus m_status; ///< Latest status reported by the receiver
    bool           m_hasStatus       = false;
    int            m_requestId       = 0; ///< Id of the most recent request
    int64_t        m_lastRxMs        = 0; ///< When the receiver was last heard from
    int64_t        m_lastPingMs      = 0; ///< When the last heartbeat was sent
    int64_t        m_unansweredSince = 0; ///< When the oldest unanswered request was sent, or 0
};

#endif // __CASTCLIENT_HPP__
