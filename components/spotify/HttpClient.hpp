/**
 * @file HttpClient.hpp
 * @brief HTTP client wrapper for ESP32 applications
 * @author Parker Owen
 * @date 2025
 *
 * This file contains the HttpClient class which provides a simplified interface
 * for making HTTP requests (GET, POST, PUT) on ESP32 devices. It handles JSON
 * parsing and provides basic authentication support using the ESP-IDF HTTP client.
 * Each instance keeps one connection open between requests to the same host, so a run of
 * Web API calls pays for one TLS handshake. Requests are serialised, but lastStatusCode() and
 * responseHeader() describe the latest request from any caller, so one task should own each
 * instance.
 */

#ifndef ___HTTPCLIENT_HPP__
#define ___HTTPCLIENT_HPP__

#include <string>
#include <esp_http_client.h>
#include "esp_log.h"
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

/**
 * @class HttpClient
 * @brief HTTP client wrapper for ESP32 applications
 *
 * This class provides a simplified interface for making HTTP requests using
 * the ESP-IDF HTTP client. It automatically handles JSON parsing of responses
 * and supports basic authentication. The class is designed to work with
 * REST APIs and provides methods for GET, POST, and PUT requests.
 */
class HttpClient
{
public:
    /**
     * @brief Constructor for HttpClient
     */
    HttpClient();
    ~HttpClient();
    HttpClient(const HttpClient&)            = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    /// Close the kept connection; the next request opens a new one.
    void disconnect();

    /**
     * @brief Value of a header in the most recent response, or empty if it had none
     * @param name Header name, case ignored; only Retry-After is kept
     */
    std::string responseHeader(const char* name) const;

    /**
     * @brief Perform a GET request and return parsed JSON response
     * @param url The complete URL to send the GET request to
     * @param header_key Optional custom header key (default: empty)
     * @param header_value Optional custom header value (default: empty)
     * @return JSON object containing the parsed response, or empty JSON on error
     */
    std::unique_ptr<json> get(const std::string& url, const std::string& header_key = "",
                              const std::string& header_value = "");

    /**
     * @brief Perform a POST request and return parsed JSON response
     * @param url The complete URL to send the POST request to
     * @param header_key Optional custom header key (default: empty)
     * @param header_value Optional custom header value (default: empty)
     * @param body Request body content (default: empty)
     * @param user Username for basic authentication (default: empty)
     * @param password Password for basic authentication (default: empty)
     * @param ignore_response If true, don't parse response as JSON (default: false)
     * @return JSON object containing the parsed response, or empty JSON if ignore_response is true or on error
     */
    std::unique_ptr<json> post(const std::string& url, const std::string& header_key = "",
                               const std::string& header_value = "", std::string body = "",
                               const std::string& user = "", const std::string& password = "",
                               bool ignore_response = false);

    /**
     * @brief Perform a PUT request and return parsed JSON response
     * @param url The complete URL to send the PUT request to
     * @param header_key Optional custom header key (default: empty)
     * @param header_value Optional custom header value (default: empty)
     * @param body Request body content (default: empty)
     * @param ignore_response If true, don't parse response as JSON (default: false)
     * @return JSON object containing the parsed response, or empty JSON if ignore_response is true or on error
     */
    std::unique_ptr<json> put(const std::string& url, const std::string& header_key = "",
                              const std::string& header_value = "", std::string body = "",
                              bool ignore_response = false);

    /**
     * @brief Set the logging level for HttpClient operations
     * @param level ESP-IDF log level to set for this component
     */
    void setLogLevel(esp_log_level_t level)
    {
        esp_log_level_set(TAG, level);
        esp_log_level_set("http", level);
    }

    /**
     * @brief Get the HTTP status code of the most recent request
     * @return HTTP status code, or 0 if the request got no response
     */
    int lastStatusCode() const
    {
        return m_lastStatusCode;
    }

    /**
     * @brief Perform an HTTP request with specified method and return parsed JSON response
     * @param method HTTP method to use (GET, POST, PUT)
     * @param url The complete URL to send the request to
     * @param header_key Optional custom header key
     * @param header_value Optional custom header value
     * @param body Request body content
     * @param user Username for basic authentication
     * @param password Password for basic authentication
     * @param ignore_response If true, don't parse response as JSON
     * @return JSON object containing the parsed response, or empty JSON if ignore_response is true
     */
    std::unique_ptr<json> performRequest(esp_http_client_method_t method, const std::string& url,
                                         const std::string& header_key   = "",
                                         const std::string& header_value = "",
                                         const std::string& body = "", const std::string& user = "",
                                         const std::string& password        = "",
                                         bool               ignore_response = false);

    /**
     * @brief Perform an HTTP request with specified method and return raw response as string
     * @param method HTTP method to use (GET, POST, PUT)
     * @param url The complete URL to send the request to
     * @param header_key Optional custom header key
     * @param header_value Optional custom header value
     * @param body Request body content
     * @param user Username for basic authentication
     * @param password Password for basic authentication
     * @param ignore_response If true, don't read response body
     * @return String containing the raw response body, or nullptr on error
     */
    std::unique_ptr<std::string>
    performRequestRaw(esp_http_client_method_t method, const std::string& url,
                      const std::string& header_key = "", const std::string& header_value = "",
                      const std::string& body = "", const std::string& user = "",
                      const std::string& password = "", bool ignore_response = false);

private:
    const char* TAG              = "HttpClient"; ///< Log tag for ESP-IDF logging
    int         m_lastStatusCode = 0;            ///< HTTP status code of the most recent request
    std::string m_retryAfter;                    ///< Retry-After of the most recent response

    std::mutex               m_mutex;            ///< One request at a time on m_client
    esp_http_client_handle_t m_client = nullptr; ///< Kept connection, or null when there is none
    std::string              m_host;             ///< scheme://host[:port] m_client talks to
    bool                     m_clientHasAuth = false; ///< m_client carries basic auth credentials
    uint32_t                 m_wifiChange    = 0;     ///< Wi-Fi change count when m_client opened
    int64_t                  m_lastUsedUs    = 0;     ///< When m_client last finished a request

    /**
     * @brief Get a client for the URL: the kept one when it goes to the same host and is still
     * fresh, else a new one in its place.
     * @param reused Set to true when the kept client is used, so a failure may be a stale socket
     */
    esp_http_client_handle_t clientFor(const std::string& url, bool withAuth, bool& reused);

    static esp_err_t onEvent(esp_http_client_event_t* event);
    void             disconnectLocked();

    /**
     * @brief Check if a string contains valid JSON format
     * @param str String to check for JSON format
     * @return true if string appears to be valid JSON (starts with { or [ and ends with } or ]), false otherwise
     */
    bool isJson(const std::string& str);
};

#endif // ___HTTPCLIENT_HPP__