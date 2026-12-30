/**
 * @file ui_list.c
 * @brief List screens, the back button and Settings entries shared by the hand-written UI
 */

#include "ui_list.h"
#include "ui.h"

#define SCREEN_FADE_MS 500
#define ROW_WIDTH 360
#define ROW_HEIGHT 50
#define ROW_LABEL_WIDTH 280
#define LIST_TOP_PAD 80 // keeps the title clear of the back button
#define LIST_BOTTOM_PAD 60
#define FIRST_ROW_INDEX 2 // children 0 and 1 of the container are the title and the note
#define ENTRY_WIDTH 290
#define ENTRY_HEIGHT 74
#define ENTRIES_Y 22 // centre of the Settings entries, below the back button

static lv_obj_t* s_settings_entries;

void ui_screen_show(lv_obj_t* screen)
{
    lv_scr_load_anim(screen, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_FADE_MS, 0, false);
}

lv_obj_t* ui_screen_create(void)
{
    lv_obj_t* screen = lv_obj_create(NULL);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(screen, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_src(screen, &ui_img_1151404881, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_opa(screen, 50, LV_PART_MAIN | LV_STATE_DEFAULT);
    return screen;
}

lv_obj_t* ui_back_button_create(lv_obj_t* screen, lv_event_cb_t back_cb)
{
    lv_obj_t* back = lv_btn_create(screen);
    lv_obj_set_size(back, 50, 50);
    lv_obj_align(back, LV_ALIGN_CENTER, 0, -130);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(back, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_img_src(back, &ui_img_arrow_back_40dp_e3e3e3_fill0_wght400_grad0_opsz40_png,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(back, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(back, 255, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
    return back;
}

void ui_list_create(ui_list_t* list, const char* title, lv_event_cb_t back_cb)
{
    list->screen    = ui_screen_create();
    list->row_count = 0;

    list->container = lv_obj_create(list->screen);
    lv_obj_remove_style_all(list->container);
    lv_obj_set_size(list->container, 360, 360);
    lv_obj_set_align(list->container, LV_ALIGN_CENTER);
    lv_obj_set_flex_flow(list->container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list->container, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(list->container, LIST_TOP_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(list->container, LIST_BOTTOM_PAD, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_clear_flag(list->container, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(list->container, LV_DIR_VER);

    lv_obj_t* title_panel = lv_obj_create(list->container);
    lv_obj_set_size(title_panel, ROW_WIDTH, ROW_HEIGHT);
    lv_obj_clear_flag(title_panel, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(title_panel, lv_color_hex(UI_COLOR_ACCENT),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(title_panel, 30, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(title_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t* title_label = lv_label_create(title_panel);
    lv_obj_set_align(title_label, LV_ALIGN_CENTER);
    lv_label_set_text(title_label, title);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_26,
                               LV_PART_MAIN | LV_STATE_DEFAULT);

    list->note = lv_label_create(list->container);
    lv_obj_set_width(list->note, ROW_LABEL_WIDTH);
    lv_label_set_long_mode(list->note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_pad_ver(list->note, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(list->note, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(list->note, &lv_font_montserrat_16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(list->note, lv_color_hex(UI_COLOR_MUTED),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(list->note, LV_OBJ_FLAG_HIDDEN);

    ui_back_button_create(list->screen, back_cb);
}

void ui_list_clear(ui_list_t* list)
{
    while (list->row_count > 0)
    {
        list->row_count--;
        lv_obj_del(lv_obj_get_child(list->container, FIRST_ROW_INDEX + list->row_count));
    }
}

lv_obj_t* ui_list_add_row(ui_list_t* list, const char* text, uint32_t color,
                          lv_event_cb_t clicked_cb, void* user_data)
{
    lv_obj_t* row = lv_obj_create(list->container);
    lv_obj_set_size(row, ROW_WIDTH, ROW_HEIGHT);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(row, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(row, lv_color_hex(0x413C3C), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(row, 150, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (clicked_cb)
    {
        lv_obj_set_style_bg_color(row, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, 150, LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_add_event_cb(row, clicked_cb, LV_EVENT_CLICKED, user_data);
    }
    else
    {
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_t* label = lv_label_create(row);
    lv_obj_set_align(label, LV_ALIGN_CENTER);
    lv_obj_set_size(label, ROW_LABEL_WIDTH, lv_font_get_line_height(&lv_font_montserrat_20));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);

    list->row_count++;
    return row;
}

void ui_list_set_note(ui_list_t* list, const char* text)
{
    if (text == NULL)
    {
        lv_obj_add_flag(list->note, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(list->note, text);
    lv_obj_clear_flag(list->note, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* ui_settings_add_entry(const char* title, lv_event_cb_t clicked_cb)
{
    if (s_settings_entries == NULL)
    {
        s_settings_entries = lv_obj_create(ui_Settings_Screen);
        lv_obj_remove_style_all(s_settings_entries);
        lv_obj_set_size(s_settings_entries, ENTRY_WIDTH, LV_SIZE_CONTENT);
        lv_obj_align(s_settings_entries, LV_ALIGN_CENTER, 0, ENTRIES_Y);
        lv_obj_set_flex_flow(s_settings_entries, LV_FLEX_FLOW_COLUMN);
        lv_obj_clear_flag(s_settings_entries, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_t* entry = lv_obj_create(s_settings_entries);
    lv_obj_remove_style_all(entry);
    lv_obj_set_size(entry, ENTRY_WIDTH, ENTRY_HEIGHT);
    lv_obj_clear_flag(entry, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(entry, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(entry, lv_color_hex(UI_COLOR_MUTED), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(entry, 150, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(entry, clicked_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title_label = lv_label_create(entry);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 8);
    lv_label_set_text(title_label, title);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_26,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title_label, lv_color_hex(UI_COLOR_TEXT),
                                LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t* value_label = lv_label_create(entry);
    lv_obj_align(value_label, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_size(value_label, ENTRY_WIDTH - 20, lv_font_get_line_height(&lv_font_montserrat_14));
    lv_label_set_long_mode(value_label, LV_LABEL_LONG_DOT);
    lv_label_set_text(value_label, "");
    lv_obj_set_style_text_align(value_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(value_label, &lv_font_montserrat_14,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(value_label, lv_color_hex(UI_COLOR_MUTED),
                                LV_PART_MAIN | LV_STATE_DEFAULT);
    return value_label;
}
