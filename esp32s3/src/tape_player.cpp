// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape_player.hpp"

#include <cstdio>
#include <string>

namespace {

constexpr std::uint64_t kMotorOnUs = 50000;    // longer than any low stretch of a request byte (2400 baud: 3.75 ms)
constexpr std::uint64_t kRewindUs = 2000000;   // motor off this long: the next LOAD starts with the header block
constexpr std::uint64_t kBlockGapUs = 300000;  // between blocks while the motor stays on

}  // namespace

void TapePlayer::poll(std::uint64_t now_us, bool motor_low, std::uint64_t quiet_us, bool line_free) {
    // Levels count only after the line has had no edge for a while: a sampled low may be a request's data bit
    const bool motor_on = motor_low && quiet_us >= kMotorOnUs;
    if (!motor_low && quiet_us >= kMotorOnUs) {
        armed_ = true;
        if (position_ > 0 && !playing_ && quiet_us >= kRewindUs) {
            position_ = 0;
        }
    }

    if (playing_) {
        if (line_.sending()) {
            return;
        }
        playing_ = false;
        ++position_;
        if (position_ >= blocks_.size()) {
            position_ = 0;
            armed_ = false;
            log_.line("Tape: done");
        } else {
            gap_until_ = now_us + kBlockGapUs;
        }
        return;
    }
    if (!armed_ || !motor_on || now_us < gap_until_ || !line_free) {
        return;
    }
    start_block();
}

void TapePlayer::start_block() {
    if (position_ == 0) {
        const BuiltinProgram& p = programs_.boot();
        tvcnet::tape::Program program;
        std::string name(p.file);
        name = name.substr(0, name.find('.'));
        blocks_.clear();
        if (tvcnet::tape::from_cas(p.start, p.size(), name, program)) {
            blocks_ = tvcnet::tape::blocks(program);
        }
        file_ = p.file;
        if (blocks_.empty()) {
            log_.line("Tape: bad CAS file");
            armed_ = false;
            return;
        }
    }
    if (!line_.send_tape(blocks_[position_], tvcnet::tape::kShortLeader)) {
        log_.line("Tape: no memory");
        position_ = 0;
        armed_ = false;
        return;
    }
    playing_ = true;
    char text[80];
    std::snprintf(text, sizeof text, "Tape: %s, block %u of %u, %u bytes", file_, static_cast<unsigned>(position_ + 1),
                  static_cast<unsigned>(blocks_.size()), static_cast<unsigned>(blocks_[position_].size()));
    log_.line(text);
}
