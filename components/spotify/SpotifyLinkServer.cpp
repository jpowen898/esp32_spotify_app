/**
 * @file SpotifyLinkServer.cpp
 * @brief Web server a phone visits to link a Spotify account to the knob
 */

#include <SpotifyLinkServer.hpp>
#include <esp_log.h>
#include <cctype>
#include <cstdlib>

namespace
{
const char* PAGE_FORMAT =
    "<!doctype html><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<title>Spotify Knob</title>"
    "<body style=\"font-family:sans-serif;background:#121212;color:#eee;text-align:center;"
    "padding:3em 1em\"><h2>%s</h2><p>%s</p>";

esp_err_t sendPage(httpd_req_t* req, const char* status, const char* title, const char* text)
{
    char page[512];
    snprintf(page, sizeof(page), PAGE_FORMAT, title, text);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, page);
}

std::string urlDecode(const std::string& text)
{
    std::string decoded;
    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] == '%' && i + 2 < text.size() && isxdigit((unsigned char) text[i + 1]) &&
            isxdigit((unsigned char) text[i + 2]))
        {
            decoded += static_cast<char>(strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        }
        else
        {
            decoded += text[i] == '+' ? ' ' : text[i];
        }
    }
    return decoded;
}

std::string queryValue(const std::string& query, const char* key)
{
    std::string value(query.size() + 1, '\0');
    if (httpd_query_key_value(query.c_str(), key, value.data(), value.size()) != ESP_OK)
    {
        return "";
    }
    value.resize(strlen(value.c_str()));
    return urlDecode(value);
}
} // namespace

bool SpotifyLinkServer::start(const std::string& authorize_url, const std::string& state,
                              ResultHandler handler, void* context)
{
    stop();
    m_authorizeUrl = authorize_url;
    m_state        = state;
    m_handler      = handler;
    m_context      = context;

    httpd_config_t config   = HTTPD_DEFAULT_CONFIG();
    config.stack_size       = 6 * 1024;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    if (httpd_start(&m_server, &config) != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not start the web server");
        m_server = nullptr;
        return false;
    }

    httpd_uri_t root     = {};
    root.uri             = "/";
    root.method          = HTTP_GET;
    root.handler         = handleRoot;
    root.user_ctx        = this;
    httpd_uri_t callback = root;
    callback.uri         = "/callback";
    callback.handler     = handleCallback;
    httpd_register_uri_handler(m_server, &root);
    httpd_register_uri_handler(m_server, &callback);
    return true;
}

void SpotifyLinkServer::stop()
{
    if (m_server != nullptr)
    {
        httpd_stop(m_server);
        m_server = nullptr;
    }
}

esp_err_t SpotifyLinkServer::handleRoot(httpd_req_t* req)
{
    auto* self = static_cast<SpotifyLinkServer*>(req->user_ctx);
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", self->m_authorizeUrl.c_str());
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, NULL, 0);
}

esp_err_t SpotifyLinkServer::handleCallback(httpd_req_t* req)
{
    auto*       self = static_cast<SpotifyLinkServer*>(req->user_ctx);
    std::string query(httpd_req_get_url_query_len(req) + 1, '\0');
    if (httpd_req_get_url_query_str(req, query.data(), query.size()) != ESP_OK)
    {
        query.clear();
    }
    query.resize(strlen(query.c_str()));

    if (queryValue(query, "state") != self->m_state)
    {
        return sendPage(req, "400 Bad Request", "This link has expired",
                        "Open Accounts on the knob and scan the code again.");
    }

    const std::string code  = queryValue(query, "code");
    const std::string error = code.empty() ? "no authorization code" : "";
    self->m_handler(self->m_context, code, error);
    if (!error.empty())
    {
        return sendPage(req, "200 OK", "Not linked", "Spotify did not share the account.");
    }
    return sendPage(req, "200 OK", "Almost done", "Check the knob: it is linking the account.");
}
