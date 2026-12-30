/**
 * @file CastVolume.cpp
 * @brief Worker task and console command for Cast receiver volume
 */

#include "CastVolume.hpp"
#include <algorithm>
#include <cstring>
#include "CastTlsTransport.hpp"
#include "argtable3/argtable3.h"
#include "esp_console.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <wifi.h>

namespace
{
const char* TAG = "CastVolume";

const int   CONNECT_TIMEOUT_MS = 4000;
const int   POLL_PERIOD_MS     = 250;  ///< How often the idle link is serviced
const int   RETRY_PERIOD_MS    = 1000; ///< How often a down link is reconsidered
const int   TURN_IDLE_MS       = 1500; ///< A pause this long ends a knob turn
const int   REFRESH_PERIOD_MS  = 5000; ///< Idle status refresh, to follow outside changes
const int   MIN_BACKOFF_MS     = 2000;
const int   MAX_BACKOFF_MS     = 60000;
const float MIN_STEP           = 0.02f; ///< Smallest level change per detent
const int   MAX_STEPS_PER_SEND = 5;     ///< Caps one jump if detents pile up
const float NO_LEVEL           = -1.0f; ///< m_pendingLevel when no level is waiting

int64_t nowMs()
{
    return esp_timer_get_time() / 1000;
}
} // namespace

void cast_cmd_init();

CastVolume::CastVolume()
{
    cast_cmd_init();
}

void CastVolume::start()
{
    if (m_task != nullptr)
        return;
    m_host = m_volumeIp.get();
    if (m_host.empty())
    {
        ESP_LOGI(TAG, "volume_ip is not set, the knob only controls the Spotify volume");
        return;
    }
    xTaskCreate([](void* self) { static_cast<CastVolume*>(self)->task(); }, "castVolume", 8 * 1024,
                this, 5, &m_task);
}

void CastVolume::step(int detents)
{
    if (m_task == nullptr || detents == 0)
        return;
    m_pendingSteps += detents;
    xTaskNotifyGive(m_task);
}

void CastVolume::setLevel(float level)
{
    if (m_task == nullptr)
        return;
    m_pendingLevel = std::clamp(level, 0.0f, 1.0f);
    xTaskNotifyGive(m_task);
}

void CastVolume::wake()
{
    if (m_task == nullptr)
        return;
    m_wake = true;
    xTaskNotifyGive(m_task);
}

void CastVolume::task()
{
    CastTlsTransport transport;
    CastClient       cast(transport);

    float   target        = 0.0f;  // level being steered to during a knob turn
    bool    turning       = false; // whether a knob turn is in progress
    int64_t lastStepMs    = 0;
    int64_t lastRefreshMs = 0;
    int64_t lastAttemptMs = 0;
    int64_t nextConnectMs = 0;
    int     backoffMs     = 0;

    while (true)
    {
        ulTaskNotifyTake(pdTRUE,
                         pdMS_TO_TICKS(cast.isConnected() ? POLL_PERIOD_MS : RETRY_PERIOD_MS));

        if (!cast.isConnected())
        {
            m_connected = false;
            // Changes made while the link is down are dropped rather than replayed as one jump,
            // but they (and wake()) do bring the next connection attempt forward.
            const bool stepped = m_pendingSteps.exchange(0) != 0;
            const bool leveled = m_pendingLevel.exchange(NO_LEVEL) >= 0.0f;
            if (m_wake.exchange(false) || stepped || leveled)
            {
                backoffMs     = 0;
                nextConnectMs = std::min(nextConnectMs, lastAttemptMs + MIN_BACKOFF_MS);
            }
            if (!is_wifi_connected() || nowMs() < nextConnectMs)
                continue;

            lastAttemptMs = nowMs();
            CastClient::ReceiverStatus status;
            if (!cast.connect(m_host, CONNECT_TIMEOUT_MS) || !cast.getStatus(status))
            {
                cast.disconnect();
                backoffMs     = std::clamp(backoffMs * 2, MIN_BACKOFF_MS, MAX_BACKOFF_MS);
                nextConnectMs = nowMs() + backoffMs;
                continue;
            }
            ESP_LOGI(TAG, "Connected to %s, level %.2f", m_host.c_str(), status.level);
            backoffMs      = 0;
            nextConnectMs  = 0;
            turning        = false;
            m_pendingSteps = 0;
            m_pendingLevel = NO_LEVEL;
            m_connected    = true;
        }

        // Absorb replies and broadcasts first so a new turn starts from the freshest level.
        if (!cast.poll())
        {
            ESP_LOGW(TAG, "Lost the connection to %s", m_host.c_str());
            continue;
        }
        const CastClient::ReceiverStatus& status = cast.status();
        m_muted                                  = status.muted;
        m_stepSize                               = std::max(status.step_interval, MIN_STEP);

        const int64_t now = nowMs();
        if (turning && now - lastStepMs > TURN_IDLE_MS)
            turning = false;

        int         steps = m_pendingSteps.exchange(0);
        const float level = m_pendingLevel.exchange(NO_LEVEL);
        if (level >= 0.0f)
        {
            // A level set outright replaces any detents that came in with it.
            target     = level;
            turning    = true;
            lastStepMs = now;
            cast.sendVolume(target);
        }
        else if (steps != 0)
        {
            // Replies to earlier steps lag behind a turn in progress, so the target is tracked
            // here and only re-read from the receiver once the knob has rested.
            if (!turning)
                target = status.level;
            steps      = std::clamp(steps, -MAX_STEPS_PER_SEND, MAX_STEPS_PER_SEND);
            target     = std::clamp(target + steps * m_stepSize.load(), 0.0f, 1.0f);
            turning    = true;
            lastStepMs = now;
            cast.sendVolume(target);
        }
        else if (!turning && now - lastRefreshMs >= REFRESH_PERIOD_MS)
        {
            lastRefreshMs = now;
            cast.sendStatusRequest();
        }

        // Replies lag behind a change in progress, so level() gives the level being moved to.
        m_level = turning ? target : status.level;
    }
}

void CastVolume::printStatus()
{
    if (m_task == nullptr)
    {
        printf("Cast volume: not configured (set the volume_ip param and reboot)\n");
    }
    else if (!m_connected)
    {
        printf("Cast volume: %s not connected\n", m_host.c_str());
    }
    else
    {
        printf("Cast volume: %s connected, level %.2f%s\n", m_host.c_str(), m_level.load(),
               m_muted ? ", muted" : "");
    }
}

/****************************************************************************/
/************************** CAST CONSOLE COMMAND ****************************/
/****************************************************************************/
static struct
{
    struct arg_str* action;
    struct arg_end* end;
} s_cast_cmd_args;

static int cast_cmd(int argc, char** argv)
{
    int nerrors = arg_parse(argc, argv, (void**) &s_cast_cmd_args);
    if (nerrors != 0)
    {
        arg_print_errors(stderr, s_cast_cmd_args.end, argv[0]);
        return 1;
    }

    const char* action = s_cast_cmd_args.action->sval[0];
    CastVolume& cast   = CastVolume::getInstance();
    if (strcmp(action, "status") == 0)
    {
        cast.printStatus();
    }
    else if (strcmp(action, "up") == 0)
    {
        cast.step(1);
    }
    else if (strcmp(action, "down") == 0)
    {
        cast.step(-1);
    }
    else
    {
        printf("Unknown action: %s\n", action);
        return 1;
    }
    return 0;
}

void cast_cmd_init()
{
    s_cast_cmd_args.action =
        arg_str1(NULL, NULL, "<action>", "'status', or 'up'/'down' to move one knob detent");
    s_cast_cmd_args.end = arg_end(1);

    const esp_console_cmd_t cmd = {
        .command        = "cast",
        .help           = "Inspect or step the Cast receiver volume (see the volume_ip param)",
        .hint           = NULL,
        .func           = &cast_cmd,
        .argtable       = &s_cast_cmd_args,
        .func_w_context = NULL,
        .context        = NULL,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}
