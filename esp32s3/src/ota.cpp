// SPDX-License-Identifier: GPL-3.0-or-later
#include "ota.hpp"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <WiFi.h>

#include <memory>

// A test build may point this at a local server (FIRMWARE.md, Frissítés)
#ifndef TVCNET_OTA_API
#define TVCNET_OTA_API "https://api.github.com/repos/Deybacsi/TVCnet/releases?per_page=10"
#endif

namespace {

std::unique_ptr<NetworkClient> client_for(const std::string& url) {
    if (url.rfind("https://", 0) == 0) {
        auto secure = std::make_unique<NetworkClientSecure>();
        secure->setInsecure();  // no certificate check
        return secure;
    }
    return std::make_unique<NetworkClient>();
}

}  // namespace

void Ota::begin() { xTaskCreatePinnedToCore(task_entry, "tvcnet-ota", 10240, this, 1, nullptr, 0); }

void Ota::request_list() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::Updating && state_ != State::Done) {
        want_list_ = true;
    }
}

bool Ota::request_update(const std::string& tag) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == State::Listing || state_ == State::Updating || state_ == State::Done || !want_url_.empty()) {
        return false;
    }
    for (const OtaRelease& r : releases_) {
        if (r.tag == tag) {
            want_url_ = r.url;
            target_ = tag;
            return true;
        }
    }
    return false;
}

Ota::Snapshot Ota::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Snapshot s;
    s.state = state_;
    s.releases = releases_;
    s.percent = percent_;
    s.target = target_;
    s.error = error_;
    return s;
}

void Ota::task_entry(void* self) { static_cast<Ota*>(self)->task(); }

void Ota::task() {
    for (;;) {
        bool list = false;
        std::string url;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!want_url_.empty()) {
                url.swap(want_url_);
                state_ = State::Updating;
                percent_ = 0;
                error_.clear();
            } else if (want_list_) {
                want_list_ = false;
                list = true;
                state_ = State::Listing;
                error_.clear();
            }
        }
        if (!url.empty()) {
            flash(url);
        } else if (list) {
            fetch_list();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void Ota::fail(const std::string& error) {
    log_.line(("OTA failed: " + error).c_str());
    std::lock_guard<std::mutex> lock(mutex_);
    error_ = error;
    state_ = State::Failed;
}

void Ota::fetch_list() {
    if (!WiFi.isConnected()) {
        fail("Nincs WiFi kapcsolat.");
        return;
    }
    const std::string api = TVCNET_OTA_API;
    std::unique_ptr<NetworkClient> client = client_for(api);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(15000);
    http.setUserAgent("TVCnet");
    if (!http.begin(*client, api.c_str())) {
        fail("Hibás cím: " + api);
        return;
    }
    http.addHeader("Accept", "application/vnd.github+json");
    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        fail(code < 0 ? "A kiadások listája nem érhető el." : "A GitHub válasza: HTTP " + std::to_string(code));
        return;
    }
    const String body = http.getString();
    http.end();
    std::vector<OtaRelease> list = ota_releases(std::string_view(body.c_str(), body.length()));
    log_.line(("OTA: " + std::to_string(list.size()) + " releases").c_str());
    std::lock_guard<std::mutex> lock(mutex_);
    releases_ = std::move(list);
    state_ = State::Ready;
}

void Ota::flash(const std::string& url) {
    log_.line(("OTA: " + url).c_str());
    std::unique_ptr<NetworkClient> client = client_for(url);
    HTTPClient http;
    http.useHTTP10(true);  // no chunked transfer: the stream is the image
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(30000);
    http.setUserAgent("TVCnet");
    if (!http.begin(*client, url.c_str())) {
        fail("Hibás cím: " + url);
        return;
    }
    const int code = http.GET();
    const int size = http.getSize();
    if (code != HTTP_CODE_OK || size <= 0) {
        http.end();
        fail(code < 0 ? "A letöltés nem indult el." : "A letöltés válasza: HTTP " + std::to_string(code));
        return;
    }
    Update.onProgress([this](std::size_t done, std::size_t total) {
        if (total > 0) {
            percent_ = static_cast<int>(static_cast<std::uint64_t>(done) * 100 / total);
        }
    });
    const bool started = Update.begin(size, U_FLASH);
    const std::size_t written = started ? Update.writeStream(*http.getStreamPtr()) : 0;
    http.end();
    if (!started || written != static_cast<std::size_t>(size) || !Update.end()) {
        const std::string error = Update.errorString();
        Update.abort();
        fail("Sikertelen frissítés (" + error + "). A régi firmware fut tovább.");
        return;
    }
    percent_ = 100;
    state_ = State::Done;
    log_.line("OTA: done, restarting");
    delay(3000);  // the page sees Done before the restart
    ESP.restart();
}
