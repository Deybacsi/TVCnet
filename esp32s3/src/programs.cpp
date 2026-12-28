// SPDX-License-Identifier: GPL-3.0-or-later
#include "programs.hpp"

#include <Preferences.h>

#include "flash_files.hpp"

#include <algorithm>
#include <cstdio>

#ifndef TVCNET_VERSION
#define TVCNET_VERSION "unknown"
#endif

#define TVCNET_EMBED(name)                                                       \
    extern const std::uint8_t name##_start[] asm("_binary_programs_" #name "_CAS_start"); \
    extern const std::uint8_t name##_end[] asm("_binary_programs_" #name "_CAS_end");
TVCNET_EMBED(BOOT)
TVCNET_EMBED(MENU)
#undef TVCNET_EMBED

namespace {

constexpr const char* kPrefs = "tvcnet";
constexpr const char* kTargetKey = "load";

const BuiltinProgram kBoot = {BOOT_start, BOOT_end};
const BuiltinProgram kMenu = {MENU_start, MENU_end};

bool is_cas(const std::string& name) { return name.size() > 4 && name.compare(name.size() - 4, 4, ".CAS") == 0; }

// UTF-8 to the TVC's codes: the Hungarian letters are at 80h-88h and 90h-98h; any other non-ASCII character is '?'
std::string tvc_text(std::string_view utf8) {
    static constexpr struct {
        const char* utf8;
        char code;
    } kLetters[] = {{"Á", '\x80'}, {"É", '\x81'}, {"Í", '\x82'}, {"Ó", '\x83'}, {"Ö", '\x84'}, {"Ő", '\x85'},
                    {"Ú", '\x86'}, {"Ü", '\x87'}, {"Ű", '\x88'}, {"á", '\x90'}, {"é", '\x91'}, {"í", '\x92'},
                    {"ó", '\x93'}, {"ö", '\x94'}, {"ő", '\x95'}, {"ú", '\x96'}, {"ü", '\x97'}, {"ű", '\x98'}};
    std::string out;
    for (std::size_t i = 0; i < utf8.size();) {
        if (static_cast<unsigned char>(utf8[i]) < 0x80) {
            out += utf8[i++];
            continue;
        }
        char code = '?';
        for (const auto& letter : kLetters) {
            if (utf8.substr(i, 2) == letter.utf8) {
                code = letter.code;
            }
        }
        out += code;
        do {
            ++i;
        } while (i < utf8.size() && (static_cast<unsigned char>(utf8[i]) & 0xC0) == 0x80);
    }
    return out;
}

}  // namespace

void Programs::begin(FlashFiles* files) {
    files_ = files;
    Preferences prefs;
    if (prefs.begin(kPrefs, true)) {
        std::lock_guard<std::mutex> lock(mutex_);
        target_ = prefs.getString(kTargetKey, "").c_str();
        prefs.end();
    }
}

const BuiltinProgram& Programs::boot() const { return kBoot; }

const BuiltinProgram& Programs::menu() const { return kMenu; }

bool Programs::can_be_target(const std::string& file) const {
    if (!files_ || !tvcnet::valid_file_name(file) || !is_cas(file)) {
        return false;
    }
    const std::int64_t size = files_->size(file);
    return size > 0 && size <= static_cast<std::int64_t>(kMaxTarget);
}

std::string Programs::load_target() const {
    std::string file;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        file = target_;
    }
    return can_be_target(file) ? file : std::string();
}

bool Programs::set_load_target(std::string_view file) {
    const std::string name = tvcnet::upper_file_name(file);
    if (!name.empty() && !can_be_target(name)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (name != target_) {
        target_ = name;
        Preferences prefs;
        if (prefs.begin(kPrefs, false)) {
            prefs.putString(kTargetKey, name.c_str());
            prefs.end();
        }
    }
    return true;
}

std::string Programs::list_text(const MenuStatus& status) const {
    std::string ssid = status.ssid;
    for (char& c : ssid) {
        if (c == ';' || static_cast<unsigned char>(c) < 0x20) {  // the list's separators
            c = '?';
        }
    }
    std::string version = TVCNET_VERSION;
    version.resize(std::min<std::size_t>(version.size(), 24));
    std::string out = "TVCnet;" + version + ";" + ssid + ';';
    if (!ssid.empty()) {
        out += std::to_string(status.rssi);
    }
    out = tvc_text(out + ';' + status.time + '\n');
    std::size_t listed = 0;
    if (files_) {
        for (const tvcnet::Files::Entry& e : files_->list()) {
            if (!is_cas(e.name) || e.size > kMaxCas || listed == kMaxListed) {
                continue;
            }
            char line[24];
            std::snprintf(line, sizeof line, "%-12s;%05u\n", e.name.c_str(), static_cast<unsigned>(e.size));
            out += line;
            ++listed;
        }
    }
    return out;
}

bool Programs::local(std::string_view path, const MenuStatus& status, const std::uint8_t*& data, std::size_t& size,
                     std::string& text) const {
    data = nullptr;
    size = 0;
    if (path == "/programs") {
        text = list_text(status);
        return true;
    }
    if (path == "/bootinfo") {
        // For BOOT.CAS's screen: M (the menu comes) or P (a program), the title line, then what it loads
        const std::string target = load_target();
        const std::string version = TVCNET_VERSION;
        constexpr std::size_t kWidth = 31;
        std::string title = " TVCnet";
        title.append(title.size() + version.size() < kWidth ? kWidth - title.size() - version.size() : 1, ' ');
        const std::string name = target.empty() ? "Menü" : target.substr(0, target.size() - 4);
        text = std::string(target.empty() ? "M" : "P") + title + version + "\n " + tvc_text(name + " betöltése");
        return true;
    }
    if (path == "/boot") {
        const std::string target = load_target();
        if (!target.empty() && files_->read_all(target, kMaxTarget, text)) {
            return true;
        }
        data = kMenu.start;
        size = kMenu.size();
        return true;
    }
    constexpr std::string_view kCas = "/cas/";
    if (path.substr(0, kCas.size()) == kCas) {
        const std::string_view name = path.substr(kCas.size());
        return files_ && tvcnet::valid_file_name(name) && files_->read_all(name, kMaxCas, text);
    }
    return false;
}
