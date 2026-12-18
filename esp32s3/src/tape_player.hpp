// SPDX-License-Identifier: GPL-3.0-or-later
// The TVCnet as a cassette (programs/README.md): when the ROM's LOAD switches the motor on, the line plays BOOT.CAS
// (Programs::boot), or the program the menu queued, in the ROM's tape format: one block per motor-on, the next one
// after a gap if it stays on. The motor going off stops the block.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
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
    // The next LOAD gets this CAS file with AUTORUN, if it comes within 10 s; false: not a program file
    bool queue(std::string_view file, const std::uint8_t* cas, std::size_t size, std::uint64_t now_us);

private:
    void start_block(std::uint64_t now_us);

    RmtLine& line_;
    const Programs& programs_;
    tvcnet::Log& log_;
    std::vector<tvcnet::tape::Block> blocks_;
    std::string file_;
    std::vector<tvcnet::tape::Block> queued_;
    std::string queued_file_;
    std::uint64_t queued_until_ = 0;
    std::size_t position_ = 0;  // the next block
    std::atomic<bool> playing_{false};  // the web task reads it too
    bool stopped_ = false;  // the motor went off during the block
    bool armed_ = true;     // the motor was off since the last whole file
    std::uint64_t gap_until_ = 0;  // the next block waits until then
};
