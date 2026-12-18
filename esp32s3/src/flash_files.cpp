// SPDX-License-Identifier: GPL-3.0-or-later
#include "flash_files.hpp"

#include <LittleFS.h>

#include <algorithm>

#include "tvcnet/codes.hpp"

namespace st = tvcnet::status;

namespace {

constexpr const char* kBase = "/fs";
// LittleFS needs a free block or two for its own metadata while writing
constexpr std::uint32_t kReserve = 2 * 4096;

}  // namespace

bool FlashFiles::begin() {
    std::lock_guard<std::mutex> lock(mutex_);
    mounted_ = LittleFS.begin(true, kBase, 4, "spiffs");
    return mounted_;
}

std::string FlashFiles::path(std::string_view name) { return "/" + tvcnet::upper_file_name(name); }

std::vector<tvcnet::Files::Entry> FlashFiles::list() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Entry> out;
    if (!mounted_) {
        return out;
    }
    File root = LittleFS.open("/");
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
        const std::string name = f.name();
        if (!f.isDirectory() && tvcnet::valid_file_name(name)) {
            out.push_back({tvcnet::upper_file_name(name), static_cast<std::uint32_t>(f.size())});
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
    return out;
}

std::int64_t FlashFiles::size(std::string_view name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!mounted_ || !LittleFS.exists(path(name).c_str())) {
        return -1;
    }
    File f = LittleFS.open(path(name).c_str(), "r");
    return f && !f.isDirectory() ? static_cast<std::int64_t>(f.size()) : -1;
}

bool FlashFiles::read(std::string_view name, std::uint32_t offset, std::size_t max, std::vector<std::uint8_t>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    if (!mounted_ || !LittleFS.exists(path(name).c_str())) {
        return false;
    }
    File f = LittleFS.open(path(name).c_str(), "r");
    if (!f || f.isDirectory()) {
        return false;
    }
    if (offset >= f.size()) {
        return true;
    }
    if (!f.seek(offset)) {
        return false;
    }
    out.resize(std::min<std::size_t>(max, f.size() - offset));
    out.resize(f.read(out.data(), out.size()));
    return true;
}

std::uint8_t FlashFiles::write(std::string_view name, std::uint32_t offset, const std::uint8_t* data, std::size_t size) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!mounted_) {
        return st::kErrStore;
    }
    const std::string p = path(name);
    const bool exists = LittleFS.exists(p.c_str());
    std::uint32_t old = 0;
    if (exists) {
        File f = LittleFS.open(p.c_str(), "r");
        old = f ? static_cast<std::uint32_t>(f.size()) : 0;
    }
    if (offset > 0 && !exists) {
        return st::kErrNoFile;
    }
    if (offset > 0 && offset != old) {
        return st::kErrParam;
    }
    const std::uint32_t freed = offset == 0 ? old : 0;
    const std::uint32_t room = static_cast<std::uint32_t>(LittleFS.totalBytes() - LittleFS.usedBytes()) + freed;
    if (size + kReserve > room) {
        return st::kErrFull;
    }
    File f = LittleFS.open(p.c_str(), offset == 0 ? "w" : "a");
    if (!f) {
        return st::kErrStore;
    }
    const std::size_t written = size ? f.write(data, size) : 0;
    f.close();
    return written == size ? st::kOk : st::kErrFull;
}

bool FlashFiles::remove(std::string_view name) {
    std::lock_guard<std::mutex> lock(mutex_);
    return mounted_ && LittleFS.exists(path(name).c_str()) && LittleFS.remove(path(name).c_str());
}

std::uint32_t FlashFiles::total_bytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return mounted_ ? static_cast<std::uint32_t>(LittleFS.totalBytes()) : 0;
}

std::uint32_t FlashFiles::free_bytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!mounted_) {
        return 0;
    }
    const std::size_t total = LittleFS.totalBytes();
    const std::size_t used = LittleFS.usedBytes();
    return used + kReserve < total ? static_cast<std::uint32_t>(total - used - kReserve) : 0;
}

bool FlashFiles::read_all(std::string_view name, std::size_t max, std::string& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    if (!mounted_ || !LittleFS.exists(path(name).c_str())) {
        return false;
    }
    File f = LittleFS.open(path(name).c_str(), "r");
    if (!f || f.isDirectory() || f.size() > max) {
        return false;
    }
    out.resize(f.size());
    out.resize(f.read(reinterpret_cast<std::uint8_t*>(out.data()), out.size()));
    return true;
}
