// SPDX-License-Identifier: GPL-3.0-or-later
#include "web_ui.hpp"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <uri/UriBraces.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "tvcnet/codes.hpp"
#include "web_page.h"

#ifndef TVCNET_VERSION
#define TVCNET_VERSION "unknown"
#endif

namespace {

constexpr const char* kPrefs = "tvcnet";
constexpr const char* kTvcBusy = "A TVC éppen magnóként tölt be, próbáld újra később.";

struct TimeZone {
    const char* name;
    const char* posix;
};
constexpr TimeZone kZones[] = {
    {"Europe/Budapest", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
    {"UTC", "UTC0"},
};

const TimeZone& zone(const std::string& name) {
    for (const TimeZone& z : kZones) {
        if (name == z.name) {
            return z;
        }
    }
    return kZones[0];
}

std::string json(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\u%04x", static_cast<unsigned>(c));
            out += esc;
        } else {
            out += c;
        }
    }
    return out + '"';
}

std::string field(const char* name, const std::string& value) { return std::string("\"") + name + "\":" + value; }
std::string field(const char* name, long long value) { return field(name, std::to_string(value)); }

}  // namespace

void RingLog::line(std::string_view text) {
    char stamp[16];
    std::snprintf(stamp, sizeof stamp, "%9.3f ", esp_timer_get_time() / 1e6);
    std::string entry(stamp);
    entry += text;
    Serial.write(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    Serial.write('\n');
    std::lock_guard<std::mutex> lock(mutex_);
    lines_.push_back(std::move(entry));
    if (lines_.size() > kLines) {
        lines_.pop_front();
    }
}

std::string RingLog::text() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string out;
    for (const std::string& entry : lines_) {
        out += entry;
        out += '\n';
    }
    return out;
}

void RingLog::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    lines_.clear();
}

void WebUi::begin() {
    Preferences prefs;
    if (prefs.begin(kPrefs, true)) {
        tz_ = prefs.getString("tz", "").c_str();
        prefs.end();
    }
    tz_ = zone(tz_).name;
    app_size_ = ESP.getSketchSize();
    configTzTime(zone(tz_).posix, "pool.ntp.org", "time.google.com");

    if (MDNS.begin(kHostname)) {
        MDNS.addService("http", "tcp", 80);
        // PC clients find TVCnet modules by this service; the web page and /api/id are on its port
        MDNS.addService("tvcnet", "tcp", 80);
        MDNS.addServiceTxt("tvcnet", "tcp", "protocol", String(tvcnet::kProtocolVersion));
        MDNS.addServiceTxt("tvcnet", "tcp", "listen", String(tvcnet::kDefaultListenPort));
    } else {
        p_.log.line("mDNS failed");
    }
    server_.on("/", HTTP_GET, [this] { page(); });
    server_.on("/api/id", HTTP_GET, [this] {
        const std::string body = "{" + field("device", json("TVCnet")) + "," +
                                 field("protocol", tvcnet::kProtocolVersion) + "," +
                                 field("firmware", json(TVCNET_VERSION)) + "," +
                                 field("listen", tvcnet::kDefaultListenPort) + "}";
        server_.send(200, "application/json", body.c_str());
    });
    server_.on("/api/status", HTTP_GET, [this] { status(); });
    server_.on("/api/log", HTTP_GET, [this] {
        const std::string text = p_.log.text();
        server_.send(200, "text/plain; charset=utf-8", text.c_str());
    });
    server_.on("/log.txt", HTTP_GET, [this] {
        if (server_.hasArg("dl")) {
            server_.sendHeader("Content-Disposition", "attachment; filename=\"tvcnet-naplo.txt\"");
        }
        const std::string text = p_.log.text();
        server_.send(200, "text/plain; charset=utf-8", text.c_str());
    });
    server_.on("/api/log/clear", HTTP_POST, [this] {
        p_.log.clear();
        ok();
    });
    server_.on("/api/scan", HTTP_POST, [this] {
        p_.wifi.request_scan();
        ok();
    });
    server_.on("/api/join", HTTP_POST, [this] { post_join(); });
    server_.on("/api/forget", HTTP_POST, [this] {
        p_.wifi.forget(server_.arg("ssid").c_str());
        ok();
    });
    server_.on("/api/forget-all", HTTP_POST, [this] {
        p_.log.line("Web: forget all networks");
        p_.wifi.forget_all();
        ok();
    });
    server_.on("/api/bookmark", HTTP_POST, [this] { post_bookmark(); });
    server_.on("/api/bookmark/delete", HTTP_POST, [this] {
        p_.bookmarks.remove(server_.arg("name").c_str());
        ok();
    });
    server_.on("/api/tz", HTTP_POST, [this] { post_timezone(); });
    server_.on("/api/load", HTTP_POST, [this] {
        if (!p_.programs.set_load_target(server_.arg("f").c_str())) {
            server_.send(400, "text/plain; charset=utf-8", "Nincs ilyen program.");
            return;
        }
        p_.log.line(("Web: LOAD plays " + std::string(p_.programs.load_target().file)).c_str());
        ok();
    });
    server_.on("/api/led", HTTP_POST, [this] {
        p_.led.set(static_cast<std::uint8_t>(server_.arg("b").toInt()), server_.arg("a") == "1");
        ok();
    });
    server_.on("/api/ota/list", HTTP_POST, [this] {
        p_.ota.request_list();
        ok();
    });
    server_.on("/api/ota/update", HTTP_POST, [this] { post_update(); });
    server_.on("/api/reboot", HTTP_POST, [this] {
        p_.log.line("Web: restart");
        restart_at_ = (millis() + 500) | 1;
        ok();
    });
    server_.on("/api/factory", HTTP_POST, [this] {
        p_.log.line("Web: factory reset");
        Preferences prefs;
        if (prefs.begin(kPrefs, false)) {
            prefs.clear();
            prefs.end();
        }
        restart_at_ = (millis() + 500) | 1;
        ok();
    });
    server_.on("/api/files", HTTP_GET, [this] { files_list(); });
    server_.on("/api/file", HTTP_GET, [this] { file_get(); });
    server_.on(UriBraces("/api/file/{}"), HTTP_PUT, [this] { file_upload_done(); }, [this] { file_upload_body(); });
    server_.on("/api/file/delete", HTTP_POST, [this] { file_delete(); });
    server_.on("/log", HTTP_GET, [this] {
        server_.sendHeader("Location", "/#naplo");
        server_.send(302);
    });
    server_.onNotFound([this] {
        if (!captive()) {
            server_.send(404, "text/plain; charset=utf-8", "Nincs ilyen oldal");
        }
    });
    server_.begin();
    xTaskCreatePinnedToCore(task_entry, "tvcnet-web", 8192, this, 1, nullptr, 0);
}

void WebUi::task_entry(void* self) { static_cast<WebUi*>(self)->task(); }

void WebUi::task() {
    const IPAddress ap_ip(WifiManager::kApIp[0], WifiManager::kApIp[1], WifiManager::kApIp[2], WifiManager::kApIp[3]);
    for (;;) {
        const bool ap = p_.wifi.ap_active();
        if (ap && !dns_on_) {
            dns_.setErrorReplyCode(DNSReplyCode::NoError);
            dns_on_ = dns_.start(53, "*", ap_ip);
        } else if (!ap && dns_on_) {
            dns_.stop();
            dns_on_ = false;
        }
        if (dns_on_) {
            dns_.processNextRequest();
        }
        server_.handleClient();
        if (restart_at_ && static_cast<std::int32_t>(millis() - restart_at_) >= 0) {
            ESP.restart();
        }
        delay(2);
    }
}

// On the setup network every foreign host goes to the page: that is what makes phones open it
bool WebUi::captive() {
    if (!p_.wifi.ap_active()) {
        return false;
    }
    const String host = server_.hostHeader();
    if (host == "10.0.0.1" || host.startsWith(kHostname) || host == WiFi.localIP().toString()) {
        return false;
    }
    server_.sendHeader("Location", "http://10.0.0.1/");
    server_.send(302, "text/plain", "");
    return true;
}

void WebUi::page() {
    if (captive()) {
        return;
    }
    server_.sendHeader("Content-Encoding", "gzip");
    server_.sendHeader("Cache-Control", "no-store");
    server_.send_P(200, "text/html; charset=utf-8", reinterpret_cast<const char*>(kWebPageGz), sizeof kWebPageGz);
}

void WebUi::send_json(const std::string& text) {
    server_.sendHeader("Cache-Control", "no-store");
    server_.send(200, "application/json", text.c_str());
}

void WebUi::status() {
    const WifiManager::Snapshot w = p_.wifi.snapshot();
    const tvcnet::ModemStats stats = p_.modem.stats();
    const std::uint8_t speed = p_.modem.speed();
    const std::uint64_t now_us = esp_timer_get_time();
    const std::uint64_t last_us = p_.last_request_us.load();
    const esp_partition_t* part = esp_ota_get_running_partition();

    std::string scan;
    for (const WifiManager::ScanEntry& e : w.scan) {
        scan += (scan.empty() ? "{" : ",{") + field("s", json(e.ssid)) + "," + field("r", e.rssi) + "," +
                field("c", e.channel) + "," + field("o", e.open ? 1 : 0) + "}";
    }
    std::string saved, history;
    for (const std::string& s : w.saved) {
        saved += (saved.empty() ? "" : ",") + json(s);
    }
    for (const std::int8_t h : w.history) {
        history += (history.empty() ? "" : ",") + std::to_string(h);
    }
    std::string marks;
    for (const Bookmark& b : p_.bookmarks.list()) {
        marks += (marks.empty() ? "{" : ",{") + field("n", json(b.name)) + "," + field("t", b.tcp ? 1 : 0) + "," +
                 field("u", json(b.target)) + "}";
    }
    std::string progs;
    for (std::size_t i = 0; i < p_.programs.count(); ++i) {
        const BuiltinProgram& p = p_.programs.at(i);
        progs += (progs.empty() ? "{" : ",{") + field("f", json(p.file)) + "," + field("n", json(p.title)) + "," +
                 field("d", json(p.about)) + "," + field("s", static_cast<long long>(p.size())) + "}";
    }
    const BuiltinProgram& target = p_.programs.load_target();
    const std::string load = &target == &p_.programs.menu() ? "" : target.file;
    std::string zones;
    for (const TimeZone& z : kZones) {
        zones += (zones.empty() ? "" : ",") + json(z.name);
    }
    const Ota::Snapshot ota = p_.ota.snapshot();
    const OtaVersion running = ota_version(TVCNET_VERSION);
    std::string releases;
    for (const OtaRelease& r : ota.releases) {
        const OtaVersion v = ota_version(r.tag);
        releases += (releases.empty() ? "{" : ",{") + field("v", json(r.tag)) + "," + field("pre", r.pre ? 1 : 0) +
                    "," + field("new", !running.valid() || v > running ? 1 : 0) + "}";
    }
    char clock[24] = "";
    std::tm tm{};
    if (getLocalTime(&tm, 0) && tm.tm_year >= 125) {
        std::strftime(clock, sizeof clock, "%Y-%m-%d %H:%M:%S", &tm);
    }

    std::string out = "{";
    out += field("v", json(TVCNET_VERSION)) + "," + field("build", json(__DATE__ " " __TIME__)) + "," +
           field("proto", tvcnet::kProtocolVersion) + "," + field("up", static_cast<long long>(now_us / 1000000)) +
           "," + field("heap", ESP.getFreeHeap()) + "," + field("part", json(part ? part->label : "?")) + "," +
           field("app", app_size_) + "," + field("appmax", part ? static_cast<long long>(part->size) : 0);
    out += ",\"net\":{" + field("ok", w.connected ? 1 : 0) + "," + field("ssid", json(w.ssid)) + "," +
           field("rssi", w.rssi) + "," + field("ch", w.channel) + "," + field("ip", json(w.ip)) + "," +
           field("ap", w.ap ? 1 : 0) + "," + field("apn", w.ap_clients) + "," + field("apstop", w.ap_stop_s) + "," +
           field("saved", "[" + saved + "]") + "," + field("scanning", w.scanning ? 1 : 0) + "," +
           field("scan", "[" + scan + "]") + "," + field("join", static_cast<int>(w.join)) + "," +
           field("jssid", json(w.join_ssid)) + "," + field("hist", "[" + history + "]") + "}";
    out += ",\"modem\":{" + field("mode", speed) + "," + field("baud", tvcnet::kSpeedModes[speed].baud) + "," +
           field("t", tvcnet::kSpeedModes[speed].t_us) + "," + field("skew", p_.line.skew()) + "," +
           field("req", stats.requests) + "," + field("rep", stats.repeats) + "," + field("bad", stats.bad_frames) +
           "," + field("skip", stats.skipped) + "," +
           field("last", last_us ? static_cast<long long>((now_us - last_us) / 1000000) : -1) + "," +
           field("job", json(p_.network.describe())) + "}";
    out += "," + field("time", json(clock)) + "," + field("tz", json(tz_)) + "," + field("tzs", "[" + zones + "]") +
           "," + field("bm", "[" + marks + "]") + ",\"prog\":{" + field("load", json(load)) + "," +
           field("menu", static_cast<long long>(p_.programs.menu().size())) + "," + field("l", "[" + progs + "]") +
           "}" + ",\"led\":{" + field("b", p_.led.level()) + "," +
           field("a", p_.led.activity() ? 1 : 0) + "}";
    out += ",\"ota\":{" + field("s", static_cast<int>(ota.state)) + "," + field("p", ota.percent) + "," +
           field("t", json(ota.target)) + "," + field("e", json(ota.error)) + "," + field("rel", "[" + releases + "]") +
           "}}";
    send_json(out);
}

void WebUi::post_join() {
    const String ssid = server_.arg("ssid"), pass = server_.arg("pass");
    if (!p_.wifi.join(ssid.c_str(), pass.c_str())) {
        server_.send(400, "text/plain; charset=utf-8", "A név 1-32 karakter, a jelszó üres vagy 8-64 karakter lehet.");
        return;
    }
    p_.log.line(("Web: join " + std::string(ssid.c_str())).c_str());
    ok();
}

void WebUi::post_bookmark() {
    const std::string error = p_.bookmarks.put(server_.arg("name").c_str(), server_.arg("kind") == "TERM",
                                               server_.arg("target").c_str());
    if (!error.empty()) {
        server_.send(400, "text/plain; charset=utf-8", error.c_str());
        return;
    }
    ok();
}

void WebUi::post_timezone() {
    tz_ = zone(server_.arg("tz").c_str()).name;
    setenv("TZ", zone(tz_).posix, 1);
    tzset();
    Preferences prefs;
    if (prefs.begin(kPrefs, false)) {
        prefs.putString("tz", tz_.c_str());
        prefs.end();
    }
    ok();
}

void WebUi::post_update() {
    const std::string tag = server_.arg("v").c_str();
    if (!p_.ota.request_update(tag)) {
        server_.send(409, "text/plain; charset=utf-8", "Most nem indítható: frissítés vagy keresés fut, vagy nincs ilyen verzió.");
        return;
    }
    p_.log.line(("Web: update to " + tag).c_str());
    ok();
}

bool WebUi::wait_for_gap() const {
    constexpr std::int64_t kQuietUs = 2000000;
    constexpr std::uint32_t kPatienceMs = 5000;
    bool was_sending = p_.line.sending();
    for (const std::uint32_t start = millis(); millis() - start < kPatienceMs; delay(1)) {
        if (p_.tape.playing()) {
            return false;
        }
        const bool sending = p_.line.sending();
        const std::int64_t last = static_cast<std::int64_t>(p_.last_activity_us.load());
        if (!sending && (was_sending || last == 0 || esp_timer_get_time() - last >= kQuietUs)) {
            return true;
        }
        was_sending = sending;
    }
    return false;
}

std::uint8_t WebUi::write_in_gaps(const std::string& name, const std::vector<std::uint8_t>& data) {
    constexpr std::size_t kSector = 4096;
    const std::int64_t old = p_.files.size(name);
    if (data.size() > p_.files.free_bytes() + static_cast<std::size_t>(old > 0 ? old : 0)) {
        return tvcnet::status::kErrFull;
    }
    std::size_t at = 0;
    do {
        std::uint8_t st = tvcnet::status::kBusy;
        const std::size_t size = std::min(kSector, data.size() - at);
        if (wait_for_gap()) {
            st = p_.files.write(name, at, data.data() + at, size);
        }
        if (st != tvcnet::status::kOk) {
            if (at > 0 || st != tvcnet::status::kBusy) {
                p_.files.remove(name);
            }
            return st;
        }
        at += size;
    } while (at < data.size());
    return tvcnet::status::kOk;
}

void WebUi::files_list() {
    std::string list;
    for (const tvcnet::Files::Entry& e : p_.files.list()) {
        list += (list.empty() ? "{" : ",{") + field("n", json(e.name)) + "," + field("s", static_cast<long long>(e.size)) +
                "}";
    }
    send_json("{" + field("ok", p_.files.available() ? 1 : 0) + "," +
              field("total", static_cast<long long>(p_.files.total_bytes())) + "," +
              field("free", static_cast<long long>(p_.files.free_bytes())) + ",\"files\":[" + list + "]}");
}

void WebUi::file_get() {
    const std::string name = server_.arg("name").c_str();
    std::string data;
    if (!tvcnet::valid_file_name(name) || !p_.files.read_all(name, 1024 * 1024, data)) {
        server_.send(404, "text/plain; charset=utf-8", "Nincs ilyen fájl.");
        return;
    }
    server_.sendHeader("Content-Disposition", ("attachment; filename=\"" + tvcnet::upper_file_name(name) + "\"").c_str());
    server_.send_P(200, "application/octet-stream", data.data(), data.size());
}

void WebUi::file_upload_body() {
    // The body arrives in pieces (WebServer's raw upload); the file is written at the end, whole or not at all
    HTTPRaw& raw = server_.raw();
    if (raw.status == RAW_START) {
        upload_.clear();
        upload_ok_ = true;
    } else if (raw.status == RAW_WRITE && upload_ok_) {
        if (upload_.size() + raw.currentSize > p_.files.total_bytes()) {
            upload_ok_ = false;
            upload_.clear();
        } else {
            upload_.insert(upload_.end(), raw.buf, raw.buf + raw.currentSize);
        }
    } else if (raw.status == RAW_ABORTED) {
        upload_ok_ = false;
        upload_.clear();
    }
}

void WebUi::file_upload_done() {
    const std::string name = WebServer::urlDecode(server_.pathArg(0)).c_str();
    std::vector<std::uint8_t> data;
    data.swap(upload_);
    const bool whole = upload_ok_;
    upload_ok_ = false;
    if (!tvcnet::valid_file_name(name)) {
        server_.send(400, "text/plain; charset=utf-8", "A név nem 8.3-as.");
        return;
    }
    if (!p_.files.available()) {
        server_.send(503, "text/plain; charset=utf-8", "Nincs fájlrendszer a flash-en.");
        return;
    }
    if (!whole) {
        server_.send(413, "text/plain; charset=utf-8", "A fájl nem fér el.");
        return;
    }
    const std::uint8_t st = write_in_gaps(name, data);
    if (st == tvcnet::status::kBusy) {
        server_.send(409, "text/plain; charset=utf-8", kTvcBusy);
        return;
    }
    if (st == tvcnet::status::kErrFull) {
        server_.send(413, "text/plain; charset=utf-8", "A fájl nem fér el.");
        return;
    }
    if (st != tvcnet::status::kOk) {
        server_.send(500, "text/plain; charset=utf-8", "Az írás nem sikerült.");
        return;
    }
    p_.log.line(("Web: file " + tvcnet::upper_file_name(name) + ", " + std::to_string(data.size()) + " bytes").c_str());
    ok();
}

void WebUi::file_delete() {
    const std::string name = server_.arg("name").c_str();
    if (!wait_for_gap()) {
        server_.send(409, "text/plain; charset=utf-8", kTvcBusy);
        return;
    }
    if (!tvcnet::valid_file_name(name) || !p_.files.remove(name)) {
        server_.send(404, "text/plain; charset=utf-8", "Nincs ilyen fájl.");
        return;
    }
    p_.log.line(("Web: file " + tvcnet::upper_file_name(name) + " deleted").c_str());
    ok();
}
