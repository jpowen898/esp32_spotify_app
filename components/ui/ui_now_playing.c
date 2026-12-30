/**
 * @file ui_now_playing.c
 * @brief Readability styling of the Now Playing screen, layered on the SquareLine screen
 *
 * The album art fills the whole screen, so every label and button sits on an unknown picture.
 * Two black layers are children of the art image, which makes them appear and disappear with
 * it: a light dim over the whole cover, and a shade that fades in above the song title and stays
 * dark over the title, the transport buttons and the times below it. Text is white and every
 * control has a dark backing of its own, so it also reads on the parts of a cover left light.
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

static lv_draw_mask_fade_param_t s_fade;
static int16_t                   s_fade_id = LV_MASK_ID_INV;

/// Fades the shade in from transparent at its top edge.
static void shade_draw(lv_event_t* e)
{
    lv_obj_t* shade = lv_event_get_target(e);
    switch (lv_event_get_code(e))
    {
        case LV_EVENT_COVER_CHECK:
            lv_event_set_cover_res(e, LV_COVER_RES_MASKED);
            break;
        case LV_EVENT_DRAW_MAIN_BEGIN:
        {
            lv_area_t coords;
            lv_obj_get_coords(shade, &coords);
            lv_draw_mask_fade_init(&s_fade, &coords, LV_OPA_TRANSP, coords.y1, LV_OPA_COVER,
                                   coords.y1 + SHADE_FADE_HEIGHT);
            s_fade_id = lv_draw_mask_add(&s_fade, NULL);
            break;
        }
        case LV_EVENT_DRAW_POST_END:
            if (s_fade_id != LV_MASK_ID_INV)
            {
                lv_draw_mask_free_param(&s_fade);
                lv_draw_mask_remove_id(s_fade_id);
                s_fade_id = LV_MASK_ID_INV;
            }
            break;
        default:
            break;
    }
}

/// Adds a black layer over the art whose top edge is top px from the screen centre.
static lv_obj_t* add_art_layer(lv_coord_t top, lv_opa_t opa)
{
    const lv_coord_t height = SCREEN_SIZE / 2 - top;
    lv_obj_t*        layer  = lv_obj_create(ui_Album_Art_Image);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, SCREEN_SIZE, height);
    lv_obj_align(layer, LV_ALIGN_CENTER, 0, top + height / 2);
    lv_obj_clear_flag(layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(layer, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(layer, opa, LV_PART_MAIN | LV_STATE_DEFAULT);
    return layer;
}

/// Dim and shade over the art. The art image is centred but smaller than the screen and changes
/// size with each cover, so the layers are centred on it and allowed to overflow it.
static void build_art_layers(void)
{
    lv_obj_add_flag(ui_Album_Art_Image, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    add_art_layer(-SCREEN_SIZE / 2, DIM_OPA);
    lv_obj_t* shade = add_art_layer(SHADE_TOP, SHADE_OPA);
    lv_obj_add_event_cb(shade, shade_draw, LV_EVENT_ALL, NULL);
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
    lv_obj_add_flag(ui_Album_Art_Image, LV_OBJ_FLAG_HIDDEN);
    build_art_layers();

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
