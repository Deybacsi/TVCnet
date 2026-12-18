// SPDX-License-Identifier: GPL-3.0-or-later
#include "programs.hpp"

#include <Preferences.h>

#include "flash_files.hpp"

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
const BuiltinProgram kBoot = {"BOOT.CAS", "Boot", "Betöltő", BOOT_start, BOOT_end};
const BuiltinProgram kMenu = {"MENU.CAS", "Menü", "A TVCnet programjai", MENU_start, MENU_end};
const BuiltinProgram kList[] = {
    {"PCNET.CAS", "PCnet", "Fájlkezelő: PC és SD, USB", PCNET_start, PCNET_end},
    {"TERM.CAS", "Terminál", "Hayes modem: BBS, telnet", TERM_start, TERM_end},
    {"GET.CAS", "Weboldal", "URL vagy könyvjelző szövege", GET_start, GET_end},
    {"BENCH.CAS", "BENCH", "Vonalmérés (BASIC)", BENCH_start, BENCH_end},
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

std::string Programs::list_text(const MenuStatus& status) const {
    std::string ssid = status.ssid;
    for (char& c : ssid) {
        if (c == ';' || static_cast<unsigned char>(c) < 0x20) {  // the list's separators
            c = '?';
        }
    }
    std::string out = "TVCnet;" TVCNET_VERSION ";" + ssid + ';';
    if (!ssid.empty()) {
        out += std::to_string(status.rssi);
    }
    out += ';' + status.time + '\n';
    for (const BuiltinProgram& p : kList) {
        out += p.file;
        out += ';' + std::to_string(p.size()) + ';' + p.title + ';' + p.about + '\n';
    }
    // The user's programs on the flash: the name without .CAS as the title
    if (files_) {
        std::size_t shown = 0;
        for (const tvcnet::Files::Entry& e : files_->list()) {
            const std::size_t dot = e.name.size() >= 4 ? e.name.size() - 4 : 0;
            if (shown == kMaxFlashPrograms || e.name.compare(dot, std::string::npos, ".CAS") != 0 || find(e.name)) {
                continue;
            }
            out += e.name + ';' + std::to_string(e.size) + ';' + e.name.substr(0, dot) + ";Saját program (flash)\n";
            ++shown;
        }
    }
    return tvc_text(out);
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
        const BuiltinProgram& p = load_target();
        const std::string version = TVCNET_VERSION;
        constexpr std::size_t kWidth = 31;
        std::string title = " TVCnet";
        title.append(title.size() + version.size() < kWidth ? kWidth - title.size() - version.size() : 1, ' ');
        text = std::string(&p == &kMenu ? "M" : "P") + title + version + "\n " +
               tvc_text(std::string(p.title) + " betöltése");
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
        const std::string_view name = path.substr(kCas.size());
        if (const BuiltinProgram* p = find(name)) {
            data = p->start;
            size = p->size();
            return true;
        }
        if (files_ && tvcnet::valid_file_name(name) && files_->read_all(name, kMaxFlashCas, text)) {
            return true;
        }
    }
    return false;
}
