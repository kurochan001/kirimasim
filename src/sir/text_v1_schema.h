// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <array>
#include <string_view>
#include <type_traits>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir::text_v1 {

template <typename T>
constexpr bool usesKindTag = std::is_same_v<T, Operand> || std::is_same_v<T, TypeEntry>;

template <typename T> constexpr std::string_view recordTag() {
#define KIRIMASIM_SIR_RECORD(Struct, tag)                                                          \
    if constexpr (std::is_same_v<T, Struct>) return tag;
#define KIRIMASIM_SIR_FIELD(Struct, member, mode)
#define KIRIMASIM_SIR_KIND(Struct, kind, tag)
#define KIRIMASIM_SIR_KIND_FIELD(Struct, kind, member)
#include "kirimasim/sir/records.def"
#undef KIRIMASIM_SIR_RECORD
#undef KIRIMASIM_SIR_FIELD
#undef KIRIMASIM_SIR_KIND
#undef KIRIMASIM_SIR_KIND_FIELD
    return {};
}

template <typename T, typename Visit> void visitTags(Visit visit) {
    if constexpr (usesKindTag<T>) {
#define KIRIMASIM_SIR_RECORD(Struct, tag)
#define KIRIMASIM_SIR_FIELD(Struct, member, mode)
#define KIRIMASIM_SIR_KIND(Struct, kind, tag)                                                      \
    if constexpr (std::is_same_v<T, Struct>) visit(tag, kind);
#define KIRIMASIM_SIR_KIND_FIELD(Struct, kind, member)
#include "kirimasim/sir/records.def"
#undef KIRIMASIM_SIR_RECORD
#undef KIRIMASIM_SIR_FIELD
#undef KIRIMASIM_SIR_KIND
#undef KIRIMASIM_SIR_KIND_FIELD
    } else {
        static_assert(!recordTag<T>().empty(), "SIR record needs a text tag and fields");
        visit(recordTag<T>());
    }
}

template <typename T, bool selected = true, typename Visit>
void visitFields(const T& record, Visit visit) {
#define KIRIMASIM_SIR_RECORD(Struct, tag)
#define KIRIMASIM_SIR_FIELD(Struct, member, mode) KIRIMASIM_SIR_VISIT_##mode(Struct, member)
#define KIRIMASIM_SIR_VISIT_value(Struct, member)                                                  \
    if constexpr (std::is_same_v<T, Struct> && (!selected || !usesKindTag<T>))                     \
        visit(std::string_view{#member}, &Struct::member);
#define KIRIMASIM_SIR_VISIT_derived(Struct, member)
#define KIRIMASIM_SIR_VISIT_optional(Struct, member) KIRIMASIM_SIR_VISIT_value(Struct, member)
#define KIRIMASIM_SIR_KIND(Struct, value, tag)
#define KIRIMASIM_SIR_KIND_FIELD(Struct, value, member)                                            \
    if constexpr (std::is_same_v<T, Struct> && selected) {                                         \
        if (record.kind == (value)) visit(std::string_view{#member}, &Struct::member);             \
    }
#include "kirimasim/sir/records.def"
#undef KIRIMASIM_SIR_RECORD
#undef KIRIMASIM_SIR_FIELD
#undef KIRIMASIM_SIR_VISIT_value
#undef KIRIMASIM_SIR_VISIT_derived
#undef KIRIMASIM_SIR_VISIT_optional
#undef KIRIMASIM_SIR_KIND
#undef KIRIMASIM_SIR_KIND_FIELD
}

/// Whether a field is written only when it differs from its default.
template <typename T> constexpr bool optionalField(std::string_view name) {
#define KIRIMASIM_SIR_RECORD(Struct, tag)
#define KIRIMASIM_SIR_FIELD(Struct, member, mode) KIRIMASIM_SIR_OPTIONAL_##mode(Struct, member)
#define KIRIMASIM_SIR_OPTIONAL_value(Struct, member)
#define KIRIMASIM_SIR_OPTIONAL_derived(Struct, member)
#define KIRIMASIM_SIR_OPTIONAL_optional(Struct, member)                                            \
    if constexpr (std::is_same_v<T, Struct>)                                                       \
        if (name == #member) return true;
#define KIRIMASIM_SIR_KIND(Struct, value, tag)
#define KIRIMASIM_SIR_KIND_FIELD(Struct, value, member)
#include "kirimasim/sir/records.def"
#undef KIRIMASIM_SIR_RECORD
#undef KIRIMASIM_SIR_FIELD
#undef KIRIMASIM_SIR_OPTIONAL_value
#undef KIRIMASIM_SIR_OPTIONAL_derived
#undef KIRIMASIM_SIR_OPTIONAL_optional
#undef KIRIMASIM_SIR_KIND
#undef KIRIMASIM_SIR_KIND_FIELD
    return false;
}

/// Whether a field of one kind of a record is written only when it differs
/// from its default: the fixed row of a queue and of an associative array,
/// which format 1 got after that of a dynamic array.
template <typename T> bool optionalField(const T& record, std::string_view name) {
    if constexpr (std::is_same_v<T, TypeEntry>)
        if ((record.kind == TypeEntryKind::Queue || record.kind == TypeEntryKind::Assoc) &&
            name == "fixedRow")
            return true;
    return optionalField<T>(name);
}

template <typename E> struct EnumItemText {
    E value;
    std::string_view name;
};

// Each scalar enum uses its symbolic values. Op's stable names already live in ops.def.
#define ENUM_VALUE(name)                                                                           \
    EnumItemText { E::name, #name }
#define ENUM_ITEMS(Enum, ...)                                                                      \
    constexpr auto enumItems(Enum) {                                                               \
        using E = Enum;                                                                            \
        return std::array{__VA_ARGS__};                                                            \
    }

ENUM_ITEMS(ConstraintExpr::Kind, ENUM_VALUE(Constant), ENUM_VALUE(Random), ENUM_VALUE(Argument),
           ENUM_VALUE(Field), ENUM_VALUE(Slot), ENUM_VALUE(Operation), ENUM_VALUE(Size),
           ENUM_VALUE(Element), ENUM_VALUE(Loop), ENUM_VALUE(Reduce), ENUM_VALUE(Call))
ENUM_ITEMS(ConstraintOp, ENUM_VALUE(Add), ENUM_VALUE(Sub), ENUM_VALUE(Mul), ENUM_VALUE(Div),
           ENUM_VALUE(Mod), ENUM_VALUE(And), ENUM_VALUE(Or), ENUM_VALUE(Xor), ENUM_VALUE(Not),
           ENUM_VALUE(Shl), ENUM_VALUE(Shr), ENUM_VALUE(AShr), ENUM_VALUE(Eq), ENUM_VALUE(Ne),
           ENUM_VALUE(Lt), ENUM_VALUE(Le), ENUM_VALUE(Gt), ENUM_VALUE(Ge), ENUM_VALUE(BoolAnd),
           ENUM_VALUE(BoolOr), ENUM_VALUE(BoolNot), ENUM_VALUE(Implies), ENUM_VALUE(Conditional),
           ENUM_VALUE(Extract), ENUM_VALUE(Concat), ENUM_VALUE(ZeroExtend), ENUM_VALUE(SignExtend),
           ENUM_VALUE(Inside), ENUM_VALUE(Dist), ENUM_VALUE(CheckedState), ENUM_VALUE(Select))
ENUM_ITEMS(ErrorOrigin, ENUM_VALUE(Explicit), ENUM_VALUE(DefaultAssertion))
ENUM_ITEMS(TypeKind, ENUM_VALUE(Void), ENUM_VALUE(U2), ENUM_VALUE(S2), ENUM_VALUE(U4),
           ENUM_VALUE(S4), ENUM_VALUE(Real), ENUM_VALUE(ShortReal), ENUM_VALUE(String),
           ENUM_VALUE(Event), ENUM_VALUE(Chandle), ENUM_VALUE(Ref), ENUM_VALUE(DynArray),
           ENUM_VALUE(Queue), ENUM_VALUE(Strength), ENUM_VALUE(Class), ENUM_VALUE(Assoc),
           ENUM_VALUE(VirtualInterface))
ENUM_ITEMS(SlotKind, ENUM_VALUE(Var), ENUM_VALUE(Wire), ENUM_VALUE(Tri), ENUM_VALUE(Wand),
           ENUM_VALUE(Triand), ENUM_VALUE(Wor), ENUM_VALUE(Trior), ENUM_VALUE(Tri0),
           ENUM_VALUE(Tri1), ENUM_VALUE(Supply0), ENUM_VALUE(Supply1), ENUM_VALUE(Uwire),
           ENUM_VALUE(Trireg), ENUM_VALUE(Nettype))
ENUM_ITEMS(InstanceKind, ENUM_VALUE(Module), ENUM_VALUE(Package), ENUM_VALUE(Unit),
           ENUM_VALUE(Program), ENUM_VALUE(Checker))
ENUM_ITEMS(PatternLayout::Kind, ENUM_VALUE(Integral), ENUM_VALUE(Real), ENUM_VALUE(String),
           ENUM_VALUE(Enumeration), ENUM_VALUE(Record), ENUM_VALUE(PackedRecord), ENUM_VALUE(Array),
           ENUM_VALUE(Union), ENUM_VALUE(PackedUnion), ENUM_VALUE(TaggedUnion),
           ENUM_VALUE(Container), ENUM_VALUE(Handle), ENUM_VALUE(Tagged), ENUM_VALUE(PackedTagged),
           ENUM_VALUE(Overlay))
ENUM_ITEMS(FrameHome, ENUM_VALUE(Ordinary), ENUM_VALUE(Scoped), ENUM_VALUE(Capture))
ENUM_ITEMS(ProcessKind, ENUM_VALUE(Cont), ENUM_VALUE(Comb), ENUM_VALUE(Latch), ENUM_VALUE(CombAt),
           ENUM_VALUE(Ff), ENUM_VALUE(FfPlain), ENUM_VALUE(Initial), ENUM_VALUE(Final),
           ENUM_VALUE(General), ENUM_VALUE(StaticInit), ENUM_VALUE(Override), ENUM_VALUE(Postponed))
ENUM_ITEMS(Edge, ENUM_VALUE(Any), ENUM_VALUE(Pos), ENUM_VALUE(Neg), ENUM_VALUE(Both))
ENUM_ITEMS(StrengthOriginKind, ENUM_VALUE(Process), ENUM_VALUE(Pull), ENUM_VALUE(Supply),
           ENUM_VALUE(Load))
ENUM_ITEMS(ModulePathEnable, ENUM_VALUE(Always), ENUM_VALUE(Condition), ENUM_VALUE(IfNone))
ENUM_ITEMS(ModulePathConnection, ENUM_VALUE(Parallel), ENUM_VALUE(Full))
ENUM_ITEMS(ModulePathPulseLimits, ENUM_VALUE(Percent), ENUM_VALUE(Ticks))
ENUM_ITEMS(TerminalSelect, ENUM_VALUE(Whole), ENUM_VALUE(Bit), ENUM_VALUE(Part),
           ENUM_VALUE(Expression))
ENUM_ITEMS(TerminalDirection, ENUM_VALUE(None), ENUM_VALUE(Input), ENUM_VALUE(Output),
           ENUM_VALUE(InOut))
ENUM_ITEMS(PathPolarity, ENUM_VALUE(Unknown), ENUM_VALUE(Positive), ENUM_VALUE(Negative))
ENUM_ITEMS(ConditionNodeKind, ENUM_VALUE(Signal), ENUM_VALUE(Constant), ENUM_VALUE(Unary),
           ENUM_VALUE(Binary), ENUM_VALUE(Conditional), ENUM_VALUE(Concat), ENUM_VALUE(Replicate))
ENUM_ITEMS(ConditionOperator, ENUM_VALUE(None), ENUM_VALUE(Plus), ENUM_VALUE(Minus),
           ENUM_VALUE(LogicalNot), ENUM_VALUE(BitNot), ENUM_VALUE(And), ENUM_VALUE(Nand),
           ENUM_VALUE(Or), ENUM_VALUE(Nor), ENUM_VALUE(Xor), ENUM_VALUE(Xnor), ENUM_VALUE(Multiply),
           ENUM_VALUE(Divide), ENUM_VALUE(Modulo), ENUM_VALUE(ShiftLeft), ENUM_VALUE(ShiftRight),
           ENUM_VALUE(Less), ENUM_VALUE(LessEqual), ENUM_VALUE(Greater), ENUM_VALUE(GreaterEqual),
           ENUM_VALUE(Equal), ENUM_VALUE(NotEqual), ENUM_VALUE(CaseEqual), ENUM_VALUE(CaseNotEqual),
           ENUM_VALUE(LogicalAnd), ENUM_VALUE(LogicalOr))
ENUM_ITEMS(TimingCheckKind, ENUM_VALUE(Setup), ENUM_VALUE(Hold), ENUM_VALUE(SetupHold),
           ENUM_VALUE(Removal), ENUM_VALUE(Recovery), ENUM_VALUE(RecRem), ENUM_VALUE(Skew),
           ENUM_VALUE(TimeSkew), ENUM_VALUE(FullSkew), ENUM_VALUE(Period), ENUM_VALUE(Width),
           ENUM_VALUE(NoChange))
ENUM_ITEMS(StrengthEdgeKind, ENUM_VALUE(Identity), ENUM_VALUE(Tran), ENUM_VALUE(Rtran),
           ENUM_VALUE(Tranif0), ENUM_VALUE(Tranif1), ENUM_VALUE(Rtranif0), ENUM_VALUE(Rtranif1))
ENUM_ITEMS(Owner::Kind, ENUM_VALUE(None), ENUM_VALUE(Process), ENUM_VALUE(Subroutine))
ENUM_ITEMS(SubroutineKind, ENUM_VALUE(Function), ENUM_VALUE(Task), ENUM_VALUE(Guard),
           ENUM_VALUE(Watch), ENUM_VALUE(PathCondition), ENUM_VALUE(VpiArgument),
           ENUM_VALUE(ClockingSource))
ENUM_ITEMS(Direction, ENUM_VALUE(Input), ENUM_VALUE(Output), ENUM_VALUE(Inout), ENUM_VALUE(Ref),
           ENUM_VALUE(ConstRef))
ENUM_ITEMS(ClassRole, ENUM_VALUE(None), ENUM_VALUE(Constructor), ENUM_VALUE(Method),
           ENUM_VALUE(StaticMethod))
ENUM_ITEMS(DumpScopeKind, ENUM_VALUE(Module), ENUM_VALUE(Begin), ENUM_VALUE(Fork), ENUM_VALUE(Task),
           ENUM_VALUE(Function))
ENUM_ITEMS(DumpType, ENUM_VALUE(Reg), ENUM_VALUE(Integer), ENUM_VALUE(Time), ENUM_VALUE(Real),
           ENUM_VALUE(Realtime), ENUM_VALUE(Event), ENUM_VALUE(Wire), ENUM_VALUE(Tri),
           ENUM_VALUE(Wand), ENUM_VALUE(Triand), ENUM_VALUE(Wor), ENUM_VALUE(Trior),
           ENUM_VALUE(Tri0), ENUM_VALUE(Tri1), ENUM_VALUE(Supply0), ENUM_VALUE(Supply1))
ENUM_ITEMS(ForeignScopeKind, ENUM_VALUE(None), ENUM_VALUE(Module), ENUM_VALUE(Begin),
           ENUM_VALUE(Fork), ENUM_VALUE(Task), ENUM_VALUE(Function), ENUM_VALUE(Generate),
           ENUM_VALUE(GenerateArray), ENUM_VALUE(Clocking), ENUM_VALUE(Nettype),
           ENUM_VALUE(Property), ENUM_VALUE(Assertion), ENUM_VALUE(Class),
           ENUM_VALUE(ClassParameter), ENUM_VALUE(Interface), ENUM_VALUE(Program))
ENUM_ITEMS(ForeignVariableKind, ENUM_VALUE(None), ENUM_VALUE(Logic), ENUM_VALUE(Bit),
           ENUM_VALUE(Byte), ENUM_VALUE(ShortInt), ENUM_VALUE(Int), ENUM_VALUE(LongInt),
           ENUM_VALUE(Integer), ENUM_VALUE(Time), ENUM_VALUE(Real), ENUM_VALUE(ShortReal),
           ENUM_VALUE(Enum), ENUM_VALUE(Struct), ENUM_VALUE(Union), ENUM_VALUE(PackedArray),
           ENUM_VALUE(Interconnect), ENUM_VALUE(InterconnectVector))

#undef ENUM_ITEMS
#undef ENUM_VALUE

constexpr auto enumItems(Op) {
    return std::array{
#define KIRIMASIM_SIR_OP(name, text, result, flow, operands, writeTarget, postponed)               \
    EnumItemText{Op::name, std::string_view{text}},
#include "kirimasim/sir/ops.def"
#undef KIRIMASIM_SIR_OP
    };
}

}  // namespace kirimasim::sir::text_v1
