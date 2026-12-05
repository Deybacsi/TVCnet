// SPDX-License-Identifier: GPL-3.0-or-later
// A small web page on the home network (http://tvcnet.local): the status and the log, for when USB is not plugged in.
#pragma once

#include <Arduino.h>
#include <WebServer.h>

#include <deque>
#include <mutex>
#include <string>

#include "rmt_line.hpp"
#include "tvcnet/hal.hpp"
#include "tvcnet/modem.hpp"

// The log: each line goes to USB and into a ring of the last kLines; any task may write it
class RingLog final : public tvcnet::Log {
public:
    static constexpr std::size_t kLines = 300;

    void line(std::string_view text) override;
    std::string text() const;
    void clear();

private:
    mutable std::mutex mutex_;
    std::deque<std::string> lines_;
};

class WebUi {
public:
    static constexpr const char* kHostname = "tvcnet";

    WebUi(RingLog& log, const tvcnet::Modem& modem, const RmtLine& line) : log_(log), modem_(modem), line_(line) {}
    // After WiFi.mode(): starts mDNS and the server in its own task, so a slow page never stalls the modem's loop
    void begin();

private:
    static void task_entry(void* self);
    void status_page();
    void log_page();

    RingLog& log_;
    const tvcnet::Modem& modem_;
    const RmtLine& line_;
    WebServer server_{80};
};
