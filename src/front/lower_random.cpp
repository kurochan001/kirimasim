// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of constrained randomization (RANDOMIZE_SPEC.md; SIR_SPEC.md
// 5.11): the rand flags of class fields, each class's constraint set and
// its hidden mode fields, and the mode methods of variables and blocks.

#include <algorithm>
#include <string>

#include "lowerer.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

void Lowerer::reportConstraintUnsupported(slang::SourceLocation sl, std::string_view what) {
    report(sl, std::string(what) + " in constrained randomization",
           "kirima-constraint-unsupported");
}

void Lowerer::constraintUnsupported(slang::SourceLocation sl, std::string_view what) {
    reportConstraintUnsupported(sl, what);
    throw Unsupported{};
}

void Lowerer::checkRandomProperty(const ast::ClassPropertySymbol& property) {
    // The random variables of the first slice (RANDOMIZE_SPEC.md 1; 18.4):
    // rand properties of integral types and rand class handles, each one
    // field with no dimensions. The rest is a later slice (K4).
    if (property.randMode == ast::RandMode::RandC)
        constraintUnsupported(property.location, "randc variable");
    const auto& type = property.getType().getCanonicalType();
    if (!type.isIntegral() && !type.isClass())
        constraintUnsupported(property.location, "rand variable of this type");
}

void Lowerer::declareRandomization(const ast::ClassType& type, sir::ClassId id) {
    std::vector<std::uint32_t> variables;
    {
        const auto& fields = design_.classes[id.index()].fields;
        for (std::uint32_t f = 0; f < fields.size(); ++f)
            if (fields[f].random) variables.push_back(f);
    }
    std::vector<const ast::ConstraintBlockSymbol*> blocks;
    for (const auto& member : type.members()) {
        if (member.kind != ast::SymbolKind::ConstraintBlock) continue;
        const auto& block = member.as<ast::ConstraintBlockSymbol>();
        if (block.flags.has(ast::ConstraintBlockFlags::Static)) {
            reportConstraintUnsupported(block.location, "static constraint block");
            continue;
        }
        blocks.push_back(&block);
    }
    if (variables.empty() && blocks.empty()) return;
    // The modes of 18.8 and 18.9 are state of each object: one bit per
    // random variable and per block the class declares, in declaration
    // order, all ones when the object is made (SIR_SPEC.md 5.11).
    auto& cls = design_.classes[id.index()];
    sir::ConstraintSet set;
    set.owner = id;
    set.base = cls.base != sir::kNone ? design_.classes[cls.base.index()].constraints
                                      : sir::ConstraintSetId{sir::kNone};
    set.variables = variables;
    const auto bits = [](std::size_t n) {
        return sir::u2(static_cast<std::uint32_t>(std::max<std::size_t>(n, 1)));
    };
    set.randModeField = static_cast<std::uint32_t>(cls.fields.size());
    cls.fields.push_back({"$rand_mode", bits(variables.size()), {}, sir::kNone, false, true});
    set.constraintModeField = static_cast<std::uint32_t>(cls.fields.size());
    cls.fields.push_back({"$constraint_mode", bits(blocks.size()), {}, sir::kNone, false, true});
    for (std::uint32_t b = 0; b < blocks.size(); ++b) {
        set.blocks.push_back({std::string(blocks[b]->name), b, {}});
        constraintBlocks_[blocks[b]] = {id, b};
    }
    cls.constraints =
        sir::ConstraintSetId{static_cast<std::uint32_t>(design_.constraintSets.size())};
    design_.constraintSets.push_back(std::move(set));
}

void Lowerer::initializeModes(sir::ClassId id, slang::SourceLocation sl) {
    const auto setId = design_.classes[id.index()].constraints;
    if (setId == sir::kNone) return;
    const auto& set = design_.constraintSets[setId.index()];
    for (const auto field : {set.randModeField, set.constraintModeField}) {
        const auto type = design_.classes[id.index()].fields[field].type;
        const auto ones = emit(Op::Not, type, {constant(type, 0).op}, sl);
        emitVoid(Op::ObjectInit, {Operand::classField({id, field}), ones.op}, sl);
    }
}

namespace {

/// The declaration a block overrides, followed to the first one of its name
/// in the class chain: a block hidden by one of the same name in a derived
/// class (18.5.2) shares the mode of the one it hides, so that the mode of
/// obj.c is the same through a handle of any class of the chain.
const ast::ConstraintBlockSymbol& firstDeclaration(const ast::ConstraintBlockSymbol& block) {
    const ast::ConstraintBlockSymbol* first = &block;
    const auto* scope = block.getParentScope();
    const auto* owner = scope ? &scope->asSymbol() : nullptr;
    const ast::Type* base = owner && owner->kind == ast::SymbolKind::ClassType
                                ? owner->as<ast::ClassType>().getBaseClass()
                                : nullptr;
    while (base != nullptr && base->getCanonicalType().isClass()) {
        const auto& cls = base->getCanonicalType().as<ast::ClassType>();
        const auto* found = cls.find(block.name);
        if (found == nullptr || found->kind != ast::SymbolKind::ConstraintBlock) break;
        first = &found->as<ast::ConstraintBlockSymbol>();
        const auto* parent = first->getParentScope();
        base = parent && parent->asSymbol().kind == ast::SymbolKind::ClassType
                   ? parent->asSymbol().as<ast::ClassType>().getBaseClass()
                   : nullptr;
    }
    return *first;
}

}  // namespace

std::optional<Val> Lowerer::lowerModeMethod(const ast::CallExpression& call,
                                            slang::SourceLocation sl) {
    if (!call.isSystemCall()) return {};
    const auto name = call.getSubroutineName();
    const bool variable = name == "rand_mode";
    if (!variable && name != "constraint_mode") return {};
    const auto args = call.arguments();
    if (args.empty() || args.size() > 2) return {};
    // The subject: a rand property or a constraint block, of `this` or of
    // the object an expression gives.
    const ast::Expression& subject = *args[0];
    const ast::Symbol* symbol = nullptr;
    const ast::Expression* object = nullptr;
    if (subject.kind == ast::ExpressionKind::MemberAccess) {
        const auto& access = subject.as<ast::MemberAccessExpression>();
        symbol = &access.member;
        object = &access.value();
    } else if (subject.kind == ast::ExpressionKind::ArbitrarySymbol) {
        symbol = subject.as<ast::ArbitrarySymbolExpression>().symbol;
    } else {
        symbol = namedSymbol(subject);
    }
    sir::ClassId owner{sir::kNone};
    std::uint32_t bit = 0;
    if (variable) {
        if (symbol == nullptr || symbol->kind != ast::SymbolKind::ClassProperty)
            constraintUnsupported(sl, "rand_mode of an element of a random variable");
        const auto& property = symbol->as<ast::ClassPropertySymbol>();
        const auto found = classFields_.find(&property);
        if (found == classFields_.end() || property.lifetime == ast::VariableLifetime::Static)
            throw Unsupported{};  // Its declaration was reported (checkRandomProperty).
        owner = found->second.declaring;
        const auto setId = design_.classes[owner.index()].constraints;
        if (setId == sir::kNone) throw Unsupported{};
        const auto& vars = design_.constraintSets[setId.index()].variables;
        const auto at = std::find(vars.begin(), vars.end(), found->second.index);
        if (at == vars.end()) throw Unsupported{};
        bit = static_cast<std::uint32_t>(at - vars.begin());
    } else {
        if (symbol == nullptr || symbol->kind != ast::SymbolKind::ConstraintBlock)
            unsupported(sl, "constraint_mode of this expression");
        const auto found =
            constraintBlocks_.find(&firstDeclaration(symbol->as<ast::ConstraintBlockSymbol>()));
        if (found == constraintBlocks_.end()) throw Unsupported{};  // A static block, reported.
        std::tie(owner, bit) = found->second;
    }
    const auto& set = design_.constraintSets[design_.classes[owner.index()].constraints.index()];
    const sir::ClassFieldId field{owner, variable ? set.randModeField : set.constraintModeField};
    const auto type = design_.classes[owner.index()].fields[field.index].type;
    const auto receiver = object ? lowerClassReference(*object) : classReceiver(sl);
    const auto modes = emit(Op::ObjectRead, type, {Operand::classField(field), receiver.op}, sl);
    if (args.size() == 1) {
        // The query gives 1 for an active variable or block, else 0 (int).
        const auto active =
            emit(Op::Partsel, sir::u2(1), {modes.op, constant(sir::u2(32), bit).op}, sl);
        return coerce(active, typeOf(*call.type, sl), sl);
    }
    // The argument is converted as the bit argument of the object's method
    // rand_mode(bit on_off) is (18.8), its least significant bit.
    const auto on = coerce(lowerExpr(*args[1]), sir::u2(1), sl);
    std::vector<Operand> parts;
    if (bit + 1 < type.width)
        parts.push_back(emit(Op::Partsel, sir::u2(type.width - bit - 1),
                             {modes.op, constant(sir::u2(32), bit + 1).op}, sl)
                            .op);
    parts.push_back(on.op);
    if (bit > 0)
        parts.push_back(
            emit(Op::Partsel, sir::u2(bit), {modes.op, constant(sir::u2(32), 0).op}, sl).op);
    const auto updated = parts.size() == 1 ? on : emit(Op::Concat, type, std::move(parts), sl);
    emitVoid(Op::ObjectWrite, {Operand::classField(field), receiver.op, updated.op}, sl);
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

}  // namespace kirimasim::front
