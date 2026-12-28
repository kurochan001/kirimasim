// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Original producer-independent class SIR matrices. Grounds: the approved
// class contract 1, 3-8 and 10; IEEE 1800-2023 clauses 8 and 13.5.2.
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "kirimasim/sir/classes.h"
#include "kirimasim/sir/constraints.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "gtest/gtest.h"

namespace {
using namespace kirimasim::sir;

std::string errors(const Design& design) {
    std::string text;
    for (const auto& error : verify(design))
        text += error.where + ": " + error.message + "\n";
    return text;
}
Instr instruction(Op op, Type type = voidType(), TempId result = kNone,
                  std::vector<Operand> operands = {}) {
    return {op, type, result, std::move(operands), {0, 1, 1}};
}
Instr effect(Op op, std::vector<Operand> operands = {}) {
    return instruction(op, voidType(), kNone, std::move(operands));
}
struct Fixture {
    Design d;
    Type scalar;
    explicit Fixture(Type type = s4(32)) : scalar(type) {
        d.sources = {"class.sv"};
        d.instances = {{"top", "top", kNone}};
        d.classes.resize(5);
        d.classes[0].name = "Derived";
        d.classes[0].base = ClassId{1};
        d.classes[0].interfaces = {ClassId{2}};
        d.classes[0].fields = {{"value", classType(ClassId{1})}};
        d.classes[1].name = "Base";
        d.classes[1].fields = {
            {"value", scalar}, {"next", classType(ClassId{0})}, {"array", scalar, {{2, 0}}}};
        d.classes[2].name = "Interface";
        d.classes[2].interfaceClass = true;
        d.classes[3].name = "WeakBase";
        d.classes[3].weakTarget = ClassId{1};
        d.classes[4].name = "Other";
        d.virtualSlots = {{"value", ClassId{1}, SubroutineKind::Function, u2(64)}};
        for (std::uint32_t i = 0; i < d.classes.size(); ++i) {
            d.classes[i].virtualMethods = {SubroutineId{kNone}};
            if (i == 2) continue;
            d.classes[i].constructor = constructor(ClassId{i});
        }
        const auto baseMethod = method(ClassId{1});
        const auto derivedMethod = method(ClassId{0});
        d.classes[1].virtualMethods[0] = baseMethod;
        d.classes[0].virtualMethods[0] = derivedMethod;
        d.slots = {{"top.object", classType(ClassId{1})}, {"top.integer", u2(64)}};
        Process process;
        process.name = "top.initial";
        process.loc = {0, 1, 1};
        process.blocks.resize(1);
        process.blocks[0].instrs = {effect(Op::Ret)};
        process.writes = {{SlotId{0}}, {SlotId{1}}};
        d.processes.push_back(std::move(process));
    }
    Operand constant(Type type, std::uint64_t value = 0) {
        Constant c;
        c.type = type;
        const auto count = isIntegral(type) ? integralWords(type.width) : 1;
        c.aWords.resize(count, 0);
        if (count != 0) c.aWords[0] = value;
        if (isFourState(type)) c.bWords.resize(count, 0);
        const ConstId id{static_cast<std::uint32_t>(d.constants.size())};
        d.constants.push_back(std::move(c));
        return Operand::constant(id);
    }
    Subroutine instance(ClassId owner, ClassRole role) {
        Subroutine sub;
        sub.name = "top.method";
        sub.automatic = true;
        sub.loc = {0, 1, 1};
        sub.classOwner = owner;
        sub.classRole = role;
        sub.params = {{"this", Direction::Input, classType(owner), kNone, FrameVarId{0}}};
        sub.frame = {{"this", classType(owner)}};
        sub.blocks.resize(1);
        return sub;
    }
    SubroutineId constructor(ClassId owner) {
        auto sub = instance(owner, ClassRole::Constructor);
        auto& code = sub.blocks[0].instrs;
        if (d.classes[owner.index()].base != kNone) code.push_back(effect(Op::ObjectBaseInit));
        code.push_back(effect(Op::ObjectStageBegin));
        code.push_back(effect(Op::ObjectStageBody));
        code.push_back(effect(Op::ObjectStageEnd));
        code.push_back(effect(Op::Ret));
        const SubroutineId id{static_cast<std::uint32_t>(d.subroutines.size())};
        d.subroutines.push_back(std::move(sub));
        return id;
    }
    SubroutineId method(ClassId owner) {
        auto sub = instance(owner, ClassRole::Method);
        sub.returnType = u2(64);
        sub.blocks[0].instrs = {effect(Op::Ret, {constant(u2(64), 7)})};
        const SubroutineId id{static_cast<std::uint32_t>(d.subroutines.size())};
        d.subroutines.push_back(std::move(sub));
        return id;
    }
    Subroutine& ctor(unsigned type = 1) {
        return d.subroutines[d.classes[type].constructor.index()];
    }
    Operand emit(Op op, Type type = voidType(), std::vector<Operand> operands = {},
                 unsigned block = 0) {
        auto& p = d.processes[0];
        if (p.blocks.size() <= block) p.blocks.resize(block + 1);
        auto& code = p.blocks[block].instrs;
        if (!code.empty() && code.back().op == Op::Ret) code.pop_back();
        const TempId id = type == voidType() ? TempId{kNone} : TempId{p.numTemps++};
        code.push_back(instruction(op, type, id, std::move(operands)));
        if (!isTerminator(op)) code.push_back(effect(Op::Ret));
        return Operand::temp(id);
    }
    void initialize(unsigned owner, unsigned member, bool constantField = false) {
        auto& field = d.classes[owner].fields[member];
        field.hasInitializer = true;
        field.constant = constantField;
        std::vector<Operand> values{Operand::classField({ClassId{owner}, member})};
        for (std::uint64_t i = 0; i < elementCount(field); ++i)
            values.push_back(constant(field.type));
        auto& code = ctor(owner).blocks[0].instrs;
        const auto at = std::find_if(code.begin(), code.end(),
                                     [](const Instr& in) { return in.op == Op::ObjectStageBody; });
        code.insert(at, effect(Op::ObjectInit, std::move(values)));
    }
    SubroutineId refFunction(Direction direction, std::vector<ArrayDim> dims = {}) {
        Subroutine sub;
        sub.name = "top.reference";
        sub.automatic = true;
        sub.loc = {0, 1, 1};
        const auto type = classType(ClassId{1});
        sub.params = {{"argument", direction, type, kNone, FrameVarId{0}}};
        FrameVar argument;
        argument.name = "argument";
        argument.target = type;
        argument.type = classRefType(ClassId{1}, direction == Direction::ConstRef);
        argument.dims = std::move(dims);
        sub.frame.push_back(std::move(argument));
        sub.blocks.resize(1);
        sub.blocks[0].instrs = {effect(Op::Ret)};
        const SubroutineId id{static_cast<std::uint32_t>(d.subroutines.size())};
        d.subroutines.push_back(std::move(sub));
        return id;
    }
};

TEST(ClassSir, DescriptorsKeepRecursiveFieldsHiddenOwnersAndStaticViewsAcrossWidths) {
    for (const auto width : {1U, 32U, 65U, 129U, 257U}) {
        for (const bool four : {false, true}) {
            Fixture f(four ? u4(width) : u2(width));
            EXPECT_EQ(errors(f.d), "") << width << ' ' << four;
            const auto checked = validateClasses(f.d);
            EXPECT_TRUE(checked.assignable(ClassId{0}, ClassId{1}));
            EXPECT_TRUE(checked.assignable(ClassId{0}, ClassId{2}));
            EXPECT_FALSE(checked.assignable(ClassId{1}, ClassId{0}));
            EXPECT_FALSE(checked.assignable(ClassId{3}, ClassId{1}));
            EXPECT_TRUE(hasClassMetadata(f.d));
        }
    }
    EXPECT_EQ(toString(classType(ClassId{4})), "class<!c4>");
    EXPECT_EQ(toString(classRefType(ClassId{4})), "ref<class<!c4>>");
    EXPECT_EQ(domainOf(classType(ClassId{4})), Domain::Handle);
}

TEST(ClassSir, InheritanceRejectsCyclesKindMismatchesFinalBasesAndDuplicateInterfaces) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 8> changes{
        +[](Fixture& f) { f.d.classes[1].base = ClassId{0}; },
        +[](Fixture& f) { f.d.classes[2].interfaces = {ClassId{2}}; },
        +[](Fixture& f) { f.d.classes[0].base = ClassId{2}; },
        +[](Fixture& f) { f.d.classes[0].base = ClassId{99}; },
        +[](Fixture& f) { f.d.classes[1].final = true; },
        +[](Fixture& f) { f.d.classes[2].final = true; },
        +[](Fixture& f) { f.d.classes[0].interfaces.push_back(ClassId{2}); },
        +[](Fixture& f) { f.d.classes[3].weakTarget = ClassId{99}; }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        SCOPED_TRACE(i);
        Fixture f;
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty());
    }
    Design cycle;
    cycle.instances = {{"top", "top", kNone}};
    cycle.classes.resize(2);
    for (unsigned i = 0; i < 2; ++i) {
        cycle.classes[i].name = "Interface" + std::to_string(i);
        cycle.classes[i].interfaceClass = true;
        cycle.classes[i].interfaces = {ClassId{1 - i}};
    }
    EXPECT_NE(errors(cycle).find("inheritance cycle"), std::string::npos);
}

TEST(ClassSir, OwnFieldTypesDimensionsAndDeclaringStaticSlotsAreChecked) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 11> changes{
        +[](Fixture& f) { f.d.classes[1].fields[0].uncopied = true; },
        +[](Fixture& f) { f.d.classes[1].fields[0].type = voidType(); },
        +[](Fixture& f) { f.d.classes[1].fields[0].type = classType(ClassId{99}); },
        +[](Fixture& f) { f.d.classes[1].fields[0].type.object = ClassId{1}; },
        +[](Fixture& f) { f.d.classes[1].fields[0].type = refType(); },
        +[](Fixture& f) { f.d.classes[1].fields[0].dims = {{INT64_MIN, INT64_MAX}}; },
        +[](Fixture& f) { f.d.classes[1].fields[0].declType = TypeId{99}; },
        +[](Fixture& f) { f.d.classes[1].fields[1].name = "value"; },
        +[](Fixture& f) { f.d.classes[1].statics = {{"static", SlotId{99}}}; },
        +[](Fixture& f) { f.d.classes[2].fields = {{"illegal", u2(1)}}; },
        +[](Fixture& f) { f.d.classes[1].scope = InstanceId{99}; }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        SCOPED_TRACE(i);
        Fixture f;
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty());
    }
    Fixture f;
    f.d.classes[1].statics = {{"static", SlotId{1}}};
    EXPECT_EQ(errors(f.d), "");
    f.d.instances.push_back({"other", "other", kNone});
    f.d.slots[1].instance = InstanceId{1};
    EXPECT_FALSE(errors(f.d).empty());
    f.d.slots[1].instance = InstanceId{0};
    f.d.classes[0].statics = {{"duplicate_owner", SlotId{1}}};
    EXPECT_FALSE(errors(f.d).empty());
}

TEST(ClassSir, VirtualSlotsValidateSignaturesOwnershipAndInheritedSelections) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 8> changes{
        +[](Fixture& f) { f.d.classes[0].virtualMethods.clear(); },
        +[](Fixture& f) { f.d.classes[0].virtualMethods[0] = kNone; },
        +[](Fixture& f) { f.d.classes[0].virtualMethods[0] = SubroutineId{99}; },
        +[](Fixture& f) { f.d.classes[3].virtualMethods[0] = f.d.classes[1].virtualMethods[0]; },
        +[](Fixture& f) { f.d.virtualSlots[0].result = u4(64); },
        +[](Fixture& f) { f.d.virtualSlots[0].declaring = ClassId{99}; },
        +[](Fixture& f) { f.d.virtualSlots[0].parameters = {{Direction::Input, u2(8)}}; },
        +[](Fixture& f) {
            f.d.subroutines[f.d.classes[0].virtualMethods[0].index()].classRole =
                ClassRole::StaticMethod;
        }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        SCOPED_TRACE(i);
        Fixture f;
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty());
    }
    Fixture abstract;
    abstract.d.classes[1].abstract = true;
    abstract.d.classes[1].virtualMethods[0] = kNone;
    EXPECT_EQ(errors(abstract.d), "");
}

TEST(ClassSir, ConstructorsNeedAutomaticTypedReceiversAndTheirOwnRegisteredRole) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 6> changes{
        +[](Fixture& f) { f.ctor().automatic = false; },
        +[](Fixture& f) { f.ctor().params.clear(); },
        +[](Fixture& f) { f.ctor().frame[0].type = classType(ClassId{0}); },
        +[](Fixture& f) { f.ctor().classRole = ClassRole::Method; },
        +[](Fixture& f) { f.ctor().classOwner = ClassId{99}; },
        +[](Fixture& f) { f.ctor().returnType = classType(ClassId{1}); }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        SCOPED_TRACE(i);
        Fixture f;
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty());
    }
}

TEST(ClassSir, ConstructorStagesCannotSkipRepeatOrReorderTheirPhases) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 7> changes{
        +[](Fixture& f) { f.ctor().blocks[0].instrs.erase(f.ctor().blocks[0].instrs.begin()); },
        +[](Fixture& f) { f.ctor().blocks[0].instrs[1] = effect(Op::ObjectStageBegin); },
        +[](Fixture& f) { f.ctor().blocks[0].instrs[2] = effect(Op::Ret); },
        +[](Fixture& f) {
            f.ctor().blocks[0].instrs.insert(f.ctor().blocks[0].instrs.begin(),
                                             effect(Op::ObjectBaseInit));
        },
        +[](Fixture& f) { f.ctor(0).blocks[0].instrs.erase(f.ctor(0).blocks[0].instrs.begin()); },
        +[](Fixture& f) {
            f.ctor(0).blocks[0].instrs.insert(f.ctor(0).blocks[0].instrs.begin() + 1,
                                              effect(Op::ObjectBaseInit));
        },
        +[](Fixture& f) { f.ctor().blocks[0].instrs = {effect(Op::Ret)}; }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        SCOPED_TRACE(i);
        Fixture f;
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty());
    }
    Fixture initialized;
    initialized.initialize(1, 0, true);
    initialized.initialize(1, 2);
    EXPECT_EQ(errors(initialized.d), "");
    auto& code = initialized.ctor().blocks[0].instrs;
    std::swap(code[1], code[2]);
    EXPECT_NE(errors(initialized.d).find("field initializers must run in declaration order"),
              std::string::npos);
    std::swap(code[1], code[2]);
    initialized.d.classes[1].fields[2].hasInitializer = false;
    EXPECT_NE(errors(initialized.d).find("declaration initialization needs a source initializer"),
              std::string::npos);
}

TEST(ClassSir, DeclarationInitializersMustDominateBodyEntryOnEveryControlFlowPath) {
    for (unsigned missing = 0; missing < 3; ++missing) {
        Fixture f;
        f.d.classes[1].fields[0].hasInitializer = true;
        const auto condition = f.constant(u2(1), 1), initial = f.constant(f.scalar, 0);
        auto& ctor = f.ctor();
        ctor.blocks.resize(4);
        ctor.blocks[0].instrs = {
            effect(Op::ObjectStageBegin),
            effect(Op::BrIf, {condition, Operand::block(BlockId{1}), Operand::block(BlockId{2})})};
        const auto init = effect(Op::ObjectInit, {Operand::classField({ClassId{1}, 0}), initial});
        if (missing != 1) ctor.blocks[1].instrs.push_back(init);
        ctor.blocks[1].instrs.push_back(effect(Op::Br, {Operand::block(BlockId{3})}));
        if (missing != 2) ctor.blocks[2].instrs.push_back(init);
        ctor.blocks[2].instrs.push_back(effect(Op::Br, {Operand::block(BlockId{3})}));
        ctor.blocks[3].instrs = {effect(Op::ObjectStageBody), effect(Op::ObjectStageEnd),
                                 effect(Op::Ret)};
        EXPECT_EQ(errors(f.d).empty(), missing == 0) << missing << '\n' << errors(f.d);
    }
}

TEST(ClassSir, ClassConstantsCannotForgeTokensOrHideMalformedTypeQualifiers) {
    Fixture f;
    f.constant(classType(ClassId{1}));
    ASSERT_EQ(errors(f.d), "");
    f.d.constants.back().aWords[0] = 1;
    EXPECT_FALSE(errors(f.d).empty());
    f.d.constants.back().aWords[0] = 0;
    f.d.constants.back().bWords = {0};
    EXPECT_FALSE(errors(f.d).empty());
    f.d.constants.back().bWords.clear();
    f.d.constants.back().type.detail = TypeId{0};
    EXPECT_FALSE(errors(f.d).empty());
}

TEST(ClassSir, RequiredCastPrintsAndRejectsMalformedTypes) {
    Fixture f(u4(65));
    const auto derived = f.emit(Op::ObjectNew, classType(ClassId{0}));
    const auto base = f.emit(Op::ObjectView, classType(ClassId{1}), {derived});
    f.emit(Op::ObjectCastRequired, classType(ClassId{0}), {base});
    EXPECT_TRUE(errors(f.d).empty()) << errors(f.d);
    const auto text = toText(f.d);
    EXPECT_NE(text.find("object.cast.required"), std::string::npos);
    auto& code = f.d.processes[0].blocks[0].instrs;
    auto& cast = code[code.size() - 2];
    cast.type = u2(64);
    EXPECT_FALSE(errors(f.d).empty());
}

TEST(ClassSir, TypedAllocationViewsCopyCastsPropertiesAndContainerValuesCompose) {
    for (const auto width : {1U, 32U, 65U, 129U, 257U}) {
        Fixture f(u4(width));
        const auto derived = f.emit(Op::ObjectNew, classType(ClassId{0}));
        const auto base = f.emit(Op::ObjectView, classType(ClassId{1}), {derived});
        const auto copy = f.emit(Op::ObjectCopy, classType(ClassId{1}), {base});
        f.emit(Op::ObjectId, u2(64), {copy});
        f.emit(Op::ObjectSeed, voidType(), {derived, f.constant(u2(32), 13)});
        f.emit(Op::ObjectCastCheck, u2(1), {Operand::classRow(ClassId{0}), base});
        f.emit(Op::ObjectCast, classType(ClassId{0}), {base});
        f.emit(Op::ObjectRead, f.scalar, {Operand::classField({ClassId{1}, 0}), derived});
        f.emit(Op::ObjectWrite, voidType(),
               {Operand::classField({ClassId{1}, 0}), base, f.constant(f.scalar, 1)});
        f.emit(Op::ObjectRead, f.scalar,
               {Operand::classField({ClassId{1}, 2}), derived, f.constant(s4(32), 2)});
        f.emit(Op::ObjectWrite, voidType(),
               {Operand::classField({ClassId{1}, 2}), base, f.constant(s4(32), 1),
                f.constant(f.scalar, 1)});
        f.emit(Op::Store, voidType(), {Operand::slot(SlotId{0}), base});
        const auto null = f.constant(classType(ClassId{1}));
        f.emit(Op::Eq, u2(1), {base, null});
        f.emit(Op::Ceq, u2(1), {base, null});
        f.emit(Op::Truth, u2(1), {base});
        f.emit(Op::Select, classType(ClassId{1}), {f.constant(u4(1), 1), base, null});
        TypeEntry queue;
        queue.kind = TypeEntryKind::Queue;
        queue.value = classType(ClassId{1});
        f.d.types.push_back(queue);
        const auto packed = f.emit(Op::ContainerPack, queueType(TypeId{0}), {base, null});
        f.emit(Op::ContainerRead, classType(ClassId{1}), {packed, f.constant(s4(32), 0)});
        EXPECT_EQ(errors(f.d), "") << width;
    }
    // 11.4.6, table 11-1: class handles support ordinary and case equality.
    // A producer of saved SIR must not apply either wildcard comparison to them.
    for (const Op op : {Op::Weq, Op::Wne}) {
        Fixture f;
        const auto handle = f.constant(classType(ClassId{1}));
        f.emit(op, u2(1), {handle, handle});
        EXPECT_NE(errors(f.d).find("operands must have one type"), std::string::npos);
    }
}

// SIR_SPEC.md 5.8. A reference names a mutable scalar, class handle or
// container field, including an element of a fixed array.
TEST(ClassSir, ObjectRefNamesAContainerFieldOnlyAsAReceiver) {
    const auto withQueue = [](Fixture& f) {
        TypeEntry queue;
        queue.kind = TypeEntryKind::Queue;
        queue.value = s4(32);
        f.d.types.push_back(queue);
        f.d.classes[1].fields.push_back({"items", queueType(TypeId{0})});
        return f.emit(Op::ObjectNew, classType(ClassId{1}));
    };
    {
        Fixture f;
        const auto object = withQueue(f);
        const auto ref = f.emit(Op::ObjectRef, refType(TypeId{0}),
                                {Operand::classField({ClassId{1}, 3}), object});
        f.emit(Op::QueuePushBack, voidType(),
               {Operand::typeRow(TypeId{0}), ref, f.constant(s4(32), 1)});
        f.emit(Op::LoadRef, queueType(TypeId{0}), {ref});
        EXPECT_EQ(errors(f.d), "");
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        const auto ref = f.emit(Op::ObjectRef, refType(TypeId{0}),
                                {Operand::classField({ClassId{1}, 3}), object});
        f.emit(Op::ContainerSize, u2(64), {ref});
        EXPECT_NE(errors(f.d).find("needs a container value"), std::string::npos);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        f.emit(Op::ObjectRef, refType(TypeId{0}), {Operand::classField({ClassId{1}, 1}), object});
        EXPECT_NE(errors(f.d).find("object.ref has the wrong result type"), std::string::npos);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        f.d.classes[1].fields[1].type = Type{TypeKind::Event, 0};
        f.emit(Op::ObjectRef, refType(), {Operand::classField({ClassId{1}, 1}), object});
        EXPECT_NE(errors(f.d).find("object.ref needs a variable container"), std::string::npos);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        const auto ref =
            f.emit(Op::ObjectRef, refType(TypeId{kNone}),
                   {Operand::classField({ClassId{1}, 2}), object, f.constant(s4(32), 1)});
        f.emit(Op::LoadRef, f.scalar, {ref});
        EXPECT_EQ(errors(f.d), "");
    }
    // The receiver takes exactly one integral index per fixed dimension.
    for (const unsigned count : {0U, 1U, 2U, 3U}) {
        Fixture f;
        const auto object = withQueue(f);
        f.d.classes[1].fields[3].dims = {{3, 2}, {-1, 1}};
        std::vector<Operand> args{Operand::classField({ClassId{1}, 3}), object};
        for (unsigned i = 0; i < count; ++i)
            args.push_back(i == 0 ? f.constant(u2(8), 2) : f.constant(s4(32), 1));
        const auto ref = f.emit(Op::ObjectRef, refType(TypeId{0}), std::move(args));
        f.emit(Op::LoadRef, queueType(TypeId{0}), {ref});
        if (count != 2) {
            EXPECT_NE(errors(f.d).find("one index per dimension"), std::string::npos) << count;
            continue;
        }
        ASSERT_EQ(errors(f.d), "");
        const auto verified = verifyDesign(std::move(f.d));
        if (!verified.verified) FAIL() << "indexed object.ref did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize indexed object.ref";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot parse indexed object.ref";
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        f.d.classes[1].fields[3].dims = {{1, 0}};
        f.emit(Op::ObjectRef, refType(TypeId{0}),
               {Operand::classField({ClassId{1}, 3}), object, object});
        EXPECT_NE(errors(f.d).find("property index must be an integral value"), std::string::npos);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        auto& field = f.d.classes[1].fields[3];
        field.dims = {{1, 0}};
        field.constant = true;
        f.emit(Op::ObjectRef, refType(TypeId{0}),
               {Operand::classField({ClassId{1}, 3}), object, f.constant(s4(32), 1)});
        EXPECT_NE(errors(f.d).find("object.ref needs a variable container"), std::string::npos);
    }
    {
        Fixture f;
        const auto object = withQueue(f);
        const auto ref = f.emit(Op::ObjectRef, refType(TypeId{kNone}),
                                {Operand::classField({ClassId{1}, 0}), object});
        f.emit(Op::LoadRef, f.d.classes[1].fields[0].type, {ref});
        EXPECT_EQ(errors(f.d), "");
    }
}

TEST(ClassSir, NullAndTypedNullRemainDistinctCastInputsWithoutAcceptingChandleVariables) {
    for (const auto source : {ClassId{0}, ClassId{1}, ClassId{4}}) {
        Fixture f;
        const auto typed = f.constant(classType(source));
        const auto literal = f.constant({TypeKind::Chandle, 0});
        f.emit(Op::ObjectCastCheck, u2(1), {Operand::classRow(ClassId{0}), typed});
        f.emit(Op::ObjectCastCheck, u2(1), {Operand::classRow(ClassId{0}), literal});
        f.emit(Op::ObjectCast, classType(ClassId{0}), {typed});
        f.emit(Op::ObjectCast, classType(ClassId{0}), {literal});
        ASSERT_EQ(errors(f.d), "");
        f.d.slots.push_back({"top.chandle", {TypeKind::Chandle, 0}});
        const auto value = f.emit(Op::Load, {TypeKind::Chandle, 0}, {Operand::slot(SlotId{2})});
        f.emit(Op::ObjectCast, classType(ClassId{0}), {value});
        EXPECT_FALSE(errors(f.d).empty());
    }
}

TEST(ClassSir, PropertyOperandsCannotLoseTheirOwnerShapeOrWritePermissions) {
    using Change = void (*)(Fixture&);
    const std::array<Change, 8> changes{
        +[](Fixture& f) { f.d.processes[0].blocks[0].instrs[0].operands[0].id = 4; },
        +[](Fixture& f) { f.d.processes[0].blocks[0].instrs[0].operands[0].member = 99; },
        +[](Fixture& f) {
            f.d.processes[0].blocks[0].instrs[0].operands[0].kind = Operand::Kind::Type;
        },
        +[](Fixture& f) { f.d.processes[0].blocks[0].instrs[0].operands[0].width = 1; },
        +[](Fixture& f) { f.d.processes[0].blocks[0].instrs[0].operands.pop_back(); },
        +[](Fixture& f) {
            f.d.processes[0].blocks[0].instrs[0].operands.push_back(f.constant(u2(32)));
        },
        +[](Fixture& f) { f.d.processes[0].blocks[0].instrs[0].type = classType(ClassId{1}); },
        +[](Fixture& f) {
            f.d.processes[0].blocks[0].instrs[0].operands[1] = f.constant(classType(ClassId{4}));
        }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        Fixture f;
        f.emit(Op::ObjectRead, f.scalar,
               {Operand::classField({ClassId{1}, 2}), f.constant(classType(ClassId{1})),
                f.constant(s4(32), 1)});
        ASSERT_EQ(errors(f.d), "");
        changes[i](f);
        EXPECT_FALSE(errors(f.d).empty()) << i;
    }
    Fixture constant;
    constant.d.classes[1].fields[0].constant = true;
    constant.emit(Op::ObjectWrite, voidType(),
                  {Operand::classField({ClassId{1}, 0}), constant.constant(classType(ClassId{1})),
                   constant.constant(constant.scalar)});
    EXPECT_FALSE(errors(constant.d).empty());
}

TEST(ClassSir, DeclarationAndBodyConstWritesUseDifferentConstructorPhases) {
    Fixture initialized;
    initialized.initialize(1, 0, true);
    ASSERT_EQ(errors(initialized.d), "");
    auto& code = initialized.ctor().blocks[0].instrs;
    std::swap(code[1], code[2]);
    EXPECT_FALSE(errors(initialized.d).empty());
    Fixture body;
    body.d.classes[1].fields[0].constant = true;
    const auto init =
        effect(Op::ObjectInit, {Operand::classField({ClassId{1}, 0}), body.constant(body.scalar)});
    body.ctor().blocks[0].instrs.insert(body.ctor().blocks[0].instrs.begin() + 2, init);
    ASSERT_EQ(errors(body.d), "");
    std::swap(body.ctor().blocks[0].instrs[1], body.ctor().blocks[0].instrs[2]);
    EXPECT_FALSE(errors(body.d).empty());
    Fixture wrongOwner;
    wrongOwner.ctor(0).blocks[0].instrs.insert(
        wrongOwner.ctor(0).blocks[0].instrs.begin() + 2,
        effect(Op::ObjectInit,
               {Operand::classField({ClassId{1}, 0}), wrongOwner.constant(wrongOwner.scalar)}));
    EXPECT_FALSE(errors(wrongOwner.d).empty());
}

TEST(ClassSir, OrdinaryCallsAndReportsCannotInvokeInstanceMethodsOrConstructors) {
    for (const bool constructor : {false, true}) {
        Fixture f;
        const auto callee =
            constructor ? f.d.classes[1].constructor : f.d.classes[1].virtualMethods[0];
        f.emit(Op::Call, constructor ? voidType() : u2(64),
               {Operand::subroutine(callee), f.constant(classType(ClassId{1}))});
        EXPECT_FALSE(errors(f.d).empty());
    }
    Fixture report;
    const auto method = report.d.classes[1].virtualMethods[0];
    report.emit(Op::ReportCall, voidType(),
                {Operand::str("final"), Operand::subroutine(method),
                 report.constant(classType(ClassId{1}))});
    EXPECT_FALSE(errors(report.d).empty());
    Fixture staticCall;
    Subroutine sub;
    sub.name = "top.static";
    sub.classRole = ClassRole::StaticMethod;
    sub.classOwner = ClassId{1};
    sub.automatic = true;
    sub.loc = {0, 1, 1};
    sub.blocks.resize(1);
    sub.blocks[0].instrs = {effect(Op::Ret)};
    const SubroutineId id{static_cast<std::uint32_t>(staticCall.d.subroutines.size())};
    staticCall.d.subroutines.push_back(std::move(sub));
    staticCall.emit(Op::Call, voidType(), {Operand::subroutine(id)});
    EXPECT_EQ(errors(staticCall.d), "");
}

TEST(ClassSir, DirectAndVirtualCallsKeepTheirOwnBindingsAndSignatureChecks) {
    Fixture f;
    const auto receiver = f.emit(Op::ObjectNew, classType(ClassId{0}));
    f.emit(Op::ObjectCall, u2(64), {Operand::virtualSlot(VirtualSlotId{0}), receiver});
    f.emit(Op::ObjectCallDirect, u2(64),
           {Operand::subroutine(f.d.classes[1].virtualMethods[0]), receiver});
    ASSERT_EQ(errors(f.d), "");
    f.d.processes[0].blocks[0].instrs[1].operands[0].id = 99;
    EXPECT_FALSE(errors(f.d).empty());
    Fixture unrelated;
    unrelated.emit(
        Op::ObjectCall, u2(64),
        {Operand::virtualSlot(VirtualSlotId{0}), unrelated.constant(classType(ClassId{4}))});
    EXPECT_FALSE(errors(unrelated.d).empty());
}

TEST(ClassSir, WaitingMethodsNeedTaskFormContinuationAndValuesSavedAcrossWaits) {
    for (const bool direct : {false, true}) {
        Fixture f;
        auto method = f.instance(ClassId{0}, ClassRole::Method);
        method.kind = SubroutineKind::Task;
        method.mayWait = true;
        method.params.push_back({"argument", Direction::Input, f.scalar, kNone, FrameVarId{1}});
        method.frame.push_back({"argument", f.scalar});
        method.blocks.resize(2);
        method.blocks[0].instrs = {
            effect(Op::WaitDelay, {f.constant(u2(64)), Operand::block(BlockId{1})})};
        method.blocks[1].instrs = {effect(Op::Ret)};
        const SubroutineId id{static_cast<std::uint32_t>(f.d.subroutines.size())};
        f.d.subroutines.push_back(std::move(method));
        f.d.virtualSlots.push_back({"wait",
                                    ClassId{2},
                                    SubroutineKind::Task,
                                    voidType(),
                                    {{Direction::Input, f.scalar}},
                                    true});
        for (auto& type : f.d.classes)
            type.virtualMethods.push_back(kNone);
        f.d.classes[0].virtualMethods[1] = id;
        const auto receiver = f.emit(Op::ObjectNew, classType(ClassId{0}));
        f.emit(direct ? Op::ObjectCallTaskDirect : Op::ObjectCallTask, voidType(),
               {direct ? Operand::subroutine(id) : Operand::virtualSlot(VirtualSlotId{1}), receiver,
                f.constant(f.scalar), Operand::block(BlockId{1})});
        f.d.processes[0].blocks.resize(2);
        f.d.processes[0].blocks[1].instrs = {effect(Op::Ret)};
        ASSERT_EQ(errors(f.d), "");
        f.emit(Op::ObjectId, u2(64), {receiver}, 1);
        EXPECT_FALSE(errors(f.d).empty());
    }
}

TEST(ClassSir, WeakOperationsRetainTheirDeclaredTargetViewAndRejectOrdinaryClasses) {
    Fixture f;
    const auto target = f.emit(Op::ObjectNew, classType(ClassId{0}));
    const auto weak = f.emit(Op::ObjectWeakNew, classType(ClassId{3}), {target});
    f.emit(Op::ObjectWeakLock, classType(ClassId{1}), {weak});
    f.emit(Op::ObjectWeakClear, voidType(), {weak});
    f.emit(Op::ObjectWeakNew, classType(ClassId{3}), {f.constant({TypeKind::Chandle, 0})});
    ASSERT_EQ(errors(f.d), "");
    f.emit(Op::ObjectWeakLock, classType(ClassId{1}), {target});
    EXPECT_FALSE(errors(f.d).empty());
    Fixture wrong;
    wrong.emit(Op::ObjectWeakNew, classType(ClassId{3}), {wrong.constant(classType(ClassId{4}))});
    EXPECT_FALSE(errors(wrong.d).empty());
}

TEST(ClassSir, ClassReferencesProveScalarArrayAndElementOriginsIndependentlyOfTheirBits) {
    for (const auto direction : {Direction::Ref, Direction::ConstRef}) {
        for (const bool element : {false, true}) {
            Fixture f;
            f.d.slots[0].dims = {{2, 0}};
            const auto callee = f.refFunction(direction, element ? std::vector<ArrayDim>{}
                                                                 : std::vector<ArrayDim>{{0, 2}});
            std::vector<Operand> args{Operand::slot(SlotId{0})};
            if (element) args.push_back(f.constant(s4(32), 1));
            const auto reference = f.emit(Op::RefMake, classRefType(ClassId{1}), std::move(args));
            f.emit(Op::Call, voidType(), {Operand::subroutine(callee), reference});
            ASSERT_EQ(errors(f.d), "");
            f.d.subroutines[callee.index()].frame[0].dims =
                element ? std::vector<ArrayDim>{{2, 0}} : std::vector<ArrayDim>{};
            EXPECT_FALSE(errors(f.d).empty());
        }
    }
    Fixture forged;
    const auto integerRef = forged.emit(Op::RefMake, refType(), {Operand::slot(SlotId{1})});
    forged.emit(Op::LoadRef, classType(ClassId{1}), {integerRef});
    EXPECT_FALSE(errors(forged.d).empty());
}

TEST(ClassSir, AClassReferenceWithEveryIndexNamesTheRowThatItBegins) {
    // The array of the argument follows the indices that chose it: the others
    // are constants, the left bounds (SIR_SPEC.md 8).
    struct Case {
        std::vector<ArrayDim> formal;
        std::uint64_t last;
        bool valid;
    };
    for (const Case& c :
         {Case{{{5, 4}}, 5, true}, Case{{{1, 0}}, 5, true}, Case{{{5, 4}}, 4, false},
          Case{{{5, 3}}, 5, false}, Case{{{0, 2}, {5, 4}}, 5, false}, Case{{}, 4, true}}) {
        for (const bool runtime : {false, true}) {
            Fixture f;
            f.d.slots[0].dims = {{0, 2}, {5, 4}};
            const auto callee = f.refFunction(Direction::Ref, c.formal);
            const auto first = runtime
                                   ? f.emit(Op::Load, f.d.slots[1].type, {Operand::slot(SlotId{1})})
                                   : f.constant(s2(64), 1);
            const auto reference =
                f.emit(Op::RefMake, classRefType(ClassId{1}),
                       {Operand::slot(SlotId{0}), first, f.constant(s2(64), c.last)});
            f.emit(Op::Call, voidType(), {Operand::subroutine(callee), reference});
            EXPECT_EQ(errors(f.d).empty(), c.valid)
                << c.formal.size() << ' ' << c.last << ' ' << runtime << ": " << errors(f.d);
        }
    }
    // An index known only at run time is no left bound.
    Fixture f;
    f.d.slots[0].dims = {{0, 2}, {5, 4}};
    const auto callee = f.refFunction(Direction::Ref, {{5, 4}});
    const auto last = f.emit(Op::Load, f.d.slots[1].type, {Operand::slot(SlotId{1})});
    const auto reference = f.emit(Op::RefMake, classRefType(ClassId{1}),
                                  {Operand::slot(SlotId{0}), f.constant(s2(64), 1), last});
    f.emit(Op::Call, voidType(), {Operand::subroutine(callee), reference});
    EXPECT_NE(errors(f.d).find("class ref argument has the wrong shape"), std::string::npos);
}

TEST(ClassSir, AReferenceToAHandleInTheHeapNamesOneHandle) {
    // Of a property, and of an element of a queue and an associative array
    // (SIR_SPEC.md 5.8): each is an argument of its class, and none an array.
    for (const auto op : {Op::ObjectRef, Op::ContainerCell, Op::AssocCell}) {
        for (const auto direction : {Direction::Ref, Direction::ConstRef}) {
            for (const bool array : {false, true}) {
                Fixture f;
                const auto held = classType(ClassId{1});
                f.d.classes[1].fields[1].type = held;
                TypeEntry row;
                row.kind = op == Op::AssocCell ? TypeEntryKind::Assoc : TypeEntryKind::Queue;
                row.name = "held";
                row.value = held;
                if (op == Op::AssocCell) row.keyParts = {held};
                f.d.types.push_back(std::move(row));
                f.d.slots.push_back(
                    {"top.all", op == Op::AssocCell ? assocType(TypeId{0}) : queueType(TypeId{0})});
                const bool readonly = direction == Direction::ConstRef;
                const auto result = classRefType(ClassId{1}, readonly);
                Operand reference;
                if (op == Op::ObjectRef) {
                    const auto object = f.emit(Op::Load, held, {Operand::slot(SlotId{0})});
                    reference = f.emit(op, result, {Operand::classField({ClassId{1}, 1}), object});
                } else {
                    const auto all =
                        f.emit(Op::RefMake, refType(TypeId{0}), {Operand::slot(SlotId{2})});
                    reference = f.emit(op, result,
                                       {Operand::typeRow(TypeId{0}), all,
                                        f.constant(op == Op::AssocCell ? held : s2(32))});
                }
                const auto callee = f.refFunction(direction, array ? std::vector<ArrayDim>{{0, 0}}
                                                                   : std::vector<ArrayDim>{});
                f.emit(Op::Call, voidType(), {Operand::subroutine(callee), reference});
                EXPECT_EQ(errors(f.d).empty(), !array)
                    << static_cast<int>(op) << ' ' << readonly << ": " << errors(f.d);
            }
        }
    }
}

TEST(ClassSir, AReferenceToAnArrayOfHandlesInAnObjectNamesTheRowThatItBegins) {
    // object.ref has every index: those of an array that is the argument are
    // its left bounds (SIR_SPEC.md 5.8).
    struct Case {
        std::vector<ArrayDim> formal;
        std::uint64_t first;
        std::uint64_t last;
        bool valid;
    };
    const std::vector<ArrayDim> whole{{0, 2}, {5, 4}};
    for (const Case& c :
         {Case{whole, 0, 5, true}, Case{{{2, 0}, {1, 0}}, 0, 5, true}, Case{whole, 1, 5, false},
          Case{whole, 0, 4, false}, Case{{{5, 4}}, 1, 5, true}, Case{{{5, 4}}, 1, 4, false},
          Case{{{5, 3}}, 0, 5, false}, Case{{}, 1, 4, true}}) {
        Fixture f;
        const auto held = classType(ClassId{1});
        f.d.classes[1].fields[1].type = held;
        f.d.classes[1].fields[1].dims = whole;
        const auto object = f.emit(Op::Load, held, {Operand::slot(SlotId{0})});
        const auto reference = f.emit(Op::ObjectRef, classRefType(ClassId{1}),
                                      {Operand::classField({ClassId{1}, 1}), object,
                                       f.constant(s2(64), c.first), f.constant(s2(64), c.last)});
        const auto callee = f.refFunction(Direction::Ref, c.formal);
        f.emit(Op::Call, voidType(), {Operand::subroutine(callee), reference});
        EXPECT_EQ(errors(f.d).empty(), c.valid)
            << c.formal.size() << ' ' << c.first << ' ' << c.last << ": " << errors(f.d);
    }
}

TEST(ClassSir, ReadOnlyClassReferencesCannotBeDowngradedStoredOrPassedAsMutableRefs) {
    for (const bool readonly : {false, true}) {
        Fixture f;
        const auto fn = f.refFunction(Direction::ConstRef);
        auto& body = f.d.subroutines[fn.index()];
        body.numTemps = 1;
        body.blocks[0].instrs = {instruction(Op::RefMake, classRefType(ClassId{1}, readonly),
                                             TempId{0}, {Operand::frame(FrameVarId{0})}),
                                 effect(Op::Ret)};
        EXPECT_EQ(errors(f.d).empty(), readonly) << errors(f.d);
    }
    for (const auto operation : {Op::StoreRef, Op::NbaRef, Op::NbaRefDelay}) {
        Fixture f;
        const auto fn = f.refFunction(Direction::ConstRef);
        auto& sub = f.d.subroutines[fn.index()];
        sub.numTemps = 1;
        const auto value = f.constant(classType(ClassId{1}));
        const auto source = Operand::temp(TempId{0});
        sub.blocks[0].instrs = {
            instruction(Op::Fload, classRefType(ClassId{1}, true), TempId{0},
                        {Operand::frame(FrameVarId{0})}),
            instruction(Op::LoadRef, classType(ClassId{1}), TempId{1}, {source}), effect(Op::Ret)};
        sub.numTemps = 2;
        ASSERT_EQ(errors(f.d), "");
        std::vector<Operand> args{source, value};
        if (operation == Op::NbaRefDelay) args.push_back(f.constant(u2(64)));
        sub.blocks[0].instrs.insert(sub.blocks[0].instrs.end() - 1,
                                    effect(operation, std::move(args)));
        EXPECT_FALSE(errors(f.d).empty());
    }
    EXPECT_EQ(toString(classRefType(ClassId{1}, true)), "ref.readonly<class<!c1>>");
}

TEST(ClassSir, ParameterFramePreservesTheExactClassViewAndReferencePermission) {
    for (const auto direction : {Direction::Ref, Direction::ConstRef}) {
        for (const auto view : {ClassId{0}, ClassId{1}, ClassId{15}}) {
            for (const bool readonly : {false, true}) {
                Fixture f;
                const auto fn = f.refFunction(direction);  // The parameter is declared as Base (1).
                f.d.subroutines[fn.index()].frame[0].type = classRefType(view, readonly);
                const auto diagnostic = errors(f.d);
                EXPECT_EQ(diagnostic.empty(),
                          view == ClassId{1} && readonly == (direction == Direction::ConstRef))
                    << "class ID " << view.index() << ", readonly " << readonly << ": "
                    << diagnostic;
            }
        }
        Fixture f;
        const auto fn = f.refFunction(direction);
        const auto verified = verifyDesign(std::move(f.d));
        if (!verified.verified) FAIL() << "fixture did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize fixture";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back fixture";
        const auto& design = parsed.verified->design();
        EXPECT_EQ(design.classes[0].base, ClassId{1});
        EXPECT_EQ(design.subroutine(fn).frame[0].type,
                  classRefType(ClassId{1}, direction == Direction::ConstRef));
        EXPECT_EQ(print1(*parsed.verified), text);
    }
}

TEST(ClassSir, ClassReferenceShapesFollowAllIncomingBlockArguments) {
    for (const bool sameShape : {false, true}) {
        Fixture f;
        f.d.slots[0].dims = {{2, 0}};
        f.d.slots.push_back({"top.scalar", classType(ClassId{1})});
        const auto helper = f.refFunction(Direction::Ref, {{0, 2}});
        const auto condition = f.constant(u2(1), 1);
        auto& p = f.d.processes[0];
        p.numTemps = 3;
        p.blocks.resize(4);
        const auto reference = classRefType(ClassId{1});
        p.blocks[0].instrs = {
            instruction(Op::RefMake, reference, TempId{0}, {Operand::slot(SlotId{0})}),
            instruction(Op::RefMake, reference, TempId{1},
                        {Operand::slot(sameShape ? SlotId{0} : SlotId{2})}),
            effect(Op::BrIf, {condition, Operand::block(BlockId{1}), Operand::block(BlockId{2})})};
        auto target = Operand::block(BlockId{3});
        target.count = 1;
        p.blocks[1].instrs = {effect(Op::Br, {target, Operand::temp(TempId{0})})};
        p.blocks[2].instrs = {effect(Op::Br, {target, Operand::temp(TempId{1})})};
        p.blocks[3].params = {{TempId{2}, reference}};
        p.blocks[3].instrs = {
            effect(Op::Call, {Operand::subroutine(helper), Operand::temp(TempId{2})}),
            effect(Op::Ret)};
        EXPECT_EQ(errors(f.d).empty(), sameShape) << errors(f.d);
    }
}

TEST(ClassSir, ReadOnlyReferenceArraysRejectElementWritesAndMutableParameterBinding) {
    Fixture f;
    const auto fn = f.refFunction(Direction::ConstRef, {{2, 0}});
    const auto value = f.constant(classType(ClassId{1})), index = f.constant(s4(32));
    auto& sub = f.d.subroutines[fn.index()];
    sub.numTemps = 1;
    sub.blocks[0].instrs = {instruction(Op::LoadRefElem, classType(ClassId{1}), TempId{0},
                                        {Operand::frame(FrameVarId{0}), index}),
                            effect(Op::Ret)};
    ASSERT_EQ(errors(f.d), "");
    sub.blocks[0].instrs.insert(
        sub.blocks[0].instrs.end() - 1,
        effect(Op::StoreRefElem, {Operand::frame(FrameVarId{0}), index, value}));
    EXPECT_FALSE(errors(f.d).empty());
    Fixture mutableBinding;
    const auto readonly = mutableBinding.refFunction(Direction::ConstRef);
    const auto mutableFn = mutableBinding.refFunction(Direction::Ref);
    auto& caller = mutableBinding.d.subroutines[readonly.index()];
    caller.numTemps = 1;
    caller.blocks[0].instrs = {
        instruction(Op::Fload, classRefType(ClassId{1}, true), TempId{0},
                    {Operand::frame(FrameVarId{0})}),
        effect(Op::Call, {Operand::subroutine(mutableFn), Operand::temp(TempId{0})}),
        effect(Op::Ret)};
    EXPECT_FALSE(errors(mutableBinding.d).empty());
}

TEST(ClassSir, ImplicitReceiverCannotBeReboundByStoresReferencesOrArrayCopyback) {
    for (const bool readonly : {false, true}) {
        Fixture f;
        f.ctor().numTemps = 1;
        f.ctor().blocks[0].instrs.insert(f.ctor().blocks[0].instrs.begin(),
                                         instruction(Op::RefMake,
                                                     classRefType(ClassId{1}, readonly), TempId{0},
                                                     {Operand::frame(FrameVarId{0})}));
        EXPECT_EQ(errors(f.d).empty(), readonly) << errors(f.d);
    }
    Fixture store;
    const auto null = store.constant(classType(ClassId{1}));
    store.ctor().blocks[0].instrs.insert(store.ctor().blocks[0].instrs.begin(),
                                         effect(Op::Fstore, {Operand::frame(FrameVarId{0}), null}));
    EXPECT_FALSE(errors(store.d).empty());
    Fixture output;
    Subroutine helper;
    helper.name = "top.output";
    helper.automatic = true;
    helper.loc = {0, 1, 1};
    helper.params = {{"array", Direction::Output, classType(ClassId{1}), kNone, FrameVarId{0}}};
    FrameVar array;
    array.type = classType(ClassId{1});
    array.dims = {{0, 0}};
    helper.frame = {array};
    helper.blocks.resize(1);
    helper.blocks[0].instrs = {effect(Op::Ret)};
    const SubroutineId id{static_cast<std::uint32_t>(output.d.subroutines.size())};
    output.d.subroutines.push_back(std::move(helper));
    output.ctor().blocks[0].instrs.insert(
        output.ctor().blocks[0].instrs.begin(),
        effect(Op::Call, {Operand::subroutine(id), Operand::frame(FrameVarId{0})}));
    EXPECT_FALSE(errors(output.d).empty());
}

TEST(ClassSir, OrdinaryMethodsAndProcessBodiesCannotCreateConstructorPrivileges) {
    for (const auto op :
         {Op::ObjectStageBegin, Op::ObjectStageBody, Op::ObjectStageEnd, Op::ObjectBaseInit}) {
        Fixture process;
        process.emit(op);
        EXPECT_FALSE(errors(process.d).empty());
        Fixture method;
        auto& body =
            method.d.subroutines[method.d.classes[0].virtualMethods[0].index()].blocks[0].instrs;
        body.insert(body.begin(), effect(op));
        EXPECT_FALSE(errors(method.d).empty());
    }
    Fixture f;
    f.emit(Op::ObjectInit, voidType(),
           {Operand::classField({ClassId{1}, 0}), f.constant(f.scalar)});
    EXPECT_FALSE(errors(f.d).empty());
}

TEST(ClassSir, ValueAndMetadataInstructionKindsCannotManufactureClassHandles) {
    for (const auto op : {Op::Syscall, Op::Builtin}) {
        Fixture f;
        f.emit(op, classType(ClassId{1}), {Operand::str(op == Op::Syscall ? "$time" : "class")});
        EXPECT_FALSE(errors(f.d).empty());
    }
    // The same two instructions in a form their own rules accept (a name
    // of systasks.def with the operands it reads): the result type alone is
    // what the verifier rejects, and it says so.
    {
        Fixture time;
        time.emit(Op::Syscall, classType(ClassId{1}),
                  {Operand::str("$time"), time.constant(u2(64), 1)});
        EXPECT_NE(errors(time.d).find("instruction cannot manufacture a class handle"),
                  std::string::npos)
            << errors(time.d);
        Fixture length;
        length.emit(Op::Builtin, classType(ClassId{1}),
                    {Operand::str("len"), length.constant(Type{TypeKind::String, 0})});
        EXPECT_NE(errors(length.d).find("instruction cannot manufacture a class handle"),
                  std::string::npos)
            << errors(length.d);
    }
    Fixture metadata;
    metadata.emit(Op::Syscall, voidType(),
                  {Operand::str("$display"), Operand::classRow(ClassId{1})});
    EXPECT_FALSE(errors(metadata.d).empty());
    Fixture flags;
    const auto value = flags.constant(classType(ClassId{1}));
    flags.emit(Op::ObjectId, u2(64), {value});
    flags.d.processes[0].blocks[0].instrs[0].operands[0].member = 1;
    EXPECT_FALSE(errors(flags.d).empty());
    Fixture unknown;
    unknown.emit(static_cast<Op>(255), u2(1));
    EXPECT_FALSE(errors(unknown.d).empty());
}

TEST(ClassSir, InterfaceDiamondsAndDeepReverseIdInheritanceRemainIterative) {
    Fixture diamond;
    diamond.d.classes.resize(8);
    for (unsigned i = 5; i < 8; ++i) {
        diamond.d.classes[i].name = "Interface" + std::to_string(i);
        diamond.d.classes[i].interfaceClass = true;
        diamond.d.classes[i].virtualMethods = {SubroutineId{kNone}};
    }
    diamond.d.classes[2].interfaces = {ClassId{5}, ClassId{6}};
    diamond.d.classes[5].interfaces = {ClassId{7}};
    diamond.d.classes[6].interfaces = {ClassId{7}};
    ASSERT_EQ(errors(diamond.d), "");
    EXPECT_TRUE(validateClasses(diamond.d).assignable(ClassId{0}, ClassId{7}));
    Design d;
    d.sources = {"chain.sv"};
    d.instances = {{"top", "top", kNone}};
    d.classes.resize(512);
    for (std::uint32_t i = 0; i < d.classes.size(); ++i) {
        auto& type = d.classes[i];
        type.name = "Class" + std::to_string(i);
        if (i + 1 < d.classes.size()) type.base = ClassId{i + 1};
        type.constructor = SubroutineId{i};
        Subroutine sub;
        sub.name = "ctor" + std::to_string(i);
        sub.automatic = true;
        sub.loc = {0, 1, 1};
        sub.classRole = ClassRole::Constructor;
        sub.classOwner = ClassId{i};
        sub.params = {{"this", Direction::Input, classType(ClassId{i}), kNone, FrameVarId{0}}};
        sub.frame = {{"this", classType(ClassId{i})}};
        sub.blocks.resize(1);
        auto& code = sub.blocks[0].instrs;
        if (type.base != kNone) code.push_back(effect(Op::ObjectBaseInit));
        code.push_back(effect(Op::ObjectStageBegin));
        code.push_back(effect(Op::ObjectStageBody));
        code.push_back(effect(Op::ObjectStageEnd));
        code.push_back(effect(Op::Ret));
        d.subroutines.push_back(std::move(sub));
    }
    EXPECT_EQ(errors(d), "");
    EXPECT_TRUE(validateClasses(d).assignable(ClassId{0}, ClassId{511}));
}

TEST(ClassSir, TextDumpExposesStaticViewsFieldOwnersStagesAndVirtualBindings) {
    Fixture f;
    f.initialize(1, 0, true);
    const auto receiver = f.emit(Op::ObjectNew, classType(ClassId{0}));
    f.emit(Op::ObjectCall, u2(64), {Operand::virtualSlot(VirtualSlotId{0}), receiver});
    f.emit(Op::ObjectRead, f.scalar, {Operand::classField({ClassId{1}, 0}), receiver});
    ASSERT_EQ(errors(f.d), "");
    const auto text = toText(f.d);
    for (const std::string part :
         {"class !c0 \"Derived\" scope=0 base=!c1", "implements !c2",
          "field 0 \"value\" : s4<32> const initializer", "virtual !v0 -> @",
          "virtual !v0 \"value\" owner=!c1", "class=!c1 constructor", "object.stage.begin",
          "object.init !c1.field0", "object.read s4<32> !c1.field0", "object.call i2<64> !v0"})
        EXPECT_NE(text.find(part), std::string::npos) << part << '\n' << text;
}

TEST(ClassSir, ClassIngressDetectionFindsTypeAndOperandMetadataWithoutDescriptors) {
    Fixture f;
    f.d.classes.clear();
    f.d.virtualSlots.clear();
    EXPECT_TRUE(hasClassMetadata(f.d));
    EXPECT_FALSE(errors(f.d).empty());
    Design empty;
    EXPECT_FALSE(hasClassMetadata(empty));
    empty.sources = {"bad.sv"};
    empty.instances = {{"top", "top", kNone}};
    Process p;
    p.name = "top.initial";
    p.loc = {0, 1, 1};
    p.numTemps = 1;
    p.blocks.resize(1);
    p.blocks[0].instrs = {instruction(Op::ObjectNew, classType(ClassId{0}), TempId{0}),
                          effect(Op::Ret)};
    empty.processes.push_back(std::move(p));
    EXPECT_TRUE(hasClassMetadata(empty));
    EXPECT_FALSE(errors(empty).empty());
}

TEST(ClassSir, GuardFrameAliasesPreserveImplicitReceiverRights) {
    Fixture f;
    const auto owner = f.d.classes[1].virtualMethods[0];
    Subroutine guard;
    guard.name = "top.guard";
    guard.kind = SubroutineKind::Guard;
    guard.returnType = u2(1);
    guard.frameOf = Owner::of(owner);
    guard.loc = {0, 1, 1};
    guard.numTemps = 2;
    guard.blocks.resize(1);
    guard.blocks[0].instrs = {
        instruction(Op::Fload, classType(ClassId{1}), TempId{0}, {Operand::frame(FrameVarId{0})}),
        instruction(Op::Truth, u2(1), TempId{1}, {Operand::temp(TempId{0})}),
        effect(Op::Ret, {Operand::temp(TempId{1})})};
    const SubroutineId id{static_cast<std::uint32_t>(f.d.subroutines.size())};
    f.d.subroutines.push_back(std::move(guard));
    ASSERT_EQ(errors(f.d), "");
    const auto checked = validateClasses(f.d);
    ASSERT_EQ(checked.receivers(Owner::of(id)).size(), 1U);
    EXPECT_EQ(checked.receivers(Owner::of(id))[0], FrameVarId{0});
    const auto null = f.constant(classType(ClassId{1}));
    auto& code = f.d.subroutines[id.index()].blocks[0].instrs;
    code.insert(code.begin(), effect(Op::Fstore, {Operand::frame(FrameVarId{0}), null}));
    EXPECT_FALSE(errors(f.d).empty());
}

TEST(ClassSir, ForkCapturesRetainReceiverRightsThroughTheLexicalOwnershipGraph) {
    Fixture f;
    const auto owner = f.d.classes[1].virtualMethods[0];
    auto& method = f.d.subroutines[owner.index()];
    method.frame[0].home = FrameHome::Scoped;
    method.frame[0].activationScope = ActivationScopeId{0};
    method.activation.root = ActivationScopeId{0};
    method.activation.scopes = {{kNone, {FrameVarId{0}}}};
    method.blocks.resize(2);
    method.blocks[0].instrs = {
        effect(Op::Fork, {Operand::process(ProcessId{1}), Operand::str("join_none"),
                          Operand::block(BlockId{1})})};
    method.blocks[1].instrs = {effect(Op::Ret, {f.constant(u2(64), 7)})};
    Process child;
    child.name = "top.child";
    child.kind = ProcessKind::General;
    child.loc = {0, 1, 1};
    child.parent = Owner::of(owner);
    child.frame = {method.frame[0]};
    child.frame[0].home = FrameHome::Capture;
    child.frame[0].activationScope = kNone;
    child.frame[0].captureSource = FrameVarId{0};
    child.frame[0].readonly = true;
    child.activation.extents = {ActivationScopeId{0}};
    child.blocks.resize(1);
    child.numTemps = 1;
    child.blocks[0].instrs = {
        instruction(Op::Fload, classType(ClassId{1}), TempId{0}, {Operand::frame(FrameVarId{0})}),
        effect(Op::Ret)};
    f.d.processes.push_back(std::move(child));
    ASSERT_EQ(errors(f.d), "");
    const auto checked = validateClasses(f.d);
    ASSERT_EQ(checked.receivers(Owner::of(ProcessId{1})).size(), 1U);
    const auto null = f.constant(classType(ClassId{1}));
    auto& code = f.d.processes[1].blocks[0].instrs;
    code.insert(code.begin(), effect(Op::Fstore, {Operand::frame(FrameVarId{0}), null}));
    EXPECT_FALSE(errors(f.d).empty());
}

}  // namespace

// SIR_SPEC.md 5.11: a class with a rand field, its hidden mode fields and a
// constraint set; the expression table, the instruction, the verifier's
// checks and the text form (optional fields written only when set).
namespace {
struct RandomFixture : Fixture {
    ConstraintExprId row(ConstraintExpr e) {
        const ConstraintExprId id{static_cast<std::uint32_t>(d.constraintExprs.size())};
        d.constraintExprs.push_back(std::move(e));
        return id;
    }
    ConstId value(Type type, std::uint64_t v) {
        Constant c;
        c.type = type;
        c.aWords = {v};
        if (isFourState(type)) c.bWords = {0};
        const ConstId id{static_cast<std::uint32_t>(d.constants.size())};
        d.constants.push_back(std::move(c));
        return id;
    }
    RandomFixture() : Fixture(u2(8)) {
        auto& cls = d.classes[4];  // "Other": rand byte, then the two mode fields.
        cls.fields = {{"count", u2(8)}, {"$rand_mode", u2(1)}, {"$constraint_mode", u2(1)}};
        cls.fields[0].random = true;
        ConstraintExpr count;
        count.kind = ConstraintExpr::Kind::Random;
        count.type = u2(8);
        count.path = {{ClassId{4}, 0}};
        const auto variable = row(count);
        ConstraintExpr limit;
        limit.kind = ConstraintExpr::Kind::Constant;
        limit.type = u2(8);
        limit.constant = value(u2(8), 10);
        const auto ten = row(limit);
        ConstraintExpr less;
        less.kind = ConstraintExpr::Kind::Operation;
        less.type = u2(1);
        less.op = ConstraintOp::Lt;
        less.operands = {variable, ten};
        const auto condition = row(less);
        ConstraintSet set;
        set.owner = ClassId{4};
        set.randModeField = 1;
        set.constraintModeField = 2;
        set.variables = {0};
        set.blocks = {{"small", 0, {{condition}}}};
        d.constraintSets.push_back(set);
        cls.constraints = ConstraintSetId{0};
        d.slots.push_back({"top.other", classType(ClassId{4})});
        d.processes[0].writes.push_back({SlotId{2}});
    }
    void randomize(std::vector<Operand> extra = {}) {
        const auto handle = emit(Op::Load, classType(ClassId{4}), {Operand::slot(SlotId{2})});
        std::vector<Operand> ops{Operand::constraintSet(kNone), handle};
        ops.insert(ops.end(), extra.begin(), extra.end());
        emit(Op::Randomize, s2(32), std::move(ops));
    }
};
}  // namespace

TEST(ClassSir, ConstraintSetsVerifyAndRoundTrip) {
    RandomFixture f;
    f.randomize();
    EXPECT_EQ(errors(f.d), "");
    const auto verified = verifyDesign(std::move(f.d));
    if (!verified.verified) FAIL() << "constraint fixture did not verify";
    const auto text = print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize constraint fixture";
    EXPECT_NE(text->find("constraintSets="), std::string::npos);
    EXPECT_NE(text->find("random=true"), std::string::npos);
    const auto parsed = parse1(*text);
    if (!parsed.verified) FAIL() << "cannot read back constraint fixture";
    const auto& design = parsed.verified->design();
    ASSERT_EQ(design.constraintSets.size(), 1U);
    EXPECT_EQ(design.constraintSets[0].blocks[0].name, "small");
    EXPECT_TRUE(design.classes[4].fields[0].random);
    EXPECT_EQ(print1(*parsed.verified), text);
}

// Without randomization the optional fields are not written, so no
// existing document changes (SIR_SPEC.md 1).
TEST(ClassSir, DesignsWithoutRandomizationWriteNoConstraintFields) {
    Fixture f;
    const auto verified = verifyDesign(std::move(f.d));
    if (!verified.verified) FAIL() << "constraint fixture did not verify";
    const auto text = print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize constraint fixture";
    for (const auto* field : {"constraintExprs=", "constraintSets=", "random=", "constraints="})
        EXPECT_EQ(text->find(field), std::string::npos) << field;
}

TEST(ClassSir, ConstraintTablesRejectMalformedRows) {
    {
        RandomFixture f;
        ConstraintExpr snapshot;
        snapshot.kind = ConstraintExpr::Kind::Operation;
        snapshot.op = ConstraintOp::CheckedState;
        snapshot.type = u2(8);
        snapshot.operands = {ConstraintExprId{0}, ConstraintExprId{1}};
        const auto id = f.row(snapshot);
        EXPECT_NE(errors(f.d).find("u2<1> validity"), std::string::npos);
        f.d.constraintExprs[id.index()].operands[1] = ConstraintExprId{2};
        EXPECT_EQ(errors(f.d), "");
        f.d.constraintExprs[id.index()].type = u2(2);
        EXPECT_NE(errors(f.d).find("typed value"), std::string::npos);
    }
    {
        RandomFixture f;  // An operand that is not an earlier row.
        f.d.constraintExprs[2].operands[1] = ConstraintExprId{5};
        EXPECT_NE(errors(f.d).find("earlier rows"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // A comparison of two widths.
        f.d.constraintExprs[1].type = u2(16);
        f.d.constants.back().type = u2(16);
        EXPECT_NE(errors(f.d).find("comparison"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // A random variable that is not rand.
        f.d.classes[4].fields[0].random = false;
        f.d.constraintSets[0].variables.clear();
        EXPECT_NE(errors(f.d).find("rand field"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // A mode field one bit too wide.
        f.d.classes[4].fields[1].type = u2(2);
        EXPECT_NE(errors(f.d).find("mode fields"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // An item that is not a condition.
        f.d.constraintSets[0].blocks[0].items[0].expr = ConstraintExprId{0};
        EXPECT_NE(errors(f.d).find("condition row"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // Domains of another count than the variables.
        f.d.constraintSets[0].domains = {ConstraintExprId{2}, ConstraintExprId{2}};
        EXPECT_NE(errors(f.d).find("one entry per random variable"), std::string::npos)
            << errors(f.d);
    }
    {
        RandomFixture f;  // A domain that is not a condition.
        f.d.constraintSets[0].domains = {ConstraintExprId{0}};
        EXPECT_NE(errors(f.d).find("domain needs a condition row"), std::string::npos)
            << errors(f.d);
    }
    {
        RandomFixture f;  // Variable types in a class's set.
        f.d.constraintSets[0].variableTypes = {u2(8)};
        EXPECT_NE(errors(f.d).find("variable types belong to a variable set"), std::string::npos)
            << errors(f.d);
    }
    {
        RandomFixture f;  // A class naming another set.
        f.d.classes[1].constraints = ConstraintSetId{0};
        EXPECT_NE(errors(f.d).find("constraint set must name it"), std::string::npos)
            << errors(f.d);
    }
}

// The rows and fields of the forms of 2026-12-25 (SIR_SPEC.md 5.11): each
// table is right before the one change that the verifier must find.
TEST(ClassSir, MoreFormsOfConstraintsRejectMalformedTables) {
    using Kind = ConstraintExpr::Kind;
    struct Forms : RandomFixture {
        ConstraintExprId operation(ConstraintOp op, std::vector<ConstraintExprId> operands) {
            ConstraintExpr e;
            e.kind = Kind::Operation;
            e.type = u2(1);
            e.op = op;
            e.operands = std::move(operands);
            return row(e);
        }
        Forms() {
            TypeEntry array;
            array.kind = TypeEntryKind::DynArray;
            array.value = u2(8);
            d.types.push_back(array);
            d.classes[4].fields.push_back({"items", dynarrayType(TypeId{0})});
        }
        ConstraintItem& item() { return d.constraintSets[0].blocks[0].items[0]; }
        void expect(bool valid, const char* text) const {
            const auto found = errors(d);
            if (valid)
                EXPECT_EQ(found, "");
            else
                EXPECT_NE(found.find(text), std::string::npos) << found;
        }
    };
    const auto reduction = [](Forms& f, std::uint32_t loop) {
        ConstraintExpr index;
        index.kind = Kind::Loop;
        index.type = s2(32);
        index.index = loop;
        ConstraintExpr element;
        element.kind = Kind::Element;
        element.type = u2(8);
        element.path = {{ClassId{4}, 3}};
        element.operands = {f.row(index)};
        ConstraintExpr sum;
        sum.kind = Kind::Reduce;
        sum.type = u2(8);
        sum.op = ConstraintOp::Add;
        sum.path = element.path;
        sum.operands = {f.row(element)};
        const auto id = f.row(sum);
        f.item().expr = f.operation(ConstraintOp::Lt, {id, ConstraintExprId{1}});
        return id;
    };
    for (const auto op : {ConstraintOp::Add, ConstraintOp::Mul, ConstraintOp::And, ConstraintOp::Or,
                          ConstraintOp::Xor, ConstraintOp::Sub, ConstraintOp::BoolAnd}) {
        Forms f;
        f.d.constraintExprs[reduction(f, 0).index()].op = op;
        f.expect(op != ConstraintOp::Sub && op != ConstraintOp::BoolAnd, "a reduction needs");
    }
    {
        Forms f;  // Its operand has another type.
        f.d.constraintExprs[reduction(f, 0).index()].type = s2(8);
        f.expect(false, "a reduction needs");
    }
    {
        Forms f;  // It takes one operand of its elements.
        f.d.constraintExprs[reduction(f, 0).index()].operands.push_back(ConstraintExprId{1});
        f.expect(false, "a reduction needs");
    }
    {
        Forms f;  // The loop of the operand is not the reduction's.
        reduction(f, 1);
        f.expect(false, "a loop variable needs a loop");
    }
    {
        Forms f;  // The number leaves one out.
        f.d.constraintExprs[reduction(f, 1).index()].index = 1;
        f.expect(false, "follows those of the loops");
    }
    for (const std::uint32_t guards : {0U, 1U, 2U}) {
        for (const bool soft : {true, false}) {
            Forms f;
            f.item().expr =
                f.operation(ConstraintOp::Implies, {ConstraintExprId{2}, ConstraintExprId{2}});
            f.item().soft = soft;
            f.item().guards = guards;
            f.expect(guards == 0 || (guards == 1 && soft), "are implications around it");
        }
    }
    {
        Forms f;  // disable soft x, then of a constant, then a soft one.
        f.item().disables = ConstraintExprId{0};
        f.expect(true, "");
        f.item().soft = true;
        f.expect(false, "disable soft names");
        f.item().soft = false;
        f.item().disables = ConstraintExprId{1};
        f.expect(false, "disable soft names");
    }
    const auto distribution = [](Forms& f, std::vector<std::uint32_t> spread, bool constant) {
        std::vector<ConstraintExprId> operands{ConstraintExprId{0}};
        const ConstraintExprId bound{constant ? 1U : 0U};
        for (std::size_t k = 0; k < spread.size(); ++k)
            operands.insert(operands.end(), {bound, bound, ConstraintExprId{1}});
        f.item().expr = f.operation(ConstraintOp::Dist, std::move(operands));
        f.d.constraintExprs.back().spread.assign(spread.begin(), spread.end());
    };
    for (const bool constant : {true, false})
        for (const auto& [spread, valid] : std::vector<std::pair<std::vector<std::uint32_t>, bool>>{
                 {{0, 1}, true}, {{0, 2}, constant}, {{2, 2}, false}, {{0, 3}, false}}) {
            Forms f;
            distribution(f, spread, constant);
            f.expect(valid, "dist needs a subject");
        }
    for (const auto type : {u2(1), u2(2), u4(1)}) {
        Forms f;  // The mode of a static block.
        f.d.constraintSets[0].blocks[0].offSlot =
            SlotId{static_cast<std::uint32_t>(f.d.slots.size())};
        f.d.slots.push_back({"top.off", type});
        f.expect(type == u2(1), "static");
    }
}

// The history of a randc variable (18.4.2): in the hidden field up to eight
// bits, and else in the one element of a queue.
TEST(ClassSir, CyclicHistoriesHaveTheSizeOfTheirVariable) {
    const auto cyclic = [](std::uint32_t width, std::uint32_t element) {
        RandomFixture f;
        auto& cls = f.d.classes[4];
        cls.fields[0].type = u2(width);
        f.d.constraintSets[0].blocks.clear();
        f.d.constraintExprs.clear();
        auto history = u2(512);
        if (element != 0) {
            TypeEntry row;
            row.kind = TypeEntryKind::Queue;
            row.value = u2(element);
            history = queueType(TypeId{static_cast<std::uint32_t>(f.d.types.size())});
            f.d.types.push_back(row);
        }
        cls.fields.push_back({"$randc.0", history});
        cls.fields.push_back({"$randc.constraints.0", Type{TypeKind::String, 0}});
        f.d.constraintSets[0].cycleStorage = {3};
        return errors(f.d);
    };
    EXPECT_EQ(cyclic(8, 0), "");
    EXPECT_EQ(cyclic(9, 1024), "");
    EXPECT_EQ(cyclic(16, 131072), "");
    for (const auto& [width, element] : {std::pair{9U, 0U}, {8U, 512U}, {9U, 512U}, {17U, 262144U}})
        EXPECT_NE(cyclic(width, element).find("history field"), std::string::npos)
            << width << ' ' << element << ": " << cyclic(width, element);
}

// The calls of functions (18.5.11; SIR_SPEC.md 5.11): each table is right
// before the one change that the verifier must find.
TEST(ClassSir, CallsInConstraintsNeedAFunctionOfTheirTypes) {
    struct Calls {
        RandomFixture f;
        ConstraintExprId object{0}, call{0}, item{0};
        SubroutineId function{0};
        Calls() {
            ConstraintExpr self;
            self.kind = ConstraintExpr::Kind::Field;
            self.type = classType(ClassId{4});
            object = f.row(self);
            Subroutine made;
            made.name = "Other.$constraint";
            made.kind = SubroutineKind::Function;
            made.automatic = true;
            made.returnType = u2(8);
            made.loc = {0, 1, 1};
            made.classOwner = ClassId{4};
            made.classRole = ClassRole::Method;
            made.params = {{"this", Direction::Input, classType(ClassId{4}), kNone, FrameVarId{0}},
                           {"$input1", Direction::Input, u2(8), kNone, FrameVarId{1}}};
            made.frame = {{"this", classType(ClassId{4})}, {"$input1", u2(8)}};
            made.blocks.resize(1);
            made.blocks[0].instrs = {effect(Op::Ret, {f.constant(u2(8), 7)})};
            function = SubroutineId{static_cast<std::uint32_t>(f.d.subroutines.size())};
            f.d.subroutines.push_back(std::move(made));
            ConstraintExpr e;
            e.kind = ConstraintExpr::Kind::Call;
            e.type = u2(8);
            e.operands = {object, ConstraintExprId{0}};
            e.subroutine = function;
            call = f.row(e);
            ConstraintExpr equal;
            equal.kind = ConstraintExpr::Kind::Operation;
            equal.type = u2(1);
            equal.op = ConstraintOp::Eq;
            equal.operands = {ConstraintExprId{0}, call};
            item = f.row(equal);
            f.d.constraintSets[0].blocks[0].items = {{item}};
        }
        ConstraintExpr& row(ConstraintExprId id) { return f.d.constraintExprs[id.index()]; }
        Subroutine& made() { return f.d.subroutines[function.index()]; }
    };
    {
        Calls c;
        ASSERT_EQ(errors(c.f.d), "");
        const auto verified = verifyDesign(std::move(c.f.d));
        if (!verified.verified) FAIL() << "the call did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the call";
        EXPECT_NE(text->find("subroutine="), std::string::npos);
    }
    const auto broken = [](const char* message, auto change) {
        Calls c;
        change(c);
        const auto found = errors(c.f.d);
        EXPECT_NE(found.find(message), std::string::npos) << message << "\n" << found;
    };
    const char* types = "a call needs a function of its type whose inputs are its operands";
    broken("a call needs a function", [](Calls& c) { c.row(c.call).subroutine = kNone; });
    broken(types, [](Calls& c) { c.made().returnType = u2(9); });
    broken(types, [](Calls& c) { c.made().kind = SubroutineKind::Task; });
    broken(types, [](Calls& c) { c.row(c.call).operands.pop_back(); });
    broken(types, [](Calls& c) { c.made().params[1].type = u2(9); });
    broken(types, [](Calls& c) { c.made().params[1].dir = Direction::Output; });
    broken("only a call has a function", [](Calls& c) { c.row(c.item).subroutine = c.function; });
    broken("only a call has operands that are not integral",
           [](Calls& c) { c.row(c.item).operands[1] = c.object; });
    broken("the object of a block has a class type",
           [](Calls& c) { c.row(c.object).type = u2(8); });
    broken("the object of a block has a class of the block's", [](Calls& c) {
        c.row(c.object).type = classType(ClassId{1});
        c.made().params[0].type = c.made().frame[0].type = classType(ClassId{1});
        c.made().classOwner = ClassId{1};
    });
    broken("needs an integral type", [](Calls& c) { c.row(c.call).type = Type(TypeKind::Real); });
}

// Random arrays of any shape (18.4, 18.5.7; SIR_SPEC.md 5.11): the indices of a
// place, the loops around an item, and the history of each element.
TEST(ClassSir, PlacesInRandomArraysNeedTheirIndicesAndLoops) {
    using Kind = ConstraintExpr::Kind;
    struct Arrays : RandomFixture {
        static ClassFieldId at(std::uint32_t field) { return {ClassId{4}, field}; }
        TypeId type(TypeEntryKind kind, Type value, std::vector<Type> keys = {}) {
            TypeEntry entry;
            entry.kind = kind;
            entry.value = value;
            // The text of a key, as every associative type of one key gives it.
            for (const auto& key : keys) {
                PatternLayout text;
                if (key.kind == TypeKind::String) text.kind = PatternLayout::Kind::String;
                text.value = key;
                entry.keyLayout = PatternId{static_cast<std::uint32_t>(d.patterns.size())};
                d.patterns.push_back(std::move(text));
            }
            entry.keyParts = std::move(keys);
            d.types.push_back(std::move(entry));
            return TypeId{static_cast<std::uint32_t>(d.types.size() - 1)};
        }
        ConstraintExprId number(std::uint64_t v) {
            ConstraintExpr e;
            e.kind = Kind::Constant;
            e.type = s2(32);
            e.constant = value(s2(32), v);
            return row(e);
        }
        ConstraintExprId loop(std::uint32_t index, Type of = s2(32)) {
            ConstraintExpr e;
            e.kind = Kind::Loop;
            e.type = of;
            e.index = index;
            return row(e);
        }
        ConstraintExprId place(Kind kind, std::vector<ClassFieldId> path,
                               std::vector<ConstraintExprId> operands,
                               std::vector<std::uint32_t> selects = {}) {
            ConstraintExpr e;
            e.kind = kind;
            e.type = u2(8);
            e.path = std::move(path);
            e.operands = std::move(operands);
            e.selects = std::move(selects);
            return row(e);
        }
        ConstraintExprId below(ConstraintExprId place) {
            ConstraintExpr e;
            e.kind = Kind::Operation;
            e.type = u2(1);
            e.op = ConstraintOp::Lt;
            e.operands = {place, ConstraintExprId{1}};
            return row(e);
        }
        const Type string{TypeKind::String, 0};
        ConstraintExprId grid{0}, name{0}, kid{0}, first{0}, second{0}, key{0}, three{0};
        Arrays() {
            auto& cls = d.classes[4];
            const auto add = [&](const char* field, Type of, std::vector<ArrayDim> dims = {}) {
                cls.fields.push_back({field, of, std::move(dims)});
                cls.fields.back().random = true;
            };
            add("grid", u2(8), {{1, 0}, {-1, 1}});
            add("names", assocType(type(TypeEntryKind::Assoc, u2(8), {string})));
            add("kids", classType(ClassId{4}), {{0, 1}});
            cls.fields[1].type = u2(4);
            auto& set = d.constraintSets[0];
            set.variables = {0, 3, 4, 5};
            first = loop(0);
            second = loop(1);
            key = loop(0, string);
            grid = place(Kind::Element, {at(3)}, {first, second});
            name = place(Kind::Element, {at(4)}, {key});
            kid = place(Kind::Random, {at(5), at(0)}, {first}, {1, 0});
            const auto two = number(2);
            three = number(3);
            auto& items = set.blocks[0].items;
            items.push_back({below(grid)});
            items.back().loops = {{{}, two}, {{}, three}};
            items.push_back({below(name)});
            items.back().loops = {{{at(4)}}};
            items.push_back({below(kid)});
            items.back().loops = {{{at(5)}}};
        }
        ConstraintExpr& of(ConstraintExprId id) { return d.constraintExprs[id.index()]; }
        ConstraintSet& set() { return d.constraintSets[0]; }
        std::vector<ConstraintItem>& items() { return set().blocks[0].items; }
        ClassField& field(std::uint32_t k) { return d.classes[4].fields[k]; }
        // The history of a variable: its sets and the text of its constraints.
        void cycle(std::size_t variable, Type sets, Type text, const std::vector<ArrayDim>& dims) {
            auto& fields = d.classes[4].fields;
            set().cycleStorage.assign(set().variables.size(), kNone);
            set().cycleStorage[variable] = static_cast<std::uint32_t>(fields.size());
            const auto suffix = std::to_string(set().variables[variable]);
            fields.push_back({"$randc." + suffix, sets, dims});
            fields.push_back({"$randc.constraints." + suffix, text, dims});
        }
    };
    const auto right = [](auto change) {
        Arrays a;
        change(a);
        EXPECT_EQ(errors(a.d), "");
        const auto verified = verifyDesign(std::move(a.d));
        if (!verified.verified) FAIL() << "the arrays did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the arrays";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back the arrays";
        EXPECT_EQ(print1(*parsed.verified), text);
    };
    const auto broken = [](const char* message, auto change) {
        Arrays a;
        change(a);
        const auto found = errors(a.d);
        EXPECT_NE(found.find(message), std::string::npos) << message << "\n" << found;
    };
    right([](Arrays&) {});
    // The indices.
    const char* element = "an element needs a path to an array of its type and an index for each";
    broken(element, [](Arrays& a) { a.of(a.grid).operands.pop_back(); });
    broken(element, [](Arrays& a) { a.of(a.grid).operands[1] = a.key; });
    broken(element, [](Arrays& a) { a.of(a.grid).type = u2(9); });
    broken(element, [](Arrays& a) { a.of(a.name).operands[0] = a.first; });
    broken(element, [](Arrays& a) { a.of(a.name).path = {Arrays::at(0)}; });
    const char* random = "a random variable needs a path to a rand field of its type";
    broken(random, [](Arrays& a) { a.of(a.kid).selects = {0, 0}; });
    broken(random, [](Arrays& a) { a.of(a.kid).selects = {1}; });
    broken(random, [](Arrays& a) { a.of(a.kid).selects = {}; });
    broken(random, [](Arrays& a) { a.of(a.kid).operands.push_back(a.first); });
    broken(random, [](Arrays& a) { a.field(5).random = false; });
    broken("only a place in the object tree has indices on its path",
           [](Arrays& a) { a.of(ConstraintExprId{2}).selects = {1, 1}; });
    // The loops.
    const char* loop = "a loop needs a path to an array or a count of type int";
    broken(loop, [](Arrays& a) { a.items()[1].loops[0].path = {Arrays::at(3)}; });
    broken(loop, [](Arrays& a) { a.items()[3].loops[0].path = {Arrays::at(0)}; });
    broken(loop, [](Arrays& a) { a.items()[2].loops = {{{Arrays::at(3)}}}; });
    broken(loop, [](Arrays& a) { a.items()[1].loops[0].count = ConstraintExprId{1}; });
    broken(loop, [](Arrays& a) { a.items()[3].loops[0].count = a.three; });
    broken(loop, [](Arrays& a) { a.items()[1].loops[0].count = kNone; });
    const char* variable = "a loop variable needs a loop of its type around its item";
    broken(variable, [](Arrays& a) { a.items()[1].loops.pop_back(); });
    broken(variable, [](Arrays& a) { a.items()[2].loops[0].path = {Arrays::at(5)}; });
    broken(variable, [](Arrays& a) { a.items()[3].loops[0].path = {Arrays::at(4)}; });
    broken(variable, [](Arrays& a) { a.items()[1].loops[1].count = a.second; });
    right([](Arrays& a) { a.items()[1].loops[1].count = a.first; });
    // The named values of an array of enumerations are of each element.
    right(
        [](Arrays& a) { a.set().domains = {kNone, a.items()[1].expr, a.items()[2].expr, kNone}; });
    broken(variable, [](Arrays& a) { a.set().domains = {kNone, a.items()[2].expr, kNone, kNone}; });
    // The order of elements at constant indices.
    const auto order = [](Arrays& a, ConstraintExprId row, ConstraintExprId column) {
        const auto before = a.place(Kind::Element, {Arrays::at(3)}, {row, column});
        a.set().orders = {{before, ConstraintExprId{0}}};
    };
    right([&](Arrays& a) { order(a, a.three, a.three); });
    broken("solve before names random-variable rows",
           [&](Arrays& a) { order(a, a.three, a.first); });
    broken("circular solve-before ordering", [&](Arrays& a) {
        order(a, a.three, a.number(1));
        const auto again = a.place(Kind::Element, {Arrays::at(3)}, {a.number(3), a.number(1)});
        a.set().orders.push_back({ConstraintExprId{0}, again});
    });
    right([&](Arrays& a) {
        order(a, a.three, a.number(1));
        const auto other = a.place(Kind::Element, {Arrays::at(3)}, {a.three, a.number(0)});
        a.set().orders.push_back({ConstraintExprId{0}, other});
    });
    // What can be random.
    const char* what = "a rand field must be integral or a class handle, or an array";
    broken(what, [](Arrays& a) { a.field(3).type = Type(TypeKind::Real); });
    broken(what, [](Arrays& a) { a.field(4).dims = {{0, 1}}; });
    broken(what, [](Arrays& a) {
        a.d.types[a.field(4).type.detail.index()].value =
            queueType(a.type(TypeEntryKind::Queue, u2(8)));
    });
    broken(what, [](Arrays& a) {
        a.d.types[a.field(4).type.detail.index()].keyParts = {Arrays{}.string, u2(8)};
    });
    // The histories of cyclic elements.
    const std::vector<ArrayDim> dims{{1, 0}, {-1, 1}};
    right([&](Arrays& a) { a.cycle(1, u2(512), a.string, dims); });
    right([](Arrays& a) {
        a.cycle(2, assocType(a.type(TypeEntryKind::Assoc, u2(512), {a.string})),
                assocType(a.type(TypeEntryKind::Assoc, a.string, {a.string})), {});
    });
    const char* history = "invalid cyclic variable or history field";
    broken(history, [&](Arrays& a) { a.cycle(1, u2(256), a.string, dims); });
    broken(history, [](Arrays& a) { a.cycle(1, u2(512), a.string, {{1, 0}}); });
    broken(history, [&](Arrays& a) {
        a.cycle(1, u2(512), a.string, dims);
        a.d.classes[4].fields.back().dims.clear();
    });
    broken(history, [](Arrays& a) { a.cycle(3, u2(512), a.string, {{0, 1}}); });
    broken(history, [](Arrays& a) { a.cycle(2, u2(512), a.string, {}); });
    broken(history, [](Arrays& a) {
        a.cycle(2, queueType(a.type(TypeEntryKind::Queue, u2(512))),
                assocType(a.type(TypeEntryKind::Assoc, a.string, {a.string})), {});
    });
    broken(history, [](Arrays& a) {
        a.cycle(2, assocType(a.type(TypeEntryKind::Assoc, u2(512), {a.string})),
                assocType(a.type(TypeEntryKind::Assoc, a.string, {u2(8)})), {});
    });
}

// The elements of an array in the list of an inside (11.4.13; SIR_SPEC.md 5.11):
// a reduction by Concat, which is no value.
TEST(ClassSir, ListsOfElementsAreItemsOfInsideOnly) {
    using Kind = ConstraintExpr::Kind;
    struct Lists : RandomFixture {
        ConstraintExprId count{0}, inner{0}, outer{0}, member{0};
        ConstraintExprId reduction(ConstraintOp op, std::uint32_t index, ConstraintExprId of) {
            ConstraintExpr e;
            e.kind = Kind::Reduce;
            e.type = d.constraintExprs[of.index()].type;
            e.op = op;
            e.index = index;
            e.operands = {of, count};
            return row(e);
        }
        ConstraintExprId operation(ConstraintOp op, std::vector<ConstraintExprId> operands) {
            ConstraintExpr e;
            e.kind = Kind::Operation;
            e.type = u2(1);
            e.op = op;
            e.operands = std::move(operands);
            return row(e);
        }
        Lists() {
            ConstraintExpr two;
            two.kind = Kind::Constant;
            two.type = s2(32);
            two.constant = value(s2(32), 2);
            count = row(two);
            inner = reduction(ConstraintOp::Concat, 1, ConstraintExprId{1});
            outer = reduction(ConstraintOp::Concat, 0, inner);
            const ConstraintExprId subject{0}, bound{1};
            member = operation(ConstraintOp::Inside, {subject, bound, bound, outer, outer});
            d.constraintSets[0].blocks[0].items = {{member}};
        }
    };
    {
        Lists a;
        ASSERT_EQ(errors(a.d), "");
        const auto verified = verifyDesign(std::move(a.d));
        if (!verified.verified) FAIL() << "the lists did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the lists";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back the lists";
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    const auto broken = [](const char* message, auto change) {
        Lists a;
        change(a);
        const auto found = errors(a.d);
        EXPECT_NE(found.find(message), std::string::npos) << message << "\n" << found;
    };
    const char* only = "the elements of an array are both bounds of an item of inside";
    broken(only, [](Lists& a) { a.d.constraintExprs[a.member.index()].operands[3] = a.count; });
    broken(only, [](Lists& a) {
        a.d.constraintExprs[a.member.index()].operands = {ConstraintExprId{0}, ConstraintExprId{1},
                                                          a.outer, a.outer, ConstraintExprId{1}};
    });
    broken(only, [](Lists& a) {
        a.d.constraintExprs[a.member.index()].operands = {a.outer, a.outer, a.outer};
    });
    broken(only, [](Lists& a) { a.operation(ConstraintOp::Eq, {ConstraintExprId{0}, a.outer}); });
    broken(only, [](Lists& a) { a.reduction(ConstraintOp::Add, 0, a.outer); });
    broken("an item needs a condition row", [](Lists& a) {
        a.d.constraintSets[0].blocks[0].items.push_back(
            {a.reduction(ConstraintOp::Concat, 0, a.member)});
    });
    broken("a reduction needs a path to an array or a count",
           [](Lists& a) { a.d.constraintExprs[a.inner.index()].op = ConstraintOp::Sub; });
}

// The element with a key that a random variable can decide (SIR_SPEC.md 5.11,
// "Selections"): a reduction by Select.
TEST(ClassSir, SelectionsHaveAKeyForEachElementAndTheOneLookedFor) {
    using Kind = ConstraintExpr::Kind;
    struct Selections : RandomFixture {
        ConstraintExprId count{0}, loop{0}, sought{0}, chosen{0}, condition{0};
        ConstraintExprId make(Kind kind, Type type, ConstraintOp op = {},
                              std::vector<ConstraintExprId> operands = {}) {
            ConstraintExpr e;
            e.kind = kind;
            e.type = type;
            e.op = op;
            e.operands = std::move(operands);
            if (kind == Kind::Constant) e.constant = value(type, 2);
            return row(e);
        }
        ConstraintExpr& at(ConstraintExprId id) { return d.constraintExprs[id.index()]; }
        Selections() {
            count = make(Kind::Constant, s2(32));
            loop = make(Kind::Loop, s2(32));
            sought = make(Kind::Operation, s2(32), ConstraintOp::ZeroExtend, {ConstraintExprId{0}});
            const ConstraintExprId subject{0}, bound{1};
            chosen = make(Kind::Reduce, at(bound).type, ConstraintOp::Select,
                          {bound, loop, sought, count});
            condition = make(Kind::Operation, u2(1), ConstraintOp::Eq, {subject, chosen});
            d.constraintSets[0].blocks[0].items = {{condition}};
        }
    };
    {
        Selections a;
        ASSERT_EQ(errors(a.d), "");
        const auto verified = verifyDesign(std::move(a.d));
        if (!verified.verified) FAIL() << "the selection did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the selection";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back the selection";
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    const auto broken = [](const char* message, auto change) {
        Selections a;
        change(a);
        const auto found = errors(a.d);
        EXPECT_NE(found.find(message), std::string::npos) << message << "\n" << found;
    };
    const char* shape = "a reduction needs a path to an array or a count, an operand of its type, "
                        "and add, mul, and, or, xor, concat or select";
    broken(shape, [](Selections& a) { a.at(a.chosen).operands.pop_back(); });
    broken(shape, [](Selections& a) { a.at(a.chosen).operands.push_back(a.count); });
    broken(shape, [](Selections& a) { a.at(a.chosen).operands[3] = ConstraintExprId{1}; });
    broken(shape, [](Selections& a) { a.at(a.chosen).operands[0] = a.loop; });
    broken(shape, [](Selections& a) { a.at(a.chosen).op = ConstraintOp::Add; });
    const char* keys = "a selection needs a key of the type of the one looked for";
    broken(keys, [](Selections& a) { a.at(a.chosen).operands[1] = ConstraintExprId{1}; });
    broken(keys, [](Selections& a) { a.at(a.chosen).operands[2] = ConstraintExprId{1}; });
    // The key looked for is read once, outside the loop.
    broken("a loop variable needs a loop of its type around its item",
           [](Selections& a) { a.at(a.chosen).operands[2] = a.loop; });
    broken("only a reduction selects an element", [](Selections& a) {
        a.make(Kind::Operation, a.at(a.chosen).type, ConstraintOp::Select,
               {a.sought, a.count, ConstraintExprId{1}});
    });
}

// Static random variables (18.4.2, 18.8; SIR_SPEC.md 5.11): the slots of the
// variable, its mode and its permutation, the rows that name it, and the calls.
TEST(ClassSir, StaticRandomVariablesAreSlotsOfOneClass) {
    struct Statics : RandomFixture {
        SlotId slot(Type type, std::vector<ArrayDim> dims = {}) {
            Slot made{"s" + std::to_string(d.slots.size()), type};
            made.dims = std::move(dims);
            d.slots.push_back(std::move(made));
            return SlotId{static_cast<std::uint32_t>(d.slots.size() - 1)};
        }
        StaticRandom& one() { return d.constraintSets[0].statics[0]; }
        ConstraintSet& call() { return d.constraintSets[1]; }
        ConstraintExpr& variable() { return d.constraintExprs[0]; }
        Statics() {
            // The block of the class limits a static randc variable of 12 bits,
            // and a call names it and one that is not rand.
            StaticRandom s;
            s.slot = slot(u2(12));
            s.offSlot = slot(u2(1));
            s.cycleSlot = slot(u2(8192));
            slot(Type{TypeKind::String, 0});
            variable() = {};
            variable().kind = ConstraintExpr::Kind::Slot;
            variable().type = u2(12);
            variable().slot = s.slot;
            d.constraintExprs[1].type = u2(12);
            d.constraintExprs[1].constant = value(u2(12), 10);
            s.domain = ConstraintExprId{2};
            d.constraintSets[0].statics = {s};
            ConstraintSet inlined;
            inlined.named = true;
            inlined.statics = {s, {slot(u2(8))}};
            d.constraintSets.push_back(inlined);
            randomize();
            for (auto& in : d.processes[0].blocks[0].instrs)
                if (in.op == Op::Randomize)
                    in.operands[0] = Operand::constraintSet(ConstraintSetId{1});
        }
    };
    const auto found = [](auto change) {
        Statics f;
        change(f);
        return errors(f.d);
    };
    const auto right = [&](auto change) { EXPECT_EQ(found(change), ""); };
    const auto broken = [&](const char* message, auto change) {
        const auto text = found(change);
        EXPECT_NE(text.find(message), std::string::npos) << message << "\n" << text;
    };
    right([](Statics&) {});
    {
        Statics f;
        const auto verified = verifyDesign(std::move(f.d));
        if (!verified.verified) FAIL() << "the static variables did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the static variables";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back the static variables";
        EXPECT_EQ(parsed.verified->design().constraintSets.at(1).statics.size(), 2U);
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    // The class's records.
    const char* scalar = "an integral scalar slot of one class";
    broken(scalar, [](Statics& f) { f.one().slot = f.slot(u2(12), {{0, 3}}); });
    broken(scalar, [](Statics& f) { f.one().slot = f.slot(Type{TypeKind::String, 0}); });
    broken(scalar, [](Statics& f) { f.one().slot = SlotId{99}; });
    broken(scalar, [](Statics& f) { f.d.constraintSets[0].statics.push_back(f.one()); });
    const char* mode = "a scalar slot of one bit";
    broken(mode, [](Statics& f) { f.one().offSlot = kNone; });
    broken(mode, [](Statics& f) { f.one().offSlot = f.slot(u2(2)); });
    broken(mode, [](Statics& f) { f.one().offSlot = f.slot(u2(1), {{0, 1}}); });
    const char* history = "needs slots for its history";
    broken(history, [](Statics& f) { f.one().cycleSlot = f.slot(u2(8192)); });
    broken(history, [](Statics& f) { f.d.slots[f.one().cycleSlot.index()].type = u2(512); });
    broken(history, [](Statics& f) {
        f.d.slots[f.one().slot.index()].type = u2(17);
        f.d.slots[f.one().cycleSlot.index()].type = u2(262144);
    });
    broken("a domain needs a condition row",
           [](Statics& f) { f.one().domain = ConstraintExprId{1}; });
    // The rows.
    const char* named = "a slot is that of a static random variable";
    broken(named, [](Statics& f) { f.variable().slot = f.slot(u2(12)); });
    broken(named, [](Statics& f) { f.variable().type = f.d.constraintExprs[1].type = u2(11); });
    right([](Statics& f) {
        f.d.slots[f.one().slot.index()].type = u2(70);
        f.one().cycleSlot = kNone;
        f.call().statics[0].cycleSlot = kNone;
        f.variable().type = f.d.constraintExprs[1].type = u2(6);
        f.d.constraintExprs[1].constant = f.value(u2(6), 10);
        f.variable().word = 1;
    });
    // The calls.
    const char* same = "a named static variable is not as its class has it";
    broken(same, [](Statics& f) { f.call().statics[0].offSlot = kNone; });
    broken(same, [](Statics& f) { f.call().statics[0].cycleSlot = kNone; });
    broken(same, [](Statics& f) { f.call().statics[1].offSlot = f.slot(u2(1)); });
    broken(scalar, [](Statics& f) { f.call().statics[1] = f.call().statics[0]; });
    broken("belong to a class or are named", [](Statics& f) { f.call().named = false; });
    // The orders and the soft items take them for variables.
    right([](Statics& f) {
        ConstraintExpr count;
        count.kind = ConstraintExpr::Kind::Random;
        count.type = u2(8);
        count.path = {{ClassId{4}, 0}};
        auto& block = f.d.constraintSets[0].blocks[0];
        block.orders = {{ConstraintExprId{0}, f.row(count)}};
        block.items[0].disables = ConstraintExprId{0};
    });
    broken("circular solve-before", [](Statics& f) {
        auto again = f.variable();
        f.d.constraintSets[0].blocks[0].orders = {{ConstraintExprId{0}, f.row(again)}};
    });
}

// The inline set of a call that names its variables (18.11).
TEST(ClassSir, NamedVariablesVerifyAndRoundTrip) {
    // Field 0 is not rand; the class's block and the domain read it.
    const auto named = [](RandomFixture& f, std::vector<ClassFieldId> fields) {
        f.d.classes[4].fields[0].random = false;
        f.d.constraintSets[0].variables.clear();
        f.d.classes[4].fields[1].type = u2(1);
        ConstraintSet set;
        set.named = true;
        set.fields = std::move(fields);
        f.d.constraintSets.push_back(set);
        f.randomize();
        for (auto& in : f.d.processes[0].blocks[0].instrs)
            if (in.op == Op::Randomize) in.operands[0] = Operand::constraintSet(ConstraintSetId{1});
    };
    {
        RandomFixture f;
        named(f, {{ClassId{4}, 0}});
        f.d.constraintSets[1].domains = {ConstraintExprId{2}};
        EXPECT_EQ(errors(f.d), "");
        const auto verified = verifyDesign(std::move(f.d));
        if (!verified.verified) FAIL() << "named fixture did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize named fixture";
        EXPECT_NE(text->find("named=true"), std::string::npos);
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back named fixture";
        const auto& set = parsed.verified->design().constraintSets.at(1);
        EXPECT_TRUE(set.named);
        ASSERT_EQ(set.fields.size(), 1U);
        EXPECT_EQ(set.fields[0], (ClassFieldId{ClassId{4}, 0}));
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    const auto refused = [&](std::vector<ClassFieldId> fields, const auto& change,
                             std::string_view words) {
        RandomFixture f;
        named(f, std::move(fields));
        change(f);
        EXPECT_NE(errors(f.d).find(words), std::string::npos) << words << ": " << errors(f.d);
    };
    const auto nothing = [](RandomFixture&) {};
    const ClassFieldId count{ClassId{4}, 0};
    refused({}, nothing, "rand field");  // The block's row is random in no call.
    refused({count, count}, nothing, "named once");
    refused({count, {ClassId{4}, 9}}, nothing, "can be random");
    refused({count, {ClassId{1}, 0}}, nothing, "belongs to another class");
    refused(
        {count}, [](RandomFixture& f) { f.d.constraintSets[1].named = false; },
        "belong to an inline set");
    refused(
        {count}, [](RandomFixture& f) { f.d.constraintSets[1].references = 1; },
        "belong to an inline set");
    refused(
        {count},
        [](RandomFixture& f) {
            f.d.constraintSets[1].domains = {ConstraintExprId{2}, ConstraintExprId{2}};
        },
        "one entry per random variable");
}

// The modes of the elements of random arrays (18.4, 18.8; SIR_SPEC.md 5.11):
// where they are, and the operands of the three instructions.
TEST(ClassSir, ElementModesBelongToRandomArraysWithPositions) {
    struct Modes : RandomFixture {
        TypeId type(TypeEntryKind kind, Type value, std::uint32_t most = 0) {
            TypeEntry entry;
            entry.kind = kind;
            entry.value = value;
            entry.maxElements = most;
            d.types.push_back(entry);
            return TypeId{static_cast<std::uint32_t>(d.types.size() - 1)};
        }
        ClassField& field(std::uint32_t k) { return d.classes[4].fields[k]; }
        ConstraintSet& set() { return d.constraintSets[0]; }
        Operand object{};
        Modes() {
            auto& cls = d.classes[4];
            cls.fields[1].type = u2(3);
            cls.fields.push_back({"grid", u2(8), {{1, 0}, {-1, 1}}});
            cls.fields.push_back({"list", dynarrayType(type(TypeEntryKind::DynArray, u2(8)))});
            for (const auto k : {3, 4})
                cls.fields[static_cast<std::size_t>(k)].random = true;
            const auto marks = queueType(type(TypeEntryKind::Queue, u2(1)));
            cls.fields.push_back({"$rand_mode.3", marks});
            cls.fields.push_back({"$rand_mode.4", marks});
            set().variables = {0, 3, 4};
            set().elementModes = {kNone, 5, 6};
            object = emit(Op::Load, classType(ClassId{4}), {Operand::slot(SlotId{2})});
        }
        Operand index(std::int64_t v) { return constant(s4(64), static_cast<std::uint64_t>(v)); }
        void op(Op op, std::uint32_t field, std::vector<Operand> rest, Type result = voidType()) {
            std::vector<Operand> ops{Operand::classField({ClassId{4}, field}), object};
            ops.insert(ops.end(), rest.begin(), rest.end());
            emit(op, result, std::move(ops));
        }
    };
    const auto found = [](auto change) {
        Modes m;
        change(m);
        return errors(m.d);
    };
    const auto right = [&](auto change) { EXPECT_EQ(found(change), ""); };
    const auto broken = [&](const char* message, auto change) {
        const auto text = found(change);
        EXPECT_NE(text.find(message), std::string::npos) << message << "\n" << text;
    };
    right([](Modes& m) {
        const auto on = m.constant(u2(1), 1);
        m.op(Op::ObjectElementMode, 3, {m.index(0), m.index(-1)}, u2(1));
        m.op(Op::ObjectElementMode, 4, {m.index(7)}, u2(1));
        m.op(Op::ObjectElementModeSet, 3, {on});
        m.op(Op::ObjectElementModeSet, 3, {on, m.index(0)});
        m.op(Op::ObjectElementModeSet, 3, {on, m.index(0), m.index(1)});
        m.op(Op::ObjectElementModeSet, 4, {on, m.index(1)});
        m.op(Op::ObjectElementModeResize, 4, {m.constant(u2(64), 9), on});
    });
    {
        Modes m;
        m.op(Op::ObjectElementMode, 4, {m.index(7)}, u2(1));
        const auto verified = verifyDesign(std::move(m.d));
        if (!verified.verified) FAIL() << "the modes did not verify";
        const auto text = print1(*verified.verified);
        if (!text) FAIL() << "cannot serialize the modes";
        const auto parsed = parse1(*text);
        if (!parsed.verified) FAIL() << "cannot read back the modes";
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    // The table.
    broken("correspond to the declared", [](Modes& m) { m.set().elementModes.pop_back(); });
    const char* queue = "a queue of bits beside a random array";
    broken(queue, [](Modes& m) { m.set().elementModes[0] = 5; });
    broken(queue, [](Modes& m) { m.set().elementModes[1] = 6; });
    broken(queue, [](Modes& m) { m.set().elementModes[1] = 99; });
    broken(queue, [](Modes& m) { m.field(5).random = true; });
    broken(queue, [](Modes& m) { m.field(5).type = m.field(4).type; });
    broken(queue,
           [](Modes& m) { m.field(5).type = queueType(m.type(TypeEntryKind::Queue, u2(1), 4)); });
    broken(queue,
           [](Modes& m) { m.field(5).type = queueType(m.type(TypeEntryKind::Queue, u2(2))); });
    // The instructions.
    const char* array = "needs a random array and a compatible receiver";
    broken(array, [](Modes& m) { m.op(Op::ObjectElementMode, 0, {m.index(0)}, u2(1)); });
    broken(array, [](Modes& m) { m.op(Op::ObjectElementMode, 5, {m.index(0)}, u2(1)); });
    broken(array, [](Modes& m) {
        m.set().elementModes.clear();
        m.op(Op::ObjectElementMode, 4, {m.index(0)}, u2(1));
    });
    broken(array, [](Modes& m) {
        m.object = m.index(0);
        m.op(Op::ObjectElementMode, 4, {m.index(0)}, u2(1));
    });
    const char* element = "the mode of an element is a bit, and each index an s4<64>";
    broken(element, [](Modes& m) { m.op(Op::ObjectElementMode, 3, {m.index(0)}, u2(1)); });
    broken(element, [](Modes& m) { m.op(Op::ObjectElementMode, 4, {m.index(0)}, u2(2)); });
    broken(element,
           [](Modes& m) { m.op(Op::ObjectElementMode, 4, {m.constant(s2(64), 0)}, u2(1)); });
    broken(element, [](Modes& m) { m.op(Op::ObjectElementModeSet, 4, {}); });
    broken(element, [](Modes& m) { m.op(Op::ObjectElementModeSet, 4, {m.constant(u2(2), 1)}); });
    broken(element, [](Modes& m) {
        m.op(Op::ObjectElementModeSet, 4, {m.constant(u2(1), 1), m.index(0), m.index(0)});
    });
    const char* size = "the modes of a resized array need its size and whether it retains";
    const auto on = [](Modes& m) { return m.constant(u2(1), 1); };
    broken(size,
           [&](Modes& m) { m.op(Op::ObjectElementModeResize, 3, {m.constant(u2(64), 9), on(m)}); });
    broken(size, [&](Modes& m) { m.op(Op::ObjectElementModeResize, 4, {m.index(9), on(m)}); });
    broken(size, [](Modes& m) {
        m.op(Op::ObjectElementModeResize, 4, {m.constant(u2(64), 9), m.constant(s2(32), 1)});
    });
    broken(size, [](Modes& m) { m.op(Op::ObjectElementModeResize, 4, {m.constant(u2(64), 9)}); });
}

// SIR_SPEC.md 5.11, "Values of more than 64 bits": a row gives one word of a
// wider value, in the word's own type.
TEST(ClassSir, WordsOfWideValuesInConstraintsHaveTheirTypes) {
    struct Wide : RandomFixture {
        ConstraintExprId left, right;
        Wide() {
            auto& cls = d.classes[4];
            cls.fields.push_back({"wide", s4(100)});
            cls.fields.back().random = true;
            cls.fields[1].type = u2(2);  // A mode bit for each variable.
            d.constraintSets[0].variables.push_back(3);
            const auto type = d.classes[4].fields[3].type;
            ConstraintExpr top;
            top.kind = ConstraintExpr::Kind::Random;
            top.type = wordType(type, 1);
            top.path = {{ClassId{4}, 3}};
            top.word = 1;
            left = row(top);
            ConstraintExpr most;
            most.kind = ConstraintExpr::Kind::Constant;
            most.type = wordType(type, 1);
            Constant c;
            c.type = type;
            c.aWords = {7, 9};
            c.bWords = {0, 0};
            most.constant = ConstId{static_cast<std::uint32_t>(d.constants.size())};
            d.constants.push_back(std::move(c));
            most.word = 1;
            right = row(most);
            ConstraintExpr less;
            less.kind = ConstraintExpr::Kind::Operation;
            less.type = u2(1);
            less.op = ConstraintOp::Lt;
            less.operands = {left, right};
            const auto condition = row(less);
            d.constraintSets[0].blocks[0].items.push_back({condition});
        }
        ConstraintExpr& of(ConstraintExprId id) { return d.constraintExprs[id.index()]; }
    };
    const auto wide = s4(100);
    EXPECT_EQ(wordType(wide, 0), u4(64));
    EXPECT_EQ(wordType(wide, 1), s4(36));
    EXPECT_EQ(wordType(u2(128), 1), u2(64));
    EXPECT_EQ(wordType(s2(64), 0), s2(64));
    {
        Wide f;
        f.randomize();
        ASSERT_EQ(errors(f.d), "");
        const auto verified = verifyDesign(std::move(f.d));
        if (!verified.verified) FAIL() << "not verified";
        const auto text = print1(*verified.verified).value_or("");
        EXPECT_NE(text.find("word=1"), std::string::npos);
        EXPECT_EQ(text.find("word=0"), std::string::npos);
        const auto parsed = parse1(text);
        if (!parsed.verified) FAIL() << "not read back";
        EXPECT_EQ(print1(*parsed.verified), text);
    }
    const auto broken = [](const auto& change) {
        Wide f;
        f.randomize();
        change(f);
        EXPECT_NE(errors(f.d), "");
    };
    broken([](Wide& f) { f.of(f.left).word = 0; });  // Word 0 has 64 bits, unsigned.
    broken([](Wide& f) { f.of(f.left).word = 2; });  // There are two words.
    broken([](Wide& f) { f.of(f.right).word = 2; });
    broken([](Wide& f) { f.of(ConstraintExprId{0}).word = 1; });  // A byte has one.
    broken([](Wide& f) { f.of(ConstraintExprId{2}).word = 1; });  // An operation has none.
    broken([](Wide& f) {
        f.of(f.left).type = u2(36);
        f.of(f.right).type = u2(36);
    });
}

TEST(ClassSir, RandomizeNeedsAnInlineSetAClassValueAndArgumentsOfTheirTypes) {
    {
        RandomFixture f;  // A class set is not an inline set.
        f.randomize();
        auto& code = f.d.processes[0].blocks[0].instrs;
        for (auto& in : code)
            if (in.op == Op::Randomize) in.operands[0] = Operand::constraintSet(ConstraintSetId{0});
        EXPECT_NE(errors(f.d).find("inline set"), std::string::npos) << errors(f.d);
    }
    {
        RandomFixture f;  // An inline set reading argument 0 as a byte.
        ConstraintExpr argument;
        argument.kind = ConstraintExpr::Kind::Argument;
        argument.type = u2(8);
        const auto arg = f.row(argument);
        ConstraintExpr equal;
        equal.kind = ConstraintExpr::Kind::Operation;
        equal.type = u2(1);
        equal.op = ConstraintOp::Eq;
        equal.operands = {ConstraintExprId{0}, arg};
        const auto condition = f.row(equal);
        ConstraintSet inline_;
        inline_.blocks = {{"", 0, {{condition}}}};
        f.d.constraintSets.push_back(inline_);
        f.randomize({f.constant(u2(16), 3)});
        auto& code = f.d.processes[0].blocks[0].instrs;
        for (auto& in : code)
            if (in.op == Op::Randomize) in.operands[0] = Operand::constraintSet(ConstraintSetId{1});
        EXPECT_NE(errors(f.d).find("another type"), std::string::npos) << errors(f.d);
    }
}
