#include <Spotify.hpp>
#include "esp_console.h"
#include "argtable3/argtable3.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <wifi.h>
#include <display_init.h>
#include <CastTlsTransport.hpp>
#include <CastVolume.hpp>
#include <cmath>
#include <strings.h>
#include "esp_netif.h"
#include "esp_random.h"
#include "ui_devices.h"
#include "ui_now_playing.h"
#include <ui.h>
#include "esp_jpeg_dec.h"
#include "png.h"

static std::string shown_art_url; ///< Cover on the Now Playing screen; empty when none

static lv_img_dsc_t album_image = {
    .header =
        {
            .cf          = LV_IMG_CF_RAW,
            .always_zero = 0,
            .reserved    = 0,
            .w           = 0,
            .h           = 0,
        },
    .data_size = 0,
    .data      = nullptr,
};

#define QUEUE_ACTION(_action_)                                                                     \
    bool _ret_ = xQueueSend(m_actionQueue, &action, 0) == pdPASS;                                  \
    if (!_ret_)                                                                                    \
    {                                                                                              \
        delete action;                                                                             \
        return _ret_;                                                                              \
    }

#define QUEUE_ACTION_AND_RET(_action_)                                                             \
    QUEUE_ACTION(_action_)                                                                         \
    return _ret_;

void spotify_cmd_init();

namespace
{
const char* SPOTIFY_CAST_APP_ID = "CC32E753"; ///< Cast app ID that opens Spotify on a TV

const int      TV_CONNECT_TIMEOUT_MS    = 4000;
const int      TV_DISCOVERY_ATTEMPTS    = 10; ///< Device list polls after waking the TV
const int      TV_DISCOVERY_PERIOD_MS   = 1500;
const int      TRANSFER_CHECKS          = 4; ///< Playback state polls after a transfer
const int      TRANSFER_CHECK_PERIOD_MS = 1000;
const uint32_t STATUS_HOLD_MS           = 6000; ///< How long a failure stays on the device chip
const char*    LINK_PROMPT              = "Scan with a phone on this Wi-Fi";

const char*    TRACK_TAG          = "track"; ///< Log tag for track changes, with their timings
const uint32_t POLL_PERIOD_MS     = 2000;    ///< Playing track poll period while nothing happens
const uint32_t CONFIRM_DELAY_MS   = 1000;    ///< Wait after a guessed change before asking Spotify
const uint32_t GUESS_GRACE_MS     = 6000;    ///< How long Spotify may still report the old track
const int      TRACK_END_SLACK_MS = 3000;    ///< Old track this near its end has not moved on yet
const char*    DJ_CONTEXT_URI     = "spotify:playlist:37i9dQZF1EYkqdzj48dyYq"; ///< The AI DJ
const char*    DJ_VOICE_URI       = "spotify:dj:voice"; ///< Stands in for the DJ while it talks
const uint32_t DJ_POLL_PERIOD_MS  = 1000; ///< Poll period while the DJ is muted, to unmute soon
const int      END_WAKE_SLACK_MS  = 20;   ///< Remaining time this small counts as the track end
const int      END_QUIET_MS       = 1000; ///< No regular poll this near the end, to keep it on time

// Typed lookups that tolerate missing or mistyped fields (JSON exceptions are disabled).
std::string jsonString(const json& obj, const char* key)
{
    if (!obj.is_object())
        return "";
    auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

bool jsonBool(const json& obj, const char* key)
{
    if (!obj.is_object())
        return false;
    auto it = obj.find(key);
    return it != obj.end() && it->is_boolean() && it->get<bool>();
}

int jsonInt(const json& obj, const char* key, int fallback = 0)
{
    if (!obj.is_object())
        return fallback;
    auto it = obj.find(key);
    return (it != obj.end() && it->is_number()) ? it->get<int>() : fallback;
}

const json* jsonChild(const json& obj, const char* key)
{
    if (!obj.is_object())
        return nullptr;
    auto it = obj.find(key);
    return it != obj.end() ? &*it : nullptr;
}

/// URL of the first image that fits the 360x360 screen, else of the first image.
std::string pickImageUrl(const json* images)
{
    if (!images || !images->is_array() || images->empty())
        return "";
    for (const auto& img : *images)
    {
        int width  = jsonInt(img, "width");
        int height = jsonInt(img, "height");
        if (width > 0 && width <= 360 && height > 0 && height <= 360)
            return jsonString(img, "url");
    }
    return jsonString((*images)[0], "url");
}

/// Read a track, or a podcast episode, from a Web API item object.
Spotify::TrackInfo parseTrack(const json& item)
{
    Spotify::TrackInfo track;
    track.name          = jsonString(item, "name");
    track.track_uri     = jsonString(item, "uri");
    track.duration_ms   = jsonInt(item, "duration_ms");
    const json* artists = jsonChild(item, "artists");
    if (artists && artists->is_array())
    {
        for (const json& artist : *artists)
        {
            const std::string name = jsonString(artist, "name");
            if (name.empty())
                continue;
            if (!track.artist.empty())
                track.artist += ", ";
            track.artist += name;
        }
    }
    if (const json* album = jsonChild(item, "album"))
    {
        track.album   = jsonString(*album, "name");
        track.art_url = pickImageUrl(jsonChild(*album, "images"));
    }
    else if (const json* show = jsonChild(item, "show"))
    {
        track.artist  = jsonString(*show, "name");
        track.art_url = pickImageUrl(jsonChild(item, "images"));
    }
    return track;
}

bool equalsIgnoreCase(const std::string& a, const std::string& b)
{
    return strcasecmp(a.c_str(), b.c_str()) == 0;
}
} // namespace

std::unique_ptr<std::string> Spotify::decodeJpegToRgb565(const std::string& jpeg_data,
                                                         uint16_t& width, uint16_t& height)
{
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type =
        JPEG_PIXEL_FORMAT_RGB565_BE; // Big endian RGB565 for LVGL (LV_COLOR_16_SWAP=y)

    jpeg_dec_handle_t jpeg_dec = nullptr;
    jpeg_error_t      ret      = jpeg_dec_open(&config, &jpeg_dec);
    if (ret != JPEG_ERR_OK)
    {
        ESP_LOGE(TAG, "Failed to open JPEG decoder: %d", ret);
        return nullptr;
    }

    // Parse header to get dimensions
    jpeg_dec_io_t io;
    io.inbuf        = (uint8_t*) jpeg_data.data();
    io.inbuf_len    = jpeg_data.size();
    io.inbuf_remain = jpeg_data.size();

    jpeg_dec_header_info_t header_info;
    ret = jpeg_dec_parse_header(jpeg_dec, &io, &header_info);
    if (ret != JPEG_ERR_OK)
    {
        ESP_LOGE(TAG, "Failed to parse JPEG header: %d", ret);
        jpeg_dec_close(jpeg_dec);
        return nullptr;
    }

    width  = header_info.width;
    height = header_info.height;

    // Get output buffer size
    int outbuf_len;
    ret = jpeg_dec_get_outbuf_len(jpeg_dec, &outbuf_len);
    if (ret != JPEG_ERR_OK)
    {
        ESP_LOGE(TAG, "Failed to get output buffer length: %d", ret);
        jpeg_dec_close(jpeg_dec);
        return nullptr;
    }

    // Allocate aligned output buffer
    uint8_t* outbuf = (uint8_t*) jpeg_calloc_align(outbuf_len, 16);
    if (!outbuf)
    {
        ESP_LOGE(TAG, "Failed to allocate output buffer");
        jpeg_dec_close(jpeg_dec);
        return nullptr;
    }

    // Reset IO for decoding
    io.inbuf        = (uint8_t*) jpeg_data.data();
    io.inbuf_len    = jpeg_data.size();
    io.inbuf_remain = jpeg_data.size();
    io.outbuf       = outbuf;
    io.out_size     = outbuf_len;

    // Decode the image
    ret = jpeg_dec_process(jpeg_dec, &io);
    jpeg_dec_close(jpeg_dec);

    if (ret != JPEG_ERR_OK)
    {
        ESP_LOGE(TAG, "Failed to decode JPEG: %d", ret);
        jpeg_free_align(outbuf);
        return nullptr;
    }

    // Copy to std::string for consistent memory management
    auto result = std::make_unique<std::string>((char*) outbuf, outbuf_len);
    jpeg_free_align(outbuf);

    ESP_LOGI(TAG, "Successfully decoded JPEG: %dx%d, size=%d", width, height, outbuf_len);
    return result;
}

// Helper function to download and decode album art
std::unique_ptr<Spotify::AlbumArt> Spotify::downloadAndDecodeAlbumArt(const std::string& url)
{
    if (url.empty() || url.find("http") != 0)
    {
        return nullptr;
    }

    ESP_LOGI(TAG, "Downloading album art from: %s", url.c_str());

    HttpClient                   httpClient;
    std::unique_ptr<std::string> resp = httpClient.performRequestRaw(HTTP_METHOD_GET, url);
    httpClient.disconnect(); // free the TLS session before the decode needs memory

    if (!resp || resp->empty())
    {
        ESP_LOGE(TAG, "Failed to download album art");
        return nullptr;
    }

    // Decode the image
    uint16_t                     width = 0, height = 0;
    std::unique_ptr<std::string> decoded_data = nullptr;

    // Check if it's a JPEG (starts with FF D8) or PNG (starts with 89 50 4E 47)
    if (resp->size() >= 4)
    {
        uint8_t* data = (uint8_t*) resp->data();
        if (data[0] == 0xFF && data[1] == 0xD8)
        {
            // JPEG image
            decoded_data = decodeJpegToRgb565(*resp, width, height);
        }
    }

    if (!decoded_data || !width || !height)
    {
        ESP_LOGE(TAG, "Failed to decode album art");
        return nullptr;
    }

    auto albumArt    = std::make_unique<Spotify::AlbumArt>();
    albumArt->data   = std::move(decoded_data);
    albumArt->width  = width;
    albumArt->height = height;
    albumArt->url    = url;

    ESP_LOGI(TAG, "Successfully processed album art: %dx%d, size=%d", width, height,
             albumArt->data->size());

    return albumArt;
}

void Spotify::playlist_play_cb(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);

    if (event_code == LV_EVENT_CLICKED)
    {
        Spotify::getInstance().play("0", Spotify::getInstance().m_activePlaylistId);
        if (Spotify::getInstance().getPlaybackState().shuffle_state)
            Spotify::getInstance().toggleShuffle();
    }
}
void Spotify::playlist_queue_cb(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);

    if (event_code == LV_EVENT_CLICKED)
    {
        for (const auto& item : Spotify::getInstance().m_playlistItems)
        {
            Spotify::getInstance().addToQueue(item->song_uri);
        }
    }
}
void Spotify::playlist_shuffle_cb(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);

    if (event_code == LV_EVENT_CLICKED)
    {
        Spotify::getInstance().play("", Spotify::getInstance().m_activePlaylistId);
        if (!Spotify::getInstance().getPlaybackState().shuffle_state)
            Spotify::getInstance().toggleShuffle();
    }
}

Spotify::Spotify()
{
    setLogLevel(ESP_LOG_WARN);
    spotify_cmd_init();
    // Created up front so actions requested before the task starts simply wait in the queue.
    m_actionQueue = xQueueCreate(100, sizeof(SpotifyAction*)); // 100 pending actions
}
Spotify::~Spotify() {}
void Spotify::start_task()
{
    if (m_actionQueue == nullptr)
    {
        ESP_LOGE(TAG, "Failed to create Spotify action queue");
        return;
    }
    m_tvName = m_tvNameParam.get();
    m_tvIp   = m_tvIpParam.get();
    xTaskCreate([](void* obj) { static_cast<Spotify*>(obj)->task(); }, "spotifyTask", 10 * 1024,
                this, 5, &m_task);
}
void Spotify::task()
{
    m_playlists.push_back(std::make_unique<SpotifyPlaylist>(
        "Liked Songs", "spotify:collection:liked", "spotify:collection:liked"));
    m_playlists.push_back(std::make_unique<SpotifyPlaylist>(
        "Recently Played", "spotify:collection:recently_played", ""));
    lv_obj_add_event_cb(ui_Play_Playlist_Btn, playlist_play_cb, LV_EVENT_ALL, this);
    lv_obj_add_event_cb(ui_Queue_Playlist_Btn, playlist_queue_cb, LV_EVENT_ALL, this);
    lv_obj_add_event_cb(ui_Shuffle_Playlist_Btn, playlist_shuffle_cb, LV_EVENT_ALL, this);
    SpotifyAction* action;
    while (true)
    {
        if (!is_wifi_connected())
        {
            m_spotifyClient.getHttpClient().disconnect(); // the socket will not survive
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        else if (xQueueReceive(m_actionQueue, &action, pdMS_TO_TICKS(msUntilPoll())) == pdPASS)
        {
            esp_log_level_t previous_level = esp_log_level_get(TAG);
            if (action->verbose)
            {
                setLogLevel(ESP_LOG_INFO);
            }
            ESP_LOGI(TAG, "Processing Spotify action: %s", action->toString().c_str());
            switch (action->type)
            {
                case SpotifyActionType::Play:
                {
                    m_guessedFromUri.clear(); // Spotify's next answer is the track asked for
                    m_confirmDueMs = 0;
                    if (action->context_uri == "spotify:collection:liked")
                    {
                        action->context_uri = "spotify:user:" + m_userInfo.user_id + ":collection";
                    }

                    json body;
                    if (action->context_uri == DJ_CONTEXT_URI)
                    {
                        body = {{"context_uri", action->context_uri}};
                    }
                    else if (action->song_uri.empty() && action->context_uri.empty() &&
                             m_currentlyPlayingInfo.currentTrack.track_uri == DJ_VOICE_URI)
                    {
                        body = json::object(); // resume the DJ where it is
                    }
                    else if (action->song_uri == "0")
                    {
                        body = {{"context_uri", action->context_uri},
                                {"offset", {{"position", 0}}},
                                {"position_ms", 0}};
                    }
                    else
                    {
                        body = {{"context_uri", action->context_uri.empty()
                                                    ? m_currentlyPlayingInfo.context_uri
                                                    : action->context_uri},
                                {"offset",
                                 {{"uri", action->song_uri.empty()
                                              ? m_currentlyPlayingInfo.currentTrack.track_uri
                                              : action->song_uri}}},
                                {"position_ms", action->song_uri.empty()
                                                    ? m_currentlyPlayingInfo.progress_ms
                                                    : 0}};
                    }

                    auto resp = m_spotifyClient.put("me/player/play", body.dump(), true);
                    if (resp && resp->contains("error") == false)
                    {
                        m_playbackState.is_playing = true;
                    }
                }
                break;

                case SpotifyActionType::Pause:
                {
                    auto resp = m_spotifyClient.put("me/player/pause", "", true);
                    if (resp && resp->contains("error") == false)
                    {
                        m_playbackState.is_playing = false;
                    }
                }
                break;

                case SpotifyActionType::Next:
                {
                    m_spotifyClient.post("me/player/next", "", true);
                    reportIfUnanswered("Skip");
                    const int code = m_spotifyClient.lastStatusCode();
                    if (code < 200 || code >= 300 || !guessNextTrack(true))
                    {
                        updateCurrentlyPlaying();
                    }
                }
                break;

                case SpotifyActionType::Previous:
                {
                    m_guessedFromUri.clear();
                    m_confirmDueMs = 0;
                    m_spotifyClient.post("me/player/previous", "", true);
                    reportIfUnanswered("Previous");
                    updateCurrentlyPlaying();
                }
                break;

                case SpotifyActionType::Seek:
                {
                    auto resp = m_spotifyClient.put("me/player/seek?position_ms=" +
                                                        std::to_string(action->int_param),
                                                    "", true);
                    if (resp && resp->contains("error") == false)
                    {
                        m_currentlyPlayingInfo.progress_ms  = action->int_param;
                        m_currentlyPlayingInfo.timestamp_ms = getCurrentTimestampMs();
                    }
                }
                break;

                case SpotifyActionType::SetVolume:
                {
                    if (!m_playbackState.supports_volume)
                    {
                        ESP_LOGW(TAG, "%s does not support volume adjustment",
                                 m_playbackState.device_name.c_str());
                        m_volumeCmdInProgress = false;
                        break;
                    }

                    m_spotifyClient.put("me/player/volume?volume_percent=" +
                                            std::to_string(m_desiredVolume),
                                        "", true);
                    m_volumeCmdInProgress    = false;
                    m_lastVolumeChangeTimeMs = getCurrentTimestampMs();
                    updatePlaybackState();
                }
                break;

                case SpotifyActionType::ToggleShuffle:
                {
                    m_spotifyClient.put(
                        "me/player/shuffle?state=" +
                            std::string(m_playbackState.shuffle_state ? "false" : "true"),
                        "", true);
                    updatePlaybackState();
                    requestQueue(); // shuffling reorders what plays next
                }
                break;

                case SpotifyActionType::SetRepeatMode:
                {
                    std::string mode = action->str_param;
                    if (mode != "off" && mode != "context" && mode != "track")
                    {
                        ESP_LOGE(TAG, "Invalid repeat mode: %s", mode.c_str());
                        break;
                    }
                    m_spotifyClient.put("me/player/repeat?state=" + mode, "", false);
                    updatePlaybackState();
                }
                break;

                case SpotifyActionType::UpdateCurrentlyPlaying:
                {
                    auto resp =
                        m_spotifyClient.get("me/player/currently-playing?additional_types=episode");
                    if (resp)
                    {
                        if (const json* error = jsonChild(*resp, "error"))
                        {
                            ESP_LOGE(TAG, "Error getting currently playing: %s",
                                     jsonString(*error, "message").c_str());
                        }
                        else if (resp->is_object() && !resp->empty())
                        {
                            applyCurrentlyPlaying(*resp);
                        }
                        else
                        {
                            ESP_LOGI(TAG, "No track is currently playing");
                            dropGuess();
                        }
                    }
                    else if (m_spotifyClient.lastStatusCode() == 204)
                    {
                        dropGuess();
                    }
                    else
                    {
                        ESP_LOGE(TAG, "Failed to get currently playing track");
                    }
                }
                break;

                case SpotifyActionType::UpdatePlaybackState:
                {
                    fetchPlaybackState();
                }
                break;

                case SpotifyActionType::GetQueue:
                {
                    auto resp = m_spotifyClient.get("me/player/queue");

                    if (resp && resp->contains("error") == false)
                    {
                        if (resp->contains("queue") && (*resp)["queue"].is_array())
                        {
                            size_t i = 0;

                            for (auto& item : (*resp)["queue"])
                            {
                                if (item.is_object() && item.contains("name") &&
                                    item.contains("uri"))
                                {
                                    // Remove bulky fields
                                    if (item.contains("album") &&
                                        item["album"].contains("available_markets"))
                                        item["album"].erase("available_markets");
                                    if (item.contains("available_markets"))
                                        item.erase("available_markets");

                                    const Spotify::TrackInfo track         = parseTrack(item);
                                    const std::string&       artist_name   = track.artist;
                                    const std::string&       song_name     = track.name;
                                    const std::string&       uri           = track.track_uri;
                                    const std::string&       album_art_url = track.art_url;

                                    // --- Match and reconcile logic ---
                                    bool matched = false;

                                    // While we have items and current one doesn’t match, erase it
                                    while (i < m_songQueue.size())
                                    {
                                        if (m_songQueue[i]->song_uri == uri)
                                        {
                                            // Update album art URL if it's new or empty
                                            if (!album_art_url.empty() &&
                                                m_songQueue[i]->album_art_url != album_art_url)
                                            {
                                                m_songQueue[i]->album_art_url = album_art_url;
                                            }
                                            m_songQueue[i]->duration_ms = track.duration_ms;
                                            matched                     = true;
                                            break;
                                        }
                                        else
                                        {
                                            m_songQueue.erase(m_songQueue.begin() + i);
                                            // Do NOT increment i, because erase shifts elements left
                                        }
                                    }

                                    // If we didn’t find a match, this is a new song → append it
                                    if (!matched)
                                    {
                                        m_songQueue.push_back(std::make_unique<SpotifyQueueItem>(
                                            song_name, artist_name, uri, album_art_url));
                                        m_songQueue.back()->duration_ms = track.duration_ms;
                                    }

                                    // Move to the next position
                                    i++;
                                }
                            }

                            // Remove any extra trailing items beyond the new queue length
                            if (i < m_songQueue.size())
                            {
                                m_songQueue.erase(m_songQueue.begin() + i, m_songQueue.end());
                            }

                            // Trigger next album art download if queue is updated
                            if (!m_songQueue.empty())
                            {
                                getNextAlbumArt();
                            }
                        }
                    }
                }
                break;

                case SpotifyActionType::GetPlaylists:
                {
                    auto get_resp = m_spotifyClient.get(
                        "me/playlists?limit=" + std::to_string(action->int_param2) +
                        "&offset=" + std::to_string(action->int_param));

                    if (get_resp && get_resp->contains("error") == false)
                    {
                        if (get_resp->contains("items") && (*get_resp)["items"].is_array())
                        {
                            // erase all but the first two playlists (Liked Songs and Recently Played)
                            m_playlists.erase(m_playlists.begin() + 2, m_playlists.end());
                            for (auto& item : (*get_resp)["items"])
                            {
                                if (item.contains("name") && item.contains("id"))
                                {
                                    std::string name = item["name"].get<std::string>();
                                    std::string id   = item["id"].get<std::string>();
                                    std::string uri  = item["uri"].get<std::string>();
                                    ESP_LOGI(TAG, "Found playlist: %s (ID: %s)", name.c_str(),
                                             id.c_str());
                                    m_playlists.push_back(
                                        std::make_unique<SpotifyPlaylist>(name, id, uri));
                                }
                            }
                        }
                    }
                }
                break;

                case SpotifyActionType::GetPlaylist:
                {
                    std::string getPlaylistUrl;

                    if (action->str_param.find("spotify:collection:liked") != std::string::npos)
                    {
                        // Liked Songs
                        getPlaylistUrl = "me/tracks?limit=" + std::to_string(action->int_param2) +
                                         "&offset=" + std::to_string(action->int_param);
                    }
                    else if (action->str_param.find("spotify:collection:recently_played") !=
                             std::string::npos)
                    {
                        // Recently Played
                        getPlaylistUrl = "me/player/recently-played?limit=" +
                                         std::to_string(std::min(action->int_param2, 50));
                    }
                    else
                    {
                        // Regular playlist
                        getPlaylistUrl = "playlists/" + action->str_param +
                                         "/tracks?limit=" + std::to_string(action->int_param2) +
                                         "&offset=" + std::to_string(action->int_param);
                    }

                    auto resp = m_spotifyClient.get(getPlaylistUrl);
                    if (resp && resp->contains("error") == false)
                    {
                        if (resp->contains("items") && (*resp)["items"].is_array())
                        {
                            for (auto& item : (*resp)["items"])
                            {
                                if (item.contains("track"))
                                {
                                    auto& track = item["track"];
                                    if (track.contains("name") && track.contains("artists") &&
                                        track["artists"].is_array() && !track["artists"].empty() &&
                                        track.contains("uri"))
                                    {
                                        std::string artist_name =
                                            track["artists"][0]["name"].get<std::string>();
                                        std::string song_name = track["name"].get<std::string>();
                                        std::string uri       = track["uri"].get<std::string>();
                                        ESP_LOGI(TAG, "Playlist Item: %s by %s (URI: %s)",
                                                 song_name.c_str(), artist_name.c_str(),
                                                 uri.c_str());
                                        m_playlistItems.push_back(
                                            std::make_unique<SpotifyPlaylistItem>(
                                                song_name, artist_name, uri, m_activePlaylistId));
                                    }
                                }
                            }
                        }
                    }
                }
                break;

                case SpotifyActionType::GetUserInfo:
                {
                    auto resp = m_spotifyClient.get("me");
                    if (resp && resp->contains("error") == false)
                    {
                        m_userInfo.display_name = jsonString(*resp, "display_name");
                        m_userInfo.user_id      = jsonString(*resp, "id");
                        m_spotifyClient.describeActiveUser(m_userInfo.display_name.empty()
                                                               ? m_userInfo.user_id
                                                               : m_userInfo.display_name,
                                                           m_userInfo.user_id);
                        m_accountsChange++;
                    }
                }
                break;

                case SpotifyActionType::AddToQueue:
                {
                    m_spotifyClient.post("me/player/queue?uri=" + action->str_param, "", true);
                    const int code = m_spotifyClient.lastStatusCode(); // success has no body
                    if (code >= 200 && code < 300)
                    {
                        ESP_LOGI(TAG, "Added to queue: %s", action->str_param.c_str());
                        m_queueStale = true; // one refresh after a run of additions
                    }
                    reportIfUnanswered("Add to queue");
                }
                break;

                case SpotifyActionType::RefreshToken:
                    m_spotifyClient.refreshToken();
                    break;

                case SpotifyActionType::GetDevices:
                {
                    fetchDevices(action->int_param != 0);
                }
                break;

                case SpotifyActionType::SwitchAccount:
                {
                    restoreDjVolume(); // while the muting account's token is still in use
                    if (m_spotifyClient.selectUser(action->int_param))
                    {
                        loadAccount();
                    }
                    else
                    {
                        ESP_LOGW(TAG, "There is no account %d", action->int_param + 1);
                    }
                }
                break;

                case SpotifyActionType::RemoveAccount:
                {
                    restoreDjVolume();
                    if (m_spotifyClient.removeUser(action->int_param))
                    {
                        loadAccount();
                    }
                    m_accountsChange++;
                }
                break;

                case SpotifyActionType::StartLinking:
                {
                    startLink();
                }
                break;

                case SpotifyActionType::StopLinking:
                {
                    m_linkServer.stop();
                    setLinkStatus("", "");
                }
                break;

                case SpotifyActionType::FinishLinking:
                {
                    finishLink(action->str_param);
                }
                break;

                case SpotifyActionType::TransferPlayback:
                {
                    transferTo(action->str_param);
                }
                break;

                case SpotifyActionType::PlayOnTv:
                {
                    startOnTv();
                }
                break;

                case SpotifyActionType::GetAlbumArt:
                {
                    setLogLevel(ESP_LOG_INFO);

                    if (!m_currentlyPlayingInfo.album_art.url.empty() &&
                        m_currentlyPlayingInfo.album_art.url.find("http") == 0)
                    {
                        ESP_LOGI(TAG, "Fetching Album Art: %s",
                                 m_currentlyPlayingInfo.album_art.url.c_str());

                        HttpClient                   httpClient;
                        std::unique_ptr<std::string> resp = httpClient.performRequestRaw(
                            HTTP_METHOD_GET, m_currentlyPlayingInfo.album_art.url);
                        httpClient.disconnect();

                        if (resp)
                        {
                            if (m_currentlyPlayingInfo.album_art.data)
                            {
                                m_currentlyPlayingInfo.album_art.data->clear();
                            }

                            // Decode JPEG/PNG to raw RGB565 data for LVGL
                            std::unique_ptr<std::string> decoded_data = nullptr;
                            uint16_t                     decoded_w = 0, decoded_h = 0;

                            // Check if it's a JPEG (starts with FF D8) or PNG (starts with 89 50 4E 47)
                            if (resp->size() >= 4)
                            {
                                uint8_t* data = (uint8_t*) resp->data();
                                if (data[0] == 0xFF && data[1] == 0xD8)
                                {
                                    // JPEG image
                                    decoded_data = decodeJpegToRgb565(*resp, decoded_w, decoded_h);
                                }
                            }

                            if (decoded_data)
                            {
                                m_currentlyPlayingInfo.album_art.data   = std::move(decoded_data);
                                m_currentlyPlayingInfo.album_art.width  = decoded_w;
                                m_currentlyPlayingInfo.album_art.height = decoded_h;

                                shown_art_url.clear(); // fetched again on purpose: redraw it
                                displayCurrentAlbumArt();
                            }
                            else
                            {
                                // Fallback: use raw data (won't support zoom)
                                m_currentlyPlayingInfo.album_art.data = std::move(resp);
                            }

                            ESP_LOGI(TAG, "Album art processed: %s  %dx%d",
                                     m_currentlyPlayingInfo.album_art.url.c_str(),
                                     m_currentlyPlayingInfo.album_art.width,
                                     m_currentlyPlayingInfo.album_art.height);
                        }
                    }

                    setLogLevel(previous_level);
                }
                break;

                case SpotifyActionType::GetCurrentAlbumArt:
                {
                    setLogLevel(ESP_LOG_INFO);

                    const std::string url   = m_currentlyPlayingInfo.currentTrack.art_url;
                    AlbumArt&         shown = m_currentlyPlayingInfo.album_art;
                    m_artPendingUrl.clear();
                    if (url.empty())
                    {
                        ESP_LOGW(TAG, "No album art URL available for current track");
                    }
                    else if (shown.isValid() && shown.url == url)
                    {
                        ESP_LOGI(TAG, "Album art is already shown");
                        getNextAlbumArt();
                    }
                    else if (auto albumArt = downloadAndDecodeAlbumArt(url))
                    {
                        // The old pixels stay alive until the image points at the new ones.
                        AlbumArt old = std::move(shown);
                        shown        = std::move(*albumArt);
                        displayCurrentAlbumArt();
                        getNextAlbumArt();
                    }
                    else
                    {
                        m_artFailedUrl = url;
                    }

                    setLogLevel(previous_level);
                }
                break;

                case SpotifyActionType::GetNextAlbumArt:
                {
                    setLogLevel(ESP_LOG_INFO);

                    // m_nextAlbumArt is never on screen, so replacing it frees nothing shown.
                    std::string nextUrl = getNextSongAlbumArtUrl();
                    if (nextUrl.empty())
                    {
                        ESP_LOGW(TAG, "No next song album art URL available");
                    }
                    else if (nextUrl == m_currentlyPlayingInfo.album_art.url ||
                             (m_nextAlbumArt.isValid() && nextUrl == m_nextAlbumArt.url))
                    {
                        ESP_LOGI(TAG, "Next album art is already loaded");
                    }
                    else if (auto albumArt = downloadAndDecodeAlbumArt(nextUrl))
                    {
                        m_nextAlbumArt = std::move(*albumArt);
                        ESP_LOGI(TAG, "Pre-loaded next album art: %dx%d", m_nextAlbumArt.width,
                                 m_nextAlbumArt.height);
                    }

                    setLogLevel(previous_level);
                }
                break;

                default:
                    break;
            }
            if (action->verbose)
            {
                setLogLevel(previous_level);
            }
            delete action;
        }
        else if (m_spotifyClient.hasActiveUser())
        {
            onPollDue();
        }
        else
        {
            m_spotifyClient.getHttpClient().disconnect(); // nothing to poll for
        }
        updateDeviceChip();
    }
}
bool Spotify::fetchPlaybackState()
{
    auto resp = m_spotifyClient.get("me/player?additional_types=episode");
    if (!resp)
    {
        if (m_spotifyClient.lastStatusCode() == 204)
        {
            // Spotify answers 204 No Content while no device is active
            m_hasActiveDevice               = false;
            m_playbackState.is_playing      = false;
            m_playbackState.supports_volume = false;
            m_playbackState.device_name.clear();
            m_playbackState.device_id.clear();
            m_playbackState.device_type.clear();
            endDjTalk();
            dropGuess();
            onDeviceStateUpdated();
            return true;
        }
        ESP_LOGE(TAG, "Failed to get playback state");
        return false;
    }
    if (const json* error = jsonChild(*resp, "error"))
    {
        ESP_LOGE(TAG, "Error getting playback state: %s", jsonString(*error, "message").c_str());
        return false;
    }
    else if (!resp->is_object() || resp->empty())
    {
        ESP_LOGI(TAG, "No playback state available");
        return false;
    }

    m_playbackState.is_playing    = jsonBool(*resp, "is_playing");
    m_playbackState.shuffle_state = jsonBool(*resp, "shuffle_state");
    if (resp->contains("repeat_state"))
    {
        m_playbackState.repeat_state = jsonString(*resp, "repeat_state");
    }
    auto device = resp->find("device");
    if (device != resp->end() && device->is_object())
    {
        const std::string previousDeviceId = m_playbackState.device_id;
        m_playbackState.device_name        = jsonString(*device, "name");
        m_playbackState.device_id          = jsonString(*device, "id");
        m_playbackState.device_type        = jsonString(*device, "type");
        m_playbackState.supports_volume    = jsonBool(*device, "supports_volume");

        auto volume = device->find("volume_percent");
        if (volume != device->end() && volume->is_number())
        {
            m_playbackState.volume_percent = volume->get<int>();
            if (m_desiredVolume == -1 || m_playbackState.device_id != previousDeviceId)
            {
                // first volume fetch, or a different device: adopt its volume rather than
                // pushing the previous device's volume onto it
                m_desiredVolume = m_playbackState.volume_percent;
            }
            else if (m_desiredVolume != m_playbackState.volume_percent && !m_volumeCmdInProgress)
            {
                if (timeElapsedMs(m_lastVolumeChangeTimeMs) < 2000)
                {
                    // Volume didn't fully update. Send another one.
                    queueSetVolume();
                }
                else
                {
                    // external volume change detected. Update desired volume
                    m_desiredVolume = m_playbackState.volume_percent;
                }
            }
        }
        m_hasActiveDevice = true;
    }
    onDeviceStateUpdated();
    ESP_LOGI(TAG, "Updated playback state: %s", m_playbackState.toString().c_str());
    applyCurrentlyPlaying(*resp); // the state carries the playing item too
    return true;
}
bool Spotify::fetchDevices(bool print)
{
    auto resp = m_spotifyClient.get("me/player/devices");
    if (!resp || !resp->is_object() || !resp->contains("devices") || !(*resp)["devices"].is_array())
    {
        ESP_LOGW(TAG, "Failed to get the device list");
        return false;
    }

    std::vector<DeviceInfo> devices;
    bool                    changed = !m_devicesShown;
    for (const auto& item : (*resp)["devices"])
    {
        DeviceInfo device;
        device.id        = jsonString(item, "id");
        device.name      = jsonString(item, "name");
        device.type      = jsonString(item, "type");
        device.is_active = jsonBool(item, "is_active");
        // Restricted devices and devices without an ID cannot be played on
        if (device.id.empty() || device.name.empty() || jsonBool(item, "is_restricted"))
            continue;

        const size_t i = devices.size();
        changed        = changed || i >= m_devices.size() || m_devices[i].id != device.id ||
                  m_devices[i].name != device.name || m_devices[i].is_active != device.is_active;
        devices.push_back(std::move(device));
    }
    changed = changed || devices.size() != m_devices.size();

    // Rows are only rebuilt on a change so a refresh cannot swallow a tap in progress.
    if (changed)
    {
        ui_lvgl_lock(-1);
        m_devices = std::move(devices);
        showDevices();
        ui_lvgl_unlock();
    }

    if (print)
    {
        printf("Spotify devices:\n");
        for (const auto& device : m_devices)
        {
            printf("  %c %s (%s) id=%s\n", device.is_active ? '*' : ' ', device.name.c_str(),
                   device.type.c_str(), device.id.c_str());
        }
        if (m_devices.empty())
        {
            printf("  none\n");
        }
    }
    return true;
}
void Spotify::showDevices()
{
    std::vector<ui_device_row_t> rows;
    bool                         tvListed = false;
    for (const auto& device : m_devices)
    {
        rows.push_back({device.name.c_str(), device.is_active, false});
        tvListed = tvListed || isTv(device.name, device.type);
    }

    // A TV that is off is not in Spotify's list; offer it anyway when it can be woken.
    const std::string label = tvLabel();
    m_tvRow                 = -1;
    if (!tvListed && !m_tvIp.empty())
    {
        m_tvRow = rows.size();
        rows.push_back({label.c_str(), false, true});
    }

    ui_devices_set_rows(rows.data(), rows.size());
    m_devicesShown = true;
}
void Spotify::selectDeviceRow(int row)
{
    const bool isDevice = row >= 0 && row < static_cast<int>(m_devices.size());
    if (row == m_tvRow || (isDevice && isTv(m_devices[row].name, m_devices[row].type)))
    {
        playOnTv();
    }
    else if (isDevice)
    {
        transferPlayback(m_devices[row].id);
    }
}
bool Spotify::isTv(const std::string& name, const std::string& type) const
{
    return m_tvName.empty() ? equalsIgnoreCase(type, "TV") : equalsIgnoreCase(name, m_tvName);
}
std::string Spotify::tvLabel() const
{
    return m_tvName.empty() ? "TV" : m_tvName;
}
bool Spotify::findDevice(const std::string& device, std::string& id, std::string& name)
{
    for (const auto& candidate : m_devices)
    {
        if (candidate.id == device || equalsIgnoreCase(candidate.name, device))
        {
            id   = candidate.id;
            name = candidate.name;
            return true;
        }
    }
    return false;
}
std::string Spotify::findTvId()
{
    for (const auto& device : m_devices)
    {
        if (isTv(device.name, device.type))
            return device.id;
    }
    return "";
}
bool Spotify::startPlaybackOn(const std::string& device_id)
{
    const bool hadSession = m_hasActiveDevice; // whether there is playback to hand over

    json transfer;
    transfer["device_ids"] = json::array({device_id});
    transfer["play"]       = true;
    m_spotifyClient.put("me/player", transfer.dump(), true);
    ESP_LOGI(TAG, "Transfer request answered with HTTP %d", m_spotifyClient.lastStatusCode());

    for (int check = 0; check < TRANSFER_CHECKS; check++)
    {
        vTaskDelay(pdMS_TO_TICKS(TRANSFER_CHECK_PERIOD_MS));
        fetchPlaybackState();
        const bool onDevice = m_hasActiveDevice && m_playbackState.device_id == device_id;
        if (onDevice && m_playbackState.is_playing)
            return true;
        if (check != 1)
            continue;

        // Still silent after a few seconds, so nudge the device once.
        if (onDevice)
        {
            // It took over the session but stayed paused: resume it.
            m_spotifyClient.put("me/player/play?device_id=" + device_id, "", true);
        }
        else if (hadSession || m_userInfo.user_id.empty())
        {
            // It may not have been ready for the first request: hand the session over again.
            m_spotifyClient.put("me/player", transfer.dump(), true);
        }
        else
        {
            // There was no session to hand over: start Liked Songs on it instead.
            json play;
            play["context_uri"] = "spotify:user:" + m_userInfo.user_id + ":collection";
            m_spotifyClient.put("me/player/play?device_id=" + device_id, play.dump(), true);
        }
        ESP_LOGI(TAG, "Follow-up request answered with HTTP %d", m_spotifyClient.lastStatusCode());
    }
    return false;
}
void Spotify::transferTo(const std::string& device)
{
    std::string id;
    std::string name = device;
    if (!findDevice(device, id, name) && fetchDevices())
    {
        findDevice(device, id, name);
    }
    if (id.empty())
    {
        setStatus(name + " not found", STATUS_HOLD_MS);
        return;
    }

    setStatus("Moving to " + name + "...");
    if (startPlaybackOn(id))
    {
        setStatus("");
    }
    else
    {
        setStatus(name + " didn't start", STATUS_HOLD_MS);
    }
    updateCurrentlyPlaying();
}
void Spotify::startOnTv()
{
    if (m_tvActive && m_playbackState.is_playing)
        return;

    const std::string tv = tvLabel();
    setStatus("Finding " + tv + "...");
    CastVolume::getInstance().wake(); // the speaker behind the TV is about to be needed
    std::string id = fetchDevices() ? findTvId() : "";

    if (id.empty() && !m_tvIp.empty())
    {
        // The TV only shows up in Spotify once its app is running, so start it over Cast.
        // A TV that cannot be reached gets a short grace period in case it was just turned on.
        setStatus("Waking " + tv + "...");
        const int attempts = launchSpotifyOnTv() ? TV_DISCOVERY_ATTEMPTS : 2;
        for (int attempt = 0; attempt < attempts && id.empty(); attempt++)
        {
            vTaskDelay(pdMS_TO_TICKS(TV_DISCOVERY_PERIOD_MS));
            if (fetchDevices())
                id = findTvId();
        }
    }
    if (id.empty())
    {
        setStatus(tv + " not found", STATUS_HOLD_MS);
        return;
    }

    setStatus("Starting " + tv + "...");
    if (startPlaybackOn(id))
    {
        setStatus("");
    }
    else
    {
        setStatus(tv + " didn't start", STATUS_HOLD_MS);
    }
    updateCurrentlyPlaying();
}
bool Spotify::launchSpotifyOnTv()
{
    CastTlsTransport           transport;
    CastClient                 cast(transport);
    CastClient::ReceiverStatus status;
    if (!cast.connect(m_tvIp, TV_CONNECT_TIMEOUT_MS))
    {
        ESP_LOGW(TAG, "TV is not reachable at %s", m_tvIp.c_str());
        return false;
    }
    const bool confirmed = cast.launch(SPOTIFY_CAST_APP_ID, status);
    ESP_LOGI(TAG, "Spotify launch on the TV %s", confirmed ? "confirmed" : "not confirmed");
    cast.disconnect();
    return true;
}
void Spotify::onDeviceStateUpdated()
{
    const bool tvActive =
        m_hasActiveDevice && isTv(m_playbackState.device_name, m_playbackState.device_type);
    if (tvActive && !m_tvActive)
    {
        // The speaker behind the TV is likely powering up; get its volume link ready.
        CastVolume::getInstance().wake();
    }
    m_tvActive       = tvActive;
    m_knobDrivesCast = tvActive || !m_hasActiveDevice;
    updateDeviceChip();
}
// A POST is not retried once it may have reached Spotify, so say when one got no answer.
void Spotify::reportIfUnanswered(const char* what)
{
    if (m_spotifyClient.lastStatusCode() == 0)
    {
        setStatus(std::string(what) + " failed", STATUS_HOLD_MS);
    }
}

void Spotify::setStatus(const std::string& text, uint32_t hold_ms)
{
    m_status         = text;
    m_statusExpiryMs = hold_ms == 0 ? 0 : getCurrentTimestampMs() + hold_ms;
    updateDeviceChip();
}
void Spotify::updateDeviceChip()
{
    if (m_statusExpiryMs != 0 && getCurrentTimestampMs() > m_statusExpiryMs)
    {
        m_status.clear();
        m_statusExpiryMs = 0;
    }

    const std::string text = !m_status.empty()   ? m_status
                             : m_hasActiveDevice ? m_playbackState.device_name
                                                 : "No active device";
    if (text == m_chipText)
        return;
    m_chipText = text;
    ui_lvgl_lock(-1);
    ui_devices_set_chip_text(text.c_str());
    ui_lvgl_unlock();
}
int Spotify::CurrentlyPlayingInfo::getProgress_ms()
{
    if (!Spotify::getInstance().isPlaying())
    {
        return progress_ms;
    }
    uint64_t current_time_ms     = getCurrentTimestampMs();
    int      elapsed_ms          = static_cast<int>(current_time_ms - timestamp_ms);
    int      current_progress_ms = progress_ms + elapsed_ms;
    if (current_progress_ms > currentTrack.duration_ms)
    {
        current_progress_ms = currentTrack.duration_ms;
    }
    return current_progress_ms;
}
int Spotify::CurrentlyPlayingInfo::getRemaining_ms()
{
    return currentTrack.duration_ms - getProgress_ms();
}
float Spotify::CurrentlyPlayingInfo::getProgress_percent()
{
    if (currentTrack.duration_ms == 0)
    {
        return 0;
    }
    return (float) (getProgress_ms()) / (float) currentTrack.duration_ms;
}
bool Spotify::isPlaying()
{
    return m_playbackState.is_playing;
}
std::string Spotify::getCurrentTrack()
{
    return m_currentlyPlayingInfo.currentTrack.name;
}
int Spotify::getTrackProgress_ms()
{
    return m_currentlyPlayingInfo.getProgress_ms();
}
bool Spotify::pause()
{
    updateCurrentlyPlaying();
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::Pause, m_verbose};
    QUEUE_ACTION(action);
    return updatePlaybackState();
}
bool Spotify::next()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::Next, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::previous()
{
    // If the current track has been playing for more than 5 seconds, seek to the beginning
    if (getCurrentlyPlayingInfo().getProgress_ms() > 5000)
    {
        return seek(0);
    }
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::Previous, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::changeVolume(int volumeDiff)
{
    CastVolume& cast = CastVolume::getInstance();
    if (m_knobDrivesCast && cast.isConfigured())
    {
        // Stepping while the link is down drops the detent but brings the reconnect forward.
        cast.step(volumeDiff > 0 ? 1 : -1);
        if (cast.isReady())
            return true;
    }
    return setVolume(m_desiredVolume + volumeDiff);
}
int Spotify::knobVolume()
{
    CastVolume& cast = CastVolume::getInstance();
    if (m_knobDrivesCast && cast.isReady())
    {
        return static_cast<int>(std::lround(cast.level() * 100.0f));
    }
    return m_playbackState.supports_volume ? m_desiredVolume.load() : -1;
}
bool Spotify::setKnobVolume(int percent)
{
    CastVolume& cast = CastVolume::getInstance();
    if (m_knobDrivesCast && cast.isReady())
    {
        cast.setLevel(percent / 100.0f);
        return true;
    }
    return setVolume(percent);
}
bool Spotify::setVolume(int volume)
{
    if (m_playbackState.supports_volume == false)
    {
        ESP_LOGI(TAG, "%s does not support volume adjustment", m_playbackState.device_name.c_str());
        return false;
    }

    if (m_desiredVolume == -1)
    {
        ESP_LOGI(TAG, "Wait for first volume fetch before setting volume");
        return false;
    }

    m_desiredVolume = std::max(0, std::min(100, volume));
    if (m_volumeCmdInProgress)
    {
        // volume command already in the queue. Update the desired volume and skip adding another volume command to the queue.
        return true;
    }
    return queueSetVolume();
}
bool Spotify::queueSetVolume()
{
    m_volumeCmdInProgress = true;
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::SetVolume, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::updateCurrentlyPlaying()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::UpdateCurrentlyPlaying, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::play(std::string song_uri, std::string context_uri)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::Play, m_verbose};
    action->song_uri      = song_uri;
    action->context_uri   = context_uri;
    QUEUE_ACTION(action);
    updateCurrentlyPlaying();
    return updatePlaybackState();
}
bool Spotify::refreshToken()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::RefreshToken, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::updatePlaybackState()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::UpdatePlaybackState, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::toggleShuffle()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::ToggleShuffle, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::setRepeatMode(const std::string& mode)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::SetRepeatMode, m_verbose};
    action->str_param     = mode;
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::seek(int position_ms)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::Seek, m_verbose};
    action->int_param     = position_ms;
    QUEUE_ACTION(action);
    getCurrentlyPlayingInfo().progress_ms = position_ms;
    return updateCurrentlyPlaying();
}
bool Spotify::addToQueue(std::string uri)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::AddToQueue, m_verbose};
    action->str_param     = uri;
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::requestQueue()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetQueue, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::requestPlaylists(size_t offset, size_t limit)
{
    if (m_userInfo.user_id.empty())
    {
        requestUserInfo();
    }

    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetPlaylists, m_verbose};
    action->int_param     = offset;
    action->int_param2    = limit;
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::requestPlaylist(std::string playlist_id, size_t offset, size_t limit)
{
    if (m_userInfo.user_id.empty())
    {
        requestUserInfo();
    }

    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetPlaylist, m_verbose};
    action->str_param     = playlist_id;
    action->int_param     = offset;
    action->int_param2    = limit;
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::requestUserInfo()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetUserInfo, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}
bool Spotify::getAlbumArt()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetAlbumArt, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}

bool Spotify::getCurrentAlbumArt()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetCurrentAlbumArt, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}

bool Spotify::getNextAlbumArt()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetNextAlbumArt, m_verbose};
    QUEUE_ACTION_AND_RET(action);
}

void Spotify::displayCurrentAlbumArt()
{
    const AlbumArt& art = m_currentlyPlayingInfo.album_art;
    if (!art.isValid())
    {
        ui_lvgl_lock(-1);
        ui_now_playing_hide_art();
        ui_lvgl_unlock();
        shown_art_url.clear();
        return;
    }

    // The screen keeps its own scaled copy, so a cover already on screen (the next track is from
    // the same album) is not prepared again.
    if (art.url != shown_art_url)
    {
        album_image.header.w  = art.width;
        album_image.header.h  = art.height;
        album_image.header.cf = LV_IMG_CF_TRUE_COLOR; // RGB565 is considered true color in LVGL
        album_image.data      = (const uint8_t*) art.data->data();
        album_image.data_size = art.data->size();

        const int64_t start_us = esp_timer_get_time();
        const bool    prepared = ui_now_playing_prepare_art(&album_image); // without the lock
        ui_lvgl_lock(-1);
        ui_now_playing_show_prepared_art();
        ui_lvgl_unlock();
        shown_art_url = prepared ? art.url : "";

        ESP_LOGI(TAG, "Displayed album art: %dx%d in %lld ms", art.width, art.height,
                 (esp_timer_get_time() - start_us) / 1000);
    }
}

void Spotify::showTrackArt()
{
    const std::string& url   = m_currentlyPlayingInfo.currentTrack.art_url;
    AlbumArt&          shown = m_currentlyPlayingInfo.album_art;
    if (shown.isValid() && shown.url == url)
    {
        return;
    }
    if (m_nextAlbumArt.isValid() && m_nextAlbumArt.url == url)
    {
        // The old art moves to the next slot: its pixels outlive the switch, and it is at hand
        // if Spotify turns out to still be playing the old track.
        std::swap(shown, m_nextAlbumArt);
        displayCurrentAlbumArt();
        ESP_LOGI(TRACK_TAG, "Showing the pre-loaded album art");
        return;
    }
    ui_lvgl_lock(-1);
    ui_now_playing_hide_art();
    ui_lvgl_unlock();
    shown_art_url.clear();
    shown.clear();
    if (!url.empty() && url != m_artPendingUrl && url != m_artFailedUrl && getCurrentAlbumArt())
    {
        m_artPendingUrl = url;
    }
}

void Spotify::applyCurrentlyPlaying(const json& resp)
{
    const uint64_t now     = getCurrentTimestampMs();
    const bool     playing = jsonBool(resp, "is_playing");
    std::string    context;
    if (const json* ctx = jsonChild(resp, "context"))
    {
        context = jsonString(*ctx, "uri");
    }

    // While the AI DJ talks, Spotify reports the DJ context with no item.
    const json* item = jsonChild(resp, "item");
    m_djContext      = context == DJ_CONTEXT_URI;
    if (!item || !item->is_object())
    {
        if (m_djContext && playing)
        {
            onDjTalking();
            return;
        }
        endDjTalk();
        dropGuess();
        ESP_LOGI(TAG, "Nothing to show: %s is playing",
                 jsonString(resp, "currently_playing_type").c_str());
        return;
    }
    endDjTalk();
    TrackInfo track = parseTrack(*item);
    if (track.track_uri.empty())
    {
        return;
    }
    const int progress = jsonInt(resp, "progress_ms");

    CurrentlyPlayingInfo& info = m_currentlyPlayingInfo;
    if (!m_guessedFromUri.empty())
    {
        const bool oldTrack = track.track_uri == m_guessedFromUri;
        const bool nearEnd  = track.duration_ms - progress < TRACK_END_SLACK_MS;
        if (oldTrack && playing && (m_guessedBySkip || nearEnd) &&
            now - m_guessedAtMs < GUESS_GRACE_MS)
        {
            // Spotify has not caught up yet: keep the guess and ask again shortly.
            m_confirmDueMs = now + CONFIRM_DELAY_MS;
            return;
        }
        if (track.track_uri == info.currentTrack.track_uri)
        {
            ESP_LOGI(TRACK_TAG, "Spotify confirmed '%s' %llu ms after the knob showed it",
                     track.name.c_str(), now - m_guessedAtMs);
            requestQueue();
        }
        else
        {
            ESP_LOGI(TRACK_TAG, "Guessed '%s' but Spotify plays '%s'",
                     info.currentTrack.name.c_str(), track.name.c_str());
            if (oldTrack && !nearEnd)
            {
                m_endHandledUri.clear(); // the guess came early; try again at the real end
            }
        }
        m_guessedFromUri.clear();
    }

    const bool newTrack = track.track_uri != info.currentTrack.track_uri;
    if (newTrack && info.timestamp_ms != 0 && info.currentTrack.duration_ms > 0)
    {
        const int64_t dueEndMs =
            info.timestamp_ms + info.currentTrack.duration_ms - info.progress_ms;
        ESP_LOGI(TRACK_TAG, "New track '%s', %lld ms after the previous one was due to end",
                 track.name.c_str(), static_cast<long long>(now - dueEndMs));
    }
    else if (progress + TRACK_END_SLACK_MS < info.getProgress_ms())
    {
        m_endHandledUri.clear(); // started over, as repeat or a seek does
    }

    ui_lvgl_lock(-1);
    info.currentTrack = std::move(track);
    info.progress_ms  = progress;
    info.timestamp_ms = now;
    if (!context.empty())
    {
        info.context_uri = context;
    }
    ui_lvgl_unlock();
    m_playbackState.is_playing = playing;

    if (newTrack)
    {
        m_artFailedUrl.clear();
        requestQueue();
    }
    showTrackArt();
    ESP_LOGI(TAG, "Updated currently playing: %s", info.toString().c_str());
}

bool Spotify::guessNextTrack(bool bySkip)
{
    CurrentlyPlayingInfo& info = m_currentlyPlayingInfo;
    // In a DJ session the DJ may talk next, so a guessed track would only flicker past.
    if (!m_guessNextTrack || m_djContext || m_songQueue.empty() ||
        m_playbackState.repeat_state == "track")
    {
        return false;
    }
    const SpotifyQueueItem& next = *m_songQueue[0];
    if (next.duration_ms <= 0 || next.song_uri == info.currentTrack.track_uri)
    {
        return false;
    }

    TrackInfo track;
    track.name        = next.song_name;
    track.artist      = next.artist_name;
    track.track_uri   = next.song_uri;
    track.duration_ms = next.duration_ms;
    track.art_url     = next.album_art_url;

    const uint64_t now = getCurrentTimestampMs();
    m_trackBeforeGuess = info.currentTrack;
    m_guessedFromUri   = info.currentTrack.track_uri;
    m_guessedAtMs      = now;
    m_guessedBySkip    = bySkip;
    m_confirmDueMs     = now + CONFIRM_DELAY_MS;

    ui_lvgl_lock(-1);
    info.currentTrack = std::move(track);
    info.progress_ms  = 0;
    info.timestamp_ms = now;
    ui_lvgl_unlock();
    showTrackArt();
    ESP_LOGI(TRACK_TAG, "Showing the queued '%s' %s", info.currentTrack.name.c_str(),
             bySkip ? "after a skip" : "at the end of the track");
    return true;
}

void Spotify::onDjTalking()
{
    m_guessedFromUri.clear();
    m_confirmDueMs = 0;
    if (m_currentlyPlayingInfo.currentTrack.track_uri != DJ_VOICE_URI)
    {
        TrackInfo voice;
        voice.name      = "Spotify DJ";
        voice.artist    = m_djMuteParam.get() ? "Talking (muted)" : "Talking";
        voice.track_uri = DJ_VOICE_URI;
        ui_lvgl_lock(-1);
        m_currentlyPlayingInfo.currentTrack = std::move(voice);
        m_currentlyPlayingInfo.progress_ms  = 0;
        m_currentlyPlayingInfo.timestamp_ms = getCurrentTimestampMs();
        ui_lvgl_unlock();
        showTrackArt();
    }

    if (!m_djTalking)
    {
        // Muting is decided once per talk, so turning the volume up meanwhile sticks.
        m_djTalking = true;
        ESP_LOGI(TRACK_TAG, "The DJ is talking");
        if (m_djMuteParam.get() && m_djMutedFrom < 0)
        {
            muteForDj();
        }
    }
    else if (!m_djMuteParam.get())
    {
        restoreDjVolume();
    }
}

void Spotify::endDjTalk()
{
    if (m_djTalking)
    {
        ESP_LOGI(TRACK_TAG, "The DJ stopped talking");
        m_djTalking = false;
    }
    restoreDjVolume();
}

void Spotify::muteForDj()
{
    CastVolume& cast = CastVolume::getInstance();
    int         level;
    if (m_knobDrivesCast && cast.isReady())
    {
        level = static_cast<int>(std::lround(cast.level() * 100.0f));
        if (level <= 0)
            return;
        cast.setLevel(0.0f);
        m_djMutedCast = true;
    }
    else if (m_playbackState.supports_volume && m_desiredVolume > 0 &&
             !m_playbackState.device_id.empty())
    {
        level = m_desiredVolume;
        if (!putSpotifyVolume(0, m_playbackState.device_id))
            return;
        m_djMutedCast   = false;
        m_djMutedDevice = m_playbackState.device_id;
    }
    else
    {
        return;
    }
    m_djMutedFrom = level;
    ESP_LOGI(TRACK_TAG, "Muted the DJ on the %s; volume %d comes back with the next track",
             m_djMutedCast ? "Cast receiver" : "Spotify device", level);
}

void Spotify::restoreDjVolume()
{
    if (m_djMutedFrom < 0)
    {
        return;
    }
    if (m_djMutedCast)
    {
        CastVolume& cast = CastVolume::getInstance();
        if (!cast.isReady())
        {
            return; // try again once the receiver is back
        }
        if (std::lround(cast.level() * 100.0f) == 0)
        {
            cast.setLevel(m_djMutedFrom / 100.0f);
            ESP_LOGI(TRACK_TAG, "Restored Cast volume %d after the DJ", m_djMutedFrom);
        }
        else
        {
            ESP_LOGI(TRACK_TAG, "Cast volume was changed while the DJ was muted; leaving it");
        }
    }
    else
    {
        const bool active = m_djMutedDevice == m_playbackState.device_id;
        if (active && m_desiredVolume < 0)
        {
            return; // the device's volume is not known yet
        }
        if (active && m_desiredVolume != 0)
        {
            ESP_LOGI(TRACK_TAG, "Volume was changed while the DJ was muted; leaving it");
        }
        else if (putSpotifyVolume(m_djMutedFrom, m_djMutedDevice))
        {
            ESP_LOGI(TRACK_TAG, "Restored volume %d after the DJ", m_djMutedFrom);
        }
        else if (active)
        {
            return; // try again at the next poll
        }
        else
        {
            ESP_LOGW(TRACK_TAG, "Could not restore volume %d on a device no longer playing",
                     m_djMutedFrom);
        }
    }
    m_djMutedFrom = -1;
    m_djMutedDevice.clear();
}

bool Spotify::putSpotifyVolume(int percent, const std::string& device_id)
{
    m_spotifyClient.put("me/player/volume?volume_percent=" + std::to_string(percent) +
                            "&device_id=" + device_id,
                        "", true);
    const int code = m_spotifyClient.lastStatusCode();
    if (code < 200 || code >= 300)
    {
        return false;
    }
    if (device_id == m_playbackState.device_id)
    {
        m_desiredVolume                = percent;
        m_playbackState.volume_percent = percent;
        m_lastVolumeChangeTimeMs       = getCurrentTimestampMs();
    }
    return true;
}

void Spotify::dropGuess()
{
    if (m_guessedFromUri.empty())
    {
        return;
    }
    ESP_LOGI(TRACK_TAG, "Spotify reports nothing playing; dropped the guessed '%s'",
             m_currentlyPlayingInfo.currentTrack.name.c_str());
    m_guessedFromUri.clear();
    m_confirmDueMs = 0;
    ui_lvgl_lock(-1);
    m_currentlyPlayingInfo.currentTrack = m_trackBeforeGuess;
    m_currentlyPlayingInfo.progress_ms  = m_trackBeforeGuess.duration_ms;
    m_currentlyPlayingInfo.timestamp_ms = getCurrentTimestampMs();
    ui_lvgl_unlock();
    showTrackArt();
}

bool Spotify::trackEndPending()
{
    const TrackInfo& track = m_currentlyPlayingInfo.currentTrack;
    return m_confirmDueMs == 0 && isPlaying() && track.duration_ms > 0 &&
           !track.track_uri.empty() && track.track_uri != m_endHandledUri;
}

uint32_t Spotify::msUntilPoll()
{
    const uint64_t now   = getCurrentTimestampMs();
    const bool     muted = m_djTalking && m_djMutedFrom >= 0;
    uint64_t       due   = m_lastPollMs + (muted ? DJ_POLL_PERIOD_MS : POLL_PERIOD_MS);
    if (m_confirmDueMs != 0)
    {
        due = std::min(due, m_confirmDueMs);
    }
    else if (trackEndPending())
    {
        // A regular poll just before the end would hold the end up, so wait for the end instead.
        const uint64_t endDue = now + std::max(0, m_currentlyPlayingInfo.getRemaining_ms());
        if (due + END_QUIET_MS > endDue)
        {
            due = endDue;
        }
    }
    return due > now ? static_cast<uint32_t>(due - now) : 0;
}

void Spotify::onPollDue()
{
    const uint64_t now = getCurrentTimestampMs();
    if (trackEndPending())
    {
        const int remaining = m_currentlyPlayingInfo.getRemaining_ms();
        if (remaining <= END_WAKE_SLACK_MS)
        {
            m_endHandledUri = m_currentlyPlayingInfo.currentTrack.track_uri;
            if (!guessNextTrack(false))
            {
                // Nothing to guess (repeat, the DJ, an unknown queue): ask a moment after the end.
                m_confirmDueMs = now + CONFIRM_DELAY_MS;
            }
            return;
        }
        if (remaining < END_QUIET_MS)
        {
            return; // woken just before the end; the next wait runs to it
        }
    }
    const uint32_t period = m_djTalking && m_djMutedFrom >= 0 ? DJ_POLL_PERIOD_MS : POLL_PERIOD_MS;
    if (m_confirmDueMs != 0 && now < m_confirmDueMs && now < m_lastPollMs + period)
    {
        return; // woken early by an action; not due yet
    }
    m_confirmDueMs = 0;
    m_lastPollMs   = now;
    updatePlaybackState();
    if (m_queueStale)
    {
        m_queueStale = false;
        requestQueue();
    }
}

std::string Spotify::getNextSongAlbumArtUrl()
{
    if (!m_songQueue.empty())
    {
        return m_songQueue[0]->album_art_url;
    }
    return "";
}
bool Spotify::queueAction(SpotifyAction* action)
{
    if (xQueueSend(m_actionQueue, &action, 0) == pdPASS)
    {
        return true;
    }
    delete action;
    return false;
}
bool Spotify::switchAccount(int slot)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::SwitchAccount, m_verbose};
    action->int_param     = slot;
    return queueAction(action);
}
bool Spotify::removeAccount(int slot)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::RemoveAccount, m_verbose};
    action->int_param     = slot;
    return queueAction(action);
}
bool Spotify::startLinking()
{
    if (!is_wifi_connected())
    {
        // the Spotify task only runs its actions while Wi-Fi is up
        setLinkStatus("", "Connect to Wi-Fi first");
        return false;
    }
    setLinkStatus("", "Starting...");
    return queueAction(new SpotifyAction{SpotifyActionType::StartLinking, m_verbose});
}
bool Spotify::stopLinking()
{
    return queueAction(new SpotifyAction{SpotifyActionType::StopLinking, m_verbose});
}
Spotify::LinkStatus Spotify::linkStatus()
{
    std::lock_guard<std::mutex> lock(m_linkMutex);
    return m_linkStatus;
}
void Spotify::setLinkStatus(const std::string& url, const std::string& message, bool linked)
{
    {
        std::lock_guard<std::mutex> lock(m_linkMutex);
        m_linkStatus = {url, message, linked};
    }
    m_accountsChange++;
}
void Spotify::linkResultCb(void* context, const std::string& code, const std::string& error)
{
    Spotify*       self   = static_cast<Spotify*>(context);
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::FinishLinking, self->m_verbose};
    action->str_param     = error.empty() ? code : "";
    self->queueAction(action);
}
void Spotify::startLink()
{
    esp_netif_ip_info_t ip    = {};
    esp_netif_t*        netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif == nullptr || esp_netif_get_ip_info(netif, &ip) != ESP_OK || ip.ip.addr == 0)
    {
        setLinkStatus("", "Connect to Wi-Fi first");
        return;
    }
    char address[16];
    esp_ip4addr_ntoa(&ip.ip, address, sizeof(address));

    // The state names this knob, so that the page Spotify redirects to can send the phone back
    // here, and carries a random part that keeps other pages from finishing the link.
    char nonce[17];
    snprintf(nonce, sizeof(nonce), "%08lx%08lx", (unsigned long) esp_random(),
             (unsigned long) esp_random());
    m_linkState = std::string(address) + "_" + nonce;

    const std::string authorizeUrl = m_spotifyClient.authorizeUrl(m_linkState);
    if (authorizeUrl.empty())
    {
        setLinkStatus("", "Set the client_id and auth_redirect params first");
        return;
    }
    if (!m_linkServer.start(authorizeUrl, m_linkState, linkResultCb, this))
    {
        setLinkStatus("", "Could not start the link page");
        return;
    }
    const std::string url = "http://" + std::string(address) + "/";
    ESP_LOGI(TAG, "Link an account at %s", url.c_str());
    setLinkStatus(url, LINK_PROMPT);
}
void Spotify::finishLink(const std::string& code)
{
    if (!m_linkServer.isRunning())
    {
        return;
    }
    const std::string url = linkStatus().url;
    if (code.empty())
    {
        setLinkStatus(url, "Spotify did not share the account.\nScan to try again.");
        return;
    }

    setLinkStatus("", "Linking the account...");
    restoreDjVolume();
    const int slot = m_spotifyClient.linkUser(code);
    if (slot == SpotifyClient::LINK_NO_ROOM)
    {
        setLinkStatus(url, "No room for another account.\nRemove one first.");
        return;
    }
    if (slot < 0)
    {
        setLinkStatus(url, "Could not link the account.\nScan to try again.");
        return;
    }

    m_linkServer.stop();
    m_spotifyClient.selectUser(slot);
    loadAccount();
    setLinkStatus("", "", true);
}
void Spotify::loadAccount()
{
    // The new account's cover replaces the old one when it arrives.
    ui_lvgl_lock(-1);
    ui_now_playing_hide_art();
    ui_lvgl_unlock();
    shown_art_url.clear();
    m_nextAlbumArt.clear();
    m_guessedFromUri.clear();
    m_endHandledUri.clear();
    m_confirmDueMs = 0;
    m_djContext    = false;
    m_djTalking    = false;
    m_djMutedFrom  = -1; // restored, or given up, before the account changed
    m_djMutedDevice.clear();

    m_userInfo      = UserInfo{};
    m_playbackState = PlaybackState{};
    ui_lvgl_lock(-1); // the UI task reads the track while it holds the lock
    m_currentlyPlayingInfo = CurrentlyPlayingInfo{};
    ui_lvgl_unlock();
    m_hasActiveDevice = false;
    m_tvActive        = false;
    m_desiredVolume   = -1;
    m_queue.clear();
    m_activePlaylistId.clear();
    ui_lvgl_lock(-1);
    m_devices.clear();
    showDevices();
    ui_lvgl_unlock();

    // These delete their own widgets, taking the UI lock to do it.
    m_songQueue.clear();
    m_playlistItems.clear();
    m_playlists.erase(m_playlists.begin() + 2, m_playlists.end());

    if (m_spotifyClient.hasActiveUser())
    {
        requestUserInfo();
        requestPlaylists();
        requestQueue();
        updateCurrentlyPlaying();
        updatePlaybackState();
    }
    m_accountsChange++;
}
bool Spotify::requestDevices(bool print)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::GetDevices, m_verbose};
    action->int_param     = print;
    return xQueueSend(m_actionQueue, &action, 0) == pdPASS;
}
bool Spotify::transferPlayback(const std::string& device)
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::TransferPlayback, m_verbose};
    action->str_param     = device;
    return xQueueSend(m_actionQueue, &action, 0) == pdPASS;
}
bool Spotify::playOnTv()
{
    SpotifyAction* action = new SpotifyAction{SpotifyActionType::PlayOnTv, m_verbose};
    return xQueueSend(m_actionQueue, &action, 0) == pdPASS;
}
std::string Spotify::TrackInfo::toString()
{
    return "Track: " + name + ", Artist: " + artist + ", Album: " + album;
}
std::string Spotify::CurrentlyPlayingInfo::toString()
{
    return "Currently Playing: " + currentTrack.toString() + ", Context: " + context_uri +
           ", Progress: " + std::to_string(getProgress_ms()) + " ms (" +
           std::to_string(100 * getProgress_percent()) + "%)";
}
std::string Spotify::PlaybackState::toString()
{
    return "Playback State - Playing: " + std::to_string(is_playing) +
           ", Volume: " + std::to_string(volume_percent) + "%" +
           ", Supports_Volume: " + std::to_string(supports_volume) +
           ", Shuffle: " + std::to_string(shuffle_state) + ", Repeat: " + repeat_state +
           ", Device: " + device_name;
}
void Spotify::printStatusString()
{
    printf("%s\n", m_playbackState.toString().c_str());
    printf("%s\n", m_currentlyPlayingInfo.toString().c_str());
}
void Spotify::setLogLevel(esp_log_level_t level)
{
    esp_log_level_set(TAG, level);
    m_spotifyClient.setLogLevel(level);
}

/****************************************************************************/
/************************ SPOTIFY CONSOLE COMMAND ***************************/
/****************************************************************************/
int spotify_cmd(int argc, char** argv);

const char* SPOTIFY_USAGE_STRING = "Spotify command usage:\n"
                                   "  spotify <action> [<arg>]\n"
                                   "    action: 'play', 'pause', 'next', 'previous', 'status', "
                                   "'shuffle', 'update', 'getQueue', 'refreshToken', 'userInfo', "
                                   "'getPlaylists', 'repeat', 'devices', 'tv', 'transfer', "
                                   "'users', 'user', 'removeUser', 'link', 'linkStop', "
                                   "'getAlbumArt', 'getNextAlbumArt', 'guess', 'dj', 'djMute', "
                                   "'queue'\n"
                                   "    arg: device name or ID for 'transfer', account number "
                                   "for 'user' and 'removeUser', track URI for 'queue'\n";
static struct
{
    struct arg_str* action;
    struct arg_str* device;
    struct arg_end* end;
} s_spotify_cmd_args;
static esp_console_cmd_t s_spotify_cmd_struct{
    .command        = "spotify",
    .help           = "Manually run Spotify actions from console",
    .hint           = NULL,
    .func           = &spotify_cmd,
    .argtable       = &s_spotify_cmd_args,
    .func_w_context = NULL,
    .context        = NULL,
};

void spotify_cmd_init()
{
    // s_spotify_cmd_args = (decltype(s_spotify_cmd_args)) calloc(1, sizeof(*s_spotify_cmd_args));
    s_spotify_cmd_args.action =
        arg_str1(NULL, NULL, "<action>",
                 "action: 'play', 'pause', 'next', 'previous', 'status', 'shuffle', 'update', "
                 "'getQueue', 'refreshToken', 'userInfo', 'getPlaylists', 'repeat', 'devices', "
                 "'tv', 'transfer', 'users', 'user', 'removeUser', 'link', 'linkStop', "
                 "'getAlbumArt', 'getNextAlbumArt', 'guess', 'dj', 'djMute', 'queue'");
    s_spotify_cmd_args.device =
        arg_str0(NULL, NULL, "<arg>",
                 "device name or ID for 'transfer', account number for 'user' and 'removeUser', "
                 "track URI for 'queue'");
    s_spotify_cmd_args.end = arg_end(2);

    ESP_ERROR_CHECK(esp_console_cmd_register(&s_spotify_cmd_struct));
}
int spotify_cmd(int argc, char** argv)
{
    int nerrors = arg_parse(argc, argv, (void**) &s_spotify_cmd_args);
    if (nerrors != 0)
    {
        printf(SPOTIFY_USAGE_STRING);
        return 1;
    }

    const char* action = s_spotify_cmd_args.action->sval[0];

    Spotify& sp = Spotify::getInstance();

    bool wasVerbose = sp.isVerbose();
    sp.setVerbose(true);
    if (strcmp(action, "status") == 0)
    {
        sp.printStatusString();
    }
    else if (strcmp(action, "play") == 0)
    {
        sp.play();
    }
    else if (strcmp(action, "pause") == 0)
    {
        sp.pause();
    }
    else if (strcmp(action, "next") == 0)
    {
        sp.next();
    }
    else if (strcmp(action, "previous") == 0)
    {
        sp.previous();
    }
    else if (strcmp(action, "shuffle") == 0)
    {
        sp.toggleShuffle();
    }
    else if (strcmp(action, "getQueue") == 0)
    {
        sp.requestQueue();
    }
    else if (strcmp(action, "update") == 0)
    {
        sp.updateCurrentlyPlaying();
        sp.updatePlaybackState();
    }
    else if (strcmp(action, "refreshToken") == 0)
    {
        sp.refreshToken();
    }
    else if (strcmp(action, "userInfo") == 0)
    {
        sp.requestUserInfo();
    }
    else if (strcmp(action, "getPlaylists") == 0)
    {
        sp.requestPlaylists();
    }
    else if (strcmp(action, "devices") == 0)
    {
        sp.requestDevices(true);
    }
    else if (strcmp(action, "tv") == 0)
    {
        sp.playOnTv();
    }
    else if (strcmp(action, "transfer") == 0)
    {
        if (s_spotify_cmd_args.device->count == 0)
        {
            printf(SPOTIFY_USAGE_STRING);
        }
        else
        {
            sp.transferPlayback(s_spotify_cmd_args.device->sval[0]);
        }
    }
    else if (strcmp(action, "users") == 0)
    {
        const auto accounts = sp.accounts();
        for (const auto& account : accounts)
        {
            printf("%c %d  %s\n", account.active ? '*' : ' ', account.slot + 1,
                   account.name.c_str());
        }
        if (accounts.empty())
        {
            printf("No accounts are linked\n");
        }
    }
    else if (strcmp(action, "user") == 0 || strcmp(action, "removeUser") == 0)
    {
        if (s_spotify_cmd_args.device->count == 0)
        {
            printf(SPOTIFY_USAGE_STRING);
        }
        else if (strcmp(action, "user") == 0)
        {
            sp.switchAccount(atoi(s_spotify_cmd_args.device->sval[0]) - 1);
        }
        else
        {
            sp.removeAccount(atoi(s_spotify_cmd_args.device->sval[0]) - 1);
        }
    }
    else if (strcmp(action, "link") == 0)
    {
        sp.startLinking();
    }
    else if (strcmp(action, "linkStop") == 0)
    {
        sp.stopLinking();
    }
    else if (strcmp(action, "getAlbumArt") == 0)
    {
        sp.getCurrentAlbumArt();
    }
    else if (strcmp(action, "getNextAlbumArt") == 0)
    {
        sp.getNextAlbumArt();
    }
    else if (strcmp(action, "queue") == 0)
    {
        if (s_spotify_cmd_args.device->count == 0)
        {
            printf(SPOTIFY_USAGE_STRING);
        }
        else
        {
            sp.addToQueue(s_spotify_cmd_args.device->sval[0]);
        }
    }
    else if (strcmp(action, "dj") == 0)
    {
        sp.play("", DJ_CONTEXT_URI);
    }
    else if (strcmp(action, "djMute") == 0)
    {
        sp.m_djMuteParam.set(!sp.m_djMuteParam.get());
        printf("Muting the DJ's voice: %s\n", sp.m_djMuteParam.get() ? "on" : "off");
    }
    else if (strcmp(action, "guess") == 0)
    {
        sp.m_guessNextTrack = !sp.m_guessNextTrack;
        printf("Showing the queued track at a track change: %s\n",
               sp.m_guessNextTrack ? "on" : "off");
    }
    else if (strcmp(action, "repeat") == 0)
    {
        // toggle between off, context, track
        std::string new_mode;
        if (sp.m_playbackState.repeat_state == "off")
        {
            new_mode = "context";
        }
        else if (sp.m_playbackState.repeat_state == "context")
        {
            new_mode = "track";
        }
        else
        {
            new_mode = "off";
        }
        sp.setRepeatMode(new_mode);
    }
    else
    {
        printf("Unknown action: %s\n", action);
        printf(SPOTIFY_USAGE_STRING);
    }

    sp.setVerbose(wasVerbose);

    return 0;
}
