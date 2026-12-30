/**
 * @file roam.h
 * @brief Moves the station to a clearly stronger access point of the same network
 *
 * Private to the wifi component. A mesh network has several access points with one name. When the
 * signal of the one in use is poor, the roamer scans for the others and, if one is clearly
 * stronger, joins that one by its BSSID. wifi.cpp forwards the station events to it and runs its
 * own connect and scan requests on the default event loop too, so the hooks below are only called
 * from event handlers.
 */

#pragma once

#include "esp_wifi.h"

/** Register the roaming events and the `wifi` console command. Needs the default event loop. */
void roam_init(void);

/** Forget the access points seen so far and any move in progress, as another network is joined. */
void roam_reset(void);

/** The station has an address: finish a move and decide when to look at the signal again. */
void roam_on_connected(void);

/**
 * The station lost its access point. Returns true when the roamer reconnects by itself, as a move
 * to another access point is in progress; false leaves the reconnect to the caller.
 */
bool roam_on_disconnected(uint8_t reason);

/** True while a scan started by the roamer is running. */
bool roam_scan_running(void);

/** True while the roamer needs the radio: its scan is running or it is moving. */
bool roam_busy(void);

/** Remember the access points of the configured network from any scan, then finish a roam scan. */
void roam_on_scan_done(const wifi_ap_record_t* records, int count);

/** Defined in wifi.cpp: true while a scan for the Wi-Fi settings screen is running. */
bool espwifi_screen_scan_running(void);
