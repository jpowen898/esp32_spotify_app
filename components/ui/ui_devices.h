/**
 * @file ui_devices.h
 * @brief Hand-written device picker UI layered on top of the SquareLine screens
 *
 * Adds three things the generated UI does not have: a chip on the Now Playing screen that names
 * the active playback device, a Devices screen listing where playback can be moved, and a
 * "Play on TV" button on the main menu. Everything here is plain LVGL with no knowledge of
 * Spotify: the application supplies the rows and reacts through callbacks. All functions must be
 * called with the LVGL lock held.
 */

#ifndef UI_DEVICES_H
#define UI_DEVICES_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        const char* name;   ///< Device name shown on the row
        bool        active; ///< Highlight the row as the device that is playing
        bool        asleep; ///< Show the row as a device that has to be woken first
    } ui_device_row_t;

    typedef struct
    {
        void (*open_devices)(void);     ///< The Devices screen is being opened
        void (*select_device)(int row); ///< A device row was tapped
        void (*play_on_tv)(void);       ///< The Play on TV button was tapped
    } ui_devices_callbacks_t;

    extern lv_obj_t* ui_Devices_Screen;
    extern lv_obj_t* ui_Devices_Container;
    extern lv_obj_t* ui_Play_On_Tv_Btn;

    /**
 * @brief Build the device UI. Call once, after ui_init().
 */
    void ui_devices_init(const ui_devices_callbacks_t* callbacks);

    /**
 * @brief Set the text of the Now Playing chip, e.g. the active device name or a status message
 */
    void ui_devices_set_chip_text(const char* text);

    /**
 * @brief Replace the rows of the Devices screen. An empty list shows a "no devices" note.
 */
    void ui_devices_set_rows(const ui_device_row_t* rows, int count);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif // UI_DEVICES_H
