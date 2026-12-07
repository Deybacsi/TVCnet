// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update from the GitHub releases, in its own task (FIRMWARE.md, Frissítés).
#pragma once

#include <Arduino.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "ota_list.hpp"
#include "tvcnet/hal.hpp"

class Ota {
public:
    enum class State : std::uint8_t { Idle, Listing, Ready, Updating, Done, Failed };

    struct Snapshot {
        State state = State::Idle;
        std::vector<OtaRelease> releases;
        int percent = 0;
        std::string target;
        std::string error;
    };

    explicit Ota(tvcnet::Log& log) : log_(log) {}
    void begin();
    void request_list();
    // false while busy, or when the tag is not in the last list
    bool request_update(const std::string& tag);
    Snapshot snapshot() const;
    bool updating() const { return state_ == State::Updating || state_ == State::Done; }

private:
    static void task_entry(void* self);
    void task();
    void fetch_list();
    void flash(const std::string& url);
    void fail(const std::string& error);

    tvcnet::Log& log_;
    mutable std::mutex mutex_;
    std::atomic<State> state_{State::Idle};
    std::atomic<int> percent_{0};
    bool want_list_ = false;
    std::string want_url_;
    std::vector<OtaRelease> releases_;
    std::string target_;
    std::string error_;
};
