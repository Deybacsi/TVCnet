// SPDX-License-Identifier: GPL-3.0-or-later
// The web page (web/index.html, http://tvcnet.local or http://10.0.0.1 on the setup network) and its JSON API.
#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>

#include "bookmarks.hpp"
#include "esp_network.hpp"
#include "flash_files.hpp"
#include "ota.hpp"
#include "programs.hpp"
#include "rmt_line.hpp"
#include "status_led.hpp"
#include "tvcnet/hal.hpp"
#include "tvcnet/modem.hpp"
#include "wifi_manager.hpp"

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

struct WebParts {
    RingLog& log;
    const tvcnet::Modem& modem;
    const RmtLine& line;
    const EspNetwork& network;
    WifiManager& wifi;
    Bookmarks& bookmarks;
    StatusLed& led;
    Ota& ota;
    Programs& programs;
    FlashFiles& files;
    const std::atomic<std::uint64_t>& last_request_us;  // esp_timer time of the last request, 0: none yet
    const std::atomic<std::uint64_t>& last_activity_us;  // a request or a reply on the tape port
};

class WebUi {
public:
    static constexpr const char* kHostname = "tvcnet";

    explicit WebUi(const WebParts& parts) : p_(parts) {}
    // After WifiManager::begin(): the clock, mDNS, and the server in its own task, so a slow page never stalls the modem
    void begin();

private:
    static void task_entry(void* self);
    void task();
    bool captive();
    void page();
    void status();
    void post_join();
    void post_bookmark();
    void post_timezone();
    void post_update();
    // The flash's files: GET /api/files, GET /api/file?name=NAME, POST /api/file?name=NAME (the raw bytes as the
    // body), POST /api/file/delete (name=NAME)
    void files_list();
    void file_get();
    void file_upload_body();
    void file_upload_done();
    void file_delete();
    // A write would stall the flash cache while the TVC talks: refused (409) until the line has been quiet for a while
    bool tvc_busy() const;
    void send_json(const std::string& json);
    void ok() { server_.send(204); }

    WebParts p_;
    WebServer server_{80};
    DNSServer dns_;
    bool dns_on_ = false;
    std::uint32_t restart_at_ = 0;  // millis(), 0: none
    std::string tz_;
    std::uint32_t app_size_ = 0;  // read once: a later getSketchSize() collides with the OTA image check
    std::vector<std::uint8_t> upload_;  // the file being uploaded
    bool upload_ok_ = false;
};
