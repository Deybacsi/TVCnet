// SPDX-License-Identifier: GPL-3.0-or-later
#include "wifi_manager.hpp"

#include <Preferences.h>

#include <algorithm>

namespace {

constexpr const char* kPrefs = "tvcnet";
constexpr std::uint32_t kTick = 200;
constexpr std::uint32_t kApAfterMs = 30000;       // without a connection this long, the setup network starts
constexpr std::uint32_t kApLingerMs = 60000;      // after a connection, with a phone on the setup network
constexpr std::uint32_t kHoldMs = 600000;         // the BOOT button
constexpr std::uint32_t kConnectMs = 15000;
constexpr std::uint32_t kJoinMs = 20000;
constexpr std::uint32_t kSampleMs = 10000;

class Lock {
public:
    explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex_); }

private:
    SemaphoreHandle_t mutex_;
};

bool after(std::uint32_t now, std::uint32_t when) { return static_cast<std::int32_t>(now - when) >= 0; }

IPAddress ap_ip() { return IPAddress(WifiManager::kApIp[0], WifiManager::kApIp[1], WifiManager::kApIp[2], WifiManager::kApIp[3]); }

}  // namespace

void WifiManager::begin() {
    mutex_ = xSemaphoreCreateMutex();
    load();
    WiFi.persistent(false);  // the saved networks live in our own NVS keys
    WiFi.setHostname("tvcnet");  // before WiFi.mode(): the DHCP name
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    xTaskCreatePinnedToCore(task_entry, "tvcnet-wifi", 6144, this, 1, nullptr, 0);
}

bool WifiManager::ap_active() const {
    Lock lock(mutex_);
    return ap_;
}

bool WifiManager::join(std::string_view ssid, std::string_view pass) {
    if (ssid.empty() || ssid.size() > 32 || (!pass.empty() && (pass.size() < 8 || pass.size() > 64))) {
        return false;
    }
    Lock lock(mutex_);
    join_net_ = {std::string(ssid), std::string(pass)};
    join_wanted_ = true;
    join_ = Join::Connecting;
    join_ssid_.assign(ssid);
    return true;
}

void WifiManager::forget(std::string_view ssid) {
    {
        Lock lock(mutex_);
        saved_.erase(std::remove_if(saved_.begin(), saved_.end(), [&](const Network& n) { return n.ssid == ssid; }),
                     saved_.end());
    }
    save();
}

void WifiManager::forget_all() {
    Lock lock(mutex_);
    forget_all_wanted_ = true;
}

void WifiManager::request_scan() {
    Lock lock(mutex_);
    scan_wanted_ = true;
    scanning_ = true;
}

void WifiManager::hold_ap() {
    Lock lock(mutex_);
    hold_wanted_ = true;
}

WifiManager::Snapshot WifiManager::snapshot() const {
    const std::uint32_t now = millis();
    Lock lock(mutex_);
    Snapshot s;
    s.connected = !ip_.empty();
    s.ssid = ssid_;
    s.rssi = rssi_;
    s.channel = channel_;
    s.ip = ip_;
    s.ap = ap_;
    s.ap_clients = ap_clients_;
    s.ap_stop_s = ap_ && ap_stop_at_ ? static_cast<int>(std::max<std::int32_t>(0, static_cast<std::int32_t>(ap_stop_at_ - now)) / 1000) : -1;
    for (const Network& n : saved_) {
        s.saved.push_back(n.ssid);
    }
    s.scan = scan_;
    s.scanning = scanning_;
    s.join = join_;
    s.join_ssid = join_ssid_;
    s.history = history_;
    return s;
}

void WifiManager::task_entry(void* self) { static_cast<WifiManager*>(self)->task(); }

void WifiManager::task() {
    const std::uint32_t now = millis();
    lost_at_ = now;
    next_sample_ = now;
    next_try_ = now;
    for (;;) {
        tick(millis());
        vTaskDelay(pdMS_TO_TICKS(kTick));
    }
}

void WifiManager::tick(std::uint32_t now) {
    bool want_join, want_scan, want_forget, want_hold, no_saved;
    Network join_net;
    {
        Lock lock(mutex_);
        want_join = join_wanted_;
        want_scan = scan_wanted_;
        want_forget = forget_all_wanted_;
        want_hold = hold_wanted_;
        join_net = join_net_;
        join_wanted_ = scan_wanted_ = forget_all_wanted_ = hold_wanted_ = false;
        no_saved = saved_.empty();
    }
    if (want_forget) {
        {
            Lock lock(mutex_);
            saved_.clear();
        }
        save();
        log_.line("WiFi: all networks forgotten");
        WiFi.disconnect();
        state_ = State::Idle;
        joining_ = false;
        lost_at_ = now - kApAfterMs;
        no_saved = true;
    }
    if (want_hold) {
        hold_until_ = (now + kHoldMs) | 1;
        log_.line("WiFi: setup network held for 10 minutes (BOOT button)");
        if (!ap_) {
            start_ap();
        }
    }
    const bool held = hold_until_ && !after(now, hold_until_);
    if (want_join) {
        log_.line(("WiFi: trying " + join_net.ssid).c_str());
        joining_ = true;
        connect(join_net, kJoinMs, now);
    }

    const wl_status_t status = WiFi.status();
    switch (state_) {
    case State::Idle: {
        // A phone on the setup network would lose it to the channel hopping of a scan
        const bool auto_try = !no_saved && after(now, next_try_) && !(ap_ && ap_clients_ > 0);
        if (want_scan || auto_try) {
            scan();
            if (auto_try) {
                try_known(now);
            }
        }
        break;
    }
    case State::Connecting:
        if (want_scan) {
            Lock lock(mutex_);
            scan_wanted_ = true;
        }
        if (status == WL_CONNECTED) {
            on_connected(now);
        } else if (after(now, deadline_) ||
                   ((status == WL_CONNECT_FAILED || status == WL_NO_SSID_AVAIL) && now - started_ > 3000)) {
            log_.line(("WiFi: could not join " + trying_.ssid).c_str());
            WiFi.disconnect();
            if (joining_) {
                Lock lock(mutex_);
                join_ = Join::Failed;
            }
            joining_ = false;
            state_ = State::Idle;
            next_try_ = now + retry_ms();
        }
        break;
    case State::Connected:
        if (status != WL_CONNECTED) {
            log_.line("WiFi: connection lost");
            state_ = State::Idle;
            lost_at_ = now;
            next_try_ = now + 2000;
            Lock lock(mutex_);
            ip_.clear();
        } else if (want_scan) {
            scan();
        }
        break;
    }

    const bool connected = state_ == State::Connected;
    if (!ap_ && !connected && (no_saved || now - lost_at_ >= kApAfterMs)) {
        start_ap();
    }
    if (ap_) {
        const int clients = WiFi.softAPgetStationNum();
        Lock lock(mutex_);
        ap_clients_ = clients;
    }
    if (ap_ && connected && ap_stop_at_ && after(now, ap_stop_at_) && !held) {
        stop_ap();
    }
    if (ap_ && connected && !ap_stop_at_ && !held) {
        Lock lock(mutex_);
        ap_stop_at_ = (now + (ap_clients_ > 0 ? kApLingerMs : 3000)) | 1;
    }
    if (after(now, next_sample_)) {
        next_sample_ = now + kSampleMs;
        sample(now);
    }
    if (connected) {
        const int rssi = WiFi.RSSI();
        Lock lock(mutex_);
        rssi_ = rssi;
    }
    light_ = ap_ ? Light::Setup
             : connected ? Light::Connected
             : state_ == State::Connecting ? Light::Connecting
             : Light::Offline;
}

void WifiManager::scan() {
    {
        Lock lock(mutex_);
        scanning_ = true;
    }
    if (state_ != State::Connected && !ap_) {
        light_ = Light::Connecting;
    }
    const int n = WiFi.scanNetworks(false, false, false, 120);
    std::vector<ScanEntry> found;
    for (int i = 0; i < n; ++i) {
        const String ssid = WiFi.SSID(i);
        if (ssid.isEmpty()) {
            continue;
        }
        const auto same = std::find_if(found.begin(), found.end(), [&](const ScanEntry& e) { return e.ssid == ssid.c_str(); });
        if (same != found.end()) {
            same->rssi = std::max(same->rssi, static_cast<int>(WiFi.RSSI(i)));
            continue;
        }
        found.push_back({ssid.c_str(), WiFi.RSSI(i), static_cast<int>(WiFi.channel(i)), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
    }
    WiFi.scanDelete();
    std::sort(found.begin(), found.end(), [](const ScanEntry& a, const ScanEntry& b) { return a.rssi > b.rssi; });
    Lock lock(mutex_);
    scan_ = std::move(found);
    scanning_ = false;
}

void WifiManager::try_known(std::uint32_t now) {
    std::vector<Network> saved;
    std::vector<ScanEntry> seen;
    {
        Lock lock(mutex_);
        saved = saved_;
        seen = scan_;
    }
    if (saved.empty()) {
        return;
    }
    for (const ScanEntry& e : seen) {
        const auto known = std::find_if(saved.begin(), saved.end(), [&](const Network& n) { return n.ssid == e.ssid; });
        if (known != saved.end()) {
            log_.line(("WiFi: joining " + known->ssid + ", " + std::to_string(e.rssi) + " dBm").c_str());
            joining_ = false;
            connect(*known, kConnectMs, now);
            return;
        }
    }
    const Network& blind = saved[blind_++ % saved.size()];
    log_.line(("WiFi: no saved network in sight, trying " + blind.ssid + " (it may be hidden)").c_str());
    joining_ = false;
    connect(blind, kConnectMs, now);
}

void WifiManager::connect(const Network& network, std::uint32_t timeout_ms, std::uint32_t now) {
    if (state_ == State::Connected) {
        lost_at_ = now;
    }
    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    WiFi.begin(network.ssid.c_str(), network.pass.empty() ? nullptr : network.pass.c_str());
    trying_ = network;
    started_ = now;
    deadline_ = now + timeout_ms;
    state_ = State::Connecting;
    Lock lock(mutex_);
    ip_.clear();
}

void WifiManager::on_connected(std::uint32_t now) {
    state_ = State::Connected;
    blind_ = 0;
    bool changed;
    {
        Lock lock(mutex_);
        ssid_ = trying_.ssid;
        ip_ = WiFi.localIP().toString().c_str();
        channel_ = WiFi.channel();
        rssi_ = WiFi.RSSI();
        if (joining_) {
            join_ = Join::Ok;
        }
        const auto it = std::find_if(saved_.begin(), saved_.end(), [&](const Network& n) { return n.ssid == trying_.ssid; });
        changed = it == saved_.end() || it != saved_.begin() || it->pass != trying_.pass;
        if (it != saved_.end()) {
            saved_.erase(it);
        }
        saved_.insert(saved_.begin(), trying_);
        if (saved_.size() > kMaxNetworks) {
            saved_.resize(kMaxNetworks);
        }
        if (ap_) {
            ap_stop_at_ = (now + (joining_ || ap_clients_ > 0 ? kApLingerMs : 3000)) | 1;
        }
    }
    joining_ = false;
    if (changed) {
        save();
    }
}

void WifiManager::start_ap() {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAPConfig(ap_ip(), ap_ip(), IPAddress(255, 255, 255, 0), IPAddress(static_cast<std::uint32_t>(0)), ap_ip());
    if (!WiFi.softAP(kApName)) {
        log_.line("WiFi: the setup network did not start");
        return;
    }
    log_.line("WiFi: setup network TVCnet started, http://10.0.0.1");
    Lock lock(mutex_);
    ap_ = true;
    ap_stop_at_ = 0;
}

void WifiManager::stop_ap() {
    WiFi.softAPdisconnect(true);
    log_.line("WiFi: setup network stopped");
    Lock lock(mutex_);
    ap_ = false;
    ap_clients_ = 0;
    ap_stop_at_ = 0;
}

void WifiManager::sample(std::uint32_t) {
    const std::int8_t value = state_ == State::Connected ? static_cast<std::int8_t>(std::clamp(static_cast<int>(WiFi.RSSI()), -127, -1)) : 0;
    Lock lock(mutex_);
    std::rotate(history_.begin(), history_.begin() + 1, history_.end());
    history_.back() = value;
}

std::uint32_t WifiManager::retry_ms() const { return ap_ ? 60000 : 10000; }

void WifiManager::load() {
    Preferences prefs;
    if (!prefs.begin(kPrefs, true)) {
        return;
    }
    for (std::size_t i = 0; i < kMaxNetworks; ++i) {
        const String ssid = prefs.getString(("n" + std::to_string(i) + "s").c_str(), "");
        if (!ssid.isEmpty()) {
            saved_.push_back({ssid.c_str(), prefs.getString(("n" + std::to_string(i) + "p").c_str(), "").c_str()});
        }
    }
    if (saved_.empty()) {
        const String ssid = prefs.getString("ssid", "");  // the single network of firmware v0.1
        if (!ssid.isEmpty()) {
            saved_.push_back({ssid.c_str(), prefs.getString("pass", "").c_str()});
        }
    }
    prefs.end();
}

void WifiManager::save() const {
    std::vector<Network> saved;
    {
        Lock lock(mutex_);
        saved = saved_;
    }
    Preferences prefs;
    if (!prefs.begin(kPrefs, false)) {
        return;
    }
    for (std::size_t i = 0; i < kMaxNetworks; ++i) {
        const std::string s = "n" + std::to_string(i) + "s", p = "n" + std::to_string(i) + "p";
        if (i < saved.size()) {
            prefs.putString(s.c_str(), saved[i].ssid.c_str());
            prefs.putString(p.c_str(), saved[i].pass.c_str());
        } else {
            prefs.remove(s.c_str());
            prefs.remove(p.c_str());
        }
    }
    prefs.remove("ssid");
    prefs.remove("pass");
    prefs.end();
}
