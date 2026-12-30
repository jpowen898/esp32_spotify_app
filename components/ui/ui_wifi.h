/**
 * @file ui_wifi.h
 * @brief Hand-written Wi-Fi settings UI: network list and password keyboard
 *
 * Adds a Wi-Fi entry to the Settings screen that opens a list of nearby networks. Tapping a
 * secured network opens an on-screen keyboard for its password. This module is pure LVGL and
 * knows nothing about the Wi-Fi driver: the application feeds it scan results and status text and
 * receives the user's choices through callbacks. Call everything with the LVGL lock held.
 */

#ifndef UI_WIFI_H
#define UI_WIFI_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        const char* ssid;
        bool        secured;   ///< Needs a password
        bool        connected; ///< The network the knob is on
        bool        known;     ///< Its password is stored, so it is joined without asking
    } ui_wifi_network_t;

    /// Called from LVGL event handlers, so they must not block or take the LVGL lock.
    typedef struct
    {
        void (*scan)(void); ///< The list was opened or a new scan was asked for
        /// A network was chosen. password is "" for an open network, NULL for the stored one.
        void (*connect)(const char* ssid, const char* password);
    } ui_wifi_callbacks_t;

    extern lv_obj_t* ui_Wifi_Screen;
    extern lv_obj_t* ui_Wifi_Container; ///< Scrolling column that holds the network rows
    extern lv_obj_t* ui_Wifi_Password_Screen;

    /** Build the Wi-Fi UI. Call once after ui_init(). */
    void ui_wifi_init(const ui_wifi_callbacks_t* callbacks);

    /** Scan and open the network list, whose Back button then returns to back_screen. */
    void ui_wifi_open(lv_obj_t* back_screen);

    /** Set the status line: summary on the Settings entry, detail on the Wi-Fi screen. */
    void ui_wifi_set_status(const char* summary, const char* detail);

    /** Replace the network rows. While scanning, an empty list reads as still searching. */
    void ui_wifi_set_networks(const ui_wifi_network_t* networks, int count, bool scanning);

    /** Open the password keyboard for a network, as tapping its row does. */
    void ui_wifi_ask_password(const char* ssid);

#ifdef __cplusplus
}
#endif

#endif // UI_WIFI_H
