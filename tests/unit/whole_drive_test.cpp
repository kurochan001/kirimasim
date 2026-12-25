// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// drive.whole.delay, the delayed write of a net of a user-defined nettype
// (1800-2023 6.6.7, 10.3.3; SCHEDULER_SPEC.md 12; SIR_SPEC.md 3.6, 5.4).
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;

/// A value of a net with a real and a vector of 65 bits, the second in
/// element 1 of an array.
struct Value {
    double real = 0;
    bool low = false, high = false;
    bool operator==(const Value&) const = default;
};

struct Net {
    k::Context context;
    k::SlotId real{0}, vector{0};
    std::uint32_t driver = 0;
    Net() {
        real = context.store().add(k::Domain::Real, 64, 1, k::Init::Zero);
        vector = context.store().add(k::Domain::Four, 65, 3, k::Init::Zero);
        context.scheduler().addDelayedDriver();
        driver = context.scheduler().addDelayedDriver();
    }
    void drive(const Value& value, std::uint64_t delay) {
        std::array<k::DelayedField, 2> fields{{{{real, 0, 0, 0}, 0}, {{vector, 1, 0, 0}, 1}}};
        std::array<std::uint64_t, 5> words{std::bit_cast<std::uint64_t>(value.real),
                                           value.low ? 1U : 0U, 0, value.high ? 1U : 0U, 0};
        context.scheduler().driveWholeDelayed(driver, fields, words, delay);
        // The scheduler owns what it was given.
        words.fill(~std::uint64_t{0});
        fields[1].at.elem = 2;
    }
    Value value() {
        const auto* bits = context.store().element(vector, 1);
        return {std::bit_cast<double>(*context.store().element(real, 0)), k::bitAt(bits, 2, 0),
                k::bitAt(bits, 2, 64)};
    }
};

struct Step {
    std::uint64_t time = 0;
    Value value;
    std::uint64_t delay = 0;
};
/// Runs steps, each at its time, and notes every change of the net.
struct Script {
    Net& net;
    std::vector<Step> steps;
    k::ProcessId process{0}, watcher{0};
    std::size_t next = 0;
    struct Change {
        std::uint64_t time;
        Value value;
        bool operator==(const Change&) const = default;
    };
    std::vector<Change> changes;

    static kirima_status act(kirima_context*, void* raw) {
        auto& self = *static_cast<Script*>(raw);
        auto& scheduler = self.net.context.scheduler();
        while (self.next < self.steps.size()) {
            const auto& step = self.steps[self.next];
            if (step.time != scheduler.time()) {
                scheduler.waitDelay(self.process, step.time - scheduler.time());
                return KIRIMA_WAITING;
            }
            self.net.drive(step.value, step.delay);
            ++self.next;
        }
        return KIRIMA_DONE;
    }
    static kirima_status watch(kirima_context*, void* raw) {
        auto& self = *static_cast<Script*>(raw);
        auto& scheduler = self.net.context.scheduler();
        if (scheduler.time() != 0 || !(self.net.value() == Value{}))
            self.changes.push_back({scheduler.time(), self.net.value()});
        const std::array<k::WaitItem, 2> items{
            {{{self.net.real, 0, 1, 0, 0}}, {{self.net.vector, 1, 1, 0, 0}}}};
        scheduler.waitEvent(self.watcher, items);
        return KIRIMA_WAITING;
    }
    std::uint64_t run(k::Group group = k::Group::Active) {
        auto& scheduler = net.context.scheduler();
        watcher = scheduler.addProcess(watch, this, k::Group::Active);
        process = scheduler.addProcess(act, this, group);
        scheduler.start(watcher);
        scheduler.start(process);
        EXPECT_EQ(scheduler.run(), k::EndReason::Quiescent);
        return scheduler.time();
    }
};

const Value kZero{}, kOne{1.5, true, false}, kTwo{1.5, true, true}, kThree{2.5, true, true};

TEST(WholeDrive, FieldsChangeTogetherAfterTheDelay) {
    for (const auto group : {k::Group::Active, k::Group::Reactive}) {
        Net net;
        Script script{net, {{1, kOne, 5}, {10, kThree, 2}, {20, kZero, 0}}};
        script.run(group);
        // One change is told for both fields.
        EXPECT_EQ(script.changes,
                  (std::vector<Script::Change>{{6, kOne}, {12, kThree}, {20, kZero}}));
    }
}

TEST(WholeDrive, APendingValueKeepsItsTimeAndAnotherTakesItsPlace) {
    Net net;
    // The vector alone differs in its top word, then the real alone.
    Script script{net, {{1, kOne, 5}, {3, kOne, 50}, {10, kTwo, 5}, {12, kThree, 5}}};
    script.run();
    EXPECT_EQ(script.changes, (std::vector<Script::Change>{{6, kOne}, {17, kThree}}));
}

TEST(WholeDrive, AReturnToTheValueThereDropsWhatIsPending) {
    Net net;
    Script script{net, {{1, kOne, 5}, {3, kZero, 5}, {20, kZero, 5}}};
    EXPECT_EQ(script.run(), 20U);
    EXPECT_TRUE(script.changes.empty());
}

TEST(WholeDrive, RealsAreComparedByTheirBits) {
    Net net;
    Script script{net, {{1, {-0.0, false, false}, 5}}};
    EXPECT_EQ(script.run(), 6U);
    EXPECT_EQ(*net.context.store().element(net.real, 0), std::uint64_t{1} << 63);
}

TEST(WholeDrive, RemovedPulsesAreReported) {
    struct Notice {
        std::array<std::uint32_t, 8> drivers{};
        std::size_t count = 0;
        static void record(void* raw, k::PulseKind kind, std::uint32_t id,
                           std::uint64_t /*time*/) noexcept {
            auto& self = *static_cast<Notice*>(raw);
            if (kind == k::PulseKind::Drive && self.count < self.drivers.size())
                self.drivers[self.count++] = id;
        }
    } notice;
    Net net;
    net.context.scheduler().setPulseHook({&Notice::record, &notice});
    Script script{net, {{1, kOne, 5}, {2, kOne, 5}, {3, kTwo, 5}, {4, kZero, 5}, {20, kOne, 1}}};
    script.run();
    EXPECT_EQ(notice.count, 2U);
    EXPECT_EQ(notice.drivers, (std::array<std::uint32_t, 8>{net.driver, net.driver}));
}

// --- SIR ----------------------------------------------------------------------

/// One net of a nettype with a real and a vector member, and an array of two
/// such nets whose element 1 the second instruction writes.
s::Design program() {
    s::Design d;
    d.sources = {"whole.sv"};
    d.instances = {{"top", "top", s::kNone}};
    const auto slot = [&](std::string name, s::Type type, std::vector<s::ArrayDim> dims = {},
                          s::SlotKind kind = s::SlotKind::Nettype) {
        s::Slot row;
        row.name = std::move(name);
        row.type = type;
        row.dims = std::move(dims);
        row.kind = kind;
        d.slots.push_back(std::move(row));
    };
    const s::Type real{s::TypeKind::Real, 0};
    slot("top.n.volts", real);
    slot("top.n.code", s::u4(9));
    slot("top.a.volts", real, {{0, 1}});
    slot("top.a.code", s::u4(9), {{0, 1}});
    slot("top.v", s::u4(9), {}, s::SlotKind::Var);
    d.constants = {{real, {std::bit_cast<std::uint64_t>(1.25)}, {}},
                   {s::u4(9), {0x155}, {0x0f0}},
                   {s::u2(64), {3}, {}},
                   {s::u4(3), {1}, {0}}};
    const auto constant = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    const auto whole = [](std::uint32_t id) { return s::Operand::slot(s::SlotId{id}); };
    const auto element = [&](std::uint32_t id) {
        auto at = whole(id);
        at.firstElem = 1;
        at.numElems = 1;
        return at;
    };
    s::Process p;
    p.name = "top.n.$resolve";
    p.kind = s::ProcessKind::Cont;
    p.loc = {0, 1, 1};
    p.writes = {{s::SlotId{0}}, {s::SlotId{1}}, {s::SlotId{2}, 1, 1}, {s::SlotId{3}, 1, 1}};
    p.blocks.resize(1);
    p.blocks[0].instrs = {{s::Op::DriveWholeDelay,
                           s::voidType(),
                           s::kNone,
                           {whole(0), constant(0), constant(2), whole(1), constant(1)},
                           {0, 1, 1}},
                          {s::Op::DriveWholeDelay,
                           s::voidType(),
                           s::kNone,
                           {element(2), constant(0), constant(2), element(3), constant(1)},
                           {0, 1, 1}},
                          {s::Op::Ret, s::voidType(), s::kNone, {}, {0, 1, 1}}};
    d.processes.push_back(std::move(p));
    return d;
}
std::string errors(const s::Design& design) {
    std::string out;
    for (const auto& error : s::verify(design))
        out += error.message + '\n';
    return out;
}

TEST(WholeDrive, RunsFromSirAndItsText) {
    const auto design = program();
    ASSERT_EQ(errors(design), "");
    const auto checked = s::verifyDesign(design);
    if (!checked.verified) FAIL();
    const auto text = s::print1(*checked.verified);
    if (!text) FAIL();
    EXPECT_NE(text->find("drive.whole.delay"), std::string::npos);
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL();
    EXPECT_EQ(s::print1(*parsed.verified), text);
    k::Context context;
    const auto result = kirimasim::vm::run(*parsed.verified, context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(context.scheduler().time(), 3U);
    for (const std::uint32_t first : {0U, 2U}) {
        const auto elem = first == 0 ? 0U : 1U;
        EXPECT_EQ(*context.store().element(k::SlotId{first}, elem),
                  std::bit_cast<std::uint64_t>(1.25));
        const auto* code = context.store().element(k::SlotId{first + 1}, elem);
        EXPECT_EQ(code[0], 0x155U);
        EXPECT_EQ(code[1], 0x0f0U);
    }
    // The other element of the array keeps its default.
    EXPECT_EQ(*context.store().element(k::SlotId{2}, 0), 0U);
}

TEST(WholeDrive, VerifierRejectsMalformedWrites) {
    using Edit = std::function<void(s::Design&, s::Process&, s::Instr&)>;
    const std::vector<std::pair<std::string, Edit>> cases{
        {"only a cont process writes with it",
         [](auto&, auto& p, auto&) { p.kind = s::ProcessKind::Initial; }},
        {"expects a target, a value and a delay",
         [](auto&, auto&, auto& in) { in.operands.pop_back(); }},
        {"expects a target, a value and a delay",
         [](auto&, auto&, auto& in) { in.operands.resize(1); }},
        {"the delay must be integral",
         [](auto&, auto&, auto& in) { in.operands[2] = in.operands[1]; }},
        {"target must be a net of a user-defined nettype",
         [](auto&, auto&, auto& in) { in.operands[3].id = 4; }},
        {"target must be a net of a user-defined nettype",
         [](auto&, auto&, auto& in) { in.operands[3] = in.operands[4]; }},
        {"does not fit", [](auto&, auto&, auto& in) { std::swap(in.operands[1], in.operands[4]); }},
        {"target must be one element", [](auto&, auto&, auto& in) { in.operands[0].id = 2; }},
        {"targets overlap",
         [](auto&, auto&, auto& in) {
             in.operands[3] = in.operands[0];
             in.operands[4] = in.operands[1];
         }},
        {"target writes outside the write set",
         [](auto&, auto& p, auto&) { p.writes.erase(p.writes.begin() + 1); }},
    };
    for (const auto& [message, edit] : cases) {
        auto design = program();
        auto& process = design.processes[0];
        edit(design, process, process.blocks[0].instrs[0]);
        EXPECT_NE(errors(design).find(message), std::string::npos) << message << "\ngot:\n"
                                                                   << errors(design);
    }
}

}  // namespace
