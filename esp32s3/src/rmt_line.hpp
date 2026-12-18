// SPDX-License-Identifier: GPL-3.0-or-later
// The tape input line towards the TVC (DIN pin 3) on an RMT channel: half-periods become RMT symbols.
#pragma once

#include <Arduino.h>

#include <vector>

#include "tvcnet/hal.hpp"
#include "tvcnet/tape.hpp"

class RmtLine final : public tvcnet::LineOut {
public:
    explicit RmtLine(int pin) : pin_(pin) {}
    bool begin();
    void send(const std::vector<std::uint32_t>& halfperiods, std::uint64_t start_us) override;
    // Starts one tape block in the ROM's format; false: no memory. sending() tells when it is over.
    bool send_tape(const tvcnet::tape::Block& block, unsigned leader);
    // Stops the tape block: the rest goes out as silence, in at most 3 s (40 KB); the core can't release a busy channel
    void cut_tape();
    // Frees the block's memory; only when sending() is over
    void end_tape();
    bool sending() const override;
    void set_skew(int us) override { skew_ = us; }
    int skew() const { return skew_; }
    // The last transmission, for the log
    std::uint64_t started_us() const { return started_us_; }
    std::size_t halves() const { return halves_; }
    std::uint32_t first_half() const { return first_half_; }

private:
    int pin_;
    bool level_ = false;  // the line's level between transmissions
    int skew_ = 0;
    std::uint64_t started_us_ = 0;
    std::size_t halves_ = 0;
    std::uint32_t first_half_ = 0;
    std::vector<rmt_data_t> symbols_;
    rmt_data_t* tape_ = nullptr;
    std::size_t tape_count_ = 0;
};
