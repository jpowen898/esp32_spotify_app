#include <stdio.h>
#include "wifi.h"
#include "roam.h"
#include "esp_event.h" // Event
#include "nvs_flash.h" // NVS storage
#include "Param.h"
#include <stdlib.h>
#include <string.h>
#include <string>
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_console.h"
#include "linenoise/linenoise.h"
#include "argtable3/argtable3.h"
#include "esp_pm.h"
#include "esp_private/esp_clk.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"
#include "lwip/inet.h"
#include "esp_timer.h"
#include <atomic>
#include <mutex>

// Non volatile storage of wifi ssid and password

params::Param<std::string>      s_ssid{"wifi_ssid", std::string("")};
params::Param<params::password> s_password{"wifi_password", params::password("")};
static bool                     s_wifiConnected = false;

#define MAX_RECONNECT_TIMES (5)

#define MAX_SCAN_RECORDS (24)
#define SCAN_TIMEOUT_MS (12000)
#define RSSI_SAMPLE_MS (5000)
#define RSSI_REPORT_STEP (3) ///< dB the signal moves before the status counts as changed

// Retries of the strongest access point before the driver tries the next one, as a mesh node
// can refuse the first association after the knob was reset without leaving it.
#define AP_FAILURE_RETRIES (2)
// Retries before a password typed on the screen is reported as wrong.
#define NEW_PASSWORD_TRIES (2)
// After giving up on the network, try it again this often (a router or mesh can take minutes to
// come back); and shortly when the driver refuses to start a connection.
#define RETRY_SLOW_MS (60000)
#define RETRY_SOON_MS (5000)
#define GUARD_PERIOD_MS (30000)
// No attempt, scan or move goes this long without a station event; three handshake timeouts or
// a slow DHCP answer stay well under it.
#define GUARD_QUIET_MS (90000)

// Requests from other tasks, handled on the default event loop with the station events so that
// they never interleave with roaming.
ESP_EVENT_DEFINE_BASE(ESPWIFI_EVENT);
enum
{
    ESPWIFI_EVENT_CONNECT, ///< Data: connect_request_t
    ESPWIFI_EVENT_SCAN,
    ESPWIFI_EVENT_RETRY,
    ESPWIFI_EVENT_GUARD,
};

typedef struct
{
    char ssid[ESPWIFI_SSID_LEN];
    char password[65];
    bool new_credentials;
} connect_request_t;

static void        start_connection(const char* ssid, const char* password, bool new_credentials);
static void        start_scan();
static void        restart_connection();
const static char* TAG               = "WIFI";
static int         s_reconnect_times = 0;

// What the Wi-Fi settings screen shows. s_mutex guards the strings and the network list.
static std::mutex            s_mutex;
static std::atomic<int>      s_state{ESPWIFI_IDLE};
static std::atomic<bool>     s_wrong_password{false};
static std::atomic<bool>     s_scanning{false};
static std::atomic<bool>     s_scan_wanted{false};   ///< A scan waits for the radio to be free
static std::atomic<bool>     s_resume_wanted{false}; ///< Go back to joining after the scan
static std::atomic<bool>     s_ap_missing{false};    ///< With ESPWIFI_FAILED: network not found
static std::atomic<int64_t>  s_scan_started_ms{0};
static std::atomic<uint32_t> s_change_count{0};
static std::atomic<int>      s_rssi{0}; ///< Signal last reported in the status
static std::atomic<uint32_t> s_signal_change_count{0};
static int64_t               s_rssi_sampled_ms = 0;
static bool s_new_credentials = false; ///< Typed on the screen and not yet seen to work
static bool s_ignore_leave    = false; ///< start_connection() dropped a link or an attempt
static esp_timer_handle_t   s_retry_timer;
static esp_timer_handle_t   s_guard_timer;
static std::atomic<int64_t> s_activity_ms{0}; ///< Last station event, connect or scan start
static char                 s_target_ssid[ESPWIFI_SSID_LEN];
static espwifi_network_t    s_networks[ESPWIFI_MAX_NETWORKS];
static int                  s_network_count = 0;
static wifi_ap_record_t     s_scan_records[MAX_SCAN_RECORDS];

static void set_target_ssid(const char* ssid)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    strlcpy(s_target_ssid, ssid, sizeof(s_target_ssid));
}

static void note_activity()
{
    s_activity_ms = esp_timer_get_time() / 1000;
}

static void try_start_scan()
{
    if (s_scan_wanted && esp_wifi_scan_start(NULL, false) == ESP_OK)
    {
        s_scan_wanted = false;
        note_activity();
    }
}

static void retry_timer_cb(void* arg)
{
    if (esp_event_post(ESPWIFI_EVENT, ESPWIFI_EVENT_RETRY, NULL, 0, 0) != ESP_OK)
    {
        esp_timer_start_once(s_retry_timer, RETRY_SOON_MS * 1000);
    }
}

static void guard_timer_cb(void* arg)
{
    esp_event_post(ESPWIFI_EVENT, ESPWIFI_EVENT_GUARD, NULL, 0, 0); // A full queue waits a period
}

static void schedule_retry(int64_t delay_ms)
{
    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, delay_ms * 1000);
}

/// Start connecting. ESP_ERR_WIFI_CONN means an attempt is still running and its event follows;
/// after any other refusal no event follows, so try again shortly.
static void connect_or_retry()
{
    const esp_err_t err = esp_wifi_connect();
    if (err == ESP_OK)
    {
        esp_timer_stop(s_retry_timer);
        note_activity();
    }
    else if (err != ESP_ERR_WIFI_CONN)
    {
        schedule_retry(RETRY_SOON_MS);
    }
}

/// A new password was refused: wait for the user to type another one.
static bool password_refused()
{
    return s_new_credentials && s_wrong_password;
}

/// Go back to joining the network that a scan interrupted.
static void resume_connection()
{
    if (!s_scan_wanted && s_resume_wanted.exchange(false) && !s_wifiConnected)
    {
        s_reconnect_times = 0;
        s_state           = ESPWIFI_CONNECTING;
        connect_or_retry();
    }
}

static bool is_password_failure(uint8_t reason)
{
    return reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_AUTH_FAIL ||
           reason == WIFI_REASON_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_MIC_FAILURE;
}

static void wifi_event_any_handler(void* arg, esp_event_base_t event_base, int32_t event_id,
                                   void* event_data)
{
    ESP_LOGI(TAG, "WiFi event: 0x%" PRIx32, event_id);
}

static void wifi_event_disconnected_handler(void* arg, esp_event_base_t event_base,
                                            int32_t event_id, void* event_data)
{
    const wifi_event_sta_disconnected_t* event = (wifi_event_sta_disconnected_t*) event_data;
    s_wifiConnected                            = false;
    note_activity();
    ESP_LOGI(TAG, "WIFI_EVENT_STA_DISCONNECTED, reason %d", event->reason);
    const int max_tries = s_new_credentials && is_password_failure(event->reason)
                              ? NEW_PASSWORD_TRIES
                              : MAX_RECONNECT_TIMES;
    // Events come in order, so the leave of the dropped link, if the driver sends one, is the first
    // disconnect after start_connection(); any other reason already belongs to the new attempt.
    const bool own_leave = s_ignore_leave && (event->reason == WIFI_REASON_ASSOC_LEAVE ||
                                              event->reason == WIFI_REASON_STA_LEAVING);
    s_ignore_leave       = false;
    if (own_leave)
    {
        // start_connection() dropped the old link or attempt and is already joining the network.
    }
    else if (roam_on_disconnected(event->reason))
    {
        // A move to another access point; a scan waiting for the radio starts once it is done.
        s_state = ESPWIFI_CONNECTING;
    }
    else if (s_scan_wanted)
    {
        if (s_state == ESPWIFI_CONNECTED || s_state == ESPWIFI_CONNECTING)
        {
            // The link dropped or an attempt failed while the scan waited: join again after it.
            s_resume_wanted = true;
            s_state         = ESPWIFI_CONNECTING;
        }
        // The connection attempt was given up to free the radio for a scan.
        try_start_scan();
    }
    else if (s_reconnect_times++ < max_tries)
    {
        s_state = ESPWIFI_CONNECTING;
        connect_or_retry();
    }
    else
    {
        ESP_LOGE(TAG, "MAX RECONNECT TIME, STOP!");
        if (s_state == ESPWIFI_CONNECTING)
        {
            s_wrong_password = is_password_failure(event->reason);
            s_ap_missing     = event->reason == WIFI_REASON_NO_AP_FOUND;
            s_state          = ESPWIFI_FAILED;
            // Even after a refused new password, which one handshake timeout can fake.
            schedule_retry(RETRY_SLOW_MS);
        }
    }
    s_change_count++;
}
static void wifi_event_scan_done_handler(void* arg, esp_event_base_t event_base, int32_t event_id,
                                         void* event_data)
{
    note_activity();
    uint16_t count = MAX_SCAN_RECORDS;
    if (esp_wifi_scan_get_ap_records(&count, s_scan_records) != ESP_OK)
    {
        count = 0;
    }
    if (roam_scan_running())
    {
        // A scan for the network name only, to choose between its access points.
        roam_on_scan_done(s_scan_records, count);
        try_start_scan();
        return;
    }
    roam_on_scan_done(s_scan_records, count);
    if (!s_scanning)
    {
        // Not asked for by the screen, or given up on by it; the list stays as it was.
        resume_connection();
        return;
    }

    {
        // Records come strongest first; keep the strongest access point of each named network.
        std::lock_guard<std::mutex> lock(s_mutex);
        s_network_count = 0;
        for (int i = 0; i < count && s_network_count < ESPWIFI_MAX_NETWORKS; i++)
        {
            const char* ssid  = (const char*) s_scan_records[i].ssid;
            bool        known = ssid[0] == 0;
            for (int j = 0; j < s_network_count && !known; j++)
            {
                known = strcmp(s_networks[j].ssid, ssid) == 0;
            }
            if (known)
                continue;
            espwifi_network_t& network = s_networks[s_network_count++];
            strlcpy(network.ssid, ssid, sizeof(network.ssid));
            network.rssi    = s_scan_records[i].rssi;
            network.secured = s_scan_records[i].authmode != WIFI_AUTH_OPEN;
        }
    }
    ESP_LOGI(TAG, "Scan found %d access points, %d networks", count, s_network_count);
    s_scanning = false;
    resume_connection();
    s_change_count++;
}

static void wifi_event_connected_handler(void* arg, esp_event_base_t event_base, int32_t event_id,
                                         void* event_data)
{
    ESP_LOGI(TAG, "WIFI_EVENT_STA_CONNECTED");
    s_reconnect_times = 0;
    s_ignore_leave    = false;
    note_activity();
}

static void ip_event_got_ip_handler(void* arg, esp_event_base_t event_base, int32_t event_id,
                                    void* event_data)
{
    ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
    ESP_LOGI(TAG, "STA_GOT_IP:" IPSTR, IP2STR(&event->ip_info.ip));
    vTaskDelay(500 / portTICK_PERIOD_MS);
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
    {
        // The address came after the link dropped; the disconnect already handled that.
        ESP_LOGW(TAG, "Address arrived without a link, ignored");
        return;
    }
    s_wifiConnected = true;
    set_target_ssid((const char*) ap.ssid);
    s_rssi            = ap.rssi;
    s_state           = ESPWIFI_CONNECTED;
    s_new_credentials = false;
    roam_on_connected();
    try_start_scan(); // A scan that waited for a move to finish
    s_change_count++;
}

static void request_handler(void* arg, esp_event_base_t event_base, int32_t event_id,
                            void* event_data)
{
    if (event_id == ESPWIFI_EVENT_CONNECT)
    {
        const connect_request_t* request = (const connect_request_t*) event_data;
        start_connection(request->ssid, request->password, request->new_credentials);
    }
    else if (event_id == ESPWIFI_EVENT_SCAN)
    {
        start_scan();
    }
    else if (event_id == ESPWIFI_EVENT_RETRY)
    {
        if (s_wifiConnected)
            return;
        if (s_scan_wanted || roam_busy())
        {
            // A scan or a move brings the connection back by itself; look again in a while.
            schedule_retry(RETRY_SOON_MS);
        }
        else if (s_state == ESPWIFI_FAILED)
        {
            // Start over from the params, as the last start may not have set the config.
            ESP_LOGI(TAG, "Trying the network again");
            restart_connection();
        }
        else if (s_state == ESPWIFI_CONNECTING)
        {
            connect_or_retry(); // The driver refused to start the attempt
        }
    }
    else if (event_id == ESPWIFI_EVENT_GUARD)
    {
        // Invariant: while offline with a network to join, a station event or the retry timer is
        // always on its way. When neither is, whichever path lost them, the guard starts joining
        // again. A link the driver has no access point for counts as offline.
        wifi_ap_record_t ap;
        const bool       online   = s_wifiConnected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
        const int64_t    quiet_ms = esp_timer_get_time() / 1000 - s_activity_ms;
        if (!online && quiet_ms >= GUARD_QUIET_MS && !esp_timer_is_active(s_retry_timer) &&
            !s_ssid.get().empty())
        {
            ESP_LOGW(TAG, "Guard: offline with nothing in progress for %lld s, joining again",
                     (long long) (quiet_ms / 1000));
            restart_connection();
        }
    }
}

static int initialize_wifi(int argc, char** argv)
{
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    // The network comes from the params at every start, and roaming changes the config often.
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_any_handler, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                               wifi_event_disconnected_handler, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, wifi_event_connected_handler,
                               NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, wifi_event_scan_done_handler,
                               NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, ip_event_got_ip_handler, NULL);

    esp_event_handler_register(ESPWIFI_EVENT, ESP_EVENT_ANY_ID, request_handler, NULL);
    const esp_timer_create_args_t retry_args = {
        .callback              = retry_timer_cb,
        .arg                   = NULL,
        .dispatch_method       = ESP_TIMER_TASK,
        .name                  = "wifi_retry",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&retry_args, &s_retry_timer));
    const esp_timer_create_args_t guard_args = {
        .callback              = guard_timer_cb,
        .arg                   = NULL,
        .dispatch_method       = ESP_TIMER_TASK,
        .name                  = "wifi_guard",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&guard_args, &s_guard_timer));
    note_activity();
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_guard_timer, GUARD_PERIOD_MS * 1000));
    roam_init();

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    /* always enable wifi sleep */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
    ESP_LOGI(TAG, "initialize_wifi DONE.");
    return 0;
}

/// Join a network, dropping the current one or any attempt in progress first.
static void start_connection(const char* ssid, const char* password, bool new_credentials)
{
    static wifi_config_t wifi_config; // Off the small event loop stack
    wifi_config                 = {};
    wifi_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    // A new password gets no driver retries, so that a wrong one is reported quickly.
    wifi_config.sta.failure_retry_cnt = new_credentials ? 0 : AP_FAILURE_RETRIES;
    strlcpy((char*) wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid));
    if (password[0] != 0)
    {
        strlcpy((char*) wifi_config.sta.password, password, sizeof(wifi_config.sta.password));
        wifi_config.sta.threshold.authmode = WIFI_AUTH_WEP;
    }

    s_scan_wanted   = false;
    s_resume_wanted = false;
    s_scanning      = false;
    esp_wifi_scan_stop();
    roam_reset();
    esp_timer_stop(s_retry_timer);
    s_ignore_leave = s_wifiConnected || s_state == ESPWIFI_CONNECTING;
    esp_wifi_disconnect();

    set_target_ssid(ssid);
    s_new_credentials = new_credentials;
    s_wrong_password  = false;
    s_reconnect_times = 0;
    s_state           = ESPWIFI_CONNECTING;
    note_activity();
    ESP_LOGI(TAG, "Connecting to %s...", ssid);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err == ESP_OK)
    {
        err = esp_wifi_connect();
    }
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not start connecting: %s", esp_err_to_name(err));
        s_state = ESPWIFI_FAILED;
        schedule_retry(RETRY_SOON_MS);
    }
    s_change_count++;
}

/// Join the stored network again from scratch, on the event loop.
static void restart_connection()
{
    const std::string      ssid     = s_ssid.get();
    const params::password password = s_password.get();
    start_connection(ssid.c_str(), password.c_str(), s_new_credentials);
}

typedef struct
{
    struct arg_str* ssid;
    struct arg_str* password;
    struct arg_int* channel;
    struct arg_end* end;
} sta_connect_args_t;
static sta_connect_args_t connect_args;

static int cmd_do_sta_connect(int argc, char** argv)
{
    int nerrors = arg_parse(argc, argv, (void**) &connect_args);

    if (nerrors != 0)
    {
        arg_print_errors(stderr, connect_args.end, argv[0]);
        return 1;
    }

    wifi_config_t wifi_config = {
        .sta =
            {
                .scan_method = WIFI_ALL_CHANNEL_SCAN,
                .sort_method = WIFI_CONNECT_AP_BY_SIGNAL,
            },
    };

    const char* ssid = connect_args.ssid->sval[0];
    memcpy((char*) wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid));
    const char* pass = connect_args.password->sval[0];
    if (connect_args.password->count > 0)
    {
        memcpy((char*) wifi_config.sta.password, pass, sizeof(wifi_config.sta.password));
        wifi_config.sta.threshold.authmode = WIFI_AUTH_WEP;
    }
    if (connect_args.channel->count > 0)
    {
        wifi_config.sta.channel = (uint8_t) (connect_args.channel->ival[0]);
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_LOGI(TAG, "Connecting to %s...", ssid);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    s_reconnect_times = 0;
    esp_err_t err     = esp_wifi_connect();
    ESP_LOGI(TAG, "WIFI_CONNECT_START, ret: 0x%x", err);
    return 0;
}

static void register_sta_connect(void)
{
    connect_args.ssid           = arg_str1(NULL, NULL, "<ssid>", "SSID of AP");
    connect_args.password       = arg_str0(NULL, NULL, "<pass>", "password of AP");
    connect_args.channel        = arg_int0("n", "channel", "<channel>", "channel of AP");
    connect_args.end            = arg_end(2);
    const esp_console_cmd_t cmd = {.command  = "sta_connect",
                                   .help     = "WiFi is station mode, join specified soft-AP",
                                   .hint     = NULL,
                                   .func     = &cmd_do_sta_connect,
                                   .argtable = &connect_args};
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

typedef struct
{
    struct arg_str* type;
    struct arg_end* end;
} light_sleep_args_t;
static light_sleep_args_t sleep_args;

static int cmd_do_light_sleep(int argc, char** argv)
{
    int nerrors = arg_parse(argc, argv, (void**) &sleep_args);
    if (nerrors != 0)
    {
        arg_print_errors(stderr, sleep_args.end, argv[0]);
        return 1;
    }
    const char* sleep_type = sleep_args.type->sval[0];
    if (!strcmp(sleep_type, "enable"))
    {
        esp_pm_config_t pm_config = {
            .max_freq_mhz       = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
            .min_freq_mhz       = esp_clk_xtal_freq() / 1000000,
            .light_sleep_enable = true,
        };
        ESP_ERROR_CHECK(esp_pm_configure(&pm_config));
        ESP_LOGI(TAG, "LIGHT_SLEEP_ENABLED,OK");
    }
    else
    {
        ESP_LOGE(TAG, "invalid arg!");
        return 1;
    }

    return 0;
}

static void register_light_sleep(void)
{
    sleep_args.type             = arg_str1(NULL, NULL, "<type>", "light sleep mode: enable");
    sleep_args.end              = arg_end(2);
    const esp_console_cmd_t cmd = {
        .command  = "light_sleep",
        .help     = "Config light sleep mode",
        .hint     = NULL,
        .func     = &cmd_do_light_sleep,
        .argtable = &sleep_args,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

typedef struct
{
    struct arg_str* host;
    struct arg_end* end;
} ping_args_t;
static ping_args_t ping_args;
static void        cmd_ping_on_ping_success(esp_ping_handle_t hdl, void* args)
{
    uint8_t   ttl;
    uint16_t  seqno;
    uint32_t  elapsed_time, recv_len;
    ip_addr_t target_addr;
    esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof(seqno));
    esp_ping_get_profile(hdl, ESP_PING_PROF_TTL, &ttl, sizeof(ttl));
    esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target_addr, sizeof(target_addr));
    esp_ping_get_profile(hdl, ESP_PING_PROF_SIZE, &recv_len, sizeof(recv_len));
    esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed_time, sizeof(elapsed_time));
    ESP_LOGI(TAG, "%lu bytes from %s icmp_seq=%u ttl=%u time=%lu ms", recv_len,
             ipaddr_ntoa((ip_addr_t*) &target_addr), seqno, ttl, elapsed_time);
}
static void cmd_ping_on_ping_timeout(esp_ping_handle_t hdl, void* args)
{
    uint16_t  seqno;
    ip_addr_t target_addr;
    esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof(seqno));
    esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target_addr, sizeof(target_addr));
    ESP_LOGI(TAG, "From %s icmp_seq=%d timeout", ipaddr_ntoa((ip_addr_t*) &target_addr), seqno);
}
static void cmd_ping_on_ping_end(esp_ping_handle_t hdl, void* args)
{
    ip_addr_t target_addr;
    uint32_t  transmitted;
    uint32_t  received;
    uint32_t  total_time_ms;
    esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &transmitted, sizeof(transmitted));
    esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &received, sizeof(received));
    esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target_addr, sizeof(target_addr));
    esp_ping_get_profile(hdl, ESP_PING_PROF_DURATION, &total_time_ms, sizeof(total_time_ms));
    uint32_t loss = (uint32_t) ((1 - ((float) received) / transmitted) * 100);
    ESP_LOGI(TAG, "\n--- %s ping statistics ---", ipaddr_ntoa(&target_addr));
    ESP_LOGI(TAG, "%lu packets transmitted, %lu received, %lu%% packet loss, time %lums",
             transmitted, received, loss, total_time_ms);
    // delete the ping sessions, so that we clean up all resources and can create a new ping session
    // we don't have to call delete function in the callback, instead we can call delete function from other tasks
    esp_ping_delete_session(hdl);
}
static int do_ping_cmd(int argc, char** argv)
{
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.task_stack_size   = 4096;
    ip_addr_t target_addr    = {0};

    int nerrors = arg_parse(argc, argv, (void**) &ping_args);
    if (nerrors != 0)
    {
        arg_print_errors(stderr, ping_args.end, argv[0]);
        return 1;
    }

    // if (!g_nan_netif)
    // {
    //     ESP_LOGE(TAG, "NAN not started successfully");
    //     return 1;
    // }

    if (ping_args.host->count)
    {
        /* convert ip6 string to ip6 address */
        ipaddr_aton(ping_args.host->sval[0], &target_addr);
    }
    else
    {
        ESP_LOGE(TAG, "No Active datapath for ping");
        return 1;
    }

    config.target_addr = target_addr;
    // config.interface   = esp_netif_get_netif_impl_index(g_nan_netif);

    /* set callback functions */
    esp_ping_callbacks_t cbs = {
        .on_ping_success = cmd_ping_on_ping_success,
        .on_ping_timeout = cmd_ping_on_ping_timeout,
        .on_ping_end     = cmd_ping_on_ping_end,
    };
    esp_ping_handle_t ping;
    if (esp_ping_new_session(&config, &cbs, &ping) == ESP_OK)
    {
        ESP_LOGI(TAG, "Pinging Peer with IPv6 addr %s", ipaddr_ntoa((ip_addr_t*) &target_addr));
        esp_ping_start(ping);
        return 0;
    }
    else
    {
        ESP_LOGI(TAG, "Failed to ping Peer with IPv6 addr %s",
                 ipaddr_ntoa((ip_addr_t*) &target_addr));
        return 1;
    }
    return 0;
}
void register_ping_cmd(void)
{
    ping_args.host = arg_str1(NULL, NULL, "<host>", "Host address");
    ping_args.end  = arg_end(1);

    const esp_console_cmd_t ping_cmd = {.command  = "ping",
                                        .help     = "send ICMP ECHO_REQUEST to network hosts",
                                        .hint     = NULL,
                                        .func     = &do_ping_cmd,
                                        .argtable = &ping_args};

    ESP_ERROR_CHECK(esp_console_cmd_register(&ping_cmd));
}

extern void register_wifi_cmd(void)
{
    register_sta_connect();
    register_light_sleep();
    register_ping_cmd();
}

void espwifi_Init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    // esp_netif_create_default_wifi_ap();

    register_wifi_cmd();

    initialize_wifi(0, NULL); // initialize wifi on startup

    // auto connect if ssid is set; an empty password means an open network
    if (s_ssid.get().length())
    {
        espwifi_reconnect();
    }
}

/// Start the scan asked for by espwifi_scan(), on the event loop.
static void start_scan()
{
    if (!s_scan_wanted)
        return; // Given up on by the screen already
    if (roam_busy())
    {
        // Starts once the roaming scan or move is done.
        return;
    }
    if (!s_wifiConnected)
    {
        // A connection attempt keeps the radio busy, so it is put off until the scan is done. If
        // one was running the scan starts from the disconnect event instead of right here.
        const bool joining =
            s_state == ESPWIFI_CONNECTING || (s_state == ESPWIFI_FAILED && !password_refused());
        s_resume_wanted   = s_resume_wanted || joining;
        s_reconnect_times = MAX_RECONNECT_TIMES;
        s_state           = ESPWIFI_IDLE;
        s_ignore_leave    = false; // The leave of this disconnect starts the scan
        esp_wifi_disconnect();
    }
    try_start_scan();
    s_change_count++;
}

void espwifi_scan(void)
{
    s_scan_started_ms = esp_timer_get_time() / 1000;
    s_scanning        = true;
    s_scan_wanted     = true;
    esp_event_post(ESPWIFI_EVENT, ESPWIFI_EVENT_SCAN, NULL, 0, pdMS_TO_TICKS(100));
    s_change_count++;
}

/// Ask the event loop to join a network.
static void post_connect(const char* ssid, const char* password, bool new_credentials)
{
    connect_request_t request = {};
    strlcpy(request.ssid, ssid, sizeof(request.ssid));
    strlcpy(request.password, password, sizeof(request.password));
    request.new_credentials = new_credentials;
    if (esp_event_post(ESPWIFI_EVENT, ESPWIFI_EVENT_CONNECT, &request, sizeof(request),
                       pdMS_TO_TICKS(100)) != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not queue the connection to %s", ssid);
        s_state = ESPWIFI_FAILED;
        if (!s_wifiConnected)
            schedule_retry(RETRY_SOON_MS);
        s_change_count++;
    }
    memset(&request, 0, sizeof(request));
}

int espwifi_get_networks(espwifi_network_t* networks, int max)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    const int                   count = s_network_count < max ? s_network_count : max;
    memcpy(networks, s_networks, count * sizeof(espwifi_network_t));

    // The stored network stops counting as saved once it was in range and still could not be
    // joined, so that the password gets asked for again.
    const bool refused =
        s_state == ESPWIFI_FAILED && !s_ap_missing && s_ssid.get() == s_target_ssid;
    for (int i = 0; i < count; i++)
    {
        networks[i].saved = !refused && s_ssid.get() == networks[i].ssid;
    }
    return count;
}

void espwifi_connect(const char* ssid, const char* password)
{
    s_ssid.set(std::string(ssid));
    s_password.set(params::password(password));
    post_connect(ssid, password, true);
}

void espwifi_reconnect(void)
{
    post_connect(s_ssid.get().c_str(), s_password.get().c_str(), false);
}

void espwifi_get_status(espwifi_status_t* status)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    status->state          = (espwifi_state_t) s_state.load();
    status->wrong_password = s_wrong_password;
    status->scanning       = s_scanning;
    status->rssi           = s_state == ESPWIFI_CONNECTED ? s_rssi.load() : 0;
    strlcpy(status->ssid, s_target_ssid, sizeof(status->ssid));
}

uint32_t espwifi_change_count(void)
{
    if (s_scanning && esp_timer_get_time() / 1000 - s_scan_started_ms > SCAN_TIMEOUT_MS)
    {
        // The scan never started or never finished; stop reporting it as running.
        s_scan_wanted = false;
        s_scanning    = false;
        resume_connection();
        s_change_count++;
    }

    const int64_t now_ms = esp_timer_get_time() / 1000;
    if (s_wifiConnected && now_ms - s_rssi_sampled_ms > RSSI_SAMPLE_MS)
    {
        s_rssi_sampled_ms = now_ms;
        const int rssi    = get_wifi_rssi();
        if (rssi != 0 && abs(rssi - s_rssi) >= RSSI_REPORT_STEP)
        {
            s_rssi = rssi;
            s_signal_change_count++;
        }
    }
    return s_change_count;
}

uint32_t espwifi_signal_change_count(void)
{
    return s_signal_change_count;
}

bool espwifi_screen_scan_running(void)
{
    return s_scanning;
}

bool is_wifi_connected()
{
    return s_wifiConnected;
}
int get_wifi_rssi()
{
    if (is_wifi_connected())
    {
        wifi_ap_record_t ap_info;
        esp_err_t        ret = esp_wifi_sta_get_ap_info(&ap_info);
        if (ret == ESP_OK)
        {
            return ap_info.rssi;
        }
    }
    return 0;
}