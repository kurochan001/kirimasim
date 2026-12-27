// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Constraints that select by a random index (RANDOMIZE_SPEC.md, "Random
// indexes"; UNSPECIFIED_BEHAVIOR.md K14) against a model that computes with
// values that can be missing.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "constraint_choice.h"

namespace {
using kirimasim::kernel::Rng;
using namespace kirimasim::vm::detail;
using CO = kirimasim::sir::ConstraintOp;
using Kind = ConstraintNode::Kind;
using Values = std::vector<std::uint64_t>;
/// What an expression gives for the values of the variables, or nothing.
using Model = std::function<std::optional<std::uint64_t>(const Values&)>;

std::uint64_t cut(std::uint64_t v, std::uint32_t width) {
    return width >= 64 ? v : v & ((std::uint64_t{1} << width) - 1);
}

/// A node of a problem, and what it has to give.
struct Expression {
    std::uint32_t node = 0;
    Model model;
};

/// Random conditions of selects, whose indexes can be outside.
struct Conditions {
    explicit Conditions(std::uint64_t seed, bool fold)
        : rng(seed), nodes(problem, isKnown, known, fold) {
        for (const std::uint32_t width : {3U, 3U, 2U}) {
            const auto v = static_cast<std::uint32_t>(problem.variables.size());
            const bool isSigned = below(3) == 0;
            problem.variables.push_back({width, isSigned});
            ConstraintNode n;
            n.kind = Kind::Variable;
            n.width = width;
            n.isSigned = isSigned;
            n.variable = v;
            variables.push_back({nodes.make(n), [v](const Values& at) { return at[v]; }});
        }
    }
    std::uint64_t below(std::uint64_t n) { return uniformIndex(rng, n); }
    std::uint32_t constant(std::uint32_t width, std::uint64_t value) {
        ConstraintNode n;
        n.width = width;
        n.value = value;
        return nodes.make(n);
    }
    std::uint32_t operation(CO op, std::uint32_t width, std::vector<std::uint32_t> operands) {
        ConstraintNode n;
        n.kind = Kind::Operation;
        n.op = op;
        n.width = width;
        n.operands = std::move(operands);
        return nodes.make(n);
    }
    /// A value of 3 bits: a variable, a constant, a sum or an element.
    Expression value(int depth) {
        const auto pick = below(depth == 0 ? 2 : 7);
        if (pick == 0) return variables[below(2)];
        if (pick == 1) {
            const auto v = below(8);
            return {constant(3, v), [v](const Values&) { return v; }};
        }
        if (pick == 2) {
            const auto a = value(depth - 1), b = value(depth - 1);
            return {operation(CO::Add, 3, {a.node, b.node}),
                    [a, b](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at), y = b.model(at);
                        return x && y ? std::optional{cut(*x + *y, 3)} : std::nullopt;
                    }};
        }
        // The subject has to be a node that a variable decides.
        Expression subject = variables[below(3)];
        if (below(3) == 0) {
            const auto inner = value(depth - 1);
            if (!isKnown[inner.node]) subject = inner;
        }
        const auto width = problem.nodes[subject.node].width;
        std::vector<std::pair<std::uint64_t, Expression>> list;
        const auto dense = below(2) != 0;
        for (std::uint64_t key = 0; key < (std::uint64_t{1} << width); ++key)
            if (dense ? key != 0 : below(2) != 0) list.emplace_back(key, value(depth - 1));
        std::vector<NodeMaker::Element> elements;
        elements.reserve(list.size());
        for (const auto& [key, element] : list)
            elements.push_back({constant(width, key), element.node});
        if (below(2) != 0) std::ranges::reverse(elements);
        ConstraintNode like;
        like.width = 3;
        return {nodes.select(subject.node, std::move(elements), like),
                [subject, list](const Values& at) -> std::optional<std::uint64_t> {
                    const auto key = subject.model(at);
                    if (key)
                        for (const auto& [k, element] : list)
                            if (k == *key) return element.model(at);
                    return std::nullopt;
                }};
    }
    /// A condition by the rules of 18.5.12: an operand that is missing does
    /// not matter where the other one decides.
    Expression condition(int depth) {
        const auto pick = below(depth == 0 ? 2 : 8);
        if (pick < 2) {
            const auto a = value(2), b = value(1);
            const auto op = pick == 0 ? CO::Eq : CO::Ne;
            return {operation(op, 1, {a.node, b.node}),
                    [a, b, op](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at), y = b.model(at);
                        if (!x || !y) return std::nullopt;
                        return (*x == *y) == (op == CO::Eq);
                    }};
        }
        const auto a = condition(depth - 1);
        if (pick == 2)
            return {operation(CO::BoolNot, 1, {a.node}),
                    [a](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at);
                        return x ? std::optional<std::uint64_t>{*x ^ 1} : std::nullopt;
                    }};
        const auto b = condition(depth - 1);
        if (pick <= 4) {
            const std::uint64_t decides = pick == 3 ? 0 : 1;
            return {operation(pick == 3 ? CO::BoolAnd : CO::BoolOr, 1, {a.node, b.node}),
                    [a, b, decides](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at), y = b.model(at);
                        if (x == decides || y == decides) return decides;
                        return x && y ? std::optional{decides ^ 1} : std::nullopt;
                    }};
        }
        if (pick == 5)
            return {operation(CO::Implies, 1, {a.node, b.node}),
                    [a, b](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at);
                        if (!x) return std::nullopt;
                        return *x != 0 ? b.model(at) : 1;
                    }};
        if (pick == 6)  // A select in a packed value: its value and whether it is inside.
            return {operation(CO::CheckedState, 1, {b.node, a.node}),
                    [a, b](const Values& at) -> std::optional<std::uint64_t> {
                        const auto x = a.model(at);
                        return x && *x != 0 ? b.model(at) : std::nullopt;
                    }};
        const auto c = condition(depth - 1);
        return {operation(CO::Conditional, 1, {a.node, b.node, c.node}),
                [a, b, c](const Values& at) -> std::optional<std::uint64_t> {
                    const auto x = a.model(at);
                    if (!x) return std::nullopt;
                    return *x != 0 ? b.model(at) : c.model(at);
                }};
    }

    Rng rng;
    ConstraintProblem problem;
    std::vector<bool> isKnown;
    std::vector<std::uint64_t> known;
    NodeMaker nodes;
    std::vector<Expression> variables;
};

TEST(ConstraintChoice, AConstraintHoldsWhereItHasTheElementsThatItNeeds) {
    std::uint64_t missing = 0, met = 0, apart = 0;
    for (std::uint64_t seed = 0; seed < 3000; ++seed) {
        Conditions of(seed, seed % 2 != 0);
        const auto wanted = of.condition(3);
        const bool soft = seed % 3 == 0;
        of.nodes.require(wanted.node, soft);
        ASSERT_LE(of.problem.items.size(), soft ? 1U : 2U);
        apart += of.problem.items.size() == 2;
        std::vector<std::uint64_t> rows;
        for (std::uint64_t all = 0; all < 256; ++all) {
            const Values at{all & 7, all >> 3 & 7, all >> 6};
            evaluate(of.problem, at, rows);
            const auto expected = wanted.model(at);
            missing += !expected;
            met += expected == 1U;
            ASSERT_EQ(expected == 1U,
                      std::ranges::all_of(of.problem.items,
                                          [&](const auto& item) { return rows[item.node] == 1; }))
                << "seed " << seed << ", values " << at[0] << " " << at[1] << " " << at[2];
        }
    }
    // The conditions are of all kinds.
    EXPECT_GT(missing, 50000U);
    EXPECT_GT(met, 50000U);
    EXPECT_GT(apart, 500U);
}

TEST(ConstraintChoice, KeysOfASignedIndexKeepTheirOrder) {
    Conditions of(1, true);
    ConstraintNode n;
    n.kind = Kind::Variable;
    n.width = 3;
    n.isSigned = true;
    n.variable = 0;
    of.problem.variables[0].isSigned = true;
    const auto index = of.nodes.make(n);
    std::vector<NodeMaker::Element> elements;
    elements.reserve(6);
    // -3 to 2, as an array [-3:2] has them.
    for (std::uint64_t k = 0; k < 6; ++k)
        elements.push_back({of.constant(3, (k + 5) & 7), of.constant(8, 10 + k)});
    ConstraintNode like;
    like.width = 8;
    const auto chosen = of.nodes.select(index, elements, like);
    const auto valid = of.nodes.validity(chosen);
    ASSERT_TRUE(valid);
    const auto holds = valid.value_or(0);
    std::vector<std::uint64_t> rows;
    for (std::uint64_t v = 0; v < 8; ++v) {
        evaluate(of.problem, Values{v, 0, 0}, rows);
        const auto k = (v + 3) & 7;
        EXPECT_EQ(rows[holds], k < 6 ? 1U : 0U) << v;
        if (k < 6) {
            EXPECT_EQ(rows[chosen], 10 + k) << v;
        }
    }
}

TEST(ConstraintChoice, WithoutElementsNothingIsSelected) {
    Conditions of(2, true);
    ConstraintNode like;
    like.width = 8;
    const auto chosen = of.nodes.select(of.variables[0].node, {}, like);
    of.nodes.require(of.operation(CO::Eq, 1, {chosen, of.constant(8, 0)}), false);
    std::vector<std::uint64_t> rows;
    for (std::uint64_t v = 0; v < 8; ++v) {
        evaluate(of.problem, Values{v, 0, 0}, rows);
        EXPECT_FALSE(std::ranges::all_of(of.problem.items,
                                         [&](const auto& item) { return rows[item.node] == 1; }));
    }
}

TEST(ConstraintChoice, WhatAFunctionChecksStaysAnErrorOfTheConstraint) {
    // 18.5.11: its arguments are chosen first, so there is no other choice.
    Conditions of(3, true);
    ConstraintNode call;
    call.kind = Kind::Call;
    call.operands = {of.variables[0].node};
    const auto checks = of.nodes.make(call);
    const auto both = of.operation(CO::BoolAnd, 1, {checks, of.constant(1, 1)});
    const auto checked = of.operation(CO::CheckedState, 3, {of.variables[1].node, both});
    EXPECT_FALSE(of.nodes.validity(checked));
    const auto other = of.operation(CO::Eq, 1, {of.variables[0].node, of.variables[1].node});
    EXPECT_EQ(of.nodes.validity(of.operation(CO::CheckedState, 3, {of.variables[1].node, other})),
              other);
}

TEST(ConstraintChoice, TheElementsOfAProblemHaveALimit) {
    Conditions of(4, true);
    EXPECT_TRUE(of.nodes.allows(kMostChoices - 5));
    EXPECT_FALSE(of.nodes.allows(6));
    EXPECT_TRUE(of.nodes.allows(5));
    EXPECT_TRUE(of.nodes.allows(0));
    EXPECT_FALSE(of.nodes.allows(1));
    EXPECT_FALSE(of.nodes.allows(SIZE_MAX));
}
}  // namespace
