// SPDX-License-Identifier: GPL-3.0-or-later
#include "esp_network.hpp"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include <algorithm>
#include <memory>
#include <optional>

#include "tvcnet/codes.hpp"
#include "tvcnet/hayes.hpp"
#include "tvcnet/url.hpp"

namespace st = tvcnet::status;

namespace {

class Lock {
public:
    explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex_); }

private:
    SemaphoreHandle_t mutex_;
};

}  // namespace

void EspNetwork::begin() {
    mutex_ = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(task_entry, "tvcnet-net", 8192, this, 1, &task_, 0);
}

bool EspNetwork::wifi_connected() const { return WiFi.status() == WL_CONNECTED; }

std::array<std::uint8_t, 4> EspNetwork::ip() const {
    if (!wifi_connected()) {
        return {};
    }
    const IPAddress ip = WiFi.localIP();
    return {ip[0], ip[1], ip[2], ip[3]};
}

bool EspNetwork::wifi_join(std::string_view ssid, std::string_view password) { return wifi_.join(ssid, password); }

std::string EspNetwork::describe() const {
    Lock lock(mutex_);
    if (!job_) {
        return {};
    }
    const char* state = error_ ? ", hiba" : finished_ ? ", vége" : "";
    if (listen_) {
        return "LISTEN :" + std::to_string(port_) + (connected_ ? ", kliens: " + host_ : ", vár") + state;
    }
    return tcp_ ? "TCP " + host_ + ":" + std::to_string(port_) + state : "GET " + url_ + state;
}

std::uint8_t EspNetwork::http_get(std::string_view url) {
    std::optional<Bookmark> mark;
    if (url.find("://") == std::string_view::npos && (mark = bookmarks_.find(url)) && !mark->tcp) {
        url = mark->target;
    }
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
        ++errors_;
        return st::kErrParam;
    }
    if (local_handler_ && url.rfind(kLocalPrefix, 0) == 0) {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        std::string text;
        const bool found = local_handler_(url.substr(kLocalPrefix.size() - 1), data, size, text);
        Lock lock(mutex_);
        start_job(false);
        url_.assign(url);
        started_ = true;
        if (!found) {
            ++errors_;
            error_ = st::kErrHttp;
            http_status_ = 404;
            info_ = {404, {}, url_};
            return st::kOk;
        }
        info_ = {200, {}, url_};
        if (!data) {
            local_text_ = std::move(text);
            data = reinterpret_cast<const std::uint8_t*>(local_text_.data());
            size = local_text_.size();
        }
        local_data_ = data;
        local_size_ = size;
        length_ = static_cast<std::int64_t>(size);
        finished_ = true;
        return st::kOk;
    }
    if (!wifi_connected()) {
        ++errors_;
        return st::kErrNoWifi;
    }
    {
        Lock lock(mutex_);
        start_job(false);
        url_.assign(url);
    }
    xTaskNotifyGive(task_);
    return st::kOk;
}

std::uint8_t EspNetwork::tcp_open(std::string_view host, std::uint16_t port) {
    std::optional<Bookmark> mark;
    if (port == 0) {
        mark = bookmarks_.find(host);
        if (!mark || !mark->tcp || !tvcnet::parse_host_port(mark->target, host, port) || port == 0) {
            ++errors_;
            return st::kErrParam;
        }
    }
    if (host.empty() || host.size() > 253) {
        ++errors_;
        return st::kErrParam;
    }
    if (!wifi_connected()) {
        ++errors_;
        return st::kErrNoWifi;
    }
    {
        Lock lock(mutex_);
        start_job(true);
        host_.assign(host);
        port_ = port;
    }
    xTaskNotifyGive(task_);
    return st::kOk;
}

std::uint8_t EspNetwork::tcp_listen(std::uint16_t port) {
    if (port == 0) {
        ++errors_;
        return st::kErrParam;
    }
    if (!wifi_connected()) {
        ++errors_;
        return st::kErrNoWifi;
    }
    {
        Lock lock(mutex_);
        start_job(true);
        listen_ = true;
        host_.clear();
        port_ = port;
    }
    xTaskNotifyGive(task_);
    return st::kOk;
}

std::uint8_t EspNetwork::tcp_send(const std::uint8_t* data, std::size_t size) {
    Lock lock(mutex_);
    if (!job_ || !tcp_) {
        return st::kNone;
    }
    if (error_) {
        return error_;
    }
    if (finished_) {
        return st::kErrLost;
    }
    if (send_.size() + size > kSendQueue) {
        return st::kBusy;
    }
    send_.insert(send_.end(), data, data + size);
    return st::kOk;
}

void EspNetwork::start_job(bool tcp) {
    ++job_id_;
    job_ = true;
    tcp_ = tcp;
    listen_ = false;
    connected_ = false;
    started_ = false;
    finished_ = false;
    error_ = 0;
    http_status_ = 0;
    info_ = {};
    length_ = -1;
    buffer_.clear();
    send_.clear();
    local_data_ = nullptr;
    local_size_ = 0;
    local_pos_ = 0;
}

void EspNetwork::fail(std::uint32_t id, std::uint8_t code, std::uint16_t http_status) {
    ++errors_;
    Lock lock(mutex_);
    if (current(id)) {
        error_ = code;
        http_status_ = http_status;
    }
}

std::uint8_t EspNetwork::next(std::vector<std::uint8_t>& out, std::size_t max, std::uint16_t& detail) {
    out.clear();
    Lock lock(mutex_);
    if (!job_) {
        return st::kNone;
    }
    if (local_data_) {
        const std::size_t n = std::min(max, local_size_ - local_pos_);
        out.assign(local_data_ + local_pos_, local_data_ + local_pos_ + n);
        local_pos_ += n;
        if (local_pos_ < local_size_) {
            return st::kData;
        }
        job_ = false;
        local_data_ = nullptr;
        return st::kEnd;
    }
    if (buffer_.empty()) {
        if (error_) {
            job_ = false;
            detail = http_status_;
            return error_;
        }
        if (finished_) {
            job_ = false;
            return st::kEnd;
        }
        return st::kBusy;
    }
    const std::size_t n = std::min(max, buffer_.size());
    out.assign(buffer_.begin(), buffer_.begin() + static_cast<long>(n));
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<long>(n));
    if (buffer_.empty() && finished_ && !error_) {
        job_ = false;
        return st::kEnd;
    }
    return st::kData;
}

std::uint8_t EspNetwork::job_state() const {
    Lock lock(mutex_);
    if (!job_) {
        return st::kNone;
    }
    if (local_data_) {
        return local_pos_ < local_size_ ? st::kData : st::kEnd;
    }
    if (!buffer_.empty()) {
        return st::kData;
    }
    if (error_) {
        return error_;
    }
    if (finished_) {
        return st::kEnd;
    }
    return tcp_ && connected_ ? st::kOk : st::kBusy;
}

std::uint8_t EspNetwork::http_info(tvcnet::HttpInfo& out) const {
    Lock lock(mutex_);
    if (info_.status == 0) {
        return job_ && !tcp_ && !error_ ? st::kBusy : st::kNone;
    }
    out = info_;
    return st::kOk;
}

std::int64_t EspNetwork::content_length() const {
    Lock lock(mutex_);
    return length_;
}

void EspNetwork::close() {
    Lock lock(mutex_);
    ++job_id_;
    job_ = false;
    buffer_.clear();
    send_.clear();
    local_data_ = nullptr;
}

void EspNetwork::task_entry(void* self) { static_cast<EspNetwork*>(self)->task(); }

void EspNetwork::task() {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        std::uint32_t id;
        bool tcp;
        bool listen;
        std::string target;
        std::uint16_t port;
        {
            Lock lock(mutex_);
            if (!job_ || started_) {
                continue;
            }
            started_ = true;
            id = job_id_;
            tcp = tcp_;
            listen = listen_;
            target = tcp ? host_ : url_;
            port = port_;
        }
        if (listen) {
            run_listen(id, port);
        } else if (tcp) {
            run_tcp(id, target, port);
        } else {
            run_job(id, target);
        }
    }
}

void EspNetwork::run_job(std::uint32_t id, const std::string& first_url) {
    std::string url = first_url;
    std::unique_ptr<NetworkClient> client;
    std::optional<HTTPClient> http;  // destroyed before the client it uses
    int code = 0;
    // HTTPClient itself does not follow a redirect between http and https, and does not tell the final URL
    for (int redirects = 0;; ++redirects) {
        http.reset();
        if (url.rfind("https://", 0) == 0) {
            auto secure = std::make_unique<NetworkClientSecure>();
            secure->setInsecure();  // ⚑ no certificate check yet
            client = std::move(secure);
        } else {
            client = std::make_unique<NetworkClient>();
        }
        http.emplace();
        http->useHTTP10(true);  // no chunked transfer: the stream is the body
        http->setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        http->setTimeout(15000);
        const char* wanted[] = {"Content-Type"};
        http->collectHeaders(wanted, 1);
        if (!http->begin(*client, url.c_str())) {
            fail(id, st::kErrParam);
            return;
        }
        code = http->GET();
        if (code < 0) {
            fail(id, code == HTTPC_ERROR_READ_TIMEOUT ? st::kErrLost : st::kErrConnect);
            http->end();
            return;
        }
        if (!tvcnet::is_redirect(code) || redirects == tvcnet::kMaxRedirects) {
            break;
        }
        std::string next = tvcnet::resolve_url(url, http->getLocation().c_str());
        if (next.empty()) {
            break;
        }
        http->end();
        {
            Lock lock(mutex_);
            if (!current(id)) {
                return;
            }
        }
        url = std::move(next);
    }
    {
        Lock lock(mutex_);
        if (!current(id)) {
            http->end();
            return;
        }
        info_ = {static_cast<std::uint16_t>(code), http->header("Content-Type").c_str(), url};
        length_ = http->getSize();
    }
    // a redirect that could not be followed has no content of its own
    if (code >= 300) {
        fail(id, st::kErrHttp, static_cast<std::uint16_t>(code));
        http->end();
        return;
    }
    NetworkClient* stream = http->getStreamPtr();
    std::int64_t left = http->getSize();
    std::uint8_t chunk[512];
    std::uint32_t idle_ms = 0;
    while (left != 0) {
        std::size_t room;
        {
            Lock lock(mutex_);
            if (!current(id)) {
                http->end();
                return;
            }
            room = kBuffer - buffer_.size();
        }
        const int available = stream->available();
        if (available <= 0 || room == 0) {
            if (!stream->connected() && available <= 0) {
                break;
            }
            if (available <= 0 && (idle_ms += 10) > 15000) {
                fail(id, st::kErrLost);
                http->end();
                return;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        idle_ms = 0;
        std::size_t want = std::min<std::size_t>({sizeof chunk, room, static_cast<std::size_t>(available)});
        if (left > 0) {
            want = std::min<std::size_t>(want, static_cast<std::size_t>(left));
        }
        const int got = stream->read(chunk, want);
        if (got <= 0) {
            continue;
        }
        if (left > 0) {
            left -= got;
        }
        Lock lock(mutex_);
        if (current(id)) {
            buffer_.insert(buffer_.end(), chunk, chunk + got);
        }
    }
    http->end();
    if (left > 0) {
        fail(id, st::kErrLost);
        return;
    }
    Lock lock(mutex_);
    if (current(id)) {
        finished_ = true;
    }
}

void EspNetwork::run_tcp(std::uint32_t id, const std::string& host, std::uint16_t port) {
    IPAddress address;
    if (!WiFi.hostByName(host.c_str(), address)) {
        fail(id, st::kErrDns);
        return;
    }
    NetworkClient client;
    if (!client.connect(address, port, 10000)) {
        fail(id, st::kErrConnect);
        return;
    }
    pump(id, client, nullptr);
}

void EspNetwork::run_listen(std::uint32_t id, std::uint16_t port) {
    NetworkServer server(port, 1);
    server.begin();
    server.setNoDelay(true);
    NetworkClient client;
    while (!client) {
        {
            Lock lock(mutex_);
            if (!current(id)) {
                server.end();
                return;
            }
        }
        if (server.hasClient()) {
            client = server.accept();
        } else {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    {
        Lock lock(mutex_);
        if (current(id)) {
            host_ = client.remoteIP().toString().c_str();
        }
    }
    pump(id, client, &server);
    server.end();
}

void EspNetwork::pump(std::uint32_t id, NetworkClient& client, NetworkServer* server) {
    client.setNoDelay(true);
    std::uint8_t chunk[512];
    for (bool first = true;; first = false) {
        if (server && server->hasClient()) {
            NetworkClient extra = server->accept();
            extra.stop();
        }
        std::size_t out = 0;
        std::size_t room;
        {
            Lock lock(mutex_);
            if (!current(id)) {
                client.stop();
                return;
            }
            if (first) {
                connected_ = true;
            }
            room = std::min(kBuffer - buffer_.size(), sizeof chunk);
            out = std::min(send_.size(), sizeof chunk);
            std::copy(send_.begin(), send_.begin() + static_cast<long>(out), chunk);
            send_.erase(send_.begin(), send_.begin() + static_cast<long>(out));
        }
        bool idle = true;
        if (out > 0) {
            if (client.write(chunk, out) != out) {
                fail(id, st::kErrLost);
                client.stop();
                return;
            }
            idle = false;
        }
        const int available = client.available();
        if (available > 0 && room > 0) {
            const int got = client.read(chunk, std::min<std::size_t>(room, static_cast<std::size_t>(available)));
            if (got > 0) {
                Lock lock(mutex_);
                if (current(id)) {
                    buffer_.insert(buffer_.end(), chunk, chunk + got);
                }
                idle = false;
            }
        } else if (available <= 0 && !client.connected()) {
            client.stop();
            Lock lock(mutex_);
            if (current(id)) {
                finished_ = true;
            }
            return;
        }
        if (idle) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
}
