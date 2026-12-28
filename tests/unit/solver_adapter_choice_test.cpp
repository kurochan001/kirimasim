// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The choice of values beyond UNSPECIFIED_BEHAVIOR.md K7's bound, with the
// solver of the adapter (built with KIRIMASIM_WITH_Z3): every choice meets
// the constraints, soft ones hold when they can (18.5.13), dist weights
// its ranges (18.5.3), solve before chooses first (18.5.10), and a
// contradiction gives no choice. Counts are checked against bounds of six
// standard deviations of the binomial distribution the rules give.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "constraint_problem.h"
#include "kirimasim/solver_adapter/bitvector.h"
#include "random_constraint_problem.h"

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

namespace {

// The method of K7 beyond the bound on a list of all combinations: soft items
// from the highest rank down, then each variable by a random descent. For
// problems without dist, whose variables are chosen in the order `order`.
SolverChoice listed(const RandomProblem& random, Rng& rng,
                    const std::vector<std::uint32_t>& order) {
    const auto& p = random.p;
    std::vector<std::vector<std::uint64_t>> left;
    std::vector<std::uint64_t> rows;
    const auto holds = [&](const auto& values, const auto& item) {
        evaluate(p, values, rows);
        return (rows[item.node] & 1) != 0;
    };
    random.combinations([&](const auto& values) {
        if (std::ranges::all_of(p.items, [&](const auto& i) { return i.soft || holds(values, i); }))
            left.push_back(values);
    });
    SolverChoice result;
    result.status = SolverChoice::Status::Contradiction;
    if (left.empty()) return result;
    auto softs = p.items;
    std::erase_if(softs, [](const auto& item) { return !item.soft; });
    std::ranges::stable_sort(softs, [](const auto& a, const auto& b) { return a.rank > b.rank; });
    for (const auto& item : softs) {
        auto kept = left;
        std::erase_if(kept, [&](const auto& values) { return !holds(values, item); });
        if (!kept.empty()) left = std::move(kept);
    }
    for (const auto v : order) {
        const auto& of = p.variables[v];
        std::uint64_t lo = 0;
        std::uint64_t hi = (of.limit != 0 ? of.limit : std::uint64_t{1} << of.width) - 1;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            const auto any = [&](std::uint64_t a, std::uint64_t b) {
                return std::ranges::any_of(
                    left, [&](const auto& values) { return values[v] >= a && values[v] <= b; });
            };
            const bool lower = any(lo, mid), upper = any(mid + 1, hi);
            if (lower && upper ? (rng.next() >> 63) != 0 : upper)
                lo = mid + 1;
            else
                hi = mid;
        }
        std::erase_if(left, [&](const auto& values) { return values[v] != lo; });
    }
    result.status = SolverChoice::Status::Chosen;
    result.values = left.front();
    return result;
}

// What is known of a problem answers most questions in place of the solver,
// and the values stay those of the method (K7).
class Counted final : public sa::Solver {
public:
    explicit Counted(std::unique_ptr<sa::Solver> solver = nullptr) : solver_(std::move(solver)) {}
    std::unique_ptr<sa::BitVectorProblem> problem() override {
        ++problems;
        return solver_ != nullptr ? solver_->problem() : nullptr;
    }
    std::uint64_t problems = 0;

private:
    std::unique_ptr<sa::Solver> solver_;
};

TEST(SolverChoice, TheValuesAreThoseOfTheMethod) {
    Counted solver(sa::makeSolver({}));
    std::uint64_t chosen = 0;
    for (std::uint64_t seed = 0; seed < 1500; ++seed) {
        RandomProblem random(seed, 5);
        if (seed % 2 != 0) random.tie();
        const auto& p = random.p;
        if (std::ranges::any_of(p.items,
                                [&](const auto& i) { return p.nodes[i.node].op == CO::Dist; }))
            continue;
        std::vector<std::uint32_t> order;
        for (const auto& [first, after] : p.orders)
            order.insert(order.end(), {first, after});
        for (std::uint32_t v = 0; v < p.variables.size(); ++v)
            if (std::ranges::find(order, v) == order.end()) order.push_back(v);
        Rng one{seed}, other{seed};
        const auto expected = listed(random, one, order);
        const auto got = chooseWithSolver(p, other, solver);
        ASSERT_EQ(got.status, expected.status) << "seed " << seed;
        ASSERT_EQ(got.values, expected.values) << "seed " << seed;
        ASSERT_EQ(one.next(), other.next()) << "seed " << seed;
        chosen += got.status == SolverChoice::Status::Chosen;
    }
    EXPECT_GT(chosen, 500U);
    EXPECT_GT(solver.problems, 50U);  // Some are left to the solver.
}

// Ranges say nothing about the lower bits of a product: the solver has to
// know the values chosen so far, the limits of the variables and what was
// kept before its first question.
TEST(SolverChoice, TheSolverKnowsWhatHoldsAlready) {
    Counted solver(sa::makeSolver({}));
    Rng rng{99};
    std::set<std::vector<std::uint64_t>> seen;
    for (const std::uint64_t product : {21U * 5 * 7, 49U * 63 * 61, 33U * 32 * 48, 40U * 50 * 9}) {
        Builder b;
        const auto x = b.variable(6), y = b.variable(6), z = b.variable(6);
        b.p.variables[2].limit = 50;
        const auto wide = [&](std::uint32_t of) { return b.op(CO::ZeroExtend, 12, {of}); };
        const auto both = b.op(CO::Mul, 12, {wide(x), wide(y)});
        b.require(
            b.op(CO::Eq, 1, {b.op(CO::Mul, 12, {both, wide(z)}), b.constant(12, product & 0xfff)}));
        b.require(b.op(CO::Gt, 1, {z, b.constant(6, 20)}), true, 1);  // Soft, and it can hold.
        for (int i = 0; i < 4; ++i) {
            const auto v = choose(b.p, rng, solver);
            ASSERT_EQ(v.size(), 3U);
            EXPECT_EQ((v[0] * v[1] * v[2]) & 0xfff, product & 0xfff);
            EXPECT_LT(v[2], 50U);
            EXPECT_GT(v[2], 20U);
            seen.insert(v);
        }
    }
    EXPECT_GT(seen.size(), 8U);
    EXPECT_GT(solver.problems, 12U);
}

// The element that an index selects (18.3), when only the solver can tell
// which: a product is odd with the one odd element alone, so the index has to
// be from its key up to the next one (selectedElement).
TEST(SolverChoice, TheSolverFindsTheSelectedElement) {
    Counted solver(sa::makeSolver({}));
    Rng rng{5};
    constexpr std::uint64_t kKeys[]{0, 1, 3, 4, 7, 9, 12, 13};
    for (std::size_t odd = 0; odd < std::size(kKeys); ++odd) {
        Builder b;
        const auto index = b.variable(4), factor = b.variable(12);
        std::vector<std::uint32_t> list{index};
        for (std::size_t k = 0; k < std::size(kKeys); ++k)
            list.insert(list.end(), {b.constant(4, kKeys[k]),
                                     b.constant(12, k == odd ? 1001 + 2 * k : 24 + 4 * k)});
        const auto element = b.op(CO::Select, 12, list);
        b.require(b.op(CO::Eq, 1, {b.op(CO::Mul, 12, {element, factor}), b.constant(12, 0x5a7)}));
        const auto next = odd + 1 < std::size(kKeys) ? kKeys[odd + 1] : 16;
        for (int i = 0; i < 3; ++i) {
            const auto v = choose(b.p, rng, solver);
            ASSERT_EQ(v.size(), 2U) << "element " << odd;
            EXPECT_GE(v[0], kKeys[odd]);
            EXPECT_LT(v[0], next);
            EXPECT_EQ(((1001 + 2 * odd) * v[1]) & 0xfff, 0x5a7U);
        }
    }
    EXPECT_GE(solver.problems, std::size(kKeys));
}

// The constraints of usual test benches need no question: this solver has no
// answer to any.
TEST(SolverChoice, UsualConstraintsAreAnsweredWithoutTheSolver) {
    Counted none;
    Rng rng{27};
    const auto solved = [&](const Builder& b) {
        for (int i = 0; i < 20; ++i) {
            const auto c = choose(b.p, rng, &none);
            std::vector<std::uint64_t> rows;
            if (c.status != Choice::Status::Chosen) return false;
            evaluate(b.p, c.values, rows);
            for (const auto& item : b.p.items)
                if (!item.soft && rows[item.node] != 1) return false;
        }
        return none.problems == 0;
    };
    // a[1:0] == 0
    Builder aligned;
    const auto a = aligned.variable(32);
    aligned.require(
        aligned.op(CO::Eq, 1, {aligned.op(CO::Extract, 2, {a}), aligned.constant(2, 0)}));
    EXPECT_TRUE(solved(aligned));
    // An address, a length and a size: addr % (1 << size) == 0, the end below
    // a limit, len in [1:64].
    Builder packet;
    const auto address = packet.variable(32), length = packet.variable(8),
               size = packet.variable(3);
    const auto bytes = packet.op(CO::Shl, 32, {packet.constant(32, 1), size});
    packet.require(
        packet.op(CO::Eq, 1, {packet.op(CO::Mod, 32, {address, bytes}), packet.constant(32, 0)}));
    packet.require(packet.op(CO::Le, 1, {size, packet.constant(3, 3)}));
    packet.require(
        packet.op(CO::Inside, 1, {length, packet.constant(8, 1), packet.constant(8, 64)}));
    const auto end = packet.op(CO::Add, 32, {address, packet.op(CO::ZeroExtend, 32, {length})});
    packet.require(packet.op(CO::Lt, 1, {end, packet.constant(32, 0x10000000)}));
    EXPECT_TRUE(solved(packet));
    // Numbers in rising order, all different ones, and ones with a given sum.
    Builder rising, different, sum;
    std::vector<std::uint32_t> r, d, s;
    for (int i = 0; i < 12; ++i) {
        r.push_back(rising.variable(32, true));
        d.push_back(different.variable(8));
        s.push_back(sum.variable(8));
        rising.require(
            rising.op(CO::Inside, 1,
                      {r[i], rising.constant(32, 0, true), rising.constant(32, 100000, true)}));
        if (i > 0) rising.require(rising.op(CO::Lt, 1, {r[i - 1], r[i]}));
        for (int k = 0; k < i; ++k)
            different.require(different.op(CO::Ne, 1, {d[k], d[i]}));
    }
    EXPECT_TRUE(solved(rising));
    EXPECT_TRUE(solved(different));
    auto total = sum.op(CO::ZeroExtend, 16, {s[0]});
    for (int i = 1; i < 12; ++i)
        total = sum.op(CO::Add, 16, {total, sum.op(CO::ZeroExtend, 16, {s[i]})});
    sum.require(sum.op(CO::Eq, 1, {total, sum.constant(16, 1500)}));
    EXPECT_TRUE(solved(sum));
}

}  // namespace
