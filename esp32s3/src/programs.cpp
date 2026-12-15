// SPDX-License-Identifier: GPL-3.0-or-later
#include "programs.hpp"

#include <Preferences.h>

#include <cctype>

#ifndef TVCNET_VERSION
#define TVCNET_VERSION "unknown"
#endif

#define TVCNET_EMBED(name)                                                       \
    extern const std::uint8_t name##_start[] asm("_binary_programs_" #name "_CAS_start"); \
    extern const std::uint8_t name##_end[] asm("_binary_programs_" #name "_CAS_end");
TVCNET_EMBED(BOOT)
TVCNET_EMBED(MENU)
TVCNET_EMBED(PCNET)
TVCNET_EMBED(TERM)
TVCNET_EMBED(GET)
TVCNET_EMBED(BENCH)
#undef TVCNET_EMBED

namespace {

constexpr const char* kPrefs = "tvcnet";
constexpr const char* kTargetKey = "load";

// The menu shows titles up to 25 and descriptions up to 29 characters
const BuiltinProgram kBoot = {"BOOT.CAS", "Boot", "Betolto", BOOT_start, BOOT_end};
const BuiltinProgram kMenu = {"MENU.CAS", "Menu", "A TVCnet programjai", MENU_start, MENU_end};
const BuiltinProgram kList[] = {
    {"PCNET.CAS", "PCnet", "Fajlkezelo: PC es NanoSD", PCNET_start, PCNET_end},
    {"TERM.CAS", "Terminal", "Hayes modem: BBS, telnet", TERM_start, TERM_end},
    {"GET.CAS", "Weboldal", "URL vagy konyvjelzo szovege", GET_start, GET_end},
    {"BENCH.CAS", "BENCH", "Vonalmeres (BASIC)", BENCH_start, BENCH_end},
};
constexpr std::size_t kCount = sizeof kList / sizeof kList[0];

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace

void Programs::begin() {
    Preferences prefs;
    if (prefs.begin(kPrefs, true)) {
        const String file = prefs.getString(kTargetKey, "");
        prefs.end();
        set_load_target(file.c_str());
    }
}

const BuiltinProgram& Programs::boot() const { return kBoot; }

const BuiltinProgram& Programs::menu() const { return kMenu; }

std::size_t Programs::count() const { return kCount; }

const BuiltinProgram& Programs::at(std::size_t i) const { return kList[i]; }

const BuiltinProgram* Programs::find(std::string_view file) const {
    for (const BuiltinProgram& p : kList) {
        if (same(file, p.file)) {
            return &p;
        }
    }
    return same(file, kMenu.file) ? &kMenu : nullptr;
}

const BuiltinProgram& Programs::load_target() const {
    const int i = target_.load();
    return i >= 0 && static_cast<std::size_t>(i) < kCount ? kList[i] : kMenu;
}

bool Programs::set_load_target(std::string_view file) {
    int index = -1;
    if (!file.empty()) {
        for (std::size_t i = 0; i < kCount; ++i) {
            if (same(file, kList[i].file)) {
                index = static_cast<int>(i);
            }
        }
        if (index < 0) {
            return false;
        }
    }
    if (index != target_.exchange(index)) {
        Preferences prefs;
        if (prefs.begin(kPrefs, false)) {
            prefs.putString(kTargetKey, index < 0 ? "" : kList[index].file);
            prefs.end();
        }
    }
    return true;
}

std::string Programs::list_text(std::string_view ssid) const {
    std::string out = "TVCnet;" TVCNET_VERSION ";";
    out.append(ssid);
    out += '\n';
    for (const BuiltinProgram& p : kList) {
        out += p.file;
        out += ';' + std::to_string(p.size()) + ';' + p.title + ';' + p.about + '\n';
    }
    return out;
}

bool Programs::local(std::string_view path, std::string_view ssid, const std::uint8_t*& data, std::size_t& size,
                     std::string& text) const {
    data = nullptr;
    size = 0;
    if (path == "/programs") {
        text = list_text(ssid);
        return true;
    }
    if (path == "/bootinfo") {
        // For BOOT.CAS's screen: M (the menu comes) or P (a program), the title line, then what it loads
        const BuiltinProgram& p = load_target();
        const std::string version = TVCNET_VERSION;
        constexpr std::size_t kWidth = 31;
        std::string title = " TVCnet";
        title.append(title.size() + version.size() < kWidth ? kWidth - title.size() - version.size() : 1, ' ');
        text = std::string(&p == &kMenu ? "M" : "P") + title + version + "\n " + p.title + " betoltese";
        return true;
    }
    if (path == "/boot") {
        const BuiltinProgram& p = load_target();
        data = p.start;
        size = p.size();
        return true;
    }
    constexpr std::string_view kCas = "/cas/";
    if (path.substr(0, kCas.size()) == kCas) {
        if (const BuiltinProgram* p = find(path.substr(kCas.size()))) {
            data = p->start;
            size = p->size();
            return true;
        }
    }
    return false;
}
