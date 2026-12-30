/**
 * @file ui_devices.c
 * @brief Hand-written device picker UI layered on top of the SquareLine screens
 */

#include "ui_devices.h"
#include <stdint.h>
#include <stdio.h>
#include "ui.h"

#define SCREEN_FADE_MS 500
#define ROW_WIDTH 360
#define ROW_HEIGHT 50
#define ROW_LABEL_WIDTH 280
#define LIST_TOP_PAD 80 // keeps the title clear of the back button
#define LIST_BOTTOM_PAD 60
#define CHIP_HEIGHT 30
#define CHIP_Y -85
#define CHIP_MAX_TEXT_WIDTH 230
#define MAIN_BUTTON_HEIGHT 70

#define COLOR_ACTIVE 0x1DDA63
#define COLOR_TEXT 0xB8D9CB
#define COLOR_MUTED 0x808080

lv_obj_t* ui_Devices_Screen    = NULL;
lv_obj_t* ui_Devices_Container = NULL;
lv_obj_t* ui_Play_On_Tv_Btn    = NULL;

static ui_devices_callbacks_t s_callbacks;
static lv_obj_t*              s_chip_label;
static lv_obj_t*              s_empty_label;
static int                    s_row_count;

static void show_now_playing(void)
{
    lv_scr_load_anim(ui_Now_Playing_Screen, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_FADE_MS, 0, false);
}

static void chip_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.open_devices)
        s_callbacks.open_devices();
    lv_obj_scroll_to_y(ui_Devices_Container, 0, LV_ANIM_OFF);
    lv_scr_load_anim(ui_Devices_Screen, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_FADE_MS, 0, false);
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
    lv_obj_set_style_bg_color(chip, lv_color_hex(0x3C3838), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(chip, 150, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(chip, lv_color_hex(COLOR_MUTED), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(chip, chip_clicked, LV_EVENT_CLICKED, NULL);

    s_chip_label = lv_label_create(chip);
    lv_obj_set_align(s_chip_label, LV_ALIGN_LEFT_MID);
    lv_label_set_long_mode(s_chip_label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_chip_label, lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_set_style_text_font(s_chip_label, &lv_font_montserrat_14,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_chip_label, lv_color_hex(COLOR_TEXT),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    ui_devices_set_chip_text("No active device");
}

/// Scrolling device list styled after the Playlists screen.
static void build_devices_screen(void)
{
    ui_Devices_Screen = lv_obj_create(NULL);
    lv_obj_clear_flag(ui_Devices_Screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(ui_Devices_Screen, lv_color_hex(0x000000),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_Devices_Screen, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_src(ui_Devices_Screen, &ui_img_1151404881,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_opa(ui_Devices_Screen, 50, LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_Devices_Container = lv_obj_create(ui_Devices_Screen);
    lv_obj_remove_style_all(ui_Devices_Container);
    lv_obj_set_size(ui_Devices_Container, 360, 360);
    lv_obj_set_align(ui_Devices_Container, LV_ALIGN_CENTER);
    lv_obj_set_flex_flow(ui_Devices_Container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui_Devices_Container, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(ui_Devices_Container, LIST_TOP_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui_Devices_Container, LIST_BOTTOM_PAD,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_clear_flag(ui_Devices_Container, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(ui_Devices_Container, LV_DIR_VER);

    lv_obj_t* title_panel = lv_obj_create(ui_Devices_Container);
    lv_obj_set_size(title_panel, ROW_WIDTH, ROW_HEIGHT);
    lv_obj_clear_flag(title_panel, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(title_panel, lv_color_hex(COLOR_ACTIVE),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(title_panel, 30, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(title_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t* title = lv_label_create(title_panel);
    lv_obj_set_align(title, LV_ALIGN_CENTER);
    lv_label_set_text(title, "Devices");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_26, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_empty_label = lv_label_create(ui_Devices_Container);
    lv_label_set_text(s_empty_label, "Looking for devices...");
    lv_obj_set_style_pad_top(s_empty_label, 20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_empty_label, &lv_font_montserrat_16,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_empty_label, lv_color_hex(COLOR_MUTED),
                                LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t* back = lv_btn_create(ui_Devices_Screen);
    lv_obj_set_size(back, 50, 50);
    lv_obj_align(back, LV_ALIGN_CENTER, 0, -130);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(back, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_src(back, &ui_img_arrow_back_40dp_e3e3e3_fill0_wght400_grad0_opsz40_png,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(back, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(back, 255, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(back, back_clicked, LV_EVENT_CLICKED, NULL);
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
    lv_obj_set_style_bg_color(ui_Play_On_Tv_Btn, lv_color_hex(COLOR_MUTED),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(ui_Play_On_Tv_Btn, 150, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(ui_Play_On_Tv_Btn, play_on_tv_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t* label = lv_label_create(ui_Play_On_Tv_Btn);
    lv_obj_set_align(label, LV_ALIGN_CENTER);
    lv_label_set_text(label, "Play on TV");
    lv_obj_set_style_text_color(label, lv_color_hex(COLOR_TEXT), LV_PART_MAIN | LV_STATE_DEFAULT);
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
    // Children 0 and 1 are the title and the empty-list note; everything after is a device row.
    while (s_row_count > 0)
    {
        lv_obj_del(lv_obj_get_child(ui_Devices_Container, 1 + s_row_count));
        s_row_count--;
    }

    for (int i = 0; i < count; i++)
    {
        lv_obj_t* panel = lv_obj_create(ui_Devices_Container);
        lv_obj_set_size(panel, ROW_WIDTH, ROW_HEIGHT);
        lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(panel, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(panel, lv_color_hex(0x413C3C),
                                      LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_opa(panel, 150, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(panel, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(panel, 150, LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_add_event_cb(panel, row_clicked, LV_EVENT_CLICKED, (void*) (intptr_t) i);

        const char* icon = rows[i].active   ? LV_SYMBOL_VOLUME_MAX "  "
                           : rows[i].asleep ? LV_SYMBOL_POWER "  "
                                            : "";
        uint32_t color = rows[i].active ? COLOR_ACTIVE : rows[i].asleep ? COLOR_MUTED : COLOR_TEXT;

        lv_obj_t* label = lv_label_create(panel);
        lv_obj_set_align(label, LV_ALIGN_CENTER);
        lv_obj_set_size(label, ROW_LABEL_WIDTH, lv_font_get_line_height(&lv_font_montserrat_20));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_label_set_text_fmt(label, "%s%s", icon, rows[i].name);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    s_row_count = count;

    lv_label_set_text(s_empty_label, "No devices found");
    if (count > 0)
        lv_obj_add_flag(s_empty_label, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(s_empty_label, LV_OBJ_FLAG_HIDDEN);
}
