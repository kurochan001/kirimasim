// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "constraint_choice.h"

#include <algorithm>
#include <utility>

namespace kirimasim::vm::detail {

using CO = sir::ConstraintOp;
using Kind = ConstraintNode::Kind;

std::uint32_t NodeMaker::append(ConstraintNode n) {
    return appendConstraintNode(problem_, std::move(n), isKnown_, known_, fold_);
}

std::uint32_t NodeMaker::constant(std::uint32_t width, std::uint64_t value) {
    ConstraintNode n;
    n.width = width;
    n.value = value;
    return append(std::move(n));
}

std::uint32_t NodeMaker::operation(CO op, std::vector<std::uint32_t> operands) {
    ConstraintNode n;
    n.kind = Kind::Operation;
    n.op = op;
    n.operands = std::move(operands);
    return append(std::move(n));
}

std::uint32_t NodeMaker::all(std::optional<std::uint32_t> a, std::uint32_t b) {
    return a && *a != b ? operation(CO::BoolAnd, {*a, b}) : b;
}

std::optional<std::uint32_t> NodeMaker::validity(std::uint32_t node) const {
    const auto found = validity_.find(node);
    return found == validity_.end() ? std::nullopt : std::optional{found->second};
}

// What an operation needs of its operands (18.5.12, Figure 18-3).
std::optional<std::uint32_t> NodeMaker::validityOf(const ConstraintNode& n) {
    const auto of = [&](std::size_t k) { return validity(n.operands[k]); };
    const auto either = [&](std::uint32_t a, std::uint32_t b) {
        return operation(CO::BoolOr, {a, b});
    };
    const auto isNot = [&](std::size_t k) { return operation(CO::BoolNot, {n.operands[k]}); };
    if (n.kind == Kind::Operation && (n.op == CO::BoolAnd || n.op == CO::BoolOr)) {
        const auto a = of(0), b = of(1);
        if (!a && !b) return {};
        // The value of an operand that decides without the other one.
        const auto decides = [&](std::size_t k) {
            return n.op == CO::BoolOr ? n.operands[k] : isNot(k);
        };
        if (!b) return either(*a, decides(1));
        if (!a) return either(*b, decides(0));
        return either(operation(CO::BoolAnd, {*a, *b}),
                      either(operation(CO::BoolAnd, {*a, decides(0)}),
                             operation(CO::BoolAnd, {*b, decides(1)})));
    }
    if (n.kind == Kind::Operation && n.op == CO::Implies) {
        const auto a = of(0), b = of(1);
        if (!b) return a;
        return all(a, either(isNot(0), *b));
    }
    if (n.kind == Kind::Operation && n.op == CO::Conditional) {
        const auto a = of(0), yes = of(1), no = of(2);
        if (!yes && !no) return a;
        const auto one = [&] { return constant(1, 1); };
        return all(
            a, operation(CO::Conditional, {n.operands[0], yes ? *yes : one(), no ? *no : one()}));
    }
    std::optional<std::uint32_t> every;
    for (const auto operand : n.operands)
        if (const auto valid = validity(operand)) every = all(every, *valid);
    // What a function decides is known once its arguments are chosen, and is
    // then an error of the constraint (18.5.11).
    if (n.kind == Kind::Operation && n.op == CO::CheckedState && !readsCall(n.operands[1]))
        every = all(every, n.operands[1]);
    return every;
}

std::uint32_t NodeMaker::make(ConstraintNode n) {
    const bool checked = n.kind == Kind::Operation && n.op == CO::CheckedState;
    std::optional<std::uint32_t> valid;
    if (checked || (!validity_.empty() && !n.operands.empty())) valid = validityOf(n);
    const auto made = append(std::move(n));
    if (valid && !isKnown_[made]) validity_[made] = *valid;
    return made;
}

bool NodeMaker::readsCall(std::uint32_t node) const {
    std::vector<bool> seen(node + std::size_t{1});
    std::vector<std::uint32_t> pending{node};
    while (!pending.empty()) {
        const auto at = pending.back();
        pending.pop_back();
        if (seen[at]) continue;
        seen[at] = true;
        const auto& n = problem_.nodes[at];
        if (n.kind == Kind::Call) return true;
        pending.insert(pending.end(), n.operands.begin(), n.operands.end());
    }
    return false;
}

std::uint32_t NodeMaker::select(std::uint32_t subject, std::vector<Element> elements,
                                const ConstraintNode& like) {
    const auto key = [&](const Element& e) { return known_[e.key]; };
    std::ranges::sort(elements, {}, key);
    const auto& of = problem_.nodes[subject];
    const auto sign = of.isSigned ? std::uint64_t{1} << (of.width - 1) : 0;
    ConstraintNode chosen = like;
    chosen.kind = Kind::Operation;
    chosen.op = CO::Select;
    chosen.operands = {subject};
    ConstraintNode inside;
    inside.kind = Kind::Operation;
    inside.op = CO::Inside;
    inside.operands = {subject};
    for (std::size_t k = 0; k < elements.size(); ++k) {
        const auto& e = elements[k];
        // Keys that follow each other in the order of the subject are a range.
        const bool follows =
            k != 0 && key(e) == key(elements[k - 1]) + 1 && (sign == 0 || key(e) != sign);
        if (follows)
            inside.operands.back() = e.key;
        else
            inside.operands.insert(inside.operands.end(), 2, e.key);
        chosen.operands.push_back(e.key);
        chosen.operands.push_back(e.value);
    }
    chosen.index = inside.operands.size() == 3 ? 1 : 0;
    auto valid = all(validity(subject), append(std::move(inside)));
    if (std::ranges::any_of(elements,
                            [&](const auto& e) { return validity(e.value).has_value(); })) {
        auto present = chosen;
        present.width = 1;
        present.isSigned = false;
        const auto yes = constant(1, 1);
        for (std::size_t k = 0; k < elements.size(); ++k)
            present.operands[2 + 2 * k] = validity(elements[k].value).value_or(yes);
        valid = all(valid, append(std::move(present)));
    }
    const auto made = append(std::move(chosen));
    validity_[made] = valid;
    return made;
}

void NodeMaker::require(std::uint32_t condition, bool soft) {
    const auto valid = validity(condition);
    if (valid && soft) condition = operation(CO::BoolAnd, {*valid, condition});
    problem_.items.push_back({condition, soft, 0});
    if (valid && !soft) problem_.items.push_back({*valid, false, 0});
}

}  // namespace kirimasim::vm::detail
