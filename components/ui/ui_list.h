/**
 * @file ui_list.h
 * @brief Building blocks shared by the hand-written screens
 *
 * Provides the list screen used for devices, Wi-Fi networks and accounts (a scrolling column with
 * a title, a note and tappable rows) and the entries of the Settings screen. Pure LVGL: call
 * everything with the LVGL lock held.
 */

#ifndef UI_LIST_H
#define UI_LIST_H

#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define UI_COLOR_ACCENT 0x1DDA63
#define UI_COLOR_TEXT 0xB8D9CB
#define UI_COLOR_MUTED 0x808080

    typedef struct
    {
        lv_obj_t* screen;
        lv_obj_t* container; ///< Scrolling column that holds the title, the note and the rows
        lv_obj_t* note;      ///< Grey line under the title
        int       row_count;
    } ui_list_t;

    /** Create a list screen whose back button calls back_cb. The note starts hidden. */
    void ui_list_create(ui_list_t* list, const char* title, lv_event_cb_t back_cb);

    /** Delete every row, keeping the title and the note. */
    void ui_list_clear(ui_list_t* list);

    /**
     * Append a row. A row with a clicked_cb is tappable and passes user_data to it; a row
     * without one is plain text. Returns the row.
     */
    lv_obj_t* ui_list_add_row(ui_list_t* list, const char* text, uint32_t color,
                              lv_event_cb_t clicked_cb, void* user_data);

    /** Show text under the title, or hide the note when text is NULL. */
    void ui_list_set_note(ui_list_t* list, const char* text);

    /** Create an empty screen with the background the other screens use. */
    lv_obj_t* ui_screen_create(void);

    /** Add the back arrow shared by all screens. */
    lv_obj_t* ui_back_button_create(lv_obj_t* screen, lv_event_cb_t back_cb);

    /** Fade to a screen. */
    void ui_screen_show(lv_obj_t* screen);

    /** Add an entry to the Settings screen. Returns the label for its value line. */
    lv_obj_t* ui_settings_add_entry(const char* title, lv_event_cb_t clicked_cb);

#ifdef __cplusplus
}
#endif

#endif // UI_LIST_H
