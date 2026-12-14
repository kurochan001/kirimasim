// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The choice of values beyond UNSPECIFIED_BEHAVIOR.md K7's bound, with the
// solver of the adapter (built with KIRIMASIM_WITH_Z3): every choice meets
// the constraints, soft ones hold when they can (18.5.13), dist weights
// its ranges (18.5.3), solve before chooses first (18.5.10), and a
// contradiction gives no choice. Counts are checked against bounds of six
// standard deviations of the binomial distribution the rules give.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <set>
#include <vector>

#include "constraint_problem.h"
#include "kirimasim/solver_adapter/bitvector.h"

namespace {
using kirimasim::kernel::Rng;
using namespace kirimasim::vm::detail;
namespace sa = kirimasim::solver_adapter;
using CO = kirimasim::sir::ConstraintOp;
using Kind = ConstraintNode::Kind;

struct Builder {
    ConstraintProblem p;
    std::uint32_t add(ConstraintNode n) {
        p.nodes.push_back(std::move(n));
        return static_cast<std::uint32_t>(p.nodes.size() - 1);
    }
    std::uint32_t variable(std::uint32_t width, bool isSigned = false) {
        p.variables.push_back({width, isSigned});
        ConstraintNode n;
        n.kind = Kind::Variable;
        n.width = width;
        n.isSigned = isSigned;
        n.variable = static_cast<std::uint32_t>(p.variables.size() - 1);
        return add(n);
    }
    std::uint32_t constant(std::uint32_t width, std::uint64_t value, bool isSigned = false) {
        ConstraintNode n;
        n.width = width;
        n.isSigned = isSigned;
        n.value = value;
        return add(n);
    }
    std::uint32_t op(CO o, std::uint32_t width, std::vector<std::uint32_t> operands,
                     bool isSigned = false) {
        ConstraintNode n;
        n.kind = Kind::Operation;
        n.op = o;
        n.width = width;
        n.isSigned = isSigned;
        n.operands = std::move(operands);
        return add(n);
    }
    void require(std::uint32_t node, bool soft = false, std::uint64_t rank = 0) {
        p.items.push_back({node, soft, rank});
    }
};

void expectNear(std::uint64_t count, std::uint64_t n, double probability) {
    const double mean = static_cast<double>(n) * probability;
    const double sd = std::sqrt(static_cast<double>(n) * probability * (1 - probability));
    EXPECT_GE(static_cast<double>(count), mean - 6 * sd) << "probability " << probability;
    EXPECT_LE(static_cast<double>(count), mean + 6 * sd) << "probability " << probability;
}

std::vector<std::uint64_t> choose(const ConstraintProblem& p, Rng& rng, sa::Solver& solver) {
    const auto r = chooseWithSolver(p, rng, solver);
    EXPECT_EQ(r.status, SolverChoice::Status::Chosen);
    return r.values;
}

TEST(SolverChoice, EveryChoiceMeetsTheConstraints) {
    auto solver = sa::makeSolver({});
    Builder b;
    const auto x = b.variable(32);
    const auto y = b.variable(32, true);
    ConstraintNode inside;
    inside.kind = Kind::Operation;
    inside.op = CO::Inside;
    inside.width = 1;
    inside.operands = {x, b.constant(32, 1000), b.constant(32, 1010)};
    b.require(b.add(inside));
    b.require(b.op(CO::Eq, 1, {b.op(CO::Extract, 1, {x}), b.constant(1, 1)}));
    // -100 < y < -5, signed.
    b.require(b.op(CO::Lt, 1, {y, b.constant(32, 0xFFFFFFFB, true)}));
    b.require(b.op(CO::Gt, 1, {y, b.constant(32, 0xFFFFFF9C, true)}));
    Rng rng{42};
    std::set<std::uint64_t> seen;
    for (int i = 0; i < 100; ++i) {
        const auto v = choose(b.p, rng, *solver);
        ASSERT_EQ(v.size(), 2U);
        EXPECT_GE(v[0], 1000U);
        EXPECT_LE(v[0], 1010U);
        EXPECT_EQ(v[0] & 1, 1U);
        const auto s = static_cast<std::int32_t>(static_cast<std::uint32_t>(v[1]));
        EXPECT_LT(s, -5);
        EXPECT_GT(s, -100);
        seen.insert(v[0]);
    }
    EXPECT_GE(seen.size(), 3U);
}

TEST(SolverChoice, SoftItemsHoldWhenTheyCanAndContradictionsGiveNothing) {
    auto solver = sa::makeSolver({});
    Builder b;
    const auto x = b.variable(32);
    b.require(b.op(CO::Gt, 1, {x, b.constant(32, 100000)}));
    b.require(b.op(CO::Eq, 1, {x, b.constant(32, 5)}), true, 2);  // Cannot hold: dropped.
    b.require(b.op(CO::Eq, 1, {x, b.constant(32, 123456)}), true, 1);
    Rng rng{7};
    for (int i = 0; i < 10; ++i)
        EXPECT_EQ(choose(b.p, rng, *solver)[0], 123456U);
    Builder c;
    const auto z = c.variable(32);
    c.require(c.op(CO::Lt, 1, {z, c.constant(32, 5)}));
    c.require(c.op(CO::Gt, 1, {z, c.constant(32, 10)}));
    EXPECT_EQ(chooseWithSolver(c.p, rng, *solver).status, SolverChoice::Status::Contradiction);
}

TEST(SolverChoice, DistWeightsItsRangesAndSolveBeforeChoosesFirst) {
    auto solver = sa::makeSolver({});
    Builder b;
    const auto x = b.variable(32);
    ConstraintNode dist;
    dist.kind = Kind::Operation;
    dist.op = CO::Dist;
    dist.width = 1;
    const auto lowWeight = b.constant(32, 1), highWeight = b.constant(32, 3);
    dist.operands = {x,         b.constant(32, 0),       b.constant(32, 9),
                     lowWeight, b.constant(32, 1000000), b.constant(32, 1000009),
                     highWeight};
    dist.spread = {1, 1};
    b.require(b.add(dist));
    Rng rng{2026};
    std::uint64_t high = 0;
    const std::uint64_t n = 400;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto v = choose(b.p, rng, *solver)[0];
        EXPECT_TRUE(v <= 9 || (v >= 1000000 && v <= 1000009)) << v;
        high += v >= 1000000;
    }
    expectNear(high, n, 3.0 / 4);

    b.p.nodes[lowWeight].value = 0;
    b.p.nodes[highWeight].value = 0;
    EXPECT_EQ(chooseWithSolver(b.p, rng, *solver).status, SolverChoice::Status::Contradiction);
    // 18.5.10 with a wide b: a -> (b == 0), solve a before b: a == 1 with 1/2.
    Builder s;
    const auto a = s.variable(1);
    const auto w = s.variable(32);
    s.require(s.op(CO::Implies, 1, {a, s.op(CO::Eq, 1, {w, s.constant(32, 0)})}));
    s.p.orders.push_back({0, 1});
    std::uint64_t ones = 0;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto v = choose(s.p, rng, *solver);
        ones += v[0];
        if (v[0] == 1) {
            EXPECT_EQ(v[1], 0U);
        }
    }
    expectNear(ones, n, 1.0 / 2);
}

}  // namespace

namespace {

// Beyond the bound, narrowRanges gives each variable's least and greatest
// legal values in its own order, and stops as soon as the product of the
// ranges passes the bound (K7).
TEST(SolverChoice, NarrowedRangesSpanTheLegalValues) {
    auto solver = sa::makeSolver({});
    Builder b;
    const auto f = b.variable(1);
    const auto n = b.variable(32, true);
    // f -> n in [-4, -3]; !f -> n in [-1, 3]: n spans -4 to 3.
    const auto in = [&](std::int64_t lo, std::int64_t hi) {
        const auto ge = b.op(CO::Ge, 1, {n, b.constant(32, static_cast<std::uint32_t>(lo), true)});
        const auto le = b.op(CO::Le, 1, {n, b.constant(32, static_cast<std::uint32_t>(hi), true)});
        return b.op(CO::BoolAnd, 1, {ge, le});
    };
    b.require(b.op(CO::Implies, 1, {f, in(-4, -3)}));
    b.require(b.op(CO::Implies, 1, {b.op(CO::BoolNot, 1, {f}), in(-1, 3)}));
    auto r = narrowRanges(b.p, *solver, 65536);
    ASSERT_EQ(r.status, NarrowedRanges::Status::Narrowed);
    EXPECT_EQ(r.least, (std::vector<std::uint64_t>{0, 0xfffffffcU}));
    EXPECT_EQ(r.sizes, (std::vector<std::uint64_t>{2, 8}));
    // Within the bound only while the product of the ranges is.
    EXPECT_EQ(narrowRanges(b.p, *solver, 16).status, NarrowedRanges::Status::Narrowed);
    EXPECT_EQ(narrowRanges(b.p, *solver, 15).status, NarrowedRanges::Status::Wide);
    // A contradiction gives no ranges.
    b.require(b.op(CO::Eq, 1, {n, b.constant(32, 100, true)}));
    EXPECT_EQ(narrowRanges(b.p, *solver, 65536).status, NarrowedRanges::Status::Contradiction);
}

// The exact choice over narrowed ranges: each value is its offset plus an
// index below its limit, modulo its width.
TEST(SolverChoice, ExactChoiceOverNarrowedRanges) {
    Builder b;
    const auto n = b.variable(32, true);
    b.p.variables[0].limit = 8;
    const std::vector<std::uint64_t> offsets{0xfffffffcU};  // -4 to 3.
    b.require(b.op(CO::Ne, 1, {n, b.constant(32, 0, true)}));
    Rng rng{215};
    std::set<std::uint64_t> seen;
    for (int i = 0; i < 400; ++i) {
        const auto v = chooseExact(b.p, rng, offsets);
        if (!v) FAIL() << "no choice";
        seen.insert((*v)[0]);
    }
    EXPECT_EQ(seen, (std::set<std::uint64_t>{0xfffffffcU, 0xfffffffdU, 0xfffffffeU, 0xffffffffU, 1,
                                             2, 3}));
}

}  // namespace
