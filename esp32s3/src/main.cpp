// SPDX-License-Identifier: GPL-3.0-or-later
// TVCnet, the TVC tape-port WiFi module (PROTOKOLL.md): the motor line is a UART into GPIO1, the replies go out on GPIO2.
// An edge interrupt on GPIO1 finds each request's speed and switches the UART to it (speed.hpp).
// When the ROM's LOAD holds the motor on, GPIO2 plays the boot menu or a program as a tape (tape_player.hpp).
// Status, log and settings: http://tvcnet.local, or http://10.0.0.1 on the TVCnet setup network (web_ui.hpp).
#include <Arduino.h>
#include <WiFi.h>
#include <esp_cpu.h>
#include <esp_timer.h>
#include <hal/uart_ll.h>
#include <soc/gpio_reg.h>

#include <atomic>
#include <cstdio>
#include <ctime>
#include <string>

#include "bookmarks.hpp"
#include "esp_network.hpp"
#include "flash_files.hpp"
#include "ota.hpp"
#include "programs.hpp"
#include "rmt_line.hpp"
#include "status_led.hpp"
#include "tape_player.hpp"
#include "tvcnet/modem.hpp"
#include "web_ui.hpp"
#include "wifi_manager.hpp"

namespace {

constexpr int kMotorPin = 1;    // DIN 5, 4.7k pull-up to 3V3
constexpr int kTapeInPin = 2;   // DIN 3 through 1k
constexpr int kBootPin = 0;     // the BOOT button, low when pressed
constexpr std::uint32_t kUartSclkHz = 40000000;  // XTAL: the Arduino core's UART clock on the S3

RmtLine line(kTapeInPin);
RingLog ring_log;
WifiManager wifi(ring_log);
Bookmarks bookmarks;
EspNetwork network(wifi, bookmarks);
tvcnet::Modem modem(line, &network, {}, &ring_log);
std::atomic<std::uint64_t> last_request_us{0};
std::atomic<std::uint64_t> last_activity_us{0};  // a request or a reply on the tape port
Ota ota(ring_log);
StatusLed led(wifi, modem, network, ota, last_activity_us);
Programs programs;
FlashFiles files;
TapePlayer tape(line, programs, ring_log);
WebUi web({ring_log, modem, line, network, wifi, bookmarks, led, ota, programs, files, tape,
           last_request_us, last_activity_us});

bool motor_level() { return (REG_READ(GPIO_IN_REG) >> kMotorPin) & 1; }

portMUX_TYPE speed_mux = portMUX_INITIALIZER_UNLOCKED;
tvcnet::SpeedDetector speed_detector;
volatile std::uint8_t uart_speed = 0;
volatile std::uint8_t request_speed = 0;
volatile bool speed_paused = false;  // CALIB toggles the motor line

void IRAM_ATTR set_uart_speed(std::uint8_t speed) {
    uart_ll_set_baudrate(&UART1, tvcnet::kSpeedModes[speed].baud, kUartSclkHz);
    uart_speed = speed;
}

// One burst of motor line edges (a request, or noise) for the log; guarded by speed_mux
struct Burst {
    std::uint64_t start_us = 0;
    std::uint64_t last_us = 0;
    std::uint32_t edges = 0;
    std::uint32_t first_low_us = 0;  // 0: the burst began with a rising edge
    int speed = -1;                  // the speed the UART was switched to, -1: none
    bool falling_start = false;
};
Burst burst;
bool burst_open = false;
std::uint64_t request_start_us = 0;  // the last falling edge after a quiet line
std::uint64_t last_motor_edge_us = 0;  // any edge; the tape player needs the line quiet, not just sampled low

// A request's first A5h at speed 1 or 2 is lost to the switch; the TVC sends it twice
void IRAM_ATTR on_motor_edge() {
    const bool high = motor_level();
    const std::uint64_t now = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&speed_mux);
    if (speed_detector.idle(now)) {
        burst = Burst{};
        burst.start_us = now;
        burst.falling_start = !high;
        burst_open = true;
        if (!high) {
            request_start_us = now;
        }
    }
    last_motor_edge_us = now;
    ++burst.edges;
    if (burst.edges == 2 && burst.falling_start && high) {
        burst.first_low_us = static_cast<std::uint32_t>(now - burst.start_us);
    }
    burst.last_us = now;
    const int speed = speed_detector.edge(now, high);
    if (speed >= 0 && !speed_paused) {
        burst.speed = speed;
        request_speed = static_cast<std::uint8_t>(speed);
        if (speed != uart_speed) {
            set_uart_speed(static_cast<std::uint8_t>(speed));
        }
    }
    portEXIT_CRITICAL_ISR(&speed_mux);
}

// Logs a motor line burst once the line went quiet after it
void log_burst() {
    Burst done;
    bool have = false;
    portENTER_CRITICAL(&speed_mux);
    if (burst_open && speed_detector.idle(esp_timer_get_time())) {
        done = burst;
        burst_open = false;
        have = true;
    }
    portEXIT_CRITICAL(&speed_mux);
    if (have) {
        char text[112];
        std::snprintf(text, sizeof text, "motor @%.6f: %u edges in %u us, first low %u us, mode %d",
                      done.start_us / 1e6, static_cast<unsigned>(done.edges),
                      static_cast<unsigned>(done.last_us - done.start_us), static_cast<unsigned>(done.first_low_us),
                      done.speed);
        ring_log.line(text);
    }
}

// The UART's bytes as hex, one line per burst of at most 24 bytes
class RxLog {
public:
    void add(std::uint8_t byte, std::uint64_t now_us) {
        if (count_ == 0) {
            first_us_ = now_us;
        }
        char hex[4];
        std::snprintf(hex, sizeof hex, " %02X", byte);
        text_ += hex;
        last_us_ = now_us;
        if (++count_ == 24) {
            flush();
        }
    }
    // Flushes a burst that ended
    void idle(std::uint64_t now_us) {
        if (count_ > 0 && now_us - last_us_ > 3000) {
            flush();
        }
    }

private:
    void flush() {
        char head[40];
        std::snprintf(head, sizeof head, "RX @%.6f:", first_us_ / 1e6);
        ring_log.line(head + text_);
        text_.clear();
        count_ = 0;
    }

    std::string text_;
    std::uint64_t first_us_ = 0;
    std::uint64_t last_us_ = 0;
    unsigned count_ = 0;
};
RxLog rx_log;

// Logs each line-coded transmission when it is over
void log_reply() {
    static bool was_sending = false;
    const bool sending = line.sending();
    if (was_sending && !sending) {
        char text[112];
        std::snprintf(text, sizeof text, "TX @%.6f: %u halves, first %u us, over after %u us", line.started_us() / 1e6,
                      static_cast<unsigned>(line.halves()), static_cast<unsigned>(line.first_half()),
                      static_cast<unsigned>(esp_timer_get_time() - line.started_us()));
        ring_log.line(text);
    }
    was_sending = sending;
}

// Tells the modem about a new request, so a half frame from before it is dropped
void follow_requests() {
    static std::uint64_t seen_us = 0;
    portENTER_CRITICAL(&speed_mux);
    const std::uint64_t start_us = request_start_us;
    portEXIT_CRITICAL(&speed_mux);
    if (start_us != seen_us) {
        seen_us = start_us;
        last_request_us = start_us;
        last_activity_us = start_us;
        modem.on_request_start(start_us);
    }
}

// Back to 2400 baud on a quiet line, before the next request; the speed of the last one
std::uint8_t follow_speed() {
    portENTER_CRITICAL(&speed_mux);
    if (uart_speed != 0 && speed_detector.idle(esp_timer_get_time())) {
        set_uart_speed(0);
    }
    const std::uint8_t speed = request_speed;
    portEXIT_CRITICAL(&speed_mux);
    return speed;
}

// CALIB: times the motor line's edges by the CPU cycle counter; the UART meanwhile gets the toggles as junk
void capture_motor() {
    speed_paused = true;
    const std::uint64_t mhz = getCpuFrequencyMhz();
    const std::uint32_t chunk = 10000 * mhz;  // 10 ms with interrupts off, the interrupt watchdog allows 300
    const std::uint64_t start_ns = esp_timer_get_time() * 1000ULL;
    std::uint32_t previous = esp_cpu_get_cycle_count();
    std::uint64_t cycles = 0;
    bool level = motor_level();
    while (modem.capturing()) {
        portDISABLE_INTERRUPTS();
        const std::uint32_t begin = esp_cpu_get_cycle_count();
        std::uint32_t now = begin;
        bool seen = level;
        while (seen == level && now - begin < chunk) {
            seen = motor_level();
            now = esp_cpu_get_cycle_count();
        }
        portENABLE_INTERRUPTS();
        cycles += now - previous;
        previous = now;
        if (seen != level) {
            level = seen;
            modem.on_motor_edge(start_ns + cycles * 1000 / mhz, level);
        }
        modem.poll(esp_timer_get_time());
    }
    while (Serial1.available() > 0) {
        Serial1.read();
    }
    speed_paused = false;
}

// Holding BOOT for 3 s starts the setup network
void watch_boot_button() {
    static std::uint32_t pressed_at = 0;
    static bool fired = false;
    if (digitalRead(kBootPin) == HIGH) {
        pressed_at = 0;
        fired = false;
    } else if (!pressed_at) {
        pressed_at = millis() | 1;
    } else if (!fired && millis() - pressed_at >= 3000) {
        fired = true;
        wifi.hold_ap();
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    Serial1.begin(tvcnet::kSpeedModes[0].baud, SERIAL_8N1, kMotorPin, -1);
    soc_module_clk_t uart_clock;
    uart_ll_get_sclk(&UART1, &uart_clock);
    if (uart_clock != static_cast<soc_module_clk_t>(UART_SCLK_XTAL)) {
        ring_log.line("UART1 not on XTAL: speeds 1 and 2 will be wrong");
    }
    attachInterrupt(kMotorPin, on_motor_edge, CHANGE);
    if (!line.begin()) {
        ring_log.line("RMT init failed");
    }
    WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t) {
        if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            ring_log.line(("WiFi: " + WiFi.SSID() + ", IP " + WiFi.localIP().toString()).c_str());
        } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            ring_log.line("WiFi: disconnected");
        }
    });
    pinMode(kBootPin, INPUT_PULLUP);
    bookmarks.load();
    if (!files.begin()) {
        ring_log.line("Flash files: no file system");
    }
    modem.set_files(&files);
    programs.begin(&files);
    network.set_local([](std::string_view path, const std::uint8_t*& data, std::size_t& size, std::string& text) {
        MenuStatus status;
        if (wifi.connected()) {
            status.ssid = WiFi.SSID().c_str();
            status.rssi = WiFi.RSSI();
        }
        std::tm tm{};
        if (getLocalTime(&tm, 0) && tm.tm_year >= 125) {
            char clock[24];
            std::strftime(clock, sizeof clock, "%Y-%m-%d %H:%M:%S", &tm);
            status.time = clock;
        }
        // "/tape/NAME.CAS": the next LOAD gets this program (the menu's way to load what doesn't fit beside it)
        constexpr std::string_view kTape = "/tape/";
        if (path.substr(0, kTape.size()) == kTape) {
            const std::string file(path.substr(kTape.size()));
            if (!programs.local("/cas/" + file, status, data, size, text)) {
                return false;
            }
            const bool queued = data ? tape.queue(file, data, size, esp_timer_get_time())
                                     : tape.queue(file, reinterpret_cast<const std::uint8_t*>(text.data()),
                                                  text.size(), esp_timer_get_time());
            data = nullptr;
            text = "OK\n";
            return queued;
        }
        return programs.local(path, status, data, size, text);
    });
    wifi.begin();
    led.begin();
    network.begin();
    ota.begin();
    web.begin();
    ring_log.line("TVCnet ready");
}

void loop() {
    modem.set_speed(follow_speed());
    follow_requests();
    while (Serial1.available() > 0) {
        const auto byte = static_cast<std::uint8_t>(Serial1.read());
        const std::uint64_t now = esp_timer_get_time();
        rx_log.add(byte, now);
        modem.on_byte(byte, now);
    }
    rx_log.idle(esp_timer_get_time());
    log_burst();
    {
        portENTER_CRITICAL(&speed_mux);
        const std::uint64_t now = esp_timer_get_time();
        const bool low = !motor_level();
        const std::uint64_t quiet = now - last_motor_edge_us;
        portEXIT_CRITICAL(&speed_mux);
        tape.poll(now, low, quiet, !line.sending());
    }
    if (tape.playing()) {
        last_activity_us = esp_timer_get_time();
    } else {
        modem.poll(esp_timer_get_time());
    }
    log_reply();
    if (line.sending()) {
        last_activity_us = esp_timer_get_time();
    }
    watch_boot_button();
    if (modem.capturing() && !line.sending()) {
        capture_motor();
    }
    delay(1);
}
