// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi: up to 3 saved networks, the strongest known one joined; without a connection an open setup network
// (TVCnet, 10.0.0.1) for a phone. All WiFi calls run in its own task; the others only post requests.
#pragma once

#include <Arduino.h>
#include <WiFi.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "tvcnet/hal.hpp"

class WifiManager {
public:
    static constexpr std::size_t kMaxNetworks = 3;
    static constexpr std::size_t kHistory = 60;  // RSSI samples, one per 10 s
    static constexpr const char* kApName = "TVCnet";
    static constexpr std::array<std::uint8_t, 4> kApIp{10, 0, 0, 1};

    struct Network {
        std::string ssid;
        std::string pass;
    };
    struct ScanEntry {
        std::string ssid;
        int rssi = 0;
        int channel = 0;
        bool open = false;
    };
    enum class Join : std::uint8_t { None, Connecting, Ok, Failed };
    enum class Light : std::uint8_t { Offline, Connecting, Connected, Setup };  // for the status LED

    struct Snapshot {
        bool connected = false;
        std::string ssid;
        int rssi = 0;
        int channel = 0;
        std::string ip;
        bool ap = false;
        int ap_clients = 0;
        int ap_stop_s = -1;  // seconds until the setup network stops, -1: not planned
        std::vector<std::string> saved;
        std::vector<ScanEntry> scan;
        bool scanning = false;
        Join join = Join::None;
        std::string join_ssid;
        std::array<std::int8_t, kHistory> history{};  // oldest first, 0: no connection
    };

    explicit WifiManager(tvcnet::Log& log) : log_(log) {}
    void begin();

    bool connected() const { return WiFi.status() == WL_CONNECTED; }
    bool ap_active() const;
    // Tries the network; it is saved only once it connected. False if the SSID or password is unusable.
    bool join(std::string_view ssid, std::string_view pass);
    void forget(std::string_view ssid);
    void forget_all();
    void request_scan();
    // The BOOT button: the setup network for 10 minutes, even with a connection
    void hold_ap();
    Snapshot snapshot() const;
    Light light() const { return light_; }

private:
    enum class State : std::uint8_t { Idle, Connecting, Connected };

    static void task_entry(void* self);
    void task();
    void tick(std::uint32_t now);
    void scan();
    void connect(const Network& network, std::uint32_t timeout_ms, std::uint32_t now);
    void try_known(std::uint32_t now);
    void on_connected(std::uint32_t now);
    void start_ap();
    void stop_ap();
    void sample(std::uint32_t now);
    void load();
    void save() const;
    std::uint32_t retry_ms() const;

    tvcnet::Log& log_;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    std::atomic<Light> light_{Light::Connecting};

    // Guarded by mutex_
    std::vector<Network> saved_;
    std::vector<ScanEntry> scan_;
    bool scanning_ = false;
    bool scan_wanted_ = false;
    bool join_wanted_ = false;
    bool forget_all_wanted_ = false;
    bool hold_wanted_ = false;
    Network join_net_;
    Join join_ = Join::None;
    std::string join_ssid_;
    std::array<std::int8_t, kHistory> history_{};
    bool ap_ = false;
    int ap_clients_ = 0;
    std::uint32_t ap_stop_at_ = 0;  // 0: not planned
    std::string ssid_;
    std::string ip_;
    int rssi_ = 0;
    int channel_ = 0;

    // The task's own
    State state_ = State::Idle;
    bool joining_ = false;  // the current attempt is a join(), saved on success
    Network trying_;
    std::uint32_t started_ = 0;
    std::uint32_t deadline_ = 0;
    std::uint32_t next_try_ = 0;
    std::uint32_t lost_at_ = 0;
    std::uint32_t hold_until_ = 0;
    std::uint32_t next_sample_ = 0;
    std::size_t blind_ = 0;  // round robin over saved networks the scan did not show (hidden ones)
};
