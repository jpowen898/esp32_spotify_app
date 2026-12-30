/**
 * @file Spotify.hpp
 * @brief Spotify Web API wrapper class for ESP32 applications
 * @author Parker Owen
 * @date 2025
 *
 * This file contains the Spotify class which provides a high-level interface
 * for interacting with the Spotify Web API on ESP32 devices. It handles
 * playback control, track information, and user interaction with Spotify.
 */

#ifndef __SPOTIFY_HPP__
#define __SPOTIFY_HPP__

#include <SpotifyClient.hpp>
#include <SpotifyLinkServer.hpp>
#include <mutex>
#include <vector>
#include <SpotifyQueueItem.hpp>
#include <SongList.hpp>
#include <SpotifyThumbnails.hpp>
#include <atomic>

using json = nlohmann::json;

/**
 * @class Spotify
 * @brief High-level wrapper for Spotify Web API functionality
 *
 * This singleton class provides a simplified interface for controlling Spotify
 * playback, retrieving track information, and managing playback state on ESP32
 * devices. It abstracts the complexity of the underlying SpotifyClient and
 * provides structured data types for common Spotify operations.
 */
class Spotify
{
private:
    /**
     * @brief Private constructor for singleton pattern
     */
    Spotify();

    /**
     * @brief Private destructor for singleton pattern
     */
    ~Spotify();

public:
    /**
     * @brief Start the Spotify task for handling actions. This should only be called once.
     */
    void start_task();

    /**
     * @struct TrackInfo
     * @brief Contains information about a Spotify track
     */
    struct TrackInfo
    {
        std::string name;            ///< Track name
        std::string artist;          ///< Every artist of the track, comma separated
        std::string album;           ///< Album name
        std::string track_uri;       ///< Spotify URI for the track
        int         duration_ms = 0; ///< Track duration in milliseconds
        std::string art_url;         ///< URL of the track's album art image

        /**
         * @brief Convert track information to string representation
         * @return String containing formatted track information
         */
        std::string toString();
    };
    /**
     * @struct AlbumArt
     * @brief Contains album art data and dimensions
     */
    struct AlbumArt
    {
        std::unique_ptr<std::string> data;   ///< Raw RGB565 album art image data
        uint16_t                     width;  ///< Image width in pixels
        uint16_t                     height; ///< Image height in pixels
        std::string                  url;    ///< URL of the album art image

        AlbumArt() : width(0), height(0) {}

        bool isValid() const
        {
            return data && !data->empty() && width > 0 && height > 0;
        }
        void clear()
        {
            data.reset();
            width  = 0;
            height = 0;
            url.clear();
        }
    };

    /**
     * @struct CurrentlyPlayingInfo
     * @brief Contains information about the currently playing track and playback progress
     */
    struct CurrentlyPlayingInfo
    {
        TrackInfo   currentTrack;     ///< Information about the currently playing track
        std::string context_uri;      ///< URI of the context (playlist, album, etc.) being played
        int         progress_ms  = 0; ///< Playback progress in milliseconds at timestamp
        uint64_t    timestamp_ms = 0; ///< Timestamp when progress was last updated
        AlbumArt    album_art;        ///< Album art for the currently playing track

        /**
         * @brief Get current playback progress accounting for elapsed time
         * @return Current progress in milliseconds
         */
        int getProgress_ms();

        /**
         * @brief Get current playback progress accounting for elapsed time
         * @return Current progress in milliseconds
         */
        int getRemaining_ms();

        /**
         * @brief Get current playback progress as percentage
         * @return Progress as percentage (0-100)
         */
        float getProgress_percent();

        /**
         * @brief Convert currently playing info to string representation
         * @return String containing formatted playback information
         */
        std::string toString();
    };
    /**
     * @struct PlaybackState
     * @brief Contains information about the current playback state and device
     */
    struct PlaybackState
    {
        bool        is_playing;    ///< Whether playback is currently active
        bool        shuffle_state; ///< Whether shuffle mode is enabled
        bool        smart_shuffle; ///< Whether Smart Shuffle is on; only the Spotify app can set it
        std::string repeat_state;  ///< Repeat mode ("off", "context", "track")
        int         volume_percent;  ///< Current volume level (0-100)
        bool        supports_volume; ///< Whether the device supports volume control
        std::string device_name;     ///< Name of the active playback device
        std::string device_id;       ///< ID of the active playback device
        std::string device_type;     ///< Type of the active playback device ("TV", "Speaker", ...)

        /**
         * @brief Convert playback state to string representation
         * @return String containing formatted playback state information
         */
        std::string toString();
    };

    /**
     * @struct UserInfo
     * @brief Contains information about the Spotify user
     */
    struct UserInfo
    {
        std::string display_name; ///< User's display name
        std::string user_id;      ///< User's Spotify ID
    };

    /**
     * @struct DeviceInfo
     * @brief A Spotify Connect device that playback can be moved to
     */
    struct DeviceInfo
    {
        std::string id;                ///< Spotify device ID
        std::string name;              ///< Device name shown in Spotify
        std::string type;              ///< Device type ("TV", "Speaker", "Smartphone", ...)
        bool        is_active = false; ///< Whether this is the device that is playing
    };

    /**
     * @brief Get the singleton instance of the Spotify class
     * @return Reference to the singleton Spotify instance
     */
    static Spotify& getInstance()
    {
        static Spotify instance;
        return instance;
    }

    /**
     * @brief Check if music is currently playing
     * @return true if music is playing, false otherwise
     */
    bool isPlaying();

    /**
     * @brief Start or resume playback
     * @return true if successful, false otherwise
     */
    bool play(std::string song_uri = "", std::string context_uri = "");

    /**
     * @brief Pause playback
     * @return true if successful, false otherwise
     */
    bool pause();

    /**
     * @brief Skip to the next track
     * @return true if successful, false otherwise
     */
    bool next();

    /**
     * @brief Skip to the previous track
     * @return true if successful, false otherwise
     */
    bool previous();

    /**
     * @brief Seek to a specific position in the currently playing track
     * @param position_ms Position in milliseconds to seek to
     * @return true if successful, false otherwise
     */
    bool seek(int position_ms);

    static constexpr int VOLUME_STEP = 2; ///< Spotify volume change of one knob detent, in percent

    /**
     * @brief Change the volume by one knob detent. While the TV is active or nothing is playing,
     * this steps the Cast receiver set by volume_ip; otherwise it changes the Spotify volume.
     * @param volumeDiff Spotify volume change in percent; its sign picks the Cast step direction
     * @return true if successful, false otherwise
     */
    bool changeVolume(int volumeDiff);

    /**
     * @brief Get the volume the knob controls: the Cast receiver's while the knob drives it,
     * otherwise the Spotify volume.
     * @return Volume in percent, or -1 while it is unknown or the device has no volume control
     */
    int knobVolume();

    /**
     * @brief Get the size of one knob detent of the volume the knob controls
     * @return Step in percent
     */
    int knobVolumeStep();

    /**
     * @brief Set the volume the knob controls to an absolute level
     * @param percent Volume level (0-100)
     * @return true if successful, false otherwise
     */
    bool setKnobVolume(int percent);

    /**
     * @brief Set the playback volume
     * @param volume Volume level (0-100)
     * @return true if successful, false otherwise
     */
    bool setVolume(int volume);

    /**
     * @brief Get the name of the currently playing track
     * @return String containing the current track name
     */
    std::string getCurrentTrack();

    /**
     * @brief Get the current playback progress in milliseconds
     * @return Current progress in milliseconds
     */
    int getTrackProgress_ms();

    /**
     * @brief Toggle shuffle mode on/off
     * @return true if successful, false otherwise
     */
    bool toggleShuffle();

    /**
     * @brief Turn shuffle mode on or off. The request is sent later by the Spotify task;
     * shuffleChangePending() and shuffleFailureCount() tell how it went.
     * @return true if the request was queued
     */
    bool setShuffle(bool on);

    /// True while a setShuffle() request has not been answered yet
    bool shuffleChangePending() const
    {
        return m_shufflePending > 0;
    }

    /// Number of setShuffle() requests that Spotify refused or that never reached it
    int shuffleFailureCount() const
    {
        return m_shuffleFailures;
    }

    /**
     * @brief Set the repeat mode
     * @param mode Repeat mode ("off", "context", "track")
     * @return true if successful, false otherwise
     */
    bool setRepeatMode(const std::string& mode);

    /**
     * @brief Add a track to the playback queue
     * @param uri Track URI to add to queue
     * @return true if successful, false otherwise
     */
    bool addToQueue(std::string uri);

    /**
     * @brief Request recently played tracks
     * @param index Starting index for the request
     * @param limit Maximum number of tracks to retrieve
     * @return true if successful, false otherwise
     */
    bool requestRecentlyPlayed(size_t index = 0, size_t limit = 100);

    /**
     * @brief Request the current playback queue
     * @return true if successful, false otherwise
     */
    bool requestQueue();

    /**
     * @brief Reload the playlist list: all of the account's playlists, a page per action, with
     * Liked Songs and Recently Played first and the most recently used playlists after them
     * @return true if the action was queued
     */
    bool requestPlaylists();

    /**
     * @brief Reload the playlist list if the last load failed or is old. Call with the UI lock
     * held, when the Playlists screen is shown.
     */
    void playlistsShown();

    /**
     * @brief Make playlist row the open playlist and start loading its songs. Call with the UI
     * lock held, after ui_songs_clear(), as the Playlists screen does when a row is tapped.
     * @return true if the action was queued
     */
    bool openPlaylist(int row);

    /**
     * @brief Load the next page of songs of the open playlist
     * @return true if the action was queued
     */
    bool loadMoreSongs();

    /**
     * @brief Play song row of the open playlist, in the playlist. Call with the UI lock held.
     */
    bool playSong(int row);

    /**
     * @brief Add song row of the open playlist to the queue. Call with the UI lock held.
     */
    bool queueSong(int row);

    /**
     * @brief Play the open playlist from its first song, or shuffled from a random loaded one,
     * switching shuffle to match. Call with the UI lock held.
     * @return false if there is nothing to play, as for an empty Recently Played list
     */
    bool playOpenPlaylist(bool shuffle);

    /**
     * @brief Add the first loaded songs of the open playlist to the queue, one action per song
     * behind any other action. UI lock held.
     * @return false while an earlier call is still adding songs
     */
    bool queueOpenPlaylist();

    /**
     * @brief Note which song rows are on screen, so their thumbnails get loaded. Any task.
     */
    void setVisibleSongs(int first, int last);

    /**
     * @brief The title and artist of loaded song index of the open playlist, for the song list.
     * Call with the UI lock held; the strings stay valid until the lock is released.
     */
    bool songText(int index, const char** name, const char** artist) const;

    /**
     * @brief The thumbnail of loaded song index, or nullptr when it has none yet. UI lock held.
     */
    const lv_img_dsc_t* songThumbnail(int index) const;

    /**
     * @brief Print the playlist rows in screen order, or the loaded songs of the open playlist
     */
    void printPlaylists();
    void printSongs();

    /**
     * @brief GET a Web API path, such as "me/playlists?limit=1", and log the raw reply
     */
    bool apiGet(const std::string& path);

    /**
     * @brief Update the currently playing track information
     * @return true if successful, false otherwise
     */
    bool updateCurrentlyPlaying();

    /**
     * @brief Update the playback state information
     * @return true if successful, false otherwise
     */
    bool updatePlaybackState();

    /**
     * @brief Queue a refresh of the Spotify API access token
     * @return true if the action was queued
     */
    bool refreshToken();

    /**
     * @brief Request user information
     * @return true if successful, false otherwise
     */
    bool requestUserInfo();

    /**
     * @brief Request the available Spotify Connect devices and refresh the Devices screen
     * @param print Also print the device list to the console
     * @return true if successful, false otherwise
     */
    bool requestDevices(bool print = false);

    /**
     * @brief Move playback to a device and start playing there
     * @param device Device ID or device name
     * @return true if successful, false otherwise
     */
    bool transferPlayback(const std::string& device);

    /**
     * @brief Start playing on the TV, waking it and opening its Spotify app first if needed.
     * The TV is the device named by the tv_name param, or the first device of type TV.
     * @return true if successful, false otherwise
     */
    bool playOnTv();

    /**
     * @brief Act on a tap on a Devices screen row. Call with the UI lock held.
     * @param row Index of the tapped row
     */
    void selectDeviceRow(int row);

    /// What the Accounts screen shows while an account is being linked
    struct LinkStatus
    {
        std::string url;            ///< Address to show as a QR code; empty when there is none
        std::string message;        ///< Line of text under the QR code
        bool        linked = false; ///< The account was linked and is now the active one
    };

    /**
     * @brief List the linked accounts. Safe to call from any task.
     */
    std::vector<SpotifyClient::Account> accounts()
    {
        return m_spotifyClient.accounts();
    }

    /**
     * @brief Counter that moves whenever the accounts or the link status change
     */
    uint32_t accountsChangeCount() const
    {
        return m_accountsChange;
    }

    /**
     * @brief Use another linked account
     * @param slot Account slot, as listed by accounts()
     * @return true if successful, false otherwise
     */
    bool switchAccount(int slot);

    /**
     * @brief Forget a linked account
     * @param slot Account slot, as listed by accounts()
     * @return true if successful, false otherwise
     */
    bool removeAccount(int slot);

    /**
     * @brief Start serving the page a phone opens to link a Spotify account.
     * Follow the progress with linkStatus().
     * @return true if successful, false otherwise
     */
    bool startLinking();

    /**
     * @brief Stop serving the link page
     * @return true if successful, false otherwise
     */
    bool stopLinking();

    LinkStatus linkStatus();

    /**
     * @brief Print current status information to console
     */
    void printStatusString();

    /**
     * @brief Set the logging level for Spotify operations
     * @param level ESP-IDF log level to set
     */
    void setLogLevel(esp_log_level_t level);

    /**
     * @brief Get the current playback state information
     * @return Reference to the current PlaybackState structure
     */
    PlaybackState& getPlaybackState()
    {
        return m_playbackState;
    }

    /**
     * @brief Get the currently playing track information
     * @return Reference to the CurrentlyPlayingInfo structure
     */
    CurrentlyPlayingInfo& getCurrentlyPlayingInfo()
    {
        return m_currentlyPlayingInfo;
    }

    /**
     * @brief Verbose mode means all queued actions will log detailed information
     * @return True if verbose mode is enabled, false otherwise
     */
    bool isVerbose() const
    {
        return m_verbose;
    }

    /**
     * @brief Verbose mode means all queued actions will log detailed information
     * @param verbose True to enable verbose mode, false to disable
     */
    void setVerbose(bool verbose)
    {
        m_verbose = verbose;
    }

    /**
     * @brief Get the album art URL for the currently playing track (deprecated)
     * @return true if successful
     */
    bool getAlbumArt();

    /**
     * @brief Get and display album art for current track
     * @return true if successful
     */
    bool getCurrentAlbumArt();

    /**
     * @brief Get and cache album art for next track
     * @return true if successful
     */
    bool getNextAlbumArt();

private:
    const char*    TAG = "Spotify"; ///< Log tag for ESP-IDF logging
    UserInfo       m_userInfo;
    SpotifyClient& m_spotifyClient =
        SpotifyClient::getInstance();              ///< Reference to the underlying Spotify client
    PlaybackState          m_playbackState;        ///< Current playback state information
    CurrentlyPlayingInfo   m_currentlyPlayingInfo; ///< Currently playing track information
    std::vector<TrackInfo> m_queue;                ///< Current playback queue
    std::vector<TrackInfo> m_recentlyPlayed;       ///< Recently played tracks
    bool                   m_verbose = false;      ///< Whether to log detailed information
    std::vector<std::unique_ptr<SpotifyQueueItem>> m_songQueue;
    std::string                                    m_activePlaylistId;

    struct PlaylistInfo
    {
        std::string name;
        std::string id;  ///< Playlist ID, or a spotify:collection: name for the built-in rows
        std::string uri; ///< Context URI to play it in; empty when there is none
    };
    struct SongInfo
    {
        std::string name;
        std::string artist;
        std::string uri;
        int         position = -1; ///< Index in a playlist, counting removed tracks; -1 elsewhere
    };
    ///< Playlist rows in screen order; written by the Spotify task under the UI lock
    std::vector<PlaylistInfo> m_playlists;
    std::vector<PlaylistInfo> m_libraryPlaylists; ///< The account's playlists in library order
    std::vector<PlaylistInfo> m_loadingPlaylists; ///< Pages of a reload that has not finished
    std::vector<std::string>  m_recentContexts;   ///< Playlist URIs, most recently used first
    uint32_t                  m_playlistsGeneration = 0; ///< Drops pages of an older reload
    std::atomic<bool>         m_playlistsLoading{false};
    std::atomic<bool>         m_playlistsComplete{false};     ///< The last reload got every page
    std::atomic<int64_t>      m_playlistsLoadedUs{0};         ///< When the last reload finished
    bool                      m_playlistsDeferred    = false; ///< Rows wait for the screen to close
    int                       m_playlistsRetryOffset = -1;    ///< Page to fetch again, or -1
    int                       m_playlistsRetries     = 0;
    int64_t                   m_playlistsRetryAtUs   = 0;
    ///< Open playlist state below is written under the UI lock: openPlaylist() resets it
    std::string      m_openPlaylistId; ///< ID of the playlist the songs belong to
    SongList         m_songs;
    int              m_songsNextOffset = 0; ///< API offset of the next page
    bool             m_songsMore       = false;
    std::atomic<int> m_shufflePending{0};      ///< setShuffle() requests not yet answered
    std::atomic<int> m_shuffleFailures{0};     ///< Value of shuffleFailureCount()
    int64_t          m_shuffleHoldUntilUs = 0; ///< Until then a shuffle change just made is trusted
    std::atomic<bool>     m_queueingSongs{false};     ///< QueueSongs actions are adding a playlist
    std::atomic<uint32_t> m_songsGeneration{0};       ///< Bumped each time a playlist is opened
    uint32_t              m_songsRetryGeneration = 0; ///< Playlist the retry state belongs to
    int                   m_songsRetries         = 0;
    int64_t               m_songsRetryAtUs       = 0; ///< When to fetch a failed page again, or 0
    SpotifyThumbnails     m_thumbnails;
    std::atomic<bool>     m_thumbnailsWake{false}; ///< A ShowThumbnails action is queued
    bool                  m_thumbnailsPending = false;

    void fetchPlaylistsPage(int offset, uint32_t generation, bool verbose);
    void fetchRecentContexts();
    void showPlaylists();
    void fetchSongsPage(uint32_t generation);
    /// Set the time of the next retry after a failed request; false once retries are used up.
    bool scheduleRetry(int& retries, int64_t& atUs);
    void retryFailedPages();
    /// Play the loaded songs from row on as a plain track list, for a list with no context.
    bool playSongList(int row);
    /// Play a song of the open playlist in its context, by position where it has one.
    bool playInOpenPlaylist(const SongList::Song& song);
    void notePlaylistUsed(const std::string& context_uri);

    AlbumArt m_nextAlbumArt; ///< Album art for the next track (pre-loaded for caching)

    std::atomic<bool> m_guessNextTrack{true}; ///< Show the queued track as soon as one ends
    std::string       m_guessedFromUri;    ///< Track the knob moved on from, until Spotify confirms
    uint64_t          m_guessedAtMs   = 0; ///< When the knob moved on
    bool              m_guessedBySkip = false; ///< The guess followed a skip, not a track end
    std::string       m_endHandledUri;    ///< Track whose expected end has already been acted on
    uint64_t          m_lastPollMs   = 0; ///< When the playing track was last asked for
    uint64_t          m_confirmDueMs = 0; ///< When to ask again after a guess; 0 when none
    TrackInfo         m_trackBeforeGuess; ///< Shown again if a guess is dropped unconfirmed
    std::string       m_artPendingUrl;    ///< Album art queued for download
    std::string       m_artFailedUrl;     ///< Album art that failed; not retried for this track
    bool m_queueStale = false;            ///< Songs were queued; refresh the queue at the next poll

    params::Param<bool> m_djMuteParam = {"dj_mute", true}; ///< Silence the AI DJ's voice
    bool                m_djContext   = false; ///< The latest report named the DJ as the context
    bool                m_djTalking   = false; ///< The DJ is talking between tracks
    int                 m_djMutedFrom = -1;    ///< Volume before the DJ was muted, or -1
    bool                m_djMutedCast = false; ///< The mute went to the Cast receiver
    std::string         m_djMutedDevice;       ///< Spotify device the mute went to otherwise

    std::atomic<bool> m_volumeCmdInProgress{false};
    std::atomic<int>  m_desiredVolume{-1};
    uint64_t          m_lastVolumeChangeTimeMs = 0;

    SpotifyLinkServer     m_linkServer;        ///< Serves the link page while linking
    std::string           m_linkState;         ///< State value of the linking in progress
    std::mutex            m_linkMutex;         ///< Guards m_linkStatus
    LinkStatus            m_linkStatus;        ///< Linking progress for the Accounts screen
    std::atomic<uint32_t> m_accountsChange{0}; ///< See accountsChangeCount()

    ///< Spotify device name of the TV; when empty the first device of type TV is used
    params::Param<std::string> m_tvNameParam = {"tv_name", ""};
    ///< Address of the TV's Cast receiver, used to wake it and open its Spotify app
    params::Param<std::string> m_tvIpParam = {"tv_ip", ""};
    std::string                m_tvName; ///< Copy of tv_name, fixed once the task starts
    std::string                m_tvIp;   ///< Copy of tv_ip, fixed once the task starts

    std::vector<DeviceInfo> m_devices; ///< Available devices; written under the UI lock
    bool                    m_devicesShown = false; ///< Whether the Devices screen has been filled
    int                     m_tvRow        = -1;    ///< Devices screen row that wakes the TV, or -1
    bool                    m_hasActiveDevice = false; ///< Whether Spotify reports an active device
    bool                    m_tvActive        = false; ///< Whether the active device is the TV
    std::atomic<bool>       m_knobDrivesCast{true};    ///< Knob volume goes to the Cast receiver
    std::string             m_status;             ///< Message shown in place of the device name
    uint64_t                m_statusExpiryMs = 0; ///< When m_status expires (0 = when replaced)
    std::string             m_chipText;           ///< Text currently on the device chip

    friend class SpotifyQueueItem;

    /**
     * @brief Get current system timestamp in milliseconds
     * @return Current timestamp in milliseconds since system start
     */
    static uint64_t getCurrentTimestampMs()
    {
        return xTaskGetTickCount() * portTICK_PERIOD_MS;
    }

    /**
     * @brief Calculate elapsed time in milliseconds since a given start time
     * @param startTimeMs Start time in milliseconds
     * @return Elapsed time in milliseconds
     */
    static uint64_t timeElapsedMs(uint64_t startTimeMs)
    {
        return getCurrentTimestampMs() - startTimeMs;
    }

    friend int spotify_cmd(int    argc,
                           char** argv); ///< Allow console command access to private members

    /**
     * @brief Queue a volume set action. This will automatically use the desired volume.
     * @return True if the action was successfully queued, false otherwise
     */
    bool queueSetVolume();

    // The helpers below make blocking Spotify API calls and only run in the Spotify task.

    /**
     * @brief Fetch the playback state, including which device is active
     * @return true if the state was updated, false otherwise
     */
    bool fetchPlaybackState();

    /**
     * @brief Fetch the available devices into m_devices and refresh the Devices screen
     * @return true if the list was updated, false otherwise
     */
    bool fetchDevices(bool print = false);

    /**
     * @brief Drop what is known about the previous account and fetch the active account's data
     */
    void loadAccount();

    /// Start the link server and publish its address for the QR code.
    void startLink();

    /// Finish linking with the authorization code the phone brought back; empty means refused.
    void finishLink(const std::string& code);

    void setLinkStatus(const std::string& url, const std::string& message, bool linked = false);

    static void linkResultCb(void* context, const std::string& code, const std::string& error);

    /**
     * @brief Move playback to a device and confirm that it started, nudging it if it did not
     * @return true once the device is active and playing
     */
    bool startPlaybackOn(const std::string& device_id);

    void transferTo(const std::string& device);
    void startOnTv();

    /**
     * @brief Open Spotify on the TV over Cast, which also wakes it, when the TV is in standby or
     * is not listed by Spotify
     * @param listed Whether Spotify lists the TV; a listed TV that is awake is left alone
     * @return true if Spotify was opened on the TV, so its entry in the device list may be new
     */
    bool wakeTv(bool listed);

    bool        findDevice(const std::string& device, std::string& id, std::string& name);
    std::string findTvId();
    bool        isTv(const std::string& name, const std::string& type) const;
    std::string tvLabel() const;

    /**
     * @brief React to a change of active device: pick where knob volume goes, refresh the chip
     */
    void onDeviceStateUpdated();

    /**
     * @brief Show a message on the device chip in place of the device name
     * @param hold_ms How long to show it; 0 keeps it until the next setStatus call
     */
    void setStatus(const std::string& text, uint32_t hold_ms = 0);
    void reportIfUnanswered(const char* what);
    void updateDeviceChip();
    void showDevices();

    /**
     * @brief Display the current album art on the UI
     */
    void displayCurrentAlbumArt();

    /**
     * @brief Show the art of the playing track: the pre-loaded next art if it matches, else a
     * download. The image is hidden or pointed at new pixels before any pixels are freed.
     */
    void showTrackArt();

    /// Take a currently-playing response, reconciling it with a guessed track change.
    void applyCurrentlyPlaying(const json& resp);

    /**
     * @brief Show the first queue item as playing, ahead of Spotify's report of the change
     * @param bySkip The change follows a skip rather than the end of the current track
     * @return true if the knob moved on; Spotify is asked to confirm shortly after
     */
    bool guessNextTrack(bool bySkip);

    /// Show the AI DJ as playing while it talks between tracks, muting it if dj_mute is set.
    void onDjTalking();

    /// Note that the DJ is not talking, and put back the volume its mute took away.
    void endDjTalk();

    /// Turn the knob's volume channel (Cast receiver or Spotify device) to 0, saving the level.
    void muteForDj();

    /**
     * @brief Put the saved level back on the channel the DJ mute went to, unless the volume was
     * changed there since. Kept for a later try while that channel cannot be reached.
     */
    void restoreDjVolume();

    /// Set a Spotify device's volume now, from the Spotify task. Returns true on success.
    bool putSpotifyVolume(int percent, const std::string& device_id);

    /// Forget a guessed track change that Spotify will not confirm, showing the track before it.
    void dropGuess();

    /// Whether the playing track's expected end is still to be acted on.
    bool trackEndPending();

    /// How long the task may wait for an action before the playing track is due to be polled.
    uint32_t msUntilPoll();

    /// Poll the playback state and playing track, or act on the end of the current track.
    void onPollDue();

    /**
     * @brief Get next song's album art URL from the queue
     * @return URL of next song's album art, empty if not available
     */
    std::string getNextSongAlbumArtUrl();

    /**
     * @brief Decode JPEG image data to RGB565 format
     * @param jpeg_data Input JPEG image data
     * @param width Output image width in pixels
     * @param height Output image height in pixels
     * @return Unique pointer to decoded RGB565 image data string
     */
    std::unique_ptr<std::string> decodeJpegToRgb565(const std::string& jpeg_data, uint16_t& width,
                                                    uint16_t& height);

    /**
     * @brief Download and decode album art from a given URL
     * @param url URL of the album art image
     * @return Unique pointer to AlbumArt structure containing decoded image data
     */
    std::unique_ptr<Spotify::AlbumArt> downloadAndDecodeAlbumArt(const std::string& url);

    /**
     * @brief Main task function that processes Spotify actions from the queue
     *
     * This function runs in a separate FreeRTOS task and continuously processes
     * Spotify actions from the action queue. It handles API calls asynchronously
     * to prevent blocking the main application thread.
     */
    void task();

    TaskHandle_t m_task = NULL; ///< Handle to the FreeRTOS task for processing Spotify actions
    QueueHandle_t
        m_actionQueue; ///< Queue for storing Spotify actions to be processed asynchronously

    /**
     * @enum SpotifyActionType
     * @brief Enumeration of all supported Spotify action types
     *
     * This enum defines the different types of actions that can be queued
     * and processed asynchronously by the Spotify task. Each action type
     * corresponds to a specific Spotify Web API operation.
     */
    enum class SpotifyActionType
    {
        None,                   ///< No action (default/invalid state)
        Play,                   ///< Start or resume playback
        Pause,                  ///< Pause current playback
        Next,                   ///< Skip to next track
        Previous,               ///< Skip to previous track
        Seek,                   ///< Seek to a specific position in the currently playing track
        SetVolume,              ///< Change playback volume
        SetShuffle,             ///< Turn shuffle mode on or off (int_param)
        SetRepeatMode,          ///< Set repeat mode
        UpdateCurrentlyPlaying, ///< Refresh currently playing track information
        UpdatePlaybackState,    ///< Refresh playback state information
        GetQueue,               ///< Get current playback queue
        GetPlaylists,           ///< Get user's playlists
        GetPlaylist,            ///< Get a page of songs of the open playlist
        ShowThumbnails,         ///< Load the thumbnails of the song rows on screen
        ApiGet,                 ///< GET a Web API path and log the reply (console)
        GetUserInfo,            ///< Get user information
        AddToQueue,             ///< Add a track to the playback queue
        QueueSongs,             ///< Add the first of a list of tracks to the queue, then the rest
        GetDevices,             ///< Get the available playback devices
        TransferPlayback,       ///< Move playback to another device
        PlayOnTv,               ///< Start playing on the TV, waking it if needed
        SwitchAccount,          ///< Use another linked account
        RemoveAccount,          ///< Forget a linked account
        StartLinking,           ///< Start serving the account link page
        StopLinking,            ///< Stop serving the account link page
        FinishLinking,          ///< Link the account an authorization code belongs to
        GetAlbumArt,            ///< Get album art for the currently playing track
        GetCurrentAlbumArt,     ///< Get and display album art for current track
        GetNextAlbumArt,        ///< Get and cache album art for next track
        RefreshToken            ///< Refresh the access token
    };

    /**
     * @struct SpotifyAction
     * @brief Container for a Spotify action with parameters
     *
     * This structure represents a single action to be executed by the Spotify
     * task. It contains the action type and optional parameters that may be
     * required for specific actions (e.g., volume level, repeat mode).
     */
    struct SpotifyAction
    {
        SpotifyAction() : type(SpotifyActionType::None), int_param(0), int_param2(0), verbose(false)
        {
        }
        SpotifyAction(SpotifyActionType type, bool verbose)
            : type{type}, int_param{0}, int_param2{0}, verbose{verbose}
        {
        }
        SpotifyActionType type;            ///< The type of action to perform
        std::string       str_param;       ///< String parameter (used for repeat mode, etc.)
        std::string       context_uri;     ///< Context URI for play action
        std::string       song_uri;        ///< Song URI for play action
        int               position = -1;   ///< Play action: track index in context_uri, or -1
        int               int_param;       ///< Integer parameter (used for volume level, etc.)
        int               int_param2;      ///< Integer parameter (used for volume level, etc.)
        bool              verbose = false; ///< Whether to log detailed action information

        /**
         * @brief Convert action type to human-readable string
         * @return C-string representation of the action type
         */
        const char* actionToString() const
        {
            switch (type)
            {
                case SpotifyActionType::None:
                    return "None";
                case SpotifyActionType::Play:
                    return "Play";
                case SpotifyActionType::Pause:
                    return "Pause";
                case SpotifyActionType::Next:
                    return "Next";
                case SpotifyActionType::Previous:
                    return "Previous";
                case SpotifyActionType::SetVolume:
                    return "SetVolume";
                case SpotifyActionType::Seek:
                    return "Seek";
                case SpotifyActionType::SetShuffle:
                    return "SetShuffle";
                case SpotifyActionType::SetRepeatMode:
                    return "SetRepeatMode";
                case SpotifyActionType::UpdateCurrentlyPlaying:
                    return "UpdateCurrentlyPlaying";
                case SpotifyActionType::UpdatePlaybackState:
                    return "UpdatePlaybackState";
                case SpotifyActionType::GetQueue:
                    return "GetQueue";
                case SpotifyActionType::GetPlaylists:
                    return "GetPlaylists";
                case SpotifyActionType::GetPlaylist:
                    return "GetPlaylist";
                case SpotifyActionType::ShowThumbnails:
                    return "ShowThumbnails";
                case SpotifyActionType::ApiGet:
                    return "ApiGet";
                case SpotifyActionType::GetUserInfo:
                    return "GetUserInfo";
                case SpotifyActionType::AddToQueue:
                    return "AddToQueue";
                case SpotifyActionType::QueueSongs:
                    return "QueueSongs";
                case SpotifyActionType::GetDevices:
                    return "GetDevices";
                case SpotifyActionType::TransferPlayback:
                    return "TransferPlayback";
                case SpotifyActionType::PlayOnTv:
                    return "PlayOnTv";
                case SpotifyActionType::SwitchAccount:
                    return "SwitchAccount";
                case SpotifyActionType::RemoveAccount:
                    return "RemoveAccount";
                case SpotifyActionType::StartLinking:
                    return "StartLinking";
                case SpotifyActionType::StopLinking:
                    return "StopLinking";
                case SpotifyActionType::FinishLinking:
                    return "FinishLinking";
                case SpotifyActionType::GetAlbumArt:
                    return "GetAlbumArt";
                case SpotifyActionType::GetCurrentAlbumArt:
                    return "GetCurrentAlbumArt";
                case SpotifyActionType::GetNextAlbumArt:
                    return "GetNextAlbumArt";
                case SpotifyActionType::RefreshToken:
                    return "RefreshToken";
                default:
                    return "Unknown";
            }
        }

        /**
         * @brief Convert the entire action to a formatted string representation
         * @return String containing action type and all parameters for debugging/logging
         */
        std::string toString()
        {
            return "Action Type: " + std::string(actionToString());
        }
    };

    /// Queue an action for the Spotify task, which takes ownership of it.
    bool queueAction(SpotifyAction* action);
};

#endif // __SPOTIFY_HPP__
