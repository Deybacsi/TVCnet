// SPDX-License-Identifier: GPL-3.0-or-later
// The TVCnet's own files on the flash: LittleFS on the partition labelled "spiffs" (partitions.csv: 512 KB; 128 KB on modules first flashed before v0.5.0), any size.
// The modem (FLIST, FREAD, FWRITE, FDEL), the menu's list and the web API share it, so every call takes a lock.
#pragma once

#include <mutex>

#include "tvcnet/files.hpp"

class FlashFiles final : public tvcnet::Files {
public:
    // Mounts the partition, formatting it if it holds no file system; false: no such partition or it failed
    bool begin();

    bool available() const override { return mounted_; }
    std::vector<Entry> list() override;
    std::int64_t size(std::string_view name) override;
    bool read(std::string_view name, std::uint32_t offset, std::size_t max, std::vector<std::uint8_t>& out) override;
    std::uint8_t write(std::string_view name, std::uint32_t offset, const std::uint8_t* data, std::size_t size) override;
    bool remove(std::string_view name) override;
    std::uint32_t total_bytes() const override;
    std::uint32_t free_bytes() const override;

    // The whole file into `out`; false: no such file, or it is larger than `max`
    bool read_all(std::string_view name, std::size_t max, std::string& out);

private:
    static std::string path(std::string_view name);

    mutable std::mutex mutex_;
    bool mounted_ = false;
};
