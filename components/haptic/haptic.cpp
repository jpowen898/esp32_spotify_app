/**
 * @file haptic.cpp
 * @brief DRV2605 driver for the LRA motor: library effects started by the internal trigger
 *
 * Register map from the TI DRV2605 datasheet (https://www.ti.com/lit/ds/symlink/drv2605.pdf).
 * The motor is set up as an LRA with the LRA effect library and played one effect at a time. Rated
 * voltage, overdrive clamp and auto-calibration are left at the chip's defaults, so the strength
 * may need tuning on the hardware. The chip only finishes an effect while the UART line to the
 * board's second chip idles high, so haptic_init() drives that line.
 */

#include "haptic.h"
#include <mutex>
#include <stdio.h>
#include <string.h>
#include "Param.h"
#include "argtable3/argtable3.h"
#include "driver/gpio.h"
#include "esp_console.h"
#include "esp_log.h"
#include "i2c_bsp.h"

namespace
{
constexpr int REG_MODE     = 0x01;
constexpr int REG_LIBRARY  = 0x03;
constexpr int REG_WAVESEQ1 = 0x04;
constexpr int REG_WAVESEQ2 = 0x05;
constexpr int REG_GO       = 0x0C;
constexpr int REG_FEEDBACK = 0x1A;

constexpr uint8_t MODE_INTERNAL_TRIGGER = 0x00; // Out of standby, effects start on GO
constexpr uint8_t LIBRARY_LRA           = 6;
constexpr uint8_t FEEDBACK_LRA          = 0x80; // N_ERM_LRA

// Effect numbers in the ROM library, from the datasheet's list of effects.
constexpr uint8_t EFFECT_SHARP_TICK = 24; // Sharp Tick 1, 100%
constexpr uint8_t EFFECT_BUZZ       = 47; // Buzz 1, 100%

// UART transmit line to the board's ESP32 co-processor. Left floating it sits low, and the DRV2605
// then reports an over-current and never finishes an effect.
constexpr gpio_num_t COPROCESSOR_UART_TX = GPIO_NUM_38;

constexpr int I2C_TIMEOUT_MS = 20; // Short, as the bus is shared with the touch panel
constexpr int MAX_FAILURES   = 3;  // Failed buzzes in a row before the driver gives up

const char* TAG = "haptic";

params::Param<bool> s_volume_buzz{"volume_buzz", false};
std::mutex          s_mutex; ///< One buzz at a time; guards the state below
bool                s_ready    = false;
int                 s_failures = 0;

bool write_reg(int reg, uint8_t value)
{
    const uint8_t bytes[2] = {(uint8_t) reg, value};
    return i2c_master_transmit(drv2605_dev_handle, bytes, sizeof(bytes), I2C_TIMEOUT_MS) == ESP_OK;
}

bool read_reg(int reg, uint8_t* value)
{
    const uint8_t address = (uint8_t) reg;
    return i2c_master_transmit_receive(drv2605_dev_handle, &address, 1, value, 1, I2C_TIMEOUT_MS) ==
           ESP_OK;
}

/// Put the DRV2605 in LRA mode with the LRA library. Needs s_mutex.
bool setup()
{
    if (drv2605_dev_handle == NULL)
        return false;
    uint8_t feedback = 0;
    if (!read_reg(REG_FEEDBACK, &feedback) || !write_reg(REG_FEEDBACK, feedback | FEEDBACK_LRA) ||
        !write_reg(REG_LIBRARY, LIBRARY_LRA) || !write_reg(REG_MODE, MODE_INTERNAL_TRIGGER))
    {
        ESP_LOGE(TAG, "No answer from the DRV2605");
        return false;
    }
    return true;
}

struct
{
    struct arg_int* buzz;
    struct arg_end* end;
} s_cmd_args;

int buzz_cmd(int argc, char** argv)
{
    if (arg_parse(argc, argv, (void**) &s_cmd_args) != 0)
    {
        arg_print_errors(stderr, s_cmd_args.end, argv[0]);
        return 1;
    }
    const int buzz = s_cmd_args.buzz->ival[0];
    if (buzz != HAPTIC_VOLUME_STEP && buzz != HAPTIC_VOLUME_REFUSED)
    {
        printf("Buzz 1 is a volume step, buzz 2 a refused volume change\n");
        return 1;
    }
    if (!haptic_play((haptic_buzz_t) buzz))
    {
        printf("The buzz could not be played; see the log\n");
        return 1;
    }
    return 0;
}
} // namespace

void haptic_init(void)
{
    gpio_set_level(COPROCESSOR_UART_TX, 1);
    gpio_set_direction(COPROCESSOR_UART_TX, GPIO_MODE_OUTPUT);

    s_cmd_args.buzz = arg_int1(NULL, NULL, "<1|2>", "1: volume step, 2: volume not supported");
    s_cmd_args.end  = arg_end(1);
    const esp_console_cmd_t cmd = {
        .command        = "buzz",
        .help           = "Play a buzz on the vibration motor (see the volume_buzz param)",
        .hint           = NULL,
        .func           = &buzz_cmd,
        .argtable       = &s_cmd_args,
        .func_w_context = NULL,
        .context        = NULL,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

bool haptic_play(haptic_buzz_t buzz)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_failures >= MAX_FAILURES)
        return false; // The chip stopped answering; do not hold the bus again
    const uint8_t effect = buzz == HAPTIC_VOLUME_STEP ? EFFECT_SHARP_TICK : EFFECT_BUZZ;
    if (!s_ready)
        s_ready = setup();
    if (!s_ready || !write_reg(REG_WAVESEQ1, effect) || !write_reg(REG_WAVESEQ2, 0) ||
        !write_reg(REG_GO, 1))
    {
        if (++s_failures >= MAX_FAILURES)
            ESP_LOGE(TAG, "The DRV2605 does not answer; buzzing is off until a reboot");
        else
            ESP_LOGW(TAG, "Could not play buzz %d", (int) buzz);
        return false;
    }
    s_failures = 0;
    return true;
}

void haptic_volume_feedback(bool changed, bool unsupported)
{
    if (!s_volume_buzz.get())
        return;
    if (changed)
        haptic_play(HAPTIC_VOLUME_STEP);
    else if (unsupported)
        haptic_play(HAPTIC_VOLUME_REFUSED);
}
