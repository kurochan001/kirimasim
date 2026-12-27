// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// solver_adapter with Z3 (P5.3 prototype, docs/notes/p5-solver-comparison.md):
// the answers the value choice of randomize() will ask for.

#include "kirimasim/solver_adapter/bitvector.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

namespace sa = kirimasim::solver_adapter;
using sa::Answer;
using sa::Operator;

namespace {
sa::Term op(sa::BitVectorProblem& p, Operator o, std::initializer_list<sa::Term> terms) {
    return p.apply(o, std::span<const sa::Term>(terms.begin(), terms.size()));
}
}  // namespace

TEST(SolverAdapter, NamesItsSolver) { EXPECT_EQ(sa::solverName().rfind("Z3 ", 0), 0U); }

// 18.5.9's kind of example: a 1-bit a, a 2-bit b and a -> (b == 0) have five
// legal combinations, one of them with a == 1.
TEST(SolverAdapter, ImplicationLeavesFiveCombinations) {
    const auto p = sa::makeProblem({});
    const auto a = p->variable(1), b = p->variable(2);
    const auto aSet = op(*p, Operator::Equal, {a, p->constant(1, 1)});
    const auto bZero = op(*p, Operator::Equal, {b, p->constant(2, 0)});
    p->require(op(*p, Operator::Implies, {aSet, bZero}));
    int legal = 0, withA = 0;
    for (std::uint64_t av = 0; av < 2; ++av)
        for (std::uint64_t bv = 0; bv < 4; ++bv) {
            const std::array<sa::Assignment, 2> given{{{a, av}, {b, bv}}};
            const auto answer = p->check(given);
            ASSERT_NE(answer, Answer::Unknown);
            if (answer == Answer::Satisfiable) {
                ++legal;
                withA += av == 1 ? 1 : 0;
            }
        }
    EXPECT_EQ(legal, 5);
    EXPECT_EQ(withA, 1);
    // A partial choice: a == 1 can be completed, a == 1 with b == 1 cannot.
    const std::array<sa::Assignment, 1> onlyA{{{a, 1}}};
    EXPECT_EQ(p->check(onlyA), Answer::Satisfiable);
    const std::array<sa::Assignment, 2> both{{{a, 1}, {b, 1}}};
    EXPECT_EQ(p->check(both), Answer::Unsatisfiable);
    EXPECT_FALSE(p->failed());
}

// Fixed widths: a 4-bit sum wraps, and signed and unsigned order differ.
TEST(SolverAdapter, WidthsWrapAndSignsOrder) {
    const auto p = sa::makeProblem({});
    const auto x = p->variable(4);
    p->require(op(*p, Operator::Equal,
                  {op(*p, Operator::Add, {x, p->constant(4, 1)}), p->constant(4, 0)}));
    const std::array<sa::Assignment, 1> fifteen{{{x, 15}}}, fourteen{{{x, 14}}};
    EXPECT_EQ(p->check(fifteen), Answer::Satisfiable);
    EXPECT_EQ(p->check(fourteen), Answer::Unsatisfiable);

    const auto q = sa::makeProblem({});
    const auto y = q->variable(4);
    q->require(op(*q, Operator::SignedLess, {y, q->constant(4, 0)}));
    q->require(op(*q, Operator::UnsignedLess, {q->constant(4, 7), y}));
    const std::array<sa::Assignment, 1> eight{{{y, 8}}}, three{{{y, 3}}};
    EXPECT_EQ(q->check(eight), Answer::Satisfiable);  // -8 signed, 8 unsigned
    EXPECT_EQ(q->check(three), Answer::Unsatisfiable);
    // Extension and selection keep their widths.
    const auto wide = q->extend(y, 4, true);
    EXPECT_EQ(q->width(wide), 8U);
    EXPECT_EQ(q->width(q->extract(wide, 7, 4)), 4U);
}

TEST(SolverAdapter, ContradictionsAreUnsatisfiable) {
    const auto p = sa::makeProblem({});
    const auto x = p->variable(8);
    p->require(op(*p, Operator::UnsignedLess, {x, p->constant(8, 3)}));
    p->require(op(*p, Operator::UnsignedLess, {p->constant(8, 5), x}));
    EXPECT_EQ(p->check({}), Answer::Unsatisfiable);
}

// The values of the solution that a check found, for its variables only and
// until the next check.
TEST(SolverAdapter, GivesTheSolutionItFound) {
    const auto solver = sa::makeSolver({});
    for (std::uint64_t product = 6; product < 40; product += 7) {
        const auto p = solver->problem();
        const auto x = p->variable(16), y = p->variable(16);
        EXPECT_FALSE(p->value(x).has_value());
        p->require(
            op(*p, Operator::Equal, {op(*p, Operator::Mul, {x, y}), p->constant(16, product)}));
        const std::array<sa::Assignment, 1> given{{{y, 3}}};
        ASSERT_EQ(p->check(given), Answer::Satisfiable);
        EXPECT_EQ(p->value(y), 3U);
        EXPECT_EQ((p->value(x).value_or(0) * 3) & 0xffff, product);
        EXPECT_FALSE(p->value(p->constant(16, 1)).has_value());
        const std::array<sa::Term, 1> none{op(*p, Operator::NotEqual, {x, x})};
        ASSERT_EQ(p->check(given, none), Answer::Unsatisfiable);
        EXPECT_FALSE(p->value(x).has_value());
    }
}

// Misuse is reported as a failed problem, never as an exception.
TEST(SolverAdapter, MisuseMarksTheProblemFailed) {
    const auto p = sa::makeProblem({});
    const auto x = p->variable(4), y = p->variable(5);
    static_cast<void>(op(*p, Operator::Add, {x, y}));
    EXPECT_TRUE(p->failed());
    EXPECT_EQ(p->check({}), Answer::Unknown);
    const auto q = sa::makeProblem({});
    q->require(q->variable(3));  // not a condition
    EXPECT_TRUE(q->failed());
    EXPECT_EQ(sa::makeProblem({})->variable(0).id, 0U);
}

// A step limit, unlike a time limit, gives the same answer on every machine.
TEST(SolverAdapter, StepLimitsGiveTheSameAnswerEachTime) {
    for (int run = 0; run < 2; ++run) {
        const auto p = sa::makeProblem({.steps = 1000000});
        const auto x = p->variable(16), y = p->variable(16);
        p->require(op(*p, Operator::Equal, {op(*p, Operator::Mul, {x, y}), p->constant(16, 391)}));
        p->require(op(*p, Operator::UnsignedLess, {p->constant(16, 1), x}));
        p->require(op(*p, Operator::UnsignedLess, {p->constant(16, 1), y}));
        const std::array<sa::Assignment, 1> seventeen{{{x, 17}}};
        EXPECT_EQ(p->check(seventeen), Answer::Satisfiable);
    }
}
