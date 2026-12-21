// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"

namespace kirimasim::kernel {
namespace {
constexpr std::uint8_t unknown = 2;
std::uint8_t invert(std::uint8_t value) { return value < unknown ? 1U - value : unknown; }

// Truth values in the encoding of service 23. A skipped term can
// contain any bits, including 3. Its enclosing operator decides the
// result without using that subtree.
std::uint8_t combine(char op, std::uint8_t left, std::uint8_t right) {
    if (op == '=') return left >= unknown || right >= unknown ? unknown : left == right;
    if (op == '>') left = invert(left);
    const std::uint8_t controlling = op == '&' ? 0 : 1;
    if (left == controlling || right == controlling) return controlling;
    return left >= unknown || right >= unknown ? unknown : left;
}

bool shortCircuit(char op, std::uint8_t left) {
    return op == '|' ? left == 1 : (op == '&' || op == '>') && left == 0;
}
}  // namespace

bool Coverage::bindExpression(std::string_view shape, std::span<const ExpressionTerm> terms,
                              std::uint32_t first) {
    if (terms.size() < 2 || shape.size() > UINT32_MAX) return false;
    Expression expression{{}, (terms.size() + 31) / 32};
    auto& nodes = expression.nodes;
    nodes.reserve(shape.size());
    std::vector<std::uint32_t> stack;
    std::uint32_t term = 0;
    for (const char op : shape) {
        const auto here = static_cast<std::uint32_t>(nodes.size());
        if (op == 't') {
            if (term == terms.size()) return false;
            const auto& flags = terms[term];
            const auto count = flags.constant ? 1U : 4U + flags.fourState + flags.maySkip;
            if (first > UINT32_MAX - count || first + count > codeCounts_.size()) return false;
            nodes.push_back(
                {op, term++, flags.constant ? UINT32_MAX : first, flags.fourState, flags.maySkip});
            first += count;
        } else {
            if (op != '!') {
                if (stack.size() < 2 || std::string_view("&|>=").find(op) == std::string_view::npos)
                    return false;
                stack.pop_back();
            }
            if (stack.empty()) return false;
            nodes.push_back({op, stack.back()});
            stack.pop_back();
        }
        stack.push_back(here);
    }
    if (term != terms.size() || stack.size() != 1) return false;
    expressions_.push_back(std::move(expression));
    return true;
}

std::size_t Coverage::expressionWords(std::uint32_t expression) const {
    return expression < expressions_.size() ? expressions_[expression].words : 0;
}

bool Coverage::hitExpression(std::uint32_t expression, std::span<const std::uint64_t> states) {
    if (states.empty() || states.size() != expressionWords(expression)) return false;
    auto& nodes = expressions_[expression].nodes;
    // Postfix order gives each operator both operand truths. No expression
    // or side effect in the design is re-evaluated here.
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        auto& node = nodes[i];
        if (node.op == 't')
            node.value = (states[node.index / 32] >> (2 * (node.index % 32))) & 3;
        else if (node.op == '!')
            node.value = invert(nodes[node.index].value);
        else
            node.value = combine(node.op, nodes[node.index].value, nodes[i - 1].value);
    }
    // Walk back down the tree. A skipped right operand is unknown for
    // the left's decision. Otherwise a controlling right value masks
    // the left. An unknown result masks all known terms below it.
    nodes.back().skipped = nodes.back().masked = false;
    for (auto i = nodes.size(); i-- > 0;) {
        auto& node = nodes[i];
        if (node.op == 't') {
            if (node.skipped ? !node.maySkip : node.value > (node.fourState ? 2 : 1)) return false;
            continue;
        }
        auto& left = nodes[node.index];
        left.skipped = node.skipped;
        left.masked = node.masked || node.value == unknown;
        if (node.op == '!') continue;
        auto& right = nodes[i - 1];
        right.skipped = node.skipped || shortCircuit(node.op, left.value);
        right.masked = left.masked;
        if (!right.skipped && node.op != '=' && right.value == (node.op == '&' ? 0 : 1))
            left.masked = true;
    }
    // Only after validation can a term affect a counter. Constant
    // terms participate in decisions but have no measured row.
    for (const auto& node : nodes) {
        if (node.first == UINT32_MAX) continue;
        const auto arm = node.skipped            ? 4U + node.fourState
                         : node.value == unknown ? 4U
                                                 : 2U * node.masked + (node.value == 0);
        hitCode(node.first + arm);
    }
    return true;
}
}  // namespace kirimasim::kernel
