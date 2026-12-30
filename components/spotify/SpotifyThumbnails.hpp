/**
 * @file SpotifyThumbnails.hpp
 * @brief Album thumbnails for the song rows of an open playlist
 *
 * Holds the image URL of every song row and a fixed cache of decoded thumbnails in PSRAM. The UI
 * reports which rows are on screen; the Spotify task calls service() between actions, which shows
 * cached thumbnails on those rows and downloads at most one missing image per call over a
 * kept-alive connection to the image CDN, so a playlist action never waits long behind it. A
 * download that gets no answer pauses them all for a while; one the server refuses is not retried.
 */

#ifndef __SPOTIFYTHUMBNAILS_HPP__
#define __SPOTIFYTHUMBNAILS_HPP__

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include <PsramChunks.hpp>
#include "esp_http_client.h"
#include "lvgl.h"

class SpotifyThumbnails
{
public:
    static constexpr int CACHE_SLOTS = 32;

    /** Note the song rows on screen. Safe from any task. Returns whether the window changed. */
    bool setWindow(int first, int last);

    /** Forget every row. Call with the UI lock held. */
    void clear();

    /**
     * Add a row with this image URL (empty for none). Spotify task, UI lock held. Returns false,
     * adding nothing, when PSRAM is full.
     */
    bool addRow(const std::string& url);

    /**
     * Show cached thumbnails on the rows on screen and download one that is missing. Call from
     * the Spotify task without the UI lock. Returns whether rows on screen still lack one.
     */
    bool service();

    /** The thumbnail shown on row, or nullptr when it has none. UI lock held. */
    const lv_img_dsc_t* thumbnail(int row) const;
    /** Print the cache and connection statistics. */
    void printStats() const;

private:
    struct Slot
    {
        std::string  url;
        lv_img_dsc_t dsc{};
        uint32_t     used = 0; ///< Tick of the last use, for least-recently-used eviction
    };
    struct Row
    {
        uint32_t url; ///< Offset in m_urls
        int16_t  slot   = -1;
        bool     failed = false;
    };

    bool allocate();
    int  findSlot(const char* url) const;
    int  chooseVictim(int first, int last) const;
    void assign(int row, int slot);
    enum class Result
    {
        Ok,
        Refused,     ///< The server answered with an error or an unusable image
        Unreachable, ///< No answer: timeout, DNS or connection failure
    };
    Result           download(const std::string& url);
    bool             decode();
    static esp_err_t onHttpEvent(esp_http_client_event_t* event);

    std::array<Slot, CACHE_SLOTS> m_slots;
    ChunkedArray<Row, 1024>       m_rows; ///< One per song row, in 8 KB chunks
    PsramStrings                  m_urls; ///< Image URLs of the rows
    std::atomic<int>              m_first{-1};
    std::atomic<int>              m_last{-1};
    uint32_t                      m_tick = 0;

    uint8_t*                 m_pixels        = nullptr; ///< CACHE_SLOTS thumbnails, in PSRAM
    uint8_t*                 m_decoded       = nullptr; ///< One decoded thumbnail, in PSRAM
    uint8_t*                 m_jpeg          = nullptr; ///< Downloaded image, in PSRAM
    size_t                   m_jpegLen       = 0;
    bool                     m_jpegOverflow  = false;
    esp_http_client_handle_t m_http          = nullptr;
    int64_t                  m_lastUseUs     = 0;
    int64_t                  m_pausedUntilUs = 0; ///< Downloads wait until then after a failure

    uint32_t m_downloads   = 0;
    uint32_t m_failures    = 0;
    uint32_t m_connections = 0;
    int64_t  m_downloadUs  = 0;
};

#endif // __SPOTIFYTHUMBNAILS_HPP__
