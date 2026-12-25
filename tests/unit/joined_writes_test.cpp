// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// writes.begin and writes.end around the writes of one assignment
// (1800-2023 9.4.2, 10.4; SCHEDULER_SPEC.md 9.5; SIR_SPEC.md 5.3).
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;

/// Two variables that one process writes: at once, and after three ticks.
s::Design program() {
    s::Design d;
    d.sources = {"joined.sv"};
    d.instances = {{"top", "top", s::kNone}};
    for (const char* name : {"top.a", "top.b"}) {
        s::Slot row;
        row.name = name;
        row.type = s::u4(4);
        row.kind = s::SlotKind::Var;
        d.slots.push_back(std::move(row));
    }
    d.constants = {{s::u4(4), {5}, {0}},
                   {s::u4(4), {9}, {0}},
                   {s::u2(64), {3}, {}},
                   {s::u2(64), {4}, {}},
                   {{s::TypeKind::Real, 0}, {0}, {}}};
    const auto constant = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    const auto slot = [](std::uint32_t id) { return s::Operand::slot(s::SlotId{id}); };
    const auto nba = [] { return s::Operand::str("nba"); };
    s::Process p;
    p.name = "top.initial0";
    p.kind = s::ProcessKind::Initial;
    p.loc = {0, 1, 1};
    p.writes = {{s::SlotId{0}}, {s::SlotId{1}}};
    p.blocks.resize(1);
    const auto add = [&](s::Op op, std::vector<s::Operand> operands) {
        p.blocks[0].instrs.push_back({op, s::voidType(), s::kNone, std::move(operands), {0, 1, 1}});
    };
    add(s::Op::WritesBegin, {});
    add(s::Op::Store, {slot(0), constant(0)});
    add(s::Op::Store, {slot(1), constant(0)});
    add(s::Op::WritesEnd, {});
    add(s::Op::WritesBegin, {nba(), constant(2)});
    add(s::Op::NbaDelay, {slot(0), constant(1), constant(2)});
    add(s::Op::NbaDelay, {slot(1), constant(1), constant(2)});
    add(s::Op::WritesEnd, {nba(), constant(2)});
    add(s::Op::Ret, {});
    d.processes.push_back(std::move(p));
    return d;
}
std::string errors(const s::Design& design) {
    std::string out;
    for (const auto& error : s::verify(design))
        out += error.message + '\n';
    return out;
}

TEST(JoinedWrites, RunFromSirAndItsText) {
    const auto design = program();
    ASSERT_EQ(errors(design), "");
    const auto checked = s::verifyDesign(design);
    if (!checked.verified) FAIL() << "the design is not verified";
    const auto text = s::print1(*checked.verified);
    if (!text) FAIL() << "the design has no text";
    EXPECT_NE(text->find("writes.begin"), std::string::npos);
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "the text is not verified";
    EXPECT_EQ(s::print1(*parsed.verified), text);
    k::Context context;
    const auto result = kirimasim::vm::run(*parsed.verified, context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(context.scheduler().time(), 3U);
    for (const std::uint32_t slot : {0U, 1U})
        EXPECT_EQ(*context.store().element(k::SlotId{slot}, 0), 9U);
}

TEST(JoinedWrites, VerifierWantsPairs) {
    using Instrs = std::vector<s::Instr>;
    using Edit = std::function<void(Instrs&)>;
    const auto erase = [](std::size_t at) {
        return [at](Instrs& in) { in.erase(in.begin() + static_cast<std::ptrdiff_t>(at)); };
    };
    const std::vector<std::pair<std::string, Edit>> cases{
        {"writes.end without its pair", erase(0)},
        {"writes.begin without its pair", erase(3)},
        {"ret among the writes of an assignment", erase(7)},
        {"writes.begin without its pair",
         [](Instrs& in) { in.insert(in.begin() + 1, Instrs::value_type(in[0])); }},
        {"writes.end without its pair", [](Instrs& in) { in[7].operands.pop_back(); }},
        {"writes.end without its pair",
         [](Instrs& in) { in[7].operands[1] = s::Operand::constant(s::ConstId{3}); }},
        {"expects no operand, or \"nba\" and a delay",
         [](Instrs& in) { in[4].operands[0] = in[7].operands[0] = s::Operand::str("now"); }},
        {"expects no operand, or \"nba\" and a delay",
         [](Instrs& in) {
             for (auto* each : {&in[4], &in[7]})
                 each->operands.push_back(each->operands[1]);
         }},
        {"the delay must be integral",
         [](Instrs& in) {
             in[4].operands[1] = in[7].operands[1] = s::Operand::constant(s::ConstId{4});
         }},
    };
    for (const auto& [message, edit] : cases) {
        auto design = program();
        edit(design.processes[0].blocks[0].instrs);
        EXPECT_NE(errors(design).find(message), std::string::npos) << message << "\ngot:\n"
                                                                   << errors(design);
    }
}
}  // namespace
