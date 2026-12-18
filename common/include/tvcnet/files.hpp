// SPDX-License-Identifier: GPL-3.0-or-later
// TVCnet's own file store (a LittleFS partition on the ESP): one flat folder of 8.3 names, upper case.
// The TVC reaches it with FLIST, FREAD, FWRITE and FDEL (PROTOKOLL.md), the PC through the web API.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tvcnet {

class Files {
public:
    struct Entry {
        std::string name;  // e.g. "GAME.CAS"
        std::uint32_t size = 0;
    };

    virtual ~Files() = default;
    // false: no file system (not mounted); every call then fails
    virtual bool available() const = 0;
    // Every file, sorted by name
    virtual std::vector<Entry> list() = 0;
    // The size, or -1 if there is no such file
    virtual std::int64_t size(std::string_view name) = 0;
    // Up to `max` bytes from `offset` into `out` (replaced); false: no such file or a read error
    virtual bool read(std::string_view name, std::uint32_t offset, std::size_t max, std::vector<std::uint8_t>& out) = 0;
    // Offset 0 creates or empties the file first; a later offset must be the file's size (appending).
    // status::kOk, kErrNoFile (offset > 0 without the file), kErrParam (offset is not the size), kErrFull, kErrStore.
    virtual std::uint8_t write(std::string_view name, std::uint32_t offset, const std::uint8_t* data, std::size_t size) = 0;
    // false: no such file
    virtual bool remove(std::string_view name) = 0;
    // The store's size and the bytes free in it
    virtual std::uint32_t total_bytes() const = 0;
    virtual std::uint32_t free_bytes() const = 0;
};

// An 8.3 name: 1-8 characters, then optionally a dot and 1-3; letters (any case), digits and ! # $ % & ' ( ) - @ ^ _ ` { } ~
bool valid_file_name(std::string_view name);
// The name in upper case (the store keeps names this way)
std::string upper_file_name(std::string_view name);

}  // namespace tvcnet
