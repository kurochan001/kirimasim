// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The timing checks of IEEE 1800-2023 31.3 and 31.4 (P6 M3; the readings
// are UNSPECIFIED_BEHAVIOR.md O8 to O11). The kernel records the changes of
// the checks' terminals and evaluates them in the Pre-Postponed region of
// the same time slot.
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/store.h"

namespace kirimasim::kernel {

enum class TimingCheckKind : std::uint8_t {
    Setup,
    Hold,
    SetupHold,
    Removal,
    Recovery,
    RecRem,
    Skew,
    TimeSkew,
    FullSkew,
    Period,
    Width,
    NoChange
};

/// The number of limits of a check (31.3, 31.4; VPI_SPEC.md, "Module paths,
/// timing checks and their delays"): two for `$setuphold`, `$recrem`,
/// `$fullskew` and `$nochange` (whose two are its offsets), one for the
/// others; the threshold of `$width` is not a limit.
constexpr unsigned timingCheckLimitCount(TimingCheckKind kind) noexcept {
    return kind == TimingCheckKind::SetupHold || kind == TimingCheckKind::RecRem ||
                   kind == TimingCheckKind::FullSkew || kind == TimingCheckKind::NoChange
               ? 2
               : 1;
}

/// The name of a check's task, as the source writes it.
constexpr std::string_view timingCheckTaskName(TimingCheckKind kind) noexcept {
    switch (kind) {
        case TimingCheckKind::Setup: return "$setup";
        case TimingCheckKind::Hold: return "$hold";
        case TimingCheckKind::SetupHold: return "$setuphold";
        case TimingCheckKind::Removal: return "$removal";
        case TimingCheckKind::Recovery: return "$recovery";
        case TimingCheckKind::RecRem: return "$recrem";
        case TimingCheckKind::Skew: return "$skew";
        case TimingCheckKind::TimeSkew: return "$timeskew";
        case TimingCheckKind::FullSkew: return "$fullskew";
        case TimingCheckKind::Period: return "$period";
        case TimingCheckKind::Width: return "$width";
        case TimingCheckKind::NoChange: return "$nochange";
    }
    return "?";
}

inline constexpr std::uint32_t kNoTimingCondition = UINT32_MAX;
inline constexpr std::uint32_t kNoDelayLine = UINT32_MAX;
inline constexpr std::uint32_t kNoTimingGroup = UINT32_MAX;

/// The transitions of 31.5 as bits: 01, 0x, 10, 1x, x0 and x1 are 1, 2, 4,
/// 8, 16 and 32.
inline constexpr std::uint8_t kTimingEdge01 = 1, kTimingEdge0x = 2, kTimingEdge10 = 4,
                              kTimingEdge1x = 8, kTimingEdgeX0 = 16, kTimingEdgeX1 = 32;

/// The transition between two logic values (0, 1, 2 for z, 3 for x) as a
/// bit, z counted as x; 0 when there is none (no change, or x to z).
inline std::uint8_t timingTransition(unsigned from, unsigned to) noexcept {
    const unsigned a = from >= 2 ? 2U : from, b = to >= 2 ? 2U : to;
    if (a == b) return 0;
    if (a == 0) return b == 1 ? kTimingEdge01 : kTimingEdge0x;
    if (a == 1) return b == 0 ? kTimingEdge10 : kTimingEdge1x;
    return b == 0 ? kTimingEdgeX0 : kTimingEdgeX1;
}

/// Each transition reversed: the opposite edge of `$width` and `$nochange`.
inline std::uint8_t reversedTimingEdges(std::uint8_t edges) noexcept {
    std::uint8_t out = 0;
    if ((edges & kTimingEdge01) != 0) out |= kTimingEdge10;
    if ((edges & kTimingEdge10) != 0) out |= kTimingEdge01;
    if ((edges & kTimingEdge0x) != 0) out |= kTimingEdgeX0;
    if ((edges & kTimingEdgeX0) != 0) out |= kTimingEdge0x;
    if ((edges & kTimingEdge1x) != 0) out |= kTimingEdgeX1;
    if ((edges & kTimingEdgeX1) != 0) out |= kTimingEdge1x;
    return out;
}

/// One event of a check. `edges` 0 matches any change of any bit; else the
/// least significant bit's transition must be one of them (9.4.2). With a
/// condition, the values of its least significant bit that enable the
/// event are the bits 0, 1, 2 (z) and 3 (x) of `enable` (31.7).
struct TimingCheckEventSpec {
    SlotBits terminal{};
    std::uint8_t edges = 0;
    std::uint32_t condition = kNoTimingCondition;
    std::uint8_t enable = 0;
};

/// One check. `limits` are global ticks: the limits in the order of the
/// check's arguments, or `$nochange`'s start and end offsets (the start may
/// be negative).
struct TimingCheckSpec {
    TimingCheckKind kind = TimingCheckKind::Setup;
    TimingCheckEventSpec reference;
    TimingCheckEventSpec data;  ///< Unused by `$width` and `$period`.
    std::int64_t limits[2] = {0, 0};
    std::uint64_t threshold = 0;
    bool eventBased = false;
    bool remainActive = false;
    /// The timestamp and timecheck conditions of `$setuphold` and `$recrem`
    /// (31.9.2), as an event's `condition` and `enable`. In each part the
    /// timestamp condition enables the event that comes first (the data
    /// event of setup and removal, the reference event of hold and
    /// recovery) and the timecheck condition the one that comes second.
    std::uint32_t timestampCondition = kNoTimingCondition;
    std::uint8_t timestampEnable = 0;
    std::uint32_t timecheckCondition = kNoTimingCondition;
    std::uint8_t timecheckEnable = 0;
    bool hasNotifier = false;
    SlotBits notifier{};  ///< One bit of a variable.
    /// The delays of the delayed signals that the terminals name, in ticks
    /// (31.9.1, P6 M4); the limits are then the adjusted ones. Reports give
    /// the original times and limits. 0 for the skew checks; `$width` and
    /// `$period` have equal ones.
    std::uint64_t referenceDelay = 0;
    std::uint64_t dataDelay = 0;
    /// With negative timing checks (P6 M6 step 2b): the delay lines of the
    /// terminals' nets, and the group of checks whose O14 the kernel solves
    /// together, those of one instance. A check with a line has a group,
    /// and a `$setuphold` or `$recrem` in a group has both lines; the skew
    /// checks have none. The solve gives a grouped check its limits in
    /// force, its delays and the terminal each event reads, the original or
    /// the line's delayed signal; `limits` are then the limits as written.
    std::uint32_t referenceLine = kNoDelayLine;
    std::uint32_t dataLine = kNoDelayLine;
    std::uint32_t group = kNoTimingGroup;
};

/// The delayed signal of a net that a `$setuphold` or `$recrem` of its
/// instance names, with negative timing checks (31.9.1, UNSPECIFIED_BEHAVIOR
/// O14; P6 M6 step 2b). Each slot has one element. `original` is the net's
/// storage. The design updates `queue`, a private variable of the same
/// layout, with a nonblocking update of each bit after the delay that
/// `delays` holds for it, 64 two-state bits per bit from bit 0; `mask` has
/// one two-state bit per bit, 1 when its delay is not 0; `delayed` takes
/// each bit from `queue` where the mask has 1 and from `original` elsewhere.
/// The kernel writes `delays` and `mask` from its solve.
struct DelayLineSpec {
    SlotId original{0};
    SlotId queue{0};
    SlotId delays{0};
    SlotId mask{0};
    SlotId delayed{0};
};

/// One check as the solve of O14 sees it: its limits as written, and the
/// bits of each terminal on its delay line (a terminal on no line reads
/// bits whose delays are 0).
struct NegativeTimingCheck {
    TimingCheckKind kind = TimingCheckKind::Setup;
    std::int64_t limits[2] = {0, 0};
    std::uint32_t referenceLine = kNoDelayLine;
    std::uint32_t referenceLsb = 0;
    std::uint32_t referenceWidth = 1;
    std::uint32_t dataLine = kNoDelayLine;
    std::uint32_t dataLsb = 0;
    std::uint32_t dataWidth = 1;
};

/// A limit that the solve uses as 0: no delays meet the joined checks'
/// negative limits, or the delays make an adjusted limit 0 or less.
struct NegativeTimingWarning {
    std::uint32_t check = 0;
    std::uint8_t limit = 0;
    bool shifted = false;
};

enum class NegativeTimingError : std::uint8_t {
    None,
    LimitPastLargestTime,     ///< 1 less a negative limit
    DelaysPastLargestTime,    ///< a longest path
    AdjustedPastLargestTime,  ///< a limit moved by its delays
    OutOfMemory
};

/// The outcome of a solve: each line's delays bit by bit, and for each
/// check the limits in force, the delays of its two terminals (the least
/// of their bits') and whether each event reads its delayed signal. With an
/// error, `check` names the check and nothing else holds.
struct NegativeTimingResult {
    struct Row {
        std::int64_t limits[2] = {0, 0};
        std::uint64_t referenceDelay = 0;
        std::uint64_t dataDelay = 0;
        bool delayedReference = false;
        bool delayedData = false;
    };
    NegativeTimingError error = NegativeTimingError::None;
    std::uint32_t check = 0;
    std::vector<std::vector<std::uint64_t>> delays;
    std::vector<Row> rows;
    std::vector<NegativeTimingWarning> warnings;
};

/// O14 (31.9.1) for the checks of one instance, whose lines have the
/// widths given: the least non-negative delays with which each
/// `$setuphold` and `$recrem` with a negative limit holds its delayed
/// reference at least one tick inside each end of its window, with the
/// most negative limit of joined checks used as 0 until there are some,
/// and every check but the skew checks moved onto the delayed signals.
NegativeTimingResult solveNegativeTiming(std::span<const NegativeTimingCheck> checks,
                                         std::span<const std::uint32_t> lineWidths) noexcept;

/// The text of a warning, ending with its tag, and of an error.
std::string negativeTimingWarningText(TimingCheckKind kind, const NegativeTimingWarning& warning);
std::string_view negativeTimingErrorText(NegativeTimingError error) noexcept;

/// A solve that failed: the error, and the check (the scheduler's index).
struct NegativeTimingFailure {
    NegativeTimingError error = NegativeTimingError::None;
    std::uint32_t check = 0;
};

/// Called for each warning of a solve, with the check's index. The
/// observer must not throw, reenter or mutate the scheduler.
struct NegativeTimingHook {
    void (*fn)(void*, const NegativeTimingWarning&) noexcept = nullptr;
    void* frame = nullptr;
};

/// The part of `$setuphold` or `$recrem` a violation names, or the whole.
enum class TimingPart : std::uint8_t { Whole, Setup, Hold, Removal, Recovery };

/// One violation. `referenceTime` and `dataTime` are the times of the two
/// events: for `$width` and `$period` the first and the second edge, for
/// `$nochange` the leading edge and the data. `expired` marks a skew window
/// that closed at `dataTime` (or `referenceTime`, when `dataFirst`) without
/// its timecheck event. With delayed signals (31.9.1) the times are those
/// of the original events and `limit` is in their terms; `shift` is the
/// reference's delay less the data's, by which an adjusted limit for data
/// before the reference exceeds the original and one for data after it
/// falls short of it. For `$nochange`, `limit` is the start offset and
/// `end` the end offset, both as they were when the data event came.
struct TimingViolation {
    std::uint32_t check = 0;
    TimingPart part = TimingPart::Whole;
    std::uint64_t referenceTime = 0;
    std::uint64_t dataTime = 0;
    bool expired = false;
    bool dataFirst = false;
    std::int64_t limit = 0;
    std::int64_t shift = 0;
    std::int64_t end = 0;
};

/// Called for each violation, before the notifier toggles. The observer
/// must not throw, reenter or mutate this scheduler or its Context.
struct TimingViolationHook {
    void (*fn)(void*, const TimingViolation&) noexcept = nullptr;
    void* frame = nullptr;
};

}  // namespace kirimasim::kernel
