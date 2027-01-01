/**
 * @file main.c
 * @brief Renders the knob UI off-target and writes one image per screen state
 *
 * Builds the generated SquareLine screens plus the hand-written UI against the firmware's LVGL
 * configuration, puts sample data on them the way the application would, and dumps each frame as
 * a PPM with the round panel outline applied. tools/ui_snapshot.sh builds and runs this.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "ui.h"
#include "ui_accounts.h"
#include "ui_battery.h"
#include "ui_notice.h"
#include "ui_devices.h"
#include "ui_now_playing.h"
#include "ui_playlists.h"
#include "ui_volume.h"
#include "ui_wifi.h"

#define RES 360
#define OUTSIDE_PANEL_GRAY 70
#define ART_SIZE 300 ///< Side of the album art the firmware downloads

static lv_color_t  s_draw_buf[RES * RES];
static uint8_t     s_frame[RES * RES * 3];
static const char* s_out_dir;

static void flush_cb(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* colors)
{
    for (int y = area->y1; y <= area->y2; y++)
    {
        for (int x = area->x1; x <= area->x2; x++)
        {
            const uint32_t argb = lv_color_to32(*colors++);
            uint8_t*       px   = &s_frame[(y * RES + x) * 3];
            px[0]               = (argb >> 16) & 0xFF;
            px[1]               = (argb >> 8) & 0xFF;
            px[2]               = argb & 0xFF;
        }
    }
    lv_disp_flush_ready(drv);
}

typedef enum
{
    COVER_STRIPES, ///< Bright, saturated diagonal stripes
    COVER_WHITE,   ///< Near-white, like a plain light sleeve
    COVER_DARK,    ///< Near-black
    COVER_BUSY,    ///< Small black and white checks with coloured bars: high contrast everywhere
} cover_t;

static lv_color_t cover_pixel(cover_t cover, int x, int y)
{
    switch (cover)
    {
        case COVER_WHITE:
            return lv_color_make(250 - y / 40, 248 - y / 40, 240);
        case COVER_DARK:
            return lv_color_make(12 + x / 30, 10, 18 + y / 30);
        case COVER_BUSY:
        {
            if ((y / 24) % 3 == 1 && (x / 50) % 2 == 0)
                return (x / 50) % 4 == 0 ? lv_color_make(255, 220, 0) : lv_color_make(0, 200, 255);
            const int check = ((x / 6) + (y / 6)) % 2;
            return check ? lv_color_white() : lv_color_black();
        }
        case COVER_STRIPES:
        default:
        {
            const int stripe = ((x + y) / 30) % 2;
            return lv_color_make(255 - 100 * stripe, 255 * x / ART_SIZE, 255 * y / ART_SIZE);
        }
    }
}

/// Put a stand-in for a decoded album cover behind the Now Playing screen.
static void show_album_art(cover_t cover)
{
    static lv_color_t   pixels[ART_SIZE * ART_SIZE];
    static lv_img_dsc_t art;
    for (int y = 0; y < ART_SIZE; y++)
        for (int x = 0; x < ART_SIZE; x++)
            pixels[y * ART_SIZE + x] = cover_pixel(cover, x, y);
    art.header.cf = LV_IMG_CF_TRUE_COLOR;
    art.header.w  = ART_SIZE;
    art.header.h  = ART_SIZE;
    art.data_size = sizeof(pixels);
    art.data      = (const uint8_t*) pixels;
    ui_now_playing_prepare_art(&art);
    ui_now_playing_show_prepared_art();
}

enum
{
    ALBUMS = 5
};
static lv_color_t   s_thumb_pixels[ALBUMS][UI_THUMB_SIZE * UI_THUMB_SIZE];
static lv_img_dsc_t s_thumbs[ALBUMS];
static int          s_thumb_count; // songs below this have a thumbnail

static const lv_img_dsc_t* sample_thumb(int index)
{
    return index < s_thumb_count ? &s_thumbs[(index / 3) % ALBUMS] : NULL;
}

/// Give the first count songs stand-ins for decoded album thumbnails, one colour per album.
static void show_thumbnails(int count)
{
    for (int a = 0; a < ALBUMS; a++)
    {
        for (int y = 0; y < UI_THUMB_SIZE; y++)
        {
            for (int x = 0; x < UI_THUMB_SIZE; x++)
            {
                const int ring = (x - 20) * (x - 20) + (y - 20) * (y - 20) < 120;
                s_thumb_pixels[a][y * UI_THUMB_SIZE + x] =
                    ring ? lv_color_make(30, 30, 30)
                         : lv_color_make(60 + 40 * a, 200 - 30 * a + y,
                                         80 + 30 * ((a + x / 10) % 4));
            }
        }
        s_thumbs[a].header.cf = LV_IMG_CF_TRUE_COLOR;
        s_thumbs[a].header.w  = UI_THUMB_SIZE;
        s_thumbs[a].header.h  = UI_THUMB_SIZE;
        s_thumbs[a].data_size = sizeof(s_thumb_pixels[a]);
        s_thumbs[a].data      = (const uint8_t*) s_thumb_pixels[a];
    }
    s_thumb_count = count;
    for (int i = 0; i < count; i++)
        ui_songs_set_thumb(i, sample_thumb(i));
}

static void scroll_to_end(lv_obj_t* container)
{
    lv_obj_update_layout(container);
    lv_obj_scroll_by(container, 0, -lv_obj_get_scroll_bottom(container), LV_ANIM_OFF);
}

static bool s_numbered_songs; // name songs "Song <n>" so a row shows which song it is bound to

static bool sample_song(int index, ui_song_row_t* row)
{
    static const ui_song_row_t songs[] = {
        {"Midnight City", "M83"},
        {"A Song With A Title Far Too Long To Fit On One Line", "Somebody & The Long Names"},
        {"Holocene", "Bon Iver"},
        {"Re: Stacks", "Bon Iver"},
        {"Dog Days Are Over", "Florence + The Machine"},
        {"Retrograde", "James Blake"},
        {"Breathe", "Telepopmusik"},
    };
    static char name[32];
    if (!s_numbered_songs)
    {
        *row = songs[index % (sizeof(songs) / sizeof(songs[0]))];
        return true;
    }
    snprintf(name, sizeof(name), "Song %d", index + 1);
    row->name   = name;
    row->artist = "Artist";
    return true;
}

/// Add count sample songs to the open playlist.
static void add_songs(int count, bool more)
{
    ui_songs_append(count, more);
}

static int s_load_more_calls;
static int s_played = -1;

static int s_queued = -1;

static void note_played(int row)
{
    s_played = row;
}

static void note_queued(int row)
{
    s_queued = row;
}

/// Press song row (or its queue button), let the knob scroll it out of view and back to another
/// song, then release, and check that nothing plays or queues. Returns the number of failures.
static int check_press_then_scroll(int rows, bool queue_button)
{
    const int row = 2;
    lv_obj_t* obj = ui_songs_row(row);
    if (obj == NULL)
    {
        fprintf(stderr, "%d rows: row %d is not on screen\n", rows, row);
        return 1;
    }
    if (queue_button)
        obj = lv_obj_get_child(obj, 2);
    s_played = s_queued = -1;
    lv_event_send(obj, LV_EVENT_PRESSED, NULL);
    for (int step = 0; step < 20; step++)
        lv_obj_scroll_by_bounded(ui_Songs_Container, 0, -50, LV_ANIM_OFF);
    lv_event_send(obj, LV_EVENT_CLICKED, NULL);
    for (int step = 0; step < 20; step++)
        lv_obj_scroll_by_bounded(ui_Songs_Container, 0, 50, LV_ANIM_OFF);
    if (s_played < 0 && s_queued < 0)
        return 0;
    fprintf(stderr, "%d rows: releasing a row pressed as %d played %d, queued %d\n", rows, row,
            s_played, s_queued);
    return 1;
}

/// Open a short playlist right after scrolling far down a long one, and check that the short
/// list still asks for its next page. Returns the number of failures.
static int check_short_after_long(void)
{
    lv_obj_scroll_by_bounded(ui_Songs_Container, 0, -50 * 500, LV_ANIM_OFF);
    lv_obj_update_layout(ui_Songs_Container);
    ui_songs_clear("Short");
    s_load_more_calls = 0;
    add_songs(3, true);
    int failures = 0;
    if (s_load_more_calls != 1)
    {
        fprintf(stderr, "3 rows after 1000: load_more called %d times\n", s_load_more_calls);
        failures++;
    }
    // A page of only removed tracks: the empty list still asks for the next one, once.
    ui_songs_clear("Removed");
    s_load_more_calls = 0;
    add_songs(0, true);
    if (s_load_more_calls != 1)
    {
        fprintf(stderr, "empty page: load_more called %d times\n", s_load_more_calls);
        failures++;
    }
    return failures;
}

/// Tap song row and check that the song it plays is that row. Returns the number of failures.
static int check_tap(int rows, int row)
{
    s_played = -1;
    if (ui_songs_tap(row) && s_played == row)
        return 0;
    fprintf(stderr, "%d rows: tapping row %d played %d\n", rows, row, s_played);
    return 1;
}
static int s_visible_first = -1;
static int s_visible_last  = -1;

static bool count_load_more(void)
{
    s_load_more_calls++;
    return true;
}

static void note_visible_songs(int first, int last)
{
    s_visible_first = first;
    s_visible_last  = last;
}

/// Check that song row shows "Song <row + 1>". Returns the number of failed checks.
static int check_title(int rows, int row)
{
    char        expected[32];
    const char* title = ui_songs_title(row);
    snprintf(expected, sizeof(expected), "Song %d", row + 1);
    if (title != NULL && strcmp(title, expected) == 0)
        return 0;
    fprintf(stderr, "%d rows: row %d shows \"%s\", not \"%s\"\n", rows, row,
            title ? title : "(no row)", expected);
    return 1;
}

/// Scroll a long song list to its end the way the knob does, and check that it gets there and
/// asks for the next page. Returns the number of failed checks.
static int check_long_list(int rows)
{
    int failures     = 0;
    s_numbered_songs = true;
    ui_songs_clear("Liked Songs");
    add_songs(rows, true);
    show_thumbnails(rows);
    lv_obj_update_layout(ui_Songs_Container);
    s_load_more_calls = 0;
    for (int step = 0; step < rows + 10; step++)
        lv_obj_scroll_by_bounded(ui_Songs_Container, 0, -50, LV_ANIM_OFF);
    if (lv_obj_get_scroll_bottom(ui_Songs_Container) != 0)
    {
        fprintf(stderr, "%d rows: %d px left below the end\n", rows,
                (int) lv_obj_get_scroll_bottom(ui_Songs_Container));
        failures++;
    }
    if (s_visible_last != rows - 1)
    {
        fprintf(stderr, "%d rows: last row on screen is %d\n", rows, s_visible_last);
        failures++;
    }
    if (s_load_more_calls != 1)
    {
        fprintf(stderr, "%d rows: load_more called %d times\n", rows, s_load_more_calls);
        failures++;
    }
    failures += check_title(rows, rows - 1);
    failures += check_tap(rows, rows - 1);
    return failures;
}

/// Scroll a long list back from its end to its top, rebinding the recycled rows on the way, and
/// check the first song shows again. Returns the number of failed checks.
static int check_back_to_top(int rows)
{
    int failures = 0;
    for (int step = 0; step < rows + 10; step++)
        lv_obj_scroll_by_bounded(ui_Songs_Container, 0, 50, LV_ANIM_OFF);
    lv_obj_update_layout(ui_Songs_Container);
    if (lv_obj_get_scroll_y(ui_Songs_Container) != 0 || s_visible_first != 0)
    {
        fprintf(stderr, "%d rows: back at scroll y %d, first row on screen %d\n", rows,
                (int) lv_obj_get_scroll_y(ui_Songs_Container), s_visible_first);
        failures++;
    }
    failures += check_title(rows, 0);
    failures += check_title(rows, 5);
    failures += check_tap(rows, 5);
    failures += check_press_then_scroll(rows, false);
    failures += check_press_then_scroll(rows, true);
    s_numbered_songs = false;
    return failures;
}

/// Show a screen, let layouts and animations settle, and write it to <out_dir>/<name>.ppm.
static void snapshot(lv_obj_t* screen, const char* name)
{
    lv_disp_load_scr(screen);
    lv_obj_invalidate(screen);
    for (int i = 0; i < 50; i++)
    {
        lv_tick_inc(20);
        lv_timer_handler();
    }

    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", s_out_dir, name);
    FILE* file = fopen(path, "wb");
    if (file == NULL)
    {
        perror(path);
        return;
    }
    fprintf(file, "P6\n%d %d\n255\n", RES, RES);
    for (int y = 0; y < RES; y++)
    {
        for (int x = 0; x < RES; x++)
        {
            // Grey out what the round panel cannot show.
            const int     dx        = 2 * x - (RES - 1);
            const int     dy        = 2 * y - (RES - 1);
            const uint8_t outside[] = {OUTSIDE_PANEL_GRAY, OUTSIDE_PANEL_GRAY, OUTSIDE_PANEL_GRAY};
            const int     visible   = dx * dx + dy * dy <= RES * RES;
            fwrite(visible ? &s_frame[(y * RES + x) * 3] : outside, 1, 3, file);
        }
    }
    fclose(file);
}

int main(int argc, char** argv)
{
    s_out_dir = argc > 1 ? argv[1] : ".";

    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t      drv;
    lv_disp_draw_buf_init(&draw_buf, s_draw_buf, NULL, RES * RES);
    lv_disp_drv_init(&drv);
    drv.hor_res      = RES;
    drv.ver_res      = RES;
    drv.flush_cb     = flush_cb;
    drv.draw_buf     = &draw_buf;
    drv.full_refresh = 1;
    lv_disp_drv_register(&drv);

    ui_init();
    const ui_devices_callbacks_t callbacks = {0};
    ui_devices_init(&callbacks);
    const ui_wifi_callbacks_t wifi_callbacks = {0};
    ui_wifi_init(&wifi_callbacks);
    const ui_accounts_callbacks_t account_callbacks = {0};
    ui_accounts_init(&account_callbacks);
    const ui_volume_callbacks_t volume_callbacks = {0};
    ui_volume_init(&volume_callbacks);
    ui_battery_init();
    ui_notice_init();
    ui_now_playing_init();
    const ui_playlists_callbacks_t playlist_callbacks = {.load_more     = count_load_more,
                                                         .visible_songs = note_visible_songs,
                                                         .play_song     = note_played,
                                                         .queue_song    = note_queued,
                                                         .get_song      = sample_song,
                                                         .get_thumb     = sample_thumb};
    ui_playlists_init(&playlist_callbacks);

    lv_label_set_text(ui_Song_Label, "Midnight City");
    lv_label_set_text(ui_Artist_Label, "M83");
    lv_label_set_text(ui_Song_Time_Played_Label, "1:24");
    lv_label_set_text(ui_Song_Time_Remaining_Label, "4:03");
    lv_arc_set_value(ui_Now_Playing_Arc, 350);
    lv_obj_add_state(ui_Play_Button, LV_STATE_CHECKED);

    ui_devices_set_chip_text("Living Room TV");
    snapshot(ui_Now_Playing_Screen, "now_playing");
    ui_now_playing_set_shuffle(true, false);
    snapshot(ui_Now_Playing_Screen, "now_playing_shuffle");
    ui_now_playing_set_shuffle(true, true);
    snapshot(ui_Now_Playing_Screen, "now_playing_smart_shuffle");
    ui_now_playing_set_shuffle(false, false);
    ui_notice_show("Couldn't change shuffle");
    snapshot(ui_Now_Playing_Screen, "now_playing_notice");
    ui_notice_hide();
    ui_volume_show(42);
    snapshot(ui_Now_Playing_Screen, "now_playing_volume");
    show_album_art(COVER_STRIPES);
    ui_volume_show(100);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_volume_max");
    ui_volume_show(0);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_volume_off");
    ui_volume_hide();
    snapshot(ui_Now_Playing_Screen, "now_playing_art");
    ui_battery_set(90, false);
    snapshot(ui_Now_Playing_Screen, "battery_full");
    ui_battery_set(45, false);
    snapshot(ui_Now_Playing_Screen, "battery_half");
    ui_battery_set(8, false);
    snapshot(ui_Now_Playing_Screen, "battery_low");
    ui_battery_set(-1, true);
    snapshot(ui_Now_Playing_Screen, "battery_usb");
    snapshot(ui_Settings_Screen, "battery_usb_settings");
    ui_battery_set(-1, false);
    lv_label_set_text(ui_Song_Label,
                      "Stay Alive - From The Secret Life of Walter Mitty Soundtrack");
    lv_label_set_text(ui_Artist_Label, "Daft Punk, Pharrell Williams, Nile Rodgers, Todd Edwards");
    snapshot(ui_Now_Playing_Screen, "now_playing_art_long");
    lv_label_set_text(ui_Song_Label, "Midnight City");
    lv_label_set_text(ui_Artist_Label, "M83");
    show_album_art(COVER_WHITE);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_white");
    ui_volume_show(42);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_white_volume");
    ui_volume_hide();
    show_album_art(COVER_DARK);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_dark");
    show_album_art(COVER_BUSY);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_busy");
    ui_volume_show(42);
    snapshot(ui_Now_Playing_Screen, "now_playing_art_busy_volume");
    ui_volume_hide();
    ui_now_playing_hide_art();
    ui_devices_set_chip_text("No active device");
    snapshot(ui_Now_Playing_Screen, "now_playing_idle");
    ui_devices_set_chip_text("Starting on Living Room TV...");
    snapshot(ui_Now_Playing_Screen, "now_playing_status");
    // What the Spotify task shows while the AI DJ talks between tracks.
    lv_label_set_text(ui_Song_Label, "Spotify DJ");
    lv_label_set_text(ui_Artist_Label, "Talking (muted)");
    lv_label_set_text(ui_Song_Time_Played_Label, "0:00");
    lv_label_set_text(ui_Song_Time_Remaining_Label, "0:00");
    lv_arc_set_value(ui_Now_Playing_Arc, 0);
    ui_devices_set_chip_text("Living Room TV");
    snapshot(ui_Now_Playing_Screen, "now_playing_dj");

    snapshot(ui_Main_Screen, "main");

    const char* playlists[] = {
        "Liked Songs",
        "Recently Played",
        "Road Trip",
        "chill",
        "A Playlist Name That Goes On And On",
        "Rock",
        "Shazams",
        "curated sleep",
        "MTBing",
        "Everything",
        "Scherezade",
        "The Mish",
    };
    snapshot(ui_Playlists_Screen, "playlists_empty");
    ui_playlists_set_rows(playlists, 12);
    snapshot(ui_Playlists_Screen, "playlists");
    lv_obj_scroll_to_y(ui_Playlists_Container, 1000, LV_ANIM_OFF);
    snapshot(ui_Playlists_Screen, "playlists_scrolled");
    ui_playlists_set_rows(playlists, 4);
    snapshot(ui_Playlists_Screen, "playlists_shrunk");

    ui_songs_clear("Road Trip");
    snapshot(ui_PlayList_Screen, "songs_loading");
    add_songs(20, true);
    snapshot(ui_PlayList_Screen, "songs");
    show_thumbnails(20);
    snapshot(ui_PlayList_Screen, "songs_thumbs");
    ui_songs_set_thumb(1, NULL); // evicted from the cache
    snapshot(ui_PlayList_Screen, "songs_thumb_evicted");
    lv_obj_scroll_to_y(ui_Songs_Container, 3 * 50, LV_ANIM_OFF);
    snapshot(ui_PlayList_Screen, "songs_thumbs_scrolled");
    scroll_to_end(ui_Songs_Container);
    snapshot(ui_PlayList_Screen, "songs_loading_more");
    add_songs(20, true);
    add_songs(7, false);
    show_thumbnails(30);
    scroll_to_end(ui_Songs_Container);
    snapshot(ui_PlayList_Screen, "songs_end");
    ui_songs_set_failed();
    snapshot(ui_PlayList_Screen, "songs_more_failed");
    ui_songs_clear("A Playlist Name That Goes On And On");
    add_songs(0, false);
    snapshot(ui_PlayList_Screen, "songs_empty");
    ui_songs_clear("Rock");
    ui_songs_set_failed();
    snapshot(ui_PlayList_Screen, "songs_failed");
    int failures = check_long_list(1000);
    snapshot(ui_PlayList_Screen, "songs_1000_end");
    ui_songs_set_limited(1000);
    snapshot(ui_PlayList_Screen, "songs_1000_limited");
    failures += check_back_to_top(1000);
    snapshot(ui_PlayList_Screen, "songs_1000_back_to_top");
    failures += check_short_after_long();

    snapshot(ui_Devices_Screen, "devices_loading");
    const ui_device_row_t rows[] = {
        {"Kitchen Speaker", true, false},
        {"Phone", false, false},
        {"Living Room TV", false, true},
        {"Office Laptop", false, false},
        {"A Device With A Very Long Name Indeed", false, false},
        {"Bedroom Speaker", false, false},
        {"Garage Speaker", false, false},
    };
    ui_devices_set_rows(rows, 3);
    snapshot(ui_Devices_Screen, "devices");
    ui_devices_set_rows(rows, 7);
    snapshot(ui_Devices_Screen, "devices_many");
    lv_obj_scroll_to_y(ui_Devices_Container, 1000, LV_ANIM_OFF);
    snapshot(ui_Devices_Screen, "devices_many_scrolled");
    ui_devices_set_rows(NULL, 0);
    snapshot(ui_Devices_Screen, "devices_empty");

    snapshot(ui_Settings_Screen, "settings_offline");
    snapshot(ui_Wifi_Screen, "wifi_searching");
    const ui_wifi_network_t networks[] = {
        {"Home Network", true, true},        {"Home Network 5G", true, false},
        {"Coffee Shop Guest", false, false}, {"A Network Name That Is 32 Chars!", true, false},
        {"Neighbour", true, false},
    };
    ui_wifi_set_status("Home Network", "Connected to Home Network\nSignal strong (-52 dBm)");
    ui_wifi_set_networks(networks, 5, false);
    snapshot(ui_Settings_Screen, "settings");
    snapshot(ui_Wifi_Screen, "wifi");
    lv_obj_scroll_to_y(ui_Wifi_Container, 1000, LV_ANIM_OFF);
    snapshot(ui_Wifi_Screen, "wifi_scrolled");
    ui_wifi_set_status("Not connected", "Could not join Neighbour. Check the password.");
    ui_wifi_set_networks(NULL, 0, false);
    snapshot(ui_Wifi_Screen, "wifi_failed_empty");

    ui_wifi_ask_password("Home Network 5G");
    snapshot(ui_Wifi_Password_Screen, "wifi_password_empty");
    lv_textarea_set_text(lv_obj_get_child(ui_Wifi_Password_Screen, 1), "correct horse 42!");
    snapshot(ui_Wifi_Password_Screen, "wifi_password_typed");
    lv_keyboard_set_mode(lv_obj_get_child(ui_Wifi_Password_Screen, 2), LV_KEYBOARD_MODE_TEXT_UPPER);
    snapshot(ui_Wifi_Password_Screen, "wifi_password_upper");
    lv_keyboard_set_mode(lv_obj_get_child(ui_Wifi_Password_Screen, 2), LV_KEYBOARD_MODE_SPECIAL);
    snapshot(ui_Wifi_Password_Screen, "wifi_password_digits");
    lv_keyboard_set_mode(lv_obj_get_child(ui_Wifi_Password_Screen, 2), LV_KEYBOARD_MODE_USER_1);
    snapshot(ui_Wifi_Password_Screen, "wifi_password_symbols");

    snapshot(ui_Accounts_Screen, "accounts_empty");
    const ui_account_t accounts[] = {{"Alex", 0, true}, {"Sam With A Long Display Name", 2, false}};
    ui_accounts_set_rows(accounts, 2);
    snapshot(ui_Settings_Screen, "settings_accounts");
    snapshot(ui_Accounts_Screen, "accounts");
    ui_accounts_set_link(NULL, "Starting...");
    snapshot(ui_Account_Link_Screen, "account_link_starting");
    ui_accounts_set_link("http://192.168.100.200/", "Scan with a phone on this Wi-Fi");
    snapshot(ui_Account_Link_Screen, "account_link");
    ui_accounts_set_link("http://192.168.100.200/",
                         "Could not link the account.\nScan to try again.");
    snapshot(ui_Account_Link_Screen, "account_link_failed");
    ui_accounts_set_link("http://192.168.100.200/",
                         "This account is not on your\nSpotify app's user list.");
    snapshot(ui_Account_Link_Screen, "account_link_not_allowed");
    ui_accounts_ask_remove(2, "Sam With A Long Display Name");
    snapshot(ui_Account_Remove_Screen, "account_remove");
    return failures == 0 ? 0 : 1;
}
