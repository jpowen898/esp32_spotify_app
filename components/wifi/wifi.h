/**
 * @file wifi.h
 * @brief Wi-Fi station
 *
 * Joins the network stored in the wifi_ssid and wifi_password params at startup, and lets the
 * Wi-Fi settings screen scan for networks and join another one. State changes are reported by
 * polling: espwifi_change_count() moves whenever the status or the scan results change. Within the
 * network it keeps to a strong access point by roaming between them (see roam.h).
 */

#ifndef ESP_WIFI_BSP_H
#define ESP_WIFI_BSP_H
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_wifi.h" //WIFI

#define ESPWIFI_MAX_NETWORKS 16
#define ESPWIFI_SSID_LEN 33

typedef struct
{
    char   ssid[ESPWIFI_SSID_LEN];
    int8_t rssi;
    bool   secured; ///< Needs a password
    bool   saved;   ///< The network in the params, joinable with espwifi_reconnect()
} espwifi_network_t;

typedef enum
{
    ESPWIFI_IDLE,       ///< Not connected and not trying
    ESPWIFI_CONNECTING, ///< Joining the network named in the status
    ESPWIFI_CONNECTED,
    ESPWIFI_FAILED, ///< Gave up joining the network named in the status
} espwifi_state_t;

typedef struct
{
    espwifi_state_t state;
    char            ssid[ESPWIFI_SSID_LEN]; ///< Network in use, being joined, or last tried
    bool            wrong_password;         ///< With ESPWIFI_FAILED: the password was refused
    bool            scanning;
    int8_t          rssi; ///< With ESPWIFI_CONNECTED: signal of the access point in use, in dBm
} espwifi_status_t;

void espwifi_Init(void);
bool is_wifi_connected();
int  get_wifi_rssi();

/** Start a scan for nearby networks. A connection attempt in progress waits for it. */
void espwifi_scan(void);

/** Copy the networks found by the last scan, strongest first. Returns how many were copied. */
int espwifi_get_networks(espwifi_network_t* networks, int max);

/**
 * Store a network in the params and join it. An empty password means an open network. A new
 * password that is refused is reported as wrong after two retries.
 */
void espwifi_connect(const char* ssid, const char* password);

/** Join the network stored in the params again. */
void espwifi_reconnect(void);

void espwifi_get_status(espwifi_status_t* status);

/** Counter that moves whenever the status or the scan results change. */
uint32_t espwifi_change_count(void);

/** Counter that moves when the signal in the status changes by a few dB. */
uint32_t espwifi_signal_change_count(void);

#endif // ESP_WIFI_BSP_H
