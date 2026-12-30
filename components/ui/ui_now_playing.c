/**
 * @file ui_now_playing.c
 * @brief Look and touch behaviour of the Now Playing screen, layered on the SquareLine screen
 *
 * The album art fills the whole screen, so every label and button sits on an unknown picture.
 * Each cover is copied once, when it arrives, into a screen-sized buffer: scaled to fill the
 * screen, dimmed a little all over, and shaded darker from just above the song title down over
 * the title, the transport buttons and the times. The screen then draws that copy unscaled, which
 * costs no more per frame than a plain image. Text is white and every control has a dark backing
 * of its own, so it also reads on the parts of a cover left light.
 */

#include "ui_now_playing.h"
#include "ui.h"
#include "ui_wifi.h"

#define SCREEN_SIZE 360
#define DIM_OPA 56           ///< Whole cover: tames white covers, keeps the art vivid
#define SHADE_OPA 165        ///< Lower part: under the title, buttons and times
#define SHADE_TOP -45        ///< Where the shade starts to fade in, from the screen centre
#define SHADE_FADE_HEIGHT 45 ///< Fully dark from just above the song title down
#define CONTROL_BG 0x000000
#define CONTROL_OPA 180 ///< Buttons: enough to read their icons over a light cover
#define TOP_CONTROL_PAD 5
#define SONG_WIDTH 280 ///< Song and artist scroll inside these widths when they are longer
#define ARTIST_WIDTH 260
#define ARC_TOUCH_INNER_R 160     ///< Touches this far from the centre or further are on the ring
#define ARC_TOUCH_END_TOLERANCE 5 ///< Degrees past either end of the ring that still count
#define WIFI_EXT_CLICK 5 ///< Brings the Wi-Fi disc's touch area to the 50 px of the back button
#define COLOR_TITLE 0xFFFFFF
#define COLOR_DETAIL 0xD8D8D8 ///< Artist and times: one step down from the title

static lv_color_t*  s_art_pixels; ///< SCREEN_SIZE squared, in PSRAM on the device
static lv_img_dsc_t s_art;
static uint8_t      s_row_keep[SCREEN_SIZE]; ///< Share of each art row left after dim and shade

static void build_row_keep(void)
{
    for (int y = 0; y < SCREEN_SIZE; y++)
    {
        const int from_top = y - SCREEN_SIZE / 2 - SHADE_TOP;
        const int shade    = from_top <= 0 ? 0
                             : from_top >= SHADE_FADE_HEIGHT
                                 ? SHADE_OPA
                                 : SHADE_OPA * from_top / SHADE_FADE_HEIGHT;
        s_row_keep[y]      = (255 - DIM_OPA) * (255 - shade) / 255;
    }
}

/// Scales the cover to fill the screen, cropping the longer side, with bilinear filtering, and
/// darkens each row by s_row_keep. Positions are in 1/256 px of the cover.
static void bake_art(const lv_color_t* src, int w, int h)
{
    const int32_t step = LV_MIN(w, h) * 256 / SCREEN_SIZE;
    const int32_t x0   = (w * 256 - step * SCREEN_SIZE) / 2 + step / 2 - 128;
    const int32_t y0   = (h * 256 - step * SCREEN_SIZE) / 2 + step / 2 - 128;
    lv_color_t*   dst  = s_art_pixels;
    for (int y = 0; y < SCREEN_SIZE; y++)
    {
        const int32_t     sy   = LV_CLAMP(0, y0 + y * step, (h - 1) * 256);
        const lv_color_t* row0 = src + (sy >> 8) * w;
        const lv_color_t* row1 = (sy >> 8) + 1 < h ? row0 + w : row0;
        const uint8_t     fy   = sy & 0xFF;
        const uint8_t     keep = s_row_keep[y];
        for (int x = 0; x < SCREEN_SIZE; x++)
        {
            const int32_t    sx     = LV_CLAMP(0, x0 + x * step, (w - 1) * 256);
            const int        x1     = sx >> 8;
            const int        x2     = x1 + 1 < w ? x1 + 1 : x1;
            const uint8_t    fx     = sx & 0xFF;
            const lv_color_t top    = lv_color_mix(row0[x2], row0[x1], fx);
            const lv_color_t bottom = lv_color_mix(row1[x2], row1[x1], fx);
            *dst++ = lv_color_mix(lv_color_mix(bottom, top, fy), lv_color_black(), keep);
        }
    }
}

void ui_now_playing_show_art(const lv_img_dsc_t* cover)
{
    if (s_art_pixels == NULL)
        s_art_pixels = lv_mem_alloc(SCREEN_SIZE * SCREEN_SIZE * sizeof(lv_color_t));
    if (s_art_pixels == NULL || cover->header.cf != LV_IMG_CF_TRUE_COLOR || cover->header.w == 0 ||
        cover->header.h == 0)
    {
        ui_now_playing_hide_art();
        return;
    }

    bake_art((const lv_color_t*) cover->data, cover->header.w, cover->header.h);
    s_art.header.cf = LV_IMG_CF_TRUE_COLOR;
    s_art.header.w  = SCREEN_SIZE;
    s_art.header.h  = SCREEN_SIZE;
    s_art.data_size = SCREEN_SIZE * SCREEN_SIZE * sizeof(lv_color_t);
    s_art.data      = (const uint8_t*) s_art_pixels;
    lv_img_set_src(ui_Album_Art_Image, &s_art);
    lv_img_set_zoom(ui_Album_Art_Image, LV_IMG_ZOOM_NONE);
    lv_obj_invalidate(ui_Album_Art_Image); // same source, new pixels
    lv_obj_clear_flag(ui_Album_Art_Image, LV_OBJ_FLAG_HIDDEN);
}

void ui_now_playing_hide_art(void)
{
    lv_obj_add_flag(ui_Album_Art_Image, LV_OBJ_FLAG_HIDDEN);
}

static void style_text(lv_obj_t* label, uint32_t color, const lv_font_t* font)
{
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (font)
        lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void make_scrolling(lv_obj_t* label, lv_coord_t width)
{
    lv_obj_set_width(label, width);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

static void style_control(lv_obj_t* control, lv_state_t state)
{
    lv_obj_set_style_bg_color(control, lv_color_hex(CONTROL_BG), LV_PART_MAIN | state);
    lv_obj_set_style_bg_opa(control, CONTROL_OPA, LV_PART_MAIN | state);
}

/// The back arrow and the Wi-Fi icon sit on the undarkened top of the art: give them discs.
static void style_top_control(lv_obj_t* control)
{
    style_control(control, LV_STATE_DEFAULT);
    lv_obj_set_style_radius(control, LV_RADIUS_CIRCLE, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void wifi_clicked(lv_event_t* e)
{
    (void) e;
    ui_wifi_open(ui_Now_Playing_Screen);
}

/// A tap on the Wi-Fi icon opens the Wi-Fi settings. The icon is raised above the arc, and hit
/// tested as a whole disc rather than by its transparent pixels.
static void make_wifi_tappable(void)
{
    lv_obj_move_foreground(ui_Wifi_Indicator);
    lv_obj_clear_flag(ui_Wifi_Indicator, LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_add_flag(ui_Wifi_Indicator, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(ui_Wifi_Indicator, WIFI_EXT_CLICK);
    lv_obj_set_style_bg_color(ui_Wifi_Indicator, lv_color_white(), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(ui_Wifi_Indicator, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(ui_Wifi_Indicator, wifi_clicked, LV_EVENT_CLICKED, NULL);
}

/// Lets only touches on the ring at the screen edge reach the arc, and not those on the screen
/// inside it or in the gap between the ring's ends. Runs after the arc's own hit test.
static void arc_hit_test(lv_event_t* e)
{
    lv_obj_t*           arc  = lv_event_get_target(e);
    lv_hit_test_info_t* info = lv_event_get_param(e);
    lv_area_t           coords;
    lv_obj_get_coords(arc, &coords);
    const int32_t dx = info->point->x - (coords.x1 + coords.x2) / 2;
    const int32_t dy = info->point->y - (coords.y1 + coords.y2) / 2;
    if (dx * dx + dy * dy < ARC_TOUCH_INNER_R * ARC_TOUCH_INNER_R)
    {
        info->res = false;
        return;
    }

    // Angles grow clockwise from 3 o'clock, as LVGL draws the arc.
    const int start  = lv_arc_get_bg_angle_start(arc) + ((lv_arc_t*) arc)->rotation;
    const int length = (lv_arc_get_bg_angle_end(arc) - lv_arc_get_bg_angle_start(arc) + 360) % 360;
    const int past_start = (lv_atan2(dy, dx) - start + ARC_TOUCH_END_TOLERANCE + 720) % 360;
    info->res            = past_start <= length + 2 * ARC_TOUCH_END_TOLERANCE;
}

/// Gives the arc its ring-shaped hit test. The screen keeps a press that starts on it, as other
/// objects do, so a swipe from the middle that ends on the ring does not seek.
static void make_arc_ring_only(void)
{
    lv_obj_add_flag(ui_Now_Playing_Screen, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_flag(ui_Now_Playing_Arc, LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_add_event_cb(ui_Now_Playing_Arc, arc_hit_test, LV_EVENT_HIT_TEST, NULL);
}

void ui_now_playing_init(void)
{
    // Hidden until a cover arrives, so the screen starts with the same look it has without art.
    ui_now_playing_hide_art();
    build_row_keep();

    style_text(ui_Song_Label, COLOR_TITLE, NULL);
    style_text(ui_Artist_Label, COLOR_DETAIL, &lv_font_montserrat_14);
    style_text(ui_Song_Time_Played_Label, COLOR_DETAIL, NULL);
    style_text(ui_Song_Time_Remaining_Label, COLOR_DETAIL, NULL);
    make_scrolling(ui_Song_Label, SONG_WIDTH);
    make_scrolling(ui_Artist_Label, ARTIST_WIDTH);

    lv_obj_t* const buttons[] = {ui_Play_Button, ui_Skip_Forward_Btn, ui_Skip_Back_Btn,
                                 ui_Shuffle_Btn, ui_View_Queue_Btn};
    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
    {
        style_control(buttons[i], LV_STATE_DEFAULT);
        style_control(buttons[i], LV_STATE_CHECKED);
    }

    style_top_control(ui_Now_Playing_Back_Btn);
    lv_obj_set_size(ui_Now_Playing_Back_Btn, 40 + 2 * TOP_CONTROL_PAD, 40 + 2 * TOP_CONTROL_PAD);
    style_top_control(ui_Wifi_Indicator);
    lv_obj_set_style_pad_all(ui_Wifi_Indicator, TOP_CONTROL_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    make_wifi_tappable();
    make_arc_ring_only();
}
