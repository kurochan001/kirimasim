// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The property program grammar (SIR_SPEC, "A module-scope concurrent
// property") and the limits of the kernel's engine of attempts
// (ASSERTION_COVERAGE_SPEC, "Sequences and properties"). The operators
// themselves are checked by the operator matrix against the Annex F oracle
// (tools/gen_sva_operator_matrix.py).

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "kirimasim/kernel/property_engine.h"
#include "kirimasim/sir/property_program.h"

namespace {

using kirimasim::kernel::PropertyEngine;
using kirimasim::kernel::PropertyNode;
using kirimasim::kernel::PropertyOp;
using kirimasim::sir::parsePropertyProgram;
using kirimasim::sir::PropertyWord;

std::string why(std::string_view text, std::uint32_t predicates) {
    std::string error;
    EXPECT_FALSE(parsePropertyProgram(text, predicates, &error)) << text;
    return error;
}

TEST(PropertyProgram, TimingWordsOfTheFirstForm) {
    const auto now = parsePropertyProgram("now", 3);
    ASSERT_TRUE(now);
    ASSERT_EQ(now->nodes.size(), 6U);
    EXPECT_EQ(now->nodes.back().word, PropertyWord::Ovl);
    EXPECT_FALSE(now->sequence);
    const auto next = parsePropertyProgram("next", 2);
    ASSERT_TRUE(next);
    EXPECT_EQ(next->nodes.back().word, PropertyWord::Novl);
    EXPECT_FALSE(parsePropertyProgram("next", 3));
    EXPECT_FALSE(parsePropertyProgram("now", 0));
}

TEST(PropertyProgram, PrefixForm) {
    const auto p =
        parsePropertyProgram("(ovl (delay 1 $ true (b 0)) (sevent 2 $ (strong (b 1))))", 2);
    ASSERT_TRUE(p);
    const auto& root = p->nodes.back();
    EXPECT_EQ(root.word, PropertyWord::Ovl);
    const auto& delay = p->nodes[root.left];
    EXPECT_EQ(delay.word, PropertyWord::Delay);
    EXPECT_EQ(delay.lo, 1U);
    EXPECT_EQ(delay.hi, kirimasim::sir::kPropertyUnbounded);
    const auto& eventually = p->nodes[root.right];
    EXPECT_EQ(eventually.word, PropertyWord::Sevent);
    EXPECT_EQ(eventually.lo, 2U);
    const auto cover = parsePropertyProgram("(first (rep 0 3 (b 0)))", 1);
    ASSERT_TRUE(cover);
    EXPECT_TRUE(cover->sequence);
}

TEST(PropertyProgram, Rejections) {
    EXPECT_EQ(why("(b 2)", 2), "property program predicate out of range");
    EXPECT_EQ(why("(rep 3 1 (b 0))", 1), "property program bounds out of order");
    EXPECT_EQ(why("(salways 0 $ (weak (b 0)))", 1), "invalid bound in a property program");
    EXPECT_EQ(why("(not (b 0))", 1), "property program needs a property here");
    EXPECT_EQ(why("(ovl (weak (b 0)) (weak (b 0)))", 1), "property program needs a sequence here");
    EXPECT_EQ(why("(weak (rep 0 0 (b 0)))", 1), "a sequence property must admit a nonempty match");
    EXPECT_EQ(why("(weak (b 0)) x", 1), "text after the program");
    EXPECT_EQ(why("(weak (b 0)", 1), "property program word needs ')'");
    EXPECT_EQ(why("(frob (b 0))", 1), "unknown word in a property program");
    std::string deep;
    for (int i = 0; i < 300; ++i)
        deep += "(not ";
    deep += "(weak (b 0))";
    for (int i = 0; i < 300; ++i)
        deep += ")";
    EXPECT_EQ(why(deep, 1), "property program nested too deeply");
}

struct Trace {
    std::vector<std::vector<bool>> ticks;
    std::size_t at = 0;
    static bool test(void* raw, std::uint32_t pred) {
        auto& t = *static_cast<Trace*>(raw);
        return t.ticks[t.at][pred];
    }
};

// req |-> ##[1:$] ack: every pending attempt waits for the same residual, so
// the graph stays small however many attempts are live.
TEST(PropertyEngine, AttemptsShareResiduals) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay,
         .left = 1,
         .right = 2,
         .lo = 1,
         .hi = kirimasim::kernel::kPropertyUnbounded},
        {.op = PropertyOp::Sequence, .left = 3},
        {.op = PropertyOp::Overlapped, .left = 0, .right = 4},
    };
    auto engine = PropertyEngine::compile(program, 2, false);
    ASSERT_TRUE(engine);
    Trace trace;
    std::vector<PropertyEngine::Resolved> out;
    for (int i = 0; i < 5000; ++i) {
        trace.ticks.push_back({true, false});
        trace.at = trace.ticks.size() - 1;
        ASSERT_TRUE(engine->step(&Trace::test, &trace, true, out));
    }
    EXPECT_TRUE(out.empty());
    EXPECT_EQ(engine->live(), 5000U);
    EXPECT_LT(engine->nodes(), 64U);
    trace.ticks.push_back({false, true});
    trace.at = trace.ticks.size() - 1;
    ASSERT_TRUE(engine->step(&Trace::test, &trace, true, out));
    ASSERT_EQ(out.size(), 5001U);
    for (std::size_t i = 0; i < out.size(); ++i) {
        EXPECT_EQ(out[i].attempt, i);  // oldest first
        EXPECT_EQ(out[i].outcome,
                  i < 5000 ? PropertyEngine::Outcome::Pass : PropertyEngine::Outcome::Vacuous);
    }
    EXPECT_EQ(engine->live(), 0U);
}

// a[*1:100000] ##1 b keeps one distinct residual per attempt: the limit ends
// the growth (kirima-assert-limit). A small limit keeps the test short; a
// run uses kNodeLimit.
TEST(PropertyEngine, ResidualLimit) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Repeat, .left = 0, .lo = 1, .hi = 100000},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 1, .right = 2, .lo = 1, .hi = 1},
        {.op = PropertyOp::Sequence, .left = 3},
    };
    constexpr std::size_t limit = 512;
    auto engine = PropertyEngine::compile(program, 2, false, limit);
    ASSERT_TRUE(engine);
    Trace trace{{{true, false}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    bool within = true;
    int steps = 0;
    for (; steps < 100000 && within; ++steps)
        within = engine->step(&Trace::test, &trace, true, out);
    EXPECT_FALSE(within);
    EXPECT_GT(steps, 16);
    EXPECT_GT(engine->nodes(), limit);
    EXPECT_GT(engine->disableAll(), 0U);
    EXPECT_EQ(engine->live(), 0U);
}

// (a ##1 b) intersect c[*3]: the lengths never meet, so the attempt fails at
// its first clock event, not when the longer side ends.
TEST(PropertyEngine, ResidualThatCannotMatchFailsAtOnce) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 1},
        {.op = PropertyOp::Bool, .pred = 2},
        {.op = PropertyOp::Repeat, .left = 3, .lo = 3, .hi = 3},
        {.op = PropertyOp::Intersect, .left = 2, .right = 4},
        {.op = PropertyOp::Sequence, .left = 5},
    };
    auto engine = PropertyEngine::compile(program, 3, false);
    ASSERT_TRUE(engine);
    Trace trace{{{true, true, true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    ASSERT_TRUE(engine->step(&Trace::test, &trace, true, out));
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Fail);
}

// first_match(a ##[1:3] b) intersect 1[*3]: with every later Boolean true the
// first match would come at the second event, yet b can be false there, so
// the attempt stays open and matches at the third.
TEST(PropertyEngine, FirstMatchIsNotJudgedEarly) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 3},
        {.op = PropertyOp::FirstMatch, .left = 2},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Repeat, .left = 4, .lo = 3, .hi = 3},
        {.op = PropertyOp::Intersect, .left = 3, .right = 5},
        {.op = PropertyOp::Sequence, .left = 6},
    };
    auto engine = PropertyEngine::compile(program, 2, false);
    ASSERT_TRUE(engine);
    Trace trace{{{true, false}, {false, false}, {false, true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    for (trace.at = 0; trace.at < 3; ++trace.at) {
        ASSERT_TRUE(engine->step(&Trace::test, &trace, trace.at == 0, out));
        if (trace.at < 2) EXPECT_TRUE(out.empty());
    }
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Pass);
}

TEST(PropertyEngine, MalformedPrograms) {
    const std::vector<PropertyNode> forward{{.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(forward, 1, false));
    const std::vector<PropertyNode> predicate{{.op = PropertyOp::Bool, .pred = 3},
                                              {.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(predicate, 1, false));
    EXPECT_FALSE(PropertyEngine::compile({}, 1, false));
}

}  // namespace
