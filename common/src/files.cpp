// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/files.hpp"

#include <cctype>
#include <cstring>

namespace tvcnet {

namespace {

bool valid_char(char c) {
    const auto u = static_cast<unsigned char>(c);
    if (std::isalnum(u) != 0 && u < 0x80) {
        return true;
    }
    return c != 0 && std::strchr("!#$%&'()-@^_`{}~", c) != nullptr;
}

}  // namespace

bool valid_file_name(std::string_view name) {
    const std::size_t dot = name.find('.');
    const std::string_view base = name.substr(0, dot);
    const std::string_view ext = dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1);
    if (base.empty() || base.size() > 8 || ext.size() > 3 || (dot != std::string_view::npos && ext.empty())) {
        return false;
    }
    for (const char c : base) {
        if (!valid_char(c)) {
            return false;
        }
    }
    for (const char c : ext) {
        if (!valid_char(c)) {
            return false;
        }
    }
    return true;
}

std::string upper_file_name(std::string_view name) {
    std::string out(name);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

}  // namespace tvcnet
