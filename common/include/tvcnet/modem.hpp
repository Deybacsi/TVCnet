// SPDX-License-Identifier: GPL-3.0-or-later
// TVCnet's logic above the physical layer: frames from the TVC, the alternating bit, the commands (TERM through
// the Hayes modem), the replies as line-coded half-periods (PROTOKOLL.md). Event driven: the host feeds bytes and polls with its clock.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tvcnet/bench.hpp"
#include "tvcnet/codes.hpp"
#include "tvcnet/files.hpp"
#include "tvcnet/frame.hpp"
#include "tvcnet/hal.hpp"
#include "tvcnet/hayes.hpp"
#include "tvcnet/line_code.hpp"
#include "tvcnet/speed.hpp"

namespace tvcnet {

struct ModemConfig {
    LineCode line;
    // From the end of a request's last byte to the reply's first edge: the TVC turns to listening meanwhile
    std::uint32_t turnaround_us = 2000;
};

struct ModemStats {
    std::uint32_t requests = 0;
    std::uint32_t repeats = 0;     // requests answered again from the stored reply
    std::uint32_t bad_frames = 0;  // dropped for a checksum or a gap
    std::uint32_t skipped = 0;     // bytes outside frames
};

class Modem {
public:
    // `net` may be null: every network command then answers status::kErrNoWifi.
    Modem(LineOut& out, Network* net, const ModemConfig& config = {}, Log* log = nullptr);

    // A byte from the TVC (the UART on the motor line) that ended at `now_us`.
    void on_byte(std::uint8_t byte, std::uint64_t now_us);
    // A request began at `start_us` (the motor line's first edge after a quiet spell): drops an older half frame.
    void on_request_start(std::uint64_t start_us);
    // Sends a reply whose time has come.
    void poll(std::uint64_t now_us);
    // A motor line edge for CALIB, on the clock of now_us (in ns); `high` is the level after it.
    void on_motor_edge(std::uint64_t ns, bool high);
    // CALIB waits for or times edges: the host feeds on_motor_edge() and keeps polling, bytes are ignored.
    bool capturing() const { return capture_ != CaptureState::Off; }
    // Forgets the half-received frame, the waiting reply and the stored one (power-on; a host clock restart).
    void reset();

    void set_network(Network* net) {
        net_ = net;
        hayes_.set_network(net);
    }
    // The file store for FLIST, FREAD, FWRITE and FDEL; null (the default): they answer status::kErrStore.
    void set_files(Files* files) { files_ = files; }
    const ModemConfig& config() const { return config_; }
    void set_config(const ModemConfig& config) { config_ = config; }
    // The speed of the request being received (speed.hpp); the reply goes out in its line code.
    void set_speed(std::uint8_t speed);
    std::uint8_t speed() const { return speed_; }
    ModemStats stats() const;
    // The last request's and reply's frame bytes, for logs and the emulator's monitor
    const std::vector<std::uint8_t>& last_request() const { return last_request_; }
    const std::vector<std::uint8_t>& last_reply() const { return last_reply_; }

private:
    enum class CaptureState { Off, Armed, Running };
    enum class Measured { None, Calib, Wave };

    void handle(std::uint64_t now_us);
    void execute(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint64_t now_us, std::uint8_t& status,
                 std::vector<std::uint8_t>& reply);
    void measure(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint8_t& status,
                 std::vector<std::uint8_t>& reply);
    void file_command(std::uint8_t code, const std::vector<std::uint8_t>& data, std::uint8_t& status,
                      std::vector<std::uint8_t>& reply);
    void finish_capture();
    void log_frame(const char* what, const std::vector<std::uint8_t>& frame, bool to_tvc);

    LineOut& out_;
    Network* net_;
    Files* files_ = nullptr;
    ModemConfig config_;
    Log* log_;
    Hayes hayes_;
    FrameReceiver receiver_{kSyncFromTvc};
    ModemStats stats_;
    std::vector<std::uint8_t> last_request_;  // SYNC to CHK
    std::vector<std::uint8_t> last_reply_;
    std::vector<std::uint32_t> pending_;      // line-coded reply waiting for its time
    std::uint64_t due_us_ = 0;
    bool waiting_ = false;
    std::uint8_t speed_ = 0;

    // Measurements: what follows the reply (cmd::kCalib, cmd::kWave or 0), also when it is sent again
    std::uint8_t after_reply_ = 0;
    CaptureState capture_ = CaptureState::Off;
    std::vector<bench::Edge> edges_;
    std::size_t capture_max_ = 0;
    std::uint32_t calib_tcycles_ = 0;
    std::uint64_t capture_start_us_ = 0;
    bench::CalibResult calib_;
    double tcycle_ns_ = bench::kDefaultTcycleNs;
    std::vector<std::uint32_t> wave_;
    bool wave_pending_ = false;
    std::uint16_t wave_t_ = 0;
    std::uint8_t wave_pattern_ = 0;
    std::vector<bench::Capture> captures_;
    Measured measured_ = Measured::None;
};

}  // namespace tvcnet
