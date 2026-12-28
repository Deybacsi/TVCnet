// SPDX-License-Identifier: GPL-3.0-or-later
// The board's WS2812B (GPIO21) as a status light, driven by its own task (FIRMWARE.md, Visszajelző LED).
#pragma once

#include <Arduino.h>

#include <atomic>
#include <cstdint>

#include "esp_network.hpp"
#include "ota.hpp"
#include "tvcnet/modem.hpp"
#include "wifi_manager.hpp"

class StatusLed {
public:
    static constexpr std::uint8_t kLevels = 4;  // off, dim, medium, bright

    // last_activity_us: esp_timer time of the last request or reply on the tape port, 0: none yet
    StatusLed(const WifiManager& wifi, const tvcnet::Modem& modem, const EspNetwork& network, const Ota& ota,
              const std::atomic<std::uint64_t>& last_activity_us)
        : wifi_(wifi), modem_(modem), network_(network), ota_(ota), last_activity_us_(last_activity_us) {}
    // Loads the settings, flashes white once and starts the task
    void begin();

    std::uint8_t level() const { return level_; }
    bool activity() const { return activity_; }
    // Colour order: false = GRB (the clones), true = RGB (the original Waveshare board)
    bool rgb() const { return rgb_; }
    void set(std::uint8_t level, bool activity, bool rgb);

private:
    static void task_entry(void* self);
    void task();
    void show(std::uint8_t r, std::uint8_t g, std::uint8_t b);

    const WifiManager& wifi_;
    const tvcnet::Modem& modem_;
    const EspNetwork& network_;
    const Ota& ota_;
    const std::atomic<std::uint64_t>& last_activity_us_;
    std::atomic<std::uint8_t> level_{1};
    std::atomic<bool> activity_{true};
    std::atomic<bool> rgb_{false};
    std::uint32_t shown_ = 0xFFFFFFFF;  // the colour last written, 0x00RRGGBB, bit 24: RGB order
};
