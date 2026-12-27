// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The evaluation of bound constraint rows and the exact choice of values
// (UNSPECIFIED_BEHAVIOR.md K7, K8; 18.5.3, 18.5.9, 18.5.10, 18.5.13). The
// counts of the distributions are checked against bounds of six standard
// deviations of the binomial distribution the standard's rules give,
// never against kirimasim's own outputs (RANDOMIZE_SPEC.md, the tests of
// the distributions).

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include "constraint_calls.h"
#include "constraint_problem.h"

namespace {
using kirimasim::kernel::Rng;
using namespace kirimasim::vm::detail;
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
    std::uint32_t call(std::uint32_t width, std::vector<std::uint32_t> operands) {
        ConstraintNode n;
        n.kind = Kind::Call;
        n.width = width;
        n.operands = std::move(operands);
        return add(n);
    }
    void require(std::uint32_t node, bool soft = false, std::uint64_t rank = 0) {
        p.items.push_back({node, soft, rank});
    }
};

// Bounds of six standard deviations around n*p.
void expectNear(std::uint64_t count, std::uint64_t n, double probability) {
    const double mean = static_cast<double>(n) * probability;
    const double sd = std::sqrt(static_cast<double>(n) * probability * (1 - probability));
    EXPECT_GE(static_cast<double>(count), mean - 6 * sd) << "probability " << probability;
    EXPECT_LE(static_cast<double>(count), mean + 6 * sd) << "probability " << probability;
}

// 18.5.9 and 18.5.10's example: a 1-bit a, a 2-bit b and a -> (b == 0).
ConstraintProblem implication(bool solveBefore) {
    Builder b;
    const auto a = b.variable(1);
    const auto x = b.variable(2);
    const auto zero = b.constant(2, 0);
    b.require(b.op(CO::Implies, 1, {a, b.op(CO::Eq, 1, {x, zero})}));
    if (solveBefore) b.p.orders.push_back({0, 1});
    return b.p;
}

TEST(ConstraintProblem, EveryLegalCombinationIsAlikeWithoutSolveBefore) {
    const auto p = implication(false);
    Rng rng{12345};
    std::uint64_t ones = 0;
    const std::uint64_t n = 4000;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto v = chooseExact(p, rng);
        if (!v) FAIL() << "no choice";
        if ((*v)[0] == 1) {
            ++ones;
            EXPECT_EQ((*v)[1], 0U);
        }
    }
    expectNear(ones, n, 1.0 / 5);
}

TEST(ConstraintProblem, SolveBeforeChoosesTheFirstVariableAmongItsValues) {
    const auto p = implication(true);
    Rng rng{777};
    std::uint64_t ones = 0;
    const std::uint64_t n = 4000;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto v = chooseExact(p, rng);
        if (!v) FAIL() << "no choice";
        ones += (*v)[0];
    }
    expectNear(ones, n, 1.0 / 2);
}

TEST(ConstraintProblem, CircularOrderingConsumesNeitherRandomBitsNorCycleHistory) {
    for (const auto width : {2U, 33U}) {
        Builder b;
        b.variable(2);
        b.variable(width);
        b.p.orders = {{0, 1}, {1, 0}};
        CycleHistory history;
        history.used = {1, 0, 0, 0};
        history.constraints = "previous";
        b.p.variables[0].cycle = &history;
        Rng rng{781};
        const auto result = choose(b.p, rng, nullptr);
        EXPECT_EQ(result.status, Choice::Status::CircularOrder);
        EXPECT_TRUE(result.values.empty());
        EXPECT_EQ(rng.state, 781U);
        EXPECT_EQ(history.used, (CycleMask{1, 0, 0, 0}));
        EXPECT_EQ(history.constraints, "previous");
    }
}

TEST(ConstraintProblem, DistWeightsTheValuesItHolds) {
    // x dist {0 := 1, 1 := 3}, x a 2-bit variable: 0 with 1/4, 1 with 3/4.
    Builder b;
    const auto x = b.variable(2);
    ConstraintNode dist;
    dist.kind = Kind::Operation;
    dist.op = CO::Dist;
    dist.width = 1;
    const auto zero = b.constant(2, 0), one = b.constant(2, 1);
    const auto w1 = b.constant(32, 1), w3 = b.constant(32, 3);
    dist.operands = {x, zero, zero, w1, one, one, w3};
    dist.spread = {0, 0};
    b.require(b.add(dist));
    Rng rng{99};
    std::uint64_t ones = 0;
    const std::uint64_t n = 4000;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto v = chooseExact(b.p, rng);
        if (!v) FAIL() << "no choice";
        EXPECT_LE((*v)[0], 1U);
        ones += (*v)[0];
    }
    expectNear(ones, n, 3.0 / 4);

    // With both weights zero, no value is legal (18.5.3).
    b.p.nodes[w1].value = 0;
    b.p.nodes[w3].value = 0;
    EXPECT_FALSE(chooseExact(b.p, rng));
}

TEST(ConstraintProblem, SoftItemsYieldToHardOnesAndToHigherRanks) {
    Builder b;
    const auto x = b.variable(4);
    b.require(b.op(CO::Lt, 1, {x, b.constant(4, 8)}));
    // soft x == 12 cannot hold with x < 8; soft x == 5 (rank 1) and soft
    // x == 6 (rank 2) conflict: the higher rank is kept.
    b.require(b.op(CO::Eq, 1, {x, b.constant(4, 12)}), true, 3);
    b.require(b.op(CO::Eq, 1, {x, b.constant(4, 5)}), true, 1);
    b.require(b.op(CO::Eq, 1, {x, b.constant(4, 6)}), true, 2);
    Rng rng{1};
    for (int i = 0; i < 20; ++i) {
        const auto v = chooseExact(b.p, rng);
        if (!v) FAIL() << "no choice";
        EXPECT_EQ((*v)[0], 6U);
    }
}

TEST(ConstraintProblem, AContradictionHasNoChoice) {
    Builder b;
    const auto x = b.variable(3);
    b.require(b.op(CO::Lt, 1, {x, b.constant(3, 2)}));
    b.require(b.op(CO::Gt, 1, {x, b.constant(3, 5)}));
    Rng rng{5};
    const auto before = rng.state;
    EXPECT_FALSE(chooseExact(b.p, rng));
    EXPECT_EQ(rng.state, before);  // Nothing was drawn.
}

TEST(ConstraintProblem, RowsFollowTheirWidthsSignsAndSmtLibDivision) {
    Builder b;
    const auto m = b.constant(4, 0xF, true);  // -1 at 4 bits
    const auto two = b.constant(4, 2, true);
    const auto zero = b.constant(4, 0, true);
    const auto seven = b.constant(4, 7, true);
    const auto lt = b.op(CO::Lt, 1, {m, two});                                  // signed: -1 < 2
    const auto ltu = b.op(CO::Lt, 1, {b.constant(4, 0xF), b.constant(4, 2)});   // unsigned
    const auto div0 = b.op(CO::Div, 4, {seven, zero}, true);                    // 7 / 0 = -1
    const auto divn0 = b.op(CO::Div, 4, {m, zero}, true);                       // -1 / 0 = 1
    const auto mod0 = b.op(CO::Mod, 4, {seven, zero}, true);                    // 7 % 0 = 7
    const auto smod = b.op(CO::Mod, 4, {b.constant(4, 0x9, true), two}, true);  // -7 % 2 = -1
    const auto udiv0 = b.op(CO::Div, 4, {b.constant(4, 5), b.constant(4, 0)});  // all ones
    const auto sext = b.op(CO::SignExtend, 8, {m}, true);
    const auto shr = b.op(CO::Shr, 4, {b.constant(4, 8), b.constant(4, 9)});
    const auto ashr = b.op(CO::AShr, 4, {b.constant(4, 8, true), b.constant(4, 9)}, true);
    const auto cat = b.op(CO::Concat, 8, {two, seven});
    const auto ext = b.op(CO::Extract, 2, {cat});
    b.p.nodes[ext].index = 3;
    const auto inside = b.op(CO::Inside, 1, {m, b.constant(4, 0xE, true), two}, true);
    std::vector<std::uint64_t> out;
    evaluate(b.p, {}, out);
    EXPECT_EQ(out[lt], 1U);
    EXPECT_EQ(out[ltu], 0U);
    EXPECT_EQ(out[div0], 0xFU);
    EXPECT_EQ(out[divn0], 1U);
    EXPECT_EQ(out[mod0], 7U);
    EXPECT_EQ(out[smod], 0xFU);
    EXPECT_EQ(out[udiv0], 0xFU);
    EXPECT_EQ(out[sext], 0xFFU);
    EXPECT_EQ(out[shr], 0U);
    EXPECT_EQ(out[ashr], 0xFU);
    EXPECT_EQ(out[cat], 0x27U);
    EXPECT_EQ(out[ext], 0x0U);   // 0x27 = 0010'0111: bits 4..3 are 00.
    EXPECT_EQ(out[inside], 1U);  // -1 in [-2:2]
}

TEST(ConstraintProblem, VariablesNoConstraintReadsAreDrawnApartWithoutASolver) {
    // A 64-bit and a 32-bit variable no constraint reads, and the example
    // of 18.5.9: the rest stays exact, with no solver.
    Builder b;
    b.variable(64);
    const auto a = b.variable(1);
    b.variable(32);
    const auto x = b.variable(2);
    b.require(b.op(CO::Implies, 1, {a, b.op(CO::Eq, 1, {x, b.constant(2, 0)})}));
    Rng rng{31};
    std::uint64_t ones = 0, changes = 0, previous = 0;
    const std::uint64_t n = 4000;
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto c = choose(b.p, rng, nullptr);
        ASSERT_EQ(c.status, Choice::Status::Chosen);
        ASSERT_EQ(c.values.size(), 4U);
        if (c.values[1] == 1) {
            EXPECT_EQ(c.values[3], 0U);
        }
        ones += c.values[1];
        changes += c.values[0] != previous;
        previous = c.values[0];
        EXPECT_LT(c.values[2], std::uint64_t{1} << 32);
    }
    expectNear(ones, n, 1.0 / 5);
    EXPECT_GE(changes, n - 1);
    // With more constrained bits than the bound and no solver: the exact
    // choice when the ranges of the rows show that few values are left, and
    // NoSolver when only the solver could tell.
    Builder w;
    const auto y = w.variable(32);
    w.require(w.op(CO::Lt, 1, {y, w.constant(32, 7)}));
    const auto few = choose(w.p, rng, nullptr);
    ASSERT_EQ(few.status, Choice::Status::Chosen);
    EXPECT_LT(few.values[0], 7U);
    Builder root;
    const auto z = root.variable(32);
    root.require(root.op(CO::Eq, 1, {root.op(CO::Mul, 32, {z, z}), root.constant(32, 17)}));
    EXPECT_EQ(choose(root.p, rng, nullptr).status, Choice::Status::NoSolver);
}

TEST(ConstraintProblem, IndependentGroupsWithLimitsAndSolveBefore) {
    Builder b;
    const auto x = b.variable(15), y = b.variable(15);
    b.p.variables[0].limit = 3;
    b.require(b.op(CO::Ne, 1, {x, b.constant(15, 1)}));
    b.require(b.op(CO::Eq, 1, {y, b.constant(15, 23)}));
    Rng rng{103};
    const auto c = choose(b.p, rng, nullptr);
    ASSERT_EQ(c.status, Choice::Status::Chosen);
    ASSERT_EQ(c.values.size(), 2U);
    EXPECT_TRUE(c.values[0] == 0 || c.values[0] == 2);
    EXPECT_EQ(c.values[1], 23U);
    // An ordering between variables that no constraint joins keeps them
    // apart (18.5.9; UNSPECIFIED_BEHAVIOR K7), so each stays small enough
    // to choose exactly.
    b.p.orders.emplace_back(0, 1);
    const auto ordered = choose(b.p, rng, nullptr);
    ASSERT_EQ(ordered.status, Choice::Status::Chosen);
    EXPECT_TRUE(ordered.values[0] == 0 || ordered.values[0] == 2);
    EXPECT_EQ(ordered.values[1], 23U);
}

// Ranges say little about a remainder of a square, so that only the bound of
// each group by itself makes these small enough (K7).
TEST(ConstraintProblem, EachIndependentGroupHasTheBoundToItself) {
    Builder b;
    for (int i = 0; i < 3; ++i) {
        const auto x = b.op(CO::ZeroExtend, 24, {b.variable(12)});
        const auto rest = b.op(CO::Mod, 24, {b.op(CO::Mul, 24, {x, x}), b.constant(24, 1009)});
        b.require(b.op(CO::Eq, 1, {rest, b.constant(24, 4 + i)}));
    }
    Rng rng{5};
    const auto c = choose(b.p, rng, nullptr);
    ASSERT_EQ(c.status, Choice::Status::Chosen);
    for (std::uint64_t i = 0; i < 3; ++i)
        EXPECT_EQ(c.values[i] * c.values[i] % 1009, 4 + i);
}

TEST(ConstraintProblem, SizeProbePreservesIsolatedOversizeSolutions) {
    Builder b;
    const auto n = b.variable(32, true);
    b.p.variables[0].limit = std::uint64_t{1} << 31;
    b.require(b.op(CO::Eq, 1, {n, b.constant(32, 2000000000)}));
    prepareSizeDomain(b.p, 0, 65536);
    Rng rng{13};
    const auto result = choose(b.p, rng, nullptr, std::uint64_t{1} << 17);
    ASSERT_EQ(result.status, Choice::Status::Chosen);
    EXPECT_GT(result.values[0], 65536U);
}

TEST(ConstraintProblem, UniformIndicesCoverEveryValueAlike) {
    Rng rng{2026};
    std::vector<std::uint64_t> counts(3);
    const std::uint64_t n = 6000;
    for (std::uint64_t i = 0; i < n; ++i)
        ++counts[uniformIndex(rng, 3)];
    for (const auto c : counts)
        expectNear(c, n, 1.0 / 3);
}

// 18.5.11: the variables that a function reads come before the others of the
// constraint, and before those of the functions that read these.
TEST(ConstraintProblem, FunctionArgumentsAreChosenInEarlierSets) {
    Builder b;
    const auto x = b.variable(4), y = b.variable(4), z = b.variable(4), alone = b.variable(4);
    b.require(b.op(CO::Eq, 1, {z, b.call(4, {y})}));
    b.require(b.op(CO::Eq, 1, {y, b.call(4, {x})}));
    ASSERT_TRUE(hasCalls(b.p));
    const CallSets sets(b.p, {});
    ASSERT_EQ(sets.status(), CallSets::Status::Ordered);
    EXPECT_EQ(sets.top(), 2U);
    EXPECT_EQ(sets.setOf(0), 2U);
    EXPECT_EQ(sets.setOf(1), 1U);
    EXPECT_EQ(sets.setOf(2), 0U);
    EXPECT_EQ(sets.setOf(3), 0U);
    // A variable that is chosen already takes no part in the order.
    const CallSets given(b.p, {{}, 5});
    EXPECT_EQ(given.top(), 1U);
    EXPECT_EQ(given.setOf(0), 1U);
    EXPECT_EQ(given.setOf(2), 0U);
    static_cast<void>(alone);
}

TEST(ConstraintProblem, FunctionsGetTheChosenValuesOnceInTheOrderOfTheSets) {
    Builder b;
    const auto x = b.variable(2), y = b.variable(4), z = b.variable(4);
    const auto f = b.call(4, {x}), g = b.call(4, {y, x, b.constant(4, 9)});
    b.require(b.op(CO::Eq, 1, {y, f}));
    b.require(b.op(CO::Eq, 1, {z, g}));
    b.require(b.op(CO::Ne, 1, {x, b.constant(2, 0)}));
    Rng rng{99};
    for (int i = 0; i < 50; ++i) {
        CallSets sets(b.p, {});
        std::vector<std::vector<std::uint64_t>> calls;
        const auto result = chooseSets(
            b.p, sets, {}, rng, nullptr, 1ULL << kExactBits,
            [&](std::uint32_t node,
                std::span<const std::uint64_t> arguments) -> std::optional<std::uint64_t> {
                calls.emplace_back(arguments.begin(), arguments.end());
                return node == f ? arguments[0] + 4 : arguments[0] ^ arguments[2];
            },
            [](ConstraintProblem&, std::span<const std::uint32_t>) { return true; });
        ASSERT_EQ(result.status, Choice::Status::Chosen);
        const auto& v = result.values;
        EXPECT_NE(v[0], 0U);
        EXPECT_EQ(v[1], v[0] + 4);
        EXPECT_EQ(v[2], v[1] ^ 9);
        ASSERT_EQ(calls.size(), 2U);
        EXPECT_EQ(calls[0], (std::vector<std::uint64_t>{v[0]}));
        EXPECT_EQ(calls[1], (std::vector<std::uint64_t>{v[1], v[0], 9}));
    }
}

TEST(ConstraintProblem, ALaterSetDoesNotChangeTheChoiceOfAnEarlierOne) {
    // f(x) > 5 can be met by one value of x only, which is drawn without a
    // look at it.
    Builder b;
    const auto x = b.variable(2);
    b.require(b.op(CO::Eq, 1, {b.call(4, {x}), b.constant(4, 6)}));
    Rng rng{4711};
    std::uint64_t chosen = 0;
    const std::uint64_t n = 4000;
    for (std::uint64_t i = 0; i < n; ++i) {
        CallSets sets(b.p, {});
        const auto result = chooseSets(
            b.p, sets, {}, rng, nullptr, 1ULL << kExactBits,
            [](std::uint32_t, std::span<const std::uint64_t> arguments)
                -> std::optional<std::uint64_t> { return 2 * arguments[0]; },
            [](ConstraintProblem&, std::span<const std::uint32_t>) { return true; });
        if (result.status == Choice::Status::Chosen) {
            ++chosen;
            EXPECT_EQ(result.values[0], 3U);
        } else {
            EXPECT_EQ(result.status, Choice::Status::Contradiction);
        }
    }
    expectNear(chosen, n, 1.0 / 4);
}

TEST(ConstraintProblem, CircularFunctionArgumentsAreAnError) {
    Builder b;
    const auto x = b.variable(4), y = b.variable(4);
    b.require(b.op(CO::Le, 1, {x, b.call(4, {y})}));
    b.require(b.op(CO::Le, 1, {y, b.call(4, {x})}));
    EXPECT_EQ(CallSets(b.p, {}).status(), CallSets::Status::CircularCalls);
    // One of them given breaks the circle.
    EXPECT_EQ(CallSets(b.p, {{3}}).status(), CallSets::Status::Ordered);
    // An ordering against the arguments is a circle too, one among the
    // orderings alone is reported as theirs.
    Builder against;
    const auto a = against.variable(4), r = against.variable(4);
    against.require(against.op(CO::Eq, 1, {r, against.call(4, {a})}));
    against.p.orders = {{1, 0}};
    EXPECT_EQ(CallSets(against.p, {}).status(), CallSets::Status::CircularCalls);
    against.p.orders = {{1, 0}, {0, 1}};
    EXPECT_EQ(CallSets(against.p, {}).status(), CallSets::Status::CircularOrder);
}

TEST(ConstraintProblem, ACallThatStopsEndsTheChoiceWithoutOne) {
    Builder b;
    const auto x = b.variable(4), y = b.variable(4);
    b.require(b.op(CO::Eq, 1, {y, b.call(4, {x})}));
    CallSets sets(b.p, {});
    Rng rng{5};
    const auto result = chooseSets(
        b.p, sets, {}, rng, nullptr, 1ULL << kExactBits,
        [](std::uint32_t, std::span<const std::uint64_t>) -> std::optional<std::uint64_t> {
            return std::nullopt;
        },
        [](ConstraintProblem&, std::span<const std::uint32_t>) { return true; });
    EXPECT_EQ(result.status, Choice::Status::Stopped);
}

}  // namespace
