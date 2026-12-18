// SPDX-License-Identifier: GPL-3.0-or-later
// The TVC programs built into the firmware (programs/*.CAS), served without the network: the ROM's LOAD gets BOOT.CAS
// as a tape (tvc/boot.asm), which GETs http://127.0.0.1/boot, the LOAD target (the menu, or a program picked on the
// web page); the menu GETs its list at http://127.0.0.1/programs and the programs at http://127.0.0.1/cas/NAME.CAS.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

struct BuiltinProgram {
    const char* file;   // e.g. "PCNET.CAS"
    const char* title;  // the menu's line, UTF-8
    const char* about;  // one line about it, UTF-8
    const std::uint8_t* start;
    const std::uint8_t* end;
    std::size_t size() const { return static_cast<std::size_t>(end - start); }
};

class FlashFiles;

// The menu's status bar
struct MenuStatus {
    std::string ssid;  // empty: no WiFi connection
    int rssi = 0;      // dBm
    std::string time;  // "YYYY-MM-DD HH:MM:SS", empty until NTP sets the clock
};

class Programs {
public:
    // The menu's list holds up to 12 programs: the built-in ones, then this many .CAS files from the flash
    static constexpr std::size_t kMaxFlashPrograms = 8;
    // The largest flash file /cas/ and /tape/ serve
    static constexpr std::size_t kMaxFlashCas = 48 * 1024;

    // Reads the LOAD target from the settings; `files` (may be null) adds the flash's .CAS files to the menu
    void begin(FlashFiles* files);
    // The bootstrap loader the tape plays
    const BuiltinProgram& boot() const;
    const BuiltinProgram& menu() const;
    std::size_t count() const;
    const BuiltinProgram& at(std::size_t i) const;
    // By file name, case ignored; nullptr if none
    const BuiltinProgram* find(std::string_view file) const;
    // What LOAD starts (through BOOT.CAS): the menu, or a program picked on the web page
    const BuiltinProgram& load_target() const;
    // "" or a file name; false if there is no such program
    bool set_load_target(std::string_view file);
    // The list for the menu, in the TVC's character codes: a header line (TVCnet;version;SSID;dBm;time), then
    // FILE;size;title;about per line
    std::string list_text(const MenuStatus& status) const;
    // A local GET: "/programs" and "/bootinfo" give `text`, "/boot" and "/cas/NAME.CAS" give data and size (a flash
    // file comes in `text`); false: no such path
    bool local(std::string_view path, const MenuStatus& status, const std::uint8_t*& data, std::size_t& size,
               std::string& text) const;

private:
    std::atomic<int> target_{-1};  // index of the program, -1: the menu
    FlashFiles* files_ = nullptr;
};
