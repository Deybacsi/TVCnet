// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/bench.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace tvcnet::bench {

namespace {

void add(std::string& out, const char* format, ...) {
    char line[64];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    out += line;
}

void count(ClassStats& stats, double us, bool high) {
    if (stats.n == 0 || us < stats.min_us) {
        stats.min_us = us;
    }
    if (stats.n == 0 || us > stats.max_us) {
        stats.max_us = us;
    }
    ++stats.n;
    if (high) {
        stats.high_sum += us;
        ++stats.high_n;
    } else {
        stats.low_sum += us;
        ++stats.low_n;
    }
}

double high_mean(const ClassStats& stats) { return stats.high_n ? stats.high_sum / stats.high_n : 0; }
double low_mean(const ClassStats& stats) { return stats.low_n ? stats.low_sum / stats.low_n : 0; }

}  // namespace

CalibResult calib(const std::vector<Edge>& edges, std::uint32_t tcycles) {
    CalibResult result;
    result.edges = edges.size();
    if (edges.size() < 3) {
        return result;
    }
    const std::size_t even = (edges.size() - 1) & ~std::size_t{1};
    result.mean_ns = static_cast<double>(edges[even].ns - edges[0].ns) / even;
    double high_sum = 0;
    double low_sum = 0;
    std::size_t high_n = 0;
    std::vector<double> intervals;
    for (std::size_t i = 0; i + 1 < edges.size(); ++i) {
        const double ns = static_cast<double>(edges[i + 1].ns - edges[i].ns);
        intervals.push_back(ns);
        if (i == 0 || ns < result.min_ns) {
            result.min_ns = ns;
        }
        if (i == 0 || ns > result.max_ns) {
            result.max_ns = ns;
        }
        if (edges[i].high) {
            high_sum += ns;
            ++high_n;
        } else {
            low_sum += ns;
        }
    }
    std::nth_element(intervals.begin(), intervals.begin() + intervals.size() / 2, intervals.end());
    result.median_ns = intervals[intervals.size() / 2];
    const std::size_t low_n = edges.size() - 1 - high_n;
    result.high_ns = high_n ? high_sum / high_n : 0;
    result.low_ns = low_n ? low_sum / low_n : 0;
    result.tcycle_ns = tcycles ? result.mean_ns / tcycles : 0;
    return result;
}

std::string calib_report(const CalibResult& result, std::uint32_t tcycles) {
    std::string out;
    if (result.edges < 3) {
        add(out, "Csak %u el jott a motor\r\nvonalon.\r\n", static_cast<unsigned>(result.edges));
        return out;
    }
    add(out, "El: %u\r\n", static_cast<unsigned>(result.edges));
    add(out, "Elkoz: %.2f us\r\n", result.mean_ns / 1000);
    add(out, "min %.2f max %.2f\r\n", result.min_ns / 1000, result.max_ns / 1000);
    add(out, "magas %.2f alacsony %.2f\r\n", result.high_ns / 1000, result.low_ns / 1000);
    if (tcycles) {
        add(out, "Orajel: %.4f MHz\r\n", 1000.0 / result.tcycle_ns);
        add(out, "1 T = %.2f ns (%u T)\r\n", result.tcycle_ns, static_cast<unsigned>(tcycles));
    } else {
        add(out, "median %.2f = %.0f baud\r\n", result.median_ns / 1000, 1e9 / result.median_ns);
    }
    return out;
}

std::vector<std::uint32_t> wave_halves(std::uint16_t t_us, std::uint8_t pattern, std::uint32_t duration_us) {
    std::vector<std::uint32_t> halves;
    std::uint32_t total = 0;
    for (std::size_t i = 0; total < duration_us; ++i) {
        const std::uint32_t half = pattern == kPatternMixed && (i & 2) ? 2u * t_us : t_us;
        halves.push_back(half);
        total += half;
    }
    return halves;
}

WaveResult wave(std::uint16_t t_us, std::uint8_t pattern, const std::vector<Capture>& captures, double sample_ns) {
    struct Run {
        unsigned samples;
        bool high;
        bool is_long;
    };
    WaveResult result;
    result.sample_ns = sample_ns;
    const double t = t_us;
    const bool mixed = pattern == kPatternMixed;
    std::vector<Run> runs;
    double expected_us = 0;
    double samples = 0;
    for (const Capture& capture : captures) {
        std::vector<int> classes;  // -1 bad, 0 short, 1 long
        for (std::size_t i = 1; i < capture.runs.size(); ++i) {
            const unsigned length = capture.runs[i];
            const bool high = (i & 1) ? !capture.first_high : capture.first_high;
            const double us = length * sample_ns / 1000;
            const bool ok = length != kRunOverflow && us >= t / 2 && us < (mixed ? 2.5 * t : 1.5 * t);
            const bool is_long = mixed && us >= 1.5 * t;
            classes.push_back(ok ? (is_long ? 1 : 0) : -1);
            if (!ok) {
                ++result.errors;
                continue;
            }
            const std::size_t k = classes.size() - 1;
            if (mixed && k >= 2 && classes[k - 2] == classes[k]) {
                ++result.order;
            }
            runs.push_back({length, high, is_long});
            expected_us += is_long ? 2 * t : t;
            samples += length;
        }
    }
    result.runs = runs.size();
    if (runs.size() >= 8 && samples > 0) {
        result.sample_ns = expected_us * 1000 / samples;
        result.self_calibrated = true;
    }
    for (const Run& run : runs) {
        count(run.is_long ? result.longs : result.shorts, run.samples * result.sample_ns / 1000, run.high);
    }
    return result;
}

std::string wave_report(std::uint16_t t_us, std::uint8_t pattern, const WaveResult& result, bool detail) {
    std::string out;
    const ClassStats& s = result.shorts;
    const ClassStats& l = result.longs;
    if (!detail) {
        if (result.runs == 0) {
            add(out, "%3u nincs jo el, hiba %u\r\n", t_us, static_cast<unsigned>(result.errors));
            return out;
        }
        add(out, "%3u %3.0f-%-3.0f", t_us, s.min_us, s.max_us);
        if (pattern == kPatternMixed && l.n) {
            add(out, " %3.0f-%-3.0f", l.min_us, l.max_us);
        } else {
            add(out, "    -   ");
        }
        add(out, " %+3ld %u\r\n", std::lround(high_mean(s) - low_mean(s)),
            static_cast<unsigned>(result.errors + result.order));
        return out;
    }
    add(out, "T=%uus minta %.3fus%s\r\n", t_us, result.sample_ns / 1000, result.self_calibrated ? " kal" : "");
    add(out, "futas %u hiba %u sorrend %u\r\n", static_cast<unsigned>(result.runs), static_cast<unsigned>(result.errors),
        static_cast<unsigned>(result.order));
    add(out, "rovid  %u db %.0f-%.0f us\r\n", static_cast<unsigned>(s.n), s.min_us, s.max_us);
    add(out, " magas %.1f alacsony %.1f\r\n", high_mean(s), low_mean(s));
    if (pattern == kPatternMixed) {
        add(out, "hosszu %u db %.0f-%.0f us\r\n", static_cast<unsigned>(l.n), l.min_us, l.max_us);
        add(out, " magas %.1f alacsony %.1f\r\n", high_mean(l), low_mean(l));
    }
    return out;
}

}  // namespace tvcnet::bench
