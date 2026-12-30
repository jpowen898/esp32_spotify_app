/**
 * @file ui_devices.c
 * @brief Hand-written device picker UI layered on top of the SquareLine screens
 */

#include "ui_devices.h"
#include <stdint.h>
#include <stdio.h>
#include "ui.h"
#include "ui_list.h"

#define CHIP_HEIGHT 30
#define CHIP_Y -85
#define CHIP_MAX_TEXT_WIDTH 230
#define MAIN_BUTTON_HEIGHT 70

lv_obj_t* ui_Devices_Screen    = NULL;
lv_obj_t* ui_Devices_Container = NULL;
lv_obj_t* ui_Play_On_Tv_Btn    = NULL;

static ui_devices_callbacks_t s_callbacks;
static ui_list_t              s_list;
static lv_obj_t*              s_chip_label;

static void show_now_playing(void)
{
    ui_screen_show(ui_Now_Playing_Screen);
}

static void chip_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.open_devices)
        s_callbacks.open_devices();
    lv_obj_scroll_to_y(ui_Devices_Container, 0, LV_ANIM_OFF);
    ui_screen_show(ui_Devices_Screen);
}

static void row_clicked(lv_event_t* e)
{
    if (s_callbacks.select_device)
        s_callbacks.select_device((int) (intptr_t) lv_event_get_user_data(e));
    show_now_playing();
}

static void play_on_tv_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.play_on_tv)
        s_callbacks.play_on_tv();
    show_now_playing();
}

static void back_clicked(lv_event_t* e)
{
    (void) e;
    show_now_playing();
}

/// Pill on the Now Playing screen that names the playback device and opens the picker.
static void build_chip(void)
{
    lv_obj_t* chip = lv_obj_create(ui_Now_Playing_Screen);
    lv_obj_remove_style_all(chip);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, CHIP_HEIGHT);
    lv_obj_align(chip, LV_ALIGN_CENTER, 0, CHIP_Y);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_ext_click_area(chip, 8);
    lv_obj_set_style_radius(chip, CHIP_HEIGHT / 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_hor(chip, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(chip, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(chip, 170, LV_PART_MAIN | LV_STATE_DEFAULT); // readable over art
    lv_obj_set_style_bg_color(chip, lv_color_hex(UI_COLOR_MUTED), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(chip, chip_clicked, LV_EVENT_CLICKED, NULL);

    s_chip_label = lv_label_create(chip);
    lv_obj_set_align(s_chip_label, LV_ALIGN_LEFT_MID);
    lv_label_set_long_mode(s_chip_label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_chip_label, lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_set_style_text_font(s_chip_label, &lv_font_montserrat_14,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_chip_label, lv_color_hex(UI_COLOR_TEXT),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    ui_devices_set_chip_text("No active device");
}

/// Scrolling device list styled after the Playlists screen.
static void build_devices_screen(void)
{
    ui_list_create(&s_list, "Devices", back_clicked);
    ui_list_set_note(&s_list, "Looking for devices...");
    ui_Devices_Screen    = s_list.screen;
    ui_Devices_Container = s_list.container;
}

/// Fourth main menu entry; the generated three are restacked to make room for it.
static void build_play_on_tv_button(void)
{
    ui_Play_On_Tv_Btn = lv_btn_create(ui_Main_Screen);
    lv_obj_set_width(ui_Play_On_Tv_Btn, 380);
    lv_obj_set_align(ui_Play_On_Tv_Btn, LV_ALIGN_CENTER);
    lv_obj_clear_flag(ui_Play_On_Tv_Btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(ui_Play_On_Tv_Btn, lv_color_hex(0xBDC3EB),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_Play_On_Tv_Btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui_Play_On_Tv_Btn, lv_color_hex(UI_COLOR_MUTED),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(ui_Play_On_Tv_Btn, 150, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(ui_Play_On_Tv_Btn, play_on_tv_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t* label = lv_label_create(ui_Play_On_Tv_Btn);
    lv_obj_set_align(label, LV_ALIGN_CENTER);
    lv_label_set_text(label, "Play on TV");
    lv_obj_set_style_text_color(label, lv_color_hex(UI_COLOR_TEXT),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_40, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t* const buttons[] = {ui_Playlists_Btn, ui_Now_Playing_Btn, ui_Play_On_Tv_Btn,
                                 ui_Settings_Btn};
    const int       count     = sizeof(buttons) / sizeof(buttons[0]);
    for (int i = 0; i < count; i++)
    {
        lv_obj_set_height(buttons[i], MAIN_BUTTON_HEIGHT);
        lv_obj_set_y(buttons[i], (2 * i - (count - 1)) * MAIN_BUTTON_HEIGHT / 2);
    }
}

void ui_devices_init(const ui_devices_callbacks_t* callbacks)
{
    s_callbacks = *callbacks;
    build_chip();
    build_devices_screen();
    build_play_on_tv_button();
}

void ui_devices_set_chip_text(const char* text)
{
    char       buf[96];
    lv_point_t size;
    snprintf(buf, sizeof(buf), LV_SYMBOL_AUDIO "  %s", text);
    lv_txt_get_size(&size, buf, &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(s_chip_label, LV_MIN(size.x, CHIP_MAX_TEXT_WIDTH));
    lv_label_set_text(s_chip_label, buf);
}

void ui_devices_set_rows(const ui_device_row_t* rows, int count)
{
    char text[96];
    ui_list_clear(&s_list);
    for (int i = 0; i < count; i++)
    {
        const char* icon  = rows[i].active   ? LV_SYMBOL_VOLUME_MAX "  "
                            : rows[i].asleep ? LV_SYMBOL_POWER "  "
                                             : "";
        uint32_t    color = rows[i].active   ? UI_COLOR_ACCENT
                            : rows[i].asleep ? UI_COLOR_MUTED
                                             : UI_COLOR_TEXT;
        snprintf(text, sizeof(text), "%s%s", icon, rows[i].name);
        ui_list_add_row(&s_list, text, color, row_clicked, (void*) (intptr_t) i);
    }
    ui_list_set_note(&s_list, count > 0 ? NULL : "No devices found");
}
