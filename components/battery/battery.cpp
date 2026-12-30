/**
 * @file battery.cpp
 * @brief Reads the supply rail on GPIO 1 with the calibrated ADC one-shot driver
 *
 * Each sample averages a burst of conversions; the rail voltage is smoothed with an exponential
 * average that restarts on a jump (USB plugged in or out). The charge estimate follows a typical
 * Li-ion open-circuit curve, so it reads a little low while the knob draws current.
 */

#include "battery.h"
#include <mutex>
#include <stdio.h>
#include "argtable3/argtable3.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_console.h"
#include "esp_log.h"

namespace
{
constexpr adc_unit_t    BATTERY_ADC_UNIT    = ADC_UNIT_1;
constexpr adc_channel_t BATTERY_ADC_CHANNEL = ADC_CHANNEL_0; // GPIO 1
constexpr adc_atten_t   BATTERY_ADC_ATTEN   = ADC_ATTEN_DB_12;
constexpr int           RAIL_DIVIDER        = 2;   // 10k over 10k
constexpr int           BURST               = 16;  // Conversions averaged per sample
constexpr int           SMOOTHING           = 4;   // Each sample moves the average 1/SMOOTHING
constexpr int           JUMP_MV             = 300; // A change this big restarts the average
// USB reaches the rail through a diode at about 4.33 V, little above a full cell (4.2 V). The
// threshold sits between them and leans towards "battery": a missed USB shows a full battery,
// which is better than a charging symbol on battery.
constexpr int USB_MIN_MV  = 4300;
constexpr int USB_HYST_MV = 50; // USB ends only below USB_MIN_MV - USB_HYST_MV
constexpr int MAX_FAILED  = 3;  // Failed bursts in a row before the state turns unknown

const char* TAG = "battery";

struct CurvePoint
{
    int mv;
    int percent;
};

// Typical Li-ion open-circuit voltage against charge.
constexpr CurvePoint CURVE[] = {
    {3000, 0},  {3300, 5},  {3500, 10}, {3600, 20}, {3650, 30}, {3700, 40},  {3750, 50},
    {3800, 60}, {3900, 70}, {4000, 80}, {4100, 90}, {4150, 95}, {4200, 100},
};

std::mutex                s_mutex; ///< Guards the ADC handles and the state
adc_oneshot_unit_handle_t s_adc  = nullptr;
adc_cali_handle_t         s_cali = nullptr;
battery_state_t           s_state{0, 0, 0, -1, BATTERY_SOURCE_UNKNOWN};
int                       s_smoothed_mv = 0;
int                       s_failed      = 0; ///< Bursts in a row with no conversion

int percent_from_mv(int mv)
{
    if (mv <= CURVE[0].mv)
        return 0;
    for (size_t i = 1; i < sizeof(CURVE) / sizeof(CURVE[0]); i++)
    {
        if (mv <= CURVE[i].mv)
        {
            const CurvePoint& lo = CURVE[i - 1];
            const CurvePoint& hi = CURVE[i];
            return lo.percent + (hi.percent - lo.percent) * (mv - lo.mv) / (hi.mv - lo.mv);
        }
    }
    return 100;
}

const char* source_name(battery_source_t source)
{
    switch (source)
    {
        case BATTERY_SOURCE_BATTERY:
            return "battery";
        case BATTERY_SOURCE_USB:
            return "USB";
        default:
            return "unknown";
    }
}

struct
{
    struct arg_end* end;
} s_cmd_args;

int battery_cmd(int argc, char** argv)
{
    if (arg_parse(argc, argv, (void**) &s_cmd_args) != 0)
    {
        arg_print_errors(stderr, s_cmd_args.end, argv[0]);
        return 1;
    }
    const battery_state_t state = battery_sample();
    printf("raw %d, pin %d mV, rail %d mV (smoothed), source %s", state.raw, state.pin_mv,
           state.rail_mv, source_name(state.source));
    if (state.percent >= 0)
        printf(", %d%%", state.percent);
    printf("\nCharging status is not wired to the ESP32-S3; on USB the cell level is unknown\n");
    return 0;
}
} // namespace

void battery_init(void)
{
    std::lock_guard<std::mutex>       lock(s_mutex);
    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id  = BATTERY_ADC_UNIT,
        .clk_src  = ADC_RTC_CLK_SRC_DEFAULT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_oneshot_new_unit(&unit_cfg, &s_adc) != ESP_OK ||
        adc_oneshot_config_channel(s_adc, BATTERY_ADC_CHANNEL, &chan_cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not set up the ADC");
        s_adc = nullptr;
    }
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = BATTERY_ADC_UNIT,
        .chan     = BATTERY_ADC_CHANNEL,
        .atten    = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali) != ESP_OK)
    {
        ESP_LOGW(TAG, "No ADC calibration in eFuse; voltages are uncalibrated");
        s_cali = nullptr;
    }
#endif

    s_cmd_args.end              = arg_end(1);
    const esp_console_cmd_t cmd = {
        .command        = "battery",
        .help           = "Read the battery: raw ADC, voltage, charge and power source",
        .hint           = NULL,
        .func           = &battery_cmd,
        .argtable       = &s_cmd_args,
        .func_w_context = NULL,
        .context        = NULL,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

battery_state_t battery_sample(void)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_adc == nullptr)
        return s_state;

    int sum = 0;
    int n   = 0;
    for (int i = 0; i < BURST; i++)
    {
        int raw;
        if (adc_oneshot_read(s_adc, BATTERY_ADC_CHANNEL, &raw) == ESP_OK)
        {
            sum += raw;
            n++;
        }
    }
    if (n == 0)
    {
        if (++s_failed >= MAX_FAILED)
        {
            s_state.source  = BATTERY_SOURCE_UNKNOWN;
            s_state.percent = -1;
            s_smoothed_mv   = 0;
        }
        return s_state;
    }
    s_failed = 0;

    const int raw = sum / n;
    int       pin_mv;
    if (s_cali == nullptr || adc_cali_raw_to_voltage(s_cali, raw, &pin_mv) != ESP_OK)
        pin_mv = raw * 3100 / 4095; // Rough full scale at 12 dB attenuation
    const int rail_mv = pin_mv * RAIL_DIVIDER;

    const int diff = rail_mv - s_smoothed_mv;
    if (s_smoothed_mv == 0 || diff > JUMP_MV || diff < -JUMP_MV)
        s_smoothed_mv = rail_mv;
    else
        s_smoothed_mv += diff / SMOOTHING;

    s_state.raw     = raw;
    s_state.pin_mv  = pin_mv;
    s_state.rail_mv = s_smoothed_mv;
    const bool usb  = s_state.source == BATTERY_SOURCE_USB
                          ? s_smoothed_mv >= USB_MIN_MV - USB_HYST_MV
                          : s_smoothed_mv >= USB_MIN_MV;
    s_state.source  = usb ? BATTERY_SOURCE_USB : BATTERY_SOURCE_BATTERY;
    s_state.percent =
        s_state.source == BATTERY_SOURCE_BATTERY ? percent_from_mv(s_smoothed_mv) : -1;
    return s_state;
}

battery_state_t battery_state(void)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_state;
}
