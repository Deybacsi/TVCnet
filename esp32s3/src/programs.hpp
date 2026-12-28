// SPDX-License-Identifier: GPL-3.0-or-later
// The TVC's way to its programs, served without the network: the ROM's LOAD gets BOOT.CAS as a tape (tvc/boot.asm),
// which GETs http://127.0.0.1/boot, the LOAD target (the menu, or a stored program picked on the web page); the menu GETs
// its list at http://127.0.0.1/programs and the programs at http://127.0.0.1/cas/NAME.CAS. Only the loader and the menu
// are built in (programs/*.CAS), the programs are the user's files in the file store.
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

struct BuiltinProgram {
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
    // As many programs as the menu's list buffer holds
    static constexpr std::size_t kMaxListed = 48;
    // The largest file /cas/ and /tape/ serve
    static constexpr std::size_t kMaxCas = 48 * 1024;
    // The largest LOAD target: what fits in the TVC's memory above BOOT.CAS
    static constexpr std::size_t kMaxTarget = 23 * 1024;

    // Reads the LOAD target from the settings
    void begin(FlashFiles* files);
    // The bootstrap loader the tape plays
    const BuiltinProgram& boot() const;
    const BuiltinProgram& menu() const;
    // What LOAD starts (through BOOT.CAS): a stored program's name, or empty: the menu (also when the file is gone)
    std::string load_target() const;
    // "" or a file name; false if there is no such program or it is too large
    bool set_load_target(std::string_view file);
    // The list for the menu, in the TVC's character codes: a header line (TVCnet;version;SSID;dBm;time), then a line of
    // 19 bytes per program: the file name padded to 12, ';', the size in 5 digits, LF
    std::string list_text(const MenuStatus& status) const;
    // A local GET: "/programs" and "/bootinfo" give `text`, "/boot" and "/cas/NAME.CAS" give data and size, or `text`;
    // false: no such path
    bool local(std::string_view path, const MenuStatus& status, const std::uint8_t*& data, std::size_t& size,
               std::string& text) const;

private:
    bool can_be_target(const std::string& file) const;

    mutable std::mutex mutex_;  // target_: the web page's task sets it
    std::string target_;
    FlashFiles* files_ = nullptr;
};
