// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests of the shared code: frames, line code, modem commands and the Hayes modem with a fake network.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "tvcnet/bench.hpp"
#include "tvcnet/codes.hpp"
#include "tvcnet/files.hpp"
#include "tvcnet/frame.hpp"
#include "tvcnet/hayes.hpp"
#include "tvcnet/line_code.hpp"
#include "tvcnet/modem.hpp"
#include "tvcnet/speed.hpp"
#include "tvcnet/tape.hpp"
#include "tvcnet/url.hpp"

using namespace tvcnet;

namespace {

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define CHECK(x) check((x), #x, __LINE__)

struct FakeOut final : LineOut {
    std::vector<std::uint32_t> sent;
    std::uint64_t start = 0;
    int sends = 0;
    void send(const std::vector<std::uint32_t>& halves, std::uint64_t start_us) override {
        sent = halves;
        start = start_us;
        ++sends;
    }
    bool sending() const override { return false; }
    int skew = 0;
    void set_skew(int us) override { skew = us; }
};

struct FakeNet : Network {
    enum class Kind { None, Http, Tcp };
    Kind kind = Kind::None;
    std::string body;
    std::size_t pos = 0;
    bool done = false;       // HTTP: the whole body is in; TCP: connected
    bool peer_closed = false;
    std::uint8_t error = 0;
    std::string url;
    std::string host;
    std::uint16_t port = 0;
    std::string sent;
    std::size_t room = SIZE_MAX;  // bytes the send queue still takes
    bool wifi_connected() const override { return true; }
    std::array<std::uint8_t, 4> ip() const override { return {192, 168, 0, 9}; }
    bool wifi_join(std::string_view, std::string_view) override { return true; }
    void start(Kind k) {
        kind = k;
        body.clear();
        pos = 0;
        done = false;
        peer_closed = false;
        error = 0;
        sent.clear();
        room = SIZE_MAX;
    }
    std::uint8_t http_get(std::string_view u) override {
        start(Kind::Http);
        url = std::string(u);
        return status::kOk;
    }
    std::uint8_t tcp_open(std::string_view h, std::uint16_t p) override {
        if (p == 0 && h != "bbs") {
            return status::kErrParam;  // the only bookmark is bbs
        }
        start(Kind::Tcp);
        host = std::string(h);
        port = p;
        return status::kOk;
    }
    std::uint8_t tcp_send(const std::uint8_t* data, std::size_t size) override {
        if (kind != Kind::Tcp) {
            return status::kNone;
        }
        if (size > room) {
            return status::kBusy;
        }
        room -= size;
        sent.append(reinterpret_cast<const char*>(data), size);
        return status::kOk;
    }
    std::uint8_t next(std::vector<std::uint8_t>& out, std::size_t max, std::uint16_t&) override {
        out.clear();
        if (kind == Kind::None) {
            return status::kNone;
        }
        if (error) {
            kind = Kind::None;
            return error;
        }
        if (!done) {
            return status::kBusy;
        }
        const std::size_t n = std::min(max, body.size() - pos);
        out.assign(body.begin() + static_cast<long>(pos), body.begin() + static_cast<long>(pos + n));
        pos += n;
        if (pos < body.size()) {
            return status::kData;
        }
        if (kind == Kind::Http || peer_closed) {
            kind = Kind::None;
            return status::kEnd;
        }
        return n ? status::kData : status::kBusy;
    }
    std::uint8_t job_state() const override {
        if (kind == Kind::None) {
            return status::kNone;
        }
        if (error) {
            return error;
        }
        if (!done) {
            return status::kBusy;
        }
        if (pos < body.size()) {
            return status::kData;
        }
        return kind == Kind::Http || peer_closed ? status::kEnd : status::kOk;
    }
    HttpInfo info;
    std::uint8_t info_status = status::kNone;
    std::uint8_t http_info(HttpInfo& o) const override {
        o = info;
        return info_status;
    }
    std::int64_t content_length() const override { return -1; }
    void close() override { kind = Kind::None; }
};

// A host with a TCP server: LISTEN starts a TCP job like OPEN
struct FakeListenNet final : FakeNet {
    std::uint8_t tcp_listen(std::uint16_t p) override {
        start(Kind::Tcp);
        host.clear();
        port = p;
        return status::kOk;
    }
};

std::vector<std::uint8_t> request(std::uint8_t ctrl, const std::string& data = {}) {
    std::vector<std::uint8_t> frame;
    build_frame(kSyncFromTvc, ctrl, reinterpret_cast<const std::uint8_t*>(data.data()), data.size(), frame);
    return frame;
}

// Sends a request, returns the reply frame decoded from the line (without SYNC)
std::vector<std::uint8_t> ask(Modem& modem, FakeOut& out, std::uint64_t& now, const std::vector<std::uint8_t>& req) {
    for (const std::uint8_t byte : req) {
        now += 4167;  // one 2400-baud character
        modem.on_byte(byte, now);
    }
    modem.poll(now);
    return decode_line(modem.config().line, out.sent, kSyncToTvc);
}

void test_line_code() {
    const LineCode code;
    const std::vector<std::uint8_t> bytes{kSyncToTvc, 0x03, 0x03, 0x41, 0x04, 0x42, 0xCD};
    std::vector<std::uint32_t> halves;
    encode_line(code, bytes.data(), bytes.size(), halves);
    CHECK(halves.size() == code.preamble + code.trailer + bytes.size() * 8);
    const auto back = decode_line(code, halves, kSyncToTvc);
    CHECK(back == std::vector<std::uint8_t>(bytes.begin() + 1, bytes.end()));
}

void test_frames() {
    FrameReceiver rx(kSyncFromTvc);
    const auto frame = request(0x82, "AB\x04");
    bool done = false;
    std::uint64_t t = 0;
    for (const std::uint8_t b : frame) {
        done = rx.feed(b, t += 100);
    }
    CHECK(done && rx.ctrl() == 0x82 && rx.data().size() == 3 && rx.data()[2] == 0x04);
    auto bad = frame;
    bad.back() ^= 1;
    done = false;
    for (const std::uint8_t b : bad) {
        done = rx.feed(b, t += 100);
    }
    CHECK(!done && rx.bad_frames() == 1);
    // A gap drops the half-received frame
    rx.feed(kSyncFromTvc, t += 100);
    rx.feed(0x01, t += 100);
    rx.feed(0x01, t += FrameReceiver::kGapUs + 1);
    CHECK(rx.bad_frames() == 2);
}

void test_modem() {
    FakeOut out;
    FakeNet net;
    Modem modem(out, &net);
    std::uint64_t now = 0;

    auto reply = ask(modem, out, now, request(cmd::kPing));
    CHECK(reply.size() == 4 && reply[0] == 1 && reply[1] == status::kOk && reply[2] == kProtocolVersion);
    CHECK(out.start == now + modem.config().turnaround_us);

    reply = ask(modem, out, now, request(kToggleBit | cmd::kEcho, std::string("hi\x6A\x04", 4)));
    CHECK(reply.size() == 7 && reply[1] == (kToggleBit | status::kOk) && reply[4] == 0x6A && reply[5] == 0x04);

    reply = ask(modem, out, now, request(cmd::kGet, "http://x/"));
    CHECK(reply[1] == status::kOk && net.url == "http://x/");
    reply = ask(modem, out, now, request(kToggleBit | cmd::kNext));
    CHECK(reply[1] == (kToggleBit | status::kBusy));

    net.done = true;
    net.body.assign(300, 'z');
    reply = ask(modem, out, now, request(cmd::kNext));
    CHECK(reply[0] == 255 && reply[1] == status::kData);
    // The same request again (a lost reply) gets the same chunk, the job does not move on
    reply = ask(modem, out, now, request(cmd::kNext));
    CHECK(reply[0] == 255 && reply[1] == status::kData && net.pos == 255 && modem.stats().repeats == 1);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kNext, std::string(1, '\x10')));
    CHECK(reply[0] == 16 && reply[1] == (kToggleBit | status::kData));
    reply = ask(modem, out, now, request(cmd::kNext));
    CHECK(reply[0] == 29 && reply[1] == status::kEnd);

    reply = ask(modem, out, now, request(kToggleBit | cmd::kStatus));
    CHECK(reply[0] == 10 && reply[2] == 1 && reply[3] == 192 && reply[6] == 9 && reply[8] == 0xFF);

    reply = ask(modem, out, now, request(0x7E));
    CHECK(reply[1] == status::kErrUnknown);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kWifi, "nocomma"));
    CHECK(reply[1] == (kToggleBit | status::kErrParam));

    Modem offline(out, nullptr);
    reply = ask(offline, out, now, request(cmd::kGet, "http://x/"));
    CHECK(reply[1] == status::kErrNoWifi);
}

void test_info() {
    FakeOut out;
    FakeNet net;
    Modem modem(out, &net);
    std::uint64_t now = 0;
    auto reply = ask(modem, out, now, request(cmd::kInfo));
    CHECK(reply[0] == 0 && reply[1] == status::kNone);
    net.info_status = status::kBusy;
    reply = ask(modem, out, now, request(kToggleBit | cmd::kInfo));
    CHECK(reply[0] == 0 && reply[1] == (kToggleBit | status::kBusy));
    net.info_status = status::kOk;
    net.info = {200, "Text/HTML; charset=UTF-8", "http://x/@a/"};
    reply = ask(modem, out, now, request(cmd::kInfo));
    CHECK(std::string(reply.begin() + 2, reply.end() - 1) == std::string("\xC8\0\x09", 3) + "text/htmlhttp://x/@a/");
    net.info = {404, "", "http://x/" + std::string(243, 'a')};  // exactly 255 bytes with the 3 before it
    reply = ask(modem, out, now, request(kToggleBit | cmd::kInfo));
    CHECK(reply[0] == 255 && reply[2] == 0x94 && reply[3] == 1 && reply[4] == 0);
    net.info.url += 'a';
    reply = ask(modem, out, now, request(cmd::kInfo));
    CHECK(reply[0] == 3);
    Modem offline(out, nullptr);
    CHECK(ask(offline, out, now, request(cmd::kInfo))[1] == status::kNone);
}

void test_url() {
    const char* base = "http://t8wn.com/a/b?q=/x";
    CHECK(resolve_url(base, "/@dey/") == "http://t8wn.com/@dey/");
    CHECK(resolve_url(base, "c.8tml") == "http://t8wn.com/a/c.8tml");
    CHECK(resolve_url(base, "../c/./d#top") == "http://t8wn.com/c/d");
    CHECK(resolve_url(base, "../../../c/..") == "http://t8wn.com/");
    CHECK(resolve_url(base, "?n=1") == "http://t8wn.com/a/b?n=1");
    CHECK(resolve_url(base, "") == base);
    CHECK(resolve_url(base, "//x.hu/y") == "http://x.hu/y");
    CHECK(resolve_url(base, "https://x.hu") == "https://x.hu/");
    CHECK(resolve_url(base, "https://x.hu/a/../b?c=../d") == "https://x.hu/b?c=../d");
    CHECK(resolve_url("http://t8wn.com", "x") == "http://t8wn.com/x");
    CHECK(resolve_url("http://t8wn.com?a/b", "x") == "http://t8wn.com/x");
    CHECK(resolve_url(base, "ftp://x/").empty() && resolve_url(base, "mailto:a@b").empty() && resolve_url(base, "http:///x").empty());
    CHECK(is_redirect(301) && is_redirect(308) && !is_redirect(300) && !is_redirect(304) && !is_redirect(200));
}

// One TERM exchange; returns what the TVC gets as text
std::string term(Hayes& hayes, std::uint64_t now, const std::string& in, std::uint8_t* status = nullptr) {
    std::vector<std::uint8_t> out;
    const std::uint8_t st = hayes.exchange(reinterpret_cast<const std::uint8_t*>(in.data()), in.size(), now, out, kMaxData);
    if (status) {
        *status = st;
    }
    return std::string(out.begin(), out.end());
}

constexpr std::uint64_t kSecond = 1000000;

void test_host_port() {
    std::string_view host;
    std::uint16_t port = 0;
    CHECK(parse_host_port("bbs.example.org:6502", host, port) && host == "bbs.example.org" && port == 6502);
    CHECK(parse_host_port("bbs", host, port) && host == "bbs" && port == 0);
    CHECK(!parse_host_port("", host, port));
    CHECK(!parse_host_port(":23", host, port));
    CHECK(!parse_host_port("h:0", host, port));
    CHECK(!parse_host_port("h:65536", host, port));
    CHECK(!parse_host_port("h:2x", host, port));
}

void test_hayes_commands() {
    FakeNet net;
    Hayes hayes(&net);
    std::uint8_t st = 0xFF;
    CHECK(term(hayes, 0, "AT\r", &st) == "AT\r\r\nOK\r\n" && st == status::kOk);
    CHECK(term(hayes, 0, "at e0\r") == "at e0\r\r\nOK\r\n");
    CHECK(term(hayes, 0, "AT\r") == "\r\nOK\r\n");
    CHECK(term(hayes, 0, "ATV0\r") == "0\r");
    CHECK(term(hayes, 0, "ATX\r") == "4\r");
    CHECK(term(hayes, 0, "ATV1Q1\r").empty());
    CHECK(term(hayes, 0, "ATQ0\r") == "\r\nOK\r\n");
    CHECK(term(hayes, 0, "hello\r").empty());
    CHECK(term(hayes, 0, "ATI\r") == "\r\nTVCNET PROTOCOL 5\r\n\r\nWIFI CONNECTED 192.168.0.9\r\n\r\nOK\r\n");
    CHECK(term(hayes, 0, "ATI2\r") == "\r\n192.168.0.9\r\n\r\nOK\r\n");
    CHECK(term(hayes, 0, "ATE1\r") == "\r\nOK\r\n");
    // Backspace takes a character back, A/ repeats the last line
    CHECK(term(hayes, 0, "ATX\bI4\r") == "ATX\bI4\r\r\n5\r\n\r\nOK\r\n");
    CHECK(term(hayes, 0, "A/") == "A/\r\r\n5\r\n\r\nOK\r\n");
    CHECK(term(hayes, 0, "ATW\"home,secret\"\r") == "ATW\"home,secret\"\r\r\nOK\r\n");
    CHECK(term(hayes, 0, "ATWnocomma\r") == "ATWnocomma\r\r\nERROR\r\n");
    CHECK(term(hayes, 0, "ATDnoport\r") == "ATDnoport\r\r\nNO CARRIER\r\n");
    CHECK(term(hayes, 0, "ATD:23\r") == "ATD:23\r\r\nERROR\r\n");
    CHECK(term(hayes, 0, "ATZ\r") == "ATZ\r\r\nOK\r\n");
    // A line arriving in pieces
    CHECK(term(hayes, 0, "A") == "A" && term(hayes, 0, "T\r") == "T\r\r\nOK\r\n");
}

void test_hayes_bookmark() {
    FakeNet net;
    Hayes hayes(&net);
    std::uint8_t st = 0;
    term(hayes, 0, "ATE0\r");
    CHECK(term(hayes, kSecond, "ATDbbs\r", &st).empty() && st == status::kBusy && net.host == "bbs" && net.port == 0);
}

void test_hayes_online() {
    FakeNet net;
    Hayes hayes(&net);
    std::uint8_t st = 0;
    term(hayes, 0, "ATE0\r");
    std::uint64_t t = kSecond;
    CHECK(term(hayes, t, "ATDT\"bbs.example.org:6502\"\r", &st).empty() && st == status::kBusy);
    CHECK(net.kind == FakeNet::Kind::Tcp && net.host == "bbs.example.org" && net.port == 6502);
    CHECK(term(hayes, t += 100000, "", &st).empty() && st == status::kBusy);
    net.done = true;
    CHECK(term(hayes, t += 100000, "", &st) == "\r\nCONNECT\r\n" && st == status::kData);
    CHECK(term(hayes, t += 100000, "hello", &st).empty() && st == status::kData && net.sent == "hello");
    net.body = "world";
    CHECK(term(hayes, t += 100000, "") == "world");
    // +++ right after data is data
    CHECK(term(hayes, t += 100000, "a+++").empty() && net.sent == "helloa+++");
    // +++ between two silent seconds is the escape; the connection stays open
    t += 2 * kSecond;
    CHECK(term(hayes, t, "+").empty() && term(hayes, t += 100000, "++").empty() && net.sent == "helloa+++");
    CHECK(term(hayes, t += 500000, "", &st).empty() && st == status::kData);
    CHECK(term(hayes, t += 600000, "", &st) == "\r\nOK\r\n" && st == status::kOk);
    CHECK(net.kind == FakeNet::Kind::Tcp);
    CHECK(term(hayes, t, "ATO\r", &st) == "\r\nCONNECT\r\n" && st == status::kData);
    // Two pluses and then silence are sent as data
    t += 2 * kSecond;
    term(hayes, t, "++");
    CHECK(term(hayes, t += 1100000, "x").empty() && net.sent == "helloa+++++x");
    // The peer closes: its last bytes, then NO CARRIER
    net.body += "bye";
    net.peer_closed = true;
    CHECK(term(hayes, t += 100000, "", &st) == "bye\r\nNO CARRIER\r\n" && st == status::kOk);
    CHECK(term(hayes, t, "ATO\r") == "\r\nNO CARRIER\r\n");

    // Escape and hang up
    term(hayes, t += kSecond, "ATD\"h:23\"\r");
    net.done = true;
    CHECK(term(hayes, t += 100000, "") == "\r\nCONNECT\r\n");
    t += 2 * kSecond;
    term(hayes, t, "+++");
    CHECK(term(hayes, t += 1100000, "ATH\r") == "\r\nOK\r\n\r\nOK\r\n" && net.kind == FakeNet::Kind::None);

    // A refused connection, a dial that times out, a key that aborts the dial
    term(hayes, t, "ATD\"h:23\"\r");
    net.error = status::kErrConnect;
    CHECK(term(hayes, t += 100000, "", &st) == "\r\nNO CARRIER\r\n" && st == status::kOk);
    term(hayes, t, "ATD\"h:23\"\r");
    CHECK(term(hayes, t += Hayes::kDialUs, "") == "\r\nNO CARRIER\r\n" && net.kind == FakeNet::Kind::None);
    term(hayes, t, "ATD\"h:23\"\r");
    CHECK(term(hayes, t += 100000, "x") == "\r\nNO CARRIER\r\n" && net.kind == FakeNet::Kind::None);
}

void test_hayes_full_queue() {
    FakeNet net;
    Hayes hayes(&net);
    std::uint8_t st = 0;
    term(hayes, 0, "ATE0\r");
    std::uint64_t t = kSecond;
    term(hayes, t, "ATD\"h:23\"\r");
    net.done = true;
    CHECK(term(hayes, t += 100000, "") == "\r\nCONNECT\r\n");
    // Bytes a full queue refuses wait and go out in order
    net.room = 3;
    CHECK(term(hayes, t += 100000, "hello", &st).empty() && st == status::kData && net.sent.empty());
    net.room = 0;
    CHECK(term(hayes, t += 100000, "!").empty() && net.sent.empty());
    net.room = SIZE_MAX;
    CHECK(term(hayes, t += 100000, "").empty() && net.sent == "hello!");
    // They go out in pieces of at most 255 bytes
    net.sent.clear();
    net.room = 0;
    term(hayes, t += 100000, std::string(200, 'a'));
    term(hayes, t += 100000, std::string(100, 'b'));
    net.room = 255;
    term(hayes, t += 100000, "");
    CHECK(net.sent == std::string(200, 'a') + std::string(55, 'b'));
    net.room = SIZE_MAX;
    term(hayes, t += 100000, "");
    CHECK(net.sent == std::string(200, 'a') + std::string(100, 'b'));
    // More than 4096 waiting bytes hang up
    net.sent.clear();
    net.room = 0;
    for (int i = 0; i < 16; ++i) {
        CHECK(term(hayes, t += 100000, std::string(255, 'x'), &st).empty() && st == status::kData);
    }
    CHECK(term(hayes, t += 100000, std::string(255, 'x'), &st) == "\r\nNO CARRIER\r\n" && st == status::kOk);
    CHECK(net.kind == FakeNet::Kind::None);
    // Nothing is left over for the next connection
    term(hayes, t += kSecond, "ATD\"h:23\"\r");
    net.done = true;
    CHECK(term(hayes, t += 100000, "") == "\r\nCONNECT\r\n" && net.sent.empty());
    CHECK(term(hayes, t += 100000, "ok").empty() && net.sent == "ok");
}

void test_hayes_fetch() {
    FakeNet net;
    Hayes hayes(&net);
    std::uint8_t st = 0;
    term(hayes, 0, "ATE0\r");
    CHECK(term(hayes, 0, "AT&G\"https://example.org/a.txt\"\r", &st).empty() && st == status::kData);
    CHECK(net.url == "https://example.org/a.txt");
    CHECK(term(hayes, 1, "", &st).empty() && st == status::kData);
    net.done = true;
    net.body.assign(300, 'z');
    CHECK(term(hayes, 2, "").size() == 255);
    CHECK(term(hayes, 3, "", &st) == std::string(45, 'z') + "\r\nOK\r\n" && st == status::kOk);
    term(hayes, 4, "AT&Ghttp://example.org/missing\r");
    net.error = status::kErrHttp;
    CHECK(term(hayes, 5, "") == "\r\nERROR\r\n" && net.url == "http://example.org/missing");
    CHECK(term(hayes, 6, "AT&G\r") == "\r\nERROR\r\n");
}

void test_modem_tcp() {
    FakeOut out;
    FakeNet net;
    Modem modem(out, &net);
    std::uint64_t now = 0;
    auto reply = ask(modem, out, now, request(cmd::kOpen, "nocolon"));
    CHECK(reply[1] == status::kErrParam);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kOpen, "127.0.0.1:7000"));
    CHECK(reply[1] == (kToggleBit | status::kOk) && net.host == "127.0.0.1" && net.port == 7000);
    reply = ask(modem, out, now, request(cmd::kSend, "abc"));
    CHECK(reply[1] == status::kOk && net.sent == "abc");
    // A repeated SEND is not sent twice
    reply = ask(modem, out, now, request(cmd::kSend, "abc"));
    CHECK(reply[1] == status::kOk && net.sent == "abc");
    reply = ask(modem, out, now, request(kToggleBit | cmd::kStatus));
    CHECK(reply[1] == (kToggleBit | status::kOk) && reply[7] == status::kBusy);
    net.done = true;
    net.body = "xyz";
    reply = ask(modem, out, now, request(cmd::kNext));
    CHECK(reply[0] == 3 && reply[1] == status::kData && reply[2] == 'x');
    reply = ask(modem, out, now, request(kToggleBit | cmd::kNext));
    CHECK(reply[0] == 0 && reply[1] == (kToggleBit | status::kBusy));
    reply = ask(modem, out, now, request(cmd::kTerm, "AT\r"));
    CHECK(reply[1] == status::kOk && std::string(reply.begin() + 2, reply.end() - 1) == "AT\r\r\nOK\r\n");
    reply = ask(modem, out, now, request(kToggleBit | cmd::kClose));
    CHECK(net.kind == FakeNet::Kind::None);
    reply = ask(modem, out, now, request(cmd::kSend, "late"));
    CHECK(reply[1] == status::kNone);
}

void test_modem_listen() {
    FakeOut out;
    FakeListenNet net;
    Modem modem(out, &net);
    std::uint64_t now = 0;
    auto reply = ask(modem, out, now, request(cmd::kListen));
    CHECK(reply[1] == status::kOk && net.kind == FakeNet::Kind::Tcp && net.port == kDefaultListenPort);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kListen, std::string("\x39\x05", 2)));
    CHECK(reply[1] == (kToggleBit | status::kOk) && net.port == 1337);
    reply = ask(modem, out, now, request(cmd::kListen, std::string("\0\0", 2)));
    CHECK(reply[1] == status::kOk && net.port == kDefaultListenPort);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kListen, "x"));
    CHECK(reply[1] == (kToggleBit | status::kErrParam));
    // Waiting for the client
    reply = ask(modem, out, now, request(cmd::kNext));
    CHECK(reply[1] == status::kBusy);
    net.done = true;
    net.body = "hi";
    reply = ask(modem, out, now, request(kToggleBit | cmd::kNext));
    CHECK(reply[0] == 2 && reply[1] == (kToggleBit | status::kData));
    reply = ask(modem, out, now, request(cmd::kSend, "ok"));
    CHECK(reply[1] == status::kOk && net.sent == "ok");
    // A host without a TCP server
    FakeNet plain;
    Modem old(out, &plain);
    reply = ask(old, out, now, request(cmd::kListen));
    CHECK(reply[1] == status::kErrUnknown);
}

// The file store in memory, with room for `room` bytes
struct MemFiles final : Files {
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;  // kept sorted by name
    std::size_t room = 1000;
    bool mounted = true;
    bool available() const override { return mounted; }
    std::vector<Entry> list() override {
        std::vector<Entry> out;
        for (const auto& f : files) {
            out.push_back({f.first, static_cast<std::uint32_t>(f.second.size())});
        }
        return out;
    }
    std::vector<std::uint8_t>* find(std::string_view name) {
        for (auto& f : files) {
            if (f.first == name) {
                return &f.second;
            }
        }
        return nullptr;
    }
    std::int64_t size(std::string_view name) override {
        const auto* f = find(name);
        return f ? static_cast<std::int64_t>(f->size()) : -1;
    }
    bool read(std::string_view name, std::uint32_t offset, std::size_t max, std::vector<std::uint8_t>& out) override {
        const auto* f = find(name);
        if (!f) {
            return false;
        }
        out.clear();
        if (offset < f->size()) {
            out.assign(f->begin() + offset, f->begin() + static_cast<long>(std::min(f->size(), offset + max)));
        }
        return true;
    }
    std::uint8_t write(std::string_view name, std::uint32_t offset, const std::uint8_t* data, std::size_t size) override {
        auto* f = find(name);
        if (offset > 0 && !f) {
            return status::kErrNoFile;
        }
        if (f && offset > 0 && offset != f->size()) {
            return status::kErrParam;
        }
        if (used() - (f && offset == 0 ? f->size() : 0) + size > room) {
            return status::kErrFull;
        }
        if (!f) {
            files.emplace_back(std::string(name), std::vector<std::uint8_t>{});
            std::sort(files.begin(), files.end());
            f = find(name);
        }
        if (offset == 0) {
            f->clear();
        }
        f->insert(f->end(), data, data + size);
        return status::kOk;
    }
    bool remove(std::string_view name) override {
        for (auto it = files.begin(); it != files.end(); ++it) {
            if (it->first == name) {
                files.erase(it);
                return true;
            }
        }
        return false;
    }
    std::size_t used() const {
        std::size_t n = 0;
        for (const auto& f : files) {
            n += f.second.size();
        }
        return n;
    }
    std::uint32_t total_bytes() const override { return static_cast<std::uint32_t>(room); }
    std::uint32_t free_bytes() const override { return static_cast<std::uint32_t>(room - used()); }
};

std::string le32(std::uint32_t v) {
    return std::string{static_cast<char>(v), static_cast<char>(v >> 8), static_cast<char>(v >> 16),
                       static_cast<char>(v >> 24)};
}

std::string text_of(const std::vector<std::uint8_t>& reply);

void test_files() {
    CHECK(valid_file_name("GAME.CAS") && valid_file_name("a") && valid_file_name("12345678.ABC"));
    CHECK(!valid_file_name("") && !valid_file_name("123456789") && !valid_file_name("A.ABCD"));
    CHECK(!valid_file_name("A.") && !valid_file_name(".CAS") && !valid_file_name("A B") && !valid_file_name("A.B.C"));
    CHECK(!valid_file_name("A/B") && !valid_file_name("A*") && upper_file_name("game.cas") == "GAME.CAS");

    FakeOut out;
    FakeNet net;
    Modem modem(out, &net);
    std::uint64_t now = 0;
    // No store
    auto reply = ask(modem, out, now, request(cmd::kFlist));
    CHECK(reply[1] == status::kErrStore);
    MemFiles files;
    modem.set_files(&files);
    files.mounted = false;
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFlist));
    CHECK(reply[1] == (kToggleBit | status::kErrStore));
    files.mounted = true;
    // An empty store
    reply = ask(modem, out, now, request(cmd::kFlist));
    CHECK(reply[0] == 5 && reply[1] == status::kOk && reply[2] == 0 && reply[3] == 0xE8 && reply[4] == 3);
    // Write in two parts, lower case name
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFwrite, le32(0) + "\x08game.cas" + "hello "));
    CHECK(reply[1] == (kToggleBit | status::kOk) && files.size("GAME.CAS") == 6);
    reply = ask(modem, out, now, request(cmd::kFwrite, le32(6) + "\x08GAME.CAS" + "world"));
    CHECK(reply[1] == status::kOk && files.size("GAME.CAS") == 11);
    // A wrong offset, a missing file, a bad name, too big
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFwrite, le32(3) + "\x08GAME.CAS" + "x"));
    CHECK(reply[1] == (kToggleBit | status::kErrParam));
    reply = ask(modem, out, now, request(cmd::kFwrite, le32(3) + "\x05X.BIN" + "x"));
    CHECK(reply[1] == status::kErrNoFile);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFwrite, le32(0) + "\x09" "BAD NAME." + "x"));
    CHECK(reply[1] == (kToggleBit | status::kErrParam));
    reply = ask(modem, out, now, request(cmd::kFwrite, le32(0) + "\x05" "B.BIN" + std::string(200, 'b')));
    CHECK(reply[1] == status::kOk);
    files.room = 300;
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFwrite, le32(200) + "\x05" "B.BIN" + std::string(100, 'b')));
    CHECK(reply[1] == (kToggleBit | status::kErrFull));
    files.room = 1000;
    // Read: whole, from an offset with a limit, past the end, missing
    reply = ask(modem, out, now, request(cmd::kFread, le32(0) + '\0' + "Game.Cas"));
    CHECK(reply[1] == status::kOk && reply[0] == 15 && text_of(reply).substr(4) == "hello world" && reply[2] == 11);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFread, le32(6) + '\x03' + "GAME.CAS"));
    CHECK(reply[0] == 7 && text_of(reply).substr(4) == "wor");
    reply = ask(modem, out, now, request(cmd::kFread, le32(20) + '\0' + "GAME.CAS"));
    CHECK(reply[1] == status::kOk && reply[0] == 4);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFread, le32(0) + '\0' + "NONE.CAS"));
    CHECK(reply[1] == (kToggleBit | status::kErrNoFile));
    reply = ask(modem, out, now, request(cmd::kFread, le32(0) + '\0'));
    CHECK(reply[1] == status::kErrParam);
    // A long read stops at 251 bytes
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFwrite, le32(0) + "\x05L.BIN" + std::string(238, 'l')));
    CHECK(reply[1] == (kToggleBit | status::kOk));
    reply = ask(modem, out, now, request(cmd::kFwrite, le32(238) + "\x05L.BIN" + std::string(100, 'm')));
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFread, le32(0) + '\0' + "L.BIN"));
    CHECK(reply[0] == 255 && reply[2] == 82 && reply[3] == 1);
    // The list: names padded to 12, type 1, size; then from an index
    reply = ask(modem, out, now, request(cmd::kFlist));
    CHECK(reply[0] == 5 + 3 * 17 && reply[2] == 3 && text_of(reply).substr(5, 12) == "B.BIN       ");
    CHECK(text_of(reply).substr(22, 12) == "GAME.CAS    " && reply[2 + 5 + 17 + 12] == 1 && reply[2 + 5 + 17 + 13] == 11);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFlist, std::string(1, '\x02')));
    CHECK(reply[0] == 5 + 17 && text_of(reply).substr(5, 12) == "L.BIN       ");
    for (int i = 0; i < 20; ++i) {
        const std::string name = "F" + std::to_string(10 + i) + ".BIN";
        files.write(name, 0, reinterpret_cast<const std::uint8_t*>("x"), 1);
    }
    reply = ask(modem, out, now, request(cmd::kFlist));
    CHECK(reply[0] == 5 + 14 * 17 && reply[2] == 23);
    // Delete
    reply = ask(modem, out, now, request(kToggleBit | cmd::kFdel, "game.cas"));
    CHECK(reply[1] == (kToggleBit | status::kOk) && files.size("GAME.CAS") < 0);
    reply = ask(modem, out, now, request(cmd::kFdel, "GAME.CAS"));
    CHECK(reply[1] == status::kErrNoFile);
}

std::string text_of(const std::vector<std::uint8_t>& reply) {
    return reply.size() > 3 ? std::string(reply.begin() + 2, reply.end() - 1) : std::string();
}

// The TVC's side of WAVE: skip 16 edges, sample `count` times every `sample_ns`, run lengths as bench.asm makes them
bench::Capture sample_wave(const std::vector<std::uint32_t>& halves, double sample_ns, std::size_t count) {
    std::vector<double> edges{0};
    for (const std::uint32_t half : halves) {
        edges.push_back(edges.back() + half * 1000.0);
    }
    const auto level = [&](double ns) {
        const auto passed = std::upper_bound(edges.begin(), edges.end(), ns) - edges.begin();
        return (passed & 1) != 0;
    };
    bench::Capture capture;
    const double start = edges[16] + 3000;
    bool current = level(start);
    capture.first_high = current;
    unsigned run = 0;
    for (std::size_t k = 0; k < count; ++k) {
        const bool now = level(start + k * sample_ns);
        if (now != current) {
            capture.runs.push_back(static_cast<std::uint8_t>(run));
            current = now;
            run = 1;
        } else if (run < 255) {
            ++run;
        }
    }
    return capture;
}

void test_bench() {
    // Motor line edges every 3120 T at 3.125 MHz, the high levels 0.2 us longer
    std::vector<bench::Edge> edges;
    std::uint64_t ns = 5000000;
    for (int i = 0; i < 101; ++i) {
        const bool high = (i & 1) == 0;
        edges.push_back({ns, high});
        ns += high ? 998600 : 998200;
    }
    const bench::CalibResult cal = bench::calib(edges, 3120);
    CHECK(cal.edges == 101 && cal.mean_ns > 998399 && cal.mean_ns < 998401);
    CHECK(cal.high_ns > 998599 && cal.high_ns < 998601 && cal.min_ns > 998199 && cal.max_ns < 998601);
    CHECK(cal.tcycle_ns > 319.99 && cal.tcycle_ns < 320.01);
    CHECK(bench::calib_report(cal, 3120).find("Orajel: 3.1250 MHz") != std::string::npos);

    FakeOut out;
    Modem modem(out, nullptr);
    std::uint64_t now = 0;
    for (const std::uint8_t byte : request(cmd::kCalib, std::string("\x65\x00\x30\x0C", 4))) {
        modem.on_byte(byte, now += 4167);
    }
    modem.on_motor_edge(now * 1000, false);  // the reply is not out yet: not counted
    modem.poll(now);
    auto reply = decode_line(modem.config().line, out.sent, kSyncToTvc);
    CHECK(reply[1] == status::kOk && modem.capturing());
    modem.poll(now += 1000);
    for (const bench::Edge& edge : edges) {
        modem.on_motor_edge(now * 1000 + edge.ns, edge.high);
    }
    CHECK(!modem.capturing());
    for (const std::uint8_t byte : request(kToggleBit | cmd::kReport)) {  // ignored while capturing, read now
        modem.on_byte(byte, now += 4167);
    }
    modem.poll(now);
    reply = decode_line(modem.config().line, out.sent, kSyncToTvc);
    CHECK(text_of(reply).find("El: 101") == 0 && text_of(reply).find("3.1250 MHz") != std::string::npos);

    // No edges: the capture gives up
    reply = ask(modem, out, now, request(cmd::kCalib, std::string("\x10\x00\x00\x00", 4)));
    modem.poll(now += 1000);
    modem.poll(now += 3000001);
    CHECK(!modem.capturing());
    reply = ask(modem, out, now, request(kToggleBit | cmd::kReport));
    CHECK(text_of(reply).find("Csak 0 el") == 0);
    reply = ask(modem, out, now, request(cmd::kCalib, std::string("\x01\x00\x00\x00", 4)));
    CHECK(reply[1] == status::kErrParam && !modem.capturing());

    // WAVE: the reply, then the wave
    reply = ask(modem, out, now, request(kToggleBit | cmd::kWave, std::string("\x64\x00\x01\x00", 4)));
    CHECK(reply[1] == (kToggleBit | status::kOk) && out.sends == 6);
    modem.poll(now += 100);
    CHECK(out.sends == 7 && out.start == now + 10000 && out.sent.size() > 200);
    CHECK(out.sent[0] == 100 && out.sent[1] == 100 && out.sent[2] == 200 && out.sent[3] == 200 && out.sent[4] == 100);
    const std::vector<std::uint32_t> wave = out.sent;

    // The TVC samples at 5.2 us (not the expected 5.12), sends the runs in two parts
    const bench::Capture capture = sample_wave(wave, 5200, 4096);
    CHECK(capture.runs.size() > 100);
    std::string part1(reinterpret_cast<const char*>(capture.runs.data()), 60);
    std::string part2(reinterpret_cast<const char*>(capture.runs.data()) + 60, capture.runs.size() - 60);
    const char level = capture.first_high ? 0x20 : 0;
    reply = ask(modem, out, now, request(cmd::kRuns, std::string("\x00\x00", 2) + level + part1));
    CHECK(reply[1] == status::kOk);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kRuns, std::string("\x3C\x00", 2) + level + part2));
    CHECK(reply[1] == (kToggleBit | status::kOk));
    const bench::WaveResult result = bench::wave(100, bench::kPatternMixed, {capture}, 5120);
    CHECK(result.errors == 0 && result.order == 0 && result.self_calibrated);
    CHECK(result.sample_ns > 5190 && result.sample_ns < 5210);
    CHECK(result.shorts.min_us > 94 && result.shorts.max_us < 106 && result.longs.min_us > 194);
    CHECK(result.shorts.high_n > 10 && result.shorts.low_n > 10);
    reply = ask(modem, out, now, request(cmd::kReport));
    const std::string line = text_of(reply);
    CHECK(line.rfind("100 ", 0) == 0 && line.size() < 32 && line.substr(line.size() - 4) == " 0\r\n");
    reply = ask(modem, out, now, request(kToggleBit | cmd::kReport, std::string(1, '\x01')));
    CHECK(text_of(reply).find("T=100us minta 5.2") == 0);

    // A lost edge shows as an error
    bench::Capture broken = capture;
    broken.runs[10] = static_cast<std::uint8_t>(broken.runs[10] + broken.runs[11] + broken.runs[12]);
    broken.runs.erase(broken.runs.begin() + 11, broken.runs.begin() + 13);
    const bench::WaveResult bad = bench::wave(100, bench::kPatternMixed, {broken}, 5200);
    CHECK(bad.errors + bad.order > 0);
}

}  // namespace

void test_speed() {
    // A5h after a quiet line at the TVC's three bit times; the first low pulse is the start bit
    for (std::uint8_t mode = 0; mode < kSpeedCount; ++mode) {
        const double bit_us = mode == 0 ? 1309 / 3.125 : (mode == 1 ? 333 : 173) / 3.125;
        SpeedDetector detector;
        std::uint64_t t = 100000;
        CHECK(detector.edge(t, false) == -1);
        CHECK(detector.edge(t + static_cast<std::uint64_t>(bit_us), true) == mode);
        CHECK(detector.edge(t + static_cast<std::uint64_t>(2 * bit_us), false) == -1);
        CHECK(detector.edge(t + static_cast<std::uint64_t>(3 * bit_us), true) == -1);  // not after a quiet line
        CHECK(!detector.idle(t + 4000) && detector.idle(t + 3 * bit_us + kRequestIdleUs));
    }
    CHECK(speed_from_pulse_us(55) == 2 && speed_from_pulse_us(101) == 1 && speed_from_pulse_us(413) == 0);

    FakeOut out;
    Modem modem(out, nullptr);
    std::uint64_t now = 0;
    for (std::uint8_t mode = 0; mode < kSpeedCount; ++mode) {
        modem.set_speed(mode);
        const auto reply = ask(modem, out, now, request(mode & 1 ? kToggleBit | cmd::kPing : cmd::kPing));
        CHECK(reply.size() == 4 && reply[2] == kProtocolVersion);
        CHECK(out.sent.front() == kSpeedModes[mode].t_us);
        std::uint32_t preamble = 0;
        for (std::size_t i = 0; i < kSpeedModes[mode].preamble; ++i) {
            preamble += out.sent[i];
        }
        CHECK(preamble == (mode == 0 ? 8000 : 16000));
    }
    auto reply = ask(modem, out, now, request(cmd::kSkew, "\x84"));
    CHECK(reply[1] == status::kOk && out.skew == 4);
    reply = ask(modem, out, now, request(kToggleBit | cmd::kSkew, "\x7C"));
    CHECK(reply[1] == (kToggleBit | status::kOk) && out.skew == -4);
    reply = ask(modem, out, now, request(cmd::kSkew, "\x50"));
    CHECK(reply[1] == status::kErrParam && out.skew == -4);
    modem.reset();
    CHECK(out.skew == 0);

    // A retry's first A5h read whole at the fast speed must not swallow the next request
    now += 1000000;
    modem.on_byte(kSyncFromTvc, now);
    modem.on_byte(kSyncFromTvc, now + 100);
    const std::uint32_t bad = modem.stats().bad_frames;
    modem.on_request_start(now + 20000);
    CHECK(modem.stats().bad_frames == bad + 1);
    now += 20000;
    reply = ask(modem, out, now, request(kToggleBit | cmd::kPing));
    CHECK(reply.size() == 4 && reply[2] == kProtocolVersion);
    modem.on_byte(kSyncFromTvc, now + 10);
    modem.on_request_start(now + 5);
    CHECK(modem.stats().bad_frames == bad + 1);
}

void test_tape() {
    // A program CAS: 128-byte header, program header (type 01h, length 300, autorun FFh), 300 bytes
    std::vector<std::uint8_t> cas(0x80, 0);
    cas[0] = 0x11;
    std::vector<std::uint8_t> head(16, 0);
    head[1] = 0x01;
    head[2] = 300 & 0xFF;
    head[3] = 300 >> 8;
    head[4] = 0xFF;
    cas.insert(cas.end(), head.begin(), head.end());
    for (int i = 0; i < 300; ++i) {
        cas.push_back(static_cast<std::uint8_t>(i));
    }
    cas.push_back(0xEE);  // past the program header's length: dropped
    tape::Program p;
    CHECK(tape::from_cas(cas.data(), cas.size(), "auto", p));
    CHECK(p.name == "AUTO");
    CHECK(!p.buffered);
    CHECK(p.autorun());
    CHECK(p.data.size() == 300);
    CHECK(!tape::from_cas(cas.data(), 0x80, "x", p));

    tape::from_cas(cas.data(), cas.size(), "auto", p);
    const auto b = tape::blocks(p);
    CHECK(b.size() == 2);
    // Header block: 00 6A FF 11 00 01, sector 0 with the name and the program header, not last
    const std::vector<std::uint8_t> start = {0x00, 0x6A, 0xFF, 0x11, 0x00, 0x01, 0x00, 21, 4, 'A', 'U', 'T', 'O'};
    CHECK(b[0].size() == 6 + 2 + 21 + 1 + 2);
    CHECK(std::equal(start.begin(), start.end(), b[0].begin()));
    CHECK(b[0][6 + 2 + 21] == 0x00);
    // Data block: two sectors (256 + 44), the second one last; each sector's CRC covers it
    CHECK(b[1].size() == 6 + (2 + 256 + 1 + 2) + (2 + 44 + 1 + 2));
    CHECK(b[1][5] == 2 && b[1][6] == 1 && b[1][7] == 0 && b[1][6 + 261] == 2 && b[1][6 + 262] == 44);
    CHECK(b[1][6 + 261 - 3] == 0x00 && b[1][b[1].size() - 3] == 0xFF);
    const std::uint16_t first = tape::crc(0, b[1].data() + 1, 6 + 259 - 1);
    CHECK(b[1][6 + 259] == (first & 0xFF) && b[1][6 + 260] == (first >> 8));
    const std::uint16_t second = tape::crc(0, b[1].data() + 6 + 261, 2 + 44 + 1);
    CHECK(b[1][b[1].size() - 2] == (second & 0xFF) && b[1][b[1].size() - 1] == (second >> 8));

    // Periods: leader, sync, 8 per byte LSB first, trailer; both halves equal
    const auto h = tape::halves(b[0], 100);
    CHECK(h.size() == 2 * (100 + 1 + b[0].size() * 8 + tape::kTrailer));
    CHECK(h[0] == tape::kLeaderHalf && h[1] == tape::kLeaderHalf && h[200] == tape::kSyncHalf);
    CHECK(h[202] == tape::kZeroHalf);       // 00h
    CHECK(h[202 + 16] == tape::kZeroHalf);  // 6Ah bit 0
    CHECK(h[202 + 18] == tape::kOneHalf);   // 6Ah bit 1
}

int main() {
    test_tape();
    test_line_code();
    test_frames();
    test_modem();
    test_info();
    test_url();
    test_host_port();
    test_hayes_commands();
    test_hayes_online();
    test_hayes_bookmark();
    test_hayes_full_queue();
    test_hayes_fetch();
    test_modem_tcp();
    test_modem_listen();
    test_files();
    test_bench();
    test_speed();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("all checks passed");
    return EXIT_SUCCESS;
}
