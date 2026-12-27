// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "constraint_calls.h"

#include <algorithm>

#include "kirimasim/sir/constraints.h"

namespace kirimasim::vm::detail {
namespace {
using Kind = ConstraintNode::Kind;
using CO = sir::ConstraintOp;

/// The variables that an item reads: as arguments of its functions, and
/// otherwise. One that it reads both ways is an argument.
struct Reads {
    std::vector<std::uint32_t> arguments, others;
    bool calls = false;
};

Reads readsOf(const ConstraintProblem& p, std::uint32_t root, std::vector<std::uint8_t>& mark) {
    // A node's marks: reached under a call, and reached outside one.
    constexpr std::uint8_t under = 1, outside = 2;
    Reads reads;
    std::vector<std::uint32_t> touched;
    const auto walk = [&](std::vector<std::uint32_t> todo, std::uint8_t as,
                          std::vector<std::uint32_t>& calls) {
        while (!todo.empty()) {
            const auto n = todo.back();
            todo.pop_back();
            if ((mark[n] & as) != 0) continue;
            if (mark[n] == 0) touched.push_back(n);
            mark[n] |= as;
            const auto& node = p.nodes[n];
            if (node.kind == Kind::Call && as == outside) {
                calls.insert(calls.end(), node.operands.begin(), node.operands.end());
                reads.calls = true;
                continue;
            }
            if (node.kind == Kind::Variable)
                (as == under ? reads.arguments : reads.others).push_back(node.variable);
            todo.insert(todo.end(), node.operands.begin(), node.operands.end());
        }
    };
    std::vector<std::uint32_t> calls, none;
    walk({root}, outside, calls);
    walk(calls, under, none);
    for (const auto n : touched)
        mark[n] = 0;
    for (auto* list : {&reads.arguments, &reads.others}) {
        std::ranges::sort(*list);
        const auto rest = std::ranges::unique(*list);
        list->erase(rest.begin(), rest.end());
    }
    std::erase_if(reads.others,
                  [&](std::uint32_t v) { return std::ranges::binary_search(reads.arguments, v); });
    return reads;
}
}  // namespace

bool hasCalls(const ConstraintProblem& p) {
    return std::ranges::any_of(p.nodes, [](const auto& n) { return n.kind == Kind::Call; });
}

CallSets::CallSets(const ConstraintProblem& p, std::vector<std::optional<std::uint64_t>> given)
    : p_(p), given_(std::move(given)) {
    given_.resize(p.variables.size());
    // A graph of the variables and then of the items: an argument stands
    // before each item that calls with it, the item one set before the other
    // variables it reads, and `solve before` keeps its variables in one set or
    // in its order. The set of each is its longest way to an end.
    const auto count = p.variables.size();
    struct Edge {
        std::uint32_t to;
        std::uint32_t steps;
    };
    std::vector<std::vector<Edge>> next(count + p.items.size());
    std::vector<Reads> reads(p.items.size());
    std::vector<std::uint8_t> mark(p.nodes.size());
    const auto open = [&](std::uint32_t v) { return !given_[v].has_value(); };
    for (std::size_t i = 0; i < p.items.size(); ++i) {
        auto& read = reads[i] = readsOf(p, p.items[i].node, mark);
        std::erase_if(read.arguments, [&](std::uint32_t v) { return !open(v); });
        std::erase_if(read.others, [&](std::uint32_t v) { return !open(v); });
        const auto item = static_cast<std::uint32_t>(count + i);
        for (const auto v : read.arguments)
            next[v].push_back({item, 1});
        for (const auto v : read.others)
            if (!read.arguments.empty()) next[item].push_back({v, 0});
    }
    for (const auto& [first, after] : p.orders)
        if (open(first) && open(after)) next[first].push_back({after, 0});
    std::vector<std::uint32_t> height(next.size());
    std::vector<std::uint8_t> state(next.size());  // Unvisited, open, done.
    for (std::uint32_t root = 0; root < next.size(); ++root) {
        if (state[root] != 0) continue;
        std::vector<std::pair<std::uint32_t, std::size_t>> stack{{root, 0}};
        state[root] = 1;
        while (!stack.empty()) {
            const auto at = stack.back().first;
            if (const auto k = stack.back().second++; k < next[at].size()) {
                const auto to = next[at][k].to;
                if (state[to] == 1) {
                    status_ = sir::validConstraintOrdering(count, p.orders) ? Status::CircularCalls
                                                                            : Status::CircularOrder;
                    return;
                }
                if (state[to] == 0) {
                    state[to] = 1;
                    stack.emplace_back(to, 0);
                }
                continue;
            }
            for (const auto& edge : next[at])
                height[at] = std::max(height[at], height[edge.to] + edge.steps);
            state[at] = 2;
            stack.pop_back();
        }
    }
    variables_.assign(height.begin(), height.begin() + static_cast<std::ptrdiff_t>(count));
    top_ = count == 0 ? 0 : std::ranges::max(variables_);
    // An item belongs to the last set that it reads a variable of; one that
    // reads arguments alone, to the set after theirs.
    items_.resize(p.items.size());
    for (std::size_t i = 0; i < p.items.size(); ++i) {
        const auto& read = reads[i];
        auto set = top_;
        for (const auto v : read.arguments)
            set = std::min(set, variables_[v] - 1);
        for (const auto v : read.others)
            set = std::min(set, variables_[v]);
        items_[i] = set;
    }
}

CallSets::Part CallSets::begin(std::uint32_t set, std::vector<std::uint32_t>& numbers) const {
    Part part;
    part.problem.cyclesBound = true;
    part.number.assign(p_.nodes.size(), kNew);
    part.variable.assign(p_.variables.size(), sir::kNone);
    numbers.clear();
    for (std::uint32_t v = 0; v < p_.variables.size(); ++v) {
        if (given_[v] || variables_[v] != set) continue;
        part.variable[v] = static_cast<std::uint32_t>(numbers.size());
        numbers.push_back(v);
        part.problem.variables.push_back(p_.variables[v]);
    }
    return part;
}

/// The next operand of a node to do, or nothing once the rest is of no use:
/// the first operand of `&&`, `||`, `->` and the conditional can leave others
/// out, and so can the validity of a CheckedState, which is its second.
std::optional<std::uint32_t> CallSets::next(const Part& part, Step& step) const {
    const auto& node = p_.nodes[step.node];
    const auto count = static_cast<std::uint32_t>(node.operands.size());
    if (step.operands >= count) return {};
    const bool checked = node.kind == Kind::Operation && node.op == CO::CheckedState;
    if (step.operands == 1 && node.kind == Kind::Operation) {
        const auto first = part.number[node.operands[checked ? 1 : 0]];
        const bool invalid = first == kInvalid, known = !invalid && part.isKnown[first];
        const bool holds = known && part.known[first] != 0;
        const bool decided = node.op == CO::BoolAnd   ? known && !holds
                             : node.op == CO::BoolOr  ? holds
                             : node.op == CO::Implies ? invalid || (known && !holds)
                             : checked                ? invalid || (known && !holds)
                                                      : false;
        if (decided) return {};
        if (node.op == CO::Conditional && (invalid || known)) {
            step.operands = count;
            if (invalid) return {};
            return node.operands[holds ? 1 : 2];
        }
    }
    const auto at = step.operands++;
    return node.operands[checked ? 1 - at : at];
}

bool CallSets::argumentsHold(const Part& part, const ConstraintNode& node) const {
    return std::ranges::none_of(node.operands,
                                [&](std::uint32_t o) { return part.number[o] == kInvalid; });
}

void CallSets::add(Part& part, std::uint32_t node, std::uint32_t set,
                   std::span<const std::uint64_t> chosen) const {
    auto copy = p_.nodes[node];
    if (copy.kind == Kind::Variable) {
        if (given_[copy.variable] || variables_[copy.variable] > set) {
            addValue(part, node, chosen[copy.variable]);
            return;
        }
        copy.variable = part.variable[copy.variable];
    }
    // One that a known operand decides is that value, one with an invalid
    // operand that nothing masks is invalid itself (18.5.12).
    const auto state = [&](std::size_t k) -> std::optional<std::uint64_t> {
        const auto n = part.number[copy.operands[k]];
        if (n == kNew || n == kInvalid || !part.isKnown[n]) return {};
        return part.known[n];
    };
    if (copy.kind == Kind::Operation) {
        const auto first = state(copy.op == CO::CheckedState ? 1 : 0);
        const auto either = [&](bool wanted) {
            const auto second = state(1);
            return (first && (*first != 0) == wanted) || (second && (*second != 0) == wanted);
        };
        if (copy.op == CO::BoolAnd && either(false)) return addValue(part, node, 0);
        if (copy.op == CO::BoolOr && either(true)) return addValue(part, node, 1);
        if (copy.op == CO::Implies && first && *first == 0) return addValue(part, node, 1);
        if (copy.op == CO::CheckedState && first && *first == 0) {
            part.number[node] = kInvalid;
            return;
        }
        std::optional<std::uint32_t> same;
        if (copy.op == CO::CheckedState) same = copy.operands[0];
        if (copy.op == CO::Conditional && first) same = copy.operands[*first != 0 ? 1 : 2];
        if (same) {
            part.number[node] = part.number[*same];
            return;
        }
    }
    if (!argumentsHold(part, copy)) {
        part.number[node] = kInvalid;
        return;
    }
    for (auto& operand : copy.operands)
        operand = part.number[operand];
    part.number[node] =
        appendConstraintNode(part.problem, std::move(copy), part.isKnown, part.known, true);
}

void CallSets::addValue(Part& part, std::uint32_t node, std::uint64_t value) const {
    ConstraintNode constant;
    constant.width = p_.nodes[node].width;
    constant.isSigned = p_.nodes[node].isSigned;
    constant.value = value;
    part.number[node] =
        appendConstraintNode(part.problem, std::move(constant), part.isKnown, part.known, true);
}

void CallSets::finish(Part& part, std::uint32_t set) const {
    for (std::size_t i = 0; i < p_.items.size(); ++i) {
        if (items_[i] != set) continue;
        auto item = p_.items[i];
        item.node = part.number[item.node];
        part.problem.items.push_back(item);
    }
    for (const auto& [first, after] : p_.orders)
        if (part.variable[first] != sir::kNone && part.variable[after] != sir::kNone)
            part.problem.orders.emplace_back(part.variable[first], part.variable[after]);
}

}  // namespace kirimasim::vm::detail
