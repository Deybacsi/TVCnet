// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape_player.hpp"

#include <cstdio>
#include <utility>

namespace {

constexpr std::uint64_t kMotorOnUs = 50000;    // longer than any low stretch of a request byte (2400 baud: 3.75 ms)
constexpr std::uint64_t kMotorOffUs = 100000;  // the motor off this long stops the block
constexpr std::uint64_t kRewindUs = 2000000;   // motor off this long: the next LOAD starts with the header block
constexpr std::uint64_t kBlockGapUs = 300000;  // between blocks while the motor stays on
constexpr std::uint64_t kQueueUs = 10000000;   // a queued program waits this long for its LOAD

std::vector<tvcnet::tape::Block> program_blocks(std::string_view file, const std::uint8_t* cas, std::size_t size,
                                                bool autorun) {
    tvcnet::tape::Program program;
    if (!tvcnet::tape::from_cas(cas, size, file.substr(0, file.find('.')), program) || program.buffered) {
        return {};
    }
    if (autorun) {
        program.header[4] = 0xFF;
    }
    return tvcnet::tape::blocks(program);
}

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
            if (!stopped_ && !motor_low && quiet_us >= kMotorOffUs) {
                stopped_ = true;
                line_.cut_tape();
                log_.line("Tape: stopped");
            }
            return;
        }
        playing_ = false;
        line_.end_tape();
        if (std::exchange(stopped_, false)) {
            position_ = 0;
            return;
        }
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
    start_block(now_us);
}

bool TapePlayer::queue(std::string_view file, const std::uint8_t* cas, std::size_t size, std::uint64_t now_us) {
    queued_ = program_blocks(file, cas, size, true);
    queued_file_.assign(file);
    queued_until_ = now_us + kQueueUs;
    if (!playing_) {
        position_ = 0;
    }
    return !queued_.empty();
}

void TapePlayer::start_block(std::uint64_t now_us) {
    if (position_ == 0) {
        if (!queued_.empty() && now_us < queued_until_) {
            blocks_ = std::move(queued_);
            file_ = queued_file_;
        } else {
            const BuiltinProgram& p = programs_.boot();
            blocks_ = program_blocks("BOOT.CAS", p.start, p.size(), false);
            file_ = "BOOT.CAS";
        }
        queued_.clear();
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
    char text[100];
    std::snprintf(text, sizeof text, "Tape: %s, block %u of %u, %u bytes", file_.c_str(),
                  static_cast<unsigned>(position_ + 1), static_cast<unsigned>(blocks_.size()),
                  static_cast<unsigned>(blocks_[position_].size()));
    log_.line(text);
}
