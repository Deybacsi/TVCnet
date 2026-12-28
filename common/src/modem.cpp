// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/modem.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string_view>

#include "tvcnet/codes.hpp"

namespace tvcnet {

namespace {

constexpr std::uint64_t kCaptureWaitUs = 3000000;  // CALIB: for the first edge
constexpr std::uint64_t kCaptureGapUs = 200000;    // CALIB: after the last edge
constexpr std::uint64_t kWaveGapUs = 10000;        // WAVE: from the reply's end
constexpr std::uint32_t kWaveUs = 30000;           // WAVE: the TVC waits 10 ms, then samples for 21 ms
constexpr std::size_t kMaxRuns = 4096;
constexpr int kMaxSkewUs = 40;
constexpr std::size_t kMaxType = 40;               // INFO: the Content-Type

std::uint16_t get_le16(const std::vector<std::uint8_t>& data, std::size_t at) {
    return static_cast<std::uint16_t>(data[at] | data[at + 1] << 8);
}

void put_le(std::vector<std::uint8_t>& out, std::uint64_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

}  // namespace

Modem::Modem(LineOut& out, Network* net, const ModemConfig& config, Log* log)
    : out_(out), net_(net), config_(config), log_(log), hayes_(net) {}

void Modem::reset() {
    receiver_.reset();
    last_request_.clear();
    last_reply_.clear();
    pending_.clear();
    waiting_ = false;
    hayes_.reset();
    after_reply_ = 0;
    capture_ = CaptureState::Off;
    edges_.clear();
    wave_pending_ = false;
    captures_.clear();
    measured_ = Measured::None;
    out_.set_skew(0);
}

void Modem::set_speed(std::uint8_t speed) {
    if (speed >= kSpeedCount || speed == speed_) {
        return;
    }
    speed_ = speed;
    config_.line = line_code_for(speed);
}

ModemStats Modem::stats() const {
    ModemStats stats = stats_;
    stats.bad_frames = receiver_.bad_frames();
    stats.skipped = receiver_.skipped();
    return stats;
}

void Modem::on_byte(std::uint8_t byte, std::uint64_t now_us) {
    if (capturing()) {
        return;
    }
    const std::uint32_t bad = receiver_.bad_frames();
    const std::uint32_t skipped = receiver_.skipped();
    const bool done = receiver_.feed(byte, now_us);
    if (log_ && receiver_.bad_frames() != bad) {
        char text[64];
        std::snprintf(text, sizeof text, "TVC> bad frame (checksum or gap), mode %u", static_cast<unsigned>(speed_));
        log_->line(text);
    }
    if (log_ && receiver_.skipped() != skipped) {
        char text[64];
        std::snprintf(text, sizeof text, "TVC> skipped %02X, mode %u", byte, static_cast<unsigned>(speed_));
        log_->line(text);
    }
    if (done) {
        handle(now_us);
    }
}

void Modem::on_request_start(std::uint64_t start_us) {
    if (!receiver_.busy() || receiver_.last_us() >= start_us) {
        return;
    }
    receiver_.drop();
    if (log_) {
        log_->line("TVC> half frame dropped at a new request");
    }
}

void Modem::handle(std::uint64_t now_us) {
    std::vector<std::uint8_t> request;
    build_frame(kSyncFromTvc, receiver_.ctrl(), receiver_.data().data(), receiver_.data().size(), request);
    log_frame("TVC>", request, false);
    if (request == last_request_ && !last_reply_.empty()) {
        ++stats_.repeats;
    } else {
        ++stats_.requests;
        after_reply_ = 0;
        std::uint8_t status = status::kErrUnknown;
        std::vector<std::uint8_t> data;
        execute(receiver_.ctrl() & kCodeMask, receiver_.data(), now_us, status, data);
        last_request_ = std::move(request);
        last_reply_.clear();
        build_frame(kSyncToTvc, static_cast<std::uint8_t>((receiver_.ctrl() & kToggleBit) | status), data.data(),
                    data.size(), last_reply_);
    }
    log_frame("<TVC", last_reply_, true);
    pending_.clear();
    encode_line(config_.line, last_reply_.data(), last_reply_.size(), pending_);
    due_us_ = now_us + config_.turnaround_us;
    waiting_ = true;
    if (after_reply_ == cmd::kWave) {
        wave_pending_ = true;
    } else if (after_reply_ == cmd::kCalib) {
        capture_ = CaptureState::Armed;
        edges_.clear();
    }
}

void Modem::poll(std::uint64_t now_us) {
    if (waiting_) {
        if (!out_.sending()) {
            out_.send(pending_, due_us_);
            waiting_ = false;
        }
        return;
    }
    if (wave_pending_ && !out_.sending()) {
        out_.send(wave_, now_us + kWaveGapUs);
        wave_pending_ = false;
    }
    if (capture_ == CaptureState::Armed && !out_.sending()) {
        capture_ = CaptureState::Running;
        capture_start_us_ = now_us;
    }
    if (capture_ == CaptureState::Running) {
        const std::uint64_t last = edges_.empty() ? capture_start_us_ : edges_.back().ns / 1000;
        if (now_us > last + (edges_.empty() ? kCaptureWaitUs : kCaptureGapUs)) {
            finish_capture();
        }
    }
}

void Modem::on_motor_edge(std::uint64_t ns, bool high) {
    if (capture_ == CaptureState::Armed && !waiting_ && !out_.sending()) {
        capture_ = CaptureState::Running;
        capture_start_us_ = ns / 1000;
    }
    if (capture_ != CaptureState::Running) {
        return;
    }
    edges_.push_back({ns, high});
    if (edges_.size() >= capture_max_) {
        finish_capture();
    }
}

void Modem::finish_capture() {
    capture_ = CaptureState::Off;
    calib_ = bench::calib(edges_, calib_tcycles_);
    if (calib_.tcycle_ns > 0) {
        tcycle_ns_ = calib_.tcycle_ns;
    }
    measured_ = Measured::Calib;
    receiver_.reset();
    if (log_) {
        char text[64];
        std::snprintf(text, sizeof text, "CALIB: %u edges, mean %.3f us", static_cast<unsigned>(calib_.edges),
                      calib_.mean_ns / 1000);
        log_->line(text);
    }
}

void Modem::measure(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint8_t& status,
                    std::vector<std::uint8_t>& reply) {
    switch (code) {
    case cmd::kCalib: {
        // edges to time, the TVC's T-cycles between two of them (0: not known)
        const std::uint16_t edges = data.size() >= 4 ? get_le16(data, 0) : 0;
        if (edges < 3 || edges > bench::kMaxEdges) {
            status = status::kErrParam;
            return;
        }
        capture_max_ = edges;
        calib_tcycles_ = get_le16(data, 2);
        after_reply_ = cmd::kCalib;
        return;
    }
    case cmd::kWave: {
        // T, pattern, flags (b0: add to the earlier samples of the same wave)
        const std::uint16_t t_us = data.size() >= 3 ? get_le16(data, 0) : 0;
        const std::uint8_t pattern = data.size() >= 3 ? data[2] : 0xFF;
        const bool more = data.size() >= 4 && (data[3] & 1);
        if (t_us < bench::kMinWaveT || t_us > bench::kMaxWaveT || pattern > bench::kPatternMixed) {
            status = status::kErrParam;
            return;
        }
        if (!more || measured_ != Measured::Wave || t_us != wave_t_ || pattern != wave_pattern_) {
            captures_.clear();
        }
        wave_t_ = t_us;
        wave_pattern_ = pattern;
        captures_.emplace_back();
        measured_ = Measured::Wave;
        wave_ = bench::wave_halves(t_us, pattern, kWaveUs + 40u * 2u * t_us);
        after_reply_ = cmd::kWave;
        return;
    }
    case cmd::kRuns: {
        // offset of the first run here, the level of run 0, the runs
        const std::size_t offset = data.size() >= 3 ? get_le16(data, 0) : 0;
        if (data.size() < 3 || captures_.empty() || offset + data.size() - 3 > kMaxRuns) {
            status = status::kErrParam;
            return;
        }
        bench::Capture& capture = captures_.back();
        capture.first_high = data[2] != 0;
        if (capture.runs.size() < offset + data.size() - 3) {
            capture.runs.resize(offset + data.size() - 3);
        }
        std::copy(data.begin() + 3, data.end(), capture.runs.begin() + static_cast<long>(offset));
        return;
    }
    case cmd::kSkew: {
        // the precompensation in us + 128, until the next SKEW or reset
        if (data.size() != 1 || data[0] < 128 - kMaxSkewUs || data[0] > 128 + kMaxSkewUs) {
            status = status::kErrParam;
            return;
        }
        out_.set_skew(data[0] - 128);
        return;
    }
    case cmd::kReport: {
        const bool detail = !data.empty() && data[0] != 0;
        std::string text = "Nincs meres.\r\n";
        if (measured_ == Measured::Calib) {
            text = bench::calib_report(calib_, calib_tcycles_);
        } else if (measured_ == Measured::Wave) {
            const bench::WaveResult result =
                bench::wave(wave_t_, wave_pattern_, captures_, tcycle_ns_ * bench::kSampleTcycles);
            text = bench::wave_report(wave_t_, wave_pattern_, result, detail);
        }
        reply.assign(text.begin(), text.begin() + static_cast<long>(std::min(text.size(), kMaxData)));
        return;
    }
    default:
        status = status::kErrUnknown;
        return;
    }
}

void Modem::execute(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint64_t now_us, std::uint8_t& status,
                    std::vector<std::uint8_t>& reply) {
    status = status::kOk;
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    switch (code) {
    case cmd::kPing:
        reply.push_back(kProtocolVersion);
        return;
    case cmd::kEcho:
        reply = data;
        return;
    case cmd::kStatus: {
        // wifi up, IPv4, job state, whole length (FFFFFFFFh: unknown)
        reply.push_back(net_ && net_->wifi_connected() ? 1 : 0);
        const std::array<std::uint8_t, 4> ip = net_ ? net_->ip() : std::array<std::uint8_t, 4>{};
        reply.insert(reply.end(), ip.begin(), ip.end());
        reply.push_back(net_ ? net_->job_state() : status::kNone);
        const std::int64_t length = net_ ? net_->content_length() : -1;
        put_le(reply, length < 0 || length > 0xFFFFFFFE ? 0xFFFFFFFFu : static_cast<std::uint64_t>(length), 4);
        return;
    }
    case cmd::kWifi: {
        const std::size_t comma = text.find(',');
        if (comma == std::string_view::npos || comma == 0) {
            status = status::kErrParam;
        } else if (!net_) {
            status = status::kErrNoWifi;
        } else if (!net_->wifi_join(text.substr(0, comma), text.substr(comma + 1))) {
            status = status::kErrParam;
        }
        return;
    }
    case cmd::kGet:
        if (data.empty()) {
            status = status::kErrParam;
        } else if (!net_) {
            status = status::kErrNoWifi;
        } else {
            hayes_.drop();
            status = net_->http_get(text);
        }
        return;
    case cmd::kOpen: {
        std::string_view host;
        std::uint16_t port = 0;
        if (!parse_host_port(text, host, port)) {
            status = status::kErrParam;
        } else if (!net_) {
            status = status::kErrNoWifi;
        } else {
            hayes_.drop();
            status = net_->tcp_open(host, port);
        }
        return;
    }
    case cmd::kListen: {
        // DATA: none, or the port as 2 bytes, low byte first; port 0 is the default port too
        std::uint16_t port = kDefaultListenPort;
        if (data.size() == 2) {
            const auto given = static_cast<std::uint16_t>(data[0] | data[1] << 8);
            port = given ? given : kDefaultListenPort;
        } else if (!data.empty()) {
            status = status::kErrParam;
            return;
        }
        if (!net_) {
            status = status::kErrNoWifi;
        } else {
            hayes_.drop();
            status = net_->tcp_listen(port);
        }
        return;
    }
    case cmd::kSend:
        if (!net_) {
            status = status::kNone;
        } else if (!data.empty()) {
            status = net_->tcp_send(data.data(), data.size());
        }
        return;
    case cmd::kTerm:
        status = hayes_.exchange(data.data(), data.size(), now_us, reply, kMaxData);
        return;
    case cmd::kNext: {
        if (!net_) {
            status = status::kNone;
            return;
        }
        const std::size_t max = !data.empty() && data[0] != 0 ? data[0] : kMaxData;
        std::uint16_t detail = 0;
        status = net_->next(reply, max, detail);
        if (reply.size() > max) {
            reply.resize(max);
        }
        if (status == status::kErrHttp) {
            reply.clear();
            put_le(reply, detail, 2);
        }
        return;
    }
    case cmd::kClose:
        hayes_.drop();
        if (net_) {
            net_->close();
        }
        return;
    case cmd::kInfo: {
        // Reply: the HTTP status (2), the Content-Type's length (1), the type in lower case without its parameters, the
        // final URL (nothing if it does not fit)
        HttpInfo info;
        status = net_ ? net_->http_info(info) : status::kNone;
        if (status != status::kOk) {
            return;
        }
        std::string type = info.type.substr(0, info.type.find(';'));
        type.erase(std::remove(type.begin(), type.end(), ' '), type.end());
        type.resize(std::min(type.size(), kMaxType));
        std::transform(type.begin(), type.end(), type.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        put_le(reply, info.status, 2);
        reply.push_back(static_cast<std::uint8_t>(type.size()));
        reply.insert(reply.end(), type.begin(), type.end());
        if (reply.size() + info.url.size() <= kMaxData) {
            reply.insert(reply.end(), info.url.begin(), info.url.end());
        }
        return;
    }
    case cmd::kCalib:
    case cmd::kWave:
    case cmd::kRuns:
    case cmd::kReport:
    case cmd::kSkew:
        measure(code, data, status, reply);
        return;
    case cmd::kFlist:
    case cmd::kFread:
    case cmd::kFwrite:
    case cmd::kFdel:
        file_command(code, data, status, reply);
        return;
    default:
        status = status::kErrUnknown;
        return;
    }
}

void Modem::file_command(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint8_t& status,
                         std::vector<std::uint8_t>& reply) {
    if (!files_ || !files_->available()) {
        status = status::kErrStore;
        return;
    }
    const auto text = [&](std::size_t from, std::size_t size) {
        return std::string_view(reinterpret_cast<const char*>(data.data()) + from, size);
    };
    const auto get_le32 = [&](std::size_t at) {
        return static_cast<std::uint32_t>(data[at] | data[at + 1] << 8 | data[at + 2] << 16) |
               static_cast<std::uint32_t>(data[at + 3]) << 24;
    };
    switch (code) {
    case cmd::kFlist: {
        // DATA: the first entry's index (none: 0). Reply: the file count, the free bytes (4), then from that index
        // as many entries as fit, 17 bytes each as the NanoSD gives them: 8.3 name padded to 12, type 1, size (4)
        constexpr std::size_t kEntry = 17;
        constexpr std::size_t kPerReply = (kMaxData - 5) / kEntry;
        if (data.size() > 1) {
            status = status::kErrParam;
            return;
        }
        const std::size_t first = data.empty() ? 0 : data[0];
        const std::vector<Files::Entry> list = files_->list();
        reply.push_back(static_cast<std::uint8_t>(std::min<std::size_t>(list.size(), 255)));
        put_le(reply, files_->free_bytes(), 4);
        for (std::size_t i = first; i < list.size() && i < first + kPerReply && i < 255; ++i) {
            std::string name = list[i].name;
            name.resize(12, ' ');
            reply.insert(reply.end(), name.begin(), name.end());
            reply.push_back(1);
            put_le(reply, list[i].size, 4);
        }
        return;
    }
    case cmd::kFread: {
        // DATA: offset (4), the most bytes wanted (1; 0: as many as fit), the name. Reply: the size (4), the bytes
        if (data.size() < 6 || !valid_file_name(text(5, data.size() - 5))) {
            status = status::kErrParam;
            return;
        }
        const std::string name = upper_file_name(text(5, data.size() - 5));
        const std::int64_t size = files_->size(name);
        if (size < 0) {
            status = status::kErrNoFile;
            return;
        }
        std::size_t max = kMaxData - 4;
        if (data[4] != 0 && data[4] < max) {
            max = data[4];
        }
        std::vector<std::uint8_t> bytes;
        if (!files_->read(name, get_le32(0), max, bytes)) {
            status = status::kErrStore;
            return;
        }
        put_le(reply, static_cast<std::uint64_t>(size), 4);
        reply.insert(reply.end(), bytes.begin(), bytes.end());
        return;
    }
    case cmd::kFwrite: {
        // DATA: offset (4), the name's length (1), the name, the bytes
        if (data.size() < 6 || data.size() < 5u + data[4] || !valid_file_name(text(5, data[4]))) {
            status = status::kErrParam;
            return;
        }
        const std::size_t at = 5u + data[4];
        status = files_->write(upper_file_name(text(5, data[4])), get_le32(0), data.data() + at, data.size() - at);
        return;
    }
    case cmd::kFdel:
        // DATA: the name
        if (!valid_file_name(text(0, data.size()))) {
            status = status::kErrParam;
        } else if (!files_->remove(upper_file_name(text(0, data.size())))) {
            status = status::kErrNoFile;
        }
        return;
    default:
        status = status::kErrUnknown;
        return;
    }
}

void Modem::log_frame(const char* what, const std::vector<std::uint8_t>& frame, bool to_tvc) {
    if (!log_ || frame.size() < 4) {
        return;
    }
    const std::uint8_t ctrl = frame[2];
    const std::uint8_t code = ctrl & kCodeMask;
    char head[64];
    std::snprintf(head, sizeof head, "%s %s mode=%u bit=%d len=%u:", what,
                  to_tvc ? status_name(code) : command_name(code), static_cast<unsigned>(speed_),
                  (ctrl & kToggleBit) ? 1 : 0, static_cast<unsigned>(frame[1]));
    std::string text(head);
    const std::size_t shown = std::min<std::size_t>(frame.size() - 4, 32);
    for (std::size_t i = 0; i < shown; ++i) {
        char byte[4];
        std::snprintf(byte, sizeof byte, " %02X", frame[3 + i]);
        text += byte;
    }
    if (shown < frame.size() - 4) {
        text += " ...";
    }
    log_->line(text);
}

}  // namespace tvcnet
