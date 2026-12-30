#include <SpotifyClient.hpp>

namespace
{
/// Read a string member of a JSON object; anything else gives an empty string.
std::string stringField(const json& object, const char* key)
{
    auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

/// Percent-encode a value for use in a query string or a form body.
std::string urlEncode(const std::string& text)
{
    static const char* HEX = "0123456789ABCDEF";
    std::string        encoded;
    for (const unsigned char c : text)
    {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            encoded += static_cast<char>(c);
        }
        else
        {
            encoded += '%';
            encoded += HEX[c >> 4];
            encoded += HEX[c & 0x0F];
        }
    }
    return encoded;
}

/// Shorten a name to what a string param can hold, without splitting a UTF-8 character.
std::string fitName(std::string name)
{
    size_t length = std::min<size_t>(name.size(), SpotifyClient::MAX_NAME_BYTES);
    while (length < name.size() && length > 0 && (name[length] & 0xC0) == 0x80)
    {
        length--;
    }
    name.resize(length);
    return name;
}
} // namespace

int SpotifyClient::activeSlot()
{
    const int slot = active_user.get();
    return slot >= 0 && slot < MAX_USERS ? slot : 0;
}

std::string SpotifyClient::getToken()
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    return m_users[activeSlot()].access_token.get();
}

std::vector<SpotifyClient::Account> SpotifyClient::accounts()
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    std::vector<Account>        list;
    for (int slot = 0; slot < MAX_USERS; slot++)
    {
        if (!m_users[slot].isLinked())
        {
            continue;
        }
        const std::string& name = m_users[slot].name.get();
        list.push_back({slot, name.empty() ? "Account " + std::to_string(slot + 1) : name,
                        slot == activeSlot()});
    }
    return list;
}

bool SpotifyClient::hasActiveUser()
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    return m_users[activeSlot()].isLinked();
}

bool SpotifyClient::selectUser(int slot)
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    if (slot < 0 || slot >= MAX_USERS || !m_users[slot].isLinked())
    {
        return false;
    }
    if (slot != active_user.get())
    {
        active_user.set(slot);
    }
    return true;
}

bool SpotifyClient::removeUser(int slot)
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    if (slot < 0 || slot >= MAX_USERS)
    {
        return false;
    }
    const bool wasActive = slot == activeSlot();
    User&      user      = m_users[slot];
    user.name.set("");
    user.id.set("");
    user.access_token.set(params::password(""));
    user.refresh_token.set(params::password(""));
    if (!wasActive)
    {
        return false;
    }

    int next = 0;
    while (next < MAX_USERS - 1 && !m_users[next].isLinked())
    {
        next++;
    }
    active_user.set(m_users[next].isLinked() ? next : 0);
    return true;
}

void SpotifyClient::describeActiveUser(const std::string& name, const std::string& id)
{
    std::lock_guard<std::mutex> lock(m_usersMutex);
    User&                       user = m_users[activeSlot()];
    if (!user.isLinked())
    {
        return;
    }
    if (user.name.get().empty() && !name.empty())
    {
        user.name.set(fitName(name));
    }
    if (user.id.get().empty() && !id.empty())
    {
        user.id.set(id);
    }
}

std::string SpotifyClient::authorizeUrl(const std::string& state)
{
    if (client_id.get().empty() || auth_redirect.get().empty())
    {
        return "";
    }
    return AUTHORIZE_URL +
           "?response_type=code&show_dialog=true&client_id=" + urlEncode(client_id.get()) +
           "&scope=" + urlEncode(SCOPES) + "&redirect_uri=" + urlEncode(auth_redirect.get()) +
           "&state=" + urlEncode(state);
}

int SpotifyClient::linkUser(const std::string& code)
{
    auto tokens = httpClient.post(AUTH_URL, "Content-Type", "application/x-www-form-urlencoded",
                                  "grant_type=authorization_code&code=" + urlEncode(code) +
                                      "&redirect_uri=" + urlEncode(auth_redirect.get()),
                                  getClientId(), getClientSecret());
    const std::string access  = tokens ? stringField(*tokens, "access_token") : "";
    const std::string refresh = tokens ? stringField(*tokens, "refresh_token") : "";
    if (access.empty() || refresh.empty())
    {
        ESP_LOGE(TAG, "Spotify did not accept the authorization code");
        return LINK_FAILED;
    }

    auto              me = httpClient.get(BASE_URL + "me", "Authorization", "Bearer " + access);
    const std::string id = me ? stringField(*me, "id") : "";
    if (id.empty())
    {
        ESP_LOGE(TAG, "Could not read the profile of the new account");
        return LINK_FAILED;
    }
    const std::string displayName = stringField(*me, "display_name");

    std::lock_guard<std::mutex> lock(m_usersMutex);
    int                         slot = -1;
    for (int i = 0; i < MAX_USERS && slot < 0; i++)
    {
        if (m_users[i].isLinked() && m_users[i].id.get() == id)
        {
            slot = i;
        }
    }
    for (int i = 0; i < MAX_USERS && slot < 0; i++)
    {
        if (!m_users[i].isLinked())
        {
            slot = i;
        }
    }
    if (slot < 0)
    {
        ESP_LOGE(TAG, "All %d account slots are in use", MAX_USERS);
        return LINK_NO_ROOM;
    }

    User& user = m_users[slot];
    user.name.set(fitName(displayName.empty() ? id : displayName));
    user.id.set(id);
    user.access_token.set(params::password(access));
    user.refresh_token.set(params::password(refresh));
    ESP_LOGI(TAG, "Linked %s as account %d", user.name.get().c_str(), slot + 1);
    return slot;
}

bool SpotifyClient::refreshToken()
{
    std::string refresh;
    int         slot;
    {
        std::lock_guard<std::mutex> lock(m_usersMutex);
        slot    = activeSlot();
        refresh = m_users[slot].refresh_token.get();
    }
    if (refresh.empty())
    {
        ESP_LOGE(TAG, "No Spotify account is linked");
        return false;
    }

    auto response_ptr =
        httpClient.post(AUTH_URL, "Content-Type", "application/x-www-form-urlencoded",
                        "grant_type=refresh_token&refresh_token=" + urlEncode(refresh),
                        getClientId(), getClientSecret());
    if (response_ptr)
    {
        const std::string access = stringField(*response_ptr, "access_token");
        if (!access.empty())
        {
            // Spotify may hand out a new refresh token along with the access token.
            const std::string           rotated = stringField(*response_ptr, "refresh_token");
            std::lock_guard<std::mutex> lock(m_usersMutex);
            m_users[slot].access_token.set(params::password(access));
            if (!rotated.empty() && rotated != refresh)
            {
                m_users[slot].refresh_token.set(params::password(rotated));
            }
            return true;
        }
    }
    if (response_ptr && !response_ptr->is_discarded())
    {
        ESP_LOGI(TAG, "Token Refresh Response: %s", response_ptr->dump(2).c_str());
    }
    return false;
}

std::unique_ptr<json> SpotifyClient::get(const std::string& api_path)
{
    if (getToken().empty())
    {
        ESP_LOGI(TAG, "No access token, refreshing token...");
        if (!refreshToken())
        {
            ESP_LOGE(TAG, "Failed to refresh token");
            return nullptr;
        }
    }

    auto ret_ptr = httpClient.get(BASE_URL + api_path, "Authorization", "Bearer " + getToken());
    if (ret_ptr && ret_ptr->contains("error"))
    {
        json& ret = *ret_ptr;
        if (ret["error"].contains("message"))
        {
            if (ret["error"]["message"] == "Invalid access token" ||
                ret["error"]["message"] == "The access token expired" ||
                ret["error"]["message"] == "Only valid bearer authentication supported")
            {
                ESP_LOGI(TAG, "Access token expired, refreshing token...");
                if (refreshToken())
                {
                    ESP_LOGI(TAG, "Token refreshed, retrying GET request...");
                    return httpClient.get(BASE_URL + api_path, "Authorization",
                                          "Bearer " + getToken());
                }
            }
            else
            {
                ESP_LOGE(TAG, "Error message: %s",
                         ret["error"]["message"].get<std::string>().c_str());
            }
        }
    }
    if (ret_ptr && !ret_ptr->is_discarded())
    {
        ESP_LOGI(TAG, "GET Response: %s", ret_ptr->dump(2).c_str());
    }
    return ret_ptr;
}

std::unique_ptr<json> SpotifyClient::post(const std::string& api_path, std::string body,
                                          bool ignore_response)
{
    if (getToken().empty())
    {
        ESP_LOGI(TAG, "No access token, refreshing token...");
        if (!refreshToken())
        {
            ESP_LOGE(TAG, "Failed to refresh token");
            return nullptr;
        }
    }

    auto ret_ptr = httpClient.post(BASE_URL + api_path, "Authorization", "Bearer " + getToken(),
                                   body, "", "", ignore_response);
    if (ret_ptr && ret_ptr->contains("error"))
    {
        json& ret = *ret_ptr;
        if (ret["error"].contains("message"))
        {
            if (ret["error"]["message"] == "Invalid access token" ||
                ret["error"]["message"] == "The access token expired" ||
                ret["error"]["message"] == "Only valid bearer authentication supported")
            {
                ESP_LOGI(TAG, "Access token expired, refreshing token...");
                if (refreshToken())
                {
                    ESP_LOGI(TAG, "Token refreshed, retrying POST request...");
                    return httpClient.post(BASE_URL + api_path, "Authorization",
                                           "Bearer " + getToken(), body);
                }
            }
            else
            {
                ESP_LOGE(TAG, "Error message: %s",
                         ret["error"]["message"].get<std::string>().c_str());
            }
        }
    }
    if (ret_ptr && !ret_ptr->is_discarded())
    {
        ESP_LOGI(TAG, "POST Response: %s", ret_ptr->dump(2).c_str());
    }
    return ret_ptr;
}

std::unique_ptr<json> SpotifyClient::put(const std::string& api_path, std::string body,
                                         bool ignore_response)
{
    if (getToken().empty())
    {
        ESP_LOGI(TAG, "No access token, refreshing token...");
        if (!refreshToken())
        {
            ESP_LOGE(TAG, "Failed to refresh token");
            return nullptr;
        }
    }

    auto ret_ptr = httpClient.put(BASE_URL + api_path, "Authorization", "Bearer " + getToken(),
                                  body, ignore_response);
    if (ret_ptr && ret_ptr->contains("error"))
    {
        json& ret = *ret_ptr;
        if (ret["error"].contains("message"))
        {
            if (ret["error"]["message"] == "Invalid access token" ||
                ret["error"]["message"] == "The access token expired" ||
                ret["error"]["message"] == "Only valid bearer authentication supported")
            {
                ESP_LOGI(TAG, "Access token expired, refreshing token...");
                if (refreshToken())
                {
                    ESP_LOGI(TAG, "Token refreshed, retrying PUT request...");
                    return httpClient.put(BASE_URL + api_path, "Authorization",
                                          "Bearer " + getToken(), body);
                }
            }
            else
            {
                ESP_LOGE(TAG, "Error message: %s",
                         ret["error"]["message"].get<std::string>().c_str());
            }
        }
    }
    if (ret_ptr && !ret_ptr->is_discarded())
    {
        ESP_LOGI(TAG, "PUT Response: %s", ret_ptr->dump(2).c_str());
    }
    return ret_ptr;
}