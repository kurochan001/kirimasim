// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Negative timing checks (P6 M4, docs/notes/p6-negative-limits-proposal.md,
// UNSPECIFIED_BEHAVIOR.md O14): the kernel's reports in the original terms,
// the rows that the kernel and the SIR verifier refuse, and the rows the
// front makes. P6 M6 step 2b (SCHEDULER_SPEC.md P6 M6): the kernel's solve
// of O14, its delay lines, and its solve again when a limit is written.
// Written from the proposals, not from the implementation.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/timing_check.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/verified.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;
namespace f = kirimasim::front;

// A reference and a data bit, written by a script at given times; the
// check's violations are recorded as the hook sees them.
struct Bench {
    k::Context ctx;
    k::SlotId r, x;
    std::vector<k::TimingViolation> seen;
    struct Change {
        std::uint64_t time;
        bool reference;
        unsigned value;
        // P6 M7: a write of the check's limits, as vpi_put_delays makes it,
        // in place of a change; `count` limits.
        unsigned count = 0;
        std::array<std::int64_t, 2> limits{};
    };
    std::vector<k::StrengthError> written;
    std::vector<Change> changes;
    std::size_t next = 0;
    k::ProcessId process;
    Bench() {
        r = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        x = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
    }
    static void record(void* raw, const k::TimingViolation& v) noexcept {
        try {
            static_cast<Bench*>(raw)->seen.push_back(v);
        } catch (...) {
            // No allocation exception can cross a native observer callback.
            std::terminate();
        }
    }
    static kirima_status run(kirima_context*, void* raw) {
        auto& self = *static_cast<Bench*>(raw);
        auto& sched = self.ctx.scheduler();
        while (self.next < self.changes.size()) {
            const auto change = self.changes[self.next];
            if (sched.time() < change.time) {
                sched.waitDelay(self.process, change.time - sched.time());
                return static_cast<kirima_status>(k::Status::Waiting);
            }
            ++self.next;
            if (change.count != 0) {
                self.written.push_back(
                    sched.writeTimingCheckLimits(0, change.limits, change.count));
                continue;
            }
            const std::uint64_t words[2] = {change.value, 0};
            sched.write({change.reference ? self.r : self.x, 0, 0, 1}, words);
        }
        return static_cast<kirima_status>(k::Status::Done);
    }
    k::TimingCheckSpec spec(k::TimingCheckKind kind, std::int64_t first, std::int64_t second) {
        k::TimingCheckSpec c;
        c.kind = kind;
        c.reference.terminal = {r, 0, 0, 1};
        c.reference.edges = k::kTimingEdge01 | k::kTimingEdge0x | k::kTimingEdgeX1;  // posedge
        c.data.terminal = {x, 0, 0, 1};
        c.limits[0] = first;
        c.limits[1] = second;
        return c;
    }
    bool configure(const k::TimingCheckSpec& c) {
        return ctx.scheduler().configureTimingChecks({&c, 1}, {}, {&record, this});
    }
    void play(std::vector<Change> script) {
        changes = std::move(script);
        process = ctx.scheduler().addProcess(&run, this, k::Group::Active);
        ctx.scheduler().start(process);
        EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    }
};

// $setuphold(posedge r, x, -4, 9) with d(r) = 5 and d(x) = 0: the check on
// the delayed signals has setup 1 and hold 4 (section 4). The delayed
// reference rises at 105; x changes at 107 (original 107): hold, reported
// at the original reference time 100 with the hold limit as written.
TEST(TimingCheckDelays, HoldReportsTheOriginalTimesAndTheWrittenLimit) {
    Bench b;
    auto c = b.spec(k::TimingCheckKind::SetupHold, 1, 4);
    c.referenceDelay = 5;
    ASSERT_TRUE(b.configure(c));
    // x at 104 is outside (4, 9) around 100: delayed, 1 before 105, not
    // under the setup limit 1.
    b.play({{104, false, 1}, {105, true, 1}, {107, false, 0}});
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_EQ(b.seen[0].part, k::TimingPart::Hold);
    EXPECT_EQ(b.seen[0].referenceTime, 100U);
    EXPECT_EQ(b.seen[0].dataTime, 107U);
    EXPECT_EQ(b.seen[0].limit, 9);
    EXPECT_EQ(b.seen[0].shift, 5);
}

// $setuphold(posedge r, x, 9, -4) with d(r) = 0 and d(x) = 5: setup 4 and
// hold 1 on the delayed signals. x at 94 (delayed 99) is inside (-9, -4)
// around 100: setup, reported at 94 with the setup limit as written.
TEST(TimingCheckDelays, SetupReportsTheOriginalTimesAndTheWrittenLimit) {
    Bench b;
    auto c = b.spec(k::TimingCheckKind::SetupHold, 4, 1);
    c.dataDelay = 5;
    ASSERT_TRUE(b.configure(c));
    b.play({{99, false, 1}, {100, true, 1}});
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_EQ(b.seen[0].part, k::TimingPart::Setup);
    EXPECT_EQ(b.seen[0].referenceTime, 100U);
    EXPECT_EQ(b.seen[0].dataTime, 94U);
    EXPECT_EQ(b.seen[0].limit, 9);
    EXPECT_EQ(b.seen[0].shift, -5);
}

// P6 M7 step 4 (VPI_SPEC.md, "Module paths, timing checks and their
// delays"): a write takes as many limits as the check has, each not below
// 0 but the start offset of $nochange, and a refused write changes nothing.
TEST(TimingCheckLimitWrites, RefusesWhatNoCheckTakes) {
    using E = k::StrengthError;
    Bench b;
    const std::array<k::TimingCheckSpec, 2> specs{b.spec(k::TimingCheckKind::Setup, 4, 0),
                                                  b.spec(k::TimingCheckKind::NoChange, 1, 2)};
    ASSERT_TRUE(b.ctx.scheduler().configureTimingChecks(specs, {}, {&Bench::record, &b}));
    auto& sched = b.ctx.scheduler();
    EXPECT_EQ(sched.writeTimingCheckLimits(2, {1, 0}, 1), E::InvalidTarget);
    EXPECT_EQ(sched.writeTimingCheckLimits(0, {1, 1}, 2), E::InvalidShape);
    EXPECT_EQ(sched.writeTimingCheckLimits(1, {1, 1}, 1), E::InvalidShape);
    EXPECT_EQ(sched.writeTimingCheckLimits(0, {-1, 0}, 1), E::InvalidValue);
    EXPECT_EQ(sched.writeTimingCheckLimits(1, {1, -1}, 2), E::InvalidValue);
    EXPECT_EQ(sched.writeTimingCheckLimits(1, {-3, 5}, 2), E::None);
    // x at 97, r at 100: 3 is under the limit 4 that the refused writes kept.
    b.play({{97, false, 1}, {100, true, 1}});
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_EQ(b.seen[0].check, 0U);
    EXPECT_EQ(b.seen[0].limit, 4);
}

// P6 M6 (docs/notes/p6-sdf-proposal.md section 7): SDF reads a check's
// limits back, so that an item that sets one limit keeps the other. Reading
// gives the limits in force: those configured, then those written; a refused
// write leaves them; a check that is not there gives none.
TEST(TimingCheckLimitWrites, ReadingGivesTheLimitsInForce) {
    using Limits = std::array<std::int64_t, 2>;
    Bench b;
    const std::array<k::TimingCheckSpec, 2> specs{b.spec(k::TimingCheckKind::SetupHold, 4, 6),
                                                  b.spec(k::TimingCheckKind::NoChange, 1, 2)};
    ASSERT_TRUE(b.ctx.scheduler().configureTimingChecks(specs, {}, {&Bench::record, &b}));
    auto& sched = b.ctx.scheduler();
    EXPECT_EQ(sched.timingCheckLimits(0).value_or(Limits{}), (Limits{4, 6}));
    EXPECT_EQ(sched.timingCheckLimits(1).value_or(Limits{}), (Limits{1, 2}));
    EXPECT_FALSE(sched.timingCheckLimits(2).has_value());
    EXPECT_EQ(sched.writeTimingCheckLimits(0, {7, 6}, 2), k::StrengthError::None);
    EXPECT_EQ(sched.writeTimingCheckLimits(1, {-3, -1}, 2), k::StrengthError::InvalidValue);
    EXPECT_EQ(sched.timingCheckLimits(0).value_or(Limits{}), (Limits{7, 6}));
    EXPECT_EQ(sched.timingCheckLimits(1).value_or(Limits{}), (Limits{1, 2}));
}

// An event is compared with the limits in force when the check evaluates
// it, also when the other event of the pair came before the write: x at 95
// under the limit 10, the limit 2 written at 97, r at 98: 3 is not under 2.
// Then 10 again at 120, and x at 125, r at 130: 5 is under it.
TEST(TimingCheckLimitWrites, ThePairTakesTheLimitInForceAtItsEvaluation) {
    Bench b;
    ASSERT_TRUE(b.configure(b.spec(k::TimingCheckKind::Setup, 10, 0)));
    b.play({{95, false, 1},
            {97, false, 0, 1, {2, 0}},
            {98, true, 1},
            {110, true, 0},
            {120, false, 0, 1, {10, 0}},
            {125, false, 0},
            {130, true, 1}});
    EXPECT_EQ(b.written, (std::vector{k::StrengthError::None, k::StrengthError::None}));
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_EQ(b.seen[0].referenceTime, 130U);
    EXPECT_EQ(b.seen[0].dataTime, 125U);
    EXPECT_EQ(b.seen[0].limit, 10);
}

// $timeskew without event_based: the window that r opens at 20 under the
// limit 5 keeps its close time and limit through the write of 15 at 22; the
// next window, at 60, takes 15, so x at 70 closes it in time.
TEST(TimingCheckLimitWrites, ATimerWindowKeepsTheLimitItOpenedWith) {
    Bench b;
    ASSERT_TRUE(b.configure(b.spec(k::TimingCheckKind::TimeSkew, 5, 0)));
    b.play({{20, true, 1},
            {22, false, 0, 1, {15, 0}},
            {40, true, 0},
            {60, true, 1},
            {70, false, 1},
            {80, true, 0}});
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_TRUE(b.seen[0].expired);
    EXPECT_EQ(b.seen[0].referenceTime, 20U);
    EXPECT_EQ(b.seen[0].dataTime, 25U);
    EXPECT_EQ(b.seen[0].limit, 5);
}

// $nochange(posedge r, x, 2, 3): r rises at 20 and falls at 25; the end
// offset written at 26 is 10, so x at 30 is inside (18, 25 + 10), reported
// with the offsets in force then. Under the old end, 3, it is not.
TEST(TimingCheckLimitWrites, TheEndOfANoChangeWindowIsTheOffsetAtTheDataEvent) {
    Bench b;
    ASSERT_TRUE(b.configure(b.spec(k::TimingCheckKind::NoChange, 2, 3)));
    b.play({{20, true, 1}, {25, true, 0}, {26, false, 0, 2, {0, 10}}, {30, false, 1}});
    ASSERT_EQ(b.seen.size(), 1U);
    EXPECT_EQ(b.seen[0].referenceTime, 20U);
    EXPECT_EQ(b.seen[0].dataTime, 30U);
    EXPECT_EQ(b.seen[0].limit, 0);
    EXPECT_EQ(b.seen[0].end, 10);
}

// $recrem: removal is the limit for data before the reference, recovery
// the one after it; a single-limit check takes its role from its kind.
TEST(TimingCheckDelays, EachPartAndKindShiftsItsOwnLimit) {
    {
        Bench b;  // $recrem(posedge r, x, recovery -4, removal 9), d(x) = 5
        auto c = b.spec(k::TimingCheckKind::RecRem, 1, 4);
        c.dataDelay = 5;
        ASSERT_TRUE(b.configure(c));
        b.play({{99, false, 1}, {100, true, 1}});
        ASSERT_EQ(b.seen.size(), 1U);
        EXPECT_EQ(b.seen[0].part, k::TimingPart::Removal);
        EXPECT_EQ(b.seen[0].limit, 9);
    }
    {
        Bench b;  // an adjusted hold of 5 with d(r) = 2: written as 7
        auto c = b.spec(k::TimingCheckKind::Hold, 5, 0);
        c.referenceDelay = 2;
        c.dataDelay = 0;
        ASSERT_TRUE(b.configure(c));
        b.play({{100, true, 1}, {103, false, 1}});
        ASSERT_EQ(b.seen.size(), 1U);
        EXPECT_EQ(b.seen[0].referenceTime, 98U);
        EXPECT_EQ(b.seen[0].limit, 7);
    }
    {
        Bench b;  // $width reads one signal: its limit does not move
        auto c = b.spec(k::TimingCheckKind::Width, 10, 0);
        c.data = {};
        c.referenceDelay = c.dataDelay = 3;
        ASSERT_TRUE(b.configure(c));
        b.play({{100, true, 1}, {104, true, 0}});
        ASSERT_EQ(b.seen.size(), 1U);
        EXPECT_EQ(b.seen[0].referenceTime, 97U);
        EXPECT_EQ(b.seen[0].dataTime, 101U);
        EXPECT_EQ(b.seen[0].limit, 10);
        EXPECT_EQ(b.seen[0].shift, 0);
    }
}

// P6 M6 step 2b: the solve of O14 (31.9.1), as the proposal of M4 gives it
// (section 4). The checks of kCell below: r is line 0, x line 1, and $skew
// reads y, which has no line.
TEST(NegativeTimingSolve, TheCheckOnTheDelayedSignalsOfTheProposal) {
    using K = k::TimingCheckKind;
    std::array<k::NegativeTimingCheck, 3> checks{};
    checks[0] = {K::SetupHold, {-4, 9}, 0, 0, 1, 1, 0, 1};
    checks[1] = {K::Skew, {3, 0}};
    checks[2] = {K::Width, {7, 0}, 0, 0, 1};
    const std::array<std::uint32_t, 2> widths{1, 1};
    const auto out = k::solveNegativeTiming(checks, widths);
    ASSERT_EQ(out.error, k::NegativeTimingError::None);
    EXPECT_TRUE(out.warnings.empty());
    ASSERT_EQ(out.delays.size(), 2U);
    EXPECT_EQ(out.delays[0], (std::vector<std::uint64_t>{5}));  // d(r)
    EXPECT_EQ(out.delays[1], (std::vector<std::uint64_t>{0}));  // d(x)
    ASSERT_EQ(out.rows.size(), 3U);
    // Setup -4 + 5 = 1 and hold 9 - 5 = 4, on the delayed reference.
    EXPECT_EQ(out.rows[0].limits[0], 1);
    EXPECT_EQ(out.rows[0].limits[1], 4);
    EXPECT_EQ(out.rows[0].referenceDelay, 5U);
    EXPECT_EQ(out.rows[0].dataDelay, 0U);
    EXPECT_TRUE(out.rows[0].delayedReference);
    EXPECT_FALSE(out.rows[0].delayedData);
    // The skew checks read the originals.
    EXPECT_EQ(out.rows[1].limits[0], 3);
    EXPECT_FALSE(out.rows[1].delayedReference);
    EXPECT_EQ(out.rows[1].referenceDelay, 0U);
    // $width reads one signal, delayed as a whole: its limit does not move.
    EXPECT_EQ(out.rows[2].limits[0], 7);
    EXPECT_EQ(out.rows[2].referenceDelay, 5U);
    EXPECT_EQ(out.rows[2].dataDelay, 5U);
    EXPECT_TRUE(out.rows[2].delayedReference);
}

// Joined checks with no delays that meet them: the most negative limit
// becomes 0, the first check's on a tie, and the delays are solved again;
// a limit that the delays then make 0 or less is 0, with its own warning.
TEST(NegativeTimingSolve, ALimitIsUsedAsZeroWhenNoDelaysMeetTheJoinedChecks) {
    using K = k::TimingCheckKind;
    const std::array<k::NegativeTimingCheck, 2> checks{
        k::NegativeTimingCheck{K::SetupHold, {-4, 9}, 0, 0, 1, 1, 0, 1},
        k::NegativeTimingCheck{K::SetupHold, {9, -4}, 0, 0, 1, 1, 0, 1}};
    const std::array<std::uint32_t, 2> widths{1, 1};
    const auto out = k::solveNegativeTiming(checks, widths);
    ASSERT_EQ(out.error, k::NegativeTimingError::None);
    ASSERT_EQ(out.warnings.size(), 2U);
    EXPECT_EQ(out.warnings[0].check, 0U);
    EXPECT_EQ(out.warnings[0].limit, 0U);
    EXPECT_FALSE(out.warnings[0].shifted);
    EXPECT_EQ(out.warnings[1].check, 0U);
    EXPECT_EQ(out.warnings[1].limit, 0U);
    EXPECT_TRUE(out.warnings[1].shifted);
    // With the setup limit of check 0 as 0, check 1 alone: d(x) = 5.
    EXPECT_EQ(out.delays[0], (std::vector<std::uint64_t>{0}));
    EXPECT_EQ(out.delays[1], (std::vector<std::uint64_t>{5}));
    EXPECT_EQ(out.rows[0].limits[0], 0);
    EXPECT_EQ(out.rows[0].limits[1], 14);
    EXPECT_EQ(out.rows[1].limits[0], 4);
    EXPECT_EQ(out.rows[1].limits[1], 1);
    EXPECT_EQ(k::negativeTimingWarningText(K::SetupHold, out.warnings[0]),
              "negative limits of the timing checks of this instance have no delays that meet "
              "them; setup limit of $setuphold used as 0 [kirima-negative-timing-limit]");
    EXPECT_EQ(k::negativeTimingWarningText(K::RecRem, {0, 1, true}),
              "the delayed signals make the removal limit of $recrem 0 or less; used as 0 "
              "[kirima-negative-timing-limit]");
}

// A window narrower than two ticks never reports and asks for no delays;
// for a vector, each limit is the smallest over its pairs of bits.
TEST(NegativeTimingSolve, NarrowWindowsAndVectors) {
    using K = k::TimingCheckKind;
    {
        const std::array<k::NegativeTimingCheck, 1> checks{
            k::NegativeTimingCheck{K::SetupHold, {-3, 4}, 0, 0, 1, 1, 0, 1}};
        const std::array<std::uint32_t, 2> widths{1, 1};
        const auto out = k::solveNegativeTiming(checks, widths);
        ASSERT_EQ(out.error, k::NegativeTimingError::None);
        EXPECT_TRUE(out.warnings.empty());
        EXPECT_EQ(out.delays[0], (std::vector<std::uint64_t>{0}));
        EXPECT_EQ(out.rows[0].limits[0], 0);
        EXPECT_EQ(out.rows[0].limits[1], 0);
    }
    // r is line 0, x[1:0] line 1: x[0] after r by -4, x[1] before it by
    // -4, give d(r) = 5, d(x[0]) = 0 and d(x[1]) = 10. $setuphold(posedge
    // r, x, 8, 8) then has setup min(8 + 5, 8 - 5) and hold min(8 - 5, 8 + 5).
    const std::array<k::NegativeTimingCheck, 3> checks{
        k::NegativeTimingCheck{K::SetupHold, {-4, 9}, 0, 0, 1, 1, 0, 1},
        k::NegativeTimingCheck{K::SetupHold, {9, -4}, 0, 0, 1, 1, 1, 1},
        k::NegativeTimingCheck{K::SetupHold, {8, 8}, 0, 0, 1, 1, 0, 2}};
    const std::array<std::uint32_t, 2> widths{1, 2};
    const auto out = k::solveNegativeTiming(checks, widths);
    ASSERT_EQ(out.error, k::NegativeTimingError::None);
    EXPECT_TRUE(out.warnings.empty());
    EXPECT_EQ(out.delays[0], (std::vector<std::uint64_t>{5}));
    EXPECT_EQ(out.delays[1], (std::vector<std::uint64_t>{0, 10}));
    EXPECT_EQ(out.rows[2].limits[0], 3);
    EXPECT_EQ(out.rows[2].limits[1], 3);
    EXPECT_EQ(out.rows[2].dataDelay, 0U);  // the least of its bits'
    EXPECT_TRUE(out.rows[2].delayedData);
}

TEST(NegativeTimingSolve, DelaysAndLimitsPastTheLargestTimeAreErrors) {
    using K = k::TimingCheckKind;
    constexpr std::int64_t half = std::int64_t{1} << 62;
    const std::array<std::uint32_t, 3> widths{1, 1, 1};
    // d(r) >= d(x) + 2^62 + 1 and d(x2) >= d(r) + 2^62 + 1.
    const std::array<k::NegativeTimingCheck, 2> chain{
        k::NegativeTimingCheck{K::SetupHold, {-half, half + 10}, 0, 0, 1, 1, 0, 1},
        k::NegativeTimingCheck{K::SetupHold, {half + 10, -half}, 0, 0, 1, 2, 0, 1}};
    const auto past = k::solveNegativeTiming(chain, widths);
    EXPECT_EQ(past.error, k::NegativeTimingError::DelaysPastLargestTime);
    EXPECT_EQ(past.check, 1U);
    EXPECT_EQ(k::negativeTimingErrorText(past.error),
              "negative timing-check limits whose delays pass the largest time");
    // d(r) = 5 moves the setup limit of the second check past the largest.
    const std::array<k::NegativeTimingCheck, 2> moved{
        k::NegativeTimingCheck{K::SetupHold, {-4, 9}, 0, 0, 1, 1, 0, 1},
        k::NegativeTimingCheck{
            K::SetupHold, {std::numeric_limits<std::int64_t>::max(), 0}, 0, 0, 1, 1, 0, 1}};
    const auto adjusted = k::solveNegativeTiming(moved, widths);
    EXPECT_EQ(adjusted.error, k::NegativeTimingError::AdjustedPastLargestTime);
    EXPECT_EQ(adjusted.check, 1U);
}

// The scheduler's delay lines: the delays and the mask that the solve at
// the start of the run writes, the delayed reference that the check reads,
// and the solve again when a limit is written.
struct Lines : Bench {
    std::array<k::DelayLineSpec, 2> lines{};
    std::vector<k::NegativeTimingWarning> warned;
    Lines() {
        for (unsigned i = 0; i < 2; ++i) {
            auto& line = lines[i];
            line.original = i == 0 ? r : x;
            line.queue = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
            line.delays = ctx.store().add(k::Domain::Two, 64, 1, k::Init::Zero);
            line.mask = ctx.store().add(k::Domain::Two, 1, 1, k::Init::Zero);
            line.delayed = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        }
    }
    static void warn(void* raw, const k::NegativeTimingWarning& w) noexcept {
        try {
            static_cast<Lines*>(raw)->warned.push_back(w);
        } catch (...) {
            std::terminate();
        }
    }
    k::TimingCheckSpec lined(std::int64_t first, std::int64_t second) {
        auto c = spec(k::TimingCheckKind::SetupHold, first, second);
        c.referenceLine = 0;
        c.dataLine = 1;
        c.group = 0;
        return c;
    }
    bool configure(std::span<const k::TimingCheckSpec> checks) {
        return ctx.scheduler().configureTimingChecks(checks, {}, {&record, this}, lines,
                                                     {&warn, this});
    }
    std::uint64_t word(k::SlotId slot) { return ctx.store().element(slot, 0)[0]; }
    // A script of writes of one bit to any slot.
    struct Write {
        std::uint64_t time;
        k::SlotId slot;
        unsigned value;
    };
    std::vector<Write> writes;
    static kirima_status step(kirima_context*, void* raw) {
        auto& self = *static_cast<Lines*>(raw);
        auto& sched = self.ctx.scheduler();
        while (self.next < self.writes.size()) {
            const auto w = self.writes[self.next];
            if (sched.time() < w.time) {
                sched.waitDelay(self.process, w.time - sched.time());
                return static_cast<kirima_status>(k::Status::Waiting);
            }
            ++self.next;
            const std::uint64_t words[2] = {w.value, 0};
            sched.write({w.slot, 0, 0, 1}, words);
        }
        return static_cast<kirima_status>(k::Status::Done);
    }
    void drive(std::vector<Write> script) {
        writes = std::move(script);
        process = ctx.scheduler().addProcess(&step, this, k::Group::Active);
        ctx.scheduler().start(process);
        EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    }
};

TEST(NegativeTimingLines, TheStartOfTheRunSolvesAndTheCheckReadsTheDelayedSignal) {
    Lines b;
    const std::array<k::TimingCheckSpec, 2> checks{b.lined(-4, 9), b.lined(2, 3)};
    ASSERT_TRUE(b.configure(checks));
    auto& sched = b.ctx.scheduler();
    EXPECT_EQ(sched.startNegativeTiming().error, k::NegativeTimingError::None);
    EXPECT_EQ(b.word(b.lines[0].delays), 5U);
    EXPECT_EQ(b.word(b.lines[0].mask), 1U);
    EXPECT_EQ(b.word(b.lines[1].delays), 0U);
    EXPECT_EQ(b.word(b.lines[1].mask), 0U);
    // The second check's hold, 3 - 5, is used as 0.
    ASSERT_EQ(b.warned.size(), 1U);
    EXPECT_EQ(b.warned[0].check, 1U);
    EXPECT_EQ(b.warned[0].limit, 1U);
    EXPECT_TRUE(b.warned[0].shifted);
    // Reading gives the limits as written.
    using Limits = std::array<std::int64_t, 2>;
    EXPECT_EQ(sched.timingCheckLimits(0).value_or(Limits{}), (Limits{-4, 9}));
    EXPECT_TRUE(sched.timingCheckSolved(0));
    // The delayed reference rises at 105 for r at 100 (the line's processes
    // are the design's; the script writes the delayed signal in their
    // place). x at 104 is under the second check's setup, 2 + 5, and x at
    // 107 under the first's hold, 9 - 5; both are reported in the original
    // terms, with the limits as written. The original r is no event of the
    // checks.
    b.drive({{100, b.r, 1}, {104, b.x, 1}, {105, b.lines[0].delayed, 1}, {107, b.x, 0}});
    ASSERT_EQ(b.seen.size(), 2U);
    EXPECT_EQ(b.seen[0].check, 1U);
    EXPECT_EQ(b.seen[0].part, k::TimingPart::Setup);
    EXPECT_EQ(b.seen[0].referenceTime, 100U);
    EXPECT_EQ(b.seen[0].dataTime, 104U);
    EXPECT_EQ(b.seen[0].limit, 2);
    EXPECT_EQ(b.seen[1].check, 0U);
    EXPECT_EQ(b.seen[1].part, k::TimingPart::Hold);
    EXPECT_EQ(b.seen[1].referenceTime, 100U);
    EXPECT_EQ(b.seen[1].dataTime, 107U);
    EXPECT_EQ(b.seen[1].limit, 9);
}

TEST(NegativeTimingLines, AWriteSolvesAgainAndARefusedWriteChangesNothing) {
    using Limits = std::array<std::int64_t, 2>;
    Lines b;
    const std::array<k::TimingCheckSpec, 2> checks{b.lined(3, 5), b.lined(2, 3)};
    ASSERT_TRUE(b.configure(checks));
    auto& sched = b.ctx.scheduler();
    EXPECT_EQ(sched.startNegativeTiming().error, k::NegativeTimingError::None);
    EXPECT_EQ(b.word(b.lines[0].mask), 0U);
    EXPECT_TRUE(b.warned.empty());
    // Negative limits are taken by a solved $setuphold, and solved again.
    EXPECT_EQ(sched.writeTimingCheckLimits(0, {-4, 9}, 2), k::StrengthError::None);
    EXPECT_EQ(b.word(b.lines[0].delays), 5U);
    EXPECT_EQ(b.word(b.lines[0].mask), 1U);
    EXPECT_EQ(b.warned.size(), 1U);
    // Delays past the largest time: refused, and nothing changes.
    EXPECT_EQ(sched.writeTimingCheckLimits(1, {std::numeric_limits<std::int64_t>::max(), 3}, 2),
              k::StrengthError::ResourceLimit);
    EXPECT_EQ(sched.timingCheckLimits(1).value_or(Limits{}), (Limits{2, 3}));
    EXPECT_EQ(b.word(b.lines[0].delays), 5U);
    // A write without the solve keeps the delays until the group is solved.
    EXPECT_EQ(sched.writeTimingCheckLimits(0, {3, 5}, 2, false), k::StrengthError::None);
    EXPECT_EQ(b.word(b.lines[0].delays), 5U);
    EXPECT_EQ(sched.solveTimingCheckGroup(0).error, k::NegativeTimingError::None);
    EXPECT_EQ(b.word(b.lines[0].delays), 0U);
    // A check that is in no group takes no negative limit.
    Bench plain;
    ASSERT_TRUE(plain.configure(plain.spec(k::TimingCheckKind::SetupHold, 3, 5)));
    EXPECT_EQ(plain.ctx.scheduler().writeTimingCheckLimits(0, {-4, 9}, 2),
              k::StrengthError::InvalidValue);
}

// During the run, a bit whose delay leaves 0 starts its queue from its
// original's value, and stays on its queue when its delay comes back to 0.
TEST(NegativeTimingLines, ABitThatStartsItsDelayDuringTheRunStartsFromItsOriginal) {
    Lines b;
    const std::array<k::TimingCheckSpec, 1> checks{b.lined(3, 5)};
    ASSERT_TRUE(b.configure(checks));
    ASSERT_EQ(b.ctx.scheduler().startNegativeTiming().error, k::NegativeTimingError::None);
    b.play({{10, true, 1}, {20, false, 0, 2, {-4, 9}}, {30, false, 0, 2, {3, 5}}});
    EXPECT_EQ(b.written, (std::vector{k::StrengthError::None, k::StrengthError::None}));
    EXPECT_EQ(b.word(b.lines[0].queue), 1U);
    EXPECT_EQ(b.word(b.lines[0].delays), 0U);
    EXPECT_EQ(b.word(b.lines[0].mask), 1U);
}

TEST(TimingCheckDelays, KernelRefusesDelaysThatNoCheckCanCarry) {
    for (unsigned mode = 0; mode < 4; ++mode) {
        SCOPED_TRACE(mode);
        Bench b;
        auto c = b.spec(k::TimingCheckKind::Skew, 3, 0);
        switch (mode) {
            case 0: c.referenceDelay = 1; break;  // the skew checks read the originals
            case 1:
                c = b.spec(k::TimingCheckKind::Width, 3, 0);
                c.data = {};
                c.referenceDelay = 1;  // one signal, one delay
                break;
            case 2:
                c = b.spec(k::TimingCheckKind::SetupHold, 3, 3);
                c.dataDelay = std::uint64_t{1} << 63;  // past the largest time
                break;
            case 3:
                c = b.spec(k::TimingCheckKind::SetupHold, 3, 3);
                c.dataDelay = 7;  // a valid row, for contrast
                break;
            default: FAIL();
        }
        EXPECT_EQ(b.configure(c), mode == 3);
    }
}

struct Source {
    std::filesystem::path directory;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-timing-check-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        std::ofstream stream(directory / "design.sv");
        stream << text;
    }
    ~Source() {
        if (!directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }
};

s::Design lowered(std::string_view text, bool negative = true, bool reflected = false) {
    Source source(text);
    EXPECT_FALSE(source.directory.empty());
    const std::vector<std::string> args{(source.directory / "design.sv").string()};
    auto result = f::compile(args, {.foreignEnabled = reflected, .negativeTimingChecks = negative});
    EXPECT_TRUE(result.success) << result.diagnostics << result.verifyErrors;
    if (!result.verified) return {};
    return std::move(*result.verified).release();
}

constexpr std::string_view kCell = "`timescale 1ns/1ns\n"
                                   "module m(input r, x, y); reg n;\n"
                                   "  specify\n"
                                   "    $setuphold(posedge r, x, -4, 9, n);\n"
                                   "    $skew(posedge r, y, 3, n);\n"
                                   "    $width(posedge r, 7, 0, n);\n"
                                   "  endspecify\n"
                                   "endmodule\n"
                                   "module top; reg r = 0, x = 0, y = 0; m u(r, x, y); endmodule\n";

// P6 M6 step 2b (SIR_SPEC.md, "Delay lines"): with the option on, the
// nets of the $setuphold get delay lines, the rows keep the limits as
// written with their positions, and the kernel solves them; the skew
// check reads the originals; with the option off, O11 makes the negative
// limit 0 and there are no lines.
TEST(NegativeTimingRows, TheFrontMakesLinesAndKeepsTheWrittenLimits) {
    const auto d = lowered(kCell);
    ASSERT_EQ(d.delayLines.size(), 2U);
    ASSERT_EQ(d.timingChecks.size(), 3U);
    const auto& hold = d.timingChecks[0];
    ASSERT_LT(hold.referenceLine, d.delayLines.size());
    ASSERT_LT(hold.dataLine, d.delayLines.size());
    EXPECT_EQ(d.delayLines[hold.referenceLine].original, hold.reference.terminal.slot);
    EXPECT_EQ(d.delayLines[hold.dataLine].original, hold.data.terminal.slot);
    EXPECT_EQ(hold.limits[0], -4);
    EXPECT_EQ(hold.limits[1], 9);
    ASSERT_EQ(hold.limitLocs.size(), 2U);
    EXPECT_EQ(hold.limitLocs[0].line, 4U);
    EXPECT_EQ(hold.limitLocs[0].column, 30U);
    EXPECT_EQ(hold.limitLocs[1].column, 34U);
    EXPECT_EQ(d.timingChecks[1].referenceLine, UINT32_MAX);          // $skew
    EXPECT_EQ(d.timingChecks[2].referenceLine, hold.referenceLine);  // $width
    EXPECT_EQ(d.timingChecks[2].dataLine, UINT32_MAX);
    const auto text = s::toText(d);
    EXPECT_NE(text.find(" limits=(-4,9) "), std::string::npos) << text;
    EXPECT_NE(text.find(" lines=(!l0,!l1) limit-at=(4:30,4:34)"), std::string::npos) << text;
    EXPECT_NE(text.find("delay-line !l0 "), std::string::npos) << text;
    const auto off = lowered(kCell, false);
    EXPECT_TRUE(off.delayLines.empty());
    EXPECT_EQ(off.timingChecks[0].limits[0], 0);
    EXPECT_EQ(off.timingChecks[0].referenceLine, UINT32_MAX);
}

TEST(NegativeTimingRows, VerifierRefusesLinesThatDisagree) {
    for (unsigned mode = 0; mode < 8; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kCell);
        ASSERT_EQ(d.delayLines.size(), 2U);
        ASSERT_EQ(d.timingChecks.size(), 3U);
        auto& hold = d.timingChecks[0];
        switch (mode) {
            case 0:
                break;  // as lowered: valid
            // The skew checks read the originals.
            case 1: d.timingChecks[1].referenceLine = hold.referenceLine; break;
            // A $setuphold on a line has both.
            case 2: hold.dataLine = UINT32_MAX; break;
            // The positions of the limits come with the lines.
            case 3: hold.limitLocs.pop_back(); break;
            // A line is the terminal's.
            case 4: std::swap(hold.referenceLine, hold.dataLine); break;
            // The queue is a variable, and the delays 64 bits a bit.
            case 5: d.delayLines[0].queue = d.delayLines[0].delayed; break;
            case 6: d.delayLines[0].delays = d.delayLines[0].mask; break;
            // A negative limit is the solve's: on a check with lines.
            case 7:
                hold.referenceLine = hold.dataLine = UINT32_MAX;
                d.timingChecks[2].referenceLine = UINT32_MAX;
                hold.limitLocs.clear();
                d.timingChecks[2].limitLocs.clear();
                break;
            default: FAIL();
        }
        const auto errors = s::verifyTimingChecks(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}

// SIR_SPEC.md, P6 M3 and P6 M6 step 2b (amended 2026-12-28, #274): the
// terminals may be variables of the instance, whose lines hold four states
// also for a variable of two.
TEST(NegativeTimingRows, ATerminalMayBeAVariableOfItsInstance) {
    for (const std::string_view type : {"logic", "bit"}) {
        const auto text = "`timescale 1ns/1ns\nmodule m(input var " + std::string(type) +
                          " r, x); reg n;\n  specify\n"
                          "    $setuphold(posedge r, x, -4, 9, n);\n    $hold(posedge r, x, 1);\n"
                          "  endspecify\nendmodule\n"
                          "module top; reg r = 0, x = 0; m u(r, x); m v(r, x); endmodule\n";
        for (unsigned mode = 0; mode < 7; ++mode) {
            SCOPED_TRACE(std::string(type) + " " + std::to_string(mode));
            auto d = lowered(text);
            ASSERT_EQ(d.delayLines.size(), 4U);
            ASSERT_EQ(d.timingChecks.size(), 4U);
            auto& line = d.delayLines[0];
            const auto original = line.original;
            EXPECT_EQ(d.slot(original).kind, s::SlotKind::Var);
            EXPECT_EQ(d.slot(line.queue).type, s::u4(1));
            EXPECT_EQ(d.slot(line.delayed).type, s::u4(1));
            const auto other = std::ranges::find_if(d.timingChecks, [&](const auto& check) {
                return check.instance != d.timingChecks[0].instance;
            });
            ASSERT_NE(other, d.timingChecks.end());
            switch (mode) {
                case 0:
                    break;  // as lowered: valid
                // A line holds four states.
                case 1: d.slots[line.queue.index()].type = s::u2(1); break;
                case 2: d.slots[line.delayed.index()].type = s::u2(1); break;
                // Only a variable has two.
                case 3:
                    d.slots[original.index()].type = s::u2(1);
                    d.slots[original.index()].kind = s::SlotKind::Wire;
                    break;
                // A variable of another instance is no terminal of this one.
                case 4:
                    d.timingChecks[0].reference.terminal.slot = other->reference.terminal.slot;
                    d.timingChecks[0].reference.declaration = other->reference.declaration;
                    break;
                // The declaration is the variable itself.
                case 5: d.timingChecks[0].reference.declaration = line.delayed; break;
                case 6: d.timingChecks[0].reference.declaration = line.queue; break;
                default: FAIL();
            }
            EXPECT_EQ(s::verifyTimingChecks(d).empty(), mode == 0);
        }
    }
}

// SIR_SPEC.md, P6 M6 step 2b (amended 2026-12-14, #234): with the ports
// connected to nets of the parent, which they share (23.3.3), each line's
// original is the parent's storage, as the terminal is, and is valid; the
// slots that the line adds stay its instance's own.
TEST(NegativeTimingRows, AnOriginalMayBeTheNetOfAPortsConnection) {
    constexpr std::string_view kShared =
        "`timescale 1ns/1ns\n"
        "module m(input wire r, x); reg n;\n"
        "  specify\n"
        "    $setuphold(posedge r, x, -4, 9, n);\n"
        "  endspecify\n"
        "endmodule\n"
        "module top; reg rr = 0, xr = 0; wire r = rr, x = xr; m u(r, x); endmodule\n";
    for (unsigned mode = 0; mode < 3; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kShared);
        ASSERT_EQ(d.delayLines.size(), 2U);
        for (const auto& line : d.delayLines) {
            EXPECT_NE(d.slot(line.original).instance, line.instance);
            EXPECT_EQ(d.slot(line.queue).instance, line.instance);
        }
        auto& line = d.delayLines[0];
        const auto parent = d.slot(line.original).instance;
        switch (mode) {
            case 0:
                break;  // as lowered: valid
            // The slots the line adds are of its instance.
            case 1: d.slots[line.queue.index()].instance = parent; break;
            case 2: d.slots[line.delayed.index()].instance = parent; break;
            default: FAIL();
        }
        const auto errors = s::verifyTimingChecks(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}

// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays"): with
// reflection on, each row keeps its limits and terminals as written, before
// O11 and O14 change them; without it, the rows are those of M4.
TEST(TimingCheckWritten, RowsKeepTheLimitsAndTerminalsAsWritten) {
    const auto d = lowered(kCell, true, true);
    ASSERT_EQ(d.timingChecks.size(), 3U);
    const auto& hold = d.timingChecks[0].written;
    const auto& skew = d.timingChecks[1].written;
    const auto& width = d.timingChecks[2].written;
    if (!hold || !hold->data || !hold->notifier || !skew || !width)
        FAIL() << "the checks keep no limits and terminals as written";
    EXPECT_EQ(hold->limits[0], -4);
    EXPECT_EQ(hold->limits[1], 9);
    EXPECT_EQ(hold->reference.declaration, d.timingChecks[0].reference.declaration);
    EXPECT_EQ(hold->data->declaration, d.timingChecks[0].data.declaration);
    EXPECT_EQ(hold->notifier->declaration, d.timingChecks[0].notifier.slot);
    EXPECT_EQ(skew->limits[0], 3);
    EXPECT_EQ(skew->limits[1], 0);
    // $width: the threshold is no limit, and there is no data terminal.
    EXPECT_EQ(width->limits[0], 7);
    EXPECT_EQ(width->limits[1], 0);
    EXPECT_FALSE(width->data.has_value());
    EXPECT_NE(s::toText(d).find(" written=(-4,9) written-reference="), std::string::npos);
    for (const auto& check : lowered(kCell, true, false).timingChecks)
        EXPECT_FALSE(check.written.has_value());
}

TEST(TimingCheckWritten, VerifierRefusesRowsThatDisagree) {
    for (unsigned mode = 0; mode < 6; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kCell, true, true);
        ASSERT_EQ(d.timingChecks.size(), 3U);
        auto& hold = d.timingChecks[0].written;
        auto& skew = d.timingChecks[1].written;
        if (!hold || !hold->data || !skew) FAIL() << "the checks keep nothing as written";
        switch (mode) {
            case 0:
                break;  // as lowered: valid
            // Limits as written only with reflection, and always with it.
            case 1: d.foreignReflection = false; break;
            case 2: hold.reset(); break;
            // The terminals name the events' declarations and the notifier.
            case 3: hold->reference = *hold->data; break;
            case 4: hold->notifier.reset(); break;
            // A one-limit check has no second limit.
            case 5: skew->limits[1] = 2; break;
            default: FAIL();
        }
        const auto errors = s::verifyTimingChecks(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}
}  // namespace
