#include "HttpClient.hpp"
#include <esp_timer.h>
#include <strings.h>
#include <wifi.h>

namespace
{
const int     TIMEOUT_MS        = 10000;
const int     REUSED_TIMEOUT_MS = 5000; ///< A kept connection that is this slow is likely dead
const int     TX_BUFFER_SIZE    = 1024; ///< Fits a request line and headers with a bearer token
const int64_t IDLE_REUSE_US     = 30 * 1000 * 1000; ///< Older idle connections are not trusted
const int64_t STALE_IDLE_US     = 3 * 1000 * 1000;  ///< Idle this long, a close is likely stale

/// Whether sending the request twice leaves the same result. A PUT sets absolute values, except
/// that resuming playback at a position would jump back by the time lost.
bool isIdempotent(esp_http_client_method_t method, const std::string& url)
{
    if (method == HTTP_METHOD_GET)
        return true;
    if (method != HTTP_METHOD_PUT)
        return false;
    const size_t query = url.find('?');
    const size_t len   = query == std::string::npos ? url.size() : query;
    return !(len >= 5 && url.compare(len - 5, 5, "/play") == 0);
}

/// "scheme://host[:port]" of a URL, which decides whether a kept connection can serve it.
std::string hostOf(const std::string& url)
{
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos)
        return url;
    const size_t end = url.find_first_of("/?#", scheme + 3);
    return url.substr(0, end);
}
} // namespace

HttpClient::HttpClient() {}

HttpClient::~HttpClient()
{
    disconnect();
}

void HttpClient::disconnect()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    disconnectLocked();
}

void HttpClient::disconnectLocked()
{
    if (m_client)
    {
        esp_http_client_cleanup(m_client); // also closes the connection
        m_client = nullptr;
    }
    m_host.clear();
}

std::string HttpClient::responseHeader(const char* name) const
{
    return strcasecmp(name, "Retry-After") == 0 ? m_retryAfter : std::string();
}

esp_err_t HttpClient::onEvent(esp_http_client_event_t* event)
{
    if (event->event_id == HTTP_EVENT_ON_HEADER && event->user_data && event->header_key &&
        event->header_value && strcasecmp(event->header_key, "Retry-After") == 0)
    {
        static_cast<HttpClient*>(event->user_data)->m_retryAfter = event->header_value;
    }
    return ESP_OK;
}

esp_http_client_handle_t HttpClient::clientFor(const std::string& url, bool withAuth, bool& reused)
{
    const std::string host = hostOf(url);
    const uint32_t    wifi = espwifi_change_count();
    if (m_client && (host != m_host || withAuth != m_clientHasAuth || wifi != m_wifiChange ||
                     esp_timer_get_time() - m_lastUsedUs > IDLE_REUSE_US))
    {
        disconnectLocked();
    }

    reused = m_client != nullptr;
    if (reused)
    {
        if (esp_http_client_set_url(m_client, url.c_str()) != ESP_OK)
        {
            disconnectLocked();
            return nullptr;
        }
        // Headers stay on the handle between requests; each request sets its own again.
        esp_http_client_delete_header(m_client, "Authorization");
        esp_http_client_delete_header(m_client, "Content-Type");
        return m_client;
    }

    esp_http_client_config_t config = {};
    config.url                      = url.c_str();
    config.timeout_ms               = TIMEOUT_MS;
    config.keep_alive_enable        = true; // notices a silently dead peer between requests too
    config.buffer_size_tx           = TX_BUFFER_SIZE;
    config.event_handler            = onEvent;
    config.user_data                = this;
    // Leaving the host name check on keeps the TLS server name (SNI) in the handshake, which
    // accounts.spotify.com needs to route the request.
    config.skip_cert_common_name_check = false;
    m_client                           = esp_http_client_init(&config);
    if (m_client)
    {
        m_host          = host;
        m_clientHasAuth = withAuth;
        m_wifiChange    = wifi;
    }
    return m_client;
}

const char* httpMethodToString(esp_http_client_method_t method)
{
    switch (method)
    {
        case HTTP_METHOD_GET:
            return "HTTP_GET";
        case HTTP_METHOD_POST:
            return "HTTP_POST";
        case HTTP_METHOD_PUT:
            return "HTTP_PUT";
        case HTTP_METHOD_PATCH:
            return "HTTP_PATCH";
        case HTTP_METHOD_DELETE:
            return "HTTP_DELETE";
        case HTTP_METHOD_HEAD:
            return "HTTP_HEAD";
        case HTTP_METHOD_NOTIFY:
            return "HTTP_NOTIFY";
        case HTTP_METHOD_SUBSCRIBE:
            return "HTTP_SUBSCRIBE";
        case HTTP_METHOD_UNSUBSCRIBE:
            return "HTTP_UNSUBSCRIBE";
        case HTTP_METHOD_OPTIONS:
            return "HTTP_OPTIONS";
        case HTTP_METHOD_COPY:
            return "HTTP_COPY";
        case HTTP_METHOD_MOVE:
            return "HTTP_MOVE";
        case HTTP_METHOD_LOCK:
            return "HTTP_LOCK";
        case HTTP_METHOD_UNLOCK:
            return "HTTP_UNLOCK";
        case HTTP_METHOD_PROPFIND:
            return "HTTP_PROPFIND";
        case HTTP_METHOD_PROPPATCH:
            return "HTTP_PROPPATCH";
        case HTTP_METHOD_MKCOL:
            return "HTTP_MKCOL";
        case HTTP_METHOD_REPORT:
            return "HTTP_REPORT";
        case HTTP_METHOD_MAX:
            return "HTTP_MAX";
        default:
            return "HTTP_UNKNOWN";
    }
}
bool HttpClient::isJson(const std::string& str)
{
    static const char* WHITESPACE = " \t\r\n";
    const size_t       first      = str.find_first_not_of(WHITESPACE);
    if (first == std::string::npos)
    {
        return false;
    }
    const size_t last = str.find_last_not_of(WHITESPACE);
    return (str[first] == '{' && str[last] == '}') || (str[first] == '[' && str[last] == ']');
}

// Perform GET request and return parsed JSON
std::unique_ptr<json> HttpClient::get(const std::string& url, const std::string& header_key,
                                      const std::string& header_value)
{
    return performRequest(HTTP_METHOD_GET, url, header_key, header_value, "", "", "", false);
}

std::unique_ptr<json> HttpClient::post(const std::string& url, const std::string& header_key,
                                       const std::string& header_value, std::string body,
                                       const std::string& user, const std::string& password,
                                       bool ignore_response)
{
    return performRequest(HTTP_METHOD_POST, url, header_key, header_value, body, user, password,
                          ignore_response);
}

std::unique_ptr<json> HttpClient::put(const std::string& url, const std::string& header_key,
                                      const std::string& header_value, std::string body,
                                      bool ignore_response)
{
    return performRequest(HTTP_METHOD_PUT, url, header_key, header_value, body, "", "",
                          ignore_response);
}

std::unique_ptr<json> HttpClient::performRequest(esp_http_client_method_t method,
                                                 const std::string&       url,
                                                 const std::string&       header_key,
                                                 const std::string&       header_value,
                                                 const std::string& body, const std::string& user,
                                                 const std::string& password, bool ignore_response)
{
    std::unique_ptr<std::string> output_buffer = performRequestRaw(
        method, url, header_key, header_value, body, user, password, ignore_response);

    if (!output_buffer)
    {
        return nullptr;
    }

    if (!isJson(*output_buffer))
    {
        if (ignore_response)
        {
            return nullptr;
        }
        ESP_LOGE(TAG, "Response is not valid JSON: %s", output_buffer->c_str());
        return nullptr;
    }

    // parse the json response.
    nlohmann::json parsed_json = nlohmann::json::parse(*output_buffer, nullptr, false);

    if (parsed_json.is_discarded())
    {
        ESP_LOGE(TAG, "Failed to parse JSON: %s", output_buffer->c_str());
        return nullptr;
    }

    return std::make_unique<json>(std::move(parsed_json));
}

std::unique_ptr<std::string>
HttpClient::performRequestRaw(esp_http_client_method_t method, const std::string& url,
                              const std::string& header_key, const std::string& header_value,
                              const std::string& body, const std::string& user,
                              const std::string& password, bool ignore_response)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lastStatusCode = 0;
    m_retryAfter.clear();
    if (method != HTTP_METHOD_POST && method != HTTP_METHOD_PUT && method != HTTP_METHOD_GET)
    {
        ESP_LOGE(TAG, "Unsupported HTTP method");
        return nullptr;
    }

    const int64_t            startUs        = esp_timer_get_time();
    esp_http_client_handle_t client         = nullptr;
    bool                     reused         = false;
    int                      content_length = -1;
    // A kept connection the server has closed fails on first use; one retry opens a fresh one.
    for (int attempt = 0; attempt < 2; attempt++)
    {
        client = clientFor(url, !user.empty(), reused);
        if (!client)
        {
            ESP_LOGE(TAG, "Failed to create HTTP client");
            return nullptr;
        }
        esp_http_client_set_method(client, method);
        esp_http_client_set_timeout_ms(client, reused ? REUSED_TIMEOUT_MS : TIMEOUT_MS);

        if (!header_key.empty() && !header_value.empty())
        {
            esp_http_client_set_header(client, header_key.c_str(), header_value.c_str());
        }
        else
        {
            esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
        }

        if (!user.empty())
        {
            esp_http_client_set_username(client, user.c_str());
            esp_http_client_set_authtype(client, HTTP_AUTH_TYPE_BASIC);
            if (!password.empty())
            {
                esp_http_client_set_password(client, password.c_str());
            }
        }

        // A request that did not go out whole is safe to retry. Once it did, Spotify may have
        // acted on it: an idempotent request is retried anyway, any other only when the kept
        // connection had sat idle before it closed, which points to a stale connection rather
        // than a lost answer.
        const bool wasIdle   = reused && esp_timer_get_time() - m_lastUsedUs > STALE_IDLE_US;
        bool       retryable = true;
        esp_err_t  err       = esp_http_client_open(client, body.length());
        if (err == ESP_OK && !body.empty() &&
            esp_http_client_write(client, body.c_str(), body.length()) !=
                static_cast<int>(body.length()))
        {
            err = ESP_FAIL; // a write timeout returns 0 or a short count
        }
        if (err == ESP_OK)
        {
            content_length = esp_http_client_fetch_headers(client);
            if (content_length < 0)
            {
                err       = content_length == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_FAIL;
                retryable = isIdempotent(method, url) || (err != ESP_ERR_TIMEOUT && wasIdle);
            }
        }
        if (err == ESP_OK)
        {
            break;
        }

        disconnectLocked();
        if (!reused || attempt > 0 || !retryable)
        {
            ESP_LOGE(TAG, "HTTP %s request failed: %s", httpMethodToString(method),
                     esp_err_to_name(err));
            return nullptr;
        }
        ESP_LOGI(TAG, "Kept connection was closed; reconnecting");
    }
    m_lastStatusCode = esp_http_client_get_status_code(client);

    // Read the whole body, even an unwanted one, so the connection is ready for the next request.
    std::unique_ptr<std::string> output_buffer = std::make_unique<std::string>();
    bool                         read_ok       = true;
    if (content_length > 0)
    {
        // A stalled body comes back short rather than as an error.
        output_buffer->resize(content_length);
        int data_read =
            esp_http_client_read_response(client, output_buffer->data(), output_buffer->size());
        read_ok = data_read == content_length;
    }
    else if (esp_http_client_is_chunked_response(client))
    {
        char chunk[512];
        int  data_read;
        while ((data_read = esp_http_client_read(client, chunk, sizeof(chunk))) > 0)
        {
            output_buffer->append(chunk, data_read);
        }
        read_ok = data_read == 0;
    }
    if (read_ok && !esp_http_client_is_complete_data_received(client))
    {
        read_ok = false;
    }

    ESP_LOGI(TAG, "HTTP %s Status = %d, content_length = %" PRId64 ", %s connection, %lld ms",
             httpMethodToString(method), m_lastStatusCode,
             esp_http_client_get_content_length(client), reused ? "kept" : "new",
             (esp_timer_get_time() - startUs) / 1000);
    if (m_lastStatusCode == 429)
    {
        ESP_LOGW(TAG, "Rate limited by %s; Retry-After: %s", m_host.c_str(), m_retryAfter.c_str());
    }

    if (!read_ok || !esp_http_client_is_persistent_connection(client))
    {
        disconnectLocked();
    }
    else
    {
        m_lastUsedUs = esp_timer_get_time();
    }
    if (!read_ok)
    {
        ESP_LOGE(TAG, "Failed to read response");
        return nullptr;
    }

    if (output_buffer->empty())
    {
        if (!ignore_response && m_lastStatusCode != 204)
            ESP_LOGW(TAG, "No response body received");
        return nullptr;
    }

    return output_buffer;
}
