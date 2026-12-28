// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The property program grammar (SIR_SPEC, "A module-scope concurrent
// property") and the limits of the kernel's engine of attempts
// (ASSERTION_COVERAGE_SPEC, "Sequences and properties"). The operators
// themselves are checked by the operator matrix and the matrix of local
// variables against the Annex F oracle (tools/gen_sva_operator_matrix.py,
// tools/gen_sva_local_matrix.py).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "kirimasim/kernel/property_engine.h"
#include "kirimasim/sir/property_program.h"
#include "kirimasim/sir/static_condition.h"

namespace {

using kirimasim::kernel::PropertyEngine;
using kirimasim::kernel::PropertyNode;
using kirimasim::kernel::PropertyOp;
using kirimasim::sir::parsePropertyProgram;
using kirimasim::sir::PropertyWord;

// The value of an optional that the test has asserted: ASSERT_TRUE leaves
// the test before an empty one is read.
template <typename T> T& held(std::optional<T>& o) {
    if (!o) std::abort();
    return *o;
}
template <typename T> const T& held(const std::optional<T>& o) {
    if (!o) std::abort();
    return *o;
}

std::string why(std::string_view text, std::uint32_t predicates, std::uint32_t locals = 0,
                std::uint32_t clocks = 1) {
    std::string error;
    EXPECT_FALSE(parsePropertyProgram(text, predicates, &error, locals, clocks)) << text;
    return error;
}

// The index gives the row whose content is asked for, also among rows with
// the same hash and after it has grown, and nothing once it is cleared.
TEST(PropertyEngine, RowIndexFindsRowsByTheirContent) {
    using kirimasim::kernel::RowIndex;
    for (const std::uint32_t hashes : {1U, 7U, 100000U}) {
        RowIndex index;
        std::vector<std::uint32_t> rows;
        const auto find = [&](std::uint32_t content) {
            return index.find(content % hashes, [&](auto row) { return rows[row] == content; });
        };
        for (int round = 0; round < 2; ++round) {
            for (std::uint32_t k = 0; k < 500; ++k) {
                const auto content = k * 2654435761U;
                ASSERT_EQ(find(content), RowIndex::kNone);
                index.add(content % hashes, k);
                rows.push_back(content);
            }
            for (std::uint32_t k = 0; k < 500; ++k)
                ASSERT_EQ(find(rows[k]), k);
            EXPECT_EQ(find(12345), RowIndex::kNone);
            index.clear();
            rows.clear();
            EXPECT_EQ(find(0), RowIndex::kNone);
        }
    }
}

TEST(PropertyFunction, ChecksTheWholeCallGraphWithoutExpandingRecursion) {
    namespace s = kirimasim::sir;
    s::Design d;
    d.subroutines.resize(2);
    for (auto& helper : d.subroutines) {
        helper.automatic = true;
        helper.returnType = s::u2(1);
        helper.blocks.emplace_back();
    }
    const s::SubroutineId root{0};
    auto& first = d.subroutines[0].blocks[0].instrs.emplace_back();
    first.op = s::Op::Call;
    first.operands.push_back(s::Operand::subroutine(s::SubroutineId{1}));
    auto& nested = d.subroutines[1];
    auto& op = nested.blocks[0].instrs.emplace_back();
    op.op = s::Op::Call;
    op.operands.push_back(s::Operand::subroutine(root));
    EXPECT_TRUE(s::propertyFunction(d, root));
    op.operands[0] = s::Operand::subroutine(s::SubroutineId{2});
    EXPECT_FALSE(s::propertyFunction(d, root));
    op.operands.clear();
    EXPECT_FALSE(s::propertyFunction(d, root));
    for (const auto forbidden :
         {s::Op::Load, s::Op::LoadElem, s::Op::Store, s::Op::Syscall, s::Op::CallTask}) {
        op.op = forbidden;
        EXPECT_FALSE(s::propertyFunction(d, root));
    }
    op.op = s::Op::Fstore;
    EXPECT_TRUE(s::propertyFunction(d, root));
    nested.automatic = false;
    EXPECT_FALSE(s::propertyFunction(d, root));
    nested.automatic = true;
    auto& param = nested.params.emplace_back();
    param.type = s::u2(1);
    EXPECT_TRUE(s::propertyFunction(d, root));
    param.dir = s::Direction::Ref;
    EXPECT_FALSE(s::propertyFunction(d, root));
}

TEST(PropertyFunction, WritesPartsOfItsFrameOnly) {
    namespace s = kirimasim::sir;
    s::Design d;
    auto& fn = d.subroutines.emplace_back();
    fn.automatic = true;
    fn.returnType = s::u2(1);
    auto& op = fn.blocks.emplace_back().instrs.emplace_back();
    const s::SubroutineId root{0};
    for (const auto writing : {s::Op::StoreBits, s::Op::StoreElem}) {
        op.op = writing;
        op.operands = {s::Operand::frame(s::FrameVarId{0})};
        EXPECT_TRUE(s::propertyFunction(d, root));
        op.operands = {s::Operand::slot(s::SlotId{0})};
        EXPECT_FALSE(s::propertyFunction(d, root));
    }
}

TEST(PropertyFunction, ReadsIntegralVariablesAndContainers) {
    namespace s = kirimasim::sir;
    s::Design d;
    auto& fn = d.subroutines.emplace_back();
    fn.automatic = true;
    fn.returnType = s::u2(1);
    auto& op = fn.blocks.emplace_back().instrs.emplace_back();
    const s::SubroutineId root{0};
    op.operands = {s::Operand::slot(s::SlotId{0})};
    s::Type queue;
    queue.kind = s::TypeKind::Queue;
    s::Type real;
    real.kind = s::TypeKind::Real;
    s::Type text;
    text.kind = s::TypeKind::String;
    for (const auto reading : {s::Op::Load, s::Op::LoadElem}) {
        op.op = reading;
        op.type = s::s2(32);
        EXPECT_TRUE(s::propertyFunction(d, root));
        op.type = real;
        EXPECT_TRUE(s::propertyFunction(d, root));
        op.type = text;
        EXPECT_FALSE(s::propertyFunction(d, root));
    }
    op.op = s::Op::Load;
    op.type = queue;
    EXPECT_TRUE(s::propertyFunction(d, root));
    op.op = s::Op::ContainerRead;
    op.operands = {s::Operand::temp(s::TempId{0}), s::Operand::constant(s::ConstId{0})};
    op.type = s::s2(32);
    EXPECT_TRUE(s::propertyFunction(d, root));
    op.type = real;
    EXPECT_TRUE(s::propertyFunction(d, root));
    op.type = text;
    EXPECT_FALSE(s::propertyFunction(d, root));
    op.op = s::Op::ContainerClear;
    op.type = queue;
    EXPECT_FALSE(s::propertyFunction(d, root));
}

TEST(PropertyFunction, PredicatesAskOnlyContainersThatTheyLoad) {
    namespace s = kirimasim::sir;
    s::Subroutine guard;
    auto& block = guard.blocks.emplace_back();
    s::Type queue;
    queue.kind = s::TypeKind::Queue;
    for (std::uint32_t k = 0; k < 2; ++k) {
        auto& in = block.instrs.emplace_back();
        in.op = k == 0 ? s::Op::Load : s::Op::ContainerSize;
        in.type = k == 0 ? queue : s::u2(64);
        in.result = s::TempId{k};
        in.operands = {k == 0 ? s::Operand::slot(s::SlotId{0}) : s::Operand::temp(s::TempId{0})};
    }
    EXPECT_TRUE(s::propertyContainerReads(guard));
    block.instrs[1].operands = {s::Operand::temp(s::TempId{1})};
    EXPECT_FALSE(s::propertyContainerReads(guard));
    block.instrs[1].operands = {s::Operand::constant(s::ConstId{0})};
    EXPECT_FALSE(s::propertyContainerReads(guard));
    block.instrs.resize(1);
    EXPECT_TRUE(s::propertyContainerReads(guard));
    block.instrs.clear();
    EXPECT_FALSE(s::propertyContainerReads(guard));
}

TEST(PropertyProgram, TimingWordsOfTheFirstForm) {
    const auto now = parsePropertyProgram("now", 3);
    ASSERT_TRUE(now.has_value());
    ASSERT_EQ(held(now).nodes.size(), 6U);
    EXPECT_EQ(held(now).nodes.back().word, PropertyWord::Ovl);
    EXPECT_FALSE(held(now).sequence);
    const auto next = parsePropertyProgram("next", 2);
    ASSERT_TRUE(next.has_value());
    EXPECT_EQ(held(next).nodes.back().word, PropertyWord::Novl);
    EXPECT_FALSE(parsePropertyProgram("next", 3));
    EXPECT_FALSE(parsePropertyProgram("now", 0));
}

TEST(PropertyProgram, PrefixForm) {
    const auto p =
        parsePropertyProgram("(ovl (delay 1 $ true (b 0)) (sevent 2 $ (strong (b 1))))", 2);
    ASSERT_TRUE(p.has_value());
    const auto& root = held(p).nodes.back();
    EXPECT_EQ(root.word, PropertyWord::Ovl);
    const auto& delay = held(p).nodes[root.left];
    EXPECT_EQ(delay.word, PropertyWord::Delay);
    EXPECT_EQ(delay.lo, 1U);
    EXPECT_EQ(delay.hi, kirimasim::sir::kPropertyUnbounded);
    const auto& eventually = held(p).nodes[root.right];
    EXPECT_EQ(eventually.word, PropertyWord::Sevent);
    EXPECT_EQ(eventually.lo, 2U);
    const auto cover = parsePropertyProgram("(first (rep 0 3 (b 0)))", 1);
    ASSERT_TRUE(cover.has_value());
    EXPECT_TRUE(held(cover).sequence);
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
        deep += ')';
    EXPECT_EQ(why(deep, 1), "property program nested too deeply");
}

// The words of local variables (16.10, 16.11, 16.13.6): an index after
// `assign`, `scope` and `detect` is a local.
TEST(PropertyProgram, LocalWords) {
    const auto p = parsePropertyProgram(
        "(detect 2 3 (delay 1 1 (b 0) (b 1)) (ovl (scope 0 1 (delay 0 0 (b 0) (assign 1 1)))"
        " (weak (delay 0 0 (b 2) (call 3)))))",
        4, nullptr, 4);
    ASSERT_TRUE(p.has_value());
    EXPECT_FALSE(held(p).sequence);
    const auto& root = held(p).nodes.back();
    EXPECT_EQ(root.word, PropertyWord::Detect);
    EXPECT_EQ(root.lo, 2U);
    EXPECT_EQ(root.hi, 3U);
    std::size_t assigns = 0, scopes = 0, calls = 0;
    for (const auto& n : held(p).nodes) {
        if (n.word == PropertyWord::Assign) {
            ++assigns;
            EXPECT_EQ(n.pred, 1U);
            EXPECT_EQ(n.lo, 1U);
        }
        if (n.word == PropertyWord::Scope) {
            ++scopes;
            EXPECT_EQ(n.lo, 0U);
            EXPECT_EQ(n.hi, 1U);
        }
        calls += n.word == PropertyWord::Call;
    }
    EXPECT_EQ(assigns, 1U);
    EXPECT_EQ(scopes, 1U);
    EXPECT_EQ(calls, 1U);
    // A cover sequence under its detectors is still a sequence.
    const auto cover =
        parsePropertyProgram("(detect 0 1 (b 0) (delay 1 1 (b 1) (call 2)))", 3, nullptr, 2);
    ASSERT_TRUE(cover.has_value());
    EXPECT_TRUE(held(cover).sequence);
    EXPECT_EQ(why("(weak (delay 0 0 (b 0) (assign 0 1)))", 1, 1),
              "property program local out of range");
    EXPECT_EQ(why("(weak (scope 1 0 (b 0)))", 1, 2), "property program locals out of order");
    EXPECT_EQ(why("(not (detect 0 1 (b 0) (weak (b 0))))", 1, 2),
              "property program needs a property here");
    EXPECT_EQ(why("(weak (scope 0 0 (rep 0 0 (b 0))))", 1, 1),
              "a sequence property must admit a nonempty match");
}

// `(ends L)` reads the matches of the detector whose end point is L (16.10):
// a sequence of one event, also at the top of a cover sequence.
TEST(PropertyProgram, EndsWord) {
    const auto p =
        parsePropertyProgram("(detect 0 1 (b 0) (delay 0 0 (ends 0) (call 1)))", 2, nullptr, 2);
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(held(p).sequence);
    std::size_t ends = 0;
    for (const auto& n : held(p).nodes)
        if (n.word == PropertyWord::Ends) {
            ++ends;
            EXPECT_EQ(n.lo, 0U);
        }
    EXPECT_EQ(ends, 1U);
    EXPECT_TRUE(isSequenceWord(PropertyWord::Ends));
    EXPECT_EQ(why("(weak (ends 2))", 1, 2), "property program local out of range");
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
// `clk N x` is no node, and gives its clock to the nodes of x up to another
// one; `detecton` names the clock that reads `matched` (16.13).
TEST(PropertyProgram, ClockWords) {
    const auto two =
        parsePropertyProgram("(clk 1 (novl (b 0) (weak (clk 0 (b 1)))))", 2, nullptr, 0, 2);
    ASSERT_TRUE(two.has_value());
    const auto& nodes = held(two).nodes;
    ASSERT_EQ(nodes.size(), 4U);
    EXPECT_EQ(nodes[0].clock, 1U);
    EXPECT_EQ(nodes[1].clock, 0U);
    EXPECT_EQ(nodes[2].word, PropertyWord::Weak);
    EXPECT_EQ(nodes[2].clock, 1U);
    EXPECT_EQ(nodes[3].clock, 1U);
    const auto detector =
        parsePropertyProgram("(detecton 1 0 1 (b 0) (weak (b 1)))", 2, nullptr, 2, 2);
    ASSERT_TRUE(detector.has_value());
    EXPECT_EQ(held(detector).nodes.back().word, PropertyWord::Detect);
    EXPECT_EQ(held(detector).nodes.back().clock, 1U);
    EXPECT_EQ(held(detector).nodes.front().clock, 0U);

    EXPECT_EQ(why("(clk 2 (weak (b 0)))", 1, 0, 2), "property program clock out of range");
    EXPECT_EQ(why("(clk 1 (weak (b 0)))", 1), "property program clock out of range");
    EXPECT_EQ(why("(detecton 2 0 1 (b 0) (weak (b 0)))", 1, 2, 2),
              "property program clock out of range");
    EXPECT_EQ(why("(clk 1 (weak (b 0))", 1, 0, 2), "property program word needs ')'");
    EXPECT_EQ(why("(clk 1 (weak (b 0)) (b 0))", 1, 0, 2), "property program word needs ')'");
    EXPECT_EQ(why("(not (clk 1 (b 0)))", 1, 0, 2), "property program needs a property here");
}

// `prop N p` is p, which `rec N` inside it begins again (16.12.17). The
// instance begins at a later tick than its property, whatever each operand
// before it matches.
TEST(PropertyProgram, RecursiveWords) {
    const auto p =
        parsePropertyProgram("(prop 3 (pand (weak (b 0)) (novl true (aaccept 1 (rec 3)))))", 2);
    ASSERT_TRUE(p.has_value());
    EXPECT_FALSE(held(p).sequence);
    const auto& nodes = held(p).nodes;
    EXPECT_EQ(nodes.back().word, PropertyWord::Prop);
    EXPECT_EQ(nodes.back().lo, 3U);
    std::size_t again = 0, aborts = 0;
    for (const auto& n : nodes) {
        again += n.word == PropertyWord::Rec && n.lo == 3;
        aborts += n.word == PropertyWord::Aaccept && n.pred == 1;
    }
    EXPECT_EQ(again, 1U);
    EXPECT_EQ(aborts, 1U);

    for (const char* advances :
         {"(novl (b 0) (rec 0))", "(nfol (b 0) (rec 0))", "(ovl (delay 1 1 (b 0) (b 0)) (rec 0))",
          "(fol (delay 0 $ (rep 2 3 (b 0)) (b 0)) (rec 0))", "(next 1 (rec 0))",
          "(always 1 2 (rec 0))", "(snext 2 (not (rec 0)))", "(ovl (goto 2 2 0) (rec 0))",
          "(ovl (isect (b 0) (delay 1 2 (b 0) (b 0))) (rec 0))",
          "(novl (b 0) (ovl (b 0) (rec 0)))"})
        EXPECT_TRUE(parsePropertyProgram("(prop 0 " + std::string(advances) + ")", 2)) << advances;
    for (const char* stays :
         {"(ovl (b 0) (rec 0))", "(rec 0)", "(next 0 (rec 0))", "(always 0 1 (rec 0))",
          "(ovl (rep 0 2 (b 0)) (rec 0))", "(ovl (or (b 0) (delay 1 1 (b 0) (b 0))) (rec 0))",
          "(pand (novl (b 0) (weak (b 0))) (rec 0))", "(until (weak (b 0)) (rec 0))",
          "(ovl (delay 0 3 (b 0) (b 0)) (rec 0))", "(ovl (goto 1 2 0) (rec 0))"})
        EXPECT_EQ(why("(prop 0 " + std::string(stays) + ")", 2),
                  "a recursive property needs an advance in time")
            << stays;
    // What an outer property advances does not count for an inner one.
    EXPECT_EQ(why("(prop 0 (novl (b 0) (prop 1 (rec 1))))", 1),
              "a recursive property needs an advance in time");
    EXPECT_EQ(why("(novl (b 0) (rec 0))", 1), "a recursive instance stands outside its property");
    EXPECT_EQ(why("(pand (prop 0 (weak (b 0))) (novl (b 0) (rec 0)))", 1),
              "a recursive instance stands outside its property");
    EXPECT_EQ(why("(pand (prop 0 (weak (b 0))) (prop 0 (weak (b 0))))", 1),
              "property program number used twice");
    EXPECT_EQ(why("(prop 0 (b 0))", 1), "property program needs a property here");
}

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
    ASSERT_TRUE(engine.has_value());
    Trace trace;
    std::vector<PropertyEngine::Resolved> out;
    for (int i = 0; i < 5000; ++i) {
        trace.ticks.push_back({true, false});
        trace.at = trace.ticks.size() - 1;
        ASSERT_TRUE(held(engine).step(&Trace::test, &trace, true, out));
    }
    EXPECT_TRUE(out.empty());
    EXPECT_EQ(held(engine).live(), 5000U);
    EXPECT_LT(held(engine).nodes(), 64U);
    trace.ticks.push_back({false, true});
    trace.at = trace.ticks.size() - 1;
    ASSERT_TRUE(held(engine).step(&Trace::test, &trace, true, out));
    ASSERT_EQ(out.size(), 5001U);
    for (std::size_t i = 0; i < out.size(); ++i) {
        EXPECT_EQ(out[i].attempt, i);  // oldest first
        EXPECT_EQ(out[i].outcome,
                  i < 5000 ? PropertyEngine::Outcome::Pass : PropertyEngine::Outcome::Vacuous);
    }
    EXPECT_EQ(held(engine).live(), 0U);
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
    ASSERT_TRUE(engine.has_value());
    Trace trace{{{true, false}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    bool within = true;
    int steps = 0;
    for (; steps < 100000 && within; ++steps)
        within = held(engine).step(&Trace::test, &trace, true, out);
    EXPECT_FALSE(within);
    EXPECT_GT(steps, 16);
    EXPECT_GT(held(engine).nodes(), limit);
    EXPECT_GT(held(engine).disableAll(), 0U);
    EXPECT_EQ(held(engine).live(), 0U);
}

// cover sequence (a or a): each operand's match is a match (16.9.7), so the
// pass statement runs twice for the attempt (16.14.3, L18).
TEST(PropertyEngine, MatchesKeepTheirMultiplicity) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Or, .left = 0, .right = 0},
    };
    auto engine = PropertyEngine::compile(program, 1, true);
    ASSERT_TRUE(engine.has_value());
    Trace trace{{{true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    ASSERT_TRUE(held(engine).step(&Trace::test, &trace, true, out));
    ASSERT_EQ(out.size(), 2U);
    for (const auto& r : out) {
        EXPECT_EQ(r.attempt, 0U);
        EXPECT_EQ(r.outcome, PropertyEngine::Outcome::Pass);
    }
    EXPECT_EQ(held(engine).live(), 0U);
}

// cover sequence (a[*1:$])[*1:$]: an attempt has 2^(n-1) matches at its
// n-th event, one for each way to split its run of a into iterations; past
// the limit the run ends (kirima-assert-limit) rather than run the pass
// statement that many times.
TEST(PropertyEngine, MatchLimit) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Repeat, .left = 0, .lo = 1, .hi = kirimasim::kernel::kPropertyUnbounded},
        {.op = PropertyOp::Repeat, .left = 1, .lo = 1, .hi = kirimasim::kernel::kPropertyUnbounded},
    };
    constexpr std::size_t limit = 512;
    auto engine = PropertyEngine::compile(program, 1, true, limit);
    ASSERT_TRUE(engine.has_value());
    Trace trace{{{true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    bool within = true;
    int steps = 0;
    for (; steps < 64 && within; ++steps) {
        out.clear();
        within = held(engine).step(&Trace::test, &trace, steps == 0, out);
        if (within) {
            ASSERT_EQ(out.size(), std::size_t{1} << steps);
        }
    }
    EXPECT_FALSE(within);
    EXPECT_EQ(steps, 11);  // 2^10 = 1024 matches at the eleventh event
}

// (a ##1 b) intersect c[*3]: the lengths never meet// (a ##1 b) intersect c[*3]: the lengths never
// meet, so the attempt fails at its first clock event, not when the longer side ends.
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
    ASSERT_TRUE(engine.has_value());
    Trace trace{{{true, true, true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    ASSERT_TRUE(held(engine).step(&Trace::test, &trace, true, out));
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
    ASSERT_TRUE(engine.has_value());
    Trace trace{{{true, false}, {false, false}, {false, true}}, 0};
    std::vector<PropertyEngine::Resolved> out;
    for (trace.at = 0; trace.at < 3; ++trace.at) {
        ASSERT_TRUE(held(engine).step(&Trace::test, &trace, trace.at == 0, out));
        if (trace.at < 2) {
            EXPECT_TRUE(out.empty());
        }
    }
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Pass);
}

// A trace of a, b and a two-bit v; local 0 is x, one chunk.
struct Locals {
    struct Tick {
        bool a, b;
        std::uint64_t v;
    };
    std::vector<Tick> ticks;
    std::size_t at = 0;
    static bool test(void* raw, std::uint32_t pred) {
        auto& l = *static_cast<Locals*>(raw);
        return pred == 0 ? l.ticks[l.at].a : l.ticks[l.at].b;
    }
    // With locals every predicate comes here. Predicate 2 is v == x, with x
    // at words 1 (a) and 2 (b) of the valuation; predicate 5 reads local 1.
    static bool testIn(void* raw, std::uint32_t pred, std::span<const std::uint64_t> valuation) {
        auto& l = *static_cast<Locals*>(raw);
        if (pred < 2) return test(raw, pred);
        if (pred == 5) return valuation[3] == 1;
        return (valuation[0] & 1) != 0 && valuation[2] == 0 && valuation[1] == l.ticks[l.at].v;
    }
    // Item 1 is v, items 3 and 4 the constants 1 and 2.
    static void apply(void* raw, std::uint32_t item, std::span<const std::uint64_t>,
                      std::span<std::uint64_t> out) {
        auto& l = *static_cast<Locals*>(raw);
        out[0] = item == 1 ? l.ticks[l.at].v : item - 2;
        out[1] = 0;
    }
    PropertyEngine::Hooks hooks() { return {&test, &testIn, &apply, this}; }
};

// (a, x = v) |-> ##1 (v == x): attempts with the same value of x share one
// residual, so the graph stays small however many attempts are live.
TEST(PropertyEngine, ContextsShareResiduals) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Assign, .pred = 1, .lo = 0},
        {.op = PropertyOp::Delay, .left = 0, .right = 1},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Bool, .pred = 2},
        {.op = PropertyOp::Delay, .left = 3, .right = 4, .lo = 1, .hi = 1},
        {.op = PropertyOp::Sequence, .left = 5},
        {.op = PropertyOp::Overlapped, .left = 2, .right = 6},
    };
    const std::uint32_t chunks[] = {1};
    auto engine = PropertyEngine::compile(program, 3, false, PropertyEngine::kNodeLimit, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    const auto hooks = trace.hooks();
    std::vector<PropertyEngine::Resolved> out;
    std::size_t largest = 0;
    for (std::uint64_t i = 0; i < 4000; ++i) {
        // v repeats each value twice, so every second attempt passes.
        trace.ticks.push_back({true, false, (i / 2) % 4});
        trace.at = trace.ticks.size() - 1;
        ASSERT_TRUE(held(engine).step(hooks, PropertyEngine::Starts{1}, out, nullptr));
        largest = std::max(largest, held(engine).nodes());
    }
    EXPECT_LT(largest, 64U);
    ASSERT_EQ(out.size(), 3999U);
    for (std::size_t i = 0; i < out.size(); ++i) {
        EXPECT_EQ(out[i].attempt, i);
        EXPECT_EQ(out[i].outcome,
                  i % 2 == 0 ? PropertyEngine::Outcome::Pass : PropertyEngine::Outcome::Fail);
    }
}

// ((1, x = 2) or (1, x = 1)) ##0 (1, call 6): one call per context, in the
// order of the values (UNSPECIFIED L9), each with its valuation.
TEST(PropertyEngine, CallsPerContext) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::True},
        {.op = PropertyOp::Assign, .pred = 4, .lo = 0},
        {.op = PropertyOp::Delay, .left = 0, .right = 1},
        {.op = PropertyOp::Assign, .pred = 3, .lo = 0},
        {.op = PropertyOp::Delay, .left = 0, .right = 3},
        {.op = PropertyOp::Or, .left = 2, .right = 4},
        {.op = PropertyOp::Call, .pred = 6},
        {.op = PropertyOp::Delay, .left = 5, .right = 6},
        {.op = PropertyOp::Sequence, .left = 7},
    };
    const std::uint32_t chunks[] = {1};
    auto engine = PropertyEngine::compile(program, 7, false, PropertyEngine::kNodeLimit, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    trace.ticks.push_back({false, false, 0});
    std::vector<PropertyEngine::Resolved> out;
    std::vector<PropertyEngine::Call> calls;
    ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{1}, out, &calls));
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Pass);
    ASSERT_EQ(calls.size(), 2U);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_EQ(calls[i].attempt, 0U);
        EXPECT_EQ(calls[i].item, 6U);
        ASSERT_EQ(calls[i].valuation.size(), 3U);
        EXPECT_EQ(calls[i].valuation[0], 1U);
        EXPECT_EQ(calls[i].valuation[1], i + 1);
    }
}

// The detector of a ##1 b: local 0 holds triggered, local 1 matched (the
// previous event's). It steps on events that start no attempt too.
TEST(PropertyEngine, DetectorEndPoints) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 1},
        {.op = PropertyOp::Bool, .pred = 5},
        {.op = PropertyOp::Sequence, .left = 3},
        {.op = PropertyOp::Detect, .left = 2, .right = 4, .lo = 0, .hi = 1},
    };
    const std::uint32_t chunks[] = {1, 1};
    auto engine = PropertyEngine::compile(program, 6, false, PropertyEngine::kNodeLimit, chunks);
    ASSERT_TRUE(engine.has_value());
    EXPECT_TRUE(held(engine).detects());
    Locals trace;
    trace.ticks = {{true, false, 0}, {false, true, 0}, {false, false, 0}, {false, false, 0}};
    std::vector<PropertyEngine::Resolved> out;
    trace.at = 0;
    ASSERT_TRUE(held(engine).idle(trace.hooks()));  // no attempt: the detector still starts
    for (trace.at = 1; trace.at < 4; ++trace.at)
        ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{1}, out, nullptr));
    ASSERT_EQ(out.size(), 3U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Fail);  // matched at a ##1 b: not yet
    EXPECT_EQ(out[1].outcome, PropertyEngine::Outcome::Pass);  // the event after it
    EXPECT_EQ(out[2].outcome, PropertyEngine::Outcome::Fail);
}

// The detector of (a, x = v) ##[1:2] b, read by (ends T) ##0 (call): at the
// event where the matches begun with v = 10 and v = 20 both end, the thread
// forks, and each call sees its value of x (16.10).
TEST(PropertyEngine, DetectorEndsGiveTheirLocals) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Assign, .pred = 1, .lo = 0},
        {.op = PropertyOp::Delay, .left = 0, .right = 1},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 2, .right = 3, .lo = 1, .hi = 2},
        {.op = PropertyOp::Ends, .lo = 1},
        {.op = PropertyOp::Call, .pred = 6},
        {.op = PropertyOp::Delay, .left = 5, .right = 6},
        {.op = PropertyOp::Detect, .left = 4, .right = 7, .lo = 1, .hi = 2},
    };
    const std::uint32_t chunks[] = {1, 1, 1};
    auto engine = PropertyEngine::compile(program, 7, true, PropertyEngine::kNodeLimit, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    trace.ticks = {{true, false, 10}, {true, false, 20}, {false, true, 0}};
    std::vector<PropertyEngine::Resolved> out;
    std::vector<PropertyEngine::Call> calls;
    for (trace.at = 0; trace.at < 3; ++trace.at)
        ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{1}, out, &calls));
    ASSERT_EQ(calls.size(), 2U);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_EQ(calls[i].attempt, 2U);
        EXPECT_EQ(calls[i].item, 6U);
        EXPECT_EQ(calls[i].valuation[0] & 1, 1U);
        EXPECT_EQ(calls[i].valuation[1], 10 * (i + 1));
    }
}

// v == x, with x given to each attempt: the values a procedural assertion had
// when it was reached (16.14.6.1). An attempt keeps them to its result.
TEST(PropertyEngine, StartsWithValues) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::True},
        {.op = PropertyOp::Bool, .pred = 2},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 1},
        {.op = PropertyOp::Sequence, .left = 2},
    };
    const std::uint32_t chunks[] = {1};
    auto engine = PropertyEngine::compile(program, 3, false, PropertyEngine::kNodeLimit, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    trace.ticks = {{false, false, 7}, {false, false, 9}};
    const std::vector<std::vector<std::uint64_t>> values{{1, 9, 0}, {1, 7, 0}, {1, 9, 0}};
    std::vector<PropertyEngine::Resolved> out;
    const PropertyEngine::Starts starts{0, values};
    EXPECT_EQ(starts.count(), 3U);
    ASSERT_TRUE(held(engine).step(trace.hooks(), starts, out, nullptr));
    EXPECT_TRUE(out.empty());
    trace.at = 1;
    ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{}, out, nullptr));
    ASSERT_EQ(out.size(), 3U);
    for (std::size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(out[i].attempt, i);
        EXPECT_EQ(out[i].outcome,
                  i == 1 ? PropertyEngine::Outcome::Fail : PropertyEngine::Outcome::Pass);
        EXPECT_EQ(out[i].captured, values[i]);
    }
}

// Attempts that begin after the clock event of their time step step alone
// (16.14.6), and one attempt ends without the others (16.17).
TEST(PropertyEngine, LateStartsAndOneEnd) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 1},
        {.op = PropertyOp::Sequence, .left = 2},
    };
    auto engine = PropertyEngine::compile(program, 2, false);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    trace.ticks = {{true, false, 0}, {true, true, 0}};
    std::vector<PropertyEngine::Resolved> out;
    ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{1}, out, nullptr));
    ASSERT_TRUE(
        held(engine).step(trace.hooks(), PropertyEngine::Starts{2, {}, true}, out, nullptr));
    EXPECT_TRUE(out.empty());  // the first attempt did not step a second time
    EXPECT_TRUE(held(engine).live(0) && held(engine).live(1) && held(engine).live(2));
    EXPECT_TRUE(held(engine).disable(1));
    EXPECT_FALSE(held(engine).disable(1));
    EXPECT_FALSE(held(engine).live(1));
    trace.at = 1;
    ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{}, out, nullptr));
    ASSERT_EQ(out.size(), 2U);
    EXPECT_EQ(out[0].attempt, 0U);
    EXPECT_EQ(out[1].attempt, 2U);
    EXPECT_EQ(out[1].outcome, PropertyEngine::Outcome::Pass);
}

// a |=> @(clock 1) b: what follows |=> begins at the next instant and waits
// there for the first tick of its clock (16.13.2, F.5.1).
TEST(PropertyEngine, PartsWaitForTheirClock) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1, .clock = 1},
        {.op = PropertyOp::Sequence, .left = 1, .clock = 1},
        {.op = PropertyOp::NonOverlapped, .left = 0, .right = 2},
    };
    EXPECT_FALSE(PropertyEngine::compile(program, 2, false));  // it names a second clock
    auto engine = PropertyEngine::compile(program, 2, false, PropertyEngine::kNodeLimit, {}, 2);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    // Both clocks, clock 0 twice, then clock 1: b is read at the last one.
    trace.ticks = {{true, true, 0}, {false, false, 0}, {false, false, 0}, {false, true, 0}};
    const std::uint64_t clocks[] = {3, 1, 1, 2};
    std::vector<PropertyEngine::Resolved> out;
    for (trace.at = 0; trace.at < 4; ++trace.at) {
        auto hooks = trace.hooks();
        hooks.ticks = clocks[trace.at];
        out.clear();
        ASSERT_TRUE(held(engine).step(hooks, PropertyEngine::Starts{trace.at == 0 ? 1U : 0U}, out,
                                      nullptr));
        EXPECT_EQ(out.size(), trace.at == 3 ? 1U : 0U) << trace.at;
    }
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Pass);
}

// The detector of b, `matched` of which clock 1 reads: a match lasts until the
// first tick of clock 1 after it, and one at a tick of clock 1 until the next
// (16.13.5).
TEST(PropertyEngine, MatchedLastsUntilItsClockReadsIt) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Bool, .pred = 5, .clock = 1},
        {.op = PropertyOp::Sequence, .left = 1, .clock = 1},
        {.op = PropertyOp::Detect, .left = 0, .right = 2, .lo = 0, .hi = 1, .clock = 1},
    };
    const std::uint32_t chunks[] = {1, 1};
    auto engine = PropertyEngine::compile(program, 6, false, PropertyEngine::kNodeLimit, chunks, 2);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    // b matches at 0, and clock 1 reads it at 2 and not again at 3; the match
    // of 3 is read at 4.
    trace.ticks = {{false, true, 0},
                   {false, false, 0},
                   {false, false, 0},
                   {false, true, 0},
                   {false, false, 0}};
    const std::uint64_t clocks[] = {1, 1, 2, 3, 3};
    std::vector<PropertyEngine::Outcome> read;
    for (trace.at = 0; trace.at < 5; ++trace.at) {
        auto hooks = trace.hooks();
        hooks.ticks = clocks[trace.at];
        const bool reads = (hooks.ticks & 2) != 0;
        std::vector<PropertyEngine::Resolved> out;
        ASSERT_TRUE(
            held(engine).step(hooks, PropertyEngine::Starts{reads ? 1U : 0U}, out, nullptr));
        ASSERT_EQ(out.size(), reads ? 1U : 0U) << trace.at;
        if (reads) read.push_back(out[0].outcome);
    }
    using O = PropertyEngine::Outcome;
    EXPECT_EQ(read, (std::vector{O::Pass, O::Fail, O::Pass}));
}

// accept_on (c) (a ##1 b), stepped with no tick at a time step in which c
// holds (16.12.14): a and b wait, and only the abort is read.
TEST(PropertyEngine, AsynchronousAbortNeedsNoTick) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Delay, .left = 0, .right = 1, .lo = 1, .hi = 1},
        {.op = PropertyOp::Sequence, .left = 2},
        {.op = PropertyOp::AcceptOn, .pred = 2, .left = 3, .async = true},
    };
    auto engine = PropertyEngine::compile(program, 3, false);
    ASSERT_TRUE(engine.has_value());
    const auto conditions = held(engine).asyncAborts();
    ASSERT_EQ(conditions.size(), 1U);
    EXPECT_EQ(conditions[0], 2U);
    // An attempt, a time step that decides nothing, and one that aborts it.
    Trace trace;
    trace.ticks = {{true, false, false},
                   {false, false, false},
                   {false, false, true},
                   {true, false, false},
                   {false, false, false}};
    const bool clocked[] = {true, false, false, true, true};
    const std::size_t resolved[] = {0, 0, 1, 0, 2};
    std::vector<PropertyEngine::Outcome> outcomes;
    for (trace.at = 0; trace.at < 5; ++trace.at) {
        const bool tick = clocked[trace.at];
        const PropertyEngine::Hooks hooks{
            .test = Trace::test, .context = &trace, .ticks = tick ? 1U : 0U};
        std::vector<PropertyEngine::Resolved> out;
        ASSERT_TRUE(held(engine).step(hooks, PropertyEngine::Starts{tick ? 1U : 0U}, out, nullptr));
        EXPECT_EQ(out.size(), resolved[trace.at]) << trace.at;
        for (const auto& r : out)
            outcomes.push_back(r.outcome);
    }
    using O = PropertyEngine::Outcome;
    EXPECT_EQ(outcomes, (std::vector{O::Vacuous, O::Fail, O::Fail}));
}

// p: a and (1 |=> p). The attempts of all ticks wait for the same instance,
// so the graph does not grow with the trace (16.12.17).
TEST(PropertyEngine, RecursionUnfoldsAsItGoes) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Sequence, .left = 0},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Again, .lo = 7},
        {.op = PropertyOp::NonOverlapped, .left = 2, .right = 3},
        {.op = PropertyOp::PropAnd, .left = 1, .right = 4},
        {.op = PropertyOp::Named, .left = 5, .lo = 7},
    };
    auto engine = PropertyEngine::compile(program, 1, false, 256);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    trace.ticks.assign(5001, {true, false, 0});
    trace.ticks.back() = {false, false, 0};
    std::vector<PropertyEngine::Resolved> out;
    for (trace.at = 0; trace.at < trace.ticks.size(); ++trace.at) {
        EXPECT_TRUE(out.empty());
        ASSERT_TRUE(held(engine).step(trace.hooks(), PropertyEngine::Starts{1}, out, nullptr))
            << trace.at;
    }
    ASSERT_EQ(out.size(), trace.ticks.size());
    for (const auto& resolved : out)
        EXPECT_EQ(resolved.outcome, PropertyEngine::Outcome::Fail);
    // An instance of a property that is not there.
    auto other = program;
    other[3].lo = 8;
    EXPECT_FALSE(PropertyEngine::compile(other, 1, false));
}

// not not a and p, where p is b and (1 |=> (1, x = v) |-> p): each instance has
// another x, so that the nodes of the ones before it are collected. With them
// goes `not a`, which nothing holds, and the property that `Again` begins gets
// another number.
TEST(PropertyEngine, RecursionOutlivesACollection) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Sequence, .left = 0},
        {.op = PropertyOp::Not, .left = 1},
        {.op = PropertyOp::Not, .left = 2},
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Sequence, .left = 4},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Assign, .pred = 1, .lo = 0},
        {.op = PropertyOp::Again},
        {.op = PropertyOp::Overlapped, .left = 7, .right = 8},
        {.op = PropertyOp::NonOverlapped, .left = 6, .right = 9},
        {.op = PropertyOp::PropAnd, .left = 5, .right = 10},
        {.op = PropertyOp::Named, .left = 11},
        {.op = PropertyOp::PropAnd, .left = 3, .right = 12},
    };
    const std::uint32_t chunks[] = {1};
    auto engine = PropertyEngine::compile(program, 2, false, 128, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    for (std::uint64_t t = 0; t <= 2000; ++t)
        trace.ticks.push_back({true, t < 2000, t});
    std::vector<PropertyEngine::Resolved> out;
    for (trace.at = 0; trace.at < trace.ticks.size(); ++trace.at) {
        EXPECT_TRUE(out.empty());
        ASSERT_TRUE(held(engine).step(
            trace.hooks(), PropertyEngine::Starts{trace.at == 0 ? 1U : 0U}, out, nullptr))
            << trace.at;
    }
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Fail);
}

// 1 |=> (1, x = v) |-> p, over again, with b in each: every step of the attempt
// begins where the one before ended, also after a collection (39.4.2).
TEST(PropertyEngine, StepsJoinAcrossACollection) {
    const std::vector<PropertyNode> program{
        {.op = PropertyOp::Bool, .pred = 1},
        {.op = PropertyOp::Sequence, .left = 0},
        {.op = PropertyOp::True},
        {.op = PropertyOp::Assign, .pred = 1, .lo = 0},
        {.op = PropertyOp::Again},
        {.op = PropertyOp::Overlapped, .left = 3, .right = 4},
        {.op = PropertyOp::NonOverlapped, .left = 2, .right = 5},
        {.op = PropertyOp::PropAnd, .left = 1, .right = 6},
        {.op = PropertyOp::Named, .left = 7},
    };
    const std::uint32_t chunks[] = {1};
    auto engine = PropertyEngine::compile(program, 2, false, 128, chunks);
    ASSERT_TRUE(engine.has_value());
    Locals trace;
    for (std::uint64_t t = 0; t <= 2000; ++t)
        trace.ticks.push_back({true, t < 2000, t});
    std::vector<PropertyEngine::Resolved> out;
    std::vector<PropertyEngine::Step> steps;
    std::uint32_t last = 0;
    for (trace.at = 0; trace.at < trace.ticks.size(); ++trace.at) {
        steps.clear();
        ASSERT_TRUE(held(engine).step(
            trace.hooks(), PropertyEngine::Starts{trace.at == 0 ? 1U : 0U}, out, nullptr, &steps))
            << trace.at;
        ASSERT_EQ(steps.size(), 1U);
        ASSERT_EQ(steps[0].from, last) << trace.at;
        ASSERT_EQ(steps[0].read.size(), 1U);
        EXPECT_EQ(steps[0].read[0], (std::pair{1U, trace.at < 2000}));
        last = steps[0].to;
        if (trace.at < 2000) {
            ASSERT_GT(last, 1U);
        }
    }
    ASSERT_EQ(out.size(), 1U);
    EXPECT_EQ(out[0].outcome, PropertyEngine::Outcome::Fail);
}

TEST(PropertyEngine, MalformedPrograms) {
    const std::vector<PropertyNode> forward{{.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(forward, 1, false));
    const std::vector<PropertyNode> predicate{{.op = PropertyOp::Bool, .pred = 3},
                                              {.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(predicate, 1, false));
    EXPECT_FALSE(PropertyEngine::compile({}, 1, false));
    // A local out of range, a detector's end points that are not distinct
    // one-chunk locals, and a call in a detector.
    const std::uint32_t chunks[] = {1, 2};
    const std::vector<PropertyNode> local{{.op = PropertyOp::Assign, .pred = 0, .lo = 2},
                                          {.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(local, 1, false, PropertyEngine::kNodeLimit, chunks));
    const std::vector<PropertyNode> wide{
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Sequence, .left = 0},
        {.op = PropertyOp::Detect, .left = 0, .right = 1, .lo = 0, .hi = 1}};
    EXPECT_FALSE(PropertyEngine::compile(wide, 1, false, PropertyEngine::kNodeLimit, chunks));
    const std::vector<PropertyNode> called{
        {.op = PropertyOp::Call, .pred = 0},
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Sequence, .left = 1},
        {.op = PropertyOp::Detect, .left = 0, .right = 2, .lo = 0, .hi = 2}};
    const std::uint32_t three[] = {1, 1, 1};
    EXPECT_FALSE(PropertyEngine::compile(called, 1, false, PropertyEngine::kNodeLimit, three));
    // The matches of a local that is no end point, and of a detector read
    // in its own sequence.
    const std::vector<PropertyNode> unended{{.op = PropertyOp::Ends, .lo = 0},
                                            {.op = PropertyOp::Sequence, .left = 0}};
    EXPECT_FALSE(PropertyEngine::compile(unended, 1, false, PropertyEngine::kNodeLimit, three));
    const std::vector<PropertyNode> itself{
        {.op = PropertyOp::Ends, .lo = 0},
        {.op = PropertyOp::Bool, .pred = 0},
        {.op = PropertyOp::Sequence, .left = 1},
        {.op = PropertyOp::Detect, .left = 0, .right = 2, .lo = 0, .hi = 1}};
    EXPECT_FALSE(PropertyEngine::compile(itself, 1, false, PropertyEngine::kNodeLimit, three));
}

}  // namespace
