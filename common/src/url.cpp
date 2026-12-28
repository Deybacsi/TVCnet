// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/url.hpp"

#include <algorithm>
#include <cctype>

namespace tvcnet {

namespace {

// The length of "scheme:", 0 without one
std::size_t scheme_length(std::string_view url) {
    std::size_t i = 0;
    while (i < url.size() && (std::isalnum(static_cast<unsigned char>(url[i])) || url[i] == '+' || url[i] == '-' || url[i] == '.')) {
        ++i;
    }
    return i > 0 && i < url.size() && url[i] == ':' && std::isalpha(static_cast<unsigned char>(url[0])) ? i + 1 : 0;
}

bool starts_with_nocase(std::string_view text, std::string_view lower) {
    return text.size() >= lower.size() &&
           std::equal(lower.begin(), lower.end(), text.begin(),
                      [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
}

// The path with its "." and ".." segments resolved
std::string remove_dots(std::string_view path) {
    std::string out;
    while (!path.empty()) {
        const std::size_t next = path.find('/', 1);
        const std::string_view segment = path.substr(0, next);
        path = next == std::string_view::npos ? std::string_view{} : path.substr(next);
        const bool up = segment == "/..";
        if (up || segment == "/.") {
            if (up) {
                out.erase(std::min(out.rfind('/'), out.size()));
            }
            if (path.empty()) {
                out += '/';
            }
        } else {
            out += segment;
        }
    }
    return out;
}

}  // namespace

std::string resolve_url(std::string_view base, std::string_view ref) {
    ref = ref.substr(0, ref.find('#'));
    base = base.substr(0, base.find('#'));
    const std::size_t scheme = scheme_length(base);
    std::string url;
    if (scheme_length(ref) > 0) {
        url = ref;
    } else if (ref.substr(0, 2) == "//") {
        url = std::string(base.substr(0, scheme)) + std::string(ref);
    } else {
        const std::size_t path = std::min(base.find_first_of("/?", scheme + 2), base.size());
        const std::size_t query = std::min(base.find('?', path), base.size());
        if (ref.empty()) {
            url = base;
        } else if (ref[0] == '/') {
            url = std::string(base.substr(0, path)) + std::string(ref);
        } else if (ref[0] == '?') {
            url = std::string(base.substr(0, query)) + std::string(ref);
        } else {
            const std::size_t slash = base.substr(0, query).rfind('/');
            url = slash == std::string_view::npos || slash < path ? std::string(base.substr(0, path)) + "/"
                                                                  : std::string(base.substr(0, slash + 1));
            url += ref;
        }
    }
    if (!starts_with_nocase(url, "http://") && !starts_with_nocase(url, "https://")) {
        return {};
    }
    const std::size_t host = url.find("//") + 2;
    const std::size_t path = std::min(url.find_first_of("/?", host), url.size());
    if (path == host) {
        return {};
    }
    const std::size_t query = std::min(url.find('?', path), url.size());
    const std::string clean = remove_dots(std::string_view(url).substr(path, query - path));
    return url.substr(0, path) + (clean.empty() ? "/" : clean) + url.substr(query);
}

bool is_redirect(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

}  // namespace tvcnet
