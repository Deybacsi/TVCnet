// SPDX-License-Identifier: GPL-3.0-or-later
// The GitHub release list for the firmware update: versions and their -ota.bin assets, without a JSON library.
#pragma once

#include <string>
#include <string_view>
#include <vector>

struct OtaVersion {
    int major = -1, minor = 0, patch = 0;

    bool valid() const { return major >= 0; }
    bool operator>(const OtaVersion& o) const {
        if (major != o.major) {
            return major > o.major;
        }
        return minor != o.minor ? minor > o.minor : patch > o.patch;
    }
};

struct OtaRelease {
    std::string tag;
    std::string url;  // the app-only image
    bool pre = false;
};

// "v1.2.3" and "v1.2.3-4-gabcdef-dirty" give 1.2.3; anything else is invalid
inline OtaVersion ota_version(std::string_view text) {
    OtaVersion v;
    std::size_t p = text.rfind('v', 0) == 0 ? 1 : 0;
    int parts[3];
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            if (p >= text.size() || text[p] != '.') {
                return {};
            }
            ++p;
        }
        if (p >= text.size() || text[p] < '0' || text[p] > '9') {
            return {};
        }
        parts[i] = 0;
        while (p < text.size() && text[p] >= '0' && text[p] <= '9' && parts[i] < 100000) {
            parts[i] = parts[i] * 10 + (text[p++] - '0');
        }
    }
    v.major = parts[0];
    v.minor = parts[1];
    v.patch = parts[2];
    return v;
}

namespace ota_detail {

inline bool space(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

// The start of the value of the next "key": at or after from, npos if none
inline std::size_t find_key(std::string_view j, std::string_view key, std::size_t from) {
    const std::string pattern = "\"" + std::string(key) + "\"";
    for (std::size_t p = j.find(pattern, from); p != std::string_view::npos; p = j.find(pattern, p + 1)) {
        std::size_t q = p + pattern.size();
        while (q < j.size() && space(j[q])) {
            ++q;
        }
        if (q < j.size() && j[q] == ':') {
            ++q;
            while (q < j.size() && space(j[q])) {
                ++q;
            }
            return q;
        }
    }
    return std::string_view::npos;
}

inline std::string read_string(std::string_view j, std::size_t p) {
    std::string out;
    if (p >= j.size() || j[p] != '"') {
        return out;
    }
    for (++p; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) {
            ++p;
        }
        out += j[p];
    }
    return out;
}

}  // namespace ota_detail

// GitHub's /releases answer, newest first; keeps the releases with a vX.Y.Z tag and an asset ending in -ota.bin
inline std::vector<OtaRelease> ota_releases(std::string_view j) {
    using ota_detail::find_key;
    using ota_detail::read_string;
    constexpr std::string_view kSuffix = "-ota.bin";
    std::vector<OtaRelease> out;
    std::size_t p = find_key(j, "tag_name", 0);
    while (p != std::string_view::npos) {
        const std::size_t next = find_key(j, "tag_name", p);
        const std::string_view release = j.substr(p, (next == std::string_view::npos ? j.size() : next) - p);
        OtaRelease r;
        r.tag = read_string(release, 0);
        const std::size_t pre = find_key(release, "prerelease", 0);
        r.pre = pre != std::string_view::npos && release.substr(pre, 4) == "true";
        for (std::size_t u = find_key(release, "browser_download_url", 0); u != std::string_view::npos;
             u = find_key(release, "browser_download_url", u)) {
            const std::string url = read_string(release, u);
            if (url.size() > kSuffix.size() && url.compare(url.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
                r.url = url;
                break;
            }
        }
        if (!r.url.empty() && ota_version(r.tag).valid()) {
            out.push_back(std::move(r));
        }
        p = next;
    }
    return out;
}
