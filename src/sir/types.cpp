// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/types.h"

#include "kirimasim/sir/constant_index.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

#include "kirimasim/sir/design.h"
#include "op_info.h"

namespace kirimasim::sir {

// The signed index conversion used by verified array and indexed-part accesses.
std::optional<std::int64_t> constantIndex(const Constant& c) {
    if (c.aWords.empty() || !isIntegral(c.type) ||
        std::ranges::any_of(c.bWords, [](auto word) { return word != 0; }))
        return {};
    auto low = c.aWords.front();
    const auto width = c.type.width;
    if (width < 64 && isSigned(c.type) && (low & (UINT64_C(1) << (width - 1))) != 0)
        low |= UINT64_MAX << width;
    if (width > 64) {
        const bool negative = isSigned(c.type) && (low >> 63) != 0;
        for (std::size_t i = 1; i < c.aWords.size(); ++i) {
            const auto bits = std::min<std::size_t>(64, width - 64 * i);
            const auto expected = negative ? UINT64_MAX >> (64 - bits) : 0;
            if (c.aWords[i] != expected) return {};
        }
    }
    if (!isSigned(c.type) && low > INT64_MAX) return {};
    return std::bit_cast<std::int64_t>(low);
}

std::optional<std::uint32_t> constantElement(const Design& d, std::span<const ArrayDim> dims,
                                             std::span<const Operand> indices) {
    if (dims.size() != indices.size()) return {};
    std::uint64_t ordinal = 0;
    for (std::size_t i = 0; i < dims.size(); ++i) {
        if (indices[i].kind != Operand::Kind::Const) return {};
        const auto idx = constantIndex(d.constant(indices[i].asConst()));
        const auto [left, right] = dims[i];
        const auto [lo, hi] = std::minmax(left, right);
        if (!idx || *idx < lo || *idx > hi) return {};
        const auto offset = left <= right ? *idx - left : left - *idx;
        ordinal =
            ordinal * static_cast<std::uint64_t>(hi - lo + 1) + static_cast<std::uint64_t>(offset);
    }
    return static_cast<std::uint32_t>(ordinal);
}

Type otherDomain(Type t) {
    switch (t.kind) {
        case TypeKind::U2: return {TypeKind::U4, t.width};
        case TypeKind::S2: return {TypeKind::S4, t.width};
        case TypeKind::U4: return {TypeKind::U2, t.width};
        case TypeKind::S4: return {TypeKind::S2, t.width};
        default: return t;
    }
}

std::string toString(Type t) {
    const auto sized = [&](const char* prefix) {
        return std::string(prefix) + "<" + std::to_string(t.width) + ">";
    };
    switch (t.kind) {
        case TypeKind::Void: return "void";
        case TypeKind::U2: return sized("i2");
        case TypeKind::S2: return sized("s2");
        case TypeKind::U4: return sized("i4");
        case TypeKind::S4: return sized("s4");
        case TypeKind::Real: return "real";
        case TypeKind::ShortReal: return "shortreal";
        case TypeKind::String: return "string";
        case TypeKind::Event: return "event";
        case TypeKind::Chandle: return "chandle";
        case TypeKind::Ref:
            if (t.object != kNone)
                return std::string(t.readOnlyRef ? "ref.readonly<class<!c" : "ref<class<!c") +
                       std::to_string(t.object.index()) + ">>";
            return t.detail == kNone ? "ref" : "ref<!" + std::to_string(t.detail.index()) + ">";
        case TypeKind::DynArray: return "dynarray<!" + std::to_string(t.detail.index()) + ">";
        case TypeKind::Assoc: return "assoc<!" + std::to_string(t.detail.index()) + ">";
        case TypeKind::Queue: return "queue<!" + std::to_string(t.detail.index()) + ">";
        case TypeKind::Strength: return sized("strength");
        case TypeKind::VirtualInterface: return "vif<" + std::to_string(t.detail.index()) + ">";
        case TypeKind::Class: return "class<!c" + std::to_string(t.object.index()) + ">";
    }
    return "?";
}

Domain domainOf(Type t) {
    switch (t.kind) {
        case TypeKind::U2:
        case TypeKind::S2: return Domain::Two;
        case TypeKind::U4:
        case TypeKind::S4: return Domain::Four;
        case TypeKind::Real:
        case TypeKind::ShortReal: return Domain::Real;
        default: return Domain::Handle;
    }
}

InitValue initialValue(SlotKind k) {
    switch (k) {
        case SlotKind::Var:
        case SlotKind::Nettype: return InitValue::X;  // the data type's default (6.7.3)
        case SlotKind::Tri0:
        case SlotKind::Supply0: return InitValue::Zero;
        case SlotKind::Tri1:
        case SlotKind::Supply1: return InitValue::One;
        case SlotKind::Trireg: return InitValue::X;  // 6.7.1, at its charge strength
        default: return InitValue::Z;
    }
}

std::vector<SlotRange> unknownAtStart(const Design& d) {
    std::vector<SlotRange> out;
    for (const Process& p : d.processes) {
        if (p.kind != ProcessKind::Cont) continue;
        for (const SlotRange& w : p.writes)
            if (d.slot(w.slot).kind != SlotKind::Var && d.slot(w.slot).kind != SlotKind::Nettype &&
                isFourState(d.slot(w.slot).type))
                out.push_back(w);
    }
    return out;
}

namespace {
std::uint64_t checkedElements(const std::vector<ArrayDim>& dims) {
    std::uint64_t n = 1;
    for (const ArrayDim& d : dims) {
        const auto lo = static_cast<std::uint64_t>(std::min(d.left, d.right));
        const auto hi = static_cast<std::uint64_t>(std::max(d.left, d.right));
        const std::uint64_t span = hi - lo;
        if (span == UINT64_MAX || n > UINT64_MAX / (span + 1)) return 0;
        n *= span + 1;
    }
    return n;
}
}  // namespace

std::uint64_t elementCount(const Slot& s) { return checkedElements(s.dims); }
std::uint64_t elementCount(const FrameVar& f) { return checkedElements(f.dims); }
std::uint64_t elementCount(const ClassField& f) { return checkedElements(f.dims); }

std::string reflectedName(const Design& d, SlotId s) {
    const auto& slot = d.slot(s);
    const auto& owner = d.instance(slot.instance);
    // Only what the unit itself declares has its name already.
    return owner.kind == InstanceKind::Unit && !slot.name.starts_with(owner.scopeName + "::")
               ? owner.scopeName + "::" + slot.name
               : slot.name;
}
SlotId physicalSlot(const Design& d, SlotId s) {
    return d.slot(s).viewOf == kNone ? s : d.slot(s).viewOf;
}
SlotRange physicalRange(const Design& d, SlotRange r) {
    r.slot = physicalSlot(d, r.slot);
    return r;
}

const char* opName(Op op) {
    const auto* info = opInfo(op);
    return info ? info->text : "?";
}

Type containerValueType(const Design& d, TypeId id) {
    if (id.index() >= d.types.size()) return voidType();
    switch (d.typeEntry(id).kind) {
        case TypeEntryKind::DynArray: return dynarrayType(id);
        case TypeEntryKind::Queue: return queueType(id);
        case TypeEntryKind::Assoc: return assocType(id);
        default: return voidType();
    }
}

// Fixed-size arrays are equivalent with equivalent elements and the same
// number of them, whatever their bounds (6.22.2).
bool equivalentRows(const std::optional<FixedRow>& a, const std::optional<FixedRow>& b) {
    const auto count = [](const FixedRow& row) {
        return std::abs(std::int64_t{row.left} - row.right);
    };
    return a && b ? a->leaf == b->leaf && count(*a) == count(*b) : !a && !b;
}

bool equivalentValueTypes(const Design& d, Type a, Type b) {
    if (a.kind == TypeKind::Ref && b.kind == TypeKind::Ref) {
        if (a.detail == kNone || b.detail == kNone) return a == b;
        if (a.width != 0 || b.width != 0) return false;
        a = containerValueType(d, a.detail);
        b = containerValueType(d, b.detail);
        if (!isContainer(a) || !isContainer(b)) return false;
    }
    for (std::size_t remaining = d.types.size() + 1; remaining != 0; --remaining) {
        if (a.kind != b.kind || a.width != b.width) return false;
        if (!isContainer(a)) return a == b;
        if (a.width != 0 || containerValueType(d, a.detail) != a ||
            containerValueType(d, b.detail) != b)
            return false;
        const TypeEntry& x = d.types[a.detail.index()];
        const TypeEntry& y = d.types[b.detail.index()];
        if (x.keyParts != y.keyParts || !equivalentRows(x.fixedRow, y.fixedRow) ||
            x.fixedSize != y.fixedSize || x.userDefault != y.userDefault ||
            !sameConstant(d, x.elementDefault, y.elementDefault))
            return false;
        a = x.value;
        b = y.value;
    }
    return false;
}

bool sameConstant(const Design& d, ConstId a, ConstId b) {
    if (a == b) return true;
    if (a.index() >= d.constants.size() || b.index() >= d.constants.size()) return false;
    const Constant& x = d.constant(a);
    const Constant& y = d.constant(b);
    return x.type == y.type && x.aWords == y.aWords && x.bWords == y.bWords && x.bytes == y.bytes;
}

bool isContainerOp(Op op) { return op >= Op::ContainerNew && op <= Op::AssocErase; }
bool isObjectOp(Op op) {
    return (op >= Op::ObjectNew && op <= Op::ObjectWeakClear) || op == Op::ObjectRandstate ||
           op == Op::ObjectRandstateSet || op == Op::ObjectElementMode ||
           op == Op::ObjectElementModeSet || op == Op::ObjectElementModeResize;
}

PostponedAccess postponedAccess(const Design& design, const Instr& in) {
    const auto* info = opInfo(in.op);
    if (!info) return PostponedAccess::External;
    switch (info->postponed) {
        case PostponedRule::Local: return PostponedAccess::Local;
        case PostponedRule::External: return PostponedAccess::External;
        case PostponedRule::Ref0: return PostponedAccess::Ref0;
        case PostponedRule::Ref1: return PostponedAccess::Ref1;
        case PostponedRule::Slot:
        case PostponedRule::Place: {
            if (in.operands.empty()) return PostponedAccess::External;
            const auto& target = in.operands.front();
            if (info->postponed == PostponedRule::Place && target.kind == Operand::Kind::Frame)
                return PostponedAccess::Local;
            const bool local = target.kind == Operand::Kind::Slot &&
                               target.id < design.slots.size() &&
                               design.slots[target.id].subroutine != kNone;
            return local ? PostponedAccess::Local : PostponedAccess::External;
        }
    }
    return PostponedAccess::External;
}

bool isContainerMutation(Op op) {
    const auto* info = opInfo(op);
    return info && info->writeTarget == OpWriteTarget::ContainerReceiver;
}

bool isTerminator(Op op) {
    const auto* info = opInfo(op);
    return info && info->flow != OpFlow::Next;
}

bool isWait(const Instr& in) {
    const auto* info = opInfo(in.op);
    if (!info) return false;
    if (info->flow == OpFlow::Fork) {
        // fork @P..., "<join kind>", bbN
        return in.operands.size() >= 2 && in.operands[in.operands.size() - 2].text != "join_none";
    }
    return info->flow == OpFlow::Wait;
}

bool waitsForbidden(ProcessKind k) {
    switch (k) {
        case ProcessKind::Cont:
        case ProcessKind::Comb:
        case ProcessKind::Latch:
        case ProcessKind::CombAt:
        case ProcessKind::Ff:
        case ProcessKind::FfPlain:
        case ProcessKind::Final:
        case ProcessKind::StaticInit:
        case ProcessKind::Override:
        case ProcessKind::Postponed: return true;
        case ProcessKind::Initial:
        case ProcessKind::General: return false;
    }
    return true;
}

const char* kindName(ProcessKind k) {
    switch (k) {
        case ProcessKind::Cont: return "cont";
        case ProcessKind::Comb: return "comb";
        case ProcessKind::Latch: return "latch";
        case ProcessKind::CombAt: return "comb-at";
        case ProcessKind::Ff: return "ff";
        case ProcessKind::FfPlain: return "ff-plain";
        case ProcessKind::Initial: return "initial";
        case ProcessKind::Final: return "final";
        case ProcessKind::General: return "general";
        case ProcessKind::StaticInit: return "static-init";
        case ProcessKind::Override: return "override";
        case ProcessKind::Postponed: return "postponed";
    }
    return "?";
}

const char* kindName(SlotKind k) {
    switch (k) {
        case SlotKind::Var: return "var";
        case SlotKind::Wire: return "wire";
        case SlotKind::Tri: return "tri";
        case SlotKind::Wand: return "wand";
        case SlotKind::Triand: return "triand";
        case SlotKind::Wor: return "wor";
        case SlotKind::Trior: return "trior";
        case SlotKind::Tri0: return "tri0";
        case SlotKind::Tri1: return "tri1";
        case SlotKind::Supply0: return "supply0";
        case SlotKind::Supply1: return "supply1";
        case SlotKind::Uwire: return "uwire";
        case SlotKind::Trireg: return "trireg";
        case SlotKind::Nettype: return "nettype";
    }
    return "?";
}

const char* kindName(SubroutineKind k) {
    switch (k) {
        case SubroutineKind::Function: return "function";
        case SubroutineKind::Task: return "task";
        case SubroutineKind::Guard: return "guard";
        case SubroutineKind::Watch: return "watch";
        case SubroutineKind::VpiArgument: return "vpi-argument";
        case SubroutineKind::PathCondition: return "path-condition";
        case SubroutineKind::ClockingSource: return "clocking-source";
    }
    return "?";
}

const char* kindName(TypeEntryKind k) {
    switch (k) {
        case TypeEntryKind::Enum: return "enum";
        case TypeEntryKind::PackedStruct: return "struct.packed";
        case TypeEntryKind::PackedUnion: return "union.packed";
        case TypeEntryKind::UnpackedStruct: return "struct";
        case TypeEntryKind::Array: return "array";
        case TypeEntryKind::Udp: return "udp";
        case TypeEntryKind::DynArray: return "dynarray";
        case TypeEntryKind::Queue: return "queue";
        case TypeEntryKind::Assoc: return "assoc";
    }
    return "?";
}

const char* directionName(Direction d) {
    switch (d) {
        case Direction::Input: return "input";
        case Direction::Output: return "output";
        case Direction::Inout: return "inout";
        case Direction::Ref: return "ref";
        case Direction::ConstRef: return "const.ref";
    }
    return "?";
}

const char* edgeName(Edge e) {
    switch (e) {
        case Edge::Any: return "any";
        case Edge::Pos: return "posedge";
        case Edge::Neg: return "negedge";
        case Edge::Both: return "edge";
    }
    return "?";
}

bool validSlotRange(const Design& d, SlotRange range) {
    const auto [s, firstElem, numElems, lsb, width] = range;
    if (s.index() >= d.slots.size()) return false;
    const Slot& slot = d.slot(s);
    if (slot.dims.empty()) {
        if (firstElem != 0 || numElems != 0) return false;
    } else if (numElems != 0) {
        const std::uint64_t end = std::uint64_t{firstElem} + numElems;
        if (end > elementCount(slot)) return false;
    } else if (firstElem != 0) {
        return false;
    }
    if (width == 0) return lsb == 0;
    return isIntegral(slot.type) && lsb + width <= slot.type.width && lsb + width > lsb;
}

bool writesSlot(Op op) {
    const auto* info = opInfo(op);
    return info && info->writeTarget == OpWriteTarget::FirstSlot;
}

bool covers(const Slot& s, const SlotRange& outer, const SlotRange& inner) {
    if (outer.slot != inner.slot) return false;
    return covers(elementCount(s), s.type.width, outer, inner);
}

bool overlaps(const Slot& s, const SlotRange& a, const SlotRange& b) {
    if (a.slot != b.slot) return false;
    const auto elements = elementCount(s);
    // A value without bits of its own, such as a real or a string, is one unit.
    const auto width = std::max(s.type.width, 1U);
    return a.firstElem < b.endElem(elements) && b.firstElem < a.endElem(elements) &&
           a.lsb < b.endBit(width) && b.lsb < a.endBit(width);
}

}  // namespace kirimasim::sir
