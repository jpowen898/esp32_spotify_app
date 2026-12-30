/**
 * @file ui_volume.c
 * @brief Volume overlay of the Now Playing screen: the arc's volume mode and the level readout
 */

#include "ui_volume.h"
#include "ui.h"
#include "ui_list.h"

#define VOLUME_MAX 100
#define READOUT_WIDTH 190
#define READOUT_HEIGHT 70
#define READOUT_Y 13 ///< Covers the song and artist labels, which are hidden meanwhile
#define ARC_VOLUME_STATE LV_STATE_USER_1 ///< Arc state that carries the volume colours
#define ARC_VOLUME_RATE 180 ///< Degrees per second the level follows a finger, to soften a slip
#define ARC_TRACK_RATE 720  ///< LVGL's default rate, which seeking uses

static ui_volume_callbacks_t s_callbacks;
static lv_obj_t*             s_readout;
static lv_obj_t*             s_icon;
static lv_obj_t*             s_value;
static bool                  s_shown;
static bool                  s_dragging;
static int                   s_percent;
static int                   s_step = 1;
static int                   s_track_min;
static int                   s_track_max;
static int                   s_track_value;

static void set_readout(int percent)
{
    if (percent == s_percent)
        return;
    s_percent = percent;
    lv_label_set_text_fmt(s_value, "%d%%", percent);
    lv_label_set_text(s_icon, percent == 0   ? LV_SYMBOL_MUTE
                              : percent < 50 ? LV_SYMBOL_VOLUME_MID
                                             : LV_SYMBOL_VOLUME_MAX);
}

/// Round a level dragged on the arc to the nearest knob detent, keeping both ends reachable.
static int snap_to_step(int percent)
{
    if (s_step <= 1 || percent >= VOLUME_MAX)
        return percent;
    return LV_MIN((percent + s_step / 2) / s_step * s_step, VOLUME_MAX);
}

static void arc_event(lv_event_t* e)
{
    if (!s_shown)
        return;

    switch (lv_event_get_code(e))
    {
        case LV_EVENT_PRESSED:
            s_dragging = true;
            break;
        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST:
            s_dragging = false;
            break;
        case LV_EVENT_VALUE_CHANGED:
        {
            const int percent = snap_to_step(lv_arc_get_value(ui_Now_Playing_Arc));
            if (percent == s_percent)
                break;
            set_readout(percent);
            if (s_callbacks.set_volume)
                s_callbacks.set_volume(percent);
            break;
        }
        default:
            break;
    }
}

static void readout_clicked(lv_event_t* e)
{
    (void) e;
    if (s_callbacks.dismissed)
        s_callbacks.dismissed();
}

static lv_obj_t* add_readout_label(const lv_font_t* font)
{
    lv_obj_t* label = lv_label_create(s_readout);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(UI_COLOR_TEXT),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    return label;
}

static void build_readout(void)
{
    s_readout = lv_obj_create(ui_Now_Playing_Screen);
    lv_obj_remove_style_all(s_readout);
    lv_obj_set_size(s_readout, READOUT_WIDTH, READOUT_HEIGHT);
    lv_obj_align(s_readout, LV_ALIGN_CENTER, 0, READOUT_Y);
    lv_obj_clear_flag(s_readout, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_readout, LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_readout, READOUT_HEIGHT / 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_readout, lv_color_hex(0x3C3838), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_readout, 220, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_column(s_readout, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_flex_flow(s_readout, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_readout, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(s_readout, readout_clicked, LV_EVENT_CLICKED, NULL);

    s_icon  = add_readout_label(&lv_font_montserrat_26);
    s_value = add_readout_label(&lv_font_montserrat_40);
}

void ui_volume_init(const ui_volume_callbacks_t* callbacks)
{
    if (callbacks)
        s_callbacks = *callbacks;

    build_readout();
    lv_obj_set_style_arc_color(ui_Now_Playing_Arc, lv_color_hex(UI_COLOR_TEXT),
                               LV_PART_INDICATOR | ARC_VOLUME_STATE);
    lv_obj_set_style_bg_color(ui_Now_Playing_Arc, lv_color_hex(UI_COLOR_TEXT),
                              LV_PART_KNOB | ARC_VOLUME_STATE);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, arc_event, LV_EVENT_ALL, NULL);
}

void ui_volume_show(int percent)
{
    percent = LV_CLAMP(0, percent, VOLUME_MAX);
    if (!s_shown)
    {
        s_shown       = true;
        s_dragging    = false;
        s_percent     = -1;
        s_track_min   = lv_arc_get_min_value(ui_Now_Playing_Arc);
        s_track_max   = lv_arc_get_max_value(ui_Now_Playing_Arc);
        s_track_value = lv_arc_get_value(ui_Now_Playing_Arc);
        lv_arc_set_range(ui_Now_Playing_Arc, 0, VOLUME_MAX);
        lv_arc_set_change_rate(ui_Now_Playing_Arc, ARC_VOLUME_RATE);
        lv_obj_add_state(ui_Now_Playing_Arc, ARC_VOLUME_STATE);
        lv_obj_add_flag(ui_Song_Label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(ui_Artist_Label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_readout, LV_OBJ_FLAG_HIDDEN);
    }
    if (!s_dragging)
    {
        lv_arc_set_value(ui_Now_Playing_Arc, percent);
        set_readout(percent);
    }
}

void ui_volume_hide(void)
{
    if (!s_shown)
        return;

    s_shown    = false;
    s_dragging = false;
    lv_arc_set_range(ui_Now_Playing_Arc, s_track_min, s_track_max);
    lv_arc_set_value(ui_Now_Playing_Arc, s_track_value);
    lv_arc_set_change_rate(ui_Now_Playing_Arc, ARC_TRACK_RATE);
    lv_obj_clear_state(ui_Now_Playing_Arc, ARC_VOLUME_STATE);
    lv_obj_clear_flag(ui_Song_Label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui_Artist_Label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_readout, LV_OBJ_FLAG_HIDDEN);
}

void ui_volume_set_step(int percent)
{
    s_step = LV_MAX(percent, 1);
}

bool ui_volume_is_shown(void)
{
    return s_shown;
}

bool ui_volume_is_dragging(void)
{
    return s_shown && s_dragging;
}
