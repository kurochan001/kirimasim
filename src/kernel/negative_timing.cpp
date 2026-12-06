// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The solve of negative timing checks (31.9.1, UNSPECIFIED_BEHAVIOR.md O14),
// in one place for the start of the run and for every write of limits
// (P6 M6 step 2b; docs/notes/p6-sdf-execution.md). The scheduler applies
// its result (timing_check.cpp).

#include <algorithm>
#include <array>
#include <map>
#include <new>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "kirimasim/kernel/timing_check.h"

namespace kirimasim::kernel {
namespace {

/// The index in `limits` of the limit for data before the reference and of
/// the one for data after it, or -1 (31.3, 31.4, 31.9.1; O9): setup and
/// removal limits, and `$nochange`'s start offset, are before-limits; hold
/// and recovery limits, and the end offset, after-limits.
std::array<int, 2> limitRoles(TimingCheckKind kind) {
    switch (kind) {
        case TimingCheckKind::Setup:
        case TimingCheckKind::Removal: return {0, -1};
        case TimingCheckKind::Hold:
        case TimingCheckKind::Recovery: return {-1, 0};
        case TimingCheckKind::SetupHold:
        case TimingCheckKind::NoChange: return {0, 1};
        case TimingCheckKind::RecRem: return {1, 0};
        default: return {-1, -1};
    }
}

/// The name of a limit in a warning: its role in the check.
std::string limitName(TimingCheckKind kind, unsigned index) {
    switch (kind) {
        case TimingCheckKind::SetupHold: return index == 0 ? "setup limit" : "hold limit";
        case TimingCheckKind::RecRem: return index == 0 ? "recovery limit" : "removal limit";
        case TimingCheckKind::NoChange: return index == 0 ? "start offset" : "end offset";
        default: return "limit";
    }
}

bool combined(TimingCheckKind kind) {
    return kind == TimingCheckKind::SetupHold || kind == TimingCheckKind::RecRem;
}

bool skew(TimingCheckKind kind) {
    return kind == TimingCheckKind::Skew || kind == TimingCheckKind::TimeSkew ||
           kind == TimingCheckKind::FullSkew;
}

/// A bit of a line: (line, bit).
using Bit = std::pair<std::uint32_t, std::uint32_t>;

struct Failure {
    NegativeTimingError error;
    std::uint32_t check;
};

NegativeTimingResult outOfMemory() noexcept {
    NegativeTimingResult out;
    out.error = NegativeTimingError::OutOfMemory;
    return out;
}

NegativeTimingResult solve(std::span<const NegativeTimingCheck> checks,
                           std::span<const std::uint32_t> widths) {
    const auto n = static_cast<std::uint32_t>(checks.size());
    std::vector<std::array<std::int64_t, 2>> limits(n);
    for (std::uint32_t i = 0; i < n; ++i)
        limits[i] = {checks[i].limits[0], checks[i].limits[1]};
    const auto constraining = [&](std::uint32_t i) {
        return combined(checks[i].kind) && checks[i].referenceLine != kNoDelayLine &&
               checks[i].dataLine != kNoDelayLine && (limits[i][0] < 0 || limits[i][1] < 0);
    };
    const auto bitsOf = [](std::uint32_t line, std::uint32_t lsb, std::uint32_t width) {
        std::vector<Bit> out;
        out.reserve(width);
        for (std::uint32_t b = 0; b < width; ++b)
            out.emplace_back(line, lsb + b);
        return out;
    };
    const auto referenceBits = [&](std::uint32_t i) {
        return bitsOf(checks[i].referenceLine, checks[i].referenceLsb, checks[i].referenceWidth);
    };
    const auto dataBits = [&](std::uint32_t i) {
        return bitsOf(checks[i].dataLine, checks[i].dataLsb, checks[i].dataWidth);
    };
    NegativeTimingResult out;
    // A window narrower than two ticks cannot report (31.9.1): such a check
    // adds no constraint and never reports.
    std::vector<bool> narrow(n, false);
    for (std::uint32_t i = 0; i < n; ++i) {
        if (!constraining(i)) continue;
        const auto roles = limitRoles(checks[i].kind);
        const auto before = limits[i][static_cast<std::size_t>(roles[0])];
        const auto after = limits[i][static_cast<std::size_t>(roles[1])];
        std::int64_t width = 0;
        if (__builtin_add_overflow(before, after, &width) ? before < 0 : width < 2) {
            narrow[i] = true;
            limits[i] = {0, 0};
        }
    }
    // Each bit of a terminal of a check with a negative limit has one delay.
    // A check with a negative limit asks, for each reference bit r and data
    // bit x, with B its limit for data before the reference, A the one for
    // data after it and one tick p: d(r) - d(x) >= p - B and d(x) - d(r) >=
    // p - A. The delays are the least non-negative ones that meet every such
    // constraint, the longest paths of the constraint graph from 0.
    std::map<Bit, std::size_t> index;
    std::vector<Bit> bits;
    const auto variable = [&](const Bit& bit) {
        const auto [at, inserted] = index.try_emplace(bit, bits.size());
        if (inserted) bits.push_back(bit);
        return at->second;
    };
    struct Edge {
        std::size_t from, to;
        std::int64_t weight;  ///< d(to) >= d(from) + weight
        std::uint32_t check;
    };
    std::vector<std::int64_t> delay;
    for (;;) {
        std::vector<Edge> edges;
        for (std::uint32_t i = 0; i < n; ++i) {
            if (narrow[i] || !constraining(i)) continue;
            const auto roles = limitRoles(checks[i].kind);
            const auto before = limits[i][static_cast<std::size_t>(roles[0])];
            const auto after = limits[i][static_cast<std::size_t>(roles[1])];
            for (const auto& r : referenceBits(i))
                for (const auto& x : dataBits(i)) {
                    const auto rv = variable(r), xv = variable(x);
                    std::int64_t toReference = 0, toData = 0;
                    if (__builtin_sub_overflow(1, before, &toReference) ||
                        __builtin_sub_overflow(1, after, &toData))
                        throw Failure{NegativeTimingError::LimitPastLargestTime, i};
                    edges.push_back({xv, rv, toReference, i});
                    edges.push_back({rv, xv, toData, i});
                }
        }
        // The joined bits: those that constraints connect.
        std::vector<std::size_t> parent(bits.size());
        for (std::size_t v = 0; v < parent.size(); ++v)
            parent[v] = v;
        const auto root = [&](std::size_t v) {
            while (parent[v] != v)
                v = parent[v] = parent[parent[v]];
            return v;
        };
        for (const auto& e : edges)
            parent[root(e.from)] = root(e.to);
        // Bellman-Ford: with no positive cycle, nothing changes after as
        // many rounds as there are bits.
        delay.assign(bits.size(), 0);
        std::vector<bool> unsolved(bits.size(), false);
        bool changed = true;
        for (std::size_t round = 0; changed && round <= bits.size(); ++round) {
            changed = false;
            for (const auto& e : edges) {
                std::int64_t candidate = 0;
                if (__builtin_add_overflow(delay[e.from], e.weight, &candidate))
                    throw Failure{NegativeTimingError::DelaysPastLargestTime, e.check};
                if (candidate <= delay[e.to]) continue;
                delay[e.to] = candidate;
                changed = true;
                if (round == bits.size()) unsolved[root(e.to)] = true;
            }
        }
        if (!changed) break;
        // No solution (31.9.1): in each set of joined checks that has none,
        // the most negative limit becomes 0, the first in the checks' order
        // on a tie, and the delays are computed again.
        std::set<std::size_t> components;
        for (std::size_t v = 0; v < bits.size(); ++v)
            if (unsolved[v]) components.insert(root(v));
        for (const auto component : components) {
            std::optional<std::pair<std::uint32_t, unsigned>> pick;
            std::int64_t lowest = 0;
            for (const auto& e : edges) {
                if (root(e.from) != component) continue;
                for (unsigned k = 0; k < 2; ++k) {
                    const auto value = limits[e.check][k];
                    if (value >= 0) continue;
                    const std::pair<std::uint32_t, unsigned> at{e.check, k};
                    if (!pick || value < lowest || (value == lowest && at < *pick)) {
                        pick = at;
                        lowest = value;
                    }
                }
            }
            if (!pick) continue;
            limits[pick->first][pick->second] = 0;
            out.warnings.push_back({pick->first, static_cast<std::uint8_t>(pick->second), false});
        }
    }
    const auto delayOf = [&](const Bit& bit) -> std::int64_t {
        const auto at = index.find(bit);
        return at == index.end() ? 0 : delay[at->second];
    };
    out.delays.resize(widths.size());
    for (std::size_t line = 0; line < widths.size(); ++line) {
        out.delays[line].resize(widths[line]);
        for (std::uint32_t b = 0; b < widths[line]; ++b)
            out.delays[line][b] =
                static_cast<std::uint64_t>(delayOf({static_cast<std::uint32_t>(line), b}));
    }
    // The checks on the delayed signals (31.9.1): every check but the skew
    // checks reads the delayed signal of a terminal with a delayed bit, and
    // its limits move with the delays. For a vector, each limit is the
    // smallest among its pairs of bits; a limit that a shift makes 0 or less
    // is 0, with a warning.
    out.rows.resize(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        auto& row = out.rows[i];
        const auto kind = checks[i].kind;
        row.limits[0] = limits[i][0];
        row.limits[1] = limits[i][1];
        if (narrow[i] || skew(kind)) continue;
        const bool single = kind == TimingCheckKind::Width || kind == TimingCheckKind::Period;
        const auto move = [&](const std::vector<Bit>& terminal, std::uint32_t line, bool& delayed) {
            std::uint64_t smallest = UINT64_MAX;
            for (const auto& bit : terminal)
                smallest = std::min(smallest, static_cast<std::uint64_t>(delayOf(bit)));
            delayed = line != kNoDelayLine && std::ranges::any_of(terminal, [&](const Bit& bit) {
                          return delayOf(bit) != 0;
                      });
            return smallest;
        };
        const auto reference = referenceBits(i);
        row.referenceDelay = move(reference, checks[i].referenceLine, row.delayedReference);
        if (single) {
            row.dataDelay = row.referenceDelay;
            continue;
        }
        const auto data = dataBits(i);
        row.dataDelay = move(data, checks[i].dataLine, row.delayedData);
        const auto roles = limitRoles(kind);
        for (int role = 0; role < 2; ++role) {
            const auto k = roles[static_cast<std::size_t>(role)];
            if (k < 0) continue;
            auto& limit = row.limits[k];
            std::optional<std::int64_t> smallest;
            bool shiftedLow = false;
            for (const auto& r : reference)
                for (const auto& x : data) {
                    // B + d(r) - d(x), or A - d(r) + d(x).
                    const auto shift =
                        role == 0 ? delayOf(r) - delayOf(x) : delayOf(x) - delayOf(r);
                    std::int64_t value = 0;
                    if (__builtin_add_overflow(limit, shift, &value))
                        throw Failure{NegativeTimingError::AdjustedPastLargestTime, i};
                    if (!smallest || value < *smallest) smallest = value;
                    shiftedLow = shiftedLow || (shift != 0 && value <= 0);
                }
            if (!smallest) continue;
            if (shiftedLow && *smallest <= 0) {
                limit = 0;
                out.warnings.push_back({i, static_cast<std::uint8_t>(k), true});
            } else {
                limit = *smallest;
            }
        }
    }
    return out;
}
}  // namespace

NegativeTimingResult solveNegativeTiming(std::span<const NegativeTimingCheck> checks,
                                         std::span<const std::uint32_t> lineWidths) noexcept {
    try {
        return solve(checks, lineWidths);
    } catch (const Failure& failure) {
        NegativeTimingResult out;
        out.error = failure.error;
        out.check = failure.check;
        return out;
    } catch (const std::bad_alloc&) {
        return outOfMemory();
    } catch (const std::length_error&) {
        return outOfMemory();
    }
}

std::string negativeTimingWarningText(TimingCheckKind kind, const NegativeTimingWarning& warning) {
    const auto task = std::string(timingCheckTaskName(kind));
    const auto limit = limitName(kind, warning.limit);
    if (warning.shifted)
        return "the delayed signals make the " + limit + " of " + task +
               " 0 or less; used as 0 [kirima-negative-timing-limit]";
    return "negative limits of the timing checks of this instance have no delays that meet "
           "them; " +
           limit + " of " + task + " used as 0 [kirima-negative-timing-limit]";
}

std::string_view negativeTimingErrorText(NegativeTimingError error) noexcept {
    switch (error) {
        case NegativeTimingError::None: return {};
        case NegativeTimingError::LimitPastLargestTime:
            return "negative timing-check limit past the largest time";
        case NegativeTimingError::DelaysPastLargestTime:
            return "negative timing-check limits whose delays pass the largest time";
        case NegativeTimingError::AdjustedPastLargestTime:
            return "timing-check limit past the largest time after its delays";
        case NegativeTimingError::OutOfMemory: return "out of memory";
    }
    return {};
}

}  // namespace kirimasim::kernel
