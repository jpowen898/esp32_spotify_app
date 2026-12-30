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
#include "lvgl.h"
#include "ui.h"
#include "ui_accounts.h"
#include "ui_battery.h"
#include "ui_devices.h"
#include "ui_now_playing.h"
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
    ui_now_playing_init();

    lv_label_set_text(ui_Song_Label, "Midnight City");
    lv_label_set_text(ui_Artist_Label, "M83");
    lv_label_set_text(ui_Song_Time_Played_Label, "1:24");
    lv_label_set_text(ui_Song_Time_Remaining_Label, "4:03");
    lv_arc_set_value(ui_Now_Playing_Arc, 350);
    lv_obj_add_state(ui_Play_Button, LV_STATE_CHECKED);

    ui_devices_set_chip_text("Living Room TV");
    snapshot(ui_Now_Playing_Screen, "now_playing");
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
    ui_accounts_ask_remove(2, "Sam With A Long Display Name");
    snapshot(ui_Account_Remove_Screen, "account_remove");
    return 0;
}
