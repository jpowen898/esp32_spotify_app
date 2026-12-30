/**
 * @file SpotifyThumbnails.cpp
 * @brief Album thumbnails for the song rows of an open playlist
 */

#include <SpotifyThumbnails.hpp>
#include <cinttypes>
#include <cstring>
#include "display_init.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ui_playlists.h"

namespace
{
const char*       TAG             = "Thumbnails";
constexpr int     THUMB_BYTES     = UI_THUMB_SIZE * UI_THUMB_SIZE * 2; // RGB565
constexpr int     MAX_JPEG_BYTES  = 32 * 1024; ///< Spotify's 64 px album images are 2 to 5 KB
constexpr int     HTTP_TIMEOUT_MS = 3000;      ///< Covers a new TLS connection, about 750 ms
constexpr int64_t IDLE_CLOSE_US   = 30 * 1000 * 1000; ///< Drop the CDN connection after this
constexpr int64_t STALE_FAIL_US   = 1000 * 1000; ///< A closed connection fails faster than this
constexpr int64_t PAUSE_US        = 30 * 1000 * 1000; ///< No downloads this long after a failed one
} // namespace

bool SpotifyThumbnails::setWindow(int first, int last)
{
    const bool changed = m_first.exchange(first) != first;
    return m_last.exchange(last) != last || changed;
}

void SpotifyThumbnails::clear()
{
    m_rows.clear();
    m_urls.clear();
    m_first = -1;
    m_last  = -1;
}

bool SpotifyThumbnails::addRow(const std::string& url)
{
    Row row;
    return m_urls.add(url, &row.url) && m_rows.push_back(row);
}

const lv_img_dsc_t* SpotifyThumbnails::thumbnail(int row) const
{
    if (row < 0 || row >= static_cast<int>(m_rows.size()) || m_rows[row].slot < 0)
        return nullptr;
    return &m_slots[m_rows[row].slot].dsc;
}

bool SpotifyThumbnails::allocate()
{
    if (m_pixels)
        return true;
    // Explicitly PSRAM: blocks this small would otherwise come from scarce internal RAM.
    m_pixels  = (uint8_t*) heap_caps_malloc(CACHE_SLOTS * THUMB_BYTES, MALLOC_CAP_SPIRAM);
    m_decoded = (uint8_t*) heap_caps_aligned_alloc(16, THUMB_BYTES, MALLOC_CAP_SPIRAM);
    m_jpeg    = (uint8_t*) heap_caps_malloc(MAX_JPEG_BYTES, MALLOC_CAP_SPIRAM);
    if (!m_pixels || !m_decoded || !m_jpeg)
    {
        ESP_LOGE(TAG, "No PSRAM for the thumbnail cache");
        heap_caps_free(m_pixels);
        heap_caps_free(m_decoded);
        heap_caps_free(m_jpeg);
        m_pixels = m_decoded = m_jpeg = nullptr;
        return false;
    }
    for (int i = 0; i < CACHE_SLOTS; i++)
    {
        lv_img_dsc_t& dsc = m_slots[i].dsc;
        dsc.header.cf     = LV_IMG_CF_TRUE_COLOR;
        dsc.header.w      = UI_THUMB_SIZE;
        dsc.header.h      = UI_THUMB_SIZE;
        dsc.data_size     = THUMB_BYTES;
        dsc.data          = m_pixels + i * THUMB_BYTES;
    }
    return true;
}

int SpotifyThumbnails::findSlot(const char* url) const
{
    for (int i = 0; i < CACHE_SLOTS; i++)
    {
        if (m_slots[i].url == url)
            return i;
    }
    return -1;
}

int SpotifyThumbnails::chooseVictim(int first, int last) const
{
    uint32_t inWindow = 0;
    for (int i = first; i <= last; i++)
    {
        if (m_rows[i].slot >= 0)
            inWindow |= 1u << m_rows[i].slot;
    }
    int victim = -1;
    for (int i = 0; i < CACHE_SLOTS; i++)
    {
        if (m_slots[i].url.empty())
            return i;
        if (!(inWindow & (1u << i)) && (victim < 0 || m_slots[i].used < m_slots[victim].used))
            victim = i;
    }
    return victim;
}

void SpotifyThumbnails::assign(int row, int slot)
{
    m_rows[row].slot   = slot;
    m_slots[slot].used = ++m_tick;
    ui_songs_set_thumb(row, &m_slots[slot].dsc);
}

bool SpotifyThumbnails::service()
{
    if (m_http && esp_timer_get_time() - m_lastUseUs > IDLE_CLOSE_US)
    {
        esp_http_client_cleanup(m_http);
        m_http = nullptr;
    }

    if (esp_timer_get_time() < m_pausedUntilUs)
        return false;

    // The rows are cleared from the UI task when a playlist opens, so read them under the lock.
    std::string missing;
    ui_lvgl_lock(-1);
    int first = m_first;
    int last  = std::min<int>(m_last, static_cast<int>(m_rows.size()) - 1);
    if (first < 0 || first > last || !allocate())
    {
        ui_lvgl_unlock();
        return false;
    }
    for (int i = first; i <= last; i++)
    {
        Row&        row = m_rows[i];
        const char* url = m_urls.get(row.url);
        if (row.slot >= 0 || row.failed || url[0] == '\0')
            continue;
        const int slot = findSlot(url);
        if (slot >= 0)
            assign(i, slot);
        else if (missing.empty())
            missing = url;
    }
    ui_lvgl_unlock();
    if (missing.empty())
        return false;

    const Result result = download(missing);
    const bool   ok     = result == Result::Ok && decode();
    if (result == Result::Unreachable)
    {
        // Every other image would wait out the same timeout, holding up the actions behind it.
        m_pausedUntilUs = esp_timer_get_time() + PAUSE_US;
        return false;
    }
    ui_lvgl_lock(-1);
    // The UI may have scrolled during the download.
    first = m_first;
    last  = std::min<int>(m_last, static_cast<int>(m_rows.size()) - 1);
    if (!ok)
    {
        // The server answered, so asking again would get the same image or error.
        for (size_t i = 0; i < m_rows.size(); i++)
            m_rows[i].failed = m_rows[i].failed || missing == m_urls.get(m_rows[i].url);
    }
    else if (first >= 0 && first <= last)
    {
        const int victim = chooseVictim(first, last);
        if (victim < 0)
        {
            ui_lvgl_unlock();
            return true;
        }
        for (int i = 0; i < static_cast<int>(m_rows.size()); i++)
        {
            if (m_rows[i].slot == victim)
            {
                m_rows[i].slot = -1;
                ui_songs_set_thumb(i, nullptr);
            }
        }
        Slot& slot = m_slots[victim];
        slot.url   = missing;
        memcpy((void*) slot.dsc.data, m_decoded, THUMB_BYTES);
        for (int i = first; i <= last; i++)
        {
            if (missing == m_urls.get(m_rows[i].url))
                assign(i, victim);
        }
    }
    ui_lvgl_unlock();
    return true;
}

esp_err_t SpotifyThumbnails::onHttpEvent(esp_http_client_event_t* event)
{
    auto* self = static_cast<SpotifyThumbnails*>(event->user_data);
    if (event->event_id == HTTP_EVENT_ON_DATA)
    {
        if (self->m_jpegLen + event->data_len > MAX_JPEG_BYTES)
        {
            self->m_jpegOverflow = true;
            return ESP_OK;
        }
        memcpy(self->m_jpeg + self->m_jpegLen, event->data, event->data_len);
        self->m_jpegLen += event->data_len;
    }
    return ESP_OK;
}

SpotifyThumbnails::Result SpotifyThumbnails::download(const std::string& url)
{
    const int64_t start = esp_timer_get_time();
    // A connection the CDN closed while idle fails at once; only then is a new one tried.
    for (bool reused = m_http != nullptr;; reused = false)
    {
        if (!m_http)
        {
            esp_http_client_config_t config = {};
            config.url                      = url.c_str();
            config.timeout_ms               = HTTP_TIMEOUT_MS;
            config.keep_alive_enable        = true;
            config.event_handler            = onHttpEvent;
            config.user_data                = this;
            m_http                          = esp_http_client_init(&config);
            if (!m_http)
                return Result::Unreachable;
            m_connections++;
        }
        else
        {
            esp_http_client_set_url(m_http, url.c_str());
        }

        m_jpegLen              = 0;
        m_jpegOverflow         = false;
        const esp_err_t err    = esp_http_client_perform(m_http);
        const int       status = esp_http_client_get_status_code(m_http);
        m_lastUseUs            = esp_timer_get_time();
        if (err == ESP_OK && status == 200 && !m_jpegOverflow && m_jpegLen > 0)
        {
            m_downloads++;
            m_downloadUs += m_lastUseUs - start;
            ESP_LOGI(TAG, "Downloaded %u bytes in %" PRId64 " ms: %s", (unsigned) m_jpegLen,
                     (m_lastUseUs - start) / 1000, url.c_str());
            return Result::Ok;
        }
        ESP_LOGW(TAG, "Download failed (%s, HTTP %d): %s", esp_err_to_name(err), status,
                 url.c_str());
        esp_http_client_cleanup(m_http);
        m_http = nullptr;
        if (err == ESP_OK || !reused || m_lastUseUs - start > STALE_FAIL_US)
        {
            m_failures++;
            return err == ESP_OK ? Result::Refused : Result::Unreachable;
        }
    }
}

bool SpotifyThumbnails::decode()
{
    if (m_jpegLen < 2 || m_jpeg[0] != 0xFF || m_jpeg[1] != 0xD8)
        return false;

    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type       = JPEG_PIXEL_FORMAT_RGB565_BE; // LV_COLOR_16_SWAP
    config.scale.width       = UI_THUMB_SIZE;
    config.scale.height      = UI_THUMB_SIZE;

    jpeg_dec_handle_t decoder = nullptr;
    if (jpeg_dec_open(&config, &decoder) != JPEG_ERR_OK)
        return false;

    jpeg_dec_io_t io = {};
    io.inbuf         = m_jpeg;
    io.inbuf_len     = m_jpegLen;
    io.inbuf_remain  = m_jpegLen;
    jpeg_dec_header_info_t info;
    int                    outLen = 0;
    bool                   ok     = jpeg_dec_parse_header(decoder, &io, &info) == JPEG_ERR_OK &&
              info.width >= UI_THUMB_SIZE && info.height >= UI_THUMB_SIZE &&
              jpeg_dec_get_outbuf_len(decoder, &outLen) == JPEG_ERR_OK && outLen == THUMB_BYTES;
    if (ok)
    {
        io.outbuf   = m_decoded;
        io.out_size = outLen;
        ok          = jpeg_dec_process(decoder, &io) == JPEG_ERR_OK;
    }
    jpeg_dec_close(decoder);
    if (!ok)
        ESP_LOGW(TAG, "Could not decode a %u byte image", (unsigned) m_jpegLen);
    return ok;
}

void SpotifyThumbnails::printStats() const
{
    int cached = 0;
    for (const Slot& slot : m_slots)
        cached += slot.url.empty() ? 0 : 1;
    int shown = 0;
    for (size_t i = 0; i < m_rows.size(); i++)
        shown += m_rows[i].slot >= 0 ? 1 : 0;
    printf("Thumbnails: %d rows, %d showing one, window %d-%d, %d/%d cached (%d KB PSRAM)\n",
           static_cast<int>(m_rows.size()), shown, m_first.load(), m_last.load(), cached,
           CACHE_SLOTS, m_pixels ? CACHE_SLOTS * THUMB_BYTES / 1024 : 0);
    printf("  %" PRIu32 " downloads (avg %" PRId64 " ms), %" PRIu32 " failures, %" PRIu32
           " connections, connection %s%s\n",
           m_downloads, m_downloads ? m_downloadUs / 1000 / m_downloads : 0, m_failures,
           m_connections, m_http ? "open" : "closed",
           esp_timer_get_time() < m_pausedUntilUs ? ", paused after a failure" : "");
}
