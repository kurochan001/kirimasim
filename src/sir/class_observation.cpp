// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/classes.h"

#include <type_traits>

namespace kirimasim::sir {
namespace {
bool objectType(const Design& d, Type type) {
    for (std::size_t depth = 0; depth <= d.types.size(); ++depth) {
        if (isClass(type) || type.object != kNone) return true;
        if ((!isContainer(type) && type.kind != TypeKind::Ref) || type.detail == kNone)
            return false;
        if (type.detail.index() >= d.types.size()) return true;
        type = d.types[type.detail.index()].value;
    }
    return true;
}
// What an observer cannot see change: the inside of an object. A handle is a
// value of its slot, whose writes wake the observer as those of any slot do,
// and the class and the number of an object never change.
bool readsInside(const Design& d, Type type) {
    return type.kind == TypeKind::Ref || (!isClass(type) && objectType(d, type));
}
bool readsInside(Op op) {
    return isObjectOp(op) && op != Op::ObjectId && op != Op::ObjectView && op != Op::ObjectCast;
}
struct BodyUse {
    bool inside = false;
    std::vector<std::size_t> callees;
};
}  // namespace

bool classExecutionShapeSupported(const Design& d) {
    // A handle layout, and a container of them, print the object's class and
    // ordinal (SIR_SPEC.md 5.9); other layouts over objects stay outside.
    for (const auto& pattern : d.patterns)
        if (pattern.kind != PatternLayout::Kind::Handle &&
            pattern.kind != PatternLayout::Kind::Container && objectType(d, pattern.value))
            return false;
    for (const auto& slot : d.slots)
        if (objectType(d, slot.type) && (slot.flags & kForceTarget) != 0) return false;

    const auto processes = d.processes.size();
    std::vector<BodyUse> uses(processes + d.subroutines.size());
    std::vector<bool> observers(uses.size(), false);
    const auto observeSub = [&](SubroutineId id) {
        if (id != kNone) observers[processes + id.index()] = true;
    };
    const auto observeSlot = [&](SlotId id) {
        return id == kNone || !readsInside(d, d.slots[id.index()].type);
    };
    const auto scan = [&](const auto& item, std::size_t id, std::span<const FrameVar> frame) {
        std::vector<Type> temps(item.numTemps);
        for (const auto& block : item.blocks) {
            for (const auto& param : block.params)
                temps[param.temp.index()] = param.type;
            for (const auto& in : block.instrs)
                if (in.result != kNone) temps[in.result.index()] = in.type;
        }
        const auto operandType = [&](const Operand& operand) {
            switch (operand.kind) {
                case Operand::Kind::Temp: return temps[operand.id];
                case Operand::Kind::Const: return d.constants[operand.id].type;
                case Operand::Kind::Slot: return d.slots[operand.id].type;
                case Operand::Kind::Frame: return frame[operand.id].type;
                default: return voidType();
            }
        };
        auto& use = uses[id];
        for (const auto& block : item.blocks)
            for (const auto& in : block.instrs) {
                use.inside = use.inside || readsInside(in.op) || readsInside(d, in.type);
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    const auto& operand = in.operands[i];
                    const auto type = operandType(operand);
                    // Untyped refs can designate an object property. Their
                    // provenance is still outside object observer support.
                    use.inside = use.inside || readsInside(d, type);
                    if (operand.kind == Operand::Kind::Subroutine)
                        use.callees.push_back(processes + operand.id);
                    // The embedded covergroup retains its declaring object. This
                    // operand is a receiver, never an item to format or observe.
                    const bool coverageOwner = i == 1 && in.op == Op::Syscall &&
                                               in.operands[0].kind == Operand::Kind::Text &&
                                               in.operands[0].text == "$coverage.new" &&
                                               isClass(type);
                    if (!coverageOwner && objectType(d, type) &&
                        (in.op == Op::Syscall || in.op == Op::Builtin || in.op == Op::Strobe))
                        return false;
                    if ((in.op == Op::WaitEvent || in.op == Op::WaitNamed ||
                         in.op == Op::WaitOrder) &&
                        readsInside(d, type))
                        return false;
                }
                if (in.op == Op::Monitor) observers[in.operands[0].id] = true;
            }
        return true;
    };
    for (std::size_t i = 0; i < processes; ++i) {
        const auto& process = d.processes[i];
        switch (process.kind) {
            // An assign or force observes its RHS in a separate process
            // (SCHEDULER_SPEC 14). Its caller can independently use objects.
            case ProcessKind::Override:
            case ProcessKind::Cont:
            case ProcessKind::CombAt: observers[i] = true; break;
            // Comb/latch use their filtered implicit triggers; explicit clocks
            // use their trigger evaluators. Neither observes the executable body.
            case ProcessKind::Comb:
            case ProcessKind::Latch:
            case ProcessKind::Ff:
            case ProcessKind::FfPlain: break;
            default: break;
        }
        // A reference to a class object adds nothing to the sensitivity of
        // these (9.2.2.2.1), so that its handle is no trigger of theirs.
        const bool implicit =
            process.kind == ProcessKind::Comb || process.kind == ProcessKind::Latch;
        for (const auto& trigger : process.triggers) {
            const auto slot = trigger.range.slot;
            if (!observeSlot(slot) || (implicit && slot != kNone && isClass(d.slot(slot).type)))
                return false;
            observeSub(trigger.guard);
            observeSub(trigger.watch);
        }
        if (!scan(process, i, process.frame)) return false;
    }
    for (std::size_t i = 0; i < d.subroutines.size(); ++i) {
        const auto& sub = d.subroutines[i];
        std::span<const FrameVar> frame = sub.frame;
        if (readsWaiterFrame(sub.kind)) {
            // A guard or watch is an observer only as a trigger of a process
            // or an event of a nonblocking assignment (marked above): those
            // choose their dependencies statically. Those of waits in
            // procedural code capture what they read on each evaluation,
            // fields of objects included (SCHEDULER_SPEC.md 9.5).
            frame = sub.frameOf.kind == Owner::Kind::Process
                        ? std::span(d.processes[sub.frameOf.id].frame)
                        : std::span(d.subroutines[sub.frameOf.id].frame);
        }
        if (!scan(sub, processes + i, frame)) return false;
    }
    for (const auto& layout : d.nbaLayouts) {
        // A handle written and a destination reference are values taken once
        // at issue; a container of objects would need a copy of its own. The
        // event and its guard still have their own observer checks below.
        for (const auto type : layout.values)
            if (isContainer(type) && objectType(d, type)) return false;
        for (const auto& event : layout.events)
            if (!std::visit(
                    [&](const auto& item) {
                        observeSub(item.guard);
                        if constexpr (std::is_same_v<std::decay_t<decltype(item)>, NbaWatchEvent>)
                            observeSub(item.watch);
                        if constexpr (std::is_same_v<std::decay_t<decltype(item)>, NbaSlotEvent>)
                            return observeSlot(item.part.slot);
                        return true;
                    },
                    event))
                return false;
        for (const auto& target : layout.targets)
            if (!std::visit(
                    [&](const auto& item) {
                        using T = std::decay_t<decltype(item)>;
                        if constexpr (std::is_same_v<T, NbaSlotTarget>)
                            return observeSlot(item.part.slot);
                        else if constexpr (std::is_same_v<T, NbaBitsTarget>)
                            return observeSlot(item.parent.slot);
                        else if constexpr (std::is_same_v<T, NbaElementTarget> ||
                                           std::is_same_v<T, NbaStringCharTarget>)
                            return item.slot != kNone && observeSlot(item.slot);
                        else if constexpr (std::is_same_v<T, NbaRefTarget> ||
                                           std::is_same_v<T, NbaRefBitsTarget>)
                            return !isContainer(item.target) && item.target.kind != TypeKind::Event;
                        else
                            return std::is_same_v<T, NbaTriggerTarget>;
                    },
                    target))
                return false;
    }

    // Propagate through ordinary calls to a fixed point, including recursive
    // call groups. No observer can hide object reads in another function.
    std::vector<std::vector<std::size_t>> callers(uses.size());
    std::vector<std::size_t> pending;
    pending.reserve(uses.size());
    for (std::size_t i = 0; i < uses.size(); ++i) {
        if (uses[i].inside) pending.push_back(i);
        for (const auto callee : uses[i].callees)
            callers[callee].push_back(i);
    }
    for (std::size_t next = 0; next < pending.size(); ++next)
        for (const auto caller : callers[pending[next]])
            if (!uses[caller].inside) {
                uses[caller].inside = true;
                pending.push_back(caller);
            }
    for (std::size_t i = 0; i < uses.size(); ++i)
        if (observers[i] && uses[i].inside) return false;
    return true;
}
}  // namespace kirimasim::sir
