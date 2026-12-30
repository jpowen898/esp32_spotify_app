/**
 * @file SpotifyLinkServer.hpp
 * @brief Web server a phone visits to link a Spotify account to the knob
 *
 * The Accounts screen shows the server's address as a QR code. "/" sends the phone on to Spotify's
 * consent page, and "/callback" is where the phone comes back with the authorization code. The
 * Spotify task starts the server when linking begins and stops it when linking ends.
 */

#ifndef __SPOTIFYLINKSERVER_HPP__
#define __SPOTIFYLINKSERVER_HPP__

#include <esp_http_server.h>
#include <string>

class SpotifyLinkServer
{
public:
    /// Receives the authorization code, or the error Spotify reported. Runs in the server task.
    using ResultHandler = void (*)(void* context, const std::string& code,
                                   const std::string& error);

    /**
     * @brief Start serving
     * @param authorize_url Spotify consent page that "/" redirects to
     * @param state Value "/callback" must be called with; anything else is turned away
     * @return true if the server is listening
     */
    bool start(const std::string& authorize_url, const std::string& state, ResultHandler handler,
               void* context);

    void stop();

    bool isRunning() const
    {
        return m_server != nullptr;
    }

private:
    static esp_err_t handleRoot(httpd_req_t* req);
    static esp_err_t handleCallback(httpd_req_t* req);

    const char*    TAG      = "SpotifyLink";
    httpd_handle_t m_server = nullptr;
    std::string    m_authorizeUrl;
    std::string    m_state;
    ResultHandler  m_handler = nullptr;
    void*          m_context = nullptr;
};

#endif // __SPOTIFYLINKSERVER_HPP__
