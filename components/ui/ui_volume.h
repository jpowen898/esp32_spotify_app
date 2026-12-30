/**
 * @file ui_volume.h
 * @brief Volume overlay of the Now Playing screen
 *
 * While the overlay is shown, the arc around the Now Playing screen stops being the track
 * position and becomes a volume slider, and a readout over the song title gives the level. The
 * application decides when to show it and supplies the level; a drag on the arc or a tap on the
 * readout comes back through the callbacks. A dragged level lands on the same steps as the knob. Plain LVGL with no knowledge of Spotify. All
 * functions must be called with the LVGL lock held.
 */

#ifndef UI_VOLUME_H
#define UI_VOLUME_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        void (*set_volume)(int percent); ///< The arc was dragged to this level, a whole step
        void (*dismissed)(void);         ///< The readout was tapped to close the overlay
    } ui_volume_callbacks_t;

    /**
 * @brief Build the overlay. Call once, after ui_init().
 */
    void ui_volume_init(const ui_volume_callbacks_t* callbacks);

    /**
 * @brief Show the overlay, or update it, with the volume in percent. A level that a finger is
 * setting on the arc is left alone.
 */
    void ui_volume_show(int percent);

    /**
 * @brief Hide the overlay and give the arc back to the track position, at the value it had
 */
    void ui_volume_hide(void);

    /**
 * @brief Set the size of one knob detent in percent. Levels dragged on the arc are rounded to
 * multiples of it.
 */
    void ui_volume_set_step(int percent);

    bool ui_volume_is_shown(void);

    /// True while a finger that came down on the overlay's arc is still on it
    bool ui_volume_is_dragging(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif // UI_VOLUME_H
