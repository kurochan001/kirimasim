// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/valsem/expression_coverage.h"
#include <cstddef>

namespace kirimasim::valsem {
namespace {
struct Operand {
    Logic truth;
    std::size_t begin;
    std::size_t end;
};

bool skipsRight(ExpressionOp op, Logic left) {
    return (op == ExpressionOp::And && left == Logic::Zero) ||
           (op == ExpressionOp::Or && left == Logic::One) ||
           (op == ExpressionOp::Implies && left == Logic::Zero);
}

Logic binary(ExpressionOp op, Logic left, Logic right) {
    using enum ExpressionOp;
    switch (op) {
        case And: return logicAnd(left, right);
        case Or: return logicOr(left, right);
        case Implies: return logicOr(logicNot(left), right);
        case Equivalent: return logicXnor(left, right);
        default: return Logic::X;
    }
}
}  // namespace

std::optional<std::vector<ExpressionArm>> expressionCoverage(std::span<const ExpressionOp> shape,
                                                             std::span<const Logic> values) {
    using enum ExpressionArm;
    if (values.size() < 2) return std::nullopt;
    std::vector<ExpressionArm> arms;
    std::vector<Operand> stack;
    // Start by treating every known term as deciding. At each operator
    // test each edge on its own. An insensitive edge rules out every
    // candidate below it, including candidates inside a negation.
    const auto mask = [&](Operand operand) {
        for (auto i = operand.begin; i < operand.end; ++i) {
            if (arms[i] == True) arms[i] = TrueMasked;
            if (arms[i] == False) arms[i] = FalseMasked;
        }
    };
    for (const auto op : shape) {
        if (op == ExpressionOp::Term) {
            const auto i = arms.size();
            if (i == values.size()) return std::nullopt;
            const auto value = isKnown(values[i]) ? values[i] : Logic::X;
            arms.push_back(value == Logic::One ? True : value == Logic::Zero ? False : Unknown);
            stack.push_back({value, i, i + 1});
            continue;
        }
        if (stack.empty()) return std::nullopt;
        if (op == ExpressionOp::Not) {
            stack.back().truth = logicNot(stack.back().truth);
            continue;
        }
        if (stack.size() < 2 || op > ExpressionOp::Equivalent) return std::nullopt;
        const auto right = stack.back();
        stack.pop_back();
        const auto left = stack.back();
        const bool skipped = skipsRight(op, left.truth);
        if (skipped) {
            for (auto i = right.begin; i < right.end; ++i)
                arms[i] = Skipped;
        }
        const auto other = skipped ? Logic::X : right.truth;
        const auto result = binary(op, left.truth, other);
        if (!isKnown(result) || binary(op, logicNot(left.truth), other) == result) mask(left);
        if (!skipped && (!isKnown(result) || binary(op, left.truth, logicNot(other)) == result))
            mask(right);
        stack.back() = {result, left.begin, right.end};
    }
    if (stack.size() != 1 || arms.size() != values.size()) return std::nullopt;
    return arms;
}
}  // namespace kirimasim::valsem
