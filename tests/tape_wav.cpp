// SPDX-License-Identifier: GPL-3.0-or-later
// A CAS file as the tape signal the TVCnet plays, written as a WAV for an emulator: tape_wav IN.cas OUT.wav [LEADER]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "tvcnet/tape.hpp"

namespace {

constexpr unsigned kRate = 192000;

void put(std::vector<std::uint8_t>& out, std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: tape_wav IN.cas OUT.wav [LEADER]\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<std::uint8_t> cas((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string name = argv[1];
    name = name.substr(name.find_last_of('/') + 1);
    name = name.substr(0, name.find('.'));
    tvcnet::tape::Program program;
    if (!tvcnet::tape::from_cas(cas.data(), cas.size(), name, program)) {
        std::fprintf(stderr, "%s: not a CAS file\n", argv[1]);
        return 1;
    }
    const unsigned leader = argc > 3 ? static_cast<unsigned>(std::atoi(argv[3])) : tvcnet::tape::kShortLeader;

    // Level per sample: 0.5 s silence, every block after a 0.3 s gap, 0.5 s silence at the end
    std::vector<std::int16_t> samples(kRate / 2, 0);
    double time_us = 1e6 / 2;
    const auto level = [&](bool high, double us) {
        time_us += us;
        samples.resize(static_cast<std::size_t>(time_us * kRate / 1e6), high ? 16000 : -16000);
    };
    for (const auto& block : tvcnet::tape::blocks(program)) {
        level(false, 300000);
        tvcnet::tape::for_each_period(block, leader, [&](std::uint32_t half) {
            level(true, half);
            level(false, half);
        });
    }
    level(false, 500000);

    std::vector<std::uint8_t> out;
    const auto bytes = static_cast<std::uint32_t>(samples.size() * 2);
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    put(out, 36 + bytes, 4);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put(out, 16, 4);
    put(out, 1, 2);
    put(out, 1, 2);
    put(out, kRate, 4);
    put(out, kRate * 2, 4);
    put(out, 2, 2);
    put(out, 16, 2);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    put(out, bytes, 4);
    for (const std::int16_t s : samples) {
        put(out, static_cast<std::uint16_t>(s), 2);
    }
    std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    std::printf("%s: %s, autorun %s, %zu bytes, leader %u, %.2f s\n", argv[2], program.name.c_str(),
                program.autorun() ? "yes" : "no", program.data.size(), leader, time_us / 1e6);
    return 0;
}
