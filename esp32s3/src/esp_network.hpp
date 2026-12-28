// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi and the one network job (HTTP(S) GET or TCP) on the ESP32-S3. The job runs in its own FreeRTOS task, so the
// modem never blocks; it reads only as much as the buffer holds, the TVC's NEXT and TERM requests empty it.
#pragma once

#include <Arduino.h>
#include <NetworkClient.h>
#include <NetworkServer.h>

#include <atomic>
#include <deque>
#include <functional>
#include <string>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "bookmarks.hpp"
#include "tvcnet/hal.hpp"
#include "wifi_manager.hpp"

class EspNetwork final : public tvcnet::Network {
public:
    static constexpr std::size_t kBuffer = 32 * 1024;
    static constexpr std::size_t kSendQueue = 4096;

    // A GET of http://127.0.0.1/<path>: data and size, or text; false: 404
    using LocalHandler =
        std::function<bool(std::string_view path, const std::uint8_t*& data, std::size_t& size, std::string& text)>;
    static constexpr std::string_view kLocalPrefix = "http://127.0.0.1/";

    EspNetwork(WifiManager& wifi, const Bookmarks& bookmarks) : wifi_(wifi), bookmarks_(bookmarks) {}
    // Starts the job task; WifiManager::begin() comes first.
    void begin();
    // GETs of kLocalPrefix go here, without WiFi; set before begin()
    void set_local(LocalHandler handler) { local_handler_ = std::move(handler); }
    // The running job for the web page, e.g. "TCP bbs.example.org:23"; empty: none
    std::string describe() const;
    // Failed jobs and refused GET / OPEN requests since the start, for the status LED
    std::uint32_t errors() const { return errors_; }

    bool wifi_connected() const override;
    std::array<std::uint8_t, 4> ip() const override;
    bool wifi_join(std::string_view ssid, std::string_view password) override;
    std::uint8_t http_get(std::string_view url) override;
    std::uint8_t tcp_open(std::string_view host, std::uint16_t port) override;
    std::uint8_t tcp_listen(std::uint16_t port) override;
    std::uint8_t tcp_send(const std::uint8_t* data, std::size_t size) override;
    std::uint8_t next(std::vector<std::uint8_t>& out, std::size_t max, std::uint16_t& detail) override;
    std::uint8_t job_state() const override;
    std::uint8_t http_info(tvcnet::HttpInfo& out) const override;
    std::int64_t content_length() const override;
    void close() override;

private:
    static void task_entry(void* self);
    void task();
    // Guarded by mutex_: a new job replaces the old one, which its task run notices by the id
    void start_job(bool tcp);
    void run_job(std::uint32_t id, const std::string& url);
    void run_tcp(std::uint32_t id, const std::string& host, std::uint16_t port);
    void run_listen(std::uint32_t id, std::uint16_t port);
    // Moves bytes both ways until the job ends or the peer closes; a listening server's new clients are refused
    void pump(std::uint32_t id, NetworkClient& client, NetworkServer* server);
    void fail(std::uint32_t id, std::uint8_t code, std::uint16_t http_status = 0);
    bool current(std::uint32_t id) const { return id == job_id_; }

    WifiManager& wifi_;
    const Bookmarks& bookmarks_;
    LocalHandler local_handler_;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    std::atomic<std::uint32_t> errors_{0};
    TaskHandle_t task_ = nullptr;
    // Guarded by mutex_
    std::uint32_t job_id_ = 0;
    bool job_ = false;
    bool tcp_ = false;
    bool listen_ = false;    // TCP: waits for a client instead of connecting
    bool connected_ = false; // TCP: the connection is up
    bool started_ = false;   // the task took the job
    bool finished_ = false;
    std::uint8_t error_ = 0;
    std::uint16_t http_status_ = 0;
    tvcnet::HttpInfo info_;  // status 0: no answer yet, or no GET; kept after the job
    std::int64_t length_ = -1;
    std::string url_;
    std::string host_;
    std::uint16_t port_ = 0;
    std::deque<std::uint8_t> buffer_;
    std::deque<std::uint8_t> send_;
    // A local GET's body: local_data_ points into flash or into local_text_; nullptr: not a local job
    const std::uint8_t* local_data_ = nullptr;
    std::size_t local_size_ = 0;
    std::size_t local_pos_ = 0;
    std::string local_text_;
};
