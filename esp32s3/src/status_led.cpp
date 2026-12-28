// SPDX-License-Identifier: GPL-3.0-or-later
#include "status_led.hpp"

#include <Preferences.h>
#include <esp_timer.h>

#include <cmath>

namespace {

constexpr std::uint8_t kPin = 21;
constexpr std::uint8_t kBase[StatusLed::kLevels] = {0, 6, 24, 80};
constexpr std::uint8_t kBoost[StatusLed::kLevels] = {0, 18, 72, 240};  // green while the tape port is busy
constexpr std::uint32_t kTickMs = 20;
constexpr std::uint64_t kActivityHoldUs = 500000;
constexpr const char* kPrefs = "tvcnet";

struct Rgb {
    float r, g, b;
};
constexpr Rgb kGreen{0, 1, 0}, kYellow{1, 0.6f, 0}, kRed{1, 0, 0}, kBlue{0, 0, 1}, kWhite{1, 1, 1},
    kPurple{0.7f, 0, 1};

}  // namespace

void StatusLed::begin() {
    Preferences prefs;
    if (prefs.begin(kPrefs, true)) {
        level_ = std::min<std::uint8_t>(prefs.getUChar("ledb", 1), kLevels - 1);
        activity_ = prefs.getBool("leda", true);
        rgb_ = prefs.getBool("ledo", false);
        prefs.end();
    }
    xTaskCreatePinnedToCore(task_entry, "tvcnet-led", 3072, this, 1, nullptr, 0);
}

void StatusLed::set(std::uint8_t level, bool activity, bool rgb) {
    level_ = std::min<std::uint8_t>(level, kLevels - 1);
    activity_ = activity;
    rgb_ = rgb;
    Preferences prefs;
    if (prefs.begin(kPrefs, false)) {
        prefs.putUChar("ledb", level_);
        prefs.putBool("leda", activity_);
        prefs.putBool("ledo", rgb_);
        prefs.end();
    }
}

void StatusLed::task_entry(void* self) { static_cast<StatusLed*>(self)->task(); }

void StatusLed::show(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const bool rgb = rgb_;
    const std::uint32_t colour = static_cast<std::uint32_t>(rgb) << 24 | static_cast<std::uint32_t>(r) << 16 | g << 8 | b;
    if (colour != shown_) {
        shown_ = colour;
        rgbLedWriteOrdered(kPin, rgb ? LED_COLOR_ORDER_RGB : LED_COLOR_ORDER_GRB, r, g, b);
    }
}

void StatusLed::task() {
    const std::uint32_t start = millis();
    std::uint32_t seen_errors = modem_.stats().bad_frames + network_.errors();
    std::uint32_t flash_at = 0;  // start of the red double flash, 0: none
    for (;;) {
        const std::uint32_t now = millis();
        const std::uint8_t level = level_;
        const std::uint32_t errors = modem_.stats().bad_frames + network_.errors();
        if (errors != seen_errors) {
            seen_errors = errors;
            flash_at = now | 1;
        }
        Rgb colour = kGreen;
        float scale = kBase[level];
        if (now - start < 300) {
            colour = kWhite;
        } else if (ota_.updating()) {
            colour = kPurple;
            scale = now % 500 < 250 ? kBase[level] : 0;
        } else if (flash_at && now - flash_at < 400) {
            colour = kRed;
            scale = (now - flash_at) % 200 < 100 ? kBase[level] : 0;  // 2 x 100 ms
        } else {
            flash_at = 0;
            switch (wifi_.light()) {
            case WifiManager::Light::Setup: {
                const float phase = static_cast<float>(now % 3000) / 3000.0f;
                colour = kBlue;
                scale = kBase[level] * (0.6f - 0.4f * std::cos(phase * 2 * static_cast<float>(M_PI)));
                break;
            }
            case WifiManager::Light::Connecting:
                colour = kYellow;
                scale = now % 500 < 250 ? kBase[level] : 0;
                break;
            case WifiManager::Light::Offline:
                colour = kRed;
                break;
            case WifiManager::Light::Connected: {
                const std::uint64_t last = last_activity_us_.load();
                if (activity_ && last && esp_timer_get_time() - last < kActivityHoldUs) {
                    scale = kBoost[level];
                }
                break;
            }
            }
        }
        auto channel = [&](float c) {
            const float v = c * scale;
            return static_cast<std::uint8_t>(v > 0 && v < 1 ? 1 : std::lround(std::min(v, 255.0f)));
        };
        show(channel(colour.r), channel(colour.g), channel(colour.b));
        vTaskDelay(pdMS_TO_TICKS(kTickMs));
    }
}
