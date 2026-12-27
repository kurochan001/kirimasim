// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Functions in constraints (IEEE 1800-2023 18.5.11; SIR_SPEC.md 5.11;
// RANDOMIZE_SPEC.md, "Functions in constraints"). An expression that calls a
// function of the design becomes a function of its own, whose inputs are what
// the solver or the caller knows: the random variables that the expression
// reads, the variables of the loops around it and the caller's own variables.
// The rest, such as a field of the object, the function reads itself.

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using Row = sir::ConstraintExprId;
using RowKind = sir::ConstraintExpr::Kind;

bool Lowerer::callsDesign(const ast::Expression& e) {
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const ast::CallExpression& call) {
        found = found || !call.isSystemCall();
        self.visitDefault(call);
    });
    e.visit(visitor);
    return found;
}

bool Lowerer::readsOutsideCalls(const ast::Expression& e, ConstraintScope& scope) {
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if (found) return;
        if constexpr (std::is_same_v<T, ast::CallExpression>) {
            if (!node.isSystemCall()) {
                if (node.thisClass() != nullptr) node.thisClass()->visit(self);
                return;
            }
            // The index of an element (7.12.4) is one of a loop.
            if (node.getSubroutineName() == "index") return;
        }
        if constexpr (std::is_same_v<T, ast::NamedValueExpression>)
            found = std::ranges::contains(scope.iterations, &node.symbol,
                                          &ConstraintScope::Iteration::item);
        if constexpr (std::is_base_of_v<ast::Expression, T>) {
            const auto name = constraintName(node, scope);
            found = found || (name && (name->handleMatch || name->random) &&
                              (sir::isIntegral(name->type) || node.type->isUnpackedArray()));
            if (found) return;
        }
        self.visitDefault(node);
    });
    e.visit(visitor);
    return found;
}

// The row of a part of the expression that the solver or the caller knows,
// or nothing for one that the function can read itself.
std::optional<Row> Lowerer::constraintInput(const ast::Expression& e, ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    if (const auto item = iterationRow(e, scope)) return item;
    const auto* named = e.as_if<ast::NamedValueExpression>();
    if (named != nullptr)
        for (const auto* loop : scope.loops)
            if (&named->symbol == loop->loopDims.front().loopVar) return constraintRow(e, scope);
    const auto random = [&](const ast::Expression& of) {
        const auto name = constraintName(of, scope);
        return name && (name->random || name->handleMatch);
    };
    if (e.type->isUnpackedArray()) {
        // The handles of an array are of the state; their objects are chosen.
        const auto* element = e.type->getArrayElementType();
        if (element != nullptr && !element->isClass() && random(e))
            constraintUnsupported(sl, "a random array that a function in a constraint reads whole");
    } else if (random(e) && e.type->isIntegral()) {
        return constraintRow(e, scope);
    }
    if (const auto* select = e.as_if<ast::ElementSelectExpression>();
        select != nullptr && e.type->isIntegral() && select->value().type->isUnpackedArray() &&
        random(select->value()))
        return constraintRow(e, scope);
    // The size of a random array, and its reductions (18.4, 18.5.7.2).
    if (const auto* call = e.as_if<ast::CallExpression>();
        call != nullptr && call->isSystemCall() && !call->arguments().empty() &&
        call->arguments().front()->type->isUnpackedArray() && random(*call->arguments().front()))
        return constraintRow(e, scope);
    if (scope.kind == ConstraintScope::Kind::Class || named == nullptr ||
        !findFrameVar(named->symbol))
        return {};
    // A variable of the calling body, taken with the other values of the state.
    if (isAggregate(*e.type))
        constraintUnsupported(sl,
                              "a local array or structure that a function in a constraint reads");
    sir::ConstraintExpr row;
    row.kind = RowKind::Argument;
    row.type = typeOf(*e.type, sl);
    row.index = scope.argumentCount++;
    scope.arguments.push_back(
        {&e, {}, ConstraintScope::ArgumentKind::State, row.index, sir::kNone, {}});
    return addConstraintRow(std::move(row));
}

Row Lowerer::addConstraintRow(sir::ConstraintExpr row) {
    const Row id{static_cast<std::uint32_t>(design_.constraintExprs.size())};
    design_.constraintExprs.push_back(std::move(row));
    return id;
}

// The object that `this` is in the expression: of the block in a class, and
// otherwise the caller's, if it has one.
std::optional<Row> Lowerer::constraintReceiver(ConstraintScope& scope, slang::SourceLocation sl) {
    if (scope.receiver) return scope.receiver;
    sir::ConstraintExpr row;
    if (scope.kind == ConstraintScope::Kind::Class) {
        row.kind = RowKind::Field;  // With no path: the object itself.
        row.type = sir::classType(scope.owner);
    } else {
        if (!hasClassReceiver()) return {};
        const auto self = classReceiver(sl);
        row.kind = RowKind::Argument;
        row.type = self.type;
        row.index = scope.argumentCount++;
        scope.arguments.push_back(
            {nullptr, {}, ConstraintScope::ArgumentKind::State, row.index, sir::kNone, self});
    }
    scope.receiver = addConstraintRow(std::move(row));
    return scope.receiver;
}

Row Lowerer::constraintCallRow(const ast::Expression& e, ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    const auto type = typeOf(*e.type, sl);
    if (!sir::isIntegral(type) || type.width == 0)
        constraintUnsupported(sl, "a value of this type in a constraint");
    if (type.width > 64) constraintUnsupported(sl, "a value wider than 64 bits in a constraint");
    ConstraintFunction function;
    if (const auto receiver = constraintReceiver(scope, sl)) function.operands.push_back(*receiver);
    function.method = !function.operands.empty();
    // What can be invalid is checked first, inside out, but for a part that a
    // condition can leave out: evaluating it is the function's own (18.5.12).
    std::vector<const ast::Expression*> checks;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_base_of_v<ast::Expression, T>) {
            if (const auto row = constraintInput(node, scope)) {
                function.inputs.push_back(&node);
                function.operands.push_back(*row);
                return;
            }
            if constexpr (std::is_same_v<T, ast::ConditionalExpression>) {
                for (const auto& condition : node.conditions)
                    condition.expr->visit(self);
                const auto held = checks;
                node.left().visit(self);
                node.right().visit(self);
                checks = held;
                return;
            } else if constexpr (std::is_same_v<T, ast::BinaryExpression>) {
                node.left().visit(self);
                const auto held = checks;
                node.right().visit(self);
                if (node.op == ast::BinaryOperator::LogicalAnd ||
                    node.op == ast::BinaryOperator::LogicalOr ||
                    node.op == ast::BinaryOperator::LogicalImplication)
                    checks = held;
                return;
            } else {
                self.visitDefault(node);
                if (canBeInvalid(node)) checks.push_back(&node);
            }
        } else {
            self.visitDefault(node);
        }
    });
    e.visit(visitor);
    const auto call = [&](const ConstraintFunction& made, sir::Type result, bool valid) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Call;
        row.type = result;
        row.operands = made.operands;
        row.subroutine = constraintFunction(e, made, checks, valid, scope);
        return addConstraintRow(std::move(row));
    };
    if (checks.empty()) return call(function, type, false);
    // The validity takes only the inputs that decide it: with none that is
    // random it is known before anything is chosen, as that of a snapshot is.
    ConstraintFunction validity;
    validity.method = function.method;
    if (function.method) validity.operands.push_back(function.operands.front());
    const auto reads = [&](const ast::Expression* input) {
        bool found = false;
        auto finder = ast::makeVisitor([&](auto& self, const auto& node) {
            using T = std::remove_cvref_t<decltype(node)>;
            if constexpr (std::is_base_of_v<ast::Expression, T>) found = found || &node == input;
            if (!found) self.visitDefault(node);
        });
        for (const auto* access : checks)
            if (const auto* called = access->as_if<ast::CallExpression>())
                called->thisClass()->visit(finder);
            else
                access->visit(finder);
        return found;
    };
    for (std::size_t k = 0; k < function.inputs.size(); ++k) {
        if (!reads(function.inputs[k])) continue;
        validity.inputs.push_back(function.inputs[k]);
        validity.operands.push_back(function.operands[k + (function.method ? 1 : 0)]);
    }
    const auto valid = call(validity, sir::u2(1), true);
    sir::ConstraintExpr row;
    row.kind = RowKind::Operation;
    row.op = sir::ConstraintOp::CheckedState;
    row.type = type;
    row.operands = {call(function, type, false), valid};
    return addConstraintRow(std::move(row));
}

// The function that gives the value of the expression for its inputs, or with
// `valid`, whether what it reads through handles and indices is there.
sir::SubroutineId Lowerer::constraintFunction(const ast::Expression& e,
                                              const ConstraintFunction& function,
                                              std::span<const ast::Expression* const> checks,
                                              bool valid, const ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    const auto result = valid ? sir::u2(1) : typeOf(*e.type, sl);
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    sir::Subroutine made;
    made.name = b_.scope + ".$constraint" + std::to_string(id.index());
    made.automatic = true;
    made.instance = instance_;
    made.returnType = result;
    made.loc = loc(sl);
    made.blocks.resize(1);
    decltype(heldValues_) held;
    for (std::size_t k = 0; k < function.operands.size(); ++k) {
        const bool self = k == 0 && function.method;
        const auto type = design_.constraintExprs[function.operands[k].index()].type;
        const sir::FrameVarId var{static_cast<std::uint32_t>(k)};
        const auto name = self ? std::string("this") : "$input" + std::to_string(k);
        made.params.push_back({name, sir::Direction::Input, type, sir::kNone, var});
        made.frame.push_back({name, type});
        if (self) {
            made.classOwner = type.object;
            made.classRole = sir::ClassRole::Method;
        } else {
            held[function.inputs[k - (function.method ? 1 : 0)]] = {var, type};
        }
    }
    design_.subroutines.push_back(std::move(made));
    Body saved = std::move(b_);
    decltype(substitutions_) substituted;
    substitutions_.swap(substituted);
    heldValues_.swap(held);
    b_ = {};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    if (scope.kind == ConstraintScope::Kind::Class && scope.thisVar != nullptr)
        b_.frameVars[scope.thisVar] = sir::FrameVarId{0};
    const auto restore = [&] {
        b_ = std::move(saved);
        substitutions_.swap(substituted);
        heldValues_.swap(held);
    };
    try {
        const auto value = valid ? accessesHold(checks, sl) : coerce(lowerExpr(e), result, sl);
        terminate(Op::Ret, {value.op}, sl);
        finishLexical();
    } catch (...) {
        restore();
        throw;
    }
    restore();
    callees_.add(b_, id);
    return id;
}

}  // namespace kirimasim::front
