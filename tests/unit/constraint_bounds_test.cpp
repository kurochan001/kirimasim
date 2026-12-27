// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Counting with ranges (ConstraintBounds) against every combination of
// small problems: a row's range has each of its values, and what is ruled
// out no solution has.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "constraint_bounds.h"
#include "random_constraint_problem.h"

namespace {
using namespace kirimasim::vm::detail;

bool solves(const ConstraintProblem& p, const std::vector<std::uint64_t>& rows) {
    return std::ranges::all_of(
        p.items, [&](const auto& item) { return item.soft || (rows[item.node] & 1) != 0; });
}

TEST(ConstraintBounds, ARowsRangeHasEachOfItsValues) {
    std::uint64_t narrower = 0;
    for (std::uint64_t seed = 0; seed < 3000; ++seed) {
        RandomProblem random(seed, 4);
        const auto& p = random.p;
        const ConstraintReaders readers(p);
        ConstraintBounds bounds(p, readers);
        // Any part of the variables' values, also one that goes past the
        // highest value.
        std::vector<ValueSpan> parts;
        for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
            const auto& keys = bounds.keys(v);
            const auto a = keys.lo + random.below(keys.size());
            const auto b = a + random.below(keys.hi - a + 1);
            parts.push_back({a ^ keys.flip, b ^ keys.flip});
        }
        for (std::uint32_t v = 0; v < p.variables.size(); ++v)
            bounds.restrict(v, parts[v]);
        std::vector<std::uint64_t> rows;
        random.combinations([&](const auto& values) {
            for (std::uint32_t v = 0; v < values.size(); ++v)
                if (!contains(parts[v], values[v], p.variables[v].width)) return;
            evaluate(p, values, rows);
            for (std::uint32_t i = 0; i < rows.size(); ++i)
                ASSERT_TRUE(contains(bounds.row(i), rows[i], p.nodes[i].width))
                    << "seed " << seed << ", row " << i << " is " << rows[i] << ", not in "
                    << bounds.row(i).lo << " to " << bounds.row(i).hi;
        });
        if (HasFatalFailure()) return;
        for (std::uint32_t i = 0; i < p.nodes.size(); ++i)
            narrower += !contains(bounds.row(i), bounds.row(i).lo - 1, p.nodes[i].width);
    }
    EXPECT_GT(narrower, 30000U);  // The ranges say something.
}

TEST(ConstraintBounds, WhatShrinkTakesAwayNoSolutionHas) {
    std::uint64_t taken = 0, contradictions = 0, seen = 0;
    for (std::uint64_t seed = 0; seed < 3000; ++seed) {
        const RandomProblem random(seed, 4);
        const auto& p = random.p;
        const ConstraintReaders readers(p);
        ConstraintBounds bounds(p, readers);
        const bool any = bounds.shrink();
        std::vector<std::uint64_t> rows;
        std::uint64_t solutions = 0;
        random.combinations([&](const auto& values) {
            evaluate(p, values, rows);
            const bool solution = solves(p, rows);
            solutions += solution;
            for (std::uint32_t v = 0; v < values.size() && any; ++v) {
                const auto& keys = bounds.keys(v);
                const auto key = values[v] ^ keys.flip;
                const bool left = key >= keys.lo && key <= keys.hi;
                ASSERT_TRUE(left || !solution) << "seed " << seed << ", variable " << v;
                taken += !left;
            }
        });
        if (HasFatalFailure()) return;
        ASSERT_TRUE(any || solutions == 0) << "seed " << seed;
        contradictions += solutions == 0;
        seen += !any;
    }
    EXPECT_GT(taken, 20000U);
    EXPECT_GT(seen, contradictions / 2);
}

// Both ends of a signed range, and of a variable that another one bounds.
TEST(ConstraintBounds, ShrinkFindsTheEndsOfComparisons) {
    ConstraintProblem p;
    p.variables = {{32, true}, {32, true}};
    const auto variable = [&](std::uint32_t v) {
        ConstraintNode n;
        n.kind = ConstraintNode::Kind::Variable;
        n.width = 32;
        n.isSigned = true;
        n.variable = v;
        p.nodes.push_back(n);
        return static_cast<std::uint32_t>(p.nodes.size() - 1);
    };
    const auto constant = [&](std::int32_t value) {
        ConstraintNode n;
        n.width = 32;
        n.isSigned = true;
        n.value = static_cast<std::uint32_t>(value);
        p.nodes.push_back(n);
        return static_cast<std::uint32_t>(p.nodes.size() - 1);
    };
    const auto less = [&](std::uint32_t a, std::uint32_t b) {
        ConstraintNode n;
        n.kind = ConstraintNode::Kind::Operation;
        n.op = kirimasim::sir::ConstraintOp::Lt;
        n.operands = {a, b};
        p.nodes.push_back(n);
        p.items.push_back({static_cast<std::uint32_t>(p.nodes.size() - 1)});
    };
    const auto a = variable(0), b = variable(1);
    less(constant(-100), a);
    less(a, b);
    less(b, constant(1000));
    const ConstraintReaders readers(p);
    ConstraintBounds bounds(p, readers);
    ASSERT_TRUE(bounds.shrink());
    const auto value = [&](std::uint64_t key) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(key ^ 0x80000000U));
    };
    EXPECT_EQ(value(bounds.keys(0).lo), -99);
    EXPECT_EQ(value(bounds.keys(0).hi), 998);
    EXPECT_EQ(value(bounds.keys(1).lo), -98);
    EXPECT_EQ(value(bounds.keys(1).hi), 999);
    EXPECT_FALSE(bounds.possible(0, {5000, 6000}));
    less(b, constant(-99));
    const ConstraintReaders more(p);
    EXPECT_FALSE(ConstraintBounds(p, more).shrink());
}

// Two answers joined by the bitwise operator, as the words of a wide value are:
// the row holds when both do, and fails when one does.
TEST(ConstraintBounds, AnAndOfKnownRowsIsKnown) {
    using CO = kirimasim::sir::ConstraintOp;
    for (std::uint64_t left = 0; left < 4; ++left)
        for (std::uint64_t right = 0; right < 4; ++right) {
            ConstraintProblem p;
            for (const auto value : {left, right}) {
                ConstraintNode n;
                n.width = 2;
                n.value = value;
                p.nodes.push_back(n);
            }
            ConstraintNode both;
            both.kind = ConstraintNode::Kind::Operation;
            both.op = CO::And;
            both.width = 2;
            both.operands = {0, 1};
            p.nodes.push_back(both);
            const ConstraintReaders readers(p);
            const ConstraintBounds bounds(p, readers);
            EXPECT_EQ(bounds.row(2).lo, left & right);
            EXPECT_EQ(bounds.row(2).hi, left & right);
        }
}

// The exact choice over what the bounds leave is the one over all
// combinations: the same values for the same seed (K7).
TEST(ConstraintBounds, TheExactChoiceStaysTheSame) {
    std::uint64_t chosen = 0;
    for (std::uint64_t seed = 0; seed < 1500; ++seed) {
        const RandomProblem random(seed, 5);
        auto p = random.p;
        // Without what choose() takes apart: groups, and free variables.
        ConstraintNode together;
        together.kind = ConstraintNode::Kind::Operation;
        together.op = kirimasim::sir::ConstraintOp::Concat;
        together.width = 0;
        for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
            together.operands.push_back(v);
            together.width += p.variables[v].width;
        }
        p.nodes.push_back(together);
        const auto all = static_cast<std::uint32_t>(p.nodes.size() - 1);
        ConstraintNode same;
        same.kind = ConstraintNode::Kind::Operation;
        same.op = kirimasim::sir::ConstraintOp::Eq;
        same.operands = {all, all};
        p.nodes.push_back(same);
        p.items.push_back({static_cast<std::uint32_t>(p.nodes.size() - 1)});
        kirimasim::kernel::Rng one{seed}, other{seed};
        const auto expected = chooseExact(p, one);
        const auto got = choose(p, other, nullptr);
        ASSERT_EQ(got.status == Choice::Status::Chosen, expected.has_value()) << "seed " << seed;
        if (!expected) continue;
        ++chosen;
        ASSERT_EQ(got.values, *expected) << "seed " << seed;
        ASSERT_EQ(one.next(), other.next()) << "seed " << seed;
    }
    EXPECT_GT(chosen, 700U);
}

}  // namespace
