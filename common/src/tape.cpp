// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/tape.hpp"

#include <algorithm>

namespace tvcnet::tape {

namespace {

constexpr std::uint8_t kHeaderBlock = 0xFF;
constexpr std::uint8_t kDataBlock = 0x00;
constexpr std::uint8_t kBuffered = 0x01;
constexpr std::uint8_t kUnbuffered = 0x11;
constexpr std::size_t kCasHeader = 0x80;
constexpr std::size_t kProgramHeader = 16;

void put16(Block& out, unsigned v) {
    out.push_back(static_cast<std::uint8_t>(v));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
}

// A sector at the end of `block`; the first sector's CRC starts at 6Ah, a later one's at its sector number
void add_sector(Block& block, std::uint8_t number, const std::uint8_t* data, std::size_t size, bool last, bool first) {
    const std::size_t crc_from = first ? 1 : block.size();
    block.push_back(number);
    block.push_back(static_cast<std::uint8_t>(size == 256 ? 0 : size));
    block.insert(block.end(), data, data + size);
    block.push_back(last ? 0xFF : 0x00);
    put16(block, crc(0, block.data() + crc_from, block.size() - crc_from));
}

Block block_start(std::uint8_t type, bool buffered, unsigned sectors) {
    return {0x00, 0x6A, type, buffered ? kBuffered : kUnbuffered, 0x00, static_cast<std::uint8_t>(sectors)};
}

// The cassette handler's name conversion: at most 16 bytes, a-z and the accented 90h-98h to upper case
std::string tvc_name(std::string_view name) {
    std::string out(name.substr(0, 16));
    for (char& c : out) {
        const auto b = static_cast<std::uint8_t>(c);
        if (b >= 'a' && b <= 'z') {
            c = static_cast<char>(b & 0xDF);
        } else if (b >= 0x90 && b <= 0x98) {
            c = static_cast<char>(b - 0x10);
        }
    }
    return out;
}

}  // namespace

std::uint16_t crc(std::uint16_t crc, const std::uint8_t* bytes, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint8_t a = static_cast<std::uint8_t>(((bytes[i] >> bit) & 1) << 7 ^ (crc >> 8));
            crc = static_cast<std::uint16_t>((a & 0x80 ? crc ^ 0x0810 : crc) << 1);
            if (a & 0x80) {
                ++crc;
            }
        }
    }
    return crc;
}

bool from_cas(const std::uint8_t* cas, std::size_t size, std::string_view name, Program& out) {
    if (size < kCasHeader) {
        return false;
    }
    out = Program{};
    out.name = tvc_name(name);
    out.buffered = cas[0] == kBuffered;
    if (out.buffered) {
        out.data.assign(cas + kCasHeader, cas + size);
        return true;
    }
    if (size < kCasHeader + kProgramHeader) {
        return false;
    }
    out.header.assign(cas + kCasHeader, cas + kCasHeader + kProgramHeader);
    // The program header's length is what the ROM reads; some CAS files carry more bytes after it
    const std::size_t present = size - kCasHeader - kProgramHeader;
    const std::size_t length = static_cast<std::size_t>(out.header[2] | out.header[3] << 8);
    const std::size_t take = length > 0 && length < present ? length : present;
    out.data.assign(cas + kCasHeader + kProgramHeader, cas + kCasHeader + kProgramHeader + take);
    return true;
}

std::vector<Block> blocks(const Program& p) {
    std::vector<Block> out;
    Block head;
    const std::string name = p.name.substr(0, 16);
    head.push_back(static_cast<std::uint8_t>(name.size()));
    head.insert(head.end(), name.begin(), name.end());
    if (!p.buffered) {
        head.insert(head.end(), p.header.begin(), p.header.end());
    }
    Block header = block_start(kHeaderBlock, p.buffered, 1);
    add_sector(header, 0, head.data(), head.size(), false, true);  // the ROM's SAVE marks no last sector here
    out.push_back(std::move(header));

    const std::size_t size = p.data.size();
    const std::size_t sectors = std::max<std::size_t>(1, (size + 255) / 256);
    if (p.buffered) {
        for (std::size_t i = 0; i < sectors; ++i) {
            Block block = block_start(kDataBlock, true, 1);
            const std::size_t at = std::min(i * 256, size);
            add_sector(block, static_cast<std::uint8_t>(i + 1), p.data.data() + at, std::min<std::size_t>(256, size - at),
                       i + 1 == sectors, true);
            out.push_back(std::move(block));
        }
        return out;
    }
    Block block = block_start(kDataBlock, false, static_cast<unsigned>(sectors & 0xFF));
    for (std::size_t i = 0; i < sectors; ++i) {
        const std::size_t at = i * 256;
        add_sector(block, static_cast<std::uint8_t>(i + 1), p.data.data() + at, std::min<std::size_t>(256, size - at),
                   i + 1 == sectors, i == 0);
    }
    out.push_back(std::move(block));
    return out;
}

std::vector<std::uint32_t> halves(const Block& block, unsigned leader) {
    std::vector<std::uint32_t> out;
    out.reserve(2 * (leader + 1 + block.size() * 8 + kTrailer));
    for_each_period(block, leader, [&out](std::uint32_t half) {
        out.push_back(half);
        out.push_back(half);
    });
    return out;
}

}  // namespace tvcnet::tape
