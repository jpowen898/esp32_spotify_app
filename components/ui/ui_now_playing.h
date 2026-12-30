/**
 * @file ui_now_playing.h
 * @brief Look and touch behaviour of the Now Playing screen
 *
 * Restyles the generated Now Playing screen so its text and controls stay readable over any album
 * cover: the art is shown dimmed and shaded over its lower part, text is white, and buttons have
 * dark backings. A song title or artist list too long for the screen scrolls. A sparkle and a green
 * Shuffle button mark Smart Shuffle. A tap on the Wi-Fi icon
 * opens the Wi-Fi settings, and only touches on the ring at the screen edge reach the seek arc.
 * Plain LVGL with no knowledge of Spotify. Call with the LVGL lock held, except where noted.
 */

#ifndef UI_NOW_PLAYING_H
#define UI_NOW_PLAYING_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Restyle the Now Playing screen. Call once, after ui_init(), ui_devices_init() and ui_wifi_init(). */
    void ui_now_playing_init(void);

    /**
     * Copy an album cover (LV_IMG_CF_TRUE_COLOR), scaled to fill the screen and shaded, into the
     * buffer the screen is not drawing. Slow (about 100 ms on the device), so call it WITHOUT the
     * LVGL lock, and always from the same task. The cover may be freed once it returns. Returns
     * false if the cover cannot be shown.
     */
    bool ui_now_playing_prepare_art(const lv_img_dsc_t* cover);

    /** Show the cover prepared last, if any. Call with the LVGL lock held. */
    void ui_now_playing_show_prepared_art(void);

    /** Mark the Shuffle button as Smart Shuffle, with a sparkle and a green icon, or clear that. */
    void ui_now_playing_set_smart_shuffle(bool on);

    /** Show the plain background instead of a cover. */
    void ui_now_playing_hide_art(void);

#ifdef __cplusplus
}
#endif

#endif // UI_NOW_PLAYING_H
