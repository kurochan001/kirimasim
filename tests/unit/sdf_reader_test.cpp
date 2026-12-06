// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The SDF reader (P6 M6, docs/notes/p6-sdf-proposal.md section 3): the
// syntax of Annex A of IEEE 1497-2001 and the rules on the file itself.

#include <gtest/gtest.h>

#include <string>
#include <variant>

#include "kirimasim/kernel/sdf.h"

namespace {

using namespace kirimasim::kernel::sdf;

std::string wrap(const std::string& header, const std::string& cells) {
    return "(DELAYFILE (SDFVERSION \"3.0\")" + header + cells + ")";
}
std::string cell(const std::string& body, const std::string& instance = "u") {
    return "(CELL (CELLTYPE \"c\") (INSTANCE " + instance + ")" + body + ")";
}
File ok(const std::string& text) {
    const auto r = read(text);
    EXPECT_TRUE(r.file.has_value()) << r.at.line << ":" << r.at.column << ": " << r.error;
    return r.file.value_or(File{});
}
ReadResult bad(const std::string& text) {
    const auto r = read(text);
    EXPECT_FALSE(r.file.has_value());
    return r;
}
const Delay& delayAt(const File& f, std::size_t cellIndex = 0, std::size_t item = 0) {
    return std::get<Delay>(f.cells.at(cellIndex).items.at(item));
}
const Check& checkAt(const File& f, std::size_t item = 0) {
    return std::get<Check>(f.cells.at(0).items.at(item));
}

TEST(SdfReader, HeaderGivesVersionDividerAndTimescale) {
    auto f = ok("(DELAYFILE (SDFVERSION \"IEEE 1497 4.0\") (DESIGN \"top\") (DATE \"x\")"
                " (VENDOR \"v\") (PROGRAM \"p\") (VERSION \"2.1\") (DIVIDER /)"
                " (VOLTAGE 1.8:1.8:1.6) (PROCESS \"typ\") (TEMPERATURE 25)"
                " (TIMESCALE 100 ps) (CELL (CELLTYPE \"c\") (INSTANCE a/b)))");
    EXPECT_EQ(f.version, "4.0");
    EXPECT_EQ(f.divider, '/');
    EXPECT_EQ(f.timescale, -10);
    ASSERT_EQ(f.cells.size(), 1U);
    EXPECT_EQ(f.cells[0].instance, (std::vector<std::string>{"a", "b"}));
    f = ok(wrap("", cell("")));
    EXPECT_EQ(f.divider, '.');
    EXPECT_EQ(f.timescale, -9);
    EXPECT_EQ(ok(wrap("(TIMESCALE 1.0us)", cell(""))).timescale, -6);
    EXPECT_EQ(ok(wrap("(TIMESCALE 10 fs)", cell(""))).timescale, -14);
}

TEST(SdfReader, HeaderRulesAreErrors) {
    const std::string draft =
        "(DELAYFILE (SDFVERSION \"draft\") (CELL (CELLTYPE \"c\") (INSTANCE u)))";
    auto r = bad(draft);
    EXPECT_EQ(r.error, "SDFVERSION names no version of SDF");
    EXPECT_EQ(r.at.line, 1U);
    EXPECT_EQ(r.at.column, draft.find('"') + 1);
    r = bad("(DELAYFILE (DESIGN \"d\") (CELL (CELLTYPE \"c\") (INSTANCE u)))");
    EXPECT_EQ(r.error, "expected (SDFVERSION");
    r = bad(wrap("(TIMESCALE 1ns) (DIVIDER /)", cell("")));
    EXPECT_EQ(r.error, "header entries out of order");
    r = bad(wrap("(TIMESCALE 5 ns)", cell("")));
    EXPECT_EQ(r.error, "the timescale number is 1, 10 or 100");
    r = bad(wrap("(TIMESCALE 1 min)", cell("")));
    EXPECT_EQ(r.error, "the timescale unit is s, ms, us, ns, ps or fs");
    r = bad(wrap("(DIVIDER :)", cell("")));
    EXPECT_EQ(r.error, "the divider is '.' or '/'");
    r = bad("(DELAYFILE (SDFVERSION \"3.0\"))");
    EXPECT_EQ(r.error, "expected a header entry or (CELL");
}

TEST(SdfReader, CommentsAndTheEndOfTheFile) {
    ok("// first\n(DELAYFILE /* a\n comment */ (SDFVERSION \"3.0\") // here\n"
       "(CELL (CELLTYPE \"c\") (INSTANCE u)))\n// last");
    auto r = bad("(DELAYFILE (SDFVERSION \"3.0\") /* open\n\n");
    EXPECT_EQ(r.error, "a comment that does not end");
    r = bad(wrap("", cell("")) + " (");
    EXPECT_EQ(r.error, "text after the end of DELAYFILE");
}

TEST(SdfReader, InstancesAndEscapes) {
    auto f = ok(wrap("", cell("", "") + cell("", "*") + cell("", "a.\\u\\[3\\].b\\.c")));
    EXPECT_EQ(f.cells[0].form, InstanceForm::Region);
    EXPECT_EQ(f.cells[1].form, InstanceForm::All);
    EXPECT_EQ(f.cells[2].form, InstanceForm::Path);
    EXPECT_EQ(f.cells[2].instance, (std::vector<std::string>{"a", "u[3]", "b.c"}));
    // With `/` as the divider, an unescaped `.` is not part of a name.
    auto r = bad("(DELAYFILE (SDFVERSION \"3.0\") (DIVIDER /) (CELL (CELLTYPE \"c\")"
                 " (INSTANCE a.b)))");
    EXPECT_EQ(r.error, "expected ')'");
}

TEST(SdfReader, IoPathsWithEdgesConditionsAndRetain) {
    const auto f = ok(wrap("", cell("(DELAY (ABSOLUTE"
                                    " (IOPATH (posedge clk) q (1) (2))"
                                    " (COND \"name\" a==1'b1&&b (IOPATH c y[0] (3)))"
                                    " (CONDELSE (IOPATH c y[0] (RETAIN (1)) (4)))"
                                    " (IOPATH (01 d) y[3:0] (5))))"
                                    "(DELAY (INCREMENT (IOPATH x.a y ())))")));
    const auto& d0 = delayAt(f, 0, 0);
    EXPECT_EQ(d0.kind, DelayKind::IoPath);
    EXPECT_EQ(d0.from.edge, Edge::Posedge);
    EXPECT_EQ(d0.from.port.name, "clk");
    EXPECT_EQ(d0.to.name, "q");
    EXPECT_EQ(d0.values.size(), 2U);
    EXPECT_FALSE(d0.increment);
    const auto& d1 = delayAt(f, 0, 1);
    EXPECT_EQ(d1.condition, PathCondition::Cond);
    ASSERT_EQ(d1.cond.expression.size(), 5U);
    EXPECT_EQ(d1.cond.expression[0].op, Operator::LogicalAnd);
    EXPECT_EQ(d1.cond.expression[1].op, Operator::Equal);
    EXPECT_EQ(d1.cond.expression[2].signal.name, "a");
    EXPECT_EQ(d1.cond.expression[3].kind, NodeKind::Constant);
    EXPECT_EQ(d1.cond.expression[3].value, 1U);
    EXPECT_EQ(d1.cond.expression[4].signal.name, "b");
    EXPECT_EQ(d1.to.msb, 0);
    const auto& d2 = delayAt(f, 0, 2);
    EXPECT_EQ(d2.condition, PathCondition::CondElse);
    EXPECT_TRUE(d2.retain);
    const auto& d3 = delayAt(f, 0, 3);
    EXPECT_EQ(d3.from.edge, Edge::E01);
    EXPECT_EQ(d3.to.msb, 3);
    EXPECT_EQ(d3.to.lsb, 0);
    const auto& d4 = delayAt(f, 0, 4);
    EXPECT_TRUE(d4.increment);
    EXPECT_EQ(d4.from.port.path, (std::vector<std::string>{"x"}));
    EXPECT_EQ(d4.from.port.name, "a");
    EXPECT_TRUE(d4.values.at(0).delay.empty());
}

TEST(SdfReader, DelayValuesGiveLimitsAndMembers) {
    const auto f = ok(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y"
                                    " (1:2:3) ((4::) (:5:)) ((6:6:6) () (::7)) ())))")));
    const auto& v = delayAt(f).values;
    ASSERT_EQ(v.size(), 4U);
    EXPECT_EQ(v[0].count, 1);
    EXPECT_EQ(v[0].delay.members[1], 2.0);
    EXPECT_TRUE(v[0].reject.empty());
    EXPECT_EQ(v[1].count, 2);
    EXPECT_EQ(v[1].delay.members[0], 4.0);
    EXPECT_FALSE(v[1].delay.members[1].has_value());
    EXPECT_EQ(v[1].reject.members[1], 5.0);
    EXPECT_EQ(v[1].error.members[1], 5.0);
    EXPECT_EQ(v[2].count, 3);
    EXPECT_TRUE(v[2].reject.empty());
    EXPECT_EQ(v[2].error.members[2], 7.0);
    EXPECT_TRUE(v[3].delay.empty());
    // Single numbers give every member; a number may start with its point
    // (1497 example 1) and take an `E` exponent.
    const auto g = ok(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y (.5) (-2E1) (+1.5e-1))))")));
    const auto& w = delayAt(g).values;
    EXPECT_EQ(w[0].delay.members[0], 0.5);
    EXPECT_EQ(w[0].delay.members[2], 0.5);
    EXPECT_EQ(w[1].delay.members[1], -20.0);
    ASSERT_TRUE(w[2].delay.members[1].has_value());
    EXPECT_DOUBLE_EQ(w[2].delay.members[1].value_or(0.0), 0.15);
}

TEST(SdfReader, DelayValueRulesAreErrors) {
    std::string twelve;
    for (int i = 0; i < 12; ++i)
        twelve += " (1)";
    ok(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y" + twelve + ")))")));
    auto r = bad(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y" + twelve + " (1))))")));
    EXPECT_EQ(r.error, "too many delay values");
    r = bad(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y)))")));
    EXPECT_EQ(r.error, "expected a delay value");
    r = bad(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y (::))))")));
    EXPECT_EQ(r.error, "a triple needs at least one number");
    const auto mixed = wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y (1) (2:3:4))))"));
    r = bad(mixed);
    EXPECT_EQ(r.error, "single numbers and triples are mixed in one file (IEEE 1497-2001 5.4.1)");
    EXPECT_EQ(r.at.column, mixed.find("(2:3:4)") + 1);
    // Empty values are neither.
    ok(wrap("", cell("(DELAY (ABSOLUTE (IOPATH a y () (2:3:4))))")));
    r = bad(wrap("", cell("(TIMINGCHECK (SETUP d (posedge c) (-1)))")));
    EXPECT_EQ(r.error, "a sign is not allowed in this value");
}

TEST(SdfReader, OtherDelays) {
    const auto f = ok(wrap("", cell("(DELAY (ABSOLUTE (PORT u1.a (1)) (INTERCONNECT u0.y u1.a (2))"
                                    " (NETDELAY n (3)) (DEVICE (4)) (DEVICE y (5)))"
                                    " (PATHPULSE a y (1) (2)) (PATHPULSE (3))"
                                    " (PATHPULSEPERCENT (25)))")));
    EXPECT_EQ(delayAt(f, 0, 0).kind, DelayKind::Port);
    EXPECT_EQ(delayAt(f, 0, 0).to.path, (std::vector<std::string>{"u1"}));
    EXPECT_EQ(delayAt(f, 0, 1).kind, DelayKind::Interconnect);
    EXPECT_EQ(delayAt(f, 0, 1).from.port.name, "y");
    EXPECT_EQ(delayAt(f, 0, 2).kind, DelayKind::NetDelay);
    EXPECT_FALSE(delayAt(f, 0, 3).ports);
    EXPECT_TRUE(delayAt(f, 0, 4).ports);
    EXPECT_EQ(delayAt(f, 0, 5).kind, DelayKind::PathPulse);
    EXPECT_EQ(delayAt(f, 0, 5).pulseCount, 2);
    EXPECT_FALSE(delayAt(f, 0, 6).ports);
    EXPECT_EQ(delayAt(f, 0, 6).pulseCount, 1);
    EXPECT_EQ(delayAt(f, 0, 7).kind, DelayKind::PathPulsePercent);
    const auto r = bad(wrap("", cell("(DELAY (PATHPULSEPERCENT a y (25) (100.5)))")));
    EXPECT_EQ(r.error, "a PATHPULSEPERCENT value above 100 (IEEE 1497-2001 5.4.15)");
}

TEST(SdfReader, TimingChecks) {
    const auto f = ok(wrap("", cell("(TIMINGCHECK"
                                    " (SETUPHOLD (COND ~rst d) (posedge clk) (-1) (3))"
                                    " (SETUPHOLD d clk (1) (2) (SCOND en==1'b1) (CCOND !rst))"
                                    " (WIDTH (negedge clk) (5)) (SKEW a b (-2))"
                                    " (NOCHANGE (posedge we) addr (1) (-1)))")));
    const auto& c0 = checkAt(f, 0);
    EXPECT_EQ(c0.kind, CheckKind::SetupHold);
    ASSERT_TRUE(c0.first.cond.has_value());
    const auto cond = c0.first.cond.value_or(Condition{});
    ASSERT_EQ(cond.expression.size(), 2U);
    EXPECT_EQ(cond.expression[0].op, Operator::BitNot);
    EXPECT_EQ(c0.first.spec.port.name, "d");
    ASSERT_TRUE(c0.second.has_value());
    EXPECT_EQ(c0.second.value_or(CheckPort{}).spec.edge, Edge::Posedge);
    EXPECT_EQ(c0.limits[0].members[1], -1.0);
    const auto& c1 = checkAt(f, 1);
    ASSERT_TRUE(c1.scond.has_value());
    ASSERT_TRUE(c1.ccond.has_value());
    const auto scond = c1.scond.value_or(Condition{});
    const auto ccond = c1.ccond.value_or(Condition{});
    ASSERT_FALSE(scond.expression.empty());
    ASSERT_FALSE(ccond.expression.empty());
    EXPECT_EQ(scond.expression[0].op, Operator::Equal);
    EXPECT_EQ(ccond.expression[0].op, Operator::LogicalNot);
    EXPECT_FALSE(checkAt(f, 2).second.has_value());
    EXPECT_EQ(checkAt(f, 3).limits[0].members[1], -2.0);
    EXPECT_EQ(checkAt(f, 4).count, 2);
    auto r = bad(wrap("", cell("(TIMINGCHECK (SETUPHOLD (COND en d) clk (1) (2) (CCOND rst)))")));
    EXPECT_EQ(r.error, "SCOND and CCOND come with ports that have no COND");
    r = bad(wrap("", cell("(TIMINGCHECK (SETUP d (COND a[1:0] clk) (1)))")));
    EXPECT_EQ(r.error, "a timing check condition names one bit");
    r = bad(wrap("", cell("(TIMINGCHECK (HOLD d (sideways clk) (1)))")));
    EXPECT_EQ(r.error, "expected an edge identifier");
}

TEST(SdfReader, ConditionsFollowThePrecedenceOfA110) {
    const auto f = ok(wrap("", cell("(DELAY (ABSOLUTE"
                                    " (COND a | b & c (IOPATH x y (1)))"
                                    " (COND a && b || !(c) (IOPATH x y (1)))"
                                    " (COND s ? {a, b[1]} : {1{c}} (IOPATH x y (1)))"
                                    " (COND B1 == 0 (IOPATH x y (1)))))")));
    const auto& e0 = delayAt(f, 0, 0).cond.expression;
    ASSERT_EQ(e0.size(), 5U);
    EXPECT_EQ(e0[0].op, Operator::Or);
    EXPECT_EQ(e0[1].signal.name, "a");
    EXPECT_EQ(e0[2].op, Operator::And);
    const auto& e1 = delayAt(f, 0, 1).cond.expression;
    ASSERT_EQ(e1.size(), 6U);
    EXPECT_EQ(e1[0].op, Operator::LogicalOr);
    EXPECT_EQ(e1[1].op, Operator::LogicalAnd);
    EXPECT_EQ(e1[4].kind, NodeKind::Unary);
    EXPECT_EQ(e1[4].op, Operator::LogicalNot);
    const auto& e2 = delayAt(f, 0, 2).cond.expression;
    ASSERT_EQ(e2.size(), 9U);
    EXPECT_EQ(e2[0].kind, NodeKind::Conditional);
    EXPECT_EQ(e2[2].kind, NodeKind::Concat);
    EXPECT_EQ(e2[2].operands, 2U);
    EXPECT_EQ(e2[4].signal.msb, 1);
    EXPECT_EQ(e2[5].kind, NodeKind::Replicate);
    EXPECT_EQ(e2[6].kind, NodeKind::Constant);
    EXPECT_EQ(e2[7].kind, NodeKind::Concat);
    // A replication's count is a simple expression, so 0, 1 or a signal.
    EXPECT_EQ(e2[6].value, 1U);
    // `B1` is a signal that may be the constant 1 (A.1.8).
    const auto& e3 = delayAt(f, 0, 3).cond.expression;
    ASSERT_EQ(e3.size(), 3U);
    EXPECT_EQ(e3[1].kind, NodeKind::Signal);
    EXPECT_TRUE(e3[1].constantName);
    EXPECT_EQ(e3[1].value, 1U);
    EXPECT_EQ(e3[2].kind, NodeKind::Constant);
}

TEST(SdfReader, LabelsAndTimingEnvironments) {
    const auto f =
        ok(wrap("", cell("(LABEL (ABSOLUTE (dhigh (60)) (dlow (40))))"
                         "(TIMINGENV (PATHCONSTRAINT (NAME \"p\") a b c (1) (2))"
                         " (PERIODCONSTRAINT clk (10) (EXCEPTION (INSTANCE x) (INSTANCE *)))"
                         " (SUM (a b) (c d) (5)) (DIFF (a b) (c d) (1) (2))"
                         " (SKEWCONSTRAINT (posedge clk) (1))"
                         " (ARRIVAL (posedge clk) d (1) (2) (3) (4))"
                         " (SLACK d (1) (2) (3) (4) 5)"
                         " (WAVEFORM clk 10 (posedge 0) (negedge 5)))")));
    ASSERT_EQ(f.cells[0].items.size(), 2U);
    EXPECT_EQ(std::get<Label>(f.cells[0].items[0]).name, "dhigh");
    auto r = bad(wrap("", cell("(TIMINGENV (WAVEFORM clk 10 (posedge 0) (posedge 5)))")));
    EXPECT_EQ(r.error, "an edge pair alternates posedge and negedge");
    r = bad(wrap("", cell("(TIMINGENV (DIFF (a b) (c d) (e f) (1)))")));
    EXPECT_EQ(r.error, "DIFF takes two constraint paths");
}

}  // namespace
