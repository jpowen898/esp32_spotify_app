/**
 * @file ui_battery.c
 * @brief Battery icon on LVGL's top layer, so it sits above every screen without touching them
 *
 * A small symbol on a translucent pill, like the device chip, in the narrow band at the top of
 * the circle, so it stays legible over album art; it turns red when the charge is low. main.cpp
 * feeds it from the battery component.
 */

#include "ui_battery.h"
#include "lvgl.h"
#include "ui_list.h"

#define BATTERY_ICON_Y 10
#define BATTERY_LOW_PERCENT 10
#define BATTERY_COLOR_LOW 0xE04040

static lv_obj_t* s_icon;

void ui_battery_init(void)
{
    s_icon = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(s_icon, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_icon, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_style_bg_color(s_icon, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_icon, LV_OPA_50, 0);
    lv_obj_set_style_radius(s_icon, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(s_icon, 6, 0);
    lv_obj_set_style_pad_ver(s_icon, 1, 0);
    lv_obj_align(s_icon, LV_ALIGN_TOP_MID, 0, BATTERY_ICON_Y);
    lv_obj_clear_flag(s_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
}

void ui_battery_set(int percent, bool usb)
{
    const char* symbol;
    if (usb)
        symbol = LV_SYMBOL_CHARGE;
    else if (percent < 0)
        symbol = NULL;
    else if (percent > 80)
        symbol = LV_SYMBOL_BATTERY_FULL;
    else if (percent > 55)
        symbol = LV_SYMBOL_BATTERY_3;
    else if (percent > 30)
        symbol = LV_SYMBOL_BATTERY_2;
    else if (percent > BATTERY_LOW_PERCENT)
        symbol = LV_SYMBOL_BATTERY_1;
    else
        symbol = LV_SYMBOL_BATTERY_EMPTY;

    if (symbol == NULL)
    {
        lv_obj_add_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const bool low = !usb && percent <= BATTERY_LOW_PERCENT;
    lv_label_set_text(s_icon, symbol);
    lv_obj_set_style_text_color(s_icon, lv_color_hex(low ? BATTERY_COLOR_LOW : UI_COLOR_TEXT), 0);
    lv_obj_clear_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
}
