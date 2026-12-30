/**
 * @file haptic.h
 * @brief Buzz feedback from the knob's vibration motor
 *
 * The board has no buzzer; its "buzz" is an LRA vibration motor driven by a DRV2605 on the touch
 * I2C bus (address 0x5A). The chip is set up on first use, so nothing reaches it until a buzz is
 * played. Volume steps buzz only while the volume_buzz param is on (off by default).
 */

#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        HAPTIC_VOLUME_STEP = 1, ///< Buzz #1: the volume moved one detent
        HAPTIC_VOLUME_REFUSED,  ///< Buzz #2: the device in use has no volume control
    } haptic_buzz_t;

    /**
     * Register the `buzz` console command and hold the co-processor UART line high, which the
     * motor driver needs. Sends nothing to the motor driver.
     */
    void haptic_init(void);

    /**
     * Play a buzz now, whatever the volume_buzz param says. Blocks for a few short I2C writes.
     * Returns false when the motor driver did not answer.
     */
    bool haptic_play(haptic_buzz_t buzz);

    /**
     * Buzz for a volume detent if the volume_buzz param is on: a step when the volume changed, a
     * refusal when the device in use has no volume control, nothing otherwise.
     */
    void haptic_volume_feedback(bool changed, bool unsupported);

#ifdef __cplusplus
}
#endif
