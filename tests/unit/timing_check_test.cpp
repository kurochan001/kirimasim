// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Negative timing checks (P6 M4, docs/notes/p6-negative-limits-proposal.md,
// UNSPECIFIED_BEHAVIOR.md O14): the kernel's reports in the original terms,
// the rows that the kernel and the SIR verifier refuse, and the rows the
// front makes. Written from the proposal, not from the implementation.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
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
    };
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

// The front's rows: the delays of section 3, the adjusted limits of
// section 4, the delayed signal as the terminal, the skew check on the
// originals, and the delays in the text form.
TEST(TimingCheckDelays, FrontRowsCarryDelaysAndAdjustedLimits) {
    const auto d = lowered(kCell);
    ASSERT_EQ(d.timingChecks.size(), 3U);
    const auto& hold = d.timingChecks[0];
    EXPECT_EQ(hold.referenceDelay, 5U);
    EXPECT_EQ(hold.dataDelay, 0U);
    EXPECT_EQ(hold.limits[0], 1);
    EXPECT_EQ(hold.limits[1], 4);
    EXPECT_NE(hold.reference.terminal.slot, s::physicalSlot(d, hold.reference.declaration));
    EXPECT_EQ(hold.data.terminal.slot, s::physicalSlot(d, hold.data.declaration));
    const auto& skew = d.timingChecks[1];
    EXPECT_EQ(skew.referenceDelay, 0U);
    EXPECT_EQ(skew.reference.terminal.slot, s::physicalSlot(d, skew.reference.declaration));
    const auto& width = d.timingChecks[2];
    EXPECT_EQ(width.referenceDelay, 5U);
    EXPECT_EQ(width.dataDelay, 5U);
    EXPECT_EQ(width.limits[0], 7);
    EXPECT_NE(s::toText(d).find("limits=(1,4) notifier="), std::string::npos);
    EXPECT_NE(s::toText(d).find("delays=(5,0)"), std::string::npos);
    // Without the option the rows are those of M3.
    const auto off = lowered(kCell, false);
    ASSERT_EQ(off.timingChecks.size(), 3U);
    EXPECT_EQ(off.timingChecks[0].referenceDelay, 0U);
    EXPECT_EQ(off.timingChecks[0].limits[0], 0);
    EXPECT_EQ(off.timingChecks[0].limits[1], 9);
}

TEST(TimingCheckDelays, VerifierRefusesRowsWithoutTheirDelayedSignal) {
    for (unsigned mode = 0; mode < 7; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kCell);
        ASSERT_EQ(d.timingChecks.size(), 3U);
        auto& hold = d.timingChecks[0];
        const auto storage = s::physicalSlot(d, hold.reference.declaration);
        switch (mode) {
            case 0:
                break;  // as lowered: valid
            // A delay with the original as the terminal.
            case 1: hold.reference.terminal.slot = storage; break;
            // A terminal that is a variable, not a delayed net.
            case 2: hold.reference.terminal.slot = hold.notifier.slot; break;
            // The skew checks read the originals.
            case 3: d.timingChecks[1].reference.terminal = hold.reference.terminal; break;
            // $width: one signal, one delay.
            case 4: d.timingChecks[2].dataDelay = 4; break;
            case 5: hold.dataDelay = std::numeric_limits<std::uint64_t>::max(); break;
            // A delayed signal of another type than its original.
            case 6: d.slots[hold.reference.terminal.slot.index()].type = s::u4(2); break;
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
    EXPECT_EQ(d.timingChecks[0].limits[0], 1);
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
