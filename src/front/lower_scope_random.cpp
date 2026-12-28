// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of std::randomize (RANDOMIZE_SPEC.md, "std::randomize"; 18.12): the
// variables themselves are random when each has a value of integral type, and
// otherwise an object of a made class has a rand property for each of them.

#include <algorithm>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "constraint_rows.h"
#include "kirimasim/sir/constraints.h"
#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/SystemSubroutine.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

// The class of an object that stands for the variables of a call: it has a rand
// property of the type of each, and nothing else.
const ast::ClassType& Lowerer::classOfVariables(const ast::CallExpression& call,
                                                ConstraintScope& scope) {
    auto& compilation = root_->getCompilation();
    const auto sl = call.sourceRange.start();
    auto& type = *compilation.emplace<ast::ClassType>(compilation, "std::randomize", sl);
    type.setParent(*std::get<1>(call.subroutine).scope);
    for (const auto* variable : scope.variables) {
        // Variables of two scopes may have one name.
        std::string name(variable->name);
        while (type.find(name) != nullptr)
            name += '$';
        const auto text = compilation.copyFrom(std::span<const char>(name));
        auto& property = *compilation.emplace<ast::ClassPropertySymbol>(
            std::string_view(text.data(), text.size()), variable->location,
            ast::VariableLifetime::Automatic, ast::Visibility::Public);
        property.setType(variable->as<ast::ValueSymbol>().getType());
        property.randMode = ast::RandMode::Rand;
        type.addMember(property);
        scope.members.push_back(&property);
    }
    madeClasses_.insert(&type);
    return type;
}

Val Lowerer::randomizeVariables(const ast::CallExpression& call,
                                std::span<const ast::Expression* const> targets,
                                const ast::Constraint* constraints, ConstraintScope scope,
                                slang::SourceLocation sl) {
    const auto& type = classOfVariables(call, scope);
    const auto members = scope.members;
    const auto refuse = [&](std::size_t k) {
        constraintUnsupported(targets[k]->sourceRange.start(),
                              "std::randomize of a variable of this kind");
    };
    for (std::size_t k = 0; k < targets.size(); ++k)
        if (!randomLimit(*members[k]).empty()) refuse(k);
    const auto id = classOf(type);
    // The history of a randc member would have to outlive the call.
    for (std::size_t k = 0; k < targets.size(); ++k)
        if (std::ranges::any_of(randomLeaves(*members[k]), &RandomLeaf::cyclic)) refuse(k);
    implicitConstructor(id);
    const auto made = emit(Op::ObjectNew, sir::classType(id), {}, sl);
    const auto held = newFrameVar(made.type);
    emitVoid(Op::Fstore, {Operand::frame(held), made.op}, sl);

    // The variables keep what the call does not choose: the sizes and the keys
    // of the containers, and the members that are not random (18.4).
    auto& compilation = root_->getCompilation();
    auto& handle = *compilation.emplace<ast::VariableSymbol>("std::randomize", sl,
                                                             ast::VariableLifetime::Automatic);
    handle.setType(type);
    b_.frameVars[&handle] = held;
    const auto copy = [&](bool in) {
        for (std::size_t k = 0; k < targets.size(); ++k) {
            const auto range = targets[k]->sourceRange;
            auto& object = *compilation.emplace<ast::NamedValueExpression>(handle, range);
            ast::Expression& member = *compilation.emplace<ast::MemberAccessExpression>(
                *targets[k]->type, object, *members[k], range);
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): slang's node keeps it as
            // given.
            auto& variable = const_cast<ast::Expression&>(*targets[k]);
            lowerExpr(*compilation.emplace<ast::AssignmentExpression>(
                std::nullopt, false, *targets[k]->type, in ? member : variable,
                in ? variable : member, nullptr, range));
        }
    };
    copy(true);
    scope.kind = ConstraintScope::Kind::Inline;
    scope.owner = id;
    scope.implicitThis = false;
    const auto object = emit(Op::Fload, made.type, {Operand::frame(held)}, sl);
    return randomizeObject(object, {}, constraints, std::move(scope), [&] { copy(false); }, sl);
}

// std::randomize(v...) with {...} (18.12): the variables are the random ones.
Val Lowerer::lowerScopeRandomize(const ast::CallExpression& call,
                                 const ast::Constraint* constraints, slang::SourceLocation sl) {
    ConstraintScope scope;
    scope.kind = ConstraintScope::Kind::Variables;
    std::vector<const ast::Expression*> targets;
    bool single = true;
    for (const auto* arg : call.arguments()) {
        const ast::Expression* target = arg;
        if (arg->kind == ast::ExpressionKind::Assignment)
            target = &arg->as<ast::AssignmentExpression>().left();
        const auto* symbol = ownSymbol(*target);
        if (symbol == nullptr)
            constraintUnsupported(target->sourceRange.start(),
                                  "std::randomize of a variable of this kind");
        // A variable named twice is one random variable.
        if (std::ranges::contains(scope.variables, symbol)) continue;
        single = single && target->type->isIntegral();
        scope.variables.push_back(symbol);
        targets.push_back(target);
    }
    if (!single) return randomizeVariables(call, targets, constraints, std::move(scope), sl);

    auto& d = rows_;
    std::vector<Operand> refs;
    std::vector<sir::Type> types;
    std::vector<std::pair<Place, Place>> wide;  // Each with where it is chosen.
    for (const auto* target : targets) {
        const auto type = typeOf(*target->type, sl);
        types.push_back(type);
        auto place = placeOf(*target, sl);
        if (type.width > 64) {
            // Chosen in a variable of the body, and assigned after the call.
            Place own;
            own.kind = Place::Kind::Frame;
            own.home = Place::Home::Frame;
            own.frame = newFrameVar(type);
            own.type = type;
            wide.emplace_back(std::exchange(place, own), own);
        }
        refs.push_back(referencePlace(place, false, sl).op);
    }
    std::vector<sir::ConstraintItem> items;
    if (constraints != nullptr) lowerConstraintBlock(*constraints, scope, items);
    sir::ConstraintSet set;
    set.references = static_cast<std::uint32_t>(refs.size());
    set.variableTypes = types;
    bool any = false;
    std::vector<sir::ConstraintExprId> domains;
    for (std::uint32_t k = 0; k < types.size(); ++k) {
        sir::ConstraintExpr variable;
        variable.kind = RowKind::Random;
        variable.type = types[k];
        variable.index = k;
        const auto domain = enumDomain(*targets[k]->type, addRow(d, std::move(variable)), sl);
        any = any || domain != sir::kNone;
        domains.push_back(domain);
    }
    if (any) set.domains = std::move(domains);
    if (constraints != nullptr) set.blocks = {{"", 0, std::move(items)}};
    set.orders = std::move(scope.orders);
    const sir::ConstraintSetId setId{static_cast<std::uint32_t>(design_.constraintSets.size())};
    design_.constraintSets.push_back(std::move(set));
    std::vector<Operand> ops{Operand::constraintSet(setId)};
    ops.insert(ops.end(), refs.begin(), refs.end());
    captureArguments(scope, std::nullopt, ops, sl);
    const auto result = emit(Op::RandomizeVars, sir::s2(32), std::move(ops), sl);
    if (!wide.empty())
        whenMet(
            result,
            [&] {
                for (const auto& [to, chosen] : wide)
                    storePlace(to, loadPlace(chosen, sl), false, sl);
            },
            sl);
    return result;
}

}  // namespace kirimasim::front
