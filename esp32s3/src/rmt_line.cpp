// SPDX-License-Identifier: GPL-3.0-or-later
#include "rmt_line.hpp"

#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <algorithm>

namespace {

constexpr std::uint32_t kTickHz = 1000000;      // 1 RMT tick = 1 us
constexpr std::uint32_t kMaxDuration = 32767;   // 15-bit symbol halves
constexpr std::uint32_t kCutHalf = 4;           // 8 us per symbol: the RMT interrupt still keeps up (24 symbols each)

}  // namespace

bool RmtLine::begin() {
    if (!rmtInit(pin_, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, kTickHz)) {
        return false;
    }
    return rmtSetEOT(pin_, level_ ? HIGH : LOW);
}

void RmtLine::send(const std::vector<std::uint32_t>& halfperiods, std::uint64_t start_us) {
    if (halfperiods.empty()) {
        return;
    }
    // Every entry is one level; the line flips at the start and after every entry
    symbols_.clear();
    symbols_.reserve((halfperiods.size() + 1) / 2);
    bool level = !level_;
    const auto length = [this](std::uint32_t half, bool high) {
        const long us = static_cast<long>(half) + (high ? skew_ : -skew_);
        return static_cast<std::uint32_t>(std::clamp<long>(us, 1, kMaxDuration));
    };
    for (std::size_t i = 0; i < halfperiods.size(); i += 2) {
        rmt_data_t symbol{};
        symbol.duration0 = length(halfperiods[i], level);
        symbol.level0 = level;
        if (i + 1 < halfperiods.size()) {
            symbol.duration1 = length(halfperiods[i + 1], !level);
            symbol.level1 = !level;
        } else {
            symbol.duration1 = 0;
            symbol.level1 = level;
        }
        symbols_.push_back(symbol);
    }
    // After the last entry the line flips once more and stays there
    level_ = (halfperiods.size() % 2 == 1) ? level_ : !level_;
    rmtSetEOT(pin_, level_ ? HIGH : LOW);
    while (static_cast<std::uint64_t>(esp_timer_get_time()) < start_us) {
    }
    started_us_ = esp_timer_get_time();
    halves_ = halfperiods.size();
    first_half_ = halfperiods.front();
    rmtWriteAsync(pin_, symbols_.data(), symbols_.size());
}

bool RmtLine::send_tape(const tvcnet::tape::Block& block, unsigned leader) {
    std::size_t count = 0;
    tvcnet::tape::for_each_period(block, leader, [&count](std::uint32_t) { ++count; });
    end_tape();
    // Internal RAM as in the tape test on the real TVC; PSRAM only for a block too big for it
    tape_ = static_cast<rmt_data_t*>(heap_caps_malloc(count * sizeof(rmt_data_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!tape_) {
        tape_ = static_cast<rmt_data_t*>(heap_caps_malloc(count * sizeof(rmt_data_t), MALLOC_CAP_SPIRAM));
    }
    if (!tape_) {
        return false;
    }
    // Each period leaves the line where it was, so the reply code's level bookkeeping stays right
    std::size_t i = 0;
    tvcnet::tape::for_each_period(block, leader, [this, &i](std::uint32_t half) {
        tape_[i].duration0 = half;
        tape_[i].level0 = !level_;
        tape_[i].duration1 = half;
        tape_[i].level1 = level_;
        ++i;
    });
    rmtSetEOT(pin_, level_ ? HIGH : LOW);
    started_us_ = esp_timer_get_time();
    halves_ = 2 * count;
    first_half_ = tvcnet::tape::kLeaderHalf;
    tape_count_ = count;
    return rmtWriteAsync(pin_, tape_, count);
}

void RmtLine::cut_tape() {
    rmt_data_t silence{};
    silence.duration0 = kCutHalf;
    silence.level0 = level_;
    silence.duration1 = kCutHalf;
    silence.level1 = level_;
    std::fill_n(tape_, tape_count_, silence);
}

void RmtLine::end_tape() {
    heap_caps_free(tape_);
    tape_ = nullptr;
    tape_count_ = 0;
}

bool RmtLine::sending() const { return !rmtTransmitCompleted(pin_); }
