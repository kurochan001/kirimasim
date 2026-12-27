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

#include "constraint_rows.h"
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

bool Lowerer::callsDesign(const ast::Expression& e) {
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const ast::CallExpression& call) {
        found = found || !call.isSystemCall();
        self.visitDefault(call);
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
        for (const auto& loop : scope.loops)
            if (&named->symbol == loop.symbol) return loopRow(loop.variable);
    if (const auto name = constraintName(e, scope);
        name && (name->random || name->handleMatch || name->iterated) &&
        !(scope.asState && name->handleMatch)) {
        if (e.type->isIntegral() && e.type->getBitWidth() > 64)
            constraintUnsupported(sl, "a random value of more than 64 bits that a function in a "
                                      "constraint reads");
        if (e.type->isIntegral()) return constraintRow(e, scope);
        // Of the state, whichever object the handle holds.
        const bool random =
            name->random || std::ranges::any_of(name->others, &ConstraintName::random);
        if (!random && !name->iterated) return {};
        // A handle is of the state, and so are those of an array; what their
        // objects hold is chosen. The function has no element of a reduction.
        const ast::Type* leaf = e.type;
        while (leaf->isUnpackedArray())
            leaf = leaf->getArrayElementType();
        if (!leaf->isClass() || name->iterated)
            constraintUnsupported(sl, e.type->isUnpackedArray()
                                          ? "a random array that a function in a constraint reads "
                                            "whole"
                                          : "a random value of this type that a function in a "
                                            "constraint reads");
    }
    // The size of a random array, and its reductions (18.4, 18.5.7.2).
    if (const auto* call = e.as_if<ast::CallExpression>();
        call != nullptr && call->isSystemCall() && !call->arguments().empty() &&
        call->arguments().front()->type->isUnpackedArray() && !readsKeys(*call)) {
        const auto name = constraintName(*call->arguments().front(), scope);
        if (name && (name->random || name->handleMatch || name->iterated) &&
            !(scope.asState && name->handleMatch))
            return constraintRow(e, scope);
    }
    if (scope.kind == ConstraintScope::Kind::Class || named == nullptr ||
        !findFrameVar(named->symbol))
        return {};
    // A variable of the calling body, taken with the other values of the state.
    sir::ConstraintExpr row;
    row.kind = RowKind::Argument;
    row.type = typeOf(*e.type, sl);
    row.index = scope.argumentCount++;
    scope.arguments.push_back(
        {&e, {}, ConstraintScope::ArgumentKind::State, row.index, sir::kNone, {}});
    return rows_.addWhole(std::move(row));
}

// A fixed-size array or a structure of the calling body is an input for each of
// its values, as an argument of a call is (SIR_SPEC.md 8).
bool Lowerer::localAggregate(const ast::Expression& e, ConstraintScope& scope,
                             ConstraintFunction& function) {
    const auto* named = e.as_if<ast::NamedValueExpression>();
    if (scope.kind == ConstraintScope::Kind::Class || named == nullptr || !isAggregate(*e.type) ||
        !(findFrameVar(named->symbol) || b_.structFrames.contains(&named->symbol)))
        return false;
    if (std::ranges::any_of(function.inputs,
                            [&](const auto* input) { return readsAggregate(e, input); }))
        return true;
    auto local = std::ranges::find(scope.aggregates, &named->symbol,
                                   &decltype(scope.aggregates)::value_type::first);
    if (local == scope.aggregates.end()) {
        const auto sl = e.sourceRange.start();
        std::vector<sir::Type> types;
        singleTypes(*e.type, types, sl);
        scope.arguments.push_back({&e,
                                   {},
                                   ConstraintScope::ArgumentKind::Aggregate,
                                   scope.argumentCount,
                                   sir::kNone,
                                   {}});
        std::vector<Row> rows;
        for (const auto type : types) {
            sir::ConstraintExpr row;
            row.kind = RowKind::Argument;
            row.type = type;
            row.index = scope.argumentCount++;
            rows.push_back(rows_.addWhole(std::move(row)));
        }
        local = scope.aggregates.insert(local, {&named->symbol, std::move(rows)});
    }
    function.inputs.insert(function.inputs.end(), local->second.size(), &e);
    function.operands.insert(function.operands.end(), local->second.begin(), local->second.end());
    return true;
}

// Whether an expression is the local array or structure that an input is.
bool Lowerer::readsAggregate(const ast::Expression& e, const ast::Expression* input) {
    const auto* named = e.as_if<ast::NamedValueExpression>();
    const auto* of = input != nullptr ? input->as_if<ast::NamedValueExpression>() : nullptr;
    return named != nullptr && of != nullptr && &named->symbol == &of->symbol &&
           isAggregate(*e.type);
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
    scope.receiver = rows_.addWhole(std::move(row));
    return scope.receiver;
}

Row Lowerer::constraintCallRow(const ast::Expression& e, ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    const auto type = typeOf(*e.type, sl);
    // A string can be the key of an associative array.
    if (type.kind != sir::TypeKind::String && (!sir::isIntegral(type) || type.width == 0))
        constraintUnsupported(sl, "a value of this type in a constraint");
    if (type.width > 64)
        constraintUnsupported(sl, "a function that gives more than 64 bits in a constraint");
    return constraintFunctionRow(e, type, scope, [&] { return coerce(lowerExpr(e), type, sl); });
}

// The inputs of a function that gives the value of the expression.
Lowerer::ConstraintFunction Lowerer::constraintInputs(const ast::Expression& e,
                                                      ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    ConstraintFunction function;
    if (const auto receiver = constraintReceiver(scope, sl)) function.operands.push_back(*receiver);
    function.method = !function.operands.empty();
    auto& checks = function.checks;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_base_of_v<ast::Expression, T>) {
            if (localAggregate(node, scope, function)) return;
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
                if constexpr (std::is_same_v<T, ast::CallExpression>) {
                    // The keys of an associative array are of the state: the
                    // function reads the array, for them alone.
                    if (readsKeys(node)) {
                        const auto* array = node.arguments().front();
                        if (const auto name = constraintName(*array, scope)) {
                            for (const auto& of : name->indices)
                                for (const auto& index : of)
                                    if (index.selector != nullptr) index.selector->visit(self);
                            for (const auto* access : checkedAccesses(*array))
                                checks.push_back(access);
                            for (const auto* argument : node.arguments().subspan(1))
                                argument->visit(self);
                            return;
                        }
                    }
                }
                const auto held = checks;
                self.visitDefault(node);
                if constexpr (std::is_same_v<T, ast::CallExpression>) {
                    if (hasIterator(node)) {
                        checks = held;
                        for (const auto* access : checkedAccesses(*node.arguments().front()))
                            checks.push_back(access);
                    }
                }
                if (canBeInvalid(node)) checks.push_back(&node);
            }
        } else {
            self.visitDefault(node);
        }
    });
    e.visit(visitor);
    return function;
}

Row Lowerer::functionCall(const ConstraintFunction& function, sir::Type result,
                          const ConstraintScope& scope, slang::SourceLocation sl,
                          slang::function_ref<Val()> gives) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Call;
    row.type = result;
    row.operands = function.operands;
    row.subroutine = constraintFunction(function, result, &scope, sl, gives);
    return rows_.addWhole(std::move(row));
}

Row Lowerer::constraintFunctionRow(const ast::Expression& e, sir::Type type, ConstraintScope& scope,
                                   slang::function_ref<Val()> body) {
    const auto sl = e.sourceRange.start();
    const auto function = constraintInputs(e, scope);
    if (function.checks.empty()) return functionCall(function, type, scope, sl, body);
    if (type.kind == sir::TypeKind::String)
        constraintUnsupported(sl, "a string key that is read through a handle or an index");
    const auto valid = validityRow(function, scope, sl);
    sir::ConstraintExpr row;
    row.kind = RowKind::Operation;
    row.op = CO::CheckedState;
    row.type = type;
    row.operands = {functionCall(function, type, scope, sl, body), valid};
    return rows_.addWhole(std::move(row));
}

// One that is read through a null handle or an invalid index names no object;
// the state read through it meets the error itself (18.5.12).
Row Lowerer::objectMatchRow(const ast::Expression& handle, ConstraintScope& scope) {
    const auto sl = handle.sourceRange.start();
    const auto bit = sir::u2(1);
    const bool outer = std::exchange(scope.asState, true);
    auto function = constraintInputs(handle, scope);
    scope.asState = outer;
    if (!scope.object) constraintUnsupported(sl, "a handle outside randomize() with");
    const auto object = *scope.object;
    sir::ConstraintExpr row;
    row.kind = RowKind::Argument;
    row.type = object.type;
    row.index = scope.argumentCount++;
    scope.arguments.push_back(
        {nullptr, {}, ConstraintScope::ArgumentKind::State, row.index, sir::kNone, object});
    const sir::FrameVarId var{static_cast<std::uint32_t>(function.operands.size())};
    function.inputs.push_back(nullptr);
    function.operands.push_back(rows_.addWhole(std::move(row)));
    const auto same = functionCall(function, bit, scope, sl, [&] {
        const auto held = emit(Op::Fload, object.type, {Operand::frame(var)}, sl);
        return coerce(compareValues(Op::Eq, lowerExpr(handle), held, sl), bit, sl);
    });
    if (function.checks.empty()) return same;
    return operation(rows_, CO::BoolAnd, bit, {validityRow(function, scope, sl), same});
}

// The validity takes only the inputs that decide it: with none that is random
// it is known before anything is chosen, as that of a snapshot is.
Row Lowerer::validityRow(const ConstraintFunction& function, const ConstraintScope& scope,
                         slang::SourceLocation sl) {
    const auto& checks = function.checks;
    ConstraintFunction validity;
    validity.method = function.method;
    if (function.method) validity.operands.push_back(function.operands.front());
    const auto reads = [&](const ast::Expression* input) {
        bool found = false;
        auto finder = ast::makeVisitor([&](auto& self, const auto& node) {
            using T = std::remove_cvref_t<decltype(node)>;
            if constexpr (std::is_base_of_v<ast::Expression, T>)
                found = found || &node == input || readsAggregate(node, input);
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
    return functionCall(validity, sir::u2(1), scope, sl, [&] { return accessesHold(checks, sl); });
}

Row Lowerer::stringOrderRow(Row left, Row right, slang::SourceLocation sl) {
    ConstraintFunction function;
    function.operands = {left, right};
    function.inputs = {nullptr, nullptr};
    const auto text = [&](std::uint32_t k) {
        return emit(Op::Fload, sir::Type{sir::TypeKind::String, 0},
                    {Operand::frame(sir::FrameVarId{k})}, sl);
    };
    sir::ConstraintExpr row;
    row.kind = RowKind::Call;
    row.type = sir::u2(1);
    row.operands = function.operands;
    row.subroutine = constraintFunction(function, row.type, nullptr, sl, [&] {
        const auto first = text(0), second = text(1);
        return coerce(compareValues(Op::Lt, first, second, sl), sir::u2(1), sl);
    });
    return rows_.addWhole(std::move(row));
}

// The function of the inputs that returns what the body gives.
sir::SubroutineId Lowerer::constraintFunction(const ConstraintFunction& function, sir::Type result,
                                              const ConstraintScope* scope,
                                              slang::SourceLocation sl,
                                              slang::function_ref<Val()> body) {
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
            const auto* input = function.inputs[k - (function.method ? 1 : 0)];
            if (input != nullptr) held[input] = {var, type};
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
    if (scope != nullptr && scope->kind == ConstraintScope::Kind::Class &&
        scope->thisVar != nullptr)
        b_.frameVars[scope->thisVar] = sir::FrameVarId{0};
    const auto restore = [&] {
        b_ = std::move(saved);
        substitutions_.swap(substituted);
        heldValues_.swap(held);
    };
    // The arrays and structures among the inputs, from their values.
    const auto assemble = [&] {
        for (std::size_t k = 0; k < function.inputs.size();) {
            const auto* input = function.inputs[k];
            std::vector<Val> values;
            for (; k < function.inputs.size() && function.inputs[k] == input && input != nullptr &&
                   isAggregate(*input->type);
                 ++k) {
                const sir::FrameVarId var{
                    static_cast<std::uint32_t>(k + (function.method ? 1 : 0))};
                values.push_back(emit(Op::Fload, frameVar(var).type, {Operand::frame(var)}, sl));
            }
            if (values.empty()) {
                ++k;
                continue;
            }
            const auto storage = tempStorage(*input->type, sl);
            std::span<const Val> rest{values};
            storeValues(storage, *input->type, rest, sl);
            std::vector<sir::ArrayDim> dims;
            auto& frames =
                recordOf(arrayElement(*input->type, dims)) ? b_.structFrames : b_.frameVars;
            frames[&input->as<ast::NamedValueExpression>().symbol] = storage.var;
        }
    };
    try {
        assemble();
        const auto value = body();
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
