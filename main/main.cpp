/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>
#include <inttypes.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_timer.h"

#include "user_config.h"
#include "user_encoder_bsp.h"
#include "ui.h"
#include "ui_accounts.h"
#include "ui_battery.h"
#include "ui_notice.h"
#include "ui_devices.h"
#include "ui_now_playing.h"
#include "ui_playlists.h"
#include "ui_volume.h"
#include "ui_wifi.h"
#include "display_init.h"

#include "ParamMgr.h"
#include "ConsoleCommands.h"
#include "wifi.h"
#include "battery.h"
#include "haptic.h"
#include <Spotify.hpp>
#include <CastVolume.hpp>
#include <atomic>

static std::atomic<int> scroll_accumulator{0};

static const char* TAG = "main";
static Spotify&    sp  = Spotify::getInstance();

std::string ms_to_min_sec(int ms)
{
    int total_seconds = ms / 1000;
    int minutes       = total_seconds / 60;
    int seconds       = total_seconds % 60;
    return std::to_string(minutes) + ":" + (seconds < 10 || seconds == 0 ? "0" : "") +
           std::to_string(seconds);
}

const size_t ARC_MAX_VAL       = 1000;
static bool  arc_being_touched = false;

const int64_t  VOLUME_OVERLAY_MS  = 5000; ///< How long it outlives a volume change
const int64_t  SHUFFLE_CONFIRM_MS = 4000; ///< How long Spotify has to confirm a tapped shuffle mode
const uint32_t BATTERY_SAMPLE_MS  = 10000;
static std::atomic<int64_t> volume_overlay_until_ms{0};
/// Mode the Shuffle button was tapped to and Spotify has not confirmed, or -1 (LVGL lock)
static int     shuffle_wanted          = -1;
static int64_t shuffle_wanted_until_ms = 0;
static int     shuffle_failures_seen   = 0;
static int     volume_from_arc = -1; ///< Level dragged on the arc and not yet sent (LVGL lock)

static int64_t now_ms()
{
    return esp_timer_get_time() / 1000;
}

/// Show the shuffle mode on its button. A mode just tapped shows at once, until Spotify confirms
/// it; if the change fails or is not confirmed in time, the real mode comes back with a notice.
static void update_shuffle_button()
{
    const Spotify::PlaybackState& state = sp.getPlaybackState();
    if (shuffle_wanted >= 0)
    {
        const bool failed = sp.shuffleFailureCount() != shuffle_failures_seen;
        if (failed || now_ms() > shuffle_wanted_until_ms)
        {
            shuffle_wanted = -1;
            ui_notice_show("Couldn't change shuffle");
        }
        else if (!sp.shuffleChangePending() && state.shuffle_state == (shuffle_wanted == 1))
        {
            shuffle_wanted = -1;
        }
    }
    if (shuffle_wanted >= 0)
        ui_now_playing_set_shuffle(shuffle_wanted == 1, false);
    else
        ui_now_playing_set_shuffle(state.shuffle_state, state.smart_shuffle);
}

/// Keep the volume overlay up after a volume change made on the knob or on the arc.
static void extend_volume_overlay()
{
    volume_overlay_until_ms = now_ms() + VOLUME_OVERLAY_MS;
}

/// Show the volume overlay while a change is recent or a finger is on its arc, and pass on the
/// level dragged there. Runs every pass of ui_update_task, which spaces those sends out.
static void update_volume_overlay()
{
    ui_volume_set_step(sp.knobVolumeStep());
    int volume = sp.knobVolume();
    if (volume >= 0 && volume_from_arc >= 0)
    {
        sp.setKnobVolume(volume_from_arc);
        volume = volume_from_arc; // the level read back catches up within a pass
    }
    volume_from_arc = -1;

    const bool wanted  = now_ms() < volume_overlay_until_ms || ui_volume_is_dragging();
    const bool seeking = arc_being_touched && !ui_volume_is_shown();
    if (volume < 0 || !wanted)
        ui_volume_hide();
    else if (!seeking)
        ui_volume_show(volume);
}

static void ui_update_task(void* arg)
{
    lv_arc_set_value(ui_Now_Playing_Arc, 0);

    while (!is_wifi_connected())
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    vTaskDelay(1000 / portTICK_PERIOD_MS);

    while (1)
    {
        ui_lvgl_lock(-1);
        update_volume_overlay();
        if (sp.isPlaying())
        {
            // set play button state to checked to display pause icon
            lv_obj_add_state(ui_Play_Button, LV_STATE_CHECKED);

            // update arc
            if (!arc_being_touched)
            {
                int arc_value =
                    (int) (ARC_MAX_VAL * sp.getCurrentlyPlayingInfo().getProgress_percent());
                int last_arc_value = lv_arc_get_value(ui_Now_Playing_Arc);
                if (arc_value != last_arc_value && !ui_volume_is_shown())
                {
                    lv_arc_set_value(ui_Now_Playing_Arc, arc_value);
                    int diff = abs(arc_value - last_arc_value);
                    if (diff > 20)
                    {
                        lv_obj_invalidate(ui_Now_Playing_Arc); // force redraw for large jumps
                    }
                }

                std::string track_progress =
                    ms_to_min_sec(sp.getCurrentlyPlayingInfo().getProgress_ms());
                if (std::string(lv_label_get_text(ui_Song_Time_Played_Label)) != track_progress)
                    lv_label_set_text(ui_Song_Time_Played_Label, track_progress.c_str());
            }

            std::string track_duration =
                ms_to_min_sec(sp.getCurrentlyPlayingInfo().currentTrack.duration_ms);
            if (std::string(lv_label_get_text(ui_Song_Time_Remaining_Label)) != track_duration)
                lv_label_set_text(ui_Song_Time_Remaining_Label, track_duration.c_str());
        }
        else
        {
            // set play button state to normal to display play icon
            lv_obj_clear_state(ui_Play_Button, LV_STATE_CHECKED);
        }

        update_shuffle_button();

        if (std::string(lv_label_get_text(ui_Song_Label)) !=
            sp.getCurrentlyPlayingInfo().currentTrack.name)
        {
            lv_label_set_text(ui_Song_Label,
                              sp.getCurrentlyPlayingInfo().currentTrack.name.c_str());
        }

        if (std::string(lv_label_get_text(ui_Artist_Label)) !=
            sp.getCurrentlyPlayingInfo().currentTrack.artist)
        {
            lv_label_set_text(ui_Artist_Label,
                              sp.getCurrentlyPlayingInfo().currentTrack.artist.c_str());
        }

        static bool prev_wifi_connected = false; // default to disconnected
        if (is_wifi_connected() && !prev_wifi_connected)
        {
            lv_img_set_src(ui_Wifi_Indicator,
                           &ui_img_wifi_30dp_e3e3e3_fill0_wght400_grad0_opsz24_png);
            prev_wifi_connected = true;
        }
        else if (!is_wifi_connected() && prev_wifi_connected)
        {
            lv_img_set_src(ui_Wifi_Indicator,
                           &ui_img_wifi_off_30dp_e3e3e3_fill0_wght400_grad0_opsz24_png);
            prev_wifi_connected = false;
        }

        ui_lvgl_unlock();
        vTaskDelay(50 / portTICK_PERIOD_MS);
    }
}

/// Whether the encoder scrolls a list on this screen.
static bool is_list_screen(lv_obj_t* screen)
{
    return screen == ui_Playlists_Screen || screen == ui_PlayList_Screen ||
           screen == ui_Queue_Screen || screen == ui_Devices_Screen || screen == ui_Wifi_Screen ||
           screen == ui_Accounts_Screen;
}

/// Scroll the list on screen by what the encoder has turned since the last call.
static void apply_encoder_scroll()
{
    const int scroll_amount = scroll_accumulator.exchange(0);
    if (scroll_amount == 0)
        return;

    lv_obj_t* act_scr = lv_scr_act();
    if (act_scr == ui_Playlists_Screen)
        lv_obj_scroll_by_bounded(ui_Playlists_Container, 0, scroll_amount, LV_ANIM_ON);
    else if (act_scr == ui_PlayList_Screen)
        lv_obj_scroll_by_bounded(ui_Songs_Container, 0, scroll_amount, LV_ANIM_ON);
    else if (act_scr == ui_Queue_Screen)
        lv_obj_scroll_by(ui_Queue_Container, 0, scroll_amount, LV_ANIM_ON);
    else if (act_scr == ui_Devices_Screen)
        lv_obj_scroll_by_bounded(ui_Devices_Container, 0, scroll_amount, LV_ANIM_ON);
    else if (act_scr == ui_Wifi_Screen)
        lv_obj_scroll_by_bounded(ui_Wifi_Container, 0, scroll_amount, LV_ANIM_ON);
    else if (act_scr == ui_Accounts_Screen)
        lv_obj_scroll_by_bounded(ui_Accounts_Container, 0, scroll_amount, LV_ANIM_ON);
}

/// Describe the signal of the access point in use, such as "Signal good (-64 dBm)".
static std::string wifi_signal_text(int rssi)
{
    const char* quality = rssi > -60   ? "strong"
                          : rssi > -70 ? "good"
                          : rssi > -80 ? "weak"
                                       : "poor";
    return std::string("Signal ") + quality + " (" + std::to_string(rssi) + " dBm)";
}

/// Put the Wi-Fi state, with the signal, on the Settings entry and above the network list.
static void show_wifi_status(const espwifi_status_t& status)
{
    const std::string ssid = status.ssid;

    std::string summary = "Not connected";
    std::string detail  = summary;
    if (status.state == ESPWIFI_CONNECTED)
    {
        summary = ssid;
        detail  = "Connected to " + ssid + "\n" + wifi_signal_text(status.rssi);
    }
    else if (status.state == ESPWIFI_CONNECTING)
    {
        summary = "Connecting...";
        detail  = "Connecting to " + ssid + "...";
    }
    else if (status.state == ESPWIFI_FAILED)
    {
        detail = "Could not join " + ssid + (status.wrong_password ? ". Check the password." : ".");
    }
    ui_wifi_set_status(summary.c_str(), detail.c_str());
}

/// Put the Wi-Fi state and the scan results on the Wi-Fi settings screen.
static void show_wifi_state()
{
    espwifi_status_t status;
    espwifi_get_status(&status);
    const std::string ssid = status.ssid;
    show_wifi_status(status);

    espwifi_network_t networks[ESPWIFI_MAX_NETWORKS];
    ui_wifi_network_t rows[ESPWIFI_MAX_NETWORKS];
    const int         count = espwifi_get_networks(networks, ESPWIFI_MAX_NETWORKS);
    for (int i = 0; i < count; i++)
    {
        rows[i].ssid      = networks[i].ssid;
        rows[i].secured   = networks[i].secured;
        rows[i].connected = status.state == ESPWIFI_CONNECTED && ssid == networks[i].ssid;
        rows[i].known     = networks[i].saved;
    }
    ui_wifi_set_networks(rows, count, status.scanning);
}

/// Put the linked accounts and the progress of linking another one on the Accounts screens.
static void show_accounts()
{
    const auto                accounts = sp.accounts();
    std::vector<ui_account_t> rows;
    for (const auto& account : accounts)
        rows.push_back({account.name.c_str(), account.slot, account.active});
    ui_accounts_set_rows(rows.data(), rows.size());

    const Spotify::LinkStatus link = sp.linkStatus();
    ui_accounts_set_link(link.url.empty() ? NULL : link.url.c_str(), link.message.c_str());
    if (link.linked)
        ui_accounts_link_finished();
}

/// LVGL timer: samples the battery slowly and updates its icon.
static void battery_timer_cb(lv_timer_t* timer)
{
    const battery_state_t battery = battery_sample();
    ui_battery_set(battery.percent, battery.source == BATTERY_SOURCE_USB);
}

/// LVGL timer, so it runs with the LVGL lock held and also before Wi-Fi is up: applies encoder
/// scrolling and keeps the settings screens current.
static void ui_poll_timer_cb(lv_timer_t* timer)
{
    static uint32_t accounts_change_seen = UINT32_MAX;
    const uint32_t  accounts_change      = sp.accountsChangeCount();
    if (accounts_change != accounts_change_seen)
    {
        accounts_change_seen = accounts_change;
        show_accounts();
    }

    static uint32_t wifi_change_seen = UINT32_MAX;
    const uint32_t  wifi_change      = espwifi_change_count();
    if (wifi_change != wifi_change_seen)
    {
        wifi_change_seen = wifi_change;
        show_wifi_state();
    }
    static uint32_t signal_change_seen = 0;
    const uint32_t  signal_change      = espwifi_signal_change_count();
    if (signal_change != signal_change_seen)
    {
        // Only the status line, so that redrawing the rows does not swallow a tap on one.
        signal_change_seen = signal_change;
        espwifi_status_t status;
        espwifi_get_status(&status);
        show_wifi_status(status);
    }
    apply_encoder_scroll();
}

static void ui_play_pause_cb(lv_event_t* e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_CLICKED)
        return;
    if (sp.isPlaying())
    {
        sp.pause();
    }
    else
    {
        sp.play();
    }
}

static void ui_next_cb(lv_event_t* e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED)
    {
        sp.next();
    }
}

static void ui_previous_cb(lv_event_t* e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED)
    {
        sp.previous();
    }
}

static void ui_shuffle_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    const bool shown =
        shuffle_wanted >= 0 ? shuffle_wanted == 1 : sp.getPlaybackState().shuffle_state;
    shuffle_wanted          = !shown;
    shuffle_wanted_until_ms = now_ms() + SHUFFLE_CONFIRM_MS;
    shuffle_failures_seen   = sp.shuffleFailureCount();
    sp.setShuffle(!shown);
    ui_now_playing_set_shuffle(!shown, false);
}

static void ui_open_devices_cb(void)
{
    sp.requestDevices();
}

static void ui_select_device_cb(int row)
{
    sp.selectDeviceRow(row);
}

static void ui_play_on_tv_cb(void)
{
    sp.playOnTv();
}

static void ui_wifi_connect_cb(const char* ssid, const char* password)
{
    if (password == NULL)
        espwifi_reconnect();
    else
        espwifi_connect(ssid, password);
}

static void ui_select_account_cb(int slot)
{
    sp.switchAccount(slot);
}

static void ui_remove_account_cb(int slot)
{
    sp.removeAccount(slot);
}

static void ui_link_start_cb(void)
{
    sp.startLinking();
}

static void ui_link_stop_cb(void)
{
    sp.stopLinking();
}

static void ui_playlists_shown_cb(void)
{
    sp.playlistsShown();
}

static bool ui_open_playlist_cb(int row)
{
    return sp.openPlaylist(row);
}

static void ui_play_song_cb(int row)
{
    sp.playSong(row);
}

static void ui_queue_song_cb(int row)
{
    sp.queueSong(row);
}

static bool ui_load_more_songs_cb(void)
{
    return sp.loadMoreSongs();
}

static void ui_visible_songs_cb(int first, int last)
{
    sp.setVisibleSongs(first, last);
}

static bool ui_play_playlist_cb(bool shuffle)
{
    return sp.playOpenPlaylist(shuffle);
}

static void ui_queue_playlist_cb(void)
{
    sp.queueOpenPlaylist();
}

static bool ui_get_song_cb(int index, ui_song_row_t* row)
{
    return sp.songText(index, &row->name, &row->artist);
}

static const lv_img_dsc_t* ui_get_thumb_cb(int index)
{
    return sp.songThumbnail(index);
}

static void ui_set_volume_cb(int percent)
{
    volume_from_arc = percent;
    extend_volume_overlay();
}

static void ui_volume_dismissed_cb(void)
{
    volume_overlay_until_ms = 0;
}

static void ui_arc_cb(lv_event_t* e)
{
    lv_event_code_t code = lv_event_get_code(e);

    // A touch that lands while the arc shows the volume belongs to the overlay and never seeks.
    static bool volume_touch = false;
    if (code == LV_EVENT_PRESSED)
        volume_touch = ui_volume_is_shown();
    if (volume_touch)
        return;

    int arc_value   = lv_arc_get_value(ui_Now_Playing_Arc);
    int position_ms = static_cast<int>(
        (int64_t) arc_value * sp.getCurrentlyPlayingInfo().currentTrack.duration_ms / ARC_MAX_VAL);
    // update time label while dragging
    std::string track_progress = ms_to_min_sec(position_ms);
    if (std::string(lv_label_get_text(ui_Song_Time_Played_Label)) != track_progress)
        lv_label_set_text(ui_Song_Time_Played_Label, track_progress.c_str());

    // Seek only if the knob moved: LVGL starts a drag a few px further out than a touch reaches
    // the ring, and a touch that never moved it would seek back to where the arc froze.
    static bool arc_moved = false;
    if (code == LV_EVENT_PRESSED)
    {
        arc_being_touched = true;
        arc_moved         = false;
    }
    else if (code == LV_EVENT_VALUE_CHANGED)
    {
        arc_moved = true;
    }
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
    {
        if (code == LV_EVENT_RELEASED && arc_moved)
            sp.seek(position_ms);
        arc_being_touched = false;
    }
}

/// The device in use has no volume control and the knob drives no Cast receiver.
static bool volume_unsupported()
{
    return sp.knobVolume() < 0 && !CastVolume::getInstance().isConfigured();
}

/// Act on one encoder detent: step the volume on Now Playing, scroll a list screen, and buzz.
static void on_encoder_detent(int direction)
{
    lv_obj_t* act_scr = lv_scr_act();
    bool      refused = false;
    if (act_scr == ui_Now_Playing_Screen)
    {
        if (is_wifi_connected())
        {
            const bool changed = sp.changeVolume(direction * Spotify::VOLUME_STEP);
            if (changed)
                extend_volume_overlay();
            refused = !changed && volume_unsupported();
        }
    }
    else if (is_list_screen(act_scr))
    {
        scroll_accumulator -= direction * 50; // clockwise moves down the list
    }
    haptic_knob_feedback(refused);
}

static void user_encoder_loop_task(void* arg)
{
    while (1)
    {
        EventBits_t even =
            xEventGroupWaitBits(knob_even_, BIT_EVEN_ALL, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000));

        if (READ_BIT(even, 0))
            on_encoder_detent(-1); // counter-clockwise
        if (READ_BIT(even, 1))
            on_encoder_detent(1); // clockwise
    }
}

extern "C" void app_main(void)
{
    ConsoleCommandsInit();
    battery_init();
    haptic_init();
    espwifi_Init();
    CastVolume::getInstance().start();
    ESP_LOGI(TAG, "Starting Spotify App\n");

    display_init();

    // The LVGL task is already running, so the screens are built under its lock.
    ui_lvgl_lock(-1);
    ui_init();

    // remove dummy list items created by ui generator
    lv_obj_del(ui_Queue_Item_Panel);

    // fill the playlist and song lists of the generated screens
    static const ui_playlists_callbacks_t playlist_callbacks = {
        .playlists_shown = ui_playlists_shown_cb,
        .open_playlist   = ui_open_playlist_cb,
        .play_song       = ui_play_song_cb,
        .queue_song      = ui_queue_song_cb,
        .load_more       = ui_load_more_songs_cb,
        .visible_songs   = ui_visible_songs_cb,
        .play_playlist   = ui_play_playlist_cb,
        .queue_playlist  = ui_queue_playlist_cb,
        .get_song        = ui_get_song_cb,
        .get_thumb       = ui_get_thumb_cb,
    };
    ui_playlists_init(&playlist_callbacks);

    // add the device chip, Devices screen and Play on TV button to the generated screens
    static const ui_devices_callbacks_t device_callbacks = {
        .open_devices  = ui_open_devices_cb,
        .select_device = ui_select_device_cb,
        .play_on_tv    = ui_play_on_tv_cb,
    };
    ui_devices_init(&device_callbacks);

    // add the Wi-Fi entry to the Settings screen
    static const ui_wifi_callbacks_t wifi_callbacks = {
        .scan    = espwifi_scan,
        .connect = ui_wifi_connect_cb,
    };
    ui_wifi_init(&wifi_callbacks);

    // add the Accounts entry to the Settings screen
    static const ui_accounts_callbacks_t account_callbacks = {
        .select     = ui_select_account_cb,
        .remove     = ui_remove_account_cb,
        .link_start = ui_link_start_cb,
        .link_stop  = ui_link_stop_cb,
    };
    ui_accounts_init(&account_callbacks);

    // add the volume overlay to the Now Playing screen
    static const ui_volume_callbacks_t volume_callbacks = {
        .set_volume = ui_set_volume_cb,
        .dismissed  = ui_volume_dismissed_cb,
    };
    ui_volume_init(&volume_callbacks);
    ui_now_playing_init();
    lv_timer_create(ui_poll_timer_cb, 50, NULL);
    ui_battery_init();
    ui_notice_init();
    lv_timer_ready(lv_timer_create(battery_timer_cb, BATTERY_SAMPLE_MS, NULL));

    // adjust all scrollable containers to start at top
    lv_obj_scroll_by(ui_Queue_Container, 0, -100, LV_ANIM_OFF);
    ui_lvgl_unlock();

    // add event callbacks
    lv_obj_add_event_cb(ui_Play_Button, ui_play_pause_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Skip_Forward_Btn, ui_next_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Skip_Back_Btn, ui_previous_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Shuffle_Btn, ui_shuffle_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, ui_arc_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, ui_arc_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, ui_arc_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, ui_arc_cb, LV_EVENT_VALUE_CHANGED, NULL);

    // initialize user encoder
    user_encoder_init();
    // Both use under 1.5 KB; stacks come out of the scarce internal RAM.
    xTaskCreate(ui_update_task, "ui_update_task", 4 * 1024, NULL, 5, NULL);
    xTaskCreate(user_encoder_loop_task, "user_encoder_loop_task", 4 * 1024, NULL, 2, NULL);

    params::ParamMgr::getInstance().listAll();

    // wait for wifi to connect
    while (!is_wifi_connected())
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    vTaskDelay(1000 / portTICK_PERIOD_MS);

    // start spotify
    sp.start_task();
    sp.updateCurrentlyPlaying();
    sp.updatePlaybackState();
    sp.requestQueue();
    sp.requestPlaylists();
}
