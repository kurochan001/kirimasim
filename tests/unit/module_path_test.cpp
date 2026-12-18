// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Independently authored checks of the approved specify contract §§2–6.
#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <memory_resource>
#include <new>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/valsem/module_path.h"

namespace {
namespace k = kirimasim::kernel;
namespace v = kirimasim::valsem;
using R = k::StrengthRange;
using E = k::StrengthError;
k::StrengthOriginState state(const k::Context& ctx, unsigned id) {
    const auto value = ctx.strengthDrivers().origin(id);
    EXPECT_TRUE(value.has_value());
    return value.value_or(k::StrengthOriginState{});
}
R range(unsigned logic) {
    constexpr std::array<R, 4> ranges{{{-6, -6}, {6, 6}, {}, {-6, 6}}};
    return ranges[logic];
}
k::ModulePathDelays delay(std::uint64_t n) {
    k::ModulePathDelays d;
    d.fill(n);
    return d;
}

struct Cell {
    k::Context ctx;
    k::SlotId a, b, q;
    k::SlotBits source;
    std::vector<std::pair<std::uint64_t, R>> notices;
    explicit Cell(unsigned initial = 0, unsigned width = 1, unsigned element = 0,
                  unsigned bit = 0) {
        a = ctx.store().add(k::Domain::Four, width, element + 1, k::Init::Zero);
        b = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        q = ctx.store().add(k::Domain::Four, 1, 1,
                            static_cast<k::Init>(initial == 2   ? 3
                                                 : initial == 3 ? 2
                                                                : initial));
        source = {a, element, bit, 1};
        const R value = range(initial);
        EXPECT_EQ(ctx.scheduler().enableStrengths(q, {&value, 1}), E::None);
        const k::StrengthNodeSpec node{{q, 0, 0, 1}};
        const k::StrengthOriginSpec origin{0, value};
        EXPECT_EQ(ctx.scheduler().configureStrengthDrivers({&node, 1}, {&origin, 1}), E::None);
        EXPECT_EQ(ctx.strengths().subscribe({q, 0, 0, 1}, &record, this).error, E::None);
    }
    static void record(void* raw, k::SlotBits, std::span<const R>,
                       std::span<const R> after) noexcept {
        auto& self = *static_cast<Cell*>(raw);
        try {
            self.notices.emplace_back(self.ctx.scheduler().time(), after[0]);
        } catch (...) {
            // No allocation exception can cross a native observer callback.
            std::terminate();
        }
    }
    void start(std::uint64_t n = 5, k::ModulePathEdge edge = k::ModulePathEdge::Any) {
        const k::ModulePathSpec path{source, 0, edge, delay(n)};
        ASSERT_EQ(ctx.scheduler().configureModulePaths({&path, 1}), E::None);
        ASSERT_EQ(ctx.scheduler().startStrengthDrivers(), E::None);
    }
    void write(k::SlotBits at, unsigned logic) {
        const std::array<std::uint64_t, 2> words{logic == 1 || logic == 3 ? 1U : 0U,
                                                 logic >= 2 ? 1U : 0U};
        ctx.scheduler().write(at, words.data());
    }
    R read() const {
        R value;
        EXPECT_EQ(ctx.strengths().read({q, 0, 0, 1}, {&value, 1}), E::None);
        return value;
    }
};

enum class Act { A, B, Drive, Force, Release, Check, Inactive, Hook };
struct Step {
    std::uint64_t time;
    Act kind;
    unsigned value = 0;
};
struct Script {
    Cell& cell;
    std::vector<Step> steps;
    std::size_t next = 0;
    k::ProcessId process;
    std::function<void(unsigned)> hook;  ///< What Act::Hook calls, with its value.
    static kirima_status run(kirima_context*, void* raw) {
        auto& self = *static_cast<Script*>(raw);
        auto& c = self.cell;
        auto& s = c.ctx.scheduler();
        while (self.next < self.steps.size()) {
            const auto step = self.steps[self.next];
            if (s.time() < step.time) {
                s.waitDelay(self.process, step.time - s.time());
                return static_cast<kirima_status>(k::Status::Waiting);
            }
            ++self.next;
            switch (step.kind) {
                case Act::A: c.write(c.source, step.value); break;
                case Act::B: c.write({c.b, 0, 0, 1}, step.value); break;
                case Act::Drive: EXPECT_EQ(s.driveStrength(0, range(step.value)), E::None); break;
                case Act::Force:
                case Act::Release: {
                    const auto v = step.value;
                    const k::StrengthForceUpdate force{
                        0, step.kind == Act::Release ? std::nullopt
                                                     : std::optional<k::W4>{{v & 1U, v >> 1}}};
                    EXPECT_EQ(s.setStrengthForces({&force, 1}).error, E::None);
                    break;
                }
                case Act::Check: EXPECT_EQ(c.read(), range(step.value)); break;
                case Act::Inactive:
                    s.waitDelay(self.process, 0);
                    return static_cast<kirima_status>(k::Status::Waiting);
                case Act::Hook: self.hook(step.value); break;
            }
        }
        return static_cast<kirima_status>(k::Status::Done);
    }
    void start(k::Group group = k::Group::Active) {
        process = cell.ctx.scheduler().addProcess(&run, this, group);
        cell.ctx.scheduler().start(process);
    }
};

TEST(ModulePathValues, AllAritiesAndAllTransitionsMatchIndependentEndpointReference) {
    constexpr std::array<std::uint64_t, 12> values{17, 5, 13, 7, 19, 11, 3, 23, 2, 29, 31, 37};
    for (unsigned n : {1, 2, 3, 6, 12}) {
        const auto input = std::span(values).first(n);
        const auto normalized = k::modulePathDelays(input);
        ASSERT_TRUE(normalized);
        for (unsigned from = 0; from < 4; ++from)
            for (unsigned to = 0; to < 4; ++to) {
                SCOPED_TRACE(::testing::Message() << n << ':' << from << "->" << to);
                EXPECT_EQ(k::modulePathDelay(normalized.value_or(k::ModulePathDelays{}), from, to),
                          v::modulePathDelay(input, static_cast<v::Logic>(from),
                                             static_cast<v::Logic>(to)));
            }
    }
    for (unsigned n : {0, 4, 5, 7, 8, 9, 10, 11})
        EXPECT_FALSE(k::modulePathDelays(std::span(values).first(n)));
}

// The kernel takes rise, fall and turn-off, as the front end selects them
// from one, two or three values (28.16): one is all three, and with two the
// turn-off delay is the smaller.
std::array<std::optional<std::uint64_t>, 3> netDelays(std::span<const std::uint64_t> values) {
    const auto rise = values[0];
    const auto fall = values.size() == 1 ? rise : values[1];
    return {rise, fall, values.size() == 3 ? values[2] : std::min(rise, fall)};
}

TEST(NetDelayValues, AllAritiesAndAllTransitionsMatchIndependentTableReference) {
    constexpr std::array<std::uint64_t, 3> values{17, 5, 13};
    for (unsigned n : {1, 2, 3}) {
        const auto input = std::span(values).first(n);
        for (unsigned from = 0; from < 4; ++from)
            for (unsigned to = 0; to < 4; ++to) {
                SCOPED_TRACE(::testing::Message() << n << ':' << from << "->" << to);
                EXPECT_EQ(
                    k::netDelay(netDelays(input), from, to),
                    v::netDelay(input, static_cast<v::Logic>(from), static_cast<v::Logic>(to)));
            }
    }
    // No value is a delay beyond any other: into x takes the smallest given.
    EXPECT_EQ(k::netDelay({std::nullopt, 4, std::nullopt}, 0, 3), std::optional<std::uint64_t>{4});
    EXPECT_FALSE(k::netDelay({std::nullopt, 4, 6}, 0, 1));
    EXPECT_FALSE(v::netDelay({}, v::Logic::Zero, v::Logic::One));
}

TEST(NetDelays, RegistrationIsAtomicAndExclusiveWithModulePaths) {
    {
        Cell c;
        const k::NetDelaySpec row{0, {5, 9, 11}};
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays({}), E::InvalidShape);
        const k::NetDelaySpec outside{1, {5, 9, 11}};
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays({&outside, 1}), E::InvalidTarget);
        const std::array twice{row, row};
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays(twice), E::InvalidTarget);
        ASSERT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::None);
        // Once only, and an origin with a net delay takes no module path.
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::InvalidTarget);
        const k::ModulePathSpec path{c.source, 0, k::ModulePathEdge::Any, delay(3)};
        EXPECT_EQ(c.ctx.scheduler().configureModulePaths({&path, 1}), E::InvalidTarget);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        EXPECT_EQ(c.ctx.scheduler().driveStrengthDelayed(0, range(1), 1, 1, 1), E::InvalidTarget);
    }
    {
        Cell c;
        const k::ModulePathSpec path{c.source, 0, k::ModulePathEdge::Any, delay(3)};
        ASSERT_EQ(c.ctx.scheduler().configureModulePaths({&path, 1}), E::None);
        const k::NetDelaySpec row{0, {5, 9, 11}};
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::InvalidTarget);
    }
    {
        Cell c;
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        const k::NetDelaySpec row{0, {5, 9, 11}};
        EXPECT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::InvalidTarget);
    }
}

TEST(NetDelays, PulsesFilterAsAContinuousAssignmentsDelayedUpdate) {
    // 10.3.3 (O13): the pending value kept, cancelled by the current value,
    // or replaced with a new deadline; the delay by the new value (28.16).
    Cell c;
    const k::NetDelaySpec row{0, {5, 9, 11}};
    ASSERT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::None);
    ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
    Script script{c,
                  {{10, Act::Drive, 1},
                   {20, Act::Drive, 0},
                   {22, Act::Drive, 1},
                   {30, Act::Drive, 0},
                   {31, Act::Drive, 0},
                   {50, Act::Drive, 2},
                   {52, Act::Drive, 3},
                   {70, Act::Check, 3}}};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.notices, (std::vector<std::pair<std::uint64_t, R>>{
                             {15, range(1)}, {39, range(0)}, {57, range(3)}}));
}

TEST(NetDelays, ChangeOfStrengthAloneTakesNoDelay) {
    for (bool same : {true, false}) {
        Cell c(1);
        const k::NetDelaySpec row{0, {5, 9, 11}};
        ASSERT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::None);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        const R pull{5, 5};
        ASSERT_EQ(c.ctx.scheduler().driveStrength(0, same ? pull : range(0)), E::None);
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0],
                  (std::pair{same ? std::uint64_t{0} : std::uint64_t{9}, same ? pull : range(0)}));
    }
}

TEST(NetDelays, DelayPastTheLargestTimeFailsOnlyWhenItIsNeeded) {
    Cell c(1);
    const k::NetDelaySpec row{0, {std::nullopt, 9, 11}};
    ASSERT_EQ(c.ctx.scheduler().configureNetDelays({&row, 1}), E::None);
    ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
    auto& s = c.ctx.scheduler();
    EXPECT_EQ(s.driveStrength(0, range(1)), E::None);
    ASSERT_EQ(s.driveStrength(0, range(0)), E::None);
    // Back to the current value cancels without a delay; to 1 from 0 needs
    // the rise delay, past the largest time.
    EXPECT_EQ(s.driveStrength(0, range(1)), E::None);
    EXPECT_EQ(s.driveStrength(0, range(0)), E::None);
    EXPECT_EQ(s.driveStrength(0, range(0)), E::None);
    EXPECT_FALSE(s.takeOverflow());
    EXPECT_EQ(s.run(), k::EndReason::Quiescent);
    ASSERT_EQ(c.notices.size(), 1U);
    EXPECT_EQ(c.notices[0], (std::pair{std::uint64_t{9}, range(0)}));
    EXPECT_EQ(s.driveStrength(0, range(1)), E::InvalidValue);
    EXPECT_TRUE(s.takeOverflow());
}

class ModulePathTransition : public ::testing::TestWithParam<unsigned> {};
TEST_P(ModulePathTransition, PublishesCompleteOriginAtSelectedAbsoluteDeadline) {
    constexpr std::array<std::uint64_t, 12> values{17, 5, 13, 7, 19, 11, 3, 23, 2, 29, 31, 37};
    constexpr std::array<unsigned, 5> arities{1, 2, 3, 6, 12};
    const auto n = arities[GetParam() / 12];
    const auto pair = GetParam() % 12;
    const auto from = pair / 3;
    const auto to = pair % 3 >= from ? pair % 3 + 1 : pair % 3;
    Cell c(from);
    const auto input = std::span(values).first(n);
    const auto normalized = k::modulePathDelays(input);
    ASSERT_TRUE(normalized.has_value());
    const k::ModulePathSpec path{c.source, 0, k::ModulePathEdge::Any,
                                 normalized.value_or(k::ModulePathDelays{})};
    ASSERT_EQ(c.ctx.scheduler().configureModulePaths({&path, 1}), E::None);
    ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
    c.write(c.source, 1);
    ASSERT_EQ(c.ctx.scheduler().driveStrength(0, range(to)), E::None);
    EXPECT_EQ(c.read(), range(from));
    ASSERT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    ASSERT_EQ(c.notices.size(), 1U);
    const auto expected =
        v::modulePathDelay(input, static_cast<v::Logic>(from), static_cast<v::Logic>(to));
    ASSERT_TRUE(expected.has_value());
    EXPECT_EQ(c.notices[0], (std::pair{expected.value_or(UINT64_MAX), range(to)}));
}
INSTANTIATE_TEST_SUITE_P(AllSixty, ModulePathTransition, ::testing::Range(0U, 60U));

TEST(ModulePaths, EpochZeroAndScalarSelectionAcrossWideWordsAndElements) {
    Cell c(3, 193, 2, 130);
    c.start(7);
    EXPECT_EQ(c.ctx.scheduler().driveStrength(0, range(1)), E::None);
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    ASSERT_EQ(c.notices.size(), 1U);
    EXPECT_EQ(c.notices[0], (std::pair{std::uint64_t{7}, range(1)}));
    EXPECT_EQ(c.ctx.strengthDrivers().originCount(), 1U);
}
TEST(ModulePaths, LatestSourceWinsAndTiesChooseSmallestTransitionDelay) {
    for (bool tie : {false, true}) {
        Cell c;
        const std::array<k::ModulePathSpec, 2> paths{
            {{c.source, 0, k::ModulePathEdge::Any, delay(tie ? 17 : 7)},
             {{c.b, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(tie ? 5 : 11)}}};
        ASSERT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::None);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        Script script{c, {{tie ? 12U : 10U, Act::A, 1}, {12, Act::B, 1}, {15, Act::Drive, 1}}};
        script.start();
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, tie ? 17U : 23U);
    }
}
TEST(ModulePaths, DistributedAndPathDeadlinesCombineByMaximum) {
    for (unsigned distributed : {0, 4, 9}) {
        Cell c;
        c.start(7);
        Script script{c, {{10, Act::A, 1}, {10 + distributed, Act::Drive, 1}}};
        script.start();
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, 10U + std::max(distributed, 7U));
    }
}
TEST(ModulePaths, IdenticalPendingKeepsDeadlineAndCommittedReversionCancelsPulse) {
    Cell c;
    c.start();
    Script script{c,
                  {{10, Act::A, 1},
                   {10, Act::Drive, 1},
                   {12, Act::A, 0},
                   {12, Act::Drive, 0},
                   {20, Act::A, 1},
                   {20, Act::Drive, 1},
                   {22, Act::A, 2},
                   {22, Act::Drive, 1},
                   {30, Act::A, 0},
                   {30, Act::Drive, 0}}};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.notices,
              (std::vector<std::pair<std::uint64_t, R>>{{25, range(1)}, {35, range(0)}}));
}
TEST(ModulePaths, ReplacementOwnsPayloadAndStaleTimerCannotPublish) {
    Cell c;
    c.start();
    Script script{c,
                  {{10, Act::A, 1},
                   {10, Act::Drive, 1},
                   {12, Act::A, 2},
                   {12, Act::Drive, 3},
                   {16, Act::Check, 0}}};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.notices, (std::vector<std::pair<std::uint64_t, R>>{{17, range(3)}}));
}
TEST(ModulePaths, ZeroAndOverdueAreActiveBeforeExplicitInactiveObservation) {
    for (unsigned arrival : {0, 9}) {
        Cell c;
        c.start(arrival == 0 ? 0 : 5);
        Script script{c,
                      {{10, Act::A, 1},
                       {10 + arrival, Act::Drive, 1},
                       {10 + arrival, Act::Inactive},
                       {10 + arrival, Act::Check, 1}}};
        script.start();
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, 10U + arrival);
    }
}
TEST(ModulePaths, EdgeEligibilityDescribesLatestEventAndDoesNotReuseOldMatchingEdge) {
    for (auto edge : {k::ModulePathEdge::Pos, k::ModulePathEdge::Neg}) {
        Cell c;
        c.start(7, edge);
        Script script{c,
                      {{10, Act::A, edge == k::ModulePathEdge::Pos ? 1U : 2U},
                       {11, Act::A, edge == k::ModulePathEdge::Pos ? 0U : 1U},
                       {12, Act::Drive, 1}}};
        script.start();
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, 12U);
    }
}
TEST(ModulePaths, UnqualifiedStartupDelaysAndQualifiedStartupHasNoInventedEdge) {
    for (auto edge : {k::ModulePathEdge::Any, k::ModulePathEdge::Pos, k::ModulePathEdge::Neg}) {
        Cell c(3);
        c.start(7, edge);
        EXPECT_EQ(c.ctx.scheduler().driveStrength(0, range(1)), E::None);
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, edge == k::ModulePathEdge::Any ? 7U : 0U);
    }
}
TEST(ModulePaths, ForcePreservesFutureAndElapsedPendingPhysicalContribution) {
    Cell c;
    c.start(7);
    Script script{c,
                  {{5, Act::Force, 0},
                   {10, Act::A, 1},
                   {10, Act::Drive, 1},
                   {12, Act::Force, 0},
                   {15, Act::Release},
                   {15, Act::Check, 0},
                   {16, Act::Force, 0},
                   {18, Act::Check, 0},
                   {19, Act::Release},
                   {19, Act::Check, 1}}};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.notices, (std::vector<std::pair<std::uint64_t, R>>{{19, range(1)}}));
    ASSERT_TRUE(c.ctx.strengthDrivers().origin(0));
    EXPECT_EQ(state(c.ctx, 0).committed, range(1));
}
TEST(ModulePaths, IndependentContextsDoNotShareClocksOrPendingValues) {
    Cell a, b;
    a.start(3);
    b.start(11);
    Script sa{a, {{5, Act::A, 1}, {5, Act::Drive, 1}}};
    Script sb{b, {{2, Act::A, 1}, {2, Act::Drive, 1}}};
    sa.start();
    sb.start();
    EXPECT_EQ(a.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(b.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(a.notices, (std::vector<std::pair<std::uint64_t, R>>{{8, range(1)}}));
    EXPECT_EQ(b.notices, (std::vector<std::pair<std::uint64_t, R>>{{13, range(1)}}));
}
TEST(ModulePaths, RegistrationRejectsMalformedRowsAtomicallyAndOwnsInput) {
    for (unsigned mode = 0; mode < 9; ++mode) {
        Cell c;
        k::ModulePathSpec valid{c.source, 0, k::ModulePathEdge::Any, delay(7)};
        std::vector paths{valid};
        switch (mode) {
            case 0: paths.clear(); break;
            case 1: paths[0].source.slot = k::SlotId{99}; break;
            case 2: paths[0].source.elem = 1; break;
            case 3: paths[0].source.lsb = 1; break;
            case 4: paths[0].source.width = 0; break;
            case 5: paths[0].source.width = 2; break;
            case 6: paths[0].origin = 1; break;
            case 7: paths[0].edge = static_cast<k::ModulePathEdge>(99); break;
            case 8: paths[0].enable = static_cast<k::ModulePathEnable>(99); break;
            default: FAIL() << "unknown invalid-row case";
        }
        EXPECT_NE(c.ctx.scheduler().configureModulePaths(paths), E::None);
        paths = {valid};
        ASSERT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::None);
        paths[0].delays.fill(99);
        EXPECT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::InvalidTarget);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        EXPECT_EQ(c.ctx.scheduler().driveStrengthDelayed(0, range(1), 1, 1, 1), E::InvalidTarget);
        EXPECT_EQ(c.ctx.scheduler().driveStrength(0, range(1)), E::None);
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(c.notices, (std::vector<std::pair<std::uint64_t, R>>{{7, range(1)}}));
    }
}
TEST(ModulePaths, DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork) {
    // P6 M8 step 1 (O12): the path delays its origin on q alone. A tran or
    // an rtran joins q to w, whose weak 1 is not delayed, and the network
    // resolves the published value with it (28.12, 28.13): before the
    // deadline the origin is x, and at it strong 0, which reaches w as
    // strong 0 through the tran and as pull 0 through the rtran.
    struct Seen {
        k::Context* ctx = nullptr;
        std::vector<std::pair<std::uint64_t, R>> notices;
        static void record(void* raw, k::SlotBits, std::span<const R>,
                           std::span<const R> after) noexcept {
            auto& self = *static_cast<Seen*>(raw);
            try {
                self.notices.emplace_back(self.ctx->scheduler().time(), after[0]);
            } catch (...) {
                // No allocation exception can cross a native observer callback.
                std::terminate();
            }
        }
    };
    for (const auto transfer :
         {k::StrengthTransfer::Nonresistive, k::StrengthTransfer::Resistive}) {
        k::Context ctx;
        const auto a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        const auto q = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
        const auto w = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
        const R zero{};
        ASSERT_EQ(ctx.scheduler().enableStrengths(q, {&zero, 1}), E::None);
        ASSERT_EQ(ctx.scheduler().enableStrengths(w, {&zero, 1}), E::None);
        const std::array<k::StrengthNodeSpec, 2> nodes{{{{q, 0, 0, 1}}, {{w, 0, 0, 1}}}};
        const std::array<k::StrengthOriginSpec, 2> origins{{{0, range(3)}, {1, {3, 3}}}};
        const k::StrengthEdgeSpec edge{0, 1, transfer};
        ASSERT_EQ(ctx.scheduler().configureStrengthDrivers(nodes, origins, {&edge, 1}), E::None);
        const k::ModulePathSpec path{{a, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(5)};
        ASSERT_EQ(ctx.scheduler().configureModulePaths({&path, 1}), E::None);
        Seen near{&ctx, {}};
        Seen far{&ctx, {}};
        ASSERT_EQ(ctx.strengths().subscribe({q, 0, 0, 1}, &Seen::record, &near).error, E::None);
        ASSERT_EQ(ctx.strengths().subscribe({w, 0, 0, 1}, &Seen::record, &far).error, E::None);
        ASSERT_EQ(ctx.scheduler().startStrengthDrivers(), E::None);
        EXPECT_EQ(ctx.scheduler().driveStrength(0, range(0)), E::None);
        EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
        const bool resistive = transfer == k::StrengthTransfer::Resistive;
        EXPECT_EQ(near.notices,
                  (std::vector<std::pair<std::uint64_t, R>>{{0, range(3)}, {5, range(0)}}));
        EXPECT_EQ(far.notices, (std::vector<std::pair<std::uint64_t, R>>{
                                   {0, resistive ? R{-5, 5} : range(3)},
                                   {5, resistive ? R{-5, -5} : range(0)}}));
    }
}
TEST(ModulePaths, DestinationNodeOfTriregIsRefusedWithOrWithoutEdges) {
    // A destination's own net is wire or tri (O12; the front and the SIR
    // verifier check it), but a port that joins it to a net of another
    // kind gives the joined bit that kind (23.3.3.7, Table 23-1), so the
    // node of a path's origin may have any kind but trireg (#282).
    for (const auto kind : {k::NetKind::Wire, k::NetKind::Tri, k::NetKind::Wand, k::NetKind::Wor,
                            k::NetKind::Uwire, k::NetKind::Trireg}) {
        for (const bool joined : {false, true}) {
            k::Context ctx;
            const auto a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
            const auto q = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
            const auto w = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
            const R zero{};
            ASSERT_EQ(ctx.scheduler().enableStrengths(q, {&zero, 1}), E::None);
            ASSERT_EQ(ctx.scheduler().enableStrengths(w, {&zero, 1}), E::None);
            const bool charged = kind == k::NetKind::Trireg;
            std::array<k::StrengthNodeSpec, 2> nodes{
                {{{q, 0, 0, 1}, kind, 0, static_cast<std::uint8_t>(charged ? 2 : 0)},
                 {{w, 0, 0, 1}, k::NetKind::Trireg, joined ? 0U : 1U, 2}}};
            const std::array<k::StrengthOriginSpec, 1> origins{{{0, range(3)}}};
            const k::StrengthEdgeSpec edge{0, 1};
            ASSERT_EQ(ctx.scheduler().configureStrengthDrivers(
                          nodes, origins,
                          joined ? std::span<const k::StrengthEdgeSpec>{&edge, 1}
                                 : std::span<const k::StrengthEdgeSpec>{}),
                      E::None);
            const k::ModulePathSpec path{{a, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(5)};
            SCOPED_TRACE(static_cast<int>(kind));
            SCOPED_TRACE(joined);
            EXPECT_EQ(ctx.scheduler().configureModulePaths({&path, 1}),
                      charged ? E::InvalidTarget : E::None);
        }
    }
}
TEST(ModulePaths, PathDeclaredTwiceIsTwoPathsAndTheSmallestDelayWins) {
    // O12: rows with equal keys are two paths; when both apply, the
    // smallest delay wins (30.5.3), whichever row comes first.
    for (bool reversed : {false, true}) {
        Cell c;
        std::array<k::ModulePathSpec, 2> paths{{{c.source, 0, k::ModulePathEdge::Any, delay(7)},
                                                {c.source, 0, k::ModulePathEdge::Any, delay(3)}}};
        if (reversed) std::swap(paths[0], paths[1]);
        ASSERT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::None);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        Script script{c, {{10, Act::A, 1}, {10, Act::Drive, 1}}};
        script.start();
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        ASSERT_EQ(c.notices.size(), 1U);
        EXPECT_EQ(c.notices[0].first, 13U);
    }
}
TEST(ModulePaths, WideSourceChangesUseSelectedBitAndIgnoreOtherBitsAndElements) {
    Cell c(0, 193, 2, 130);
    c.start(7);
    c.write({c.a, 0, 130, 1}, 1);
    c.write({c.a, 2, 129, 1}, 1);
    Script script{c, {{10, Act::A, 1}, {12, Act::Drive, 1}}};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.notices, (std::vector<std::pair<std::uint64_t, R>>{{17, range(1)}}));
}
TEST(ModulePaths, EveryQualifiedSourceTransitionAgreesWithValueReference) {
    for (unsigned from = 0; from < 4; ++from)
        for (unsigned to = 0; to < 4; ++to)
            for (auto edge : {k::ModulePathEdge::Pos, k::ModulePathEdge::Neg}) {
                Cell c;
                auto* words = c.ctx.store().element(c.a, 0);
                words[0] = from == 1 || from == 3;
                words[1] = from >= 2;
                c.start(7, edge);
                Script script{c, {{10, Act::A, to}, {12, Act::Drive, 1}}};
                script.start();
                const bool match =
                    edge == k::ModulePathEdge::Pos
                        ? v::isPosedge(static_cast<v::Logic>(from), static_cast<v::Logic>(to))
                        : v::isNegedge(static_cast<v::Logic>(from), static_cast<v::Logic>(to));
                EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
                ASSERT_EQ(c.notices.size(), 1U);
                EXPECT_EQ(c.notices[0].first, match ? 17U : 12U) << from << "->" << to;
            }
}
TEST(ModulePaths, StrengthOnlySourcePublicationDoesNotResetLogicClock) {
    k::Context ctx;
    const auto a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
    const auto q = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
    const R initial = range(0);
    ASSERT_EQ(ctx.scheduler().enableStrengths(a, {&initial, 1}), E::None);
    ASSERT_EQ(ctx.scheduler().enableStrengths(q, {&initial, 1}), E::None);
    const std::array<k::StrengthNodeSpec, 2> nodes{
        {{{a, 0, 0, 1}, k::NetKind::Wire, 0}, {{q, 0, 0, 1}, k::NetKind::Wire, 1}}};
    const std::array<k::StrengthOriginSpec, 2> roots{{{0, initial}, {1, initial}}};
    ASSERT_EQ(ctx.scheduler().configureStrengthDrivers(nodes, roots), E::None);
    const k::ModulePathSpec path{{a, 0, 0, 1}, 1, k::ModulePathEdge::Pos, delay(7)};
    ASSERT_EQ(ctx.scheduler().configureModulePaths({&path, 1}), E::None);
    ASSERT_EQ(ctx.scheduler().startStrengthDrivers(), E::None);
    // No posedge: this metadata-only update must not invent an eligible clock.
    ASSERT_EQ(ctx.scheduler().driveStrength(0, {-3, -3}), E::None);
    ASSERT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    ASSERT_EQ(ctx.scheduler().driveStrength(1, range(1)), E::None);
    EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(ctx.scheduler().time(), 0U);
    EXPECT_EQ(state(ctx, 1).committed, range(1));
    // A real logic publication must clock the path even without value subscribers.
    ASSERT_EQ(ctx.scheduler().driveStrength(0, range(1)), E::None);
    ASSERT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    ASSERT_EQ(ctx.scheduler().driveStrength(1, range(0)), E::None);
    EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(ctx.scheduler().time(), 7U);
    EXPECT_EQ(state(ctx, 1).committed, range(0));
}
TEST(ModulePaths, MetadataOnlyDestinationUpdateKeepsItsCompleteContribution) {
    Cell c;
    c.start(7);
    ASSERT_EQ(c.ctx.scheduler().driveStrength(0, {-3, -3}), E::None);
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(c.read(), (R{-3, -3}));
    EXPECT_EQ(c.ctx.scheduler().time(), 0U);
}
TEST(ModulePaths, UnrepresentableSelectedDelayDoesNotWrapAndFiniteTieWins) {
    for (bool finiteTie : {false, true}) {
        Cell c;
        auto invalid = delay(7);
        invalid.fill(std::nullopt);
        std::vector<k::ModulePathSpec> paths{{c.source, 0, k::ModulePathEdge::Any, invalid}};
        if (finiteTie) paths.push_back({{c.b, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(5)});
        ASSERT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::None);
        ASSERT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
        const auto error = c.ctx.scheduler().driveStrength(0, range(1));
        EXPECT_EQ(error, finiteTie ? E::None : E::InvalidValue);
        EXPECT_EQ(c.ctx.scheduler().takeOverflow(), !finiteTie);
        EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
        if (finiteTie) {
            EXPECT_EQ(c.read(), range(1));
            EXPECT_EQ(c.ctx.scheduler().time(), 5U);
        } else {
            EXPECT_EQ(c.read(), range(0));
            EXPECT_TRUE(c.notices.empty());
        }
    }
}
class PathFailingMemory final : public std::pmr::memory_resource {
public:
    std::size_t remaining = SIZE_MAX;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (remaining == 0) throw std::bad_alloc();
        if (remaining != SIZE_MAX) --remaining;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }
    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};
TEST(ModulePaths, AllocationFailureLeavesRegistrationRetryableAndNoPublishedState) {
    unsigned failures = 0, successes = 0;
    for (unsigned budget = 0; budget < 10; ++budget) {
        PathFailingMemory memory;
        k::Context ctx(k::OutputDestinations{}, nullptr, &memory);
        const auto a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        const auto q = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        const R initial = range(0);
        ASSERT_EQ(ctx.scheduler().enableStrengths(q, {&initial, 1}), E::None);
        const k::StrengthNodeSpec node{{q, 0, 0, 1}};
        const k::StrengthOriginSpec origin{0, initial};
        ASSERT_EQ(ctx.scheduler().configureStrengthDrivers({&node, 1}, {&origin, 1}), E::None);
        const k::ModulePathSpec path{{a, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(5)};
        memory.remaining = budget;
        const auto error = ctx.scheduler().configureModulePaths({&path, 1});
        memory.remaining = SIZE_MAX;
        if (error == E::ResourceLimit) {
            ++failures;
            EXPECT_EQ(state(ctx, 0).committed, initial);
            ASSERT_EQ(ctx.scheduler().configureModulePaths({&path, 1}), E::None);
        } else {
            ++successes;
            EXPECT_EQ(error, E::None);
        }
        ASSERT_EQ(ctx.scheduler().startStrengthDrivers(), E::None);
        ASSERT_EQ(ctx.scheduler().driveStrength(0, range(1)), E::None);
        EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(ctx.scheduler().time(), 5U);
        EXPECT_EQ(state(ctx, 0).committed, range(1));
    }
    EXPECT_GT(failures, 0U);
    EXPECT_GT(successes, 0U);
}
struct PathConditions {
    Cell& cell;
    std::array<k::W4, 2> values{};
    std::array<unsigned, 2> calls{};
    bool inputB = false;
    bool fail = false;
    static bool read(void* raw, std::uint32_t id, k::W4& out) noexcept {
        auto& self = *static_cast<PathConditions*>(raw);
        if (id >= self.values.size()) return false;
        ++self.calls[id];
        if (self.fail) {
            self.cell.ctx.scheduler().resourceLimit();
            return false;
        }
        if (self.inputB && id == 0) {
            const auto words = self.cell.ctx.store().element(self.cell.b, 0);
            out = {words[0], words[1]};
        } else {
            out = self.values[id];
        }
        return true;
    }
    k::ModulePathEvaluator evaluator() { return {&read, this, 2}; }
};
k::ModulePathSpec conditioned(Cell& cell, unsigned id, unsigned group, unsigned ticks) {
    k::ModulePathSpec spec{cell.source, 0, k::ModulePathEdge::Any, delay(ticks)};
    spec.enable = k::ModulePathEnable::Condition;
    spec.condition = id;
    spec.group = group;
    spec.sourceIdentity = cell.source.slot.index();
    spec.destinationIdentity = cell.q.index();
    return spec;
}
k::ModulePathSpec fallback(Cell& cell, unsigned group, unsigned ticks) {
    k::ModulePathSpec spec{cell.source, 0, k::ModulePathEdge::Any, delay(ticks)};
    spec.enable = k::ModulePathEnable::IfNone;
    spec.group = group;
    spec.sourceIdentity = cell.source.slot.index();
    spec.destinationIdentity = cell.q.index();
    return spec;
}
TEST(ModulePathConditions, LsbConversionMatchesIndependentFourStateReference) {
    for (unsigned logic = 0; logic < 4; ++logic)
        for (auto high : {0ULL, 2ULL, 0xffff'ffff'ffff'fffeULL}) {
            const k::W4 value{high | (logic & 1U), high | (logic >> 1)};
            EXPECT_EQ(k::modulePathEnabled(value),
                      v::modulePathEnabled(static_cast<v::Logic>(logic)));
        }
}
TEST(ModulePathConditions, OverlappingConditionsAndFallbackUseTransitionMinimumInBothGroups) {
    for (auto group : {k::Group::Active, k::Group::Reactive})
        for (unsigned first = 0; first < 4; ++first)
            for (unsigned second = 0; second < 4; ++second) {
                SCOPED_TRACE(::testing::Message() << first << ',' << second);
                Cell cell;
                PathConditions conditions{cell,
                                          {{{first & 1U, first >> 1}, {second & 1U, second >> 1}}}};
                const std::array paths{conditioned(cell, 0, 17, 9), conditioned(cell, 1, 17, 3),
                                       fallback(cell, 17, 7)};
                auto& scheduler = cell.ctx.scheduler();
                ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
                ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
                const unsigned ticks = second != 0 ? 3 : first != 0 ? 9 : 7;
                Script script{cell,
                              {{20, Act::A, 1},
                               {20, Act::Drive, 1},
                               {20 + ticks - 1, Act::Check, 0},
                               {21 + ticks, Act::Check, 1}}};
                script.start(group);
                EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
                ASSERT_EQ(cell.notices.size(), 1U);
                EXPECT_EQ(cell.notices[0].first, 20U + ticks);
                EXPECT_EQ(conditions.calls, (std::array<unsigned, 2>{1, 1}));
            }
}
TEST(ModulePathConditions, SharedEvaluatorIsReadOnceAcrossSourceGroups) {
    Cell cell;
    PathConditions conditions{cell, {{{1, 0}, {0, 0}}}};
    auto other = conditioned(cell, 0, 8, 3);
    other.source = {cell.b, 0, 0, 1};
    other.sourceIdentity = cell.b.index();
    auto otherFallback = fallback(cell, 8, 11);
    otherFallback.source = other.source;
    otherFallback.sourceIdentity = other.sourceIdentity;
    const std::array paths{conditioned(cell, 0, 4, 9), other, fallback(cell, 4, 7), otherFallback};
    auto& scheduler = cell.ctx.scheduler();
    ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
    ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
    Script script{cell, {{20, Act::A, 1}, {20, Act::B, 1}, {20, Act::Drive, 1}}};
    script.start();
    EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
    ASSERT_EQ(cell.notices.size(), 1U);
    EXPECT_EQ(cell.notices[0].first, 23U);
    EXPECT_EQ(conditions.calls[0], 1U);
}
TEST(ModulePathConditions, FunctionalArrivalReadsCurrentConditionAndUsesAbsoluteDeadline) {
    for (unsigned before = 0; before < 2; ++before)
        for (unsigned after = 0; after < 2; ++after) {
            Cell cell;
            PathConditions conditions{cell};
            conditions.inputB = true;
            const auto path = conditioned(cell, 0, 0, 9);
            auto& scheduler = cell.ctx.scheduler();
            ASSERT_EQ(scheduler.configureModulePaths({&path, 1}, conditions.evaluator()), E::None);
            ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
            Script script{
                cell,
                {{20, Act::B, before}, {21, Act::A, 1}, {23, Act::B, after}, {26, Act::Drive, 1}}};
            script.start();
            EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
            ASSERT_EQ(cell.notices.size(), 1U);
            EXPECT_EQ(cell.notices[0].first, after ? 30U : 26U);
            EXPECT_EQ(conditions.calls[0], 1U);
        }
}
TEST(ModulePathConditions, FallbackBesideUnconditionalEdgePathStaysOn) {
    // O12, 30.4.4.4: an unconditional edge-sensitive path for the same
    // terminals does not turn the fallback off. A rising source makes both
    // apply and 3 wins; a falling one only the fallback, 7.
    Cell cell;
    auto edge = fallback(cell, 0, 3);
    edge.enable = k::ModulePathEnable::Always;
    edge.edge = k::ModulePathEdge::Pos;
    edge.group = k::kNoModulePathCondition;
    const std::array paths{edge, fallback(cell, 0, 7)};
    auto& scheduler = cell.ctx.scheduler();
    ASSERT_EQ(scheduler.configureModulePaths(paths), E::None);
    ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
    Script script{cell,
                  {{10, Act::A, 1}, {10, Act::Drive, 1}, {20, Act::A, 0}, {20, Act::Drive, 0}}};
    script.start();
    EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
    EXPECT_EQ(cell.notices,
              (std::vector<std::pair<std::uint64_t, R>>{{13, range(1)}, {27, range(0)}}));
}
TEST(ModulePathConditions, IdenticalPendingAndCancellationDoNotReevaluateOrRetime) {
    Cell cell;
    PathConditions conditions{cell};
    conditions.inputB = true;
    const std::array paths{conditioned(cell, 0, 0, 9), fallback(cell, 0, 3)};
    auto& scheduler = cell.ctx.scheduler();
    ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
    ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
    Script script{cell,
                  {{20, Act::B, 1},
                   {21, Act::A, 1},
                   {21, Act::Drive, 1},
                   {22, Act::B, 0},
                   {23, Act::Drive, 1},
                   {24, Act::Drive, 0},
                   {31, Act::Check, 0},
                   {40, Act::A, 0},
                   {40, Act::Drive, 1}}};
    script.start();
    EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
    ASSERT_EQ(cell.notices.size(), 1U);
    EXPECT_EQ(cell.notices[0].first, 43U);
    EXPECT_EQ(conditions.calls[0], 2U);
}
TEST(ModulePathConditions, ConditionOnlyChangePreservesForcedPendingDeadline) {
    Cell cell;
    PathConditions conditions{cell};
    conditions.inputB = true;
    const std::array paths{conditioned(cell, 0, 0, 9), fallback(cell, 0, 3)};
    auto& scheduler = cell.ctx.scheduler();
    ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
    ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
    Script script{cell,
                  {{20, Act::B, 1},
                   {21, Act::A, 1},
                   {21, Act::Drive, 1},
                   {22, Act::Force, 0},
                   {23, Act::B, 0},
                   {31, Act::Check, 0},
                   {32, Act::Release},
                   {32, Act::Check, 1}}};
    script.start();
    EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
    EXPECT_EQ(conditions.calls[0], 1U);
    EXPECT_EQ(state(cell.ctx, 0).committed, range(1));
}
TEST(ModulePathConditions, DisabledNewerSourceDoesNotEraseOlderEligibleClock) {
    for (unsigned enabled = 0; enabled < 2; ++enabled) {
        Cell cell;
        PathConditions conditions{cell, {{{1, 0}, {enabled, 0}}}};
        auto newer = conditioned(cell, 1, 1, 3);
        newer.source = {cell.b, 0, 0, 1};
        newer.sourceIdentity = cell.b.index();
        const std::array paths{conditioned(cell, 0, 0, 9), newer};
        auto& scheduler = cell.ctx.scheduler();
        ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
        ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
        Script script{cell,
                      {{10, Act::A, 1}, {10, Act::Drive, 1}, {40, Act::B, 1}, {40, Act::Drive, 0}}};
        script.start();
        EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
        ASSERT_EQ(cell.notices.size(), 2U);
        EXPECT_EQ(cell.notices[0].first, 19U);
        EXPECT_EQ(cell.notices[1].first, enabled ? 43U : 40U);
    }
}
TEST(ModulePathConditions, InvalidGroupsAndEvaluatorsLeaveRegistrationRetryable) {
    for (unsigned mode = 0; mode < 16; ++mode) {
        SCOPED_TRACE(mode);
        Cell cell;
        PathConditions conditions{cell};
        const std::vector good{conditioned(cell, 0, 0, 3), fallback(cell, 0, 7)};
        auto paths = good;
        auto evaluator = conditions.evaluator();
        switch (mode) {
            case 0: evaluator.read = nullptr; break;
            case 1: evaluator.count = 0; break;
            case 2: paths[0].condition = 2; break;
            case 3: paths[0].group = k::kNoModulePathCondition; break;
            // A conditional path may be edge-sensitive (30.4.4.3); the
            // fallback may not (30.4.4.4).
            case 4: paths[1].edge = k::ModulePathEdge::Pos; break;
            case 5: paths[1].group = 1; break;
            case 6: paths[1].condition = 0; break;
            case 7: paths[1].sourceIdentity = k::kNoModulePathCondition; break;
            case 8: paths.push_back({cell.source, 0, k::ModulePathEdge::Any, delay(3)}); break;
            // An unconditional simple path for the same terminals as the
            // fallback; an edge-sensitive one may stand beside it (O12).
            case 9:
                paths.push_back({cell.source, 0, k::ModulePathEdge::Any, delay(3)});
                paths.back().sourceIdentity = paths[1].sourceIdentity;
                paths.back().destinationIdentity = paths[1].destinationIdentity;
                break;
            case 10: paths[1].source = {cell.b, 0, 0, 1}; break;
            case 11: paths[0].enable = static_cast<k::ModulePathEnable>(99); break;
            case 12: paths[0].enable = k::ModulePathEnable::Always; break;
            case 13: paths[0].sourceIdentity = k::kNoModulePathCondition; break;
            case 14: paths[1].sourceIdentity = 99; break;
            case 15: paths[1].destinationIdentity = 99; break;
            default: FAIL();
        }
        auto& scheduler = cell.ctx.scheduler();
        EXPECT_NE(scheduler.configureModulePaths(paths, evaluator), E::None);
        ASSERT_EQ(scheduler.configureModulePaths(good, conditions.evaluator()), E::None);
        EXPECT_EQ(state(cell.ctx, 0).committed, range(0));
    }
}
TEST(ModulePathConditions, FailedAndDetachedEvaluatorsCannotPublishOrLoseOwnedPendingValue) {
    for (bool detach : {false, true}) {
        Cell cell;
        PathConditions conditions{cell, {{{1, 0}, {0, 0}}}};
        const auto path = conditioned(cell, 0, 0, 7);
        auto& scheduler = cell.ctx.scheduler();
        ASSERT_EQ(scheduler.configureModulePaths({&path, 1}, conditions.evaluator()), E::None);
        ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
        if (detach) {
            ASSERT_EQ(scheduler.driveStrength(0, range(1)), E::None);
            scheduler.detachModulePathEvaluator(&conditions);
            EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
            EXPECT_EQ(cell.read(), range(1));
        } else {
            conditions.fail = true;
        }
        const auto before = state(cell.ctx, 0);
        EXPECT_EQ(scheduler.driveStrength(0, detach ? range(0) : range(1)), E::InvalidValue);
        const auto after = state(cell.ctx, 0);
        EXPECT_EQ(after.committed, before.committed);
        EXPECT_EQ(after.hasPending, before.hasPending);
        EXPECT_EQ(after.generation, before.generation);
        if (!detach) {
            EXPECT_EQ(scheduler.reason(), k::EndReason::ResourceLimit);
        }
    }
}
TEST(ModulePathConditions, ConditionalRegistrationAllocationFailureIsTransactional) {
    unsigned failures = 0, successes = 0;
    for (unsigned budget = 0; budget < 16; ++budget) {
        PathFailingMemory memory;
        k::Context ctx(k::OutputDestinations{}, nullptr, &memory);
        const auto a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        const auto q = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        const R initial = range(0);
        ASSERT_EQ(ctx.scheduler().enableStrengths(q, {&initial, 1}), E::None);
        const k::StrengthNodeSpec node{{q, 0, 0, 1}};
        const k::StrengthOriginSpec origin{0, initial};
        ASSERT_EQ(ctx.scheduler().configureStrengthDrivers({&node, 1}, {&origin, 1}), E::None);
        k::ModulePathSpec path{{a, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(5)};
        path.enable = k::ModulePathEnable::Condition;
        path.condition = path.group = 0;
        path.sourceIdentity = a.index();
        path.destinationIdentity = q.index();
        const k::ModulePathEvaluator evaluator{+[](void*, std::uint32_t, k::W4& out) noexcept {
                                                   out = {1, 0};
                                                   return true;
                                               },
                                               nullptr, 1};
        memory.remaining = budget;
        const auto error = ctx.scheduler().configureModulePaths({&path, 1}, evaluator);
        memory.remaining = SIZE_MAX;
        if (error == E::ResourceLimit) {
            ++failures;
            EXPECT_EQ(state(ctx, 0).committed, initial);
            ASSERT_EQ(ctx.scheduler().configureModulePaths({&path, 1}, evaluator), E::None);
        } else {
            ++successes;
            ASSERT_EQ(error, E::None);
        }
        ASSERT_EQ(ctx.scheduler().startStrengthDrivers(), E::None);
        ASSERT_EQ(ctx.scheduler().driveStrength(0, range(1)), E::None);
        EXPECT_EQ(ctx.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(ctx.scheduler().time(), 5U);
    }
    EXPECT_GT(failures, 0U);
    EXPECT_GT(successes, 0U);
}
TEST(ModulePathConditions, IndependentContextsOwnTheirEvaluatorCachesAndGroups) {
    Cell first, second;
    PathConditions firstConditions{first, {{{1, 0}, {0, 0}}}};
    PathConditions secondConditions{second};
    const std::array firstPaths{conditioned(first, 0, 0, 3), fallback(first, 0, 7)};
    const std::array secondPaths{conditioned(second, 0, 0, 3), fallback(second, 0, 7)};
    ASSERT_EQ(first.ctx.scheduler().configureModulePaths(firstPaths, firstConditions.evaluator()),
              E::None);
    ASSERT_EQ(
        second.ctx.scheduler().configureModulePaths(secondPaths, secondConditions.evaluator()),
        E::None);
    ASSERT_EQ(first.ctx.scheduler().startStrengthDrivers(), E::None);
    ASSERT_EQ(second.ctx.scheduler().startStrengthDrivers(), E::None);
    ASSERT_EQ(first.ctx.scheduler().driveStrength(0, range(1)), E::None);
    ASSERT_EQ(second.ctx.scheduler().driveStrength(0, range(1)), E::None);
    EXPECT_EQ(first.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(second.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(first.ctx.scheduler().time(), 3U);
    EXPECT_EQ(second.ctx.scheduler().time(), 7U);
    EXPECT_EQ(firstConditions.calls[0], 1U);
    EXPECT_EQ(secondConditions.calls[0], 1U);
}
TEST(ModulePathConditions, AliasedPhysicalTerminalsKeepDeclarationGroupsIndependent) {
    for (bool aliasDestination : {false, true}) {
        Cell cell;
        PathConditions conditions{cell, {{{1, 0}, {0, 0}}}};
        auto first = conditioned(cell, 0, 0, 9);
        auto firstFallback = fallback(cell, 0, 3);
        auto second = conditioned(cell, 1, 1, 11);
        auto secondFallback = fallback(cell, 1, 7);
        if (aliasDestination) {
            second.destinationIdentity = secondFallback.destinationIdentity = 99;
        } else {
            second.sourceIdentity = secondFallback.sourceIdentity = 99;
        }
        const std::array paths{first, firstFallback, second, secondFallback};
        auto& scheduler = cell.ctx.scheduler();
        ASSERT_EQ(scheduler.configureModulePaths(paths, conditions.evaluator()), E::None);
        ASSERT_EQ(scheduler.startStrengthDrivers(), E::None);
        Script script{cell, {{20, Act::A, 1}, {20, Act::Drive, 1}}};
        script.start();
        EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
        ASSERT_EQ(cell.notices.size(), 1U);
        EXPECT_EQ(cell.notices[0].first, 27U);
        EXPECT_EQ(conditions.calls, (std::array<unsigned, 2>{1, 1}));
    }
}

// P6 M2 (docs/notes/p6-pulse-control-proposal.md section 4, O15): pulse
// control at a module path output, with the expected changes worked out
// from the section by hand.
using Notices = std::vector<std::pair<std::uint64_t, R>>;
using Outcome = std::pair<k::PulseKind, std::uint64_t>;
struct Outcomes {
    std::vector<Outcome> seen;
    static void record(void* raw, k::PulseKind kind, std::uint32_t, std::uint64_t time) noexcept {
        try {
            static_cast<Outcomes*>(raw)->seen.emplace_back(kind, time);
        } catch (...) {
            // No allocation exception can cross a native observer callback.
            std::terminate();
        }
    }
};
// A rise (01) of `rise` and a fall (10, the second in the kernel's order)
// of `fall`; the tests use no other transition.
k::ModulePathDelays riseFall(std::uint64_t rise, std::uint64_t fall) {
    auto d = delay(rise);
    d[1] = fall;
    return d;
}
k::ModulePathSpec limited(const Cell& c, k::ModulePathDelays delays, k::ModulePathPulseLimits kind,
                          std::uint64_t reject, std::uint64_t error) {
    k::ModulePathSpec spec{c.source, 0, k::ModulePathEdge::Any, delays};
    spec.pulseLimits = kind;
    spec.pulseReject = reject;
    spec.pulseError = error;
    return spec;
}
// Each change of the source drives the cell's functional value at once. The
// source starts at 0: a cell that starts at 1 first sets it to 1, which
// leaves the output as it is.
std::vector<Step> pulses(std::initializer_list<std::pair<std::uint64_t, unsigned>> changes) {
    std::vector<Step> steps;
    for (const auto& [time, value] : changes) {
        steps.push_back({time, Act::A, value});
        steps.push_back({time, Act::Drive, value});
    }
    return steps;
}
Outcomes runPulses(Cell& c, std::vector<k::ModulePathSpec> paths, std::vector<Step> steps) {
    Outcomes outcomes;
    c.ctx.scheduler().setPulseHook({&Outcomes::record, &outcomes});
    EXPECT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::None);
    EXPECT_EQ(c.ctx.scheduler().startStrengthDrivers(), E::None);
    Script script{c, std::move(steps)};
    script.start();
    EXPECT_EQ(c.ctx.scheduler().run(), k::EndReason::Quiescent);
    return outcomes;
}

TEST(ModulePathPulses, TickLimitsRejectFilterAndPass) {
    // PATHPULSE$ = (2, 5) at a delay of 10: widths 1, 3 and 6.
    Cell c;
    const auto outcomes =
        runPulses(c, {limited(c, delay(10), k::ModulePathPulseLimits::Ticks, 2, 5)},
                  pulses({{20, 1}, {21, 0}, {41, 1}, {44, 0}, {64, 1}, {70, 0}}));
    // The filtered pulse is x from its leading edge to its trailing one,
    // spanning the strong 0 before it and its strong 1.
    EXPECT_EQ(c.notices, (Notices{{51, range(3)}, {54, range(0)}, {74, range(1)}, {80, range(0)}}));
    EXPECT_EQ(outcomes.seen, (std::vector<Outcome>{{k::PulseKind::ModulePathRejected, 21},
                                                   {k::PulseKind::ModulePathFiltered, 44}}));
}
TEST(ModulePathPulses, PercentLimitsCompareWithoutRounding) {
    // 50% of a delay of 5 is 2.5: a pulse of 2 is rejected, one of 3 passes.
    Cell c;
    const auto outcomes =
        runPulses(c, {limited(c, delay(5), k::ModulePathPulseLimits::Percent, 50, 50)},
                  pulses({{20, 1}, {22, 0}, {40, 1}, {43, 0}}));
    EXPECT_EQ(c.notices, (Notices{{45, range(1)}, {48, range(0)}}));
    EXPECT_EQ(outcomes.seen, (std::vector<Outcome>{{k::PulseKind::ModulePathRejected, 22}}));
    // Checked at run time, so that a mistake in the comparison still builds
    // (tools/mutants.py).
    constexpr auto most = std::numeric_limits<std::uint64_t>::max();
    constexpr auto percent = k::ModulePathPulseLimits::Percent;
    EXPECT_TRUE(k::pulseBelow(percent, 2, 50, 5));
    EXPECT_FALSE(k::pulseBelow(percent, 3, 50, 5));
    // Half of the largest delay is ...807.5: no product overflows.
    EXPECT_TRUE(k::pulseBelow(percent, 9223372036854775807U, 50, most));
    EXPECT_FALSE(k::pulseBelow(percent, 9223372036854775808U, 50, most));
    EXPECT_TRUE(k::pulseBelow(percent, most - 1, 100, most));
    EXPECT_FALSE(k::pulseBelow(percent, most, 100, most));
    EXPECT_FALSE(k::pulseBelow(percent, 0, 0, most));
    EXPECT_TRUE(k::pulseBelow(k::ModulePathPulseLimits::Ticks, 4, 5, 1));
    EXPECT_FALSE(k::pulseBelow(k::ModulePathPulseLimits::Ticks, 5, 5, 1));
}
// P6 M7 (VPI_SPEC.md): vpi_get_delays reads a percentage limit as the least
// whole number of ticks not below it; a pulse is narrower than that number
// exactly when pulseBelow rejects it.
TEST(ModulePathPulses, LimitInTicksIsTheBoundaryThatPulseBelowApplies) {
    constexpr auto percent = k::ModulePathPulseLimits::Percent;
    constexpr auto most = std::numeric_limits<std::uint64_t>::max();
    std::vector<std::uint64_t> delays;
    for (std::uint64_t d = 0; d <= 401; ++d)
        delays.push_back(d);
    for (std::uint64_t d : {most, most - 1, most - 99, most / 100 * 100, std::uint64_t{1} << 63,
                            (std::uint64_t{1} << 63) + 37, std::uint64_t{1000000007}})
        delays.push_back(d);
    std::uint64_t wrong = 0, checked = 0;
    for (const auto delay : delays) {
        for (std::uint64_t limit = 0; limit <= 100; ++limit) {
            const auto ticks = k::pulseLimitTicks(percent, limit, delay);
            ++checked;
            // Small delays: the product fits, so the ceiling is computed plainly.
            if (delay <= 401 && ticks != (limit * delay + 99) / 100) ++wrong;
            if (ticks > 0 && !k::pulseBelow(percent, ticks - 1, limit, delay)) ++wrong;
            if (k::pulseBelow(percent, ticks, limit, delay)) ++wrong;
        }
    }
    EXPECT_EQ(wrong, 0U);
    EXPECT_EQ(checked, delays.size() * 101);
    EXPECT_EQ(k::pulseLimitTicks(percent, 30, 41), 13U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 50, 5), 3U);
    // Large delays, with the ceilings computed exactly elsewhere.
    EXPECT_EQ(k::pulseLimitTicks(percent, 30, most), 5534023222112865485U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 70, most), 12912720851596686131U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 1, most), 184467440737095517U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 99, most - 1), 18262276632972456098U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 33, (std::uint64_t{1} << 63) + 37), 3043712772162076029U);
    EXPECT_EQ(k::pulseLimitTicks(percent, 100, most), most);
    EXPECT_EQ(k::pulseLimitTicks(k::ModulePathPulseLimits::Ticks, 7, 1), 7U);
}
// P6 M7 step 3 (VPI_SPEC.md; proposal section 4): the kernel spreads the
// values written as the front spreads those declared.
TEST(ModulePathWrites, KernelSpreadsValuesAsTheFrontDoes) {
    std::uint64_t seed = 0x9e3779b97f4a7c15U;
    const auto next = [&] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed % 50;
    };
    std::uint64_t compared = 0;
    for (const std::size_t count : {1U, 2U, 3U, 6U, 12U}) {
        for (int round = 0; round < 200; ++round) {
            std::vector<std::uint64_t> values;
            std::vector<std::optional<std::uint64_t>> declared;
            for (std::size_t i = 0; i < count; ++i) {
                values.push_back(next());
                declared.emplace_back(values.back());
            }
            const auto kernel = k::modulePathDelays(values);
            const auto front = kirimasim::sir::normalizeModulePathDelays(declared);
            if (!kernel || !front) FAIL() << "a count of " << count << " was refused";
            EXPECT_EQ(*kernel, *front) << "count " << count << " round " << round;
            ++compared;
        }
    }
    EXPECT_EQ(compared, 1000U);
    EXPECT_FALSE(k::modulePathDelays(std::vector<std::uint64_t>(4, 1)));
}
TEST(ModulePathWrites, RefusedWritesChangeNothing) {
    Cell c;
    auto& s = c.ctx.scheduler();
    const std::array<std::uint32_t, 1> first{0};
    EXPECT_EQ(s.writeModulePathDelays(first, delay(3), nullptr), E::InvalidTarget);
    auto far = riseFall(10, 20);
    far[2] = std::nullopt;  // 0z: 2^64 ticks or more
    const std::array<k::ModulePathSpec, 2> paths{
        limited(c, riseFall(10, 20), k::ModulePathPulseLimits::Percent, 30, 70),
        limited(c, far, k::ModulePathPulseLimits::Percent, 100, 100)};
    ASSERT_EQ(s.configureModulePaths(paths), E::None);
    const auto before0 = *s.modulePathAt(0);
    const auto before1 = *s.modulePathAt(1);
    k::ModulePathTransitionLimits backwards{};
    backwards.reject.fill(5);
    backwards.error.fill(5);
    backwards.error[7] = 4;
    auto unbounded = delay(3);
    unbounded[11] = std::nullopt;
    const std::array<std::uint32_t, 2> both{0, 1};
    const std::array<std::uint32_t, 2> beyond{0, 2};
    EXPECT_EQ(s.writeModulePathDelays({}, delay(3), nullptr), E::InvalidShape);
    EXPECT_EQ(s.writeModulePathDelays(beyond, delay(3), nullptr), E::InvalidShape);
    EXPECT_EQ(s.writeModulePathDelays(both, unbounded, nullptr), E::InvalidValue);
    EXPECT_EQ(s.writeModulePathDelays(both, delay(3), &backwards), E::InvalidValue);
    // The second row's 0z limit is a percentage of no whole number of ticks.
    EXPECT_EQ(s.writeModulePathDelays(both, delay(3), nullptr), E::InvalidValue);
    for (const auto& [order, before] : {std::pair{0U, &before0}, std::pair{1U, &before1}}) {
        const auto* now = s.modulePathAt(order);
        if (!now) FAIL() << "row " << order << " is gone";
        EXPECT_EQ(now->delays, before->delays);
        EXPECT_EQ(now->pulseLimits, k::ModulePathPulseLimits::Percent);
        EXPECT_EQ(now->pulseReject, before->pulseReject);
        EXPECT_EQ(now->pulseError, before->pulseError);
    }
    // Only the first row: 30% and 70% of 10 and 20, kept as ticks.
    EXPECT_EQ(s.writeModulePathDelays(first, riseFall(4, 6), nullptr), E::None);
    const auto* written = s.modulePathAt(0);
    if (!written) FAIL() << "row 0 is gone";
    EXPECT_EQ(written->delays, riseFall(4, 6));
    EXPECT_EQ(written->pulseLimits, k::ModulePathPulseLimits::Transitions);
    EXPECT_EQ(s.modulePathLimitTicks(0, 0), (std::pair<std::uint64_t, std::uint64_t>{3, 7}));
    EXPECT_EQ(s.modulePathLimitTicks(0, 1), (std::pair<std::uint64_t, std::uint64_t>{6, 14}));
    EXPECT_EQ(s.modulePathLimitTicks(1, 0), (std::pair<std::uint64_t, std::uint64_t>{10, 10}));
    EXPECT_EQ(s.modulePathLimitTicks(1, 2), std::nullopt);
    EXPECT_EQ(s.modulePathLimitTicks(2, 0), std::nullopt);
    EXPECT_EQ(s.modulePathLimitTicks(0, 12), std::nullopt);
    // Written limits stay as they are when the delays alone change again.
    EXPECT_EQ(s.writeModulePathDelays(first, delay(9), nullptr), E::None);
    EXPECT_EQ(s.modulePathLimitTicks(0, 1), (std::pair<std::uint64_t, std::uint64_t>{6, 14}));
    // PATHPULSE$ ticks are the same for every transition.
    Cell d;
    const auto ticks = limited(d, riseFall(10, 20), k::ModulePathPulseLimits::Ticks, 2, 5);
    ASSERT_EQ(d.ctx.scheduler().configureModulePaths({&ticks, 1}), E::None);
    EXPECT_EQ(d.ctx.scheduler().writeModulePathDelays(first, delay(1), nullptr), E::None);
    for (unsigned t = 0; t < 12; ++t)
        EXPECT_EQ(d.ctx.scheduler().modulePathLimitTicks(0, t),
                  (std::pair<std::uint64_t, std::uint64_t>{2, 5}));
}
// A write during the run: a transition already scheduled keeps its time;
// later ones take the new delays and limits (proposal section 4).
TEST(ModulePathWrites, LaterTransitionsTakeTheWrite) {
    Cell c;
    Outcomes outcomes;
    auto& s = c.ctx.scheduler();
    s.setPulseHook({&Outcomes::record, &outcomes});
    const auto path = limited(c, delay(10), k::ModulePathPulseLimits::Percent, 100, 100);
    ASSERT_EQ(s.configureModulePaths({&path, 1}), E::None);
    ASSERT_EQ(s.startStrengthDrivers(), E::None);
    const std::array<std::uint32_t, 1> first{0};
    auto steps =
        pulses({{20, 1}, {40, 0}, {60, 1}, {63, 0}, {120, 1}, {123, 0}, {160, 1}, {165, 0}});
    steps.push_back({25, Act::Hook, 0});
    steps.push_back({100, Act::Hook, 1});
    std::stable_sort(steps.begin(), steps.end(),
                     [](const Step& a, const Step& b) { return a.time < b.time; });
    Script script{c, std::move(steps)};
    script.hook = [&](unsigned which) {
        if (which == 0) {
            // Rise 4 and fall 16; the limits stay 100% of 10, as ticks.
            EXPECT_EQ(s.writeModulePathDelays(first, riseFall(4, 16), nullptr), E::None);
            return;
        }
        // Rise 6 and fall 4, with a reject limit of 1 and an error limit of 2.
        k::ModulePathTransitionLimits limits{};
        limits.reject.fill(1);
        limits.error.fill(2);
        EXPECT_EQ(s.writeModulePathDelays(first, riseFall(6, 4), &limits), E::None);
    };
    script.start();
    EXPECT_EQ(s.run(), k::EndReason::Quiescent);
    // 20: due at 30 under the old delay, kept. 40: the fall of 16. 63: a
    // pulse of 15, not below the limit of 10 ticks kept from before, which
    // 100% of the new fall delay would have rejected. 123: a pulse of 1
    // filtered to x. 165: a pulse of 3 passes.
    EXPECT_EQ(c.notices, (Notices{{30, range(1)},
                                  {56, range(0)},
                                  {64, range(1)},
                                  {79, range(0)},
                                  {126, range(3)},
                                  {127, range(0)},
                                  {166, range(1)},
                                  {169, range(0)}}));
    EXPECT_EQ(outcomes.seen, (std::vector<Outcome>{{k::PulseKind::ModulePathFiltered, 123}}));
}
TEST(ModulePathPulses, NegativePulseIsHiddenOrShownOnEventOrOnDetect) {
    // Figure 30-7: a fall of 6 at 10, then a rise of 4 at 11, due at 15
    // before the fall at 16.
    struct Row {
        bool show, onDetect;
        Notices notices;
        k::PulseKind kind;
    };
    for (const auto& row :
         {Row{false, false, {}, k::PulseKind::ModulePathCancelled},
          Row{true, false, {{15, range(3)}, {16, range(1)}}, k::PulseKind::ModulePathShown},
          Row{true, true, {{11, range(3)}, {16, range(1)}}, k::PulseKind::ModulePathShown}}) {
        SCOPED_TRACE(row.show * 2 + row.onDetect);
        Cell c(1);
        auto spec = limited(c, riseFall(4, 6), k::ModulePathPulseLimits::Percent, 100, 100);
        spec.showCancelled = row.show;
        spec.onDetect = row.onDetect;
        const auto outcomes = runPulses(c, {spec}, pulses({{1, 1}, {10, 0}, {11, 1}}));
        EXPECT_EQ(c.notices, row.notices);
        EXPECT_EQ(outcomes.seen, (std::vector<Outcome>{{row.kind, 11}}));
    }
}
TEST(ModulePathPulses, ZeroLengthXIsNotPublished) {
    // A fall at 10 due at 16 and a rise at 12 due at 16: on-event the x
    // would begin and end at 16, so the pulse is cancelled; on-detect it
    // runs from 12 to 16.
    for (const bool onDetect : {false, true}) {
        SCOPED_TRACE(onDetect);
        Cell c(1);
        auto spec = limited(c, riseFall(4, 6), k::ModulePathPulseLimits::Percent, 100, 100);
        spec.showCancelled = true;
        spec.onDetect = onDetect;
        const auto outcomes = runPulses(c, {spec}, pulses({{1, 1}, {10, 0}, {12, 1}}));
        EXPECT_EQ(c.notices, (onDetect ? Notices{{12, range(3)}, {16, range(1)}} : Notices{}));
        EXPECT_EQ(outcomes.seen,
                  (std::vector<Outcome>{
                      {onDetect ? k::PulseKind::ModulePathShown : k::PulseKind::ModulePathCancelled,
                       12}}));
    }
}
TEST(ModulePathPulses, OnDetectHidesEveryPendingTransition) {
    // Reject 0% and error 20% of 10: a rise due at 30 and a fall due at 33
    // are both pending when a rise at 24, due at 34, makes a pulse of 1.
    Cell c;
    auto spec = limited(c, delay(10), k::ModulePathPulseLimits::Percent, 0, 20);
    spec.onDetect = true;
    const auto outcomes = runPulses(c, {spec}, pulses({{20, 1}, {23, 0}, {24, 1}}));
    EXPECT_EQ(c.notices, (Notices{{24, range(3)}, {34, range(1)}}));
    EXPECT_EQ(outcomes.seen, (std::vector<Outcome>{{k::PulseKind::ModulePathFiltered, 24}}));
}
TEST(ModulePathPulses, LimitsComeFromTheSelectedPathAndTheFirstOnATie) {
    // Two paths from one source with one delay: a tie that the first path
    // given wins, so its limits decide a pulse of 3.
    for (const bool filterFirst : {true, false}) {
        SCOPED_TRACE(filterFirst);
        Cell c;
        const auto filter = limited(c, delay(10), k::ModulePathPulseLimits::Ticks, 2, 5);
        const auto reject = limited(c, delay(10), k::ModulePathPulseLimits::Ticks, 4, 8);
        const auto outcomes =
            runPulses(c, filterFirst ? std::vector{filter, reject} : std::vector{reject, filter},
                      pulses({{20, 1}, {23, 0}}));
        EXPECT_EQ(c.notices, (filterFirst ? Notices{{30, range(3)}, {33, range(0)}} : Notices{}));
        EXPECT_EQ(outcomes.seen,
                  (std::vector<Outcome>{{filterFirst ? k::PulseKind::ModulePathFiltered
                                                     : k::PulseKind::ModulePathRejected,
                                         23}}));
    }
}
TEST(ModulePathPulses, RegistrationRejectsBadLimitsAndDisagreeingFlagsAtomically) {
    for (unsigned mode = 0; mode < 6; ++mode) {
        SCOPED_TRACE(mode);
        Cell c;
        const auto valid = limited(c, delay(10), k::ModulePathPulseLimits::Ticks, 200, 300);
        std::vector paths{valid, valid};
        switch (mode) {
            case 0: paths[0].pulseLimits = static_cast<k::ModulePathPulseLimits>(9); break;
            case 1: paths[0].pulseReject = 301; break;
            case 2:
                paths[0].pulseLimits = k::ModulePathPulseLimits::Percent;
                paths[0].pulseReject = 50;
                paths[0].pulseError = 101;
                break;
            case 3:
                paths[0].pulseLimits = k::ModulePathPulseLimits::Percent;
                paths[0].pulseReject = 60;
                paths[0].pulseError = 40;
                break;
            case 4: paths[1].showCancelled = true; break;
            case 5: paths[1].onDetect = true; break;
            default: FAIL() << "unknown invalid-limit case";
        }
        EXPECT_EQ(c.ctx.scheduler().configureModulePaths(paths), E::InvalidValue);
        // Nothing was kept: the valid rows still register, and tick limits
        // may pass 100.
        const std::vector good{valid, valid};
        EXPECT_EQ(c.ctx.scheduler().configureModulePaths(good), E::None);
    }
}
}  // namespace
