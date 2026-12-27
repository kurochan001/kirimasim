// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "verify_syscall.h"
#include "kirimasim/sir/dpi.h"

#include <limits>

#include <algorithm>
#include <array>

namespace kirimasim::sir {
namespace {
enum class Role {
    End,
    Void,
    VoidOrString,
    String,
    StringOrBits,
    Int,
    Integer,
    Byte,
    Bit,
    U32,
    U64,
    Time,
    Real,
    ShortReal,
    Foreign,
    DpiScalar,
    Class,
    Queue,
    Integral,
    Number,
    Descriptor,
    Text,
    Scope,
    FormatString,
    FrameText,
    FrameIntegral,
    FrameScan,
    FrameInt,
    FrameInteger,
    MemoryTarget,
    Level,
    TickUnit,
    Printable,
    Control
};
enum class Tail {
    Fixed,
    Format,
    ScanOutputs,
    Controls,
    AllOrNone,
    MinimumOnly,
    Memory,
    Special,
    Dpi,
    DumpRows,
    DumpScopes,
    SdfStrings,
    LogicArray
};

struct Signature {
    Role result;
    Tail tail;
    std::array<Role, 4> args;
};
constexpr Signature signature(SysTaskKind kind) {
    using enum Role;
    switch (kind) {
#define KIRIMASIM_TASK_SIGNATURE(Kind, Result, Suffix, ...)                                        \
    case SysTaskKind::Kind: return {Result, Tail::Suffix, {__VA_ARGS__}};
#include "kirimasim/sir/task_signatures.def"
#undef KIRIMASIM_TASK_SIGNATURE
    }
    return {};
}

bool textOrBits(Type t) { return t == Type{TypeKind::String} || isIntegral(t); }
bool printable(Type t) {
    return textOrBits(t) || t == Type{TypeKind::Real} || t == Type{TypeKind::ShortReal};
}

bool matches(Type t, Role role) {
    switch (role) {
        case Role::Void: return t == voidType();
        case Role::VoidOrString: return t == voidType() || t == Type{TypeKind::String};
        case Role::Int: return t == s2(32);
        case Role::Integer: return t == s4(32);
        case Role::Byte: return t == u2(8);
        case Role::Bit: return t == u2(1);
        case Role::Control: return t == u4(1);
        case Role::U32: return t == u2(32);
        case Role::U64: return t == u2(64);
        case Role::Time: return t == u4(64) || t == u2(64);
        case Role::Real: return t == Type{TypeKind::Real};
        case Role::ShortReal: return t == Type{TypeKind::ShortReal};
        case Role::String: return t == Type{TypeKind::String};
        case Role::StringOrBits: return textOrBits(t);
        case Role::Integral: return isIntegral(t);
        case Role::Number: return printable(t) && t != Type{TypeKind::String};
        case Role::Descriptor: return t == u4(32);
        case Role::Class: return isClass(t);
        case Role::Queue: return t.kind == TypeKind::Queue;
        case Role::DpiScalar:
            return t == voidType() || printable(t) || t == Type{TypeKind::Chandle};
        case Role::Foreign: return t == voidType() || isIntegral(t) || t == Type{TypeKind::Real};
        case Role::Printable: return printable(t);
        default: return false;
    }
}

struct Operands {
    const Design& d;
    std::span<const FrameVar> frame;
    std::span<const Type> temps;

    const FrameVar* field(const Operand& o) const {
        return o.kind == Operand::Kind::Frame && o.id < frame.size() ? &frame[o.id] : nullptr;
    }
    Type memoryElement(const Operand& o) const {
        if (o.lsb || o.width || o.firstElem || o.numElems) return voidType();
        if (const auto* f = field(o); f && !f->dims.empty())
            return f->type.kind == TypeKind::Ref ? f->target : f->type;
        if (o.kind == Operand::Kind::Slot && o.id < d.slots.size() && !d.slots[o.id].dims.empty())
            return d.slots[o.id].type;
        return voidType();
    }
    /// The type of the container that a value refers to as the memory of a
    /// memory file task: one of integral elements or of rows of them, whose
    /// index, when associative, is one integral value of at most 64 bits.
    const TypeEntry* memoryContainer(const Operand& o) const {
        const auto type = value(o);
        if (o.kind != Operand::Kind::Temp || type.kind != TypeKind::Ref || type.detail == kNone ||
            type.detail.index() >= d.types.size())
            return nullptr;
        const auto& entry = d.types[type.detail.index()];
        const bool keyed = entry.kind == TypeEntryKind::Assoc;
        if (!keyed && entry.kind != TypeEntryKind::DynArray && entry.kind != TypeEntryKind::Queue)
            return nullptr;
        if (!isIntegral(entry.fixedRow ? entry.fixedRow->leaf : entry.value) ||
            (keyed && (entry.keyParts.size() != 1 || !isIntegral(entry.keyParts[0]) ||
                       entry.keyParts[0].width > 64)))
            return nullptr;
        return &entry;
    }
    Type value(const Operand& o) const {
        if (o.kind == Operand::Kind::Temp && o.id < temps.size()) return temps[o.id];
        if (o.kind == Operand::Kind::Const && o.id < d.constants.size())
            return d.constants[o.id].type;
        return voidType();
    }
    bool arg(const Operand& o, Role role) const {
        switch (role) {
            case Role::Text: return o.kind == Operand::Kind::Text;
            // A name (SIR_SPEC.md 5.14), or a text as in SIR saved before it.
            case Role::Scope: return o.kind == Operand::Kind::Name || o.kind == Operand::Kind::Text;
            case Role::FormatString: return o.kind == Operand::Kind::Text || textOrBits(value(o));
            case Role::Printable:
                return o.kind == Operand::Kind::Text || o.kind == Operand::Kind::Name ||
                       printable(value(o));
            case Role::MemoryTarget:
                return isIntegral(memoryElement(o)) || memoryContainer(o) != nullptr;
            case Role::FrameIntegral:
            case Role::FrameText:
            case Role::FrameScan:
            case Role::FrameInt:
            case Role::FrameInteger: {
                const auto* f = field(o);
                if (!f || !f->dims.empty()) return false;
                if (role == Role::FrameIntegral) return isIntegral(f->type);
                if (role == Role::FrameText) return textOrBits(f->type);
                if (role == Role::FrameScan) return printable(f->type);
                return f->type == (role == Role::FrameInt ? s2(32) : s4(32));
            }
            case Role::Level:
            case Role::TickUnit: {
                if (o.kind != Operand::Kind::Const || o.id >= d.constants.size()) return false;
                const auto& c = d.constants[o.id];
                const auto nonzero = [](auto word) { return word != 0; };
                if (!isIntegral(c.type) || c.aWords.empty() ||
                    std::ranges::any_of(std::span(c.aWords).subspan(1), nonzero) ||
                    std::ranges::any_of(c.bWords, nonzero))
                    return false;
                return role == Role::Level ? c.aWords.front() <= 2 : c.aWords.front() != 0;
            }
            default: return matches(value(o), role);
        }
    }
};

bool dpiType(char code, Type type) {
    switch (code) {
        case 'v': return type == voidType();
        case 'B': return isIntegral(type) && !isFourState(type);
        case 'L': return isIntegral(type) && isFourState(type);
        case 'b': return type == u2(1) || type == s2(1);
        case 'l': return type == u4(1) || type == s4(1);
        case 'c': return type == s2(8);
        case 'C': return type == u2(8);
        case 'h': return type == s2(16);
        case 'H': return type == u2(16);
        case 'i': return type == s2(32);
        case 'I': return type == u2(32);
        case 'j': return type == s2(64);
        case 'J': return type == u2(64);
        case 'f': return type == Type{TypeKind::ShortReal};
        case 'd': return type == Type{TypeKind::Real};
        case 's': return type == Type{TypeKind::String};
        case 'p': return type == Type{TypeKind::Chandle};
        default: return false;
    }
}

/// The variable that a value of a DPI formal is in: a frame variable, or the
/// storage of a formal of an exported subroutine.
struct DpiStorage {
    Type type;
    std::span<const ArrayDim> dims;
};

/// Whether the variables of a formal of an array or a structure have its
/// types, and agree on the dimensions around their values.
bool dpiAggregate(const DpiFormal& formal, std::span<const DpiStorage> values) {
    const auto leaves = dpiLeaves(formal.type);
    std::span<const ArrayDim> before;
    std::size_t rank = 0;
    for (std::size_t k = 0; k < leaves.size(); ++k) {
        const auto& leaf = leaves[k];
        const auto dims = values[k].dims;
        if (!dpiType(dpiValueCode(leaf.code), values[k].type) || dims.size() < leaf.members)
            return false;
        if (k == 0) rank = dims.size() - leaf.members;
        const auto around = rank + leaf.shared;
        if (dims.size() != rank + leaf.members ||
            (k != 0 && !std::ranges::equal(dims.first(around), before.first(around))))
            return false;
        before = dims;
    }
    // Only an open array can have an unsized packed dimension and no other.
    return isDpiArray(formal.direction) ? rank != 0 || isUnsizedPacked(formal.code()) : rank == 0;
}

bool dpiBoundsFit(std::span<const ArrayDim> dims) {
    return std::ranges::all_of(dims, [](const ArrayDim& dim) {
        const auto [low, high] = std::minmax(dim.left, dim.right);
        return low >= std::numeric_limits<int>::min() && high <= std::numeric_limits<int>::max() &&
               high - low < std::numeric_limits<int>::max();
    });
}

std::string_view dpiArgument(const Operands& values, const DpiFormal& formal,
                             std::span<const Operand> ops) {
    const char dir = dpiDirection(formal.direction), code = formal.code();
    const bool array = isDpiArray(formal.direction);
    if ((dir != 'i' && dir != 'o' && dir != 'm') || code == 'v' ||
        (isUnsizedPacked(code) && (!array || isFixedDpiArray(formal.direction))))
        return "invalid DPI argument signature";
    if (!usesDpiFrames(formal))
        return dpiType(code, values.value(ops[0])) ? std::string_view{} : "invalid DPI input type";
    const std::string_view invalid =
        !array ? formal.structure() ? "invalid DPI structure frame"
                                    : "invalid DPI output or inout frame"
        : isFixedDpiArray(formal.direction) ? "invalid DPI fixed array frame"
                                            : "invalid DPI open array frame";
    std::vector<DpiStorage> storage;
    for (const auto& op : ops) {
        const auto* frame = values.field(op);
        if (!frame || (dir != 'i' && frame->readonly) || op.width || op.lsb || op.firstElem ||
            op.numElems)
            return invalid;
        if (!dpiBoundsFit(frame->dims))
            return isFixedDpiArray(formal.direction) || !array
                       ? "DPI fixed array bounds exceed the C range"
                       : "DPI open array bounds exceed the C query range";
        storage.push_back({frame->type, frame->dims});
    }
    if (array && storage[0].dims.empty()) {
        // One run-time dimension, or none but an unsized packed one.
        const auto element = dpiArrayElement(values.d, *values.field(ops[0]), formal);
        return !formal.structure() && dpiType(dpiValueCode(code), element) ? std::string_view{}
                                                                           : invalid;
    }
    return dpiAggregate(formal, storage) ? std::string_view{} : invalid;
}

std::string_view dpiContract(const Operands& values, const Instr& in) {
    const auto& ops = in.operands;
    const auto& name = ops[1].text;
    if (!validDpiLinkageName(name)) return "invalid DPI linkage name";
    const auto& sig = ops[2].text;
    const auto formals = dpiFormals(sig);
    if (!formals || sig.front() == 'B' || sig.front() == 'L' ||
        !dpiType(sig.front() == 'T' ? 'v' : sig.front(), in.type))
        return "invalid DPI function signature or result";
    const auto count = dpiOperandCount(*formals);
    if (ops.size() != count + 3) {
        const auto& scope = ops.back();
        if (ops.size() != count + 4 || !scope.namesScope() || scope.text.empty() ||
            scope.text.find('\0') != std::string::npos)
            return "invalid DPI arity or declaring scope";
    }
    std::size_t next = 3;
    for (const auto& formal : *formals) {
        const auto error =
            dpiArgument(values, formal, std::span(ops).subspan(next, formal.operands()));
        if (!error.empty()) return error;
        next += formal.operands();
    }
    return {};
}

bool memoryTail(const Operands& operands, std::span<const Operand> args, bool load) {
    if (args.size() < 2) return false;
    const auto& target = args[1];
    const auto* field = operands.field(target);
    const auto& d = operands.d;
    auto tail = args.subspan(2);
    if (const auto* container = operands.memoryContainer(target)) {
        // A container's type does not name the enumeration of its elements.
        if (load && !tail.empty() && tail.front().kind == Operand::Kind::Type) {
            const auto row = tail.front().id;
            if (row >= d.types.size() || d.types[row].kind != TypeEntryKind::Enum ||
                d.types[row].value !=
                    (container->fixedRow ? container->fixedRow->leaf : container->value))
                return false;
            tail = tail.subspan(1);
        }
        return tail.size() <= 2 && std::ranges::all_of(tail, [&](const auto& o) {
                   return operands.value(o) == s4(64);
               });
    }
    // The signature prefix has already checked the slot or frame ID.
    const auto declared = field ? field->declType : d.slots[target.id].declType;
    if (load && (field ? field->readonly || field->type.readOnlyRef
                       : d.slots[target.id].kind != SlotKind::Var))
        return false;
    if (declared != kNone && declared.index() >= d.types.size()) return false;
    const bool enumeration =
        declared != kNone && d.types[declared.index()].kind == TypeEntryKind::Enum;
    if (load && enumeration) {
        if (tail.empty() || tail.front().kind != Operand::Kind::Type ||
            tail.front().id != declared.index())
            return false;
        tail = tail.subspan(1);
    }
    return tail.size() <= 2 &&
           std::ranges::all_of(tail, [&](const auto& o) { return operands.value(o) == s4(64); });
}
}  // namespace

bool validDpiExport(const Design& design, const Subroutine& sub) {
    const auto& sig = sub.dpiSignature;
    const auto formals = dpiFormals(sig);
    const bool task = sub.kind == SubroutineKind::Task;
    if (!validDpiLinkageName(sub.dpiExport) || sub.dpiScope.empty() ||
        sub.dpiScope.find('\0') != std::string::npos ||
        (!task && (sub.kind != SubroutineKind::Function || sub.mayWait)) || !formals ||
        dpiOperandCount(*formals) != sub.params.size() || (sig.front() == 'T') != task ||
        !dpiType(task ? 'v' : sig.front(), sub.returnType) ||
        std::string_view("BL").find(sig.front()) != std::string_view::npos)
        return false;
    auto params = std::span(sub.params);
    for (const auto& formal : *formals) {
        const char dir = dpiDirection(formal.direction);
        // An exported subroutine has no open arrays (35.5.6.1).
        if ((dir != 'i' && dir != 'o' && dir != 'm') || isUnsizedPacked(formal.code()) ||
            (dir != formal.direction && !isFixedDpiArray(formal.direction)))
            return false;
        std::vector<DpiStorage> storage;
        for (const auto& param : params.first(formal.operands())) {
            const bool automatic = param.frameVar != kNone;
            if (param.dir != (dir == 'i'   ? Direction::Input
                              : dir == 'o' ? Direction::Output
                                           : Direction::Inout) ||
                (automatic ? param.frameVar.index() >= sub.frame.size()
                           : param.slot.index() >= design.slots.size()))
                return false;
            const auto& dims =
                automatic ? sub.frame[param.frameVar.index()].dims : design.slot(param.slot).dims;
            if (!dpiBoundsFit(dims)) return false;
            storage.push_back({param.type, dims});
        }
        if (!dpiAggregate(formal, storage)) return false;
        params = params.subspan(formal.operands());
    }
    return true;
}

std::string_view syscallContractError(const Design& design, std::span<const FrameVar> frame,
                                      std::span<const Type> temps, const Instr& in,
                                      SysTaskInfo task) {
    const auto spec = signature(task.kind);
    if (!matches(in.type, spec.result)) return "result differs from its system task signature";
    if (in.operands.size() < task.minOperands)
        return "has fewer operands than its system task reads";
    const Operands values{design, frame, temps};
    const auto args = std::span(in.operands).subspan(1);
    const auto prefix =
        static_cast<std::size_t>(std::ranges::find(spec.args, Role::End) - spec.args.begin());
    for (std::size_t i = 0; i < std::min(prefix, args.size()); ++i)
        if (!values.arg(args[i], spec.args[i]))
            return "operand differs from its system task signature";
    switch (spec.tail) {
        case Tail::Dpi: return dpiContract(values, in);
        case Tail::Special:
            break;  // VPI and patterned/strength format records have dedicated checks.
        case Tail::Memory:
            if (!memoryTail(values, args, task.kind == SysTaskKind::ReadMem))
                return "invalid memory array, enum row or address operands";
            break;
        case Tail::DumpRows:
            if (!args.empty() && !values.arg(args.front(), Role::U32)) return "invalid dump level";
            for (std::size_t i = 2; i < args.size(); i += 2)
                if (args[i].kind != Operand::Kind::Const || !values.arg(args[i], Role::U32) ||
                    std::ranges::any_of(design.constants[args[i].id].bWords,
                                        [](auto w) { return w != 0; }))
                    return "invalid dump-table row operand";
            break;
        case Tail::DumpScopes:
            // "scope" and its row of the dump table, kNone for none.
            if (args.size() < 4 || args.size() % 2 != 0) return "$dumpports names no scope";
            for (std::size_t i = 2; i < args.size(); i += 2) {
                if (args[i].kind != Operand::Kind::Text || args[i].text != "scope" ||
                    args[i + 1].kind != Operand::Kind::Const || !values.arg(args[i + 1], Role::U32))
                    return "invalid scope operands of $dumpports";
                const auto& row = design.constants[args[i + 1].id];
                if (row.aWords.empty() ||
                    (row.aWords[0] != kNone &&
                     (row.aWords[0] >= design.dumpScopes.size() ||
                      design.dumpScopes[row.aWords[0]].kind != DumpScopeKind::Module)))
                    return "$dumpports names no module of the dump table";
            }
            break;
        case Tail::SdfStrings:
            // P6 M6: a module instance, the member, two percentages, then
            // six strings (SIR_SPEC.md 6).
            if (args.size() != 10) return "$sdf_annotate takes four numbers and six strings";
            for (std::size_t i = 1; i < 4; ++i) {
                const auto most = i == 1 ? 2U : 100U;
                if (args[i].kind != Operand::Kind::Const || !values.arg(args[i], Role::U32) ||
                    design.constants[args[i].id].aWords.empty() ||
                    design.constants[args[i].id].aWords[0] > most)
                    return "$sdf_annotate's member or percentages are out of range";
            }
            if (args[0].kind != Operand::Kind::Const ||
                design.constants[args[0].id].aWords.empty() ||
                design.constants[args[0].id].aWords[0] >= design.instances.size() ||
                design.instances[design.constants[args[0].id].aWords[0]].kind !=
                    InstanceKind::Module)
                return "$sdf_annotate's scope is not a module instance";
            for (std::size_t i = 4; i < args.size(); ++i)
                if (!values.arg(args[i], Role::String)) return "$sdf_annotate takes strings";
            break;
        case Tail::LogicArray: {
            // The word of the personality and the input terms, one bit each
            // for each input (SYSTEM_TASKS.md 18).
            constexpr std::array<std::string_view, 8> kinds{"and$array",  "or$array",  "nand$array",
                                                            "nor$array",  "and$plane", "or$plane",
                                                            "nand$plane", "nor$plane"};
            if (args.size() != 3 || std::ranges::find(kinds, args[0].text) == kinds.end() ||
                values.value(args[1]) != values.value(args[2]) ||
                !isFourState(values.value(args[1])))
                return "$pla.term takes a logic and two four-state values of one width";
            break;
        }
        case Tail::Fixed:
            if (args.size() > prefix) return "has extra system task operands";
            break;
        case Tail::AllOrNone:
            if (!args.empty() && args.size() != prefix)
                return "system task needs all or none of its arguments";
            break;
        case Tail::MinimumOnly:
            if (in.operands.size() != task.minOperands) return "has extra distribution arguments";
            break;
        case Tail::Format:
        case Tail::ScanOutputs:
        case Tail::Controls: {
            const auto role = spec.tail == Tail::Format        ? Role::Printable
                              : spec.tail == Tail::ScanOutputs ? Role::FrameScan
                                                               : Role::Control;
            if (args.size() < prefix || (spec.tail == Tail::Controls && args.size() == prefix))
                return "system task is missing a required argument";
            for (const auto& o : args.subspan(prefix))
                if (!values.arg(o, role)) return "invalid variadic system task operand";
            break;
        }
    }
    return {};
}
}  // namespace kirimasim::sir
