// SPDX-License-Identifier: GPL-3.0-or-later
// The ROM's tape format (OS book 13.2): a CAS file as header and data blocks, and each block as
// full square-wave periods for the tape input, so the ROM's LOAD reads it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tvcnet::tape {

// Half periods in microseconds, faster than the ROM's SAVE (470/736/552/388 us); every period has two equal halves
constexpr std::uint32_t kLeaderHalf = 170;  // 340 us; the ROM's LOAD needs at least 304
constexpr std::uint32_t kSyncHalf = 368;    // 736 us, as the ROM's SAVE
constexpr std::uint32_t kZeroHalf = 195;    // 390 us; with this leader the ROM's LOAD needs at least 365
constexpr std::uint32_t kOneHalf = 130;     // 260 us; the ROM's LOAD needs at least 230

constexpr unsigned kSaveHeaderLeader = 10240;  // the ROM's SAVE
constexpr unsigned kSaveDataLeader = 5120;
constexpr unsigned kShortLeader = 1500;        // the ROM's LOAD needs about 1315 (32 + 1024 + 256 + sync)
constexpr unsigned kTrailer = 5;

// One file as the ROM writes it; an unbuffered (program) file carries its 16-byte program header
struct Program {
    std::string name;
    bool buffered = false;
    std::vector<std::uint8_t> header;
    std::vector<std::uint8_t> data;
    // Program header byte 4: non-zero makes LOAD run the program
    bool autorun() const { return !buffered && header.size() > 4 && header[4] != 0; }
};

// One block's bytes as written to tape, from the leading 00h, 6Ah through the last CRC
using Block = std::vector<std::uint8_t>;

// The ROM's CRC, LSB first per byte
std::uint16_t crc(std::uint16_t crc, const std::uint8_t* bytes, std::size_t size);

// A CAS file (128-byte header, then for a program file the program header and the program); false if too short
bool from_cas(const std::uint8_t* cas, std::size_t size, std::string_view name, Program& out);

// The header block, then the data block (buffered files: one block per 256 bytes)
std::vector<Block> blocks(const Program& program);

// Calls f(half_us) once per full period of `block`: leader, sync, the bytes LSB first, trailer
template <class F>
void for_each_period(const Block& block, unsigned leader, F&& f) {
    for (unsigned i = 0; i < leader; ++i) {
        f(kLeaderHalf);
    }
    f(kSyncHalf);
    for (const std::uint8_t byte : block) {
        for (int bit = 0; bit < 8; ++bit) {
            f(((byte >> bit) & 1) ? kOneHalf : kZeroHalf);
        }
    }
    for (unsigned i = 0; i < kTrailer; ++i) {
        f(kLeaderHalf);
    }
}

// The same as half periods, for LineOut::send() and the tests
std::vector<std::uint32_t> halves(const Block& block, unsigned leader);

}  // namespace tvcnet::tape
