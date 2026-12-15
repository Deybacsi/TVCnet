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
    const char* title;  // the menu's line, ASCII
    const char* about;  // one line about it, ASCII
    const std::uint8_t* start;
    const std::uint8_t* end;
    std::size_t size() const { return static_cast<std::size_t>(end - start); }
};

class Programs {
public:
    // Reads the LOAD target from the settings
    void begin();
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
    // The list for the menu: a header line (TVCnet;version;SSID), then FILE;size;title;about per line
    std::string list_text(std::string_view ssid) const;
    // A local GET: "/programs" and "/bootinfo" give `text`, "/boot" and "/cas/NAME.CAS" give data and size;
    // false: no such path
    bool local(std::string_view path, std::string_view ssid, const std::uint8_t*& data, std::size_t& size,
               std::string& text) const;

private:
    std::atomic<int> target_{-1};  // index of the program, -1: the menu
};
