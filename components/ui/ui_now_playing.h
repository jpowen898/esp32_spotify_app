/**
 * @file ui_now_playing.h
 * @brief Look of the Now Playing screen over album art
 *
 * Restyles the generated Now Playing screen so its text and controls stay readable over any album
 * cover: a shade over the lower part of the art, white text, and dark backings behind the
 * buttons. Plain LVGL with no knowledge of Spotify. Call with the LVGL lock held.
 */

#ifndef UI_NOW_PLAYING_H
#define UI_NOW_PLAYING_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Restyle the Now Playing screen. Call once, after ui_init() and ui_devices_init(). */
    void ui_now_playing_init(void);

#ifdef __cplusplus
}
#endif

#endif // UI_NOW_PLAYING_H
