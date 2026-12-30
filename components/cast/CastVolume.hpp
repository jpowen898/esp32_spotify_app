/**
 * @file CastVolume.hpp
 * @brief Knob-driven volume for a Cast receiver, such as the speaker a TV plays through
 *
 * CastVolume owns a worker task that keeps a Cast connection open to the device named by the
 * volume_ip param, so an encoder detent costs one small write instead of a new TLS handshake.
 * The encoder path calls step() and a drag on the volume overlay calls setLevel(); the Spotify
 * class decides when the knob drives this device instead of the Spotify volume. The `cast`
 * console command exposes the same controls.
 */

#ifndef __CASTVOLUME_HPP__
#define __CASTVOLUME_HPP__

#include <atomic>
#include <string>
#include <Param.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

class CastVolume
{
public:
    static CastVolume& getInstance()
    {
        static CastVolume instance;
        return instance;
    }

    /**
     * @brief Start the worker task when volume_ip is set. Call once, after Wi-Fi is initialized.
     */
    void start();

    /// True when volume_ip names a receiver, whether or not it is reachable right now
    bool isConfigured() const
    {
        return m_task != nullptr;
    }

    /// True while the connection to the receiver is up
    bool isReady() const
    {
        return m_connected;
    }

    /**
     * @brief Move the receiver volume by a number of encoder detents (positive is louder)
     */
    void step(int detents);

    /**
     * @brief Set the receiver volume to a level from 0.0 to 1.0
     */
    void setLevel(float level);

    /// Level the receiver reports, or the one it is being moved to while the volume is changing
    float level() const
    {
        return m_level;
    }

    /// Level change of one encoder detent, as the receiver asks for it
    float stepSize() const
    {
        return m_stepSize;
    }

    /**
     * @brief Retry the connection now instead of waiting out the reconnect backoff. Use it when
     * the receiver is likely powering up, e.g. as playback moves to the TV.
     */
    void wake();

    void printStatus();

private:
    CastVolume();
    void task();

    params::Param<std::string> m_volumeIp = {"volume_ip", ""}; ///< Address of the receiver
    std::string                m_host; ///< Copy of volume_ip, fixed once start() has run
    TaskHandle_t               m_task = nullptr;
    std::atomic<int>           m_pendingSteps{0};     ///< Detents not yet sent to the receiver
    std::atomic<float>         m_pendingLevel{-1.0f}; ///< Level not yet sent, negative when none
    std::atomic<bool>          m_wake{false};         ///< Set by wake() until the worker sees it
    std::atomic<bool>          m_connected{false};
    std::atomic<float>         m_level{0.0f}; ///< Value of level()
    std::atomic<bool>          m_muted{false};
    std::atomic<float>         m_stepSize{0.02f}; ///< Value of stepSize()
};

#endif // __CASTVOLUME_HPP__
