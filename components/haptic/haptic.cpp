/**
 * @file haptic.cpp
 * @brief DRV2605 driver for the LRA motor: library effects started by the internal trigger
 *
 * Register map from the TI DRV2605 datasheet (https://www.ti.com/lit/ds/symlink/drv2605.pdf).
 * The motor is set up as an LRA with the LRA effect library and played one effect at a time.
 */

#include "haptic.h"
#include <mutex>
#include <stdio.h>
#include <string.h>
#include "Param.h"
#include "argtable3/argtable3.h"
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

const char* TAG = "haptic";

params::Param<bool> s_volume_buzz{"volume_buzz", false};
std::mutex          s_mutex; ///< One buzz at a time; guards s_ready
bool                s_ready = false;

bool write_reg(int reg, uint8_t value)
{
    return i2c_write_buff(drv2605_dev_handle, reg, &value, 1) == ESP_OK;
}

/// Put the DRV2605 in LRA mode with the LRA library. Needs s_mutex.
bool setup()
{
    if (drv2605_dev_handle == NULL)
        return false;
    uint8_t feedback = 0;
    if (i2c_read_buff(drv2605_dev_handle, REG_FEEDBACK, &feedback, 1) != ESP_OK ||
        !write_reg(REG_FEEDBACK, feedback | FEEDBACK_LRA) || !write_reg(REG_LIBRARY, LIBRARY_LRA) ||
        !write_reg(REG_MODE, MODE_INTERNAL_TRIGGER))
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
    haptic_play((haptic_buzz_t) buzz);
    return 0;
}
} // namespace

void haptic_init(void)
{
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

void haptic_play(haptic_buzz_t buzz)
{
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_ready && !(s_ready = setup()))
        return;
    const uint8_t effect = buzz == HAPTIC_VOLUME_STEP ? EFFECT_SHARP_TICK : EFFECT_BUZZ;
    if (!write_reg(REG_WAVESEQ1, effect) || !write_reg(REG_WAVESEQ2, 0) || !write_reg(REG_GO, 1))
        ESP_LOGW(TAG, "Could not play buzz %d", (int) buzz);
}

void haptic_volume_feedback(bool changed)
{
    if (s_volume_buzz.get())
        haptic_play(changed ? HAPTIC_VOLUME_STEP : HAPTIC_VOLUME_REFUSED);
}
