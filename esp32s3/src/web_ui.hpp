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
#include "tape_player.hpp"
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
    const TapePlayer& tape;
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
    // The flash's files: GET /api/files, GET /api/file?name=NAME, PUT /api/file/NAME (the raw bytes as the body; the
    // name is in the path because WebServer drops the query of a raw upload), POST /api/file/delete (name=NAME)
    void files_list();
    void file_get();
    void file_upload_body();
    void file_upload_done();
    void file_delete();
    // A flash write stalls the cache, and with it the tape port: waits until a reply has just gone out (the TVC's next
    // request is some ms away, and a lost one is sent again) or the port is quiet; false: a tape plays, or no gap came
    bool wait_for_gap() const;
    // Writes the file in flash sectors, one per gap; on an error nothing stays of it
    std::uint8_t write_in_gaps(const std::string& name, const std::vector<std::uint8_t>& data);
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
