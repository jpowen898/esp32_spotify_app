/**
 * @file battery.h
 * @brief Battery level and power source of the knob
 *
 * The board divides its supply rail by two onto GPIO 1 (BATT_ADC, ADC1 channel 0). On battery
 * that rail is the cell voltage; on USB it is the USB supply after a diode, about 4.33 V, a little
 * above a full cell, so a reading above that means USB power and the cell level is unknown. No charger status reaches the
 * ESP32-S3. main.cpp calls battery_sample() every few seconds and shows the result.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        BATTERY_SOURCE_UNKNOWN, ///< No reading yet, or the ADC could not be read
        BATTERY_SOURCE_BATTERY,
        BATTERY_SOURCE_USB, ///< The rail is above a full cell; the cell level is unknown
    } battery_source_t;

    typedef struct
    {
        int              raw;     ///< Last ADC reading, averaged over a burst
        int              pin_mv;  ///< Calibrated voltage on GPIO 1
        int              rail_mv; ///< Supply rail, smoothed: twice the pin voltage
        int              percent; ///< Estimated charge on battery, -1 otherwise
        battery_source_t source;
    } battery_state_t;

    /** Set up the ADC and register the `battery` console command. */
    void battery_init(void);

    /** Read the ADC once, update the smoothed level and return the new state. */
    battery_state_t battery_sample(void);

    /** The state of the last sample. */
    battery_state_t battery_state(void);

#ifdef __cplusplus
}
#endif
