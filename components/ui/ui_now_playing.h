/**
 * @file ui_now_playing.h
 * @brief Look and touch behaviour of the Now Playing screen
 *
 * Restyles the generated Now Playing screen so its text and controls stay readable over any album
 * cover: a shade over the lower part of the art, white text, and dark backings behind the
 * buttons. A song title or artist list too long for the screen scrolls. A tap on the Wi-Fi icon
 * opens the Wi-Fi settings, and only touches on the ring at the screen edge reach the seek arc.
 * Plain LVGL with no knowledge of Spotify. Call with the LVGL lock held.
 */

#ifndef UI_NOW_PLAYING_H
#define UI_NOW_PLAYING_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Restyle the Now Playing screen. Call once, after ui_init(), ui_devices_init() and ui_wifi_init(). */
    void ui_now_playing_init(void);

#ifdef __cplusplus
}
#endif

#endif // UI_NOW_PLAYING_H
