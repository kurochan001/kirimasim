// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Typed dynamic-container SIR (7.5, 7.10; SIR_SPEC 4.2.1/5.8).
// The tests build SIR independently of front, so malformed descriptors and
// operands are checked even before a language producer can make them.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"

namespace {
using namespace kirimasim::sir;

Instr make(Op op, Type type, TempId result, std::vector<Operand> operands) {
    return {op, type, result, std::move(operands), {0, 1, 1}};
}
Instr none(Op op, std::vector<Operand> operands = {}) {
    return make(op, voidType(), kNone, std::move(operands));
}
std::string errorsOf(const Design& d) {
    std::string text;
    for (const auto& e : verify(d))
        text += e.where + ": " + e.message + "\n";
    return text;
}

Design playground(Type element = s4(32), std::uint64_t capacity = 3) {
    Design d;
    d.sources = {"container.sv"};
    d.instances = {{"top", "top", kNone}};
    const Type a = dynarrayType(TypeId{0}), q = queueType(TypeId{1}), nested = queueType(TypeId{2});
    TypeEntry array;
    array.kind = TypeEntryKind::DynArray;
    array.name = "array";
    array.value = element;
    TypeEntry queue;
    queue.kind = TypeEntryKind::Queue;
    queue.name = "queue";
    queue.value = element;
    queue.maxElements = capacity;
    TypeEntry outer;
    outer.kind = TypeEntryKind::Queue;
    outer.name = "nested";
    outer.value = q;
    outer.maxElements = 2;
    d.types = {array, queue, outer};
    d.slots = {{"top.a", a}, {"top.q", q}, {"top.nested", nested}};
    d.constants = {{s4(64), {3}, {0}}, {a, {0}, {}}, {q, {0}, {}}};
    Constant data;
    data.type = element;
    if (element.kind == TypeKind::String)
        data.bytes = "payload";
    else {
        const std::size_t words = isIntegral(element) ? (element.width + 63) / 64 : 1;
        data.aWords.assign(words, 0);
        if (isFourState(element)) data.bWords.assign(words, 0);
    }
    d.constants.push_back(data);
    const Operand size = Operand::constant(ConstId{0}), empty = Operand::constant(ConstId{1}),
                  item = Operand::constant(ConstId{3});
    Subroutine sub;
    sub.name = "top.peek";
    sub.automatic = true;
    sub.returnType = q;
    sub.params = {{"receiver", Direction::ConstRef, q, kNone, FrameVarId{0}}};
    FrameVar formal;
    formal.name = "receiver";
    formal.type = refType(q.detail);
    formal.target = q;
    sub.frame = {formal};
    sub.numTemps = 2;
    sub.loc = {0, 1, 1};
    sub.blocks.resize(1);
    sub.blocks[0].instrs = {
        make(Op::Fload, refType(q.detail), TempId{0}, {Operand::frame(FrameVarId{0})}),
        make(Op::LoadRef, q, TempId{1}, {Operand::temp(TempId{0})}),
        none(Op::Ret, {Operand::temp(TempId{1})})};
    d.subroutines.push_back(std::move(sub));
    Process p;
    p.name = "top.initial";
    p.loc = {0, 1, 1};
    p.writes = {{SlotId{0}}, {SlotId{1}}, {SlotId{2}}};
    p.frame = {{"a", a}, {"q", q}, formal};
    p.blocks.resize(2);
    auto& ins = p.blocks[0].instrs;
    const auto emit = [&](Op op, Type type, std::vector<Operand> operands) {
        const TempId r{p.numTemps++};
        ins.push_back(make(op, type, r, std::move(operands)));
        return Operand::temp(r);
    };
    const auto emitVoid = [&](Op op, std::vector<Operand> operands) {
        ins.push_back(none(op, std::move(operands)));
    };
    const Operand av = emit(Op::ContainerNew, a, {size, empty});
    const Operand qv = emit(Op::ContainerCopy, q, {av});
    emit(Op::ContainerSnapshot, q, {qv});
    emit(Op::ContainerPack, q, {item, item});
    emit(Op::ContainerPack, q, {});
    emitVoid(Op::Store, {Operand::slot(SlotId{0}), av});
    emitVoid(Op::Fstore, {Operand::frame(FrameVarId{1}), qv});
    emit(Op::Fload, q, {Operand::frame(FrameVarId{1})});
    emit(Op::ContainerSize, u2(64), {qv});
    emit(Op::ContainerRead, element, {qv, size});
    const Operand ar = emit(Op::RefMake, refType(a.detail), {Operand::slot(SlotId{0})});
    const Operand qr = emit(Op::RefMake, refType(q.detail), {Operand::frame(FrameVarId{1})});
    emitVoid(Op::Fstore, {Operand::frame(FrameVarId{2}), qr});
    emit(Op::RefMake, refType(q.detail), {Operand::frame(FrameVarId{2})});
    emitVoid(Op::ContainerAssign, {Operand::typeRow(a.detail), ar, qv});
    emitVoid(Op::ContainerAssign, {Operand::typeRow(q.detail), qr, av});
    emitVoid(Op::ContainerWrite, {Operand::typeRow(a.detail), ar, size, item});
    const Operand cell = emit(Op::ContainerCell, refType(), {Operand::typeRow(q.detail), qr, size});
    emit(Op::LoadRef, element, {cell});
    emitVoid(Op::StoreRef, {cell, item});
    emit(Op::LoadRef, a, {ar});
    emitVoid(Op::StoreRef, {ar, av});
    emitVoid(Op::QueueInsert, {Operand::typeRow(q.detail), qr, size, item});
    emitVoid(Op::QueuePushFront, {Operand::typeRow(q.detail), qr, item});
    emitVoid(Op::QueuePushBack, {Operand::typeRow(q.detail), qr, item});
    emit(Op::QueuePopFront, element, {Operand::typeRow(q.detail), qr});
    emit(Op::QueuePopBack, element, {Operand::typeRow(q.detail), qr});
    emitVoid(Op::QueueErase, {Operand::typeRow(q.detail), qr, size});
    emitVoid(Op::ContainerClear, {Operand::typeRow(a.detail), ar});
    emitVoid(Op::ContainerClear, {Operand::typeRow(q.detail), qr});
    const Operand nr = emit(Op::RefMake, refType(nested.detail), {Operand::slot(SlotId{2})});
    emitVoid(Op::QueuePushBack, {Operand::typeRow(nested.detail), nr, qv});
    const Operand nestedCell =
        emit(Op::ContainerCell, refType(q.detail), {Operand::typeRow(nested.detail), nr, size});
    emitVoid(Op::QueuePushBack, {Operand::typeRow(q.detail), nestedCell, item});
    emit(Op::Call, q, {Operand::subroutine(SubroutineId{0}), qr});
    const TempId param{p.numTemps++};
    emitVoid(Op::Br, {Operand::block(BlockId{1}, 1), av});
    p.blocks[1].params = {{param, a}};
    p.blocks[1].instrs = {none(Op::Store, {Operand::slot(SlotId{0}), Operand::temp(param)}),
                          none(Op::Ret)};
    d.processes.push_back(std::move(p));
    return d;
}

Instr& instruction(Design& d, Op op) {
    auto& instructions = d.processes[0].blocks[0].instrs;
    const auto found = std::find_if(instructions.begin(), instructions.end(),
                                    [&](const Instr& i) { return i.op == op; });
    EXPECT_NE(found, instructions.end());
    return *found;
}

TEST(ContainerSir, ScalarWidthsDomainsAndNestedBindingsVerify) {
    std::vector<Type> types{{TypeKind::Real, 0},
                            {TypeKind::ShortReal, 0},
                            {TypeKind::String, 0},
                            {TypeKind::Chandle, 0}};
    types.reserve(24);
    for (const unsigned width : {1U, 32U, 64U, 65U, 129U})
        for (const Type type : {u2(width), s2(width), u4(width), s4(width)})
            types.push_back(type);
    for (const Type type : types)
        for (const std::uint64_t capacity : {0ULL, 1ULL, 3ULL, (1ULL << 40) + 1}) {
            SCOPED_TRACE(toString(type));
            SCOPED_TRACE(capacity);
            const auto d = playground(type, capacity);
            ASSERT_EQ(errorsOf(d), "");
            EXPECT_EQ(toText(d).find('?'), std::string::npos);
        }
}

// The key of an associative array that needs no layout.
constexpr Type kUnprintedKey{TypeKind::Chandle, 0};

TEST(ContainerSir, FixedRowBoundsAndLeafDomainMustMatchTheStoredValue) {
    for (const auto kind : {TypeEntryKind::DynArray, TypeEntryKind::Queue, TypeEntryKind::Assoc}) {
        Design d;
        TypeEntry row;
        row.kind = kind;
        row.value = u4(130);
        if (kind == TypeEntryKind::Assoc) row.keyParts = {kUnprintedKey};
        row.fixedRow = FixedRow{-2, -1, s4(65)};
        d.types = {row};
        ASSERT_EQ(errorsOf(d), "");
        d.types[0].fixedRow = FixedRow{-2, 0, s4(65)};
        EXPECT_NE(errorsOf(d).find("invalid fixed container row"), std::string::npos);
        d.types[0].fixedRow = FixedRow{-2, -1, s2(65)};
        EXPECT_NE(errorsOf(d).find("invalid fixed container row"), std::string::npos);
    }
}

TEST(ContainerSir, TheDimensionsOfARowCountItsLeaves) {
    Design d;
    TypeEntry row;
    row.kind = TypeEntryKind::Queue;
    row.value = u4(24);
    d.types = {row};
    const auto errors = [&](std::int32_t left, std::int32_t right, std::vector<ArrayDim> dims) {
        d.types[0].fixedRow = FixedRow{left, right, s4(4), std::move(dims)};
        return errorsOf(d);
    };
    EXPECT_EQ(errors(0, 5, {{2, 0}, {-1, 0}}), "");
    EXPECT_EQ(errors(0, 5, {{1, 1}, {0, 2}, {4, 3}}), "");
    const std::string refused = "invalid fixed container row dimensions";
    // One dimension is the range itself, which else counts from 0.
    EXPECT_NE(errors(0, 5, {{0, 5}}).find(refused), std::string::npos);
    EXPECT_NE(errors(1, 6, {{2, 0}, {-1, 0}}).find(refused), std::string::npos);
    EXPECT_NE(errors(0, 5, {{2, 0}, {0, 0}}).find(refused), std::string::npos);
    EXPECT_NE(errors(0, 5, {{2, 0}, {0, 2}}).find(refused), std::string::npos);
    EXPECT_NE(errors(0, 5, {{INT32_MIN, INT32_MAX}, {INT32_MIN, INT32_MAX}}).find(refused),
              std::string::npos);
}

// Arrays of a fixed size as elements of containers (SIR_SPEC.md 5.8).
TypeEntry fixedSizeRow(std::uint64_t size) {
    TypeEntry row;
    row.kind = TypeEntryKind::DynArray;
    row.name = "row";
    row.value = u2(8);
    row.fixedSize = size;
    return row;
}

TEST(ContainerSir, OnlyDynamicArraysOfSingleValuesHaveAFixedSize) {
    Design d;
    d.types = {fixedSizeRow(3)};
    EXPECT_EQ(errorsOf(d), "");
    d.types[0].fixedRow = FixedRow{0, 1, u2(4)};
    EXPECT_NE(errorsOf(d).find("a dynamic array of a fixed size holds single values"),
              std::string::npos);
    d.types = {fixedSizeRow(3)};
    d.constants = {{u2(8), {5}, {}}};
    d.types[0].elementDefault = ConstId{0};
    EXPECT_NE(errorsOf(d).find("a dynamic array of a fixed size holds single values"),
              std::string::npos);
    for (const auto kind : {TypeEntryKind::Queue, TypeEntryKind::Assoc}) {
        d.types = {fixedSizeRow(3)};
        d.types[0].kind = kind;
        if (kind == TypeEntryKind::Assoc) d.types[0].keyParts = {kUnprintedKey};
        EXPECT_NE(errorsOf(d).find("only a dynamic array descriptor has a fixed size"),
                  std::string::npos);
    }
}

TEST(ContainerSir, AnArrayOfAFixedSizeIsMadeOfThatManyValues) {
    const auto errors = [](std::uint64_t target, std::uint64_t source, std::size_t values,
                           bool fresh) {
        Design d;
        d.sources = {"container.sv"};
        d.instances = {{"top", "top", kNone}};
        d.types = {fixedSizeRow(target), fixedSizeRow(source)};
        const Type to = dynarrayType(TypeId{0}), from = dynarrayType(TypeId{1});
        d.constants = {{u2(8), {7}, {}}, {s4(64), {values}, {0}}, {to, {0}, {}}};
        d.slots = {{"top.to", to}, {"top.from", from}};
        Process p;
        p.name = "top.initial";
        p.loc = {0, 1, 1};
        p.writes = {{SlotId{0}}};
        p.numTemps = 3;
        p.blocks.resize(1);
        auto& ins = p.blocks[0].instrs;
        ins.push_back(fresh ? make(Op::ContainerNew, to, TempId{0},
                                   {Operand::constant(ConstId{1}), Operand::constant(ConstId{2})})
                            : make(Op::ContainerPack, to, TempId{0},
                                   std::vector<Operand>(values, Operand::constant(ConstId{0}))));
        ins.push_back(make(Op::Load, from, TempId{1}, {Operand::slot(SlotId{1})}));
        ins.push_back(make(Op::ContainerCopy, to, TempId{2}, {Operand::temp(TempId{1})}));
        ins.push_back(none(Op::Store, {Operand::slot(SlotId{0}), Operand::temp(TempId{2})}));
        ins.push_back(none(Op::Ret));
        d.processes.push_back(std::move(p));
        return errorsOf(d);
    };
    EXPECT_EQ(errors(3, 3, 3, false), "");
    for (const std::size_t values : {0U, 1U, 2U, 4U})
        EXPECT_NE(errors(3, 3, values, false)
                      .find("a dynamic array of a fixed size takes that many values"),
                  std::string::npos)
            << values;
    // An array of another size, or of none, is not the same type (6.22.2).
    EXPECT_NE(errors(3, 2, 3, false), "");
    EXPECT_NE(errors(3, 0, 3, false), "");
    EXPECT_NE(errors(0, 3, 3, false), "");
    // new[] is of arrays that are sized at run time.
    EXPECT_EQ(errors(0, 0, 3, true), "");
    EXPECT_NE(errors(3, 3, 3, true).find("a dynamic array of a fixed size has no other size"),
              std::string::npos);
}

TEST(ContainerSir, FixedRowsAreEquivalentByLeafAndCountWhateverTheirBounds) {
    // 6.22.2: the bounds of a fixed-size array may differ, its size may not.
    bool keyed = false;
    const auto assigned = [&](const FixedRow& target, Type value) {
        Design d;
        d.sources = {"container.sv"};
        d.instances = {{"top", "top", kNone}};
        TypeEntry source;
        source.kind = keyed ? TypeEntryKind::Assoc : TypeEntryKind::DynArray;
        source.name = "source";
        source.value = u4(130);
        if (keyed) source.keyParts = {kUnprintedKey};
        source.fixedRow = FixedRow{0, 1, s4(65)};
        TypeEntry other = source;
        other.name = "other";
        other.value = value;
        other.fixedRow = target;
        d.types = {source, other};
        const auto held = [&](TypeId row) { return keyed ? assocType(row) : dynarrayType(row); };
        const Type from = held(TypeId{0}), to = held(TypeId{1});
        d.slots = {{"top.source", from}, {"top.other", to}};
        Process p;
        p.name = "top.initial";
        p.loc = {0, 1, 1};
        p.writes = {{SlotId{1}}};
        p.numTemps = 2;
        p.blocks.resize(1);
        p.blocks[0].instrs = {
            make(Op::Load, from, TempId{0}, {Operand::slot(SlotId{0})}),
            make(Op::RefMake, refType(to.detail), TempId{1}, {Operand::slot(SlotId{1})}),
            none(Op::ContainerAssign,
                 {Operand::typeRow(to.detail), Operand::temp(TempId{1}), Operand::temp(TempId{0})}),
            none(Op::Ret)};
        d.processes.push_back(std::move(p));
        return errorsOf(d);
    };
    for (const bool associative : {false, true}) {
        keyed = associative;
        const std::string refused = keyed
                                        ? "incompatible associative source"
                                        : "assignment source must have an equivalent element type";
        EXPECT_EQ(assigned({0, 1, s4(65)}, u4(130)), "");
        EXPECT_EQ(assigned({-3, -4, s4(65)}, u4(130)), "");
        EXPECT_NE(assigned({0, 1, u4(65)}, u4(130)).find(refused), std::string::npos);
        EXPECT_NE(assigned({0, 4, s4(26)}, u4(130)).find(refused), std::string::npos);
    }
    EXPECT_FALSE(equivalentRows(FixedRow{0, 1, s4(65)}, FixedRow{0, 2, s4(65)}));
    EXPECT_FALSE(equivalentRows(FixedRow{0, 1, s4(65)}, std::nullopt));
    EXPECT_TRUE(equivalentRows(std::nullopt, std::nullopt));
}

TEST(ContainerSir, AssociativeKeyFieldsRetainTheirDeclaredOrderAndTypes) {
    Design d;
    PatternLayout text, number, key;
    text.kind = PatternLayout::Kind::String;
    text.value = Type{TypeKind::String, 0};
    number.value = s4(65);
    key.kind = PatternLayout::Kind::Record;
    key.members = {{"label", PatternId{0}}, {"position", PatternId{1}}};
    d.patterns = {text, number, key};
    TypeEntry array;
    array.kind = TypeEntryKind::Assoc;
    array.value = u2(8);
    array.keyLayout = PatternId{2};
    array.keyParts = {text.value, number.value};
    d.types = {array};
    ASSERT_EQ(errorsOf(d), "");
    std::swap(d.types[0].keyParts[0], d.types[0].keyParts[1]);
    EXPECT_NE(errorsOf(d).find("associative key layout differs"), std::string::npos);
    d.types[0] = array;
    d.types[0].keyLayout = PatternId{3};
    EXPECT_NE(errorsOf(d).find("invalid associative key"), std::string::npos);
}

TEST(ContainerSir, VirtualMembersMustResolveToTheNamedStorageOfEachInstance) {
    Design d;
    d.instances = {{"a", "link"}, {"b", "link"}};
    d.slots = {{"a.data", u2(8)}, {"b.data", u2(8)}};
    d.slots[1].instance = InstanceId{1};
    d.names = {{"a.data", SlotId{0}}, {"b.data", SlotId{1}}};
    d.interfaces = {{"link",
                     "link#(8)",
                     {InstanceId{0}, InstanceId{1}},
                     {{"data", u2(8), {SlotId{0}, SlotId{1}}}}}};
    ASSERT_EQ(errorsOf(d), "");
    auto& iface = d.interfaces[0];
    std::swap(iface.members[0].slots[0], iface.members[0].slots[1]);
    EXPECT_NE(errorsOf(d).find("slot differs from the instance member"), std::string::npos);
    iface.instances[1] = iface.instances[0];
    EXPECT_NE(errorsOf(d).find("duplicate concrete instance"), std::string::npos);
}

TEST(ContainerSir, VirtualMembersCanBeArraysAndContainersOfOneShape) {
    // A whole array or container of an interface is a member too, with the
    // same dimensions in every instance (VALUE_SEMANTICS.md 3.9).
    Design d = playground();
    ASSERT_EQ(errorsOf(d), "");
    const auto first = static_cast<std::uint32_t>(d.slots.size());
    const auto instance = static_cast<std::uint32_t>(d.instances.size());
    const SlotId fixed[] = {SlotId{first}, SlotId{first + 1}};
    const SlotId queue[] = {SlotId{first + 2}, SlotId{first + 3}};
    for (const char* name : {"a", "b"})
        d.instances.push_back({name, "link"});
    const Type items = queueType(TypeId{1});
    for (const auto& [name, type] : {std::pair{"a.data", u2(8)}, std::pair{"b.data", u2(8)},
                                     std::pair{"a.items", items}, std::pair{"b.items", items}}) {
        d.names.push_back({name, SlotId{static_cast<std::uint32_t>(d.slots.size())}});
        d.slots.push_back({name, type});
        d.slots.back().instance = InstanceId{instance + (name[0] == 'b' ? 1 : 0)};
    }
    d.slots[first].dims = d.slots[first + 1].dims = {{3, 0}};
    d.interfaces = {
        {"link",
         "link",
         {InstanceId{instance}, InstanceId{instance + 1}},
         {{"data", u2(8), {fixed[0], fixed[1]}}, {"items", items, {queue[0], queue[1]}}}}};
    EXPECT_EQ(errorsOf(d), "");
    for (const ArrayDim other : {ArrayDim{0, 3}, ArrayDim{4, 0}}) {
        d.slots[first + 1].dims = {other};
        EXPECT_NE(errorsOf(d).find("invalid member storage"), std::string::npos);
    }
    d.slots[first + 1].dims.clear();
    EXPECT_NE(errorsOf(d).find("invalid member storage"), std::string::npos);
}

class LaterFixedRow : public testing::TestWithParam<TypeEntryKind> {};

TEST_P(LaterFixedRow, IsWrittenOnlyWhenThereIsOne) {
    // Format 1 got the field of these kinds after that of a dynamic array: a
    // file without it keeps its text (SIR_SPEC.md, "P2 dynamic arrays of
    // fixed unpacked rows").
    TypeEntry row;
    row.kind = GetParam();
    row.name = "rows";
    if (row.kind == TypeEntryKind::Assoc) row.keyParts = {kUnprintedKey};
    row.value = u4(8);
    const auto printed = [&](const std::optional<FixedRow>& fixed) {
        row.fixedRow = fixed;
        Design d = playground();
        d.types.push_back(row);
        EXPECT_EQ(errorsOf(d), "");
        auto verified = verifyDesign(std::move(d));
        if (!verified.verified) return std::string();
        const auto text = print1(*verified.verified);
        return text ? *text : std::string();
    };
    const auto read = [](const std::string& text) -> std::optional<FixedRow> {
        const auto parsed = parse1(text);
        EXPECT_TRUE(parsed.verified);
        if (!parsed.verified) return std::nullopt;
        EXPECT_EQ(print1(*parsed.verified), text);
        return parsed.verified->design().types.back().fixedRow;
    };
    const std::string plain = printed(std::nullopt);
    const std::string rows = printed(FixedRow{1, 0, s4(4)});
    ASSERT_FALSE(plain.empty());
    ASSERT_FALSE(rows.empty());
    const auto mentions = [](const std::string& text, std::string_view word) {
        std::size_t n = 0;
        for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
            ++n;
        return n;
    };
    EXPECT_EQ(mentions(rows, "fixedRow="), mentions(plain, "fixedRow=") + 1);
    EXPECT_FALSE(read(plain));
    EXPECT_EQ(read(rows), (FixedRow{1, 0, s4(4)}));
    // The dimensions came later still.
    const FixedRow table{0, 1, s4(4), {{3, 2}, {1, 1}}};
    const std::string tables = printed(table);
    EXPECT_EQ(read(tables), table);
    EXPECT_EQ(mentions(rows, "dims="), mentions(plain, "dims="));
    EXPECT_EQ(mentions(tables, "dims="), mentions(plain, "dims=") + 1);
}

INSTANTIATE_TEST_SUITE_P(ContainerSir, LaterFixedRow,
                         testing::Values(TypeEntryKind::Queue, TypeEntryKind::Assoc),
                         [](const auto& kind) {
                             return kind.param == TypeEntryKind::Queue ? "Queue" : "Assoc";
                         });

TEST(ContainerSir, TextKeepsDescriptorsBoundsAndReceiverReferences) {
    const auto d = playground();
    ASSERT_EQ(errorsOf(d), "");
    const std::string text = toText(d);
    for (const std::string word :
         {"dynarray<!0>", "queue<!1>", "ref<!1>", "capacity=3", "container.new",
          "container.snapshot queue<!1>", "container.assign !0", "container.pack", "container.size",
          "container.read", "container.cell ref !1", "container.write !0", "container.clear !1",
          "queue.insert !1", "queue.push.front !1", "queue.push.back !1",
          "queue.pop.front s4<32> !1", "queue.pop.back s4<32> !1", "queue.erase !1"})
        EXPECT_NE(text.find(word), std::string::npos) << word;
    EXPECT_EQ(text, toText(d));
    EXPECT_EQ(domainOf(dynarrayType(TypeId{0})), Domain::Handle);
    EXPECT_EQ(domainOf(queueType(TypeId{1})), Domain::Handle);
    EXPECT_EQ(toString(refType()), "ref");
    EXPECT_EQ(constantText(d.constants[1]), "empty");
    EXPECT_EQ(constantText(d.constants[2]), "empty");
    EXPECT_EQ(constantText({{TypeKind::Chandle, 0}, {0}, {}}), "null");
    EXPECT_EQ(text.find('?'), std::string::npos);
}

TEST(ContainerSir, ContainerArgumentsTransportValuesOrTypedReferences) {
    for (const Direction dir : {Direction::Input, Direction::Ref, Direction::ConstRef}) {
        SCOPED_TRACE(static_cast<unsigned>(dir));
        auto d = playground();
        auto& sub = d.subroutines[0];
        sub.params[0].dir = dir;
        if (dir == Direction::Input) {
            const Type q = queueType(TypeId{1});
            sub.frame[0].type = q;
            sub.frame[0].target = voidType();
            sub.numTemps = 1;
            sub.blocks[0].instrs = {make(Op::Fload, q, TempId{0}, {Operand::frame(FrameVarId{0})}),
                                    none(Op::Ret, {Operand::temp(TempId{0})})};
            instruction(d, Op::Call).operands[1] =
                Operand::temp(instruction(d, Op::ContainerCopy).result);
        }
        ASSERT_EQ(errorsOf(d), "");
    }
}

TEST(ContainerSir, EquivalentQueueBoundsPassThroughReferenceArguments) {
    for (const bool nested : {false, true}) {
        auto d = playground();
        TypeEntry view = d.types[1];
        view.name = "formal_view";
        view.maxElements = 9;
        d.types.push_back(view);
        Type formal = queueType(TypeId{3});
        Type actual = queueType(TypeId{1});
        if (nested) {
            TypeEntry outer = d.types[2];
            outer.name = "formal_outer";
            outer.value = formal;
            outer.maxElements = 7;
            d.types.push_back(outer);
            formal = queueType(TypeId{4});
            actual = queueType(TypeId{2});
        }
        auto& sub = d.subroutines[0];
        sub.params[0].type = formal;
        sub.returnType = formal;
        sub.frame[0].type = refType(formal.detail);
        sub.frame[0].target = formal;
        sub.blocks[0].instrs[0].type = refType(formal.detail);
        sub.blocks[0].instrs[1].type = formal;
        auto& call = instruction(d, Op::Call);
        call.type = formal;
        for (const auto& i : d.processes[0].blocks[0].instrs)
            if (i.op == Op::RefMake && i.type == refType(actual.detail)) {
                call.operands[1] = Operand::temp(i.result);
                break;
            }
        ASSERT_EQ(errorsOf(d), "");
    }
}

TEST(ContainerSir, AssociativeEquivalenceIgnoresTheCapacityOfElementsButNotTheKey) {
    auto d = playground();
    const auto add = [&](TypeEntry row) {
        d.types.push_back(std::move(row));
        return TypeId{static_cast<std::uint32_t>(d.types.size() - 1)};
    };
    const auto queue = [&](std::uint64_t capacity) {
        TypeEntry row;
        row.kind = TypeEntryKind::Queue;
        row.name = "queue";
        row.value = s2(32);
        row.maxElements = capacity;
        return queueType(add(std::move(row)));
    };
    const auto map = [&](Type key, Type value) {
        TypeEntry row;
        row.kind = TypeEntryKind::Assoc;
        row.name = "map";
        row.keyParts = {key};
        row.value = value;
        return assocType(add(std::move(row)));
    };
    const Type two = queue(2), any = queue(0);
    const Type a = map(s2(32), two), b = map(s2(32), any);
    EXPECT_TRUE(equivalentValueTypes(d, a, b));
    EXPECT_TRUE(equivalentValueTypes(d, refType(a.detail), refType(b.detail)));
    EXPECT_FALSE(equivalentValueTypes(d, a, map(u2(32), two)));
    EXPECT_FALSE(equivalentValueTypes(d, a, map(s2(16), two)));
    EXPECT_FALSE(equivalentValueTypes(d, a, map(s2(32), s2(32))));
    EXPECT_FALSE(equivalentValueTypes(d, a, two));
}

TEST(ContainerSir, NestedQueueEquivalenceIgnoresCapacityAndStaysIterative) {
    auto d = playground();
    Type a = queueType(TypeId{1}), b = a;
    constexpr unsigned depth = 2500;
    for (unsigned n = 0; n < depth; ++n) {
        TypeEntry left;
        left.kind = TypeEntryKind::Queue;
        left.name = "left";
        left.value = a;
        left.maxElements = 2;
        const TypeId l{static_cast<std::uint32_t>(d.types.size())};
        d.types.push_back(std::move(left));
        TypeEntry right;
        right.kind = TypeEntryKind::Queue;
        right.name = "right";
        right.value = b;
        right.maxElements = 7;
        const TypeId r{static_cast<std::uint32_t>(d.types.size())};
        d.types.push_back(std::move(right));
        a = queueType(l);
        b = queueType(r);
    }
    ASSERT_EQ(errorsOf(d), "");
    EXPECT_TRUE(equivalentValueTypes(d, a, b));
    EXPECT_TRUE(equivalentValueTypes(d, refType(a.detail), refType(b.detail)));
    EXPECT_FALSE(equivalentValueTypes(d, a, dynarrayType(TypeId{0})));
    EXPECT_FALSE(equivalentValueTypes(d, a, queueType(TypeId{100000})));
    EXPECT_FALSE(equivalentValueTypes(d, u4(32), s4(32)));
    EXPECT_FALSE(equivalentValueTypes(d, u4(32), u2(32)));
    d.types[a.detail.index()].value = a;
    d.types[b.detail.index()].value = b;
    EXPECT_FALSE(equivalentValueTypes(d, a, b));
    EXPECT_NE(errorsOf(d).find("nested container descriptor must precede its parent"),
              std::string::npos);
}

TEST(ContainerSir, FixedContainerArrayRefArgumentsKeepTheirShape) {
    auto d = playground();
    const Type q = queueType(TypeId{1});
    FrameVar array;
    array.name = "queues";
    array.type = q;
    array.dims = {{0, 2}};
    d.processes[0].frame.push_back(array);
    auto& sub = d.subroutines[0];
    sub.frame[0].type = refType();
    sub.frame[0].dims = array.dims;
    sub.returnType = voidType();
    sub.numTemps = 0;
    sub.blocks[0].instrs = {none(Op::Ret)};
    const TempId r{d.processes[0].numTemps++};
    auto& ins = d.processes[0].blocks[0].instrs;
    const auto pos =
        std::find_if(ins.begin(), ins.end(), [](const Instr& i) { return i.op == Op::Call; });
    ins.insert(pos, make(Op::RefMake, refType(), r, {Operand::frame(FrameVarId{3})}));
    auto& call = instruction(d, Op::Call);
    call.type = voidType();
    call.result = kNone;
    call.operands[1] = Operand::temp(r);
    ASSERT_EQ(errorsOf(d), "");
}

TEST(ContainerSir, NestedValueCopiesAndAssignmentsAcceptEquivalentElementBounds) {
    auto d = playground();
    TypeEntry inner = d.types[1];
    inner.name = "wide_inner";
    inner.maxElements = 7;
    d.types.push_back(inner);
    TypeEntry outer = d.types[2];
    outer.name = "wide_outer";
    outer.value = queueType(TypeId{3});
    outer.maxElements = 5;
    d.types.push_back(outer);
    const Type target = queueType(TypeId{4});
    d.slots.push_back({"top.destination", target});
    d.processes[0].writes.push_back({SlotId{3}});
    auto& p = d.processes[0];
    const Operand source = Operand::temp(instruction(d, Op::ContainerCopy).result);
    auto& ins = p.blocks[0].instrs;
    const Instr last = ins.back();
    ins.pop_back();
    const auto emit = [&](Op op, Type type, std::vector<Operand> args) {
        const TempId id{p.numTemps++};
        ins.push_back(make(op, type, id, std::move(args)));
        return Operand::temp(id);
    };
    const Operand original = emit(Op::ContainerPack, queueType(TypeId{2}), {source});
    emit(Op::ContainerCopy, target, {original});
    emit(Op::ContainerPack, target, {source});
    const Operand binding = emit(Op::RefMake, refType(target.detail), {Operand::slot(SlotId{3})});
    ins.push_back(none(Op::ContainerAssign, {Operand::typeRow(target.detail), binding, original}));
    ins.push_back(none(Op::QueuePushBack, {Operand::typeRow(target.detail), binding, source}));
    ins.push_back(none(Op::ContainerWrite, {Operand::typeRow(target.detail), binding,
                                            Operand::constant(ConstId{0}), source}));
    ins.push_back(last);
    ASSERT_EQ(errorsOf(d), "");
}

TEST(ContainerSir, FixedArraysOfContainersRequireAnElementReceiver) {
    for (const bool frame : {false, true}) {
        SCOPED_TRACE(frame);
        auto d = playground();
        const std::uint32_t home = frame ? 1U : 0U;
        if (frame)
            d.processes[0].frame[home].dims = {{3, 1}};
        else
            d.slots[home].dims = {{3, 1}};
        Instr* receiver = nullptr;
        for (auto& i : d.processes[0].blocks[0].instrs) {
            const bool place =
                !i.operands.empty() && i.operands[0].id == home &&
                i.operands[0].kind == (frame ? Operand::Kind::Frame : Operand::Kind::Slot);
            if (!place) continue;
            if (i.op == Op::RefMake) {
                i.operands.push_back(Operand::constant(ConstId{0}));
                receiver = &i;
            } else if (frame && (i.op == Op::Fstore || i.op == Op::Fload)) {
                i.op = i.op == Op::Fstore ? Op::StoreElem : Op::LoadElem;
                i.operands.insert(i.operands.begin() + 1, Operand::constant(ConstId{0}));
            } else if (!frame && i.op == Op::Store)
                i.operands[0].numElems = 1;
        }
        if (!frame) d.processes[0].blocks[1].instrs[0].operands[0].numElems = 1;
        ASSERT_NE(receiver, nullptr);
        ASSERT_EQ(errorsOf(d), "");
        receiver->operands.pop_back();
        EXPECT_NE(errorsOf(d).find("ref result does not describe its target"), std::string::npos);
    }
}

// ref.make of a constant variable (SIR_SPEC.md 8): the mark is a last operand
// of its own, and only a whole container has one.
TEST(ContainerSir, OnlyAReferenceToAContainerIsMarkedConst) {
    const auto marked = [](std::size_t at, std::string text) {
        auto d = playground();
        std::vector<Instr*> made;
        for (auto& i : d.processes[0].blocks[0].instrs)
            if (i.op == Op::RefMake) made.push_back(&i);
        made.at(at)->operands.push_back(Operand::str(std::move(text)));
        return errorsOf(d);
    };
    EXPECT_EQ(marked(0, "const"), "");  // Of a slot.
    EXPECT_EQ(marked(1, "const"), "");  // Of a frame variable.
    const std::string why = "a ref is marked foreign, or const when it is one to a container";
    EXPECT_NE(marked(0, "constant").find(why), std::string::npos);
    EXPECT_NE(marked(1, "").find(why), std::string::npos);

    auto d = playground();
    auto& p = d.processes[0];
    auto& ins = p.blocks[0].instrs;
    p.frame.push_back({"n", s4(32)});
    const auto of = Operand::frame(FrameVarId{static_cast<std::uint32_t>(p.frame.size() - 1)});
    const Instr last = ins.back();
    ins.back() = make(Op::RefMake, refType(), TempId{p.numTemps++}, {of});
    ins.push_back(last);
    ASSERT_EQ(errorsOf(d), "");
    ins[ins.size() - 2].operands.push_back(Operand::str("const"));
    EXPECT_NE(errorsOf(d).find(why), std::string::npos);
}

enum class Broken : std::uint8_t {
    MissingDescriptor,
    WrongKind,
    ContainerWidth,
    ScalarDetail,
    NonContainerRef,
    FrameTarget,
    ConstantDescriptor,
    ConstantNonempty,
    ConstantB,
    ConstantBytes,
    RefResult,
    LoadThroughRef,
    StoreThroughRef,
    CallReceiver,
    NewSize,
    NewInitializer,
    NewResult,
    CopyElement,
    PackElement,
    SizeResult,
    ReadResult,
    ReadIndex,
    ReceiverTypeRow,
    ReceiverRef,
    ReceiverRawValue,
    ReceiverIndex,
    WriteElement,
    QueueOnArray,
    PopResult,
    CellResult,
    NestedCellResult,
    ExtraArgument,
    MissingArgument,
    SelfCycle,
    ForwardCycle,
    NonQueueBound,
    UnsupportedElement,
    BadElementWidth,
    UnrelatedFields,
    NetContainer,
    ReturnDescriptor,
    BlockDescriptor,
    ParameterDescriptor,
    FormalRefDescriptor,
    UntypedContainerFrameRef,
    SnapshotType,
    AssignmentSource,
    SnapshotBoundType,
    AssignmentElementType
};

void breakDesign(Design& d, Broken c) {
    switch (c) {
        case Broken::MissingDescriptor: d.slots[0].type.detail = kNone; break;
        case Broken::WrongKind: d.slots[0].type.detail = TypeId{1}; break;
        case Broken::ContainerWidth: d.slots[0].type.width = 1; break;
        case Broken::ScalarDetail: d.constants[0].type.detail = TypeId{0}; break;
        case Broken::NonContainerRef: {
            TypeEntry row;
            row.kind = TypeEntryKind::Array;
            row.name = "fixed";
            row.dims = {{0, 1}};
            d.types.push_back(std::move(row));
            d.processes[0].frame[2].type.detail = TypeId{3};
            break;
        }
        case Broken::FrameTarget: d.processes[0].frame[2].target = dynarrayType(TypeId{0}); break;
        case Broken::ConstantDescriptor: d.constants[1].type.detail = TypeId{100}; break;
        case Broken::ConstantNonempty: d.constants[1].aWords[0] = 1; break;
        case Broken::ConstantB: d.constants[1].bWords = {0}; break;
        case Broken::ConstantBytes: d.constants[1].bytes = "not a container"; break;
        case Broken::RefResult: instruction(d, Op::RefMake).type = refType(); break;
        case Broken::LoadThroughRef:
            instruction(d, Op::LoadRef).operands[0] =
                Operand::temp(instruction(d, Op::RefMake).result);
            break;
        case Broken::StoreThroughRef:
            instruction(d, Op::StoreRef).operands[0] =
                Operand::temp(instruction(d, Op::RefMake).result);
            break;
        case Broken::CallReceiver:
            instruction(d, Op::Call).operands[1] =
                Operand::temp(instruction(d, Op::RefMake).result);
            break;
        case Broken::NewSize:
            instruction(d, Op::ContainerNew).operands[0] = Operand::constant(ConstId{3});
            break;
        case Broken::NewInitializer:
            instruction(d, Op::ContainerNew).operands[1] = Operand::constant(ConstId{3});
            break;
        case Broken::NewResult: instruction(d, Op::ContainerNew).type = queueType(TypeId{1}); break;
        case Broken::CopyElement: d.types[1].value = u4(8); break;
        case Broken::PackElement:
            instruction(d, Op::ContainerPack).operands[0] = Operand::constant(ConstId{0});
            break;
        case Broken::SizeResult: instruction(d, Op::ContainerSize).type = s4(32); break;
        case Broken::ReadResult: instruction(d, Op::ContainerRead).type = u2(1); break;
        case Broken::ReadIndex:
            instruction(d, Op::ContainerRead).operands[1] = Operand::constant(ConstId{1});
            break;
        case Broken::ReceiverTypeRow:
            instruction(d, Op::QueuePushFront).operands[0] = Operand::constant(ConstId{0});
            break;
        case Broken::ReceiverRef:
            instruction(d, Op::QueuePushFront).operands[1] =
                Operand::temp(instruction(d, Op::RefMake).result);
            break;
        case Broken::ReceiverRawValue:
            instruction(d, Op::QueuePushFront).operands[1] =
                Operand::temp(instruction(d, Op::ContainerCopy).result);
            break;
        case Broken::ReceiverIndex:
            instruction(d, Op::QueueInsert).operands[2] = Operand::constant(ConstId{1});
            break;
        case Broken::WriteElement:
            instruction(d, Op::QueuePushFront).operands[2] = Operand::constant(ConstId{0});
            break;
        case Broken::QueueOnArray: instruction(d, Op::ContainerWrite).op = Op::QueueInsert; break;
        case Broken::PopResult: instruction(d, Op::QueuePopFront).type = u2(8); break;
        case Broken::CellResult: instruction(d, Op::ContainerCell).type = refType(TypeId{1}); break;
        case Broken::NestedCellResult: {
            auto& ins = d.processes[0].blocks[0].instrs;
            for (auto& i : ins)
                if (i.op == Op::ContainerCell && i.operands[0].id == 2) {
                    i.type = refType();
                    break;
                }
            break;
        }
        case Broken::ExtraArgument:
            instruction(d, Op::QueuePopFront).operands.push_back(Operand::constant(ConstId{0}));
            break;
        case Broken::MissingArgument: instruction(d, Op::QueuePushFront).operands.pop_back(); break;
        case Broken::SelfCycle: d.types[2].value = queueType(TypeId{2}); break;
        case Broken::ForwardCycle: d.types[0].value = queueType(TypeId{2}); break;
        case Broken::NonQueueBound: d.types[0].maxElements = 4; break;
        case Broken::UnsupportedElement: d.types[0].value = {TypeKind::Event, 0}; break;
        case Broken::BadElementWidth: d.types[0].value = u4(0); break;
        case Broken::UnrelatedFields: d.types[0].dims = {{0, 1}}; break;
        case Broken::NetContainer: d.slots[0].kind = SlotKind::Wire; break;
        case Broken::ReturnDescriptor: d.subroutines[0].returnType.detail = TypeId{100}; break;
        case Broken::BlockDescriptor: d.processes[0].blocks[1].params[0].type.detail = kNone; break;
        case Broken::ParameterDescriptor:
            d.subroutines[0].params[0].type.detail = TypeId{100};
            break;
        case Broken::FormalRefDescriptor:
            d.subroutines[0].params[0].type = dynarrayType(TypeId{0});
            break;
        case Broken::UntypedContainerFrameRef: d.processes[0].frame[2].type = refType(); break;
        case Broken::SnapshotType:
            instruction(d, Op::ContainerSnapshot).type = dynarrayType(TypeId{0});
            break;
        case Broken::AssignmentSource:
            instruction(d, Op::ContainerAssign).operands[2] = Operand::constant(ConstId{3});
            break;
        case Broken::SnapshotBoundType: {
            auto row = d.types[1];
            row.maxElements = 7;
            d.types.push_back(row);
            instruction(d, Op::ContainerSnapshot).type = queueType(TypeId{3});
            break;
        }
        case Broken::AssignmentElementType: {
            TypeEntry row;
            row.kind = TypeEntryKind::DynArray;
            row.name = "bytes";
            row.value = u4(8);
            d.types.push_back(row);
            const auto id = ConstId{static_cast<std::uint32_t>(d.constants.size())};
            d.constants.push_back({dynarrayType(TypeId{3}), {0}, {}});
            instruction(d, Op::ContainerAssign).operands[2] = Operand::constant(id);
            break;
        }
    }
}

std::string reason(Broken c) {
    switch (c) {
        case Broken::MissingDescriptor:
        case Broken::WrongKind:
        case Broken::ContainerWidth:
        case Broken::ConstantDescriptor:
        case Broken::ReturnDescriptor:
        case Broken::BlockDescriptor:
        case Broken::ParameterDescriptor: return "container type needs its matching descriptor";
        case Broken::ScalarDetail:
        case Broken::NonContainerRef:
            return "only container values and refs may name a container descriptor";
        case Broken::FrameTarget:
        case Broken::UntypedContainerFrameRef:
            return "container ref target differs from its descriptor";
        case Broken::FormalRefDescriptor: return "frame variable is invalid";
        case Broken::SnapshotType:
        case Broken::SnapshotBoundType: return "snapshot must preserve its source value type";
        case Broken::AssignmentSource:
        case Broken::AssignmentElementType:
            return "assignment source must have an equivalent element type";
        case Broken::ConstantNonempty:
        case Broken::ConstantB:
        case Broken::ConstantBytes: return "a container constant must be empty";
        case Broken::RefResult: return "ref result does not describe its target";
        case Broken::LoadThroughRef:
        case Broken::StoreThroughRef:
            return "container ref access must use its target type without a leaf";
        case Broken::CallReceiver: return "argument 'receiver' must be a ref";
        case Broken::NewSize:
        case Broken::NewResult:
            return "construction needs a dynamic array and a signed four-state 64-bit size";
        case Broken::NewInitializer:
        case Broken::CopyElement: return "source must be a container with the same element type";
        case Broken::PackElement: return "packed value must have the container element type";
        case Broken::SizeResult:
        case Broken::ReadResult: return "incorrect container result type";
        case Broken::ReadIndex:
        case Broken::ReceiverIndex: return "element index must be integral";
        case Broken::ReceiverTypeRow: return "needs a container type row";
        case Broken::ReceiverRef:
        case Broken::ReceiverRawValue:
            return "receiver must be a captured ref to this container type";
        case Broken::WriteElement: return "written value must have the container element type";
        case Broken::QueueOnArray: return "method needs a queue receiver";
        case Broken::PopResult: return "pop result must have the container element type";
        case Broken::CellResult:
        case Broken::NestedCellResult: return "cell ref result must describe the element target";
        case Broken::ExtraArgument:
        case Broken::MissingArgument: return "expects ";
        case Broken::SelfCycle:
        case Broken::ForwardCycle: return "nested container descriptor must precede its parent";
        case Broken::NonQueueBound: return "only a queue descriptor has a capacity";
        case Broken::UnsupportedElement:
        case Broken::BadElementWidth: return "container element must be an implemented value type";
        case Broken::UnrelatedFields: return "container descriptor has unrelated aggregate data";
        case Broken::NetContainer: return "a container slot must be a variable";
    }
    return "unhandled negative case";
}

TEST(ContainerSir, RejectsMalformedDescriptorsOperandsAndTypedReferences) {
    for (unsigned v = 0; v <= static_cast<unsigned>(Broken::AssignmentElementType); ++v) {
        SCOPED_TRACE(v);
        auto d = playground();
        ASSERT_EQ(errorsOf(d), "");
        breakDesign(d, static_cast<Broken>(v));
        EXPECT_NE(errorsOf(d).find(reason(static_cast<Broken>(v))), std::string::npos)
            << errorsOf(d);
    }
}

TEST(ContainerSir, MutationClassificationNamesOnlyActualHeapChanges) {
    for (const Op op : {Op::ContainerAssign, Op::ContainerWrite, Op::ContainerClear,
                        Op::QueueInsert, Op::QueuePushFront, Op::QueuePushBack, Op::QueuePopFront,
                        Op::QueuePopBack, Op::QueueErase}) {
        EXPECT_TRUE(isContainerOp(op));
        EXPECT_TRUE(isContainerMutation(op));
        EXPECT_FALSE(isTerminator(op));
        EXPECT_FALSE(isWait(none(op)));
    }
    for (const Op op :
         {Op::ContainerNew, Op::ContainerCopy, Op::ContainerSnapshot, Op::ContainerPack,
          Op::ContainerSize, Op::ContainerRead, Op::ContainerCell}) {
        EXPECT_TRUE(isContainerOp(op));
        EXPECT_FALSE(isContainerMutation(op));
        EXPECT_FALSE(isTerminator(op));
        EXPECT_FALSE(isWait(none(op)));
    }
    for (const Op op : {Op::Store, Op::StoreRef, Op::Builtin, Op::Br, Op::WaitDelay}) {
        EXPECT_FALSE(isContainerOp(op));
        EXPECT_FALSE(isContainerMutation(op));
    }
}

TEST(ContainerSir, SwapRequiresCapturedTypedReceiverAndTwoIntegralIndices) {
    auto design = playground();
    auto& process = design.processes[0];
    auto& instructions = process.blocks[0].instrs;
    const Type queue = queueType(TypeId{1});
    const TempId ref{process.numTemps++};
    instructions.insert(instructions.begin(), make(Op::RefMake, refType(queue.detail), ref,
                                                   {Operand::frame(FrameVarId{1})}));
    const auto position = instructions.begin() + 1;
    instructions.insert(position,
                        none(Op::ContainerSwapValues,
                             {Operand::typeRow(queue.detail), Operand::temp(ref),
                              Operand::constant(ConstId{0}), Operand::constant(ConstId{0})}));
    ASSERT_EQ(errorsOf(design), "");
    EXPECT_TRUE(isContainerMutation(Op::ContainerSwapValues));
    EXPECT_TRUE(isContainerOp(Op::ContainerSwapValues));
    EXPECT_FALSE(isTerminator(Op::ContainerSwapValues));
    EXPECT_FALSE(isWait(none(Op::ContainerSwapValues)));
    EXPECT_NE(toText(design).find("container.swap.values"), std::string::npos);
    for (unsigned broken = 0; broken < 6; ++broken) {
        auto d = design;
        auto& swap = instruction(d, Op::ContainerSwapValues);
        switch (broken) {
            case 0: swap.operands.pop_back(); break;
            case 1: swap.operands.push_back(Operand::constant(ConstId{0})); break;
            case 2: swap.operands[2] = Operand::constant(ConstId{1}); break;
            case 3: swap.operands[3] = Operand::constant(ConstId{2}); break;
            case 4: swap.operands[0] = Operand::typeRow(TypeId{0}); break;
            case 5:
                swap.type = s4(32);
                swap.result = TempId{d.processes[0].numTemps++};
                break;
            default: ADD_FAILURE() << broken; break;
        }
        EXPECT_FALSE(errorsOf(d).empty()) << broken;
    }
}

// Element defaults of container rows (SIR_SPEC 4.2, 4.3; 7.2.2, Table 7-1).
ConstId addConstant(Design& d, Type type, std::uint64_t a, std::uint64_t b = 0) {
    Constant c;
    c.type = type;
    c.aWords = {a};
    if (isFourState(type)) c.bWords = {b};
    d.constants.push_back(std::move(c));
    return ConstId{static_cast<std::uint32_t>(d.constants.size() - 1)};
}

TypeEntry containerRow(TypeEntryKind kind, std::string name, Type element, ConstId preset) {
    TypeEntry row;
    row.kind = kind;
    row.name = std::move(name);
    row.value = element;
    row.elementDefault = preset;
    return row;
}

const Type kRealType{TypeKind::Real, 0};
const Type kShortRealType{TypeKind::ShortReal, 0};

// !0..!5 hold a default, each of another element type or kind; !6 nests !1 and holds none.
Design elementDefaults() {
    Design d;
    const ConstId five = addConstant(d, u2(8), 5);
    // 4'b1x0z: a = 1100, b = 0101.
    const ConstId mixed = addConstant(d, u4(4), 0b1100, 0b0101);
    const ConstId zero = addConstant(d, u4(4), 0);
    const ConstId half = addConstant(d, kRealType, std::bit_cast<std::uint64_t>(1.5));
    const ConstId quarter = addConstant(d, kShortRealType, std::bit_cast<std::uint32_t>(0.25F));
    PatternLayout key;
    key.kind = PatternLayout::Kind::Integral;
    key.value = s2(32);
    d.patterns = {key};
    TypeEntry map = containerRow(TypeEntryKind::Assoc, "map", u2(8), five);
    map.keyLayout = PatternId{0};
    map.keyParts = {key.value};
    d.types = {containerRow(TypeEntryKind::DynArray, "bits", u2(8), five),
               containerRow(TypeEntryKind::Queue, "logic", u4(4), mixed),
               containerRow(TypeEntryKind::Queue, "zero", u4(4), zero),
               containerRow(TypeEntryKind::DynArray, "real", kRealType, half),
               containerRow(TypeEntryKind::Queue, "short", kShortRealType, quarter),
               map,
               containerRow(TypeEntryKind::Queue, "outer", queueType(TypeId{1}), kNone)};
    return d;
}

TEST(ContainerSir, ExplicitMissingKeyDefaultsBelongToAssociativeRows) {
    Design d = elementDefaults();
    auto row = d.types[5];
    row.userDefault = true;
    d.types.push_back(row);
    ASSERT_EQ(errorsOf(d), "");
    EXPECT_NE(toText(d).find(" user-default default=8'h05"), std::string::npos);
    EXPECT_FALSE(equivalentValueTypes(d, assocType(TypeId{5}), assocType(TypeId{7})));
    d.types[1].userDefault = true;
    EXPECT_NE(errorsOf(d).find("only an associative descriptor has a user default"),
              std::string::npos);
}

TEST(ContainerSir, AssocDefaultTakesAnElementOrNothing) {
    const auto errors = [](std::vector<Operand> more, TypeId row = TypeId{5}) {
        Design d = elementDefaults();
        d.sources = {"map.sv"};
        d.instances = {{"top", "top", kNone}};
        Process p;
        p.kind = ProcessKind::Initial;
        p.blocks.resize(1);
        p.loc = {0, 1, 1};
        p.frame.push_back({"map", assocType(TypeId{5}), {}});
        p.numTemps = 1;
        std::vector<Operand> operands{Operand::typeRow(row), Operand::temp(TempId{0})};
        operands.insert(operands.end(), more.begin(), more.end());
        p.blocks[0].instrs = {
            make(Op::RefMake, refType(TypeId{5}), TempId{0}, {Operand::frame(FrameVarId{0})}),
            none(Op::AssocDefault, std::move(operands)), none(Op::Ret)};
        d.processes.push_back(std::move(p));
        return errorsOf(d);
    };
    // !5 is an associative row of u2<8> whose element default is constant 0.
    EXPECT_EQ(errors({}), "");
    EXPECT_EQ(errors({Operand::constant(ConstId{0})}), "");
    EXPECT_NE(errors({Operand::constant(ConstId{1})}).find("invalid associative element"),
              std::string::npos);
    EXPECT_NE(errors({Operand::constant(ConstId{0}), Operand::constant(ConstId{0})}), "");
    EXPECT_NE(errors({}, TypeId{2}), "");
    EXPECT_TRUE(isContainerOp(Op::AssocDefault));
    EXPECT_TRUE(isContainerMutation(Op::AssocDefault));
}

TEST(ContainerSir, ElementDefaultsVerifyOnlyOnInnermostRowsOfTheirElementType) {
    const Design good = elementDefaults();
    ASSERT_EQ(errorsOf(good), "");
    const std::string text = toText(good);
    for (const std::string row : {"type !0 dynarray \"bits\" : i2<8> default=8'h05\n",
                                  "type !1 queue \"logic\" : i4<4> capacity=0 default=4'b1x0z\n",
                                  "type !2 queue \"zero\" : i4<4> capacity=0 default=4'h0\n",
                                  "type !3 dynarray \"real\" : real default=1.5\n",
                                  "type !4 queue \"short\" : shortreal capacity=0 default=0.25\n",
                                  "type !5 assoc \"map\" : i2<8> default=8'h05\n",
                                  "type !6 queue \"outer\" : queue<!1> capacity=0\n"})
        EXPECT_NE(text.find(row), std::string::npos) << row << text;
    EXPECT_EQ(playground().types.size(), 3U);
    EXPECT_EQ(toText(playground()).find(" default="), std::string::npos);

    const auto rejects = [&](auto change, const std::string& message) {
        Design d = good;
        change(d);
        const std::string errors = errorsOf(d);
        EXPECT_NE(errors.find(message), std::string::npos) << message << "\n" << errors;
    };
    const std::string wrongType = "element default does not have the element type";
    rejects([](Design& d) { d.types[0].elementDefault = addConstant(d, s2(8), 5); }, wrongType);
    rejects([](Design& d) { d.types[0].elementDefault = addConstant(d, u2(16), 5); }, wrongType);
    rejects([](Design& d) { d.types[0].elementDefault = addConstant(d, u4(8), 5); }, wrongType);
    rejects([](Design& d) { d.types[3].elementDefault = ConstId{4}; }, wrongType);
    rejects([](Design& d) { d.types[0].elementDefault = ConstId{99}; },
            "element default out of range");
    rejects([](Design& d) { d.types[6].elementDefault = ConstId{1}; },
            "a container of containers has no element default");
    const std::string typeDefault = "element default equals the default of its type";
    rejects([](Design& d) { d.types[0].elementDefault = addConstant(d, u2(8), 0); }, typeDefault);
    rejects([](Design& d) { d.types[3].elementDefault = addConstant(d, kRealType, 0); },
            typeDefault);
    rejects([](Design& d) { d.types[5].elementDefault = addConstant(d, u2(8), 0); }, typeDefault);
    // A nonempty string changes the member default (7.2.2, Table 7-1).
    // The empty string still uses the implicit default (SIR_SPEC 4.3).
    const auto withText = [](Design& d, const std::string& bytes) {
        Constant word;
        word.type = Type{TypeKind::String, 0};
        word.bytes = bytes;
        d.constants.push_back(word);
        d.types.push_back(
            containerRow(TypeEntryKind::Queue, "text", word.type,
                         ConstId{static_cast<std::uint32_t>(d.constants.size() - 1)}));
    };
    Design textRow = good;
    withText(textRow, "x");
    EXPECT_EQ(errorsOf(textRow), "");
    rejects([&](Design& d) { withText(d, ""); }, typeDefault);
    for (const TypeEntryKind kind :
         {TypeEntryKind::Enum, TypeEntryKind::PackedStruct, TypeEntryKind::UnpackedStruct,
          TypeEntryKind::Array, TypeEntryKind::Udp}) {
        SCOPED_TRACE(kindName(kind));
        rejects(
            [&](Design& d) {
                TypeEntry row;
                row.kind = kind;
                row.elementDefault = ConstId{0};
                d.types.push_back(row);
            },
            "only a container descriptor has an element default");
    }
}

TEST(ContainerSir, ElementDefaultsTakePartInRowEquivalenceByValue) {
    Design d = elementDefaults();
    const auto row = [&](TypeEntry entry) {
        d.types.push_back(std::move(entry));
        return TypeId{static_cast<std::uint32_t>(d.types.size() - 1)};
    };
    // The same value in another constant, another value, and none.
    const TypeId same =
        row(containerRow(TypeEntryKind::DynArray, "same", u2(8), addConstant(d, u2(8), 5)));
    const TypeId other =
        row(containerRow(TypeEntryKind::DynArray, "other", u2(8), addConstant(d, u2(8), 6)));
    const TypeId plain = row(containerRow(TypeEntryKind::DynArray, "plain", u2(8), kNone));
    // Queues: the capacity still does not count, the default does, at every level.
    TypeEntry bounded =
        containerRow(TypeEntryKind::Queue, "bounded", u4(4), addConstant(d, u4(4), 0b1100, 0b0101));
    bounded.maxElements = 5;
    const TypeId boundedId = row(bounded);
    const TypeId changed = row(containerRow(TypeEntryKind::Queue, "changed", u4(4),
                                            addConstant(d, u4(4), 0b1100, 0b0100)));
    const TypeId outerSame =
        row(containerRow(TypeEntryKind::Queue, "outer_same", queueType(boundedId), kNone));
    const TypeId outerChanged =
        row(containerRow(TypeEntryKind::Queue, "outer_changed", queueType(changed), kNone));
    ASSERT_EQ(errorsOf(d), "");

    const Type bits = dynarrayType(TypeId{0});
    EXPECT_TRUE(equivalentValueTypes(d, bits, dynarrayType(same)));
    EXPECT_FALSE(equivalentValueTypes(d, bits, dynarrayType(other)));
    EXPECT_FALSE(equivalentValueTypes(d, bits, dynarrayType(plain)));
    EXPECT_FALSE(equivalentValueTypes(d, dynarrayType(plain), bits));
    EXPECT_TRUE(equivalentValueTypes(d, refType(TypeId{0}), refType(same)));
    EXPECT_FALSE(equivalentValueTypes(d, refType(TypeId{0}), refType(other)));
    const Type logic = queueType(TypeId{1});
    EXPECT_TRUE(equivalentValueTypes(d, logic, queueType(boundedId)));
    EXPECT_FALSE(equivalentValueTypes(d, logic, queueType(changed)));
    EXPECT_FALSE(equivalentValueTypes(d, logic, queueType(TypeId{2})));
    const Type outer = queueType(TypeId{6});
    EXPECT_TRUE(equivalentValueTypes(d, outer, queueType(outerSame)));
    EXPECT_FALSE(equivalentValueTypes(d, outer, queueType(outerChanged)));
    EXPECT_TRUE(equivalentValueTypes(d, refType(TypeId{6}), refType(outerSame)));
    EXPECT_FALSE(equivalentValueTypes(d, refType(TypeId{6}), refType(outerChanged)));

    EXPECT_TRUE(sameConstant(d, kNone, kNone));
    EXPECT_TRUE(sameConstant(d, d.types[0].elementDefault, d.types[same.index()].elementDefault));
    EXPECT_FALSE(sameConstant(d, d.types[0].elementDefault, kNone));
    EXPECT_FALSE(sameConstant(d, d.types[0].elementDefault, d.types[other.index()].elementDefault));
    EXPECT_FALSE(sameConstant(d, d.types[0].elementDefault, addConstant(d, s2(8), 5)));
    EXPECT_FALSE(sameConstant(d, d.types[0].elementDefault, ConstId{99999}));
}

TEST(ContainerSir, CopiesAndAssignmentsNeedEqualElementDefaults) {
    auto d = playground();
    ASSERT_EQ(errorsOf(d), "");
    // container.copy and container.assign between the dynamic array !0 and the queue !1.
    d.types[0].elementDefault = addConstant(d, s4(32), 7);
    std::string errors = errorsOf(d);
    EXPECT_NE(errors.find("source must be a container with the same element type"),
              std::string::npos)
        << errors;
    EXPECT_NE(errors.find("assignment source must have an equivalent element type"),
              std::string::npos)
        << errors;
    d.types[1].elementDefault = addConstant(d, s4(32), 7);
    EXPECT_EQ(errorsOf(d), "");
    d.types[1].elementDefault = addConstant(d, s4(32), 7, 1);
    errors = errorsOf(d);
    EXPECT_NE(errors.find("source must be a container with the same element type"),
              std::string::npos)
        << errors;
}

// The format-1 text of a design that verifies, or "" after a failure.
std::string format1(const Design& d) {
    const auto outcome = verifyDesign(d);
    if (!outcome.verified) {
        ADD_FAILURE() << errorsOf(d);
        return {};
    }
    return print1(*outcome.verified).value_or("");
}

// What the format-1 reader gives: the type table and the text written again,
// or the first error.
struct Format1Read {
    std::vector<TypeEntry> types;
    std::string text;
    std::string error;
};
Format1Read readFormat1(std::string_view text) {
    const auto outcome = parse1(text);
    if (!outcome.verified)
        return {{}, {}, outcome.errors.empty() ? "no error" : outcome.errors[0].message};
    return {outcome.verified->design().types, print1(*outcome.verified).value_or(""), {}};
}

std::size_t occurrences(const std::string& text, std::string_view word) {
    std::size_t count = 0;
    for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
        ++count;
    return count;
}

TEST(ContainerSir, Format1KeepsElementDefaultsAndOmitsThemWhenAbsent) {
    Design d = elementDefaults();
    TypeEntry record;
    record.kind = TypeEntryKind::UnpackedStruct;
    record.name = "record";
    record.fields = {{"x", 0, 0, kNone}};
    d.types.push_back(record);
    const std::string text = format1(d);
    ASSERT_FALSE(text.empty());
    EXPECT_EQ(occurrences(text, "elementDefault="), 6U);
    const auto read = readFormat1(text);
    ASSERT_EQ(read.error, "");
    ASSERT_EQ(read.types.size(), d.types.size());
    for (std::size_t i = 0; i < read.types.size(); ++i)
        EXPECT_EQ(read.types[i].elementDefault, d.types[i].elementDefault) << i;
    EXPECT_EQ(read.text, text);

    // Without defaults the document is the same, less the fields: none is written.
    Design plain = d;
    for (auto& row : plain.types)
        row.elementDefault = kNone;
    const std::string plainText = format1(plain);
    ASSERT_FALSE(plainText.empty());
    EXPECT_EQ(occurrences(plainText, "elementDefault"), 0U);
    std::string stripped = text;
    for (auto at = stripped.find("elementDefault="); at != std::string::npos;
         at = stripped.find("elementDefault=", at))
        stripped.erase(at, stripped.find(';', at) + 1 - at);
    EXPECT_EQ(stripped, plainText);
    const auto plainRead = readFormat1(plainText);
    ASSERT_EQ(plainRead.error, "");
    for (const auto& row : plainRead.types)
        EXPECT_EQ(row.elementDefault, kNone);

    // A kind that does not list the field cannot carry it, and the verifier
    // checks a field that is read.
    std::string foreign = plainText;
    const std::string_view tag = "unpackedStruct{";
    const auto structure = foreign.find(tag);
    ASSERT_NE(structure, std::string::npos);
    foreign.insert(structure + tag.size(), "elementDefault=0;");
    EXPECT_EQ(readFormat1(foreign).error, "unknown record field");
    std::string nested = plainText;
    const auto outer = nested.find("queue{name=\"outer\";");
    ASSERT_NE(outer, std::string::npos);
    nested.insert(nested.find('}', nested.find("maxElements=", outer)), "elementDefault=1;");
    EXPECT_EQ(readFormat1(nested).error, "a container of containers has no element default");
}

}  // namespace
