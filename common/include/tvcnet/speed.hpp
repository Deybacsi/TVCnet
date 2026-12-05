// SPDX-License-Identifier: GPL-3.0-or-later
// The three line speeds (PROTOKOLL.md "Sebességmódok"): the TVC picks one, TVCnet finds it from the request's first
// low pulse (the start bit of its first A5h) and answers at the same speed.
#pragma once

#include <cstdint>

#include "tvcnet/line_code.hpp"

namespace tvcnet {

struct SpeedMode {
    std::uint32_t baud;       // the motor line UART, TVC -> TVCnet
    std::uint16_t t_us;       // the reply line code's T, TVCnet -> TVC
    std::uint16_t preamble;   // ones while the TVC's input coupling capacitor settles: 8 ms, 16 ms when fast
};

// Mode 0 is the original protocol. Modes 1 and 2: 3125000 / (the TVC's 333 and 173 T bits).
inline constexpr SpeedMode kSpeedModes[] = {{2400, 250, 32}, {9384, 100, 160}, {18064, 50, 320}};
inline constexpr std::uint8_t kSpeedCount = 3;
// A request's first falling edge comes after at least this much quiet on the motor line
inline constexpr std::uint64_t kRequestIdleUs = 5000;

// The speed of a request whose first low pulse (its start bit: 417, 105 or 53 us) lasted `us`
constexpr std::uint8_t speed_from_pulse_us(std::uint64_t us) { return us < 78 ? 2 : us < 250 ? 1 : 0; }

inline LineCode line_code_for(std::uint8_t speed) {
    const SpeedMode& mode = kSpeedModes[speed < kSpeedCount ? speed : 0];
    LineCode code;
    code.t_us = mode.t_us;
    code.preamble = mode.preamble;
    return code;
}

// Follows the motor line's edges and tells a request's speed at the end of its first low pulse.
class SpeedDetector {
public:
    // An edge at `us`, `high` is the level after it: the request's speed at the end of its first pulse, else -1.
    int edge(std::uint64_t us, bool high) {
        int speed = -1;
        if (!high) {
            if (idle(us)) {
                fall_us_ = us;
                first_ = true;
            }
        } else if (first_) {
            first_ = false;
            speed = speed_from_pulse_us(us - fall_us_);
        }
        seen_ = true;
        last_us_ = us;
        return speed;
    }
    // No edge for kRequestIdleUs: the next falling edge starts a request.
    bool idle(std::uint64_t now_us) const { return !seen_ || now_us - last_us_ >= kRequestIdleUs; }
    void reset() {
        seen_ = false;
        first_ = false;
    }

private:
    std::uint64_t last_us_ = 0;
    std::uint64_t fall_us_ = 0;
    bool seen_ = false;
    bool first_ = false;
};

}  // namespace tvcnet
