// SPDX-License-Identifier: GPL-3.0-or-later
#include "bookmarks.hpp"

#include <Preferences.h>

#include <algorithm>
#include <cctype>

#include "tvcnet/hayes.hpp"

namespace {

constexpr const char* kPrefs = "tvcnet";
constexpr const char* kKey = "bm";

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 8 && std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
    });
}

}  // namespace

void Bookmarks::load() {
    Preferences prefs;
    if (!prefs.begin(kPrefs, true)) {
        return;
    }
    const String data = prefs.getString(kKey, "");
    prefs.end();
    std::lock_guard<std::mutex> lock(mutex_);
    items_.clear();
    std::string_view rest(data.c_str(), data.length());
    while (!rest.empty()) {
        const std::size_t end = std::min(rest.find('\n'), rest.size());
        const std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        const std::size_t a = line.find('\t'), b = line.find('\t', a + 1);
        if (a != std::string_view::npos && b != std::string_view::npos) {
            items_.push_back({std::string(line.substr(0, a)), line.substr(a + 1, b - a - 1) == "T",
                              std::string(line.substr(b + 1))});
        }
    }
}

std::vector<Bookmark> Bookmarks::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return items_;
}

std::string Bookmarks::put(std::string_view name, bool tcp, std::string_view target) {
    if (!valid_name(name)) {
        return "A név 1-8 betű, szám, _ vagy - lehet.";
    }
    if (target.empty() || target.size() > kMaxTarget || target.find_first_of("\t\r\n") != std::string_view::npos) {
        return "Hiányzó vagy túl hosszú cím.";
    }
    if (tcp) {
        std::string_view host;
        std::uint16_t port = 0;
        if (!tvcnet::parse_host_port(target, host, port) || port == 0) {
            return "TERM címe host:port alakú legyen, pl. bbs.example.org:23.";
        }
    } else if (target.rfind("http://", 0) != 0 && target.rfind("https://", 0) != 0) {
        return "GET címe http:// vagy https:// kezdetű legyen.";
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string key = lower(name);
        const auto it = std::find_if(items_.begin(), items_.end(), [&](const Bookmark& b) { return b.name == key; });
        if (it != items_.end()) {
            *it = {key, tcp, std::string(target)};
        } else if (items_.size() >= kMax) {
            return "Legfeljebb 16 könyvjelző lehet.";
        } else {
            items_.push_back({key, tcp, std::string(target)});
        }
    }
    save();
    return {};
}

void Bookmarks::remove(std::string_view name) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string key = lower(name);
        items_.erase(std::remove_if(items_.begin(), items_.end(), [&](const Bookmark& b) { return b.name == key; }),
                     items_.end());
    }
    save();
}

std::optional<Bookmark> Bookmarks::find(std::string_view name) const {
    const std::string key = lower(name);
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find_if(items_.begin(), items_.end(), [&](const Bookmark& b) { return b.name == key; });
    if (it == items_.end()) {
        return std::nullopt;
    }
    return *it;
}

void Bookmarks::save() const {
    std::string data;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Bookmark& b : items_) {
            data += b.name + '\t' + (b.tcp ? "T" : "G") + '\t' + b.target + '\n';
        }
    }
    Preferences prefs;
    if (prefs.begin(kPrefs, false)) {
        prefs.putString(kKey, data.c_str());
        prefs.end();
    }
}
