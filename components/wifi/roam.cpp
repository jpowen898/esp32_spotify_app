/**
 * @file roam.cpp
 * @brief Access point selection within one network, and the `wifi` console command
 *
 * The station joins the strongest access point of the network by itself. Roaming covers what that
 * misses: a strong access point that refuses the first association after a reset, so that the
 * driver settles for a weak one, and a signal that drops later. When the signal is below the
 * roam_rssi param (seen just after joining, or reported by the esp_wifi_set_rssi_threshold event),
 * a scan for the network name lists its access points. If one is ROAM_MARGIN_DB stronger the
 * station leaves and joins that one by BSSID, retrying it a few times if it refuses; one that
 * still refuses is left alone for ROAM_FAILED_SKIP_MS. Checks while the signal stays poor back off
 * from ROAM_BACKOFF_MIN_MS to ROAM_BACKOFF_MAX_MS, scans are at least ROAM_MIN_SCAN_GAP_MS apart,
 * and the signal counts as fine again only ROAM_HYSTERESIS_DB above the threshold. Nothing here
 * needs 802.11k/v from the network.
 */

#include "roam.h"
#include <atomic>
#include <mutex>
#include <stdio.h>
#include <string.h>
#include "argtable3/argtable3.h"
#include "esp_console.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "Param.h"
#include "wifi.h"

namespace
{
constexpr int     ROAM_RSSI_DEFAULT    = -70;
constexpr int     ROAM_MARGIN_DB       = 10;
constexpr int     ROAM_HYSTERESIS_DB   = 5;
constexpr int64_t ROAM_FIRST_CHECK_MS  = 5000;
constexpr int64_t ROAM_BUSY_RETRY_MS   = 5000;
constexpr int64_t ROAM_MIN_SCAN_GAP_MS = 30 * 1000;
constexpr int64_t ROAM_SCAN_TIMEOUT_MS = 12 * 1000;
constexpr int64_t ROAM_BACKOFF_MIN_MS  = 30 * 1000;
constexpr int64_t ROAM_BACKOFF_MAX_MS  = 15 * 60 * 1000;
constexpr int64_t ROAM_MOVE_TIMEOUT_MS = 30 * 1000;
constexpr int64_t ROAM_FAILED_SKIP_MS  = 60 * 60 * 1000;
constexpr int     ROAM_MOVE_ATTEMPTS   = 3;
constexpr int     ROAM_MAX_NODES       = 8;

const char* TAG = "WIFI_ROAM";

params::Param<int> s_roam_rssi{"roam_rssi", ROAM_RSSI_DEFAULT};
int                s_rssi_poor = ROAM_RSSI_DEFAULT; ///< Roam below this signal, in dBm

ESP_EVENT_DEFINE_BASE(ROAM_EVENT);
enum
{
    ROAM_EVENT_CHECK, ///< Data: bool, true to scan whatever the signal
    ROAM_EVENT_JOIN,  ///< Data: Node, the access point to move to
};

struct Node
{
    uint8_t bssid[6];
    int8_t  rssi;
    uint8_t channel;
};

enum class Move
{
    NONE,
    LEAVING, ///< Disconnecting from the current access point
    JOINING, ///< Connecting to s_target by BSSID
};

std::mutex s_nodes_mutex; ///< Guards the access points seen by the last scan
Node       s_nodes[ROAM_MAX_NODES];
int        s_node_count = 0;
int64_t    s_nodes_ms   = 0;

esp_timer_handle_t   s_timer;
std::atomic<int64_t> s_next_check_ms{0}; ///< 0 when no check is scheduled
std::atomic<int64_t> s_backoff_ms{ROAM_BACKOFF_MIN_MS};
std::atomic<bool>    s_scan_running{false};
std::atomic<bool>    s_bssid_locked{false}; ///< The station config names one access point
std::atomic<Move>    s_move{Move::NONE};
std::atomic<int>     s_moves{0};
std::atomic<bool>    s_just_moved{false}; ///< Joined or gave up on another access point
std::atomic<int64_t> s_scan_started_ms{0};
int64_t              s_last_scan_ms = 0;
bool    s_scan_keeps_backoff = false; ///< The scan was asked for, not due: leave the back-off as is
Node    s_target;
int     s_attempts;
int64_t s_move_started_ms;

/// An access point that refused a move, skipped until ROAM_FAILED_SKIP_MS after it did.
struct Failure
{
    uint8_t bssid[6];
    int64_t ms; ///< 0 for an unused entry
};
Failure s_failures[ROAM_MAX_NODES];

// Kept off the stack of the event loop task, which is small. Only the event loop uses them.
wifi_config_t    s_config;
wifi_ap_record_t s_ap;

int64_t now_ms()
{
    return esp_timer_get_time() / 1000;
}

void schedule_check(int64_t delay_ms)
{
    esp_timer_stop(s_timer);
    if (esp_timer_start_once(s_timer, delay_ms * 1000) == ESP_OK)
        s_next_check_ms = now_ms() + delay_ms;
}

void cancel_check()
{
    esp_timer_stop(s_timer);
    s_next_check_ms = 0;
}

void schedule_backoff()
{
    const int64_t delay = s_backoff_ms;
    schedule_check(delay);
    s_backoff_ms = delay * 2 < ROAM_BACKOFF_MAX_MS ? delay * 2 : ROAM_BACKOFF_MAX_MS;
}

/// Signal is fine: forget the back-off and wait for the threshold event.
void watch_signal()
{
    cancel_check();
    s_backoff_ms = ROAM_BACKOFF_MIN_MS;
    esp_wifi_set_rssi_threshold(s_rssi_poor);
}

/// Point the station config at one access point, or with null at the whole network again.
void lock_bssid(const Node* node)
{
    if (esp_wifi_get_config(WIFI_IF_STA, &s_config) != ESP_OK)
        return;
    s_config.sta.bssid_set = node != nullptr;
    s_config.sta.channel   = node != nullptr ? node->channel : 0;
    if (node != nullptr)
        memcpy(s_config.sta.bssid, node->bssid, sizeof(node->bssid));
    if (esp_wifi_set_config(WIFI_IF_STA, &s_config) == ESP_OK)
        s_bssid_locked = node != nullptr;
}

void timer_cb(void*)
{
    s_next_check_ms   = 0;
    const bool forced = false;
    if (esp_event_post(ROAM_EVENT, ROAM_EVENT_CHECK, &forced, sizeof(forced), 0) != ESP_OK)
        schedule_check(ROAM_BUSY_RETRY_MS); // Event queue full: try again
}

bool scan_running()
{
    return s_scan_running && now_ms() - s_scan_started_ms < ROAM_SCAN_TIMEOUT_MS;
}

/// Remember that an access point refused a move, in its own entry or the oldest one.
void note_failure(const uint8_t* bssid)
{
    Failure* slot = &s_failures[0];
    for (Failure& failure : s_failures)
    {
        if (memcmp(failure.bssid, bssid, sizeof(failure.bssid)) == 0)
        {
            slot = &failure;
            break;
        }
        if (failure.ms < slot->ms)
            slot = &failure;
    }
    memcpy(slot->bssid, bssid, sizeof(slot->bssid));
    slot->ms = now_ms();
}

bool recently_failed(const uint8_t* bssid)
{
    for (const Failure& failure : s_failures)
    {
        if (failure.ms != 0 && memcmp(failure.bssid, bssid, sizeof(failure.bssid)) == 0)
            return now_ms() - failure.ms < ROAM_FAILED_SKIP_MS;
    }
    return false;
}

/// End a move that went wrong and join the network again from scratch.
void abandon_move()
{
    s_move       = Move::NONE;
    s_just_moved = true;
    cancel_check();
    espwifi_reconnect();
}

/// Give up on a move that joined but got no address: the disconnect lets the normal reconnect run.
void check_move_timeout()
{
    const int64_t left = s_move_started_ms + ROAM_MOVE_TIMEOUT_MS - now_ms();
    if (left > 0)
    {
        schedule_check(left);
        return;
    }
    ESP_LOGW(TAG, "roam: move to " MACSTR " timed out, join the strongest access point",
             MAC2STR(s_target.bssid));
    note_failure(s_target.bssid);
    abandon_move();
}

/// Look at the signal and scan for the other access points when it is poor or the check is forced.
/// event_rssi is the average signal of the threshold event that caused the check, or 0.
void check(bool forced, int event_rssi)
{
    if (s_move != Move::NONE)
    {
        check_move_timeout();
        return;
    }
    if (!is_wifi_connected())
        return;
    if (scan_running() || espwifi_screen_scan_running())
    {
        schedule_check(ROAM_BUSY_RETRY_MS);
        return;
    }
    if (esp_wifi_sta_get_ap_info(&s_ap) != ESP_OK)
        return;
    // The event reports an average, which can sit below the threshold while one reading is above.
    const int signal = event_rssi != 0 && event_rssi < s_ap.rssi ? event_rssi : s_ap.rssi;
    if (!forced)
    {
        if (signal > s_rssi_poor + ROAM_HYSTERESIS_DB)
        {
            ESP_LOGI(TAG, "roam: stay on " MACSTR " at %d dBm, signal is fine", MAC2STR(s_ap.bssid),
                     signal);
            watch_signal();
            return;
        }
        if (signal > s_rssi_poor)
        {
            // Close to the threshold: look again later without scanning, and hear about a drop
            // below it straight away.
            esp_wifi_set_rssi_threshold(s_rssi_poor);
            schedule_backoff();
            return;
        }
        const int64_t wait = s_last_scan_ms + ROAM_MIN_SCAN_GAP_MS - now_ms();
        if (s_last_scan_ms != 0 && wait > 0)
        {
            schedule_check(wait);
            return;
        }
    }

    wifi_scan_config_t scan = {};
    scan.ssid               = s_ap.ssid;
    scan.scan_type          = WIFI_SCAN_TYPE_ACTIVE;
    if (esp_wifi_scan_start(&scan, false) != ESP_OK)
    {
        schedule_check(ROAM_BUSY_RETRY_MS);
        return;
    }
    s_scan_running       = true;
    s_scan_started_ms    = now_ms();
    s_last_scan_ms       = s_scan_started_ms;
    s_scan_keeps_backoff = forced || event_rssi != 0;
}

void start_move(const Node& node, int rssi)
{
    ESP_LOGI(TAG, "roam: move from " MACSTR " at %d dBm to " MACSTR " at %d dBm, channel %d",
             MAC2STR(s_ap.bssid), rssi, MAC2STR(node.bssid), node.rssi, node.channel);
    cancel_check();
    s_target          = node;
    s_attempts        = 0;
    s_move_started_ms = now_ms();
    s_move            = Move::LEAVING;
    if (esp_wifi_disconnect() != ESP_OK)
    {
        s_move = Move::NONE;
        schedule_backoff();
        return;
    }
    schedule_check(ROAM_MOVE_TIMEOUT_MS);
}

/// Move to the strongest other access point of the last scan if it is clearly stronger.
void decide(bool keep_backoff)
{
    if (!is_wifi_connected() || s_move != Move::NONE || esp_wifi_sta_get_ap_info(&s_ap) != ESP_OK)
        return;

    int         rssi = s_ap.rssi;
    const Node* best = nullptr;
    Node        best_copy;
    {
        std::lock_guard<std::mutex> lock(s_nodes_mutex);
        for (int i = 0; i < s_node_count; i++)
        {
            if (memcmp(s_nodes[i].bssid, s_ap.bssid, sizeof(s_ap.bssid)) == 0)
                rssi = s_nodes[i].rssi; // Measured by the same scan as the others
            else if (recently_failed(s_nodes[i].bssid))
                continue;
            else if (best == nullptr || s_nodes[i].rssi > best->rssi)
                best = &s_nodes[i];
        }
        if (best != nullptr)
            best_copy = *best;
    }

    if (best != nullptr && best_copy.rssi >= rssi + ROAM_MARGIN_DB)
    {
        if (!espwifi_screen_scan_running())
        {
            start_move(best_copy, rssi);
            return;
        }
        // The Wi-Fi screen waits for the radio; move at the next check.
        ESP_LOGI(TAG, "roam: move to " MACSTR " put off while the Wi-Fi screen scans",
                 MAC2STR(best_copy.bssid));
        schedule_check(ROAM_BUSY_RETRY_MS);
        return;
    }
    if (best != nullptr)
        ESP_LOGI(TAG, "roam: stay on " MACSTR " at %d dBm, best other " MACSTR " at %d dBm",
                 MAC2STR(s_ap.bssid), rssi, MAC2STR(best_copy.bssid), best_copy.rssi);
    else
        ESP_LOGI(TAG, "roam: stay on " MACSTR " at %d dBm, no other access point",
                 MAC2STR(s_ap.bssid), rssi);

    if (rssi > s_rssi_poor + ROAM_HYSTERESIS_DB)
    {
        watch_signal();
        return;
    }
    // Still poor: hear about a further drop, and look again after the back-off anyway.
    esp_wifi_set_rssi_threshold(rssi - ROAM_HYSTERESIS_DB);
    if (!keep_backoff)
        schedule_backoff();
    else if (s_next_check_ms == 0)
        schedule_check(s_backoff_ms);
}

void event_handler(void*, esp_event_base_t base, int32_t id, void* data)
{
    if (base == ROAM_EVENT && id == ROAM_EVENT_CHECK)
    {
        check(*(const bool*) data, 0);
    }
    else if (base == ROAM_EVENT && id == ROAM_EVENT_JOIN)
    {
        if (is_wifi_connected() && s_move == Move::NONE && !scan_running() &&
            esp_wifi_sta_get_ap_info(&s_ap) == ESP_OK)
            start_move(*(const Node*) data, s_ap.rssi);
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_BSS_RSSI_LOW)
    {
        const auto* event = (const wifi_event_bss_rssi_low_t*) data;
        ESP_LOGI(TAG, "roam: signal dropped to %d dBm", (int) event->rssi);
        // Even with a back-off check pending; the gap between scans keeps this from scanning often.
        if (!scan_running() && s_move == Move::NONE)
            check(false, event->rssi != 0 ? event->rssi : s_rssi_poor);
    }
}

void print_status()
{
    wifi_ap_record_t ap;
    if (is_wifi_connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
        printf("Connected to %s, access point " MACSTR " on channel %d, signal %d dBm\n",
               (const char*) ap.ssid, MAC2STR(ap.bssid), ap.primary, ap.rssi);
    else
        printf("Not connected\n");

    printf("Roaming: below %d dBm, moves to an access point %d dB stronger. ", s_rssi_poor,
           ROAM_MARGIN_DB);
    const int64_t next = s_next_check_ms;
    if (s_move != Move::NONE)
        printf("Moving to " MACSTR ", attempt %d\n", MAC2STR(s_target.bssid), s_attempts);
    else if (scan_running())
        printf("Scanning\n");
    else if (next != 0)
        printf("Next check in %lld s\n", (long long) ((next - now_ms() + 999) / 1000));
    else
        printf("Waiting for the signal to drop\n");
    printf("Moves since boot: %d\n", s_moves.load());
}

void print_nodes()
{
    wifi_ap_record_t ap;
    const bool       connected = is_wifi_connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;

    std::lock_guard<std::mutex> lock(s_nodes_mutex);
    if (s_nodes_ms == 0)
    {
        printf("No scan yet: run 'wifi roam'\n");
        return;
    }
    printf("Access points of the network, scanned %lld s ago:\n",
           (long long) ((now_ms() - s_nodes_ms) / 1000));
    for (int i = 0; i < s_node_count; i++)
    {
        const Node& node    = s_nodes[i];
        const bool  current = connected && memcmp(node.bssid, ap.bssid, sizeof(ap.bssid)) == 0;
        printf("%c " MACSTR "  channel %2d  %4d dBm\n", current ? '*' : ' ', MAC2STR(node.bssid),
               node.channel, node.rssi);
    }
}

struct
{
    struct arg_str* action;
    struct arg_str* bssid;
    struct arg_end* end;
} s_cmd_args;

/// Post a move to the access point named by a BSSID, for testing. Its channel comes from the last
/// scan when it is listed there; otherwise the driver searches every channel for it.
int post_join(const char* text)
{
    Node         node = {};
    unsigned int b[6];
    if (text == nullptr ||
        sscanf(text, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6)
    {
        printf("Usage: wifi join <bssid>\n");
        return 1;
    }
    for (int i = 0; i < 6; i++)
        node.bssid[i] = (uint8_t) b[i];
    {
        std::lock_guard<std::mutex> lock(s_nodes_mutex);
        for (int i = 0; i < s_node_count; i++)
            if (memcmp(s_nodes[i].bssid, node.bssid, sizeof(node.bssid)) == 0)
                node = s_nodes[i];
    }
    if (esp_event_post(ROAM_EVENT, ROAM_EVENT_JOIN, &node, sizeof(node), pdMS_TO_TICKS(100)) !=
        ESP_OK)
        return 1;
    printf("Moving; the result is logged as 'roam:'\n");
    return 0;
}

int wifi_cmd(int argc, char** argv)
{
    if (arg_parse(argc, argv, (void**) &s_cmd_args) != 0)
    {
        arg_print_errors(stderr, s_cmd_args.end, argv[0]);
        return 1;
    }
    const char* action = s_cmd_args.action->sval[0];
    if (strcmp(action, "status") == 0)
    {
        print_status();
    }
    else if (strcmp(action, "nodes") == 0)
    {
        print_nodes();
    }
    else if (strcmp(action, "scan") == 0)
    {
        espwifi_scan();
        printf("Scanning for every network; 'wifi nodes' lists the result\n");
    }
    else if (strcmp(action, "join") == 0)
    {
        return post_join(s_cmd_args.bssid->count > 0 ? s_cmd_args.bssid->sval[0] : nullptr);
    }
    else if (strcmp(action, "roam") == 0)
    {
        const bool forced = true;
        if (esp_event_post(ROAM_EVENT, ROAM_EVENT_CHECK, &forced, sizeof(forced),
                           pdMS_TO_TICKS(100)) != ESP_OK)
            return 1;
        printf("Roaming check started; its decision is logged as 'roam:'\n");
    }
    else
    {
        printf("Unknown action: %s\n", action);
        return 1;
    }
    return 0;
}
} // namespace

void roam_init(void)
{
    s_rssi_poor = s_roam_rssi.get();
    if (s_rssi_poor < -100 || s_rssi_poor > -30)
        s_rssi_poor = ROAM_RSSI_DEFAULT;

    const esp_timer_create_args_t timer_args = {
        .callback              = timer_cb,
        .arg                   = nullptr,
        .dispatch_method       = ESP_TIMER_TASK,
        .name                  = "roam",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_timer));
    esp_event_handler_register(ROAM_EVENT, ESP_EVENT_ANY_ID, event_handler, nullptr);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_BSS_RSSI_LOW, event_handler, nullptr);

    s_cmd_args.action           = arg_str1(NULL, NULL, "<action>",
                                           "'status'; 'nodes', the access points of the network seen by the "
                                                     "last scan; 'scan' for every network; 'roam' to check now; "
                                                     "'join <bssid>' to move to one access point");
    s_cmd_args.bssid            = arg_str0(NULL, NULL, "<bssid>", "access point for 'join'");
    s_cmd_args.end              = arg_end(2);
    const esp_console_cmd_t cmd = {
        .command        = "wifi",
        .help           = "Show the access point in use and the others of the network, or roam",
        .hint           = NULL,
        .func           = &wifi_cmd,
        .argtable       = &s_cmd_args,
        .func_w_context = NULL,
        .context        = NULL,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

void roam_reset(void)
{
    s_move         = Move::NONE;
    s_scan_running = false;
    s_bssid_locked = false;
    s_just_moved   = false;
    s_backoff_ms   = ROAM_BACKOFF_MIN_MS;
    s_last_scan_ms = 0;
    cancel_check();
    std::lock_guard<std::mutex> lock(s_nodes_mutex);
    s_node_count = 0;
    s_nodes_ms   = 0;
}

void roam_on_connected(void)
{
    if (esp_wifi_sta_get_ap_info(&s_ap) != ESP_OK)
        return;
    if (s_move == Move::JOINING)
    {
        s_move       = Move::NONE;
        s_just_moved = true;
        s_moves++;
        ESP_LOGI(TAG, "roam: joined " MACSTR " at %d dBm after %lld ms offline",
                 MAC2STR(s_ap.bssid), s_ap.rssi, (long long) (now_ms() - s_move_started_ms));
    }
    esp_wifi_set_rssi_threshold(s_rssi_poor);
    if (s_ap.rssi > s_rssi_poor + ROAM_HYSTERESIS_DB)
    {
        s_backoff_ms = ROAM_BACKOFF_MIN_MS;
        cancel_check();
    }
    else if (s_just_moved.exchange(false))
    {
        schedule_backoff();
    }
    else
    {
        schedule_check(ROAM_FIRST_CHECK_MS);
    }
}

bool roam_on_disconnected(uint8_t reason)
{
    const Move move = s_move;
    s_scan_running  = false; // The reconnect cancels a roam scan
    if (move == Move::NONE)
    {
        cancel_check();
        if (s_bssid_locked)
            lock_bssid(nullptr);
        return false;
    }

    if (move == Move::LEAVING)
    {
        lock_bssid(&s_target);
        s_move = Move::JOINING;
    }
    else
    {
        ESP_LOGW(TAG, "roam: " MACSTR " refused the connection, reason %d, attempt %d of %d",
                 MAC2STR(s_target.bssid), reason, s_attempts, ROAM_MOVE_ATTEMPTS);
    }

    if (s_attempts < ROAM_MOVE_ATTEMPTS)
    {
        s_attempts++;
    }
    else
    {
        ESP_LOGW(TAG, "roam: give up on " MACSTR ", join the strongest access point",
                 MAC2STR(s_target.bssid));
        note_failure(s_target.bssid);
        s_move       = Move::NONE;
        s_just_moved = true;
        cancel_check();
        lock_bssid(nullptr);
    }
    if (esp_wifi_connect() != ESP_OK)
    {
        // No event follows a connect that did not start.
        ESP_LOGW(TAG, "roam: could not start joining, join the network again");
        abandon_move();
    }
    return true;
}

bool roam_scan_running(void)
{
    return scan_running();
}

bool roam_busy(void)
{
    return scan_running() || s_move != Move::NONE;
}

void roam_on_scan_done(const wifi_ap_record_t* records, int count)
{
    if (esp_wifi_get_config(WIFI_IF_STA, &s_config) == ESP_OK)
    {
        const char*                 ssid = (const char*) s_config.sta.ssid;
        std::lock_guard<std::mutex> lock(s_nodes_mutex);
        s_node_count = 0;
        for (int i = 0; i < count && s_node_count < ROAM_MAX_NODES; i++)
        {
            if (strncmp((const char*) records[i].ssid, ssid, sizeof(s_config.sta.ssid)) != 0)
                continue;
            Node& node = s_nodes[s_node_count++];
            memcpy(node.bssid, records[i].bssid, sizeof(node.bssid));
            node.rssi    = records[i].rssi;
            node.channel = records[i].primary;
        }
        s_nodes_ms = now_ms();
    }

    if (s_scan_running.exchange(false))
        decide(s_scan_keeps_backoff);
}
