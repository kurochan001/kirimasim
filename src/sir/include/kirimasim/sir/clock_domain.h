// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/sir/design.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace kirimasim::sir {

/// The direct-copy subset of a closed clock domain (SCHEDULER_SPEC 3).
/// Both emission and attachment reconstruct these rows from verified SIR.
/// Dynamic queue, binding and observation checks belong to the scheduler.
struct ClockCopy {
    ProcessId process;
    SlotId input, output;
    std::uint32_t width;
};
struct ClockDomain {
    std::vector<ClockCopy> clocked, fanout;
    std::uint32_t producer;
};

inline std::optional<ClockDomain> directClockDomain(const Design& d) {
    if (!d.codeKinds.empty() || d.foreignReflection || !d.foreignObjects.empty() ||
        !d.subroutines.empty() || !d.modulePaths.empty() || !d.timingChecks.empty() ||
        !d.strengthNodes.empty() || d.processes.size() < 4 || d.processes.size() > 66)
        return {};
    // With no views, SIR slot numbers are physical slot numbers. Only
    // full unsigned variables with no conversion enter this path.
    for (const auto& slot : d.slots)
        if (slot.viewOf != kNone) return {};
    const auto width = [&](SlotId id) {
        const auto& s = d.slot(id);
        return s.dims.empty() && s.kind == SlotKind::Var &&
                       (s.type.kind == TypeKind::U2 || s.type.kind == TypeKind::U4) &&
                       s.type.width <= 64 && !(s.flags & kForceTarget)
                   ? s.type.width
                   : 0U;
    };
    std::vector<ClockCopy> members;
    std::vector<ClockCopy> fanout;
    const Process* driver = nullptr;
    SlotId clock = kNone;
    for (std::uint32_t i = 0; i < d.processes.size(); ++i) {
        const auto& p = d.processes[i];
        if (p.parent.kind != Owner::Kind::None ||
            d.instance(p.instance).kind == InstanceKind::Program)
            return {};
        if (p.kind == ProcessKind::Initial) {
            if (driver) return {};
            driver = &p;
            // No callbacks, event controls, delayed NBA, assertion or monitor.
            for (const auto& block : p.blocks)
                for (const auto& ins : block.instrs) {
                    if (ins.op == Op::Syscall && !ins.operands.empty() &&
                        (ins.operands.front().text == "$display" ||
                         ins.operands.front().text == "$finish"))
                        continue;
                    if (ins.op != Op::Load && ins.op != Op::Store && ins.op != Op::WaitDelay &&
                        ins.op != Op::Ret && ins.op != Op::Br)
                        return {};
                }
            continue;
        }
        const bool comb = p.kind == ProcessKind::Comb;
        if ((!comb && p.kind != ProcessKind::Ff && p.kind != ProcessKind::FfPlain) ||
            !p.frame.empty() || p.triggers.size() != 1 || !p.strengthTriggers.empty() ||
            !p.implicitContainers.empty() || p.writes.size() != 1 || p.blocks.size() != 1)
            return {};
        const auto& code = p.blocks.front().instrs;
        if (code.size() != 3 || code[0].op != Op::Load ||
            code[1].op != (comb ? Op::Store : Op::Nba) || code[2].op != Op::Ret ||
            code[1].operands.size() != 2 || code[1].operands[1].kind != Operand::Kind::Temp ||
            code[1].operands[1].id != code[0].result.index())
            return {};
        const auto& input = code[0].operands.front();
        const auto& output = code[1].operands.front();
        if (input.kind != Operand::Kind::Slot || output.kind != Operand::Kind::Slot ||
            input.firstElem || output.firstElem || input.lsb || output.lsb || input.numElems > 1 ||
            output.numElems > 1)
            return {};
        const auto bits = width(input.asSlot());
        if (!bits || width(output.asSlot()) != bits || code[0].type.width != bits ||
            d.slot(input.asSlot()).type.kind != d.slot(output.asSlot()).type.kind ||
            code[0].type.kind != d.slot(input.asSlot()).type.kind ||
            (input.width && input.width != bits) || (output.width && output.width != bits))
            return {};
        const auto& t = p.triggers.front();
        if (t.guard != kNone || t.watch != kNone || t.range.lsb || t.range.firstElem ||
            t.range.numElems > 1 || t.edge != (comb ? Edge::Any : Edge::Pos) ||
            (t.range.width && t.range.width != (comb ? bits : 1U)))
            return {};
        const ClockCopy copy{ProcessId{i}, input.asSlot(), output.asSlot(), bits};
        if (comb) {
            if (t.range.slot != copy.input) return {};
            fanout.push_back(copy);
        } else {
            if (clock == kNone) clock = t.range.slot;
            if (t.range.slot != clock || width(clock) != 1) return {};
            members.push_back(copy);
        }
    }
    if (!driver || fanout.empty() || members.size() < 2) return {};
    std::uint32_t producer = UINT32_MAX;
    const auto unique = [&](SlotId target) {
        return target != clock && std::ranges::none_of(driver->writes, [=](const auto& w) {
                   return w.slot == target;
               });
    };
    // Admit exactly one chain rooted in an NBA target. Order it by
    // dependencies, including when source order is the reverse.
    for (const auto& m : fanout)
        if (!unique(m.output) || std::ranges::count(fanout, m.output, &ClockCopy::output) != 1)
            return {};
    for (std::uint32_t i = 0; i < members.size(); ++i) {
        const auto& m = members[i];
        if (!unique(m.output) || std::ranges::count(members, m.output, &ClockCopy::output) != 1 ||
            std::ranges::find(fanout, m.output, &ClockCopy::output) != fanout.end())
            return {};
        if (std::ranges::find(fanout, m.output, &ClockCopy::input) != fanout.end()) {
            if (producer != UINT32_MAX) return {};
            producer = i;
        }
    }
    if (producer == UINT32_MAX) return {};
    auto source = members[producer].output;
    for (auto at = fanout.begin(); at != fanout.end(); ++at) {
        const auto next =
            std::find_if(at, fanout.end(), [=](const auto& m) { return m.input == source; });
        if (next == fanout.end()) return {};
        std::iter_swap(at, next);
        source = at->output;
    }
    return ClockDomain{std::move(members), std::move(fanout), producer};
}
}  // namespace kirimasim::sir
