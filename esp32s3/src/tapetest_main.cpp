// SPDX-License-Identifier: GPL-3.0-or-later
// Tape test firmware (env tapetest): when the ROM's LOAD switches the motor on, plays a built-in CAS file on the
// tape input in the ROM's tape format. No WiFi. BOOT picks the program; the LED shows the state (tapetest/README.md).
#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <vector>

#include "tvcnet/tape.hpp"

extern const std::uint8_t auto_start[] asm("_binary_tapetest_AUTO_CAS_start");
extern const std::uint8_t auto_end[] asm("_binary_tapetest_AUTO_CAS_end");
extern const std::uint8_t noauto_start[] asm("_binary_tapetest_NOAUTO_CAS_start");
extern const std::uint8_t noauto_end[] asm("_binary_tapetest_NOAUTO_CAS_end");
extern const std::uint8_t big_start[] asm("_binary_tapetest_BIG_CAS_start");
extern const std::uint8_t big_end[] asm("_binary_tapetest_BIG_CAS_end");

namespace {

constexpr int kMotorPin = 1;    // DIN 5, 4.7k pull-up to 3V3: low while the TVC's motor bit is on
constexpr int kTapeInPin = 2;   // DIN 3 through 1k
constexpr int kBootPin = 0;     // the BOOT button, low when pressed
constexpr int kLedPin = 21;
constexpr std::uint32_t kMotorOnMs = 50;      // longer than any low stretch of a 2400 baud byte
constexpr std::uint32_t kRewindMs = 2000;     // motor off this long: the next LOAD starts from the header block
constexpr std::uint32_t kBlockGapMs = 300;    // between blocks while the motor stays on
constexpr unsigned kLeader = tvcnet::tape::kShortLeader;

struct Entry {
    const char* name;
    const std::uint8_t* start;
    const std::uint8_t* end;
    std::uint8_t r, g, b;  // the LED while it is selected
};
const Entry kPrograms[] = {
    {"AUTO", auto_start, auto_end, 40, 40, 40},          // white
    {"NOAUTO", noauto_start, noauto_end, 40, 30, 0},     // yellow
    {"BIG", big_start, big_end, 40, 0, 40},              // purple
};
constexpr int kCount = sizeof kPrograms / sizeof kPrograms[0];

int selected = 0;
std::vector<tvcnet::tape::Block> blocks;
std::size_t position = 0;  // the next block to play
bool armed = true;         // the motor was off since the last whole file

void led(std::uint8_t r, std::uint8_t g, std::uint8_t b) { rgbLedWriteOrdered(kLedPin, LED_COLOR_ORDER_GRB, r, g, b); }

void show_selected() { led(kPrograms[selected].r, kPrograms[selected].g, kPrograms[selected].b); }

void load_selected() {
    const Entry& e = kPrograms[selected];
    tvcnet::tape::Program program;
    blocks.clear();
    position = 0;
    if (tvcnet::tape::from_cas(e.start, static_cast<std::size_t>(e.end - e.start), e.name, program)) {
        blocks = tvcnet::tape::blocks(program);
    }
    std::printf("program %s: %u bytes, autorun %d, %u blocks\n", e.name, static_cast<unsigned>(program.data.size()),
                program.autorun(), static_cast<unsigned>(blocks.size()));
}

bool motor_on() { return digitalRead(kMotorPin) == LOW; }

// Plays one block, blocking; false if the symbols do not fit in memory
bool play(const tvcnet::tape::Block& block) {
    std::size_t count = 0;
    tvcnet::tape::for_each_period(block, kLeader, [&count](std::uint32_t) { ++count; });
    auto* symbols = static_cast<rmt_data_t*>(heap_caps_malloc(count * sizeof(rmt_data_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!symbols) {
        symbols = static_cast<rmt_data_t*>(heap_caps_malloc(count * sizeof(rmt_data_t), MALLOC_CAP_8BIT));
    }
    if (!symbols) {
        return false;
    }
    std::size_t i = 0;
    tvcnet::tape::for_each_period(block, kLeader, [&](std::uint32_t half) {
        symbols[i].duration0 = half;
        symbols[i].level0 = 1;
        symbols[i].duration1 = half;
        symbols[i].level1 = 0;
        ++i;
    });
    const std::uint32_t start = millis();
    const bool ok = rmtWrite(kTapeInPin, symbols, count, RMT_WAIT_FOR_EVER);
    std::printf("block %u: %u periods, %u ms, %s\n", static_cast<unsigned>(position), static_cast<unsigned>(count),
                static_cast<unsigned>(millis() - start), ok ? "ok" : "RMT error");
    heap_caps_free(symbols);
    return ok;
}

}  // namespace

void setup() {
    Serial.begin(115200);
    pinMode(kMotorPin, INPUT);
    pinMode(kBootPin, INPUT_PULLUP);
    rmtInit(kTapeInPin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 1000000);
    rmtSetEOT(kTapeInPin, LOW);
    load_selected();
    show_selected();
}

void loop() {
    static std::uint32_t low_since = 0;
    static std::uint32_t high_since = 0;
    static bool button_was_down = false;
    const std::uint32_t now = millis();

    // BOOT: the next program, from its first block
    const bool down = digitalRead(kBootPin) == LOW;
    if (down && !button_was_down) {
        selected = (selected + 1) % kCount;
        load_selected();
        armed = true;
        show_selected();
        delay(30);
    }
    button_was_down = down;

    if (motor_on()) {
        high_since = 0;
        if (!low_since) {
            low_since = now | 1;
        }
    } else {
        low_since = 0;
        if (!high_since) {
            high_since = now | 1;
        }
        if (now - high_since >= kMotorOnMs) {
            armed = true;
        }
        if (position > 0 && now - high_since >= kRewindMs) {
            position = 0;
        }
    }

    if (low_since && now - low_since >= kMotorOnMs && armed && position < blocks.size()) {
        led(0, 0, 60);  // blue: playing
        if (!play(blocks[position])) {
            led(60, 0, 0);  // red: no memory or RMT error
            position = 0;
            armed = false;
            return;
        }
        ++position;
        if (position == blocks.size()) {
            position = 0;
            armed = false;  // the whole file again only after the motor was off
            led(0, 60, 0);  // green: done
        } else {
            delay(kBlockGapMs);
        }
    }
    delay(1);
}
