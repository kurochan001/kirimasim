// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verify.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <memory_resource>
#include <new>
#include <string>
#include <vector>

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;
struct ClockRig {
    k::Context c;
    k::SlotId clock, source, target, secondSource, secondTarget;
    k::EventId event;
    k::ProcessId writer, reader;
    unsigned phase = 0, reads = 0, width;
    bool nba;
    std::vector<std::uint64_t> expected;
    explicit ClockRig(unsigned bits, bool nonblocking, k::Group group)
        : clock(c.store().add(k::Domain::Two, 1, 1, k::Init::Zero)),
          source(c.store().add(k::Domain::Four, bits, 1, k::Init::X)),
          target(c.store().add(k::Domain::Four, bits, 1, k::Init::X)),
          secondSource(c.store().add(k::Domain::Two, 32, 1, k::Init::Zero)),
          secondTarget(c.store().add(k::Domain::Two, 32, 1, k::Init::Zero)),
          event(c.scheduler().addEvent()), width(bits), nba(nonblocking) {
        writer = c.scheduler().addProcess(write, this, group);
        reader = c.scheduler().addProcess(read, this, k::Group::Active);
    }
    static kirima_status write(kirima_context*, void* raw) {
        auto& r = *static_cast<ClockRig*>(raw);
        auto& sched = r.c.scheduler();
        if (r.phase == 5) return KIRIMA_DONE;
        // Independent reference: raw storage on entry to this time slot.
        const auto* before = r.c.store().element(r.source, 0);
        const auto words = std::size_t{k::wordsFor(r.width)} * 2;
        r.expected.assign(before, before + words);
        std::vector<std::uint64_t> value(words);
        for (std::size_t word = 0; word < k::wordsFor(r.width); ++word) {
            value[word * 2] = (r.phase & 1U) != 0 ? ~std::uint64_t{0} : 0;
            value[word * 2 + 1] = (r.phase & 2U) != 0 ? ~std::uint64_t{0} : 0;
        }
        const std::uint64_t zero = 0, one = 1, data = r.phase + 1;
        sched.write({r.clock}, &zero);
        sched.write({r.source}, value.data());
        sched.write({r.secondSource}, &data);
        if (r.nba)
            sched.scheduleNba(r.writer, {r.clock}, &one, 0);
        else
            sched.write({r.clock}, &one);
        ++r.phase;
        sched.waitDelay(r.writer, 17);
        return KIRIMA_WAITING;
    }
    static kirima_status read(kirima_context*, void* raw) {
        auto& r = *static_cast<ClockRig*>(raw);
        if (r.reads != 0) {
            EXPECT_TRUE(
                std::equal(r.expected.begin(), r.expected.end(), r.c.store().element(r.target, 0)));
            EXPECT_EQ(*r.c.store().element(r.secondTarget, 0), r.phase - 1);
            EXPECT_EQ(r.c.scheduler().time(), (r.phase - 1) * 17);
        }
        if (r.reads++ == 5) return KIRIMA_DONE;
        r.c.scheduler().waitNamed(r.reader, r.event);
        return KIRIMA_WAITING;
    }
    k::ClockingError registerBlock() {
        const std::array inputs{k::ClockingInput{{source}, {target}},
                                k::ClockingInput{{secondSource}, {secondTarget}}};
        return c.scheduler().addClockingBlock({{clock}, k::Edge::Pos}, event, inputs);
    }
};
TEST(Clocking, SnapshotPublicationAcrossWidthsValuesAndEvaluationSets) {
    for (const auto width : {1U, 32U, 65U, 129U})
        for (const auto group : {k::Group::Active, k::Group::Reactive})
            for (const bool nba : {false, true}) {
                SCOPED_TRACE(width);
                SCOPED_TRACE(nba);
                SCOPED_TRACE(static_cast<int>(group));
                ClockRig r(width, nba, group);
                ASSERT_EQ(r.registerBlock(), k::ClockingError::None);
                r.c.scheduler().start(r.reader);
                r.c.scheduler().start(r.writer);
                r.c.scheduler().run();
                EXPECT_EQ(r.reads, 6U);
                EXPECT_EQ(r.c.scheduler().time(), 85U);
            }
}
TEST(Clocking, OnlyTrueConditionsPublishAtMatchingChanges) {
    for (const auto group : {k::Group::Active, k::Group::Reactive}) {
        for (const bool nba : {false, true}) {
            ClockRig r(65, nba, group);
            auto& sched = r.c.scheduler();
            const std::array inputs{k::ClockingInput{{r.source}, {r.target}},
                                    k::ClockingInput{{r.secondSource}, {r.secondTarget}}};
            const auto add = [&](k::ClockingCondition condition) {
                return sched.addClockingBlock({{r.clock}, k::Edge::Pos}, r.event, inputs, {},
                                              condition);
            };
            unsigned n = 0;
            const k::ModulePathEvaluator evaluator{
                [](void* raw, std::uint32_t id, k::W4& value) noexcept {
                    constexpr std::array<k::W4, 5> table{{{1, 0}, {0, 0}, {1, 1}, {0, 1}, {1, 0}}};
                    auto& i = *static_cast<unsigned*>(raw);
                    if (id != 1 || i >= table.size()) return false;
                    value = table[i++];
                    return true;
                },
                &n, 2};
            EXPECT_EQ(add({0, {}}), k::ClockingError::Invalid);
            EXPECT_EQ(add({2, evaluator}), k::ClockingError::Invalid);
            ASSERT_EQ(add({1, evaluator}), k::ClockingError::None);
            sched.start(r.reader);
            sched.start(r.writer);
            sched.run();
            EXPECT_EQ(n, 5U);
            EXPECT_EQ(r.reads, 3U);  // Initial wait and two publications.
            EXPECT_EQ(*r.c.store().element(r.secondTarget, 0), 4U);
        }
    }
}

TEST(Clocking, AbortBeforePublishingAnyInputWhenAnExpressionFails) {
    for (bool nba : {false, true}) {
        ClockRig r(65, nba, k::Group::Active);
        auto& sched = r.c.scheduler();
        unsigned calls = 0;
        k::ClockingExpression read{
            [](void* user, std::uint32_t, std::span<std::uint64_t> words) noexcept {
                ++*static_cast<unsigned*>(user);
                std::ranges::fill(words, 42);
                return false;
            },
            &calls, 0, 1};
        std::array inputs{k::ClockingInput{{r.secondSource}, {r.secondTarget}, 0},
                          k::ClockingInput{{k::kNone}, {r.target}, 0, read}};
        const auto add = [&] {
            return sched.addClockingBlock({{r.clock}, k::Edge::Pos}, r.event, inputs);
        };
        inputs[1].expression.emplace(read).read = nullptr;
        EXPECT_EQ(add(), k::ClockingError::Invalid);
        inputs[1].expression.emplace(read).id = 1;
        EXPECT_EQ(add(), k::ClockingError::Invalid);
        inputs[1].expression = read;
        inputs[1].source.slot = r.source;
        EXPECT_EQ(add(), k::ClockingError::Invalid);
        inputs[1].source.slot = k::kNone;
        ASSERT_EQ(add(), k::ClockingError::None);
        sched.start(r.writer);
        sched.run();
        EXPECT_EQ(calls, 1U);
        EXPECT_EQ(r.phase, 1U);
        EXPECT_EQ(sched.reason(), k::EndReason::Internal);
        EXPECT_EQ(*r.c.store().element(r.secondTarget, 0), 0U);
        EXPECT_NE(*r.c.store().element(r.target, 0), 42U);
    }
}

TEST(Clocking, NoStartupEdgeOrQuiescenceRootAndContextIsolation) {
    ClockRig a(65, false, k::Group::Active), b(129, true, k::Group::Reactive);
    ASSERT_EQ(a.registerBlock(), k::ClockingError::None);
    ASSERT_EQ(b.registerBlock(), k::ClockingError::None);
    a.c.scheduler().start(a.reader);
    a.c.scheduler().run();
    EXPECT_EQ(a.reads, 1U);
    EXPECT_EQ(a.c.scheduler().time(), 0U);
    a.c.scheduler().kill(a.reader);
    const std::array<std::uint64_t, 4> one{~std::uint64_t{0}, 0, 1, 0};
    const std::uint64_t edge = 1;
    a.c.scheduler().write({a.source}, one.data());
    a.c.scheduler().write({a.clock}, &edge);
    a.c.scheduler().run();  // A tier can drain callbacks again at the same time.
    EXPECT_EQ(*a.c.store().element(a.target, 0), ~std::uint64_t{0});
    EXPECT_EQ(a.c.store().element(a.target, 0)[1], ~std::uint64_t{0});
    EXPECT_EQ(b.reads, 0U);
    EXPECT_EQ(*b.c.store().element(b.target, 0), ~std::uint64_t{0});
}
TEST(Clocking, InvalidRegistrationDoesNotInstallWatchers) {
    ClockRig r(65, false, k::Group::Active);
    auto& sched = r.c.scheduler();
    const k::ClockingInput valid{{r.source}, {r.target}};
    auto bad = valid;
    bad.source.slot = k::SlotId{10000};
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, r.event, {&bad, 1}),
              k::ClockingError::Invalid);
    bad = valid;
    bad.source.lsb = 65;
    bad.source.width = 1;
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, r.event, {&bad, 1}),
              k::ClockingError::Invalid);
    bad = valid;
    bad.target = bad.source;
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, r.event, {&bad, 1}),
              k::ClockingError::Invalid);
    const std::array duplicate{valid, valid};
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, r.event, duplicate),
              k::ClockingError::Invalid);
    ASSERT_EQ(r.registerBlock(), k::ClockingError::None);
    EXPECT_EQ(r.registerBlock(), k::ClockingError::Invalid);
    sched.run();
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, sched.addEvent(), {}),
              k::ClockingError::Invalid);
}
class ClockingMemory final : public std::pmr::memory_resource {
public:
    int remaining = -1;
    std::size_t live = 0;

private:
    void* do_allocate(std::size_t size, std::size_t align) override {
        if (remaining == 0) throw std::bad_alloc();
        if (remaining > 0) --remaining;
        void* result = std::pmr::new_delete_resource()->allocate(size, align);
        ++live;
        return result;
    }
    void do_deallocate(void* p, std::size_t size, std::size_t align) override {
        --live;
        std::pmr::new_delete_resource()->deallocate(p, size, align);
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};
TEST(Clocking, AllocationFailureRollsBackEveryRegistrationStage) {
    for (int fail = 0; fail < 4; ++fail) {
        ClockingMemory memory;
        {
            k::Context c({stdout, stderr}, nullptr, &memory);
            const auto clk = c.store().add(k::Domain::Two, 1, 1, k::Init::Zero);
            const auto src = c.store().add(k::Domain::Four, 129, 1, k::Init::X);
            const auto dst = c.store().add(k::Domain::Four, 129, 1, k::Init::X);
            const auto event = c.scheduler().addEvent();
            const k::ClockingInput input{{src}, {dst}};
            const auto before = memory.live;
            memory.remaining = fail;
            const auto result =
                c.scheduler().addClockingBlock(k::WaitItem{{clk}}, event, {&input, 1});
            if (fail < 3) {
                EXPECT_EQ(result, k::ClockingError::ResourceLimit);
                EXPECT_EQ(memory.live, before);
                EXPECT_EQ(c.scheduler().reason(), k::EndReason::ResourceLimit);
                EXPECT_TRUE(c.scheduler().memoryRanOut());
            } else
                EXPECT_EQ(result, k::ClockingError::None);
        }
        EXPECT_EQ(memory.live, 0U);
    }
}
TEST(Clocking, ValidateAllAlternativesBeforeRegisteringTheBlock) {
    ClockRig r(65, false, k::Group::Active);
    auto& sched = r.c.scheduler();
    const k::ClockingInput input{{r.source}, {r.target}, 0};
    const k::ClockingTrigger primary{{{r.clock}, k::Edge::Pos}};
    const auto add = [&](k::ClockingTrigger alternative) {
        const std::array triggers{primary, alternative};
        return sched.addClockingBlock(triggers, r.event, {&input, 1});
    };
    EXPECT_EQ(sched.addClockingBlock(std::span<const k::ClockingTrigger>{}, r.event, {}),
              k::ClockingError::Invalid);
    EXPECT_EQ(add({{{r.target}}}), k::ClockingError::Invalid);
    EXPECT_EQ(add({{{k::SlotId{10000}}}}), k::ClockingError::Invalid);
    EXPECT_EQ(add({{{r.secondTarget}}, k::ClockingCondition{1, {}}}), k::ClockingError::Invalid);
    ASSERT_EQ(add({{{r.secondTarget}}}), k::ClockingError::None);
    const k::ClockingInput collision{{r.secondSource}, {r.secondTarget}};
    EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, sched.addEvent(), {&collision, 1}),
              k::ClockingError::Invalid);
    const std::array<std::uint64_t, 1> initial{7};
    EXPECT_EQ(sched.addSampledInput({r.secondSource}, r.secondTarget, initial, {}),
              k::ClockingError::Invalid);
    const std::array<std::uint64_t, 4> value{47, 0, 0, 0};
    sched.write({r.source}, value.data());
    const std::uint64_t one = 1;
    sched.write({r.secondTarget}, &one);
    sched.run();
    EXPECT_EQ(*r.c.store().element(r.target, 0), 47U);
}

TEST(SampledValues, ARealIsSampledAsAWhole) {
    ClockRig r(8, false, k::Group::Active);
    auto& store = r.c.store();
    const auto source = store.add(k::Domain::Real, 64, 1, k::Init::Zero);
    const auto current = store.add(k::Domain::Real, 64, 1, k::Init::Zero);
    const auto previous = store.add(k::Domain::Real, 64, 1, k::Init::Zero);
    const std::array initial{std::bit_cast<std::uint64_t>(2.5)};
    const k::SampleHistory history{{{r.clock}, k::Edge::Neg}, previous};
    auto& sched = r.c.scheduler();
    EXPECT_EQ(sched.addSampledInput({source, 0, 0, 64}, current, initial, history),
              k::ClockingError::Invalid);
    ASSERT_EQ(sched.addSampledInput({source}, current, initial, history), k::ClockingError::None);
    EXPECT_EQ(*store.element(current, 0), initial[0]);
    EXPECT_EQ(*store.element(previous, 0), initial[0]);
}

TEST(SampledValues, RegistrationProtectsBothClockingAndSampleStorage) {
    const std::array<std::uint64_t, 4> initial{11U, 0U, 1U, 0U};
    for (const bool sampleFirst : {false, true}) {
        ClockRig r(65, false, k::Group::Active);
        auto& sched = r.c.scheduler();
        const auto current = r.c.store().add(k::Domain::Four, 65, 1, k::Init::X);
        const auto previous = r.c.store().add(k::Domain::Four, 65, 1, k::Init::X);
        const k::SampleHistory history{{{r.clock}, k::Edge::Neg}, previous};
        EXPECT_EQ(sched.addSampledInput({r.source}, previous, initial, history),
                  k::ClockingError::Invalid);
        EXPECT_EQ(sched.addSampledInput({r.source}, current, {}, history),
                  k::ClockingError::Invalid);
        if (sampleFirst) {
            ASSERT_EQ(sched.addSampledInput({r.source}, current, initial, history),
                      k::ClockingError::None);
            const k::ClockingInput collision{{r.source}, {previous}};
            EXPECT_EQ(sched.addClockingBlock(k::WaitItem{{r.clock}}, r.event, {&collision, 1}),
                      k::ClockingError::Invalid);
            ASSERT_EQ(r.registerBlock(), k::ClockingError::None);
        } else {
            ASSERT_EQ(r.registerBlock(), k::ClockingError::None);
            EXPECT_EQ(sched.addSampledInput({r.target}, current, initial, history),
                      k::ClockingError::Invalid);
            ASSERT_EQ(sched.addSampledInput({r.source}, current, initial, history),
                      k::ClockingError::None);
        }
        for (const auto slot : {previous, current})
            EXPECT_TRUE(std::ranges::equal(initial, std::span(r.c.store().element(slot, 0), 4)));
        EXPECT_EQ(sched.addSampledInput({r.source}, current, initial, history),
                  k::ClockingError::Invalid);
        sched.run();
        EXPECT_EQ(sched.addSampledInput({r.source}, current, initial, {}),
                  k::ClockingError::Invalid);
    }
}
TEST(SampledValues, HistoryGuardsNeedAnEvaluatorAndValidIds) {
    k::Context c({stdout, stderr});
    const auto slot = [&] { return c.store().add(k::Domain::Two, 1, 1, k::Init::Zero); };
    const auto clk = slot(), src = slot(), current = slot(), previous = slot();
    const std::array<std::uint64_t, 1> initial{1};
    k::SampleHistory history{{{clk}, k::Edge::Pos}, previous};
    const auto add = [&] {
        return c.scheduler().addSampledInput({src}, current, initial, history);
    };
    history.conditions = {0};
    EXPECT_EQ(add(), k::ClockingError::Invalid);
    history.evaluator = {[](void*, std::uint32_t, k::W4& out) noexcept {
                             out = {1, 0};
                             return true;
                         },
                         nullptr, 2};
    history.conditions = {0, 2};
    EXPECT_EQ(add(), k::ClockingError::Invalid);
    history.conditions = {0, 1, 0};
    EXPECT_EQ(add(), k::ClockingError::Invalid);
    EXPECT_EQ(*c.store().element(previous, 0), 0U);
    history.conditions = {0, 1};
    ASSERT_EQ(add(), k::ClockingError::None);
    EXPECT_EQ(*c.store().element(previous, 0), 1U);
}
TEST(SampledValues, AllocationFailureLeavesSampleStorageAtItsOriginalValue) {
    for (int budget = 0; budget <= 4; ++budget) {
        ClockingMemory memory;
        {
            k::Context c({stdout, stderr}, nullptr, &memory);
            const auto slot = [&] { return c.store().add(k::Domain::Two, 1, 1, k::Init::Zero); };
            const auto clk = slot(), src = slot(), current = slot(), previous = slot();
            const std::array<std::uint64_t, 1> initial{1};
            const k::SampleHistory history{{{clk}, k::Edge::Pos}, previous};
            memory.remaining = budget;
            const auto result = c.scheduler().addSampledInput({src}, current, initial, history);
            if (budget < 4) {
                EXPECT_EQ(result, k::ClockingError::ResourceLimit);
                EXPECT_TRUE(c.scheduler().memoryRanOut());
                EXPECT_EQ(*c.store().element(current, 0), 0U);
                EXPECT_EQ(*c.store().element(previous, 0), 0U);
            } else {
                EXPECT_EQ(result, k::ClockingError::None);
                EXPECT_EQ(*c.store().element(current, 0), 1U);
                EXPECT_EQ(*c.store().element(previous, 0), 1U);
            }
        }
        EXPECT_EQ(memory.live, 0U);
    }
}
TEST(SampledValues, HistoryRegistrationChecksEveryEventId) {
    k::Context c({stdout, stderr});
    const auto slot = [&] { return c.store().add(k::Domain::Two, 1, 1, k::Init::Zero); };
    const auto src = slot(), current = slot(), previous = slot();
    const std::array<std::uint64_t, 1> initial{1};
    auto& sched = c.scheduler();
    k::SampleHistory history;
    history.clock = sched.addEvent();
    history.previous = previous;
    history.alternatives.emplace_back(k::EventId{1000});
    EXPECT_EQ(sched.addSampledInput({src}, current, initial, history), k::ClockingError::Invalid);
    EXPECT_EQ(*c.store().element(previous, 0), 0U);
    history.alternatives.front().clock = sched.addEvent();
    EXPECT_EQ(sched.addSampledInput({src}, current, initial, history), k::ClockingError::None);
    EXPECT_EQ(*c.store().element(previous, 0), 1U);
}

TEST(SampledValues, FailedListRegistrationLeavesStorageUntouched) {
    bool registered = false;
    for (int budget = 0; !registered && budget < 16; ++budget) {
        ClockingMemory memory;
        {
            k::Context c({stdout, stderr}, nullptr, &memory);
            const auto slot = [&] { return c.store().add(k::Domain::Two, 1, 1, k::Init::Zero); };
            const auto a = slot(), b = slot(), src = slot(), current = slot(), previous = slot();
            const std::array<std::uint64_t, 1> initial{1};
            k::SampleHistory history{{{a}, k::Edge::Pos}, previous};
            const auto add = [&] {
                return c.scheduler().addSampledInput({src}, current, initial, history);
            };
            for (auto invalid : {current, previous, k::SlotId{999}}) {
                history.alternatives = {{{{invalid}, k::Edge::Neg}}};
                EXPECT_EQ(add(), k::ClockingError::Invalid);
            }
            history.alternatives = {{{{b}, k::Edge::Neg}, {0}}};
            EXPECT_EQ(add(), k::ClockingError::Invalid);
            history.alternatives = {{{{b}, k::Edge::Both}}, {{{a}, k::Edge::Any}}};
            memory.remaining = budget;
            const auto result = add();
            registered = result == k::ClockingError::None;
            if (!registered) {
                EXPECT_EQ(result, k::ClockingError::ResourceLimit);
                EXPECT_TRUE(c.scheduler().memoryRanOut());
            }
            for (auto id : {current, previous})
                EXPECT_EQ(*c.store().element(id, 0), registered ? 1U : 0U);
        }
        EXPECT_EQ(memory.live, 0U);
    }
    EXPECT_TRUE(registered);
}

s::Design clockingDesign() {
    s::Design d;
    d.instances = {{"top", "top", s::kNone}};
    d.slots = {{"top.clk", s::u2(1)},
               {"top.d", s::s4(32)},
               {"top.cb.d", s::s4(32)},
               {"top.cb.event", {s::TypeKind::Event, 0}}};
    s::ClockingBlock block;
    block.clock = {s::SlotId{0}};
    block.edge = s::Edge::Pos;
    block.event = s::SlotId{3};
    block.inputs.push_back({{s::SlotId{1}}, s::SlotId{2}});
    d.clockingBlocks.push_back(block);
    return d;
}
// Synchronous drives in the kernel (SCHEDULER_SPEC, "Approved clocking
// blocks (2026-12-05)"): maturity at event k + n when coincident and at
// k + max(n, 1) otherwise, the update in Re-NBA at the event's time plus
// the skew, and drives due together merged in execution order.
struct DriveRig {
    k::Context c;
    k::SlotId clock, v, w;
    k::EventId event;
    k::ProcessId clocker, driver, checker;
    unsigned clockPhase = 0, drivePhase = 0, checkPhase = 0;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> seen;  // (time, v | w << 8)
    DriveRig()
        : clock(c.store().add(k::Domain::Two, 1, 1, k::Init::Zero)),
          v(c.store().add(k::Domain::Four, 8, 1, k::Init::Zero)),
          w(c.store().add(k::Domain::Four, 8, 1, k::Init::Zero)), event(c.scheduler().addEvent()) {
        clocker = c.scheduler().addProcess(tick, this, k::Group::Active);
        driver = c.scheduler().addProcess(drive, this, k::Group::Active);
        checker = c.scheduler().addProcess(check, this, k::Group::Active);
    }
    k::ClockingError drive(std::uint32_t output, std::uint32_t position, std::uint32_t width,
                           std::uint64_t value, std::uint64_t cycles) {
        const std::array<k::W4, 1> word{k::W4{value, 0}};
        return c.scheduler().driveClocking(0, output, position, width, word, cycles);
    }
    // The clock rises at 10, 30 and 50.
    static kirima_status tick(kirima_context*, void* raw) {
        auto& r = *static_cast<DriveRig*>(raw);
        if (r.clockPhase == 6) return KIRIMA_DONE;
        const std::uint64_t level = r.clockPhase % 2;
        r.c.scheduler().write({r.clock}, &level);
        ++r.clockPhase;
        r.c.scheduler().waitDelay(r.clocker, 10);
        return KIRIMA_WAITING;
    }
    static kirima_status drive(kirima_context*, void* raw) {
        auto& r = *static_cast<DriveRig*>(raw);
        switch (r.drivePhase++) {
            case 0: break;  // Start: wait for the first event.
            case 1:         // 10, event 1: due now (12) and at event 2 (32).
                EXPECT_EQ(r.drive(0, 0, 8, 0xa1, 0), k::ClockingError::None);
                EXPECT_EQ(r.drive(0, 0, 8, 0x5c, 1), k::ClockingError::None);
                break;
            case 2:  // 30, event 2: two parts and a whole value, due at event 3 (52).
                EXPECT_EQ(r.drive(0, 0, 4, 0x3, 1), k::ClockingError::None);
                EXPECT_EQ(r.drive(0, 4, 4, 0x7, 1), k::ClockingError::None);
                EXPECT_EQ(r.drive(0, 2, 8, 0xff, 1), k::ClockingError::None);  // Bits 7:2 only.
                r.c.scheduler().waitDelay(r.driver, 10);
                return KIRIMA_WAITING;
            case 3:  // 40, no event in this time step: ##0 waits for event 3 (50).
                EXPECT_EQ(r.drive(1, 0, 8, 0x11, 0), k::ClockingError::None);
                EXPECT_EQ(r.drive(1, 8, 1, 1, 0), k::ClockingError::None);  // Past the output.
                return KIRIMA_DONE;
            default: return KIRIMA_DONE;
        }
        r.c.scheduler().waitNamed(r.driver, r.event);
        return KIRIMA_WAITING;
    }
    // Reads v and w at 11, 13, 31, 33, 49, 51 and 53.
    static kirima_status check(kirima_context*, void* raw) {
        auto& r = *static_cast<DriveRig*>(raw);
        static constexpr std::array<std::uint64_t, 8> at{11, 13, 31, 33, 49, 51, 53, 0};
        if (r.checkPhase != 0) {
            const auto now = r.c.scheduler().time();
            r.seen.emplace_back(now,
                                *r.c.store().element(r.v, 0) | (*r.c.store().element(r.w, 0) << 8));
        }
        if (at[r.checkPhase] == 0) return KIRIMA_DONE;
        const auto now = r.c.scheduler().time();
        r.c.scheduler().waitDelay(r.checker, at[r.checkPhase++] - now);
        return KIRIMA_WAITING;
    }
};
TEST(ClockingDrive, MaturityMergingAndSkew) {
    DriveRig r;
    const std::array outputs{k::ClockingOutput{{r.v}, 2}, k::ClockingOutput{{r.w}, 0}};
    ASSERT_EQ(r.c.scheduler().addClockingBlock({{r.clock}, k::Edge::Pos}, r.event, {}, outputs),
              k::ClockingError::None);
    r.c.scheduler().start(r.clocker);
    r.c.scheduler().start(r.driver);
    r.c.scheduler().start(r.checker);
    r.c.scheduler().run();
    // 0x73 merged with 0xff on bits 7:2 gives 0xff with bits 1:0 = 11.
    const std::vector<std::pair<std::uint64_t, std::uint64_t>> want{
        {11, 0},    {13, 0xa1},          {31, 0xa1},         {33, 0x5c},
        {49, 0x5c}, {51, 0x5c | 0x1100}, {53, 0xff | 0x1100}};
    EXPECT_EQ(r.seen, want);
}
TEST(ClockingDrive, InvalidDrivesChangeNothing) {
    DriveRig r;
    const std::array outputs{k::ClockingOutput{{r.v}, 0}};
    ASSERT_EQ(r.c.scheduler().addClockingBlock({{r.clock}, k::Edge::Pos}, r.event, {}, outputs),
              k::ClockingError::None);
    const std::array<k::W4, 1> word{k::W4{1, 0}};
    auto& sched = r.c.scheduler();
    EXPECT_EQ(sched.driveClocking(1, 0, 0, 8, word, 0), k::ClockingError::Invalid);
    EXPECT_EQ(sched.driveClocking(0, 1, 0, 8, word, 0), k::ClockingError::Invalid);
    EXPECT_EQ(sched.driveClocking(0, 0, 0, 0, word, 0), k::ClockingError::Invalid);
    EXPECT_EQ(sched.driveClocking(0, 0, 0, 65, word, 0), k::ClockingError::Invalid);
    // Refuse a nonintegral target without reserving the event. The clock
    // itself is an ordinary static variable and can be driven (14.16).
    const auto clockEvent = sched.addEvent();
    const auto real = r.c.store().add(k::Domain::Real, 64, 1, k::Init::Zero);
    const std::array invalid{k::ClockingOutput{{real}, 0}};
    EXPECT_EQ(sched.addClockingBlock({{r.clock}, k::Edge::Pos}, clockEvent, {}, invalid),
              k::ClockingError::Invalid);
    const std::array clockTarget{k::ClockingOutput{{r.clock}, 0}};
    ASSERT_EQ(sched.addClockingBlock({{r.clock}, k::Edge::Pos}, clockEvent, {}, clockTarget),
              k::ClockingError::None);
    ASSERT_EQ(sched.driveClocking(1, 0, 0, 1, word, 1), k::ClockingError::None);
}
TEST(ClockingSir, VerifiesBoundsTypesOwnershipAndReadOnlyDestinations) {
    auto good = clockingDesign();
    good.slots.push_back({"top.alternate", s::s4(32)});
    ASSERT_TRUE(s::verify(good).empty());
    auto otherSource = good;
    otherSource.clockingBlocks.front().inputs.front().source.slot = s::SlotId{4};
    std::string first;
    for (const auto& source : {good, otherSource}) {
        const auto verified = s::verifyDesign(source);
        if (!verified.verified) FAIL() << "fixture did not verify";
        const auto text = s::print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize fixture";
        EXPECT_NE(first, *text);
        first = *text;
        const auto parsed = s::parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back fixture";
        const auto& design = parsed.verified->design();
        ASSERT_EQ(design.clockingBlocks.size(), 1U);
        const auto& block = design.clockingBlocks.front();
        ASSERT_EQ(block.inputs.size(), 1U);
        EXPECT_EQ(block.inputs.front().source, source.clockingBlocks.front().inputs.front().source);
        EXPECT_EQ(block.inputs.front().target, s::SlotId{2});
        EXPECT_EQ(s::print1(*parsed.verified), text);
    }
    for (unsigned mutation = 0; mutation < 10; ++mutation) {
        auto d = good;
        auto& block = d.clockingBlocks.front();
        switch (mutation) {
            case 0: block.clock.slot = s::SlotId{99}; break;
            case 1: block.inputs.front().source.width = 33; break;
            case 2: d.slots[2].type = s::u2(32); break;
            case 3: block.instance = s::InstanceId{99}; break;
            case 4: block.inputs.push_back(block.inputs.front()); break;
            case 5: block.event = s::SlotId{0}; break;
            case 6: block.inputs.front().target = s::SlotId{1}; break;
            case 7: block.edge = static_cast<s::Edge>(99); break;
            case 8: d.slots[2].type = s::u4(32); break;
            case 9: d.clockingBlocks.push_back(block); break;
            default: FAIL() << "unexpected mutation"; break;
        }
        EXPECT_FALSE(s::verify(d).empty()) << mutation;
    }
}
TEST(ClockingSir, ExpressionInputKeepsItsTypeAndOnlyReadsLiveStorage) {
    auto good = clockingDesign();
    good.sources = {"input.sv"};
    const s::SourceLoc loc{0, 1, 1};
    auto& in = good.clockingBlocks.front().inputs.front();
    in.source = {s::kNone};
    in.expression = s::SubroutineId{0};
    auto& eval = good.subroutines.emplace_back();
    eval.name = "top.sample";
    eval.loc = loc;
    eval.kind = s::SubroutineKind::ClockingSource;
    eval.returnType = s::s4(32);
    eval.numTemps = 1;
    const s::TempId tmp{0};
    auto& instrs = eval.blocks.emplace_back().instrs;
    instrs.push_back({s::Op::Load, eval.returnType, tmp, {s::Operand::slot(s::SlotId{1})}, loc});
    instrs.push_back({s::Op::Ret, s::voidType(), s::kNone, {s::Operand::temp(tmp)}, loc});
    const auto verified = s::verifyDesign(good);
    if (!verified.verified)
        FAIL() << (verified.errors.empty()
                       ? "missing verified design"
                       : verified.errors.front().where + " " + verified.errors.front().message);
    const auto text = s::print1(*verified.verified);
    if (!text) FAIL() << "cannot write a clocking input expression";
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "cannot reload a clocking input expression";
    EXPECT_EQ(s::print1(*parsed.verified), text);
    for (unsigned i = 0; i < 10; ++i) {
        auto bad = good;
        auto& input = bad.clockingBlocks.front().inputs.front();
        auto& body = bad.subroutines.front();
        switch (i) {
            case 0: input.source.slot = s::SlotId{1}; break;
            case 1: input.source.lsb = 1; break;
            case 2: input.expression = s::SubroutineId{99}; break;
            case 3: input.expression = s::kNone; break;
            case 4: bad.slots[2].type = s::u4(32); break;
            case 5: body.kind = s::SubroutineKind::Function; break;
            case 6: body.automatic = true; break;
            case 7:
                body.blocks.front().instrs[0].operands[0] = s::Operand::slot(s::SlotId{2});
                break;
            case 8:
                bad.instances.push_back({"other", "other", s::kNone});
                body.instance = s::InstanceId{1};
                bad.slots[1].instance = body.instance;
                break;
            case 9:
                body.blocks.front().instrs.insert(
                    body.blocks.front().instrs.begin() + 1,
                    {s::Op::Store,
                     s::voidType(),
                     s::kNone,
                     {s::Operand::slot(s::SlotId{1}), s::Operand::temp(tmp)},
                     loc});
                break;
            default: FAIL();
        }
        EXPECT_FALSE(s::verify(bad).empty()) << i;
    }
}

TEST(ClockingSir, AllTermsKeepTheirRangesAndCheckPrivateStorage) {
    auto good = clockingDesign();
    auto& alternatives = good.clockingBlocks.front().alternatives;
    alternatives.push_back({{s::SlotId{1}, 0, 0, 12, 2}, s::Edge::Neg});
    alternatives.push_back({{s::SlotId{0}}, s::Edge::Both});
    const auto verified = s::verifyDesign(good);
    if (!verified.verified) FAIL() << "clocking alternatives did not verify";
    const auto text = s::print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize clocking alternatives";
    auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "cannot read back clocking alternatives";
    const auto& terms = parsed.verified->design().clockingBlocks.front().alternatives;
    ASSERT_EQ(terms.size(), 2U);
    EXPECT_EQ(terms[0].clock, alternatives[0].clock);
    EXPECT_EQ(terms[0].edge, s::Edge::Neg);
    EXPECT_EQ(terms[1].clock, alternatives[1].clock);
    EXPECT_EQ(terms[1].edge, s::Edge::Both);
    EXPECT_EQ(s::print1(*parsed.verified), text);
    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        for (const auto& invalid :
             {s::ClockingEvent{{s::SlotId{99}}}, s::ClockingEvent{{s::SlotId{2}}},
              s::ClockingEvent{{s::SlotId{1}}, static_cast<s::Edge>(99)},
              s::ClockingEvent{{s::SlotId{1}}, s::Edge::Any, s::SubroutineId{0}}}) {
            auto bad = good;
            bad.clockingBlocks.front().alternatives[i] = invalid;
            EXPECT_FALSE(s::verify(bad).empty());
        }
    }
}

TEST(SampledValuesSir, OnlyWholeEventsCanClockAHistory) {
    auto good = clockingDesign();
    const auto event = good.clockingBlocks.front().event;
    good.names = {{"top.d", s::SlotId{1}}};
    good.slots.push_back({"current", s::s4(32)});
    good.slots.push_back({"previous", s::s4(32)});
    good.slots.push_back({"top.other", {s::TypeKind::Event, 0}});
    good.constants = {{s::s4(32), {0}, {0}}};
    s::SampleClock clock{{event}, s::Edge::Any, s::SlotId{5}};
    clock.alternatives.push_back({{s::SlotId{0}}, s::Edge::Pos});
    good.sampledInputs.push_back(
        {s::InstanceId{0}, 0, {s::SlotId{1}}, s::ConstId{0}, s::SlotId{4}, clock});
    ASSERT_TRUE(s::verify(good).empty());
    // A named event is a clock as the event of a clocking block is (16.9.3).
    const s::SlotId named{6};
    for (const auto clocks : {event, named}) {
        auto other = good;
        auto& binding = other.sampledInputs.front().clock;
        if (!binding) FAIL() << "missing history";
        binding->alternatives.front() = {{clocks}, s::Edge::Any};
        EXPECT_TRUE(s::verify(other).empty());
    }
    for (const auto& invalid :
         {s::SampleEvent{{named}, s::Edge::Both}, s::SampleEvent{{event}, s::Edge::Both},
          s::SampleEvent{{named, 0, 0, 0, 1}, s::Edge::Any},
          s::SampleEvent{{event, 0, 0, 0, 1}, s::Edge::Any},
          s::SampleEvent{{named, 0, 1, 0, 0}, s::Edge::Any},
          s::SampleEvent{{event, 0, 1, 0, 0}, s::Edge::Any}}) {
        auto bad = good;
        auto& binding = bad.sampledInputs.front().clock;
        if (!binding) FAIL() << "missing history";
        binding->alternatives.front() = invalid;
        EXPECT_FALSE(s::verify(bad).empty());
    }
}

TEST(SampledValuesSir, PreservePackedTriggersAndRejectInvalidAlternatives) {
    s::Design d;
    d.instances = {{"top", "top", s::kNone}};
    d.slots = {
        {"top.bus", s::u4(65)}, {"top.d", s::u2(1)}, {"sample", s::u2(1)}, {"previous", s::u2(1)}};
    d.names = {{"top.d", s::SlotId{1}}};
    d.constants = {{s::u2(1), {0}, {}}};
    s::SampleClock clock{{s::SlotId{0}}, s::Edge::Any, s::SlotId{3}};
    clock.alternatives.push_back({{s::SlotId{0}, 0, 0, 62, 3}, s::Edge::Both});
    d.sampledInputs.push_back(
        {s::InstanceId{0}, 0, {s::SlotId{1}}, s::ConstId{0}, s::SlotId{2}, clock});
    const auto verified = s::verifyDesign(d);
    if (!verified.verified) FAIL() << "packed history did not verify";
    const auto text = s::print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize history";
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "cannot read back history";
    EXPECT_EQ(s::print1(*parsed.verified), text);
    for (const auto& invalid :
         {s::SampleEvent{{s::SlotId{0}, 0, 0, 64, 2}}, s::SampleEvent{{s::SlotId{2}}},
          s::SampleEvent{{s::SlotId{3}}}, s::SampleEvent{{s::SlotId{0}}, static_cast<s::Edge>(99)},
          s::SampleEvent{{s::SlotId{0}}, s::Edge::Any, {s::SubroutineId{0}}}}) {
        auto copy = d;
        auto& term = copy.sampledInputs.front().clock;
        if (!term) FAIL() << "missing history";
        term->alternatives.front() = invalid;
        EXPECT_FALSE(s::verify(copy).empty());
    }
}

TEST(SampledValuesSir, PreservesArrayShapeAndChecksEveryInitialValue) {
    s::Design good;
    good.instances = {{"top", "top", s::kNone}};
    good.slots = {{"top.clk", s::u2(1)},
                  {"top.arr", s::u4(8)},
                  {"current", s::u4(8)},
                  {"previous", s::u4(8)},
                  {"earlier", s::u4(8)}};
    for (std::size_t i = 1; i < good.slots.size(); ++i)
        good.slots[i].dims = {{2, 1}, {-1, 0}};
    good.names = {{"top.arr", s::SlotId{1}}};
    good.constants = {{s::u4(8), {7}, {0}}, {s::u4(8), {129}, {8}}, {s::u2(1), {1}, {}}};
    auto& row = good.sampledInputs.emplace_back();
    row.sourceDeclaration = 0;
    row.source = {s::SlotId{1}};
    row.current = s::SlotId{2};
    row.initial = s::ConstId{0};
    row.clock = s::SampleClock{{s::SlotId{0}}, s::Edge::Pos, s::SlotId{3}};
    row.clock->earlier.push_back(s::SlotId{4});
    ASSERT_TRUE(s::verify(good).empty());
    row.elementInitials = {row.initial, s::ConstId{1}, row.initial, row.initial};
    const auto verified = s::verifyDesign(good);
    if (!verified.verified) FAIL() << "sampled array did not verify";
    const auto text = s::print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize sampled array";
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "cannot read sampled array";
    EXPECT_EQ(parsed.verified->design().sampledInputs.at(0).elementInitials, row.elementInitials);
    const auto reject = [&](auto change) {
        auto bad = good;
        change(bad, bad.sampledInputs.front());
        EXPECT_FALSE(s::verify(bad).empty());
    };
    reject([](auto& d, auto&) { d.slots[2].dims[0] = {1, 2}; });
    reject([](auto& d, auto&) { d.slots[4].dims.clear(); });
    reject([](auto&, auto& input) { input.source.numElems = 1; });
    reject([](auto&, auto& input) { input.elementInitials.pop_back(); });
    reject([](auto&, auto& input) { input.elementInitials[0] = s::ConstId{1}; });
    reject([](auto&, auto& input) { input.elementInitials[2] = s::ConstId{2}; });
    reject([](auto&, auto& input) { input.elementInitials[3] = s::kNone; });
}

TEST(SampledValuesSir, BindsRealsAndArraysOfReals) {
    for (const auto kind : {s::TypeKind::Real, s::TypeKind::ShortReal}) {
        const s::Type type{kind, 0};
        s::Design good;
        good.instances = {{"top", "top", s::kNone}};
        good.slots = {{"top.v", type}, {"current", type}};
        good.names = {{"top.v", s::SlotId{0}}};
        good.constants = {{type, {0}, {}}, {s::u2(64), {0}, {}}};
        good.sampledInputs.push_back(
            {s::InstanceId{0}, 0, {s::SlotId{0}}, s::ConstId{0}, s::SlotId{1}, {}});
        EXPECT_TRUE(s::verify(good).empty());
        auto bad = good;
        bad.sampledInputs.front().initial = s::ConstId{1};
        EXPECT_FALSE(s::verify(bad).empty());
        bad = good;
        bad.slots[0].type = bad.slots[1].type = {s::TypeKind::String, 0};
        bad.constants[0].type = {s::TypeKind::String, 0};
        EXPECT_FALSE(s::verify(bad).empty());
        good.slots[0].dims = good.slots[1].dims = {{0, 3}};
        EXPECT_TRUE(s::verify(good).empty());
    }
}

TEST(SampledValuesSir, BindsWholeContainersOfIntegralElements) {
    for (const auto kind :
         {s::TypeEntryKind::Queue, s::TypeEntryKind::DynArray, s::TypeEntryKind::Assoc}) {
        s::Design good;
        good.instances = {{"top", "top", s::kNone}};
        auto& entry = good.types.emplace_back();
        entry.kind = kind;
        entry.value = s::s2(32);
        const bool keyed = kind == s::TypeEntryKind::Assoc;
        if (keyed) {
            entry.keyParts = {s::s2(32)};
            entry.keyLayout = s::PatternId{0};
            good.patterns.emplace_back().value = s::s2(32);
        }
        s::Type type;
        type.kind = keyed                                ? s::TypeKind::Assoc
                    : kind == s::TypeEntryKind::DynArray ? s::TypeKind::DynArray
                                                         : s::TypeKind::Queue;
        type.detail = s::TypeId{0};
        good.slots = {{"top.q", type}, {"current", type}};
        good.names = {{"top.q", s::SlotId{0}}};
        good.constants = {{type, {0}, {}}, {s::s2(32), {7}, {}}};
        auto& row = good.sampledInputs.emplace_back();
        row.sourceDeclaration = 0;
        row.source = {s::SlotId{0}};
        row.current = s::SlotId{1};
        row.initial = s::ConstId{0};
        for (const auto& error : s::verify(good))
            ADD_FAILURE() << error.message;
        // Only what has an order takes the elements of an initializer.
        row.elementInitials = {s::ConstId{1}};
        EXPECT_EQ(s::verify(good).empty(), !keyed);
        row.elementInitials.clear();
        good.types.front().value.kind = s::TypeKind::Real;
        EXPECT_FALSE(s::verify(good).empty());
    }
}

TEST(SampledValuesSir, PreservesBindingsAndRejectsInvalidStorage) {
    s::Design good;
    good.instances = {{"top", "top", s::kNone}};
    good.slots = {{"top.clk", s::u2(1)},
                  {"top.d", s::u4(65)},
                  {"current", s::u4(65)},
                  {"previous", s::u4(65)}};
    good.names = {{"top.d", s::SlotId{1}}};
    good.constants = {{s::u4(65), {1, 0}, {0, 1}}};
    s::SampledInput row;
    row.sourceDeclaration = 0;
    row.source = {s::SlotId{1}};
    row.current = s::SlotId{2};
    row.initial = s::ConstId{0};
    row.clock = s::SampleClock{{s::SlotId{0}}, s::Edge::Pos, s::SlotId{3}};
    good.sampledInputs.push_back(row);
    for (auto edge : {s::Edge::Pos, s::Edge::Neg, s::Edge::Both, s::Edge::Any}) {
        good.sampledInputs.front().clock = s::SampleClock{{s::SlotId{0}}, edge, s::SlotId{3}};
        auto verified = s::verifyDesign(good);
        if (!verified.verified) FAIL() << "sampled inputs did not verify";
        const auto text = s::print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize sampled inputs";
        auto read = s::parse1(*text);
        if (!read.verified) FAIL() << "cannot read sampled inputs";
        const auto& input = read.verified->design().sampledInputs.at(0);
        EXPECT_EQ(input.source, row.source);
        EXPECT_EQ(input.sourceDeclaration, 0U);
        EXPECT_EQ(input.current, row.current);
        EXPECT_EQ(input.initial, row.initial);
        if (!input.clock) FAIL() << "clock history was lost";
        EXPECT_EQ(input.clock->edge, edge);
        EXPECT_EQ(input.clock->previous, s::SlotId{3});
        EXPECT_EQ(s::print1(*read.verified), text);
    }
    for (unsigned mutation = 0; mutation < 10; ++mutation) {
        auto bad = good;
        auto& input = bad.sampledInputs.front();
        if (!input.clock) FAIL() << "fixture has no history clock";
        switch (mutation) {
            case 0: input.source.slot = s::kNone; break;
            case 1: input.sourceDeclaration = 1; break;
            case 2: input.clock.value().range = {s::SlotId{1}, 0, 0, 0, 66}; break;
            case 3: input.clock.value().edge = static_cast<s::Edge>(99); break;
            case 4: input.clock.value().previous = input.current; break;
            case 5: input.initial = s::kNone; break;
            case 6: bad.slots[2].type = s::s4(65); break;
            case 7: input.instance = s::kNone; break;
            case 8: bad.names.push_back({"visible", input.current}); break;
            case 9: input.source.width = 80; break;
            default: FAIL() << "unexpected mutation"; break;
        }
        EXPECT_FALSE(s::verify(bad).empty()) << mutation;
    }
}
}  // namespace
