/**
 * @file SpotifyClient.hpp
 * @brief Low-level HTTP client for Spotify Web API communication
 * @author Parker Owen
 * @date 2025
 *
 * This file contains the SpotifyClient class which handles direct HTTP
 * communication with the Spotify Web API, including authentication,
 * token management, and API request execution. It also owns the linked
 * Spotify accounts: each one is a slot of NVS params, and one slot is active.
 */

#ifndef __SPOTIFYCLIENT_HPP__
#define __SPOTIFYCLIENT_HPP__

#include <HttpClient.hpp>
#include <Param.h>
#include <array>
#include <mutex>
#include <vector>
#include <string>

/**
 * @class SpotifyClient
 * @brief Low-level HTTP client for Spotify Web API communication
 *
 * This singleton class provides direct HTTP access to the Spotify Web API.
 * It handles OAuth2 token refresh, API authentication, and raw HTTP requests
 * (GET, POST, PUT) to Spotify endpoints. This class is typically used by
 * higher-level wrapper classes like the Spotify class.
 */
class SpotifyClient
{
private:
    /**
     * @brief Private constructor for singleton pattern
     */
    SpotifyClient() {}

    /**
     * @brief Private destructor for singleton pattern
     */
    ~SpotifyClient() {}

public:
    /**
     * @brief Get the singleton instance of the SpotifyClient class
     * @return Reference to the singleton SpotifyClient instance
     */
    static SpotifyClient& getInstance()
    {
        static SpotifyClient instance;
        return instance;
    }

    static constexpr int MAX_USERS    = 4;  ///< Account slots: user1 .. user4
    static constexpr int LINK_FAILED  = -1; ///< Spotify did not accept the authorization code
    static constexpr int LINK_NO_ROOM = -2; ///< Every account slot is in use
    static constexpr int LINK_NOT_ALLOWED =
        -3; ///< The account is not on the Spotify app's user list
    static constexpr int MAX_NAME_BYTES = 60;

    /// A linked Spotify account as it is shown to the user
    struct Account
    {
        int         slot;
        std::string name;
        bool        active;
    };

    /**
     * @brief Refresh the Spotify API access token using the stored refresh token
     * @return true if token refresh was successful, false otherwise
     */
    bool refreshToken();

    /**
     * @brief List the linked accounts in slot order. Safe to call from any task.
     */
    std::vector<Account> accounts();

    /**
     * @brief Whether there is an active account to make API requests for
     */
    bool hasActiveUser();

    /**
     * @brief Make the account in a slot the one that API requests are made for
     * @return false if that slot holds no account
     */
    bool selectUser(int slot);

    /**
     * @brief Forget the account in a slot. Another account takes over if it was the active one.
     * @return true if the active account changed
     */
    bool removeUser(int slot);

    /**
     * @brief Store the name and ID of the active account where they are not known yet
     */
    void describeActiveUser(const std::string& name, const std::string& id);

    /**
     * @brief Build the Spotify consent page address that starts linking an account
     * @param state Opaque value Spotify hands back with the authorization code
     * @return The address, or an empty string if client_id or auth_redirect is not set
     */
    std::string authorizeUrl(const std::string& state);

    /**
     * @brief Trade an authorization code for tokens and store the account they belong to.
     * An account that is already linked keeps its slot.
     * @return The account's slot, or LINK_FAILED, LINK_NO_ROOM or LINK_NOT_ALLOWED
     */
    int linkUser(const std::string& code);

    /**
     * @brief Perform a GET request to a Spotify API endpoint
     * @param api_path The API endpoint path (relative to base URL)
     * @return JSON response from the API
     */
    std::unique_ptr<json> get(const std::string& api_path);

    /**
     * @brief Perform a POST request to a Spotify API endpoint
     * @param api_path The API endpoint path (relative to base URL)
     * @param body Request body content (optional)
     * @param ignore_response If true, don't parse response as JSON (optional, default: false)
     * @return JSON response from the API (empty if ignore_response is true)
     */
    std::unique_ptr<json> post(const std::string& api_path, std::string body = "",
                               bool ignore_response = false);

    /**
     * @brief Perform a PUT request to a Spotify API endpoint
     * @param api_path The API endpoint path (relative to base URL)
     * @param body Request body content (optional)
     * @param ignore_response If true, don't parse response as JSON (optional, default: false)
     * @return JSON response from the API (empty if ignore_response is true)
     */
    std::unique_ptr<json> put(const std::string& api_path, std::string body = "",
                              bool ignore_response = false);

    /**
     * @brief Set the logging level for SpotifyClient operations
     * @param level ESP-IDF log level to set for this component and HTTP client
     */
    void setLogLevel(esp_log_level_t level)
    {
        esp_log_level_set(TAG, level);
        httpClient.setLogLevel(level);
    }

    HttpClient& getHttpClient()
    {
        return httpClient;
    }

    /**
     * @brief Get the HTTP status code of the most recent API request
     * @return HTTP status code, or 0 if the request got no response
     */
    int lastStatusCode() const
    {
        return httpClient.lastStatusCode();
    }

private:
    const char*       TAG      = "SpotifyClient";               ///< Log tag for ESP-IDF logging
    const std::string BASE_URL = "https://api.spotify.com/v1/"; ///< Base URL for Spotify Web API
    const std::string AUTH_URL =
        "https://accounts.spotify.com/api/token"; ///< URL for token authentication
    const std::string AUTHORIZE_URL = "https://accounts.spotify.com/authorize"; ///< Consent page
    ///< What a linked account lets the knob do
    const std::string SCOPES =
        "user-read-playback-state user-modify-playback-state user-read-currently-playing "
        "user-library-read user-read-recently-played playlist-read-private "
        "playlist-read-collaborative";

    HttpClient httpClient; ///< HTTP client instance for making requests

    /**
     * @brief Get the Spotify application client ID
     * @return Spotify client ID string
     */
    const std::string getClientId()
    {
        return client_id.get();
    }

    /**
     * @brief Get the Spotify application client secret
     * @return Spotify client secret string
     */
    const std::string getClientSecret()
    {
        return client_secret.get();
    }

    /**
     * @brief Get the current access token of the active account
     * @return Current access token string
     */
    std::string getToken();

    /// One account slot. Its params are named after the prefix: user1_name, user1_token, ...
    struct User
    {
        explicit User(const std::string& prefix)
            : name((prefix + "_name").c_str(), ""), id((prefix + "_id").c_str(), ""),
              access_token((prefix + "_token").c_str(), params::password("")),
              refresh_token((prefix + "_refresh").c_str(), params::password(""))
        {
        }
        bool isLinked()
        {
            return !refresh_token.get().empty();
        }
        params::Param<std::string>      name;          ///< Name shown on the Accounts screen
        params::Param<std::string>      id;            ///< Spotify user ID
        params::Param<params::password> access_token;  ///< Short-lived API token
        params::Param<params::password> refresh_token; ///< Long-lived token; empty if unused
    };

    /// Slot of the active account. Call with m_usersMutex held.
    int activeSlot();

    ///< Stored Spotify application client ID
    params::Param<std::string> client_id = {"client_id", ""};
    ///< Stored Spotify application client secret key
    params::Param<params::password> client_secret = {"client_secret", params::password("")};
    ///< Address registered with Spotify that it sends the phone to after the consent page
    params::Param<std::string> auth_redirect = {"auth_redirect", ""};

    std::mutex                  m_usersMutex; ///< Guards m_users and active_user
    std::array<User, MAX_USERS> m_users{User("user1"), User("user2"), User("user3"), User("user4")};
    params::Param<int>          active_user = {"active_user", 0};
};

#endif // __SPOTIFYCLIENT_HPP__