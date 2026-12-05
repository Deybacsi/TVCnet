// SPDX-License-Identifier: GPL-3.0-or-later
#include "web_ui.hpp"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_timer.h>

#include <cstdio>

#include "tvcnet/codes.hpp"

namespace {

const char kHead[] =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>TVCnet</title><style>"
    "body{font-family:sans-serif;margin:1em;background:#111;color:#cfc}a{color:#8cf}"
    "td{padding:2px 12px 2px 0}pre{font-size:12px;white-space:pre-wrap;word-break:break-all}"
    "</style></head><body><p><b>TVCnet</b> &nbsp; <a href=\"/\">Állapot</a> &nbsp; <a href=\"/log\">Napló</a></p>";

const char kLogBody[] =
    "<p><button onclick=\"fetch('/clear',{method:'POST'}).then(load)\">Törlés</button> "
    "<label><input type=\"checkbox\" id=\"run\" checked> frissítés</label></p><pre id=\"log\"></pre><script>"
    "const log=document.getElementById('log'),run=document.getElementById('run');"
    "function load(){fetch('/log.txt').then(r=>r.text()).then(t=>{"
    "const end=innerHeight+scrollY>=document.body.scrollHeight-20;log.textContent=t;"
    "if(end)scrollTo(0,document.body.scrollHeight)})}"
    "load();setInterval(()=>{if(run.checked)load()},1000)</script></body></html>";

std::string escape(const String& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '&': out += "&amp;"; break;
        default: out += c;
        }
    }
    return out;
}

void row(std::string& html, const char* name, const std::string& value) {
    html += "<tr><td>";
    html += name;
    html += "</td><td>";
    html += value;
    html += "</td></tr>";
}

std::string number(std::uint32_t value) { return std::to_string(value); }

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
    if (MDNS.begin(kHostname)) {
        MDNS.addService("http", "tcp", 80);
    } else {
        log_.line("mDNS failed");
    }
    server_.on("/", HTTP_GET, [this] { status_page(); });
    server_.on("/log", HTTP_GET, [this] { log_page(); });
    server_.on("/log.txt", HTTP_GET, [this] {
        const std::string text = log_.text();
        server_.send(200, "text/plain; charset=utf-8", text.c_str());
    });
    server_.on("/clear", HTTP_POST, [this] {
        log_.clear();
        server_.send(204);
    });
    server_.onNotFound([this] { server_.send(404, "text/plain", "Nincs ilyen oldal"); });
    server_.begin();
    xTaskCreatePinnedToCore(task_entry, "tvcnet-web", 8192, this, 1, nullptr, 0);
}

void WebUi::task_entry(void* self) {
    for (;;) {
        static_cast<WebUi*>(self)->server_.handleClient();
        delay(2);
    }
}

void WebUi::status_page() {
    const std::uint64_t seconds = esp_timer_get_time() / 1000000;
    char uptime[32];
    std::snprintf(uptime, sizeof uptime, "%u:%02u:%02u", static_cast<unsigned>(seconds / 3600),
                  static_cast<unsigned>(seconds / 60 % 60), static_cast<unsigned>(seconds % 60));
    const bool connected = WiFi.status() == WL_CONNECTED;
    const tvcnet::ModemStats stats = modem_.stats();
    const std::uint8_t speed = modem_.speed();
    char mode[48];
    std::snprintf(mode, sizeof mode, "%u (%u baud, T = %u &micro;s)", static_cast<unsigned>(speed),
                  static_cast<unsigned>(tvcnet::kSpeedModes[speed].baud),
                  static_cast<unsigned>(tvcnet::kSpeedModes[speed].t_us));

    std::string html(kHead);
    html += "<meta http-equiv=\"refresh\" content=\"2\"><table>";
    row(html, "Fordítva", __DATE__ " " __TIME__);
    row(html, "Protokoll", number(tvcnet::kProtocolVersion));
    row(html, "Üzemidő", uptime);
    row(html, "WiFi", connected ? escape(WiFi.SSID()) + ", " + std::to_string(WiFi.RSSI()) + " dBm" : "nincs");
    row(html, "IP", connected ? WiFi.localIP().toString().c_str() : "-");
    row(html, "Utolsó kérés módja", mode);
    row(html, "Skew", std::to_string(line_.skew()) + " &micro;s");
    row(html, "Kérések", number(stats.requests));
    row(html, "Ismétlések", number(stats.repeats));
    row(html, "Rossz keretek", number(stats.bad_frames));
    row(html, "Kereten kívüli bájtok", number(stats.skipped));
    row(html, "Szabad heap", number(ESP.getFreeHeap()));
    html += "</table></body></html>";
    server_.send(200, "text/html; charset=utf-8", html.c_str());
}

void WebUi::log_page() {
    std::string html(kHead);
    html += kLogBody;
    server_.send(200, "text/html; charset=utf-8", html.c_str());
}
