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

inline constexpr std::uint32_t kNoTimingCondition = UINT32_MAX;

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
