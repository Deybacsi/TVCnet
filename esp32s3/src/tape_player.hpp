// SPDX-License-Identifier: GPL-3.0-or-later
// The TVCnet as a cassette (programs/README.md): when the ROM's LOAD switches the motor on, the line plays BOOT.CAS
// (Programs::boot) in the ROM's tape format, one block per motor-on, the next one after a gap if it stays on.
#pragma once

#include <cstdint>
#include <vector>

#include "programs.hpp"
#include "rmt_line.hpp"
#include "tvcnet/hal.hpp"
#include "tvcnet/tape.hpp"

class TapePlayer {
public:
    TapePlayer(RmtLine& line, const Programs& programs, tvcnet::Log& log)
        : line_(line), programs_(programs), log_(log) {}
    // From the main loop: the motor line's level (low: motor on), the time since its last edge (from the edge
    // interrupt), and whether no reply is going out
    void poll(std::uint64_t now_us, bool motor_low, std::uint64_t quiet_us, bool line_free);
    bool playing() const { return playing_; }

private:
    void start_block();

    RmtLine& line_;
    const Programs& programs_;
    tvcnet::Log& log_;
    std::vector<tvcnet::tape::Block> blocks_;
    const char* file_ = "";
    std::size_t position_ = 0;  // the next block
    bool playing_ = false;
    bool armed_ = true;  // the motor was off since the last whole file
    std::uint64_t gap_until_ = 0;  // the next block waits until then
};
