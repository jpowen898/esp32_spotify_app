/**
 * @file ui_notice.c
 * @brief Notice on LVGL's top layer: a dark pill with a warning mark, a line of text and an x
 *
 * The whole pill takes the tap that closes it, so the x is easy to hit on the small round screen.
 */

#include "ui_notice.h"
#include "lvgl.h"
#include "ui_list.h"

#define NOTICE_WIDTH 270
#define NOTICE_Y -48 ///< From the screen centre: clear of the transport buttons of Now Playing
#define NOTICE_SHOWN_MS 6000
#define NOTICE_BG 0x1C1C1C
#define NOTICE_COLOR_WARNING 0xE04040
#define NOTICE_COLOR_TEXT 0xFFFFFF

static lv_obj_t*   s_notice;
static lv_obj_t*   s_text;
static lv_timer_t* s_timer;

static void notice_clicked(lv_event_t* e)
{
    (void) e;
    ui_notice_hide();
}

static void notice_timed_out(lv_timer_t* timer)
{
    (void) timer;
    ui_notice_hide();
}

static lv_obj_t* add_symbol(const char* symbol, uint32_t color)
{
    lv_obj_t* label = lv_label_create(s_notice);
    lv_label_set_text(label, symbol);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

void ui_notice_init(void)
{
    s_notice = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_notice, NOTICE_WIDTH, LV_SIZE_CONTENT);
    lv_obj_align(s_notice, LV_ALIGN_CENTER, 0, NOTICE_Y);
    lv_obj_set_style_bg_color(s_notice, lv_color_hex(NOTICE_BG), 0);
    lv_obj_set_style_bg_opa(s_notice, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_notice, lv_color_hex(NOTICE_COLOR_WARNING), 0);
    lv_obj_set_style_border_width(s_notice, 1, 0);
    lv_obj_set_style_radius(s_notice, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(s_notice, 16, 0);
    lv_obj_set_style_pad_ver(s_notice, 12, 0);
    lv_obj_set_style_pad_column(s_notice, 10, 0);
    lv_obj_set_flex_flow(s_notice, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_notice, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(s_notice, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_notice, notice_clicked, LV_EVENT_CLICKED, NULL);

    add_symbol(LV_SYMBOL_WARNING, NOTICE_COLOR_WARNING);
    s_text = lv_label_create(s_notice);
    lv_obj_set_flex_grow(s_text, 1);
    lv_label_set_long_mode(s_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_text, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_text, lv_color_hex(NOTICE_COLOR_TEXT), 0);
    add_symbol(LV_SYMBOL_CLOSE, UI_COLOR_TEXT);

    s_timer = lv_timer_create(notice_timed_out, NOTICE_SHOWN_MS, NULL);
    lv_timer_pause(s_timer);
    lv_obj_add_flag(s_notice, LV_OBJ_FLAG_HIDDEN);
}

void ui_notice_show(const char* text)
{
    lv_label_set_text(s_text, text);
    lv_obj_clear_flag(s_notice, LV_OBJ_FLAG_HIDDEN);
    lv_timer_reset(s_timer);
    lv_timer_resume(s_timer);
}

void ui_notice_hide(void)
{
    lv_obj_add_flag(s_notice, LV_OBJ_FLAG_HIDDEN);
    lv_timer_pause(s_timer);
}
