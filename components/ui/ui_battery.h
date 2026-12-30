/**
 * @file ui_battery.h
 * @brief Small battery icon at the top of the round panel, above every screen
 */

#ifndef UI_BATTERY_H
#define UI_BATTERY_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Create the icon, hidden until the first ui_battery_set(). Call after ui_init(). */
    void ui_battery_init(void);

    /**
     * Show the charge as a battery symbol, or with usb true a charging symbol. A negative percent
     * with usb false hides the icon. Call with the LVGL lock held.
     */
    void ui_battery_set(int percent, bool usb);

#ifdef __cplusplus
}
#endif

#endif // UI_BATTERY_H
