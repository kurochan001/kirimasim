// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <utility>

#include "constraint_problem.h"

namespace kirimasim::vm::detail {

// A random input remains a solver expression. An invalid state read can be
// masked by either operand of && or || (IEEE 1800-2023, Figure 18-3).
// Array sizing can also defer a leaf until the second binding phase.
inline constexpr const char* kInvalidAccess =
    "a constraint reads through a null class handle or an invalid index";
enum class GuardKind { False, True, Random, Invalid, Deferred, Fatal };
struct GuardBinding {
    GuardKind kind;
    std::uint32_t node = 0;
};

template <class Leaf, class Combine>
GuardBinding siftGuard(const sir::Design& design, sir::ConstraintExprId id, Leaf& leaf,
                       Combine& combine) {
    using CO = sir::ConstraintOp;
    const auto& row = design.constraintExprs[id.index()];
    if (row.kind != sir::ConstraintExpr::Kind::Operation ||
        (row.op != CO::BoolAnd && row.op != CO::BoolOr && row.op != CO::BoolNot))
        return leaf(id);
    const auto a = siftGuard(design, row.operands[0], leaf, combine);
    if (a.kind == GuardKind::Fatal) return a;
    if (row.op == CO::BoolNot) {
        if (a.kind == GuardKind::Invalid || a.kind == GuardKind::Deferred) return a;
        return combine(row.op, {a.node});
    }
    const auto decisive = row.op == CO::BoolAnd ? GuardKind::False : GuardKind::True;
    if (a.kind == decisive) return a;
    const auto b = siftGuard(design, row.operands[1], leaf, combine);
    if (b.kind == GuardKind::Fatal || b.kind == decisive) return b;
    if (a.kind == GuardKind::Deferred || b.kind == GuardKind::Deferred)
        return {GuardKind::Deferred};
    if (a.kind == GuardKind::Invalid || b.kind == GuardKind::Invalid) return {GuardKind::Invalid};
    if (a.kind != GuardKind::Random) return b;
    if (b.kind != GuardKind::Random) return a;
    return combine(row.op, {a.node, b.node});
}

inline bool isGuardedOperation(sir::ConstraintOp op) {
    using CO = sir::ConstraintOp;
    return op == CO::CheckedState || op == CO::Implies || op == CO::Conditional ||
           op == CO::BoolAnd || op == CO::BoolOr || op == CO::BoolNot;
}

// Snapshot validity is checked at binding, even for a soft item. The solver
// only receives values that survived the guard and ordinary solver nodes.
template <class Bind, class Node>
std::optional<std::uint32_t>
bindGuardedOperation(const sir::Design& design, sir::ConstraintExprId id, Bind bind, Node node,
                     const std::vector<bool>& isKnown, const std::vector<std::uint64_t>& values,
                     bool& invalidAccess, bool& deferred, bool& failedGuard, bool& unknownState,
                     std::string& error) {
    using CO = sir::ConstraintOp;
    const auto& row = design.constraintExprs[id.index()];
    if (row.op == CO::CheckedState) {
        const auto valid = bind(row.operands[1]);
        if (!valid) return {};
        if (!isKnown[*valid]) {
            // Known once the arguments of its function are (18.5.11).
            const auto value = bind(row.operands[0]);
            if (!value) return {};
            ConstraintNode checked;
            checked.kind = ConstraintNode::Kind::Operation;
            checked.op = CO::CheckedState;
            checked.width = row.type.width;
            checked.isSigned = sir::isSigned(row.type);
            checked.operands = {*value, *valid};
            return node(std::move(checked));
        }
        if (values[*valid] == 0) {
            invalidAccess = true;
            unknownState = false;
            error = kInvalidAccess;
            return {};
        }
        return bind(row.operands[0]);
    }

    const auto classify = [&](std::uint32_t n) -> GuardBinding {
        if (!isKnown[n]) return {GuardKind::Random, n};
        return {values[n] ? GuardKind::True : GuardKind::False, n};
    };
    const auto leaf = [&](sir::ConstraintExprId id) -> GuardBinding {
        if (const auto n = bind(id)) return classify(*n);
        if (deferred) {
            deferred = false;
            return {GuardKind::Deferred};
        }
        if (invalidAccess) {
            invalidAccess = false;
            error.clear();
            return {GuardKind::Invalid};
        }
        return {GuardKind::Fatal};
    };
    const auto combine = [&](CO op, std::vector<std::uint32_t> operands) {
        ConstraintNode expression;
        expression.kind = ConstraintNode::Kind::Operation;
        expression.op = op;
        expression.operands = std::move(operands);
        return classify(node(std::move(expression)));
    };
    const bool implication = row.op == CO::Implies;
    const bool choice = row.op == CO::Conditional;
    const auto guard =
        siftGuard(design, implication || choice ? row.operands[0] : id, leaf, combine);
    switch (guard.kind) {
        case GuardKind::Fatal: return {};
        case GuardKind::Deferred: deferred = true; return {};
        case GuardKind::Invalid:
            if (implication)
                failedGuard = true;
            else {
                // A guard that evaluates to an error, whatever its leaf
                // read, fails the call (18.5.12), as an implication's does.
                invalidAccess = true;
                unknownState = false;
                error = "a constraint condition reads an invalid state value";
            }
            return {};
        case GuardKind::False:
        case GuardKind::True:
        case GuardKind::Random: break;
    }
    if (!implication && !choice) return guard.node;
    if (guard.kind == GuardKind::True) return bind(row.operands[1]);
    if (guard.kind == GuardKind::False) {
        if (choice) return bind(row.operands[2]);
        ConstraintNode yes;
        yes.value = 1;
        return node(std::move(yes));
    }
    const auto body = bind(row.operands[1]);
    if (!body) return {};
    if (implication) return combine(CO::Implies, {guard.node, *body}).node;
    const auto other = bind(row.operands[2]);
    if (!other) return {};
    ConstraintNode result;
    result.kind = ConstraintNode::Kind::Operation;
    result.op = CO::Conditional;
    result.width = row.type.width;
    result.isSigned = sir::isSigned(row.type);
    result.operands = {guard.node, *body, *other};
    return node(std::move(result));
}
}  // namespace kirimasim::vm::detail
