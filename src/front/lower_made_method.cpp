// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The virtual methods that front makes (SIR_SPEC.md 5.11): what an operation
// does with every object that a handle can refer to, for randomization, for
// streams of bits and for covergroups that derived classes extend. One slot serves each root of a
// class chain, and every class of the chain implements it.

#include <string>
#include <string_view>
#include <vector>

#include "lowerer.h"
#include "slang/ast/symbols/ClassSymbols.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

std::string_view Lowerer::madeMethodName(MadeOperation made) const {
    switch (made.kind) {
        case MadeMethod::RandModeAll: return "$rand_mode_all";
        case MadeMethod::ConstraintModeAll: return "$constraint_mode_all";
        case MadeMethod::PreRandomize: return "$pre_randomize_all";
        case MadeMethod::PostRandomize: return "$post_randomize_all";
        case MadeMethod::PreRandomizeOwn: return "$pre_randomize_own";
        case MadeMethod::PostRandomizeOwn: return "$post_randomize_own";
        case MadeMethod::CaptureState: return "$randomize_state";
        case MadeMethod::Pack: return "$pack";
        case MadeMethod::Measure: return "$stream_size";
        case MadeMethod::Unpack: return "$unpack";
        case MadeMethod::Covergroup:
            switch (coverageOperations_[made.which].kind) {
                case CoverageOperation::Kind::New: return "$covergroup_new";
                case CoverageOperation::Kind::Sample: return "$covergroup_sample";
                default: return "$covergroup_type";
            }
    }
    return "";
}

sir::Type Lowerer::madeResult(MadeOperation made) const {
    return made.kind == MadeMethod::Covergroup ? coverageResult(coverageOperations_[made.which])
                                               : sir::voidType();
}

std::vector<Lowerer::MadeParameter> Lowerer::madeParameters(MadeOperation made,
                                                            slang::SourceLocation sl) {
    constexpr sir::Type size{sir::TypeKind::U2, 64};
    using enum sir::Direction;
    switch (made.kind) {
        case MadeMethod::RandModeAll:
        case MadeMethod::ConstraintModeAll: return {{"on_off", Input, sir::u2(1)}};
        case MadeMethod::Pack: return {{"stream", Ref, queueOf(sir::u4(1), sl)}};
        case MadeMethod::Measure: return {{"fixed", Ref, size}, {"element", Ref, size}};
        case MadeMethod::Unpack:
            return {{"stream", Input, queueOf(sir::u4(1), sl)},
                    {"position", Ref, size},
                    {"spare", Ref, size}};
        case MadeMethod::Covergroup: return coverageParameters(coverageOperations_[made.which], sl);
        default: return {};
    }
}

sir::VirtualSlotId Lowerer::madeSlot(MadeOperation made, sir::ClassId of,
                                     slang::SourceLocation sl) {
    sir::ClassId root = of;
    while (design_.classes[root.index()].base != sir::kNone)
        root = design_.classes[root.index()].base;
    // An interface class has no class chain of its own to implement it. slang
    // rejects a stream of such a handle.
    if (design_.classes[root.index()].interfaceClass)
        constraintUnsupported(sl, "randomization through an interface class handle");
    const auto key = madeKey(made, root);
    if (const auto found = madeSlots_.find(key); found != madeSlots_.end()) return found->second;
    sir::VirtualSlot slot;
    slot.name = std::string(madeMethodName(made));
    slot.declaring = root;
    slot.kind = sir::SubroutineKind::Function;
    slot.result = madeResult(made);
    for (const auto& parameter : madeParameters(made, sl))
        slot.parameters.push_back({parameter.dir, parameter.type, {}});
    const sir::VirtualSlotId id{static_cast<std::uint32_t>(design_.virtualSlots.size())};
    madeSlots_.emplace(key, id);
    madeSlotKinds_.emplace(id.index(), std::make_pair(made, root));
    virtualMethods_.push_back(nullptr);
    design_.virtualSlots.push_back(std::move(slot));
    // Every class's table covers every slot; the classes of the chain get
    // their implementations now, and classes met later get theirs where
    // the tables are filled (fillVirtualTable).
    for (std::size_t c = 0; c < design_.classes.size(); ++c)
        design_.classes[c].virtualMethods.resize(design_.virtualSlots.size(),
                                                 sir::SubroutineId{sir::kNone});
    for (std::size_t c = 0; c < design_.classes.size(); ++c)
        fillVirtualTable(c, id.index(), id.index() + 1);
    return id;
}

sir::SubroutineId Lowerer::madeMethod(MadeOperation made, sir::ClassId owner) {
    const auto kind = made.kind;
    const auto key = madeKey(made, owner);
    if (const auto found = madeMethods_.find(key); found != madeMethods_.end())
        return found->second;
    const auto* type = classTypes_[owner.index()];
    const auto at = declaredAt(*type);
    const auto savedInstance = instance_;
    instance_ = declaringInstance(*type).value_or(instance_);
    sir::Subroutine method;
    method.name = type->getHierarchicalPath() + "." + std::string(madeMethodName(made));
    method.instance = instance_;
    method.automatic = true;
    method.classOwner = owner;
    method.classRole = sir::ClassRole::Method;
    method.returnType = madeResult(made);
    method.loc = loc(at);
    method.params = {
        {"this", sir::Direction::Input, sir::classType(owner), sir::kNone, sir::FrameVarId{0}}};
    method.frame = {{"this", sir::classType(owner)}};
    for (const auto& parameter : madeParameters(made, at)) {
        const auto frame = static_cast<std::uint32_t>(method.frame.size());
        method.params.push_back({std::string(parameter.name), parameter.dir, parameter.type,
                                 sir::kNone, sir::FrameVarId{frame}});
        sir::FrameVar held{std::string(parameter.name), parameter.type};
        if (parameter.dir == sir::Direction::Ref) {
            held.type = sir::refTypeOf(parameter.type);
            held.target = parameter.type;
        }
        method.frame.push_back(std::move(held));
    }
    method.blocks.resize(1);
    const sir::SubroutineId id{static_cast<std::uint32_t>(design_.subroutines.size())};
    design_.subroutines.push_back(std::move(method));
    madeMethods_.emplace(key, id);
    Body saved = std::move(b_);
    const auto* eval = evalSymbol_;
    b_ = {};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = timeScaleOf(*type);
    b_.scope = type->getHierarchicalPath();
    evalSymbol_ = type;
    try {
        switch (kind) {
            case MadeMethod::Pack:
            case MadeMethod::Measure:
            case MadeMethod::Unpack: lowerStreamMethodBody(kind, owner, at); break;
            case MadeMethod::Covergroup: {
                // A copy: the body may add operations.
                const auto operation = coverageOperations_[made.which];
                const auto result = lowerCoverageOperation(operation, owner, at);
                if (result.type != sir::voidType()) terminate(Op::Ret, {result.op}, at);
                break;
            }
            default: lowerRandomMethodBody(kind, owner, at);
        }
        if (!b_.dead) lowerReturn(nullptr, at);
        finishLexical();
    } catch (...) {
        b_ = std::move(saved);
        evalSymbol_ = eval;
        instance_ = savedInstance;
        throw;
    }
    b_ = std::move(saved);
    evalSymbol_ = eval;
    instance_ = savedInstance;
    return id;
}

Val Lowerer::callMadeMethod(MadeOperation made, const Val& receiver, std::vector<Operand> actuals,
                            slang::SourceLocation sl) {
    const auto slot = madeSlot(made, receiver.type.object, sl);
    virtualCalls_.push_back(
        {b_.isSub ? sir::Owner::of(b_.sub) : sir::Owner::of(b_.proc), slot, false});
    std::vector<Operand> ops{Operand::virtualSlot(slot), receiver.op};
    ops.insert(ops.end(), actuals.begin(), actuals.end());
    const auto result = design_.virtualSlots[slot.index()].result;
    if (result != sir::voidType()) return emit(Op::ObjectCall, result, std::move(ops), sl);
    emitVoid(Op::ObjectCall, std::move(ops), sl);
    return {{}, sir::voidType()};
}

}  // namespace kirimasim::front
