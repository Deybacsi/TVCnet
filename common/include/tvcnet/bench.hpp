// SPDX-License-Identifier: GPL-3.0-or-later
// Measurements (PROTOKOLL.md "Mérés"): motor line edge timing, tape input test waves, reports for the TVC screen.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tvcnet::bench {

inline constexpr std::size_t kMaxEdges = 4000;
inline constexpr std::uint16_t kMinWaveT = 10;
inline constexpr std::uint16_t kMaxWaveT = 400;   // 2T still fits in a 255-sample run
inline constexpr std::uint8_t kPatternShort = 0;  // T, T, T, ...
inline constexpr std::uint8_t kPatternMixed = 1;  // T, T, 2T, 2T, ...
inline constexpr std::uint8_t kRunOverflow = 255;  // a run of 255 samples or more
inline constexpr double kDefaultTcycleNs = 320.0;  // 3.125 MHz
inline constexpr unsigned kSampleTcycles = 16;     // one INI

// A motor line edge: when, and the level after it
struct Edge {
    std::uint64_t ns;
    bool high;
};

struct CalibResult {
    std::size_t edges = 0;
    double mean_ns = 0;  // over an even number of intervals, so the two levels weigh the same
    double min_ns = 0;
    double max_ns = 0;
    double median_ns = 0;
    double high_ns = 0;  // mean high and low intervals
    double low_ns = 0;
    double tcycle_ns = 0;  // mean_ns / tcycles, 0 when the TVC gave no T count
};

CalibResult calib(const std::vector<Edge>& edges, std::uint32_t tcycles);
std::string calib_report(const CalibResult& result, std::uint32_t tcycles);

// The half-periods of a test wave lasting at least `duration_us`
std::vector<std::uint32_t> wave_halves(std::uint16_t t_us, std::uint8_t pattern, std::uint32_t duration_us);

// The TVC's samples of the tape input as run lengths; run 0 began before sampling and is skipped
struct Capture {
    bool first_high = false;
    std::vector<std::uint8_t> runs;
};

struct ClassStats {
    std::size_t n = 0;
    double min_us = 0;
    double max_us = 0;
    double high_sum = 0;
    std::size_t high_n = 0;
    double low_sum = 0;
    std::size_t low_n = 0;
};

struct WaveResult {
    std::size_t runs = 0;    // used runs
    std::size_t errors = 0;  // outside 0.5T-1.5T (all T) or 0.5T-2.5T (mixed), or overflowed
    std::size_t order = 0;   // mixed: a run of the same class as the one two before
    double sample_ns = 0;    // from the runs themselves when self_calibrated
    bool self_calibrated = false;
    ClassStats shorts;
    ClassStats longs;
};

// `sample_ns`: the expected sample period, used to sort the runs before the wave itself calibrates it
WaveResult wave(std::uint16_t t_us, std::uint8_t pattern, const std::vector<Capture>& captures, double sample_ns);
// One line for a list of T values, or several lines about one
std::string wave_report(std::uint16_t t_us, std::uint8_t pattern, const WaveResult& result, bool detail);

}  // namespace tvcnet::bench
