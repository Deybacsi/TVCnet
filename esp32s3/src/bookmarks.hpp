// SPDX-License-Identifier: GPL-3.0-or-later
// Short names for long addresses, edited on the web page: GET hir, ATDbbs. Kept in NVS; any task may call.
#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct Bookmark {
    std::string name;    // 1-8 of a-z, 0-9, _ and -; stored in lower case
    bool tcp = false;    // TERM / OPEN (host:port), else GET (http:// or https://)
    std::string target;
};

class Bookmarks {
public:
    static constexpr std::size_t kMax = 16;
    static constexpr std::size_t kMaxTarget = 200;  // the whole list must fit one NVS string (4000 bytes)

    void load();
    std::vector<Bookmark> list() const;
    // Adds or replaces by name; an error text for the web page, empty on success
    std::string put(std::string_view name, bool tcp, std::string_view target);
    void remove(std::string_view name);
    std::optional<Bookmark> find(std::string_view name) const;

private:
    void save() const;

    mutable std::mutex mutex_;
    std::vector<Bookmark> items_;
};
