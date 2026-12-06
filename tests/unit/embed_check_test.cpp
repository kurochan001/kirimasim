// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The designs a library accepts (LIB_EXPORT_SPEC.md 2), as matrices of the
// mechanism: each construct that could schedule an event at a later time,
// with a delay that is a constant 0, a constant that is not 0, and a value
// known only at run time, in each container of a statement; the
// module-level constructs; the ports; and the embedded core's own check at
// run time.

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/embed/check.h"
#include "kirimasim/embed/core.h"
#include "kirimasim/front/front.h"
#include "kirimasim/sir/text_v1.h"

namespace {
namespace e = kirimasim::embed;
namespace f = kirimasim::front;

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-embed-check-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = path.string();
    }
    ~Source() {
        if (!directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }
};

f::CompileResult compile(std::string_view text) {
    Source source(text);
    EXPECT_FALSE(source.file.empty());
    f::CompileOptions options;
    options.preservePorts = true;
    auto result = f::compile(std::vector<std::string>{source.file}, options);
    EXPECT_TRUE(result.success) << text << "\n" << result.diagnostics << result.verifyErrors;
    return result;
}

/// The line of `marker` in `text`, from 1.
std::uint32_t lineOf(std::string_view text, std::string_view marker) {
    const auto at = text.find(marker);
    EXPECT_NE(at, std::string_view::npos) << marker;
    std::uint32_t line = 1;
    for (std::size_t i = 0; i < at && i < text.size(); ++i)
        line += text[i] == '\n' ? 1 : 0;
    return line;
}

struct Statement {
    std::string_view text;
    std::string_view refusal;  ///< A part of the message; empty: accepted.
};

// Each with a delay that is a constant 0, a constant that is not 0 and a
// value known only at run time, where the construct can have all three.
constexpr std::array kStatements{
    Statement{"y = a;", ""},
    Statement{"#5 y = a;", "a delay control that is not 0"},
    Statement{"#0 y = a;", ""},
    Statement{"#D0 y = a;", ""},
    Statement{"#D5 y = a;", "a delay control that is not 0"},
    Statement{"#d y = a;", "a delay control whose value is known only at run time"},
    Statement{"#(1'bx) y = a;", ""},  // x is a zero delay (9.4.1)
    // A variable that only its initializer writes is still a variable.
    Statement{"#t0 y = a;", "a delay control whose value is known only at run time"},
    Statement{"y <= #t0 a;", "an intra-assignment delay whose value is known only at run time"},
    Statement{"->> #t0 e;",
              "a delay of a nonblocking event trigger whose value is known only at run time"},
    Statement{"begin automatic int k = 0;\n/*here*/#k y = a;\nend",
              "a delay control whose value is known only at run time"},
    Statement{"y = #3 a;", "not 0"},
    Statement{"y <= #3 a;", "an intra-assignment delay that is not 0"},
    Statement{"y <= #0 a;", ""},
    Statement{"y <= #d a;", "an intra-assignment delay whose value is known only at run time"},
    Statement{"->> #2 e;", "a delay of a nonblocking event trigger that is not 0"},
    Statement{"->> e;", ""},
    Statement{"v[i] <= #3 a;", "an intra-assignment delay that is not 0"},
    Statement{"v[i] <= #0 a;", ""},
    Statement{"w[1] <= #3 a;", "an intra-assignment delay that is not 0"},
    Statement{"w[i] <= #3 a;", "an intra-assignment delay that is not 0"},
    Statement{"w[i] <= #d a;", "an intra-assignment delay whose value is known only at run time"},
    Statement{"s[0] <= #3 8'h41;", "an intra-assignment delay that is not 0"},
    Statement{"s[0] <= #0 8'h41;", ""},
};

struct Container {
    std::string_view name;
    std::string_view before;  ///< Text before the statement.
    std::string_view after;
};

constexpr std::array kContainers{
    Container{"always", "always @(a) begin\n", "\nend\n"},
    Container{"task", "task automatic t();\n", "\nendtask\nalways @(a) t();\n"},
    Container{"class method", "class C;\ntask automatic run();\n",
              "\nendtask\nendclass\nC c = new;\nalways @(a) c.run();\n"},
    Container{"fork branch", "always @(a) fork begin\n", "\nend join_none\n"},
    Container{"generate block", "if (1) begin : g\nalways @(a) begin\n", "\nend\nend\n"},
};

std::string inModule(std::string_view body) {
    return "module top(input logic a, output logic y);\n"
           "localparam int D0 = 0;\nlocalparam int D5 = 5;\nint d = 0;\nevent e;\nlogic v[4];\n"
           "int i = 0;\nlogic [3:0] w;\nstring s = \"ab\";\ntime t0 = 0;\n" +
           std::string(body) + "endmodule\n";
}

TEST(EmbedCheck, DelaysInEveryContainerOfAStatement) {
    for (const auto& c : kContainers)
        for (const auto& s : kStatements) {
            const std::string marker = "/*here*/";
            // The marker is where the refusal is: before the statement,
            // unless the statement places it.
            const bool placed = s.text.find(marker) != std::string_view::npos;
            const auto text = inModule(std::string(c.before) + (placed ? "" : marker) +
                                       std::string(s.text) + std::string(c.after));
            const auto compiled = compile(text);
            if (!compiled.success) continue;
            const auto refusals = e::designRefusals(compiled.design());
            SCOPED_TRACE(std::string(c.name) + ": " + std::string(s.text));
            if (s.refusal.empty()) {
                EXPECT_TRUE(refusals.empty()) << refusals.front().message;
                continue;
            }
            ASSERT_EQ(refusals.size(), 1U);
            EXPECT_NE(refusals[0].message.find(s.refusal), std::string::npos)
                << refusals[0].message;
            EXPECT_NE(refusals[0].message.find("LIB_EXPORT_SPEC.md 2"), std::string::npos);
            EXPECT_EQ(refusals[0].loc.line, lineOf(text, marker));
        }
}

struct Construct {
    std::string_view text;     ///< A module item of top; marked where it is refused.
    std::string_view refusal;  ///< Empty: accepted.
    std::string_view cells = "";
};

constexpr std::string_view kPathCell =
    "module c1(input a, output y);\nbuf b(y, a);\nspecify\n(a => y) = 3;\nendspecify\nendmodule\n";
constexpr std::string_view kCheckCell =
    "module c2(input a, output y);\nassign y = a;\nspecify\n$setup(a, posedge y, 2);\n"
    "endspecify\nendmodule\n";

constexpr std::array kConstructs{
    Construct{"/*here*/assign #2 y = a;", "a delay of a continuous assignment or a gate"},
    Construct{"/*here*/assign #0 y = a;", ""},
    Construct{"wire w;\n/*here*/assign #(0, 0, 0) w = a;\nassign y = w;", ""},
    Construct{"wire w;\n/*here*/assign #(0, 5) w = a;\nassign y = w;",
              "a delay of a continuous assignment or a gate"},
    Construct{"wire w;\n/*here*/assign #(0, 0, 5) w = a;\nassign y = w;",
              "a delay of a continuous assignment or a gate"},
    Construct{"/*here*/and #1 g(y, a, a);", "a delay of a continuous assignment or a gate"},
    Construct{"wire n;\n/*here*/buf (strong1, weak0) #1 b(n, a);\nassign y = n;",
              "a delay of a continuous assignment or a gate"},
    Construct{"wire n;\n/*here*/nmos #1 m(n, a, a);\nassign y = n;",
              "a delay of a continuous assignment or a gate"},
    Construct{"wire n;\n/*here*/nmos #0 m(n, a, a);\nassign y = n;", ""},
    Construct{"wire n1, n2;\n/*here*/tranif1 #1 s(n1, n2, a);\nassign n1 = a;\nassign y = n2;",
              "a delay of a switch that is not 0"},
    Construct{"wire n1, n2;\n/*here*/tranif1 #(0, 3) s(n1, n2, a);\nassign n1 = a;\nassign y = n2;",
              "a delay of a switch that is not 0"},
    Construct{"wire n1, n2;\n/*here*/tranif1 #0 s(n1, n2, a);\nassign n1 = a;\nassign y = n2;", ""},
    Construct{"/*here*/and #0 g(y, a, a);", ""},
    // Two gates at one position give one refusal.
    Construct{"wire [1:0] n;\n/*here*/and #1 g[1:0](n, {a, a}, {a, a});\nassign y = n[0];",
              "a delay of a continuous assignment or a gate"},
    Construct{"/*here*/and g(y, a, a);", ""},
    Construct{"/*here*/wire #4 n;\nassign n = a;\nassign y = n;", "a net delay that is not 0"},
    Construct{"/*here*/wire #0 n;\nassign n = a;\nassign y = n;", ""},
    Construct{"/*here*/trireg (small) #(0, 0, 7) t;\nassign t = a ? 1'b1 : 1'bz;\nassign y = t;",
              "a trireg net whose charge decays"},
    Construct{"/*here*/trireg (small) t;\nassign t = a ? 1'b1 : 1'bz;\nassign y = t;", ""},
    Construct{"/*here*/c1 u(a, y);", "", kPathCell},  // the path is refused in c1
    Construct{"/*here*/c2 u(a, y);", "", kCheckCell},
    Construct{"clocking cb @(posedge a);\n/*here*/output #2 y;\nendclocking\ninitial cb.y <= 1;",
              "a clocking output skew that is not 0"},
    Construct{"clocking cb @(posedge a);\n/*here*/output #0 y;\nendclocking\ninitial cb.y <= 1;",
              ""},
    Construct{"clocking cb @(posedge a);\n/*here*/input #2 a;\nendclocking\nalways @(cb) y = cb.a;",
              ""},
    Construct{"/*here*/initial $sdf_annotate(\"x.sdf\");",
              "a library cannot annotate delays with $sdf_annotate"},
    Construct{"import \"DPI-C\" function int f(int x);\nalways @(a) /*here*/y = f(1) != 0;",
              "a library cannot call a DPI-C import"},
    Construct{"export \"DPI-C\" function g;\n/*here*/function int g();\nreturn 1;\nendfunction",
              "through DPI-C"},
};

TEST(EmbedCheck, ModuleItemsThatScheduleLaterOrCallOutside) {
    for (const auto& c : kConstructs) {
        const auto text = std::string(c.cells) + "module top(input logic a, output logic y);\n" +
                          std::string(c.text) + "\nendmodule\n";
        const auto compiled = compile(text);
        if (!compiled.success) continue;
        const auto refusals = e::designRefusals(compiled.design());
        SCOPED_TRACE(std::string(c.text));
        if (!c.cells.empty()) {
            // The construct of the cell is refused where it is.
            ASSERT_EQ(refusals.size(), 1U);
            EXPECT_EQ(refusals[0].loc.line, 4U);
            continue;
        }
        if (c.refusal.empty()) {
            EXPECT_TRUE(refusals.empty()) << refusals.front().message;
            continue;
        }
        ASSERT_EQ(refusals.size(), 1U);
        EXPECT_NE(refusals[0].message.find(c.refusal), std::string::npos) << refusals[0].message;
        EXPECT_EQ(refusals[0].loc.line, lineOf(text, "/*here*/"));
    }
}

TEST(EmbedCheck, AGateDelayIsConstantOnlyWhileOnlyConstantsAreStored) {
    // The front keeps a MOS gate's delays in private slots that its
    // capture process stores; the check reads the constants stored there.
    const auto compiled =
        compile("module top(input logic a, output logic y);\nwire n;\nnmos #0 m(n, a, a);\n"
                "assign y = n;\nendmodule\n");
    ASSERT_TRUE(compiled.success);
    ASSERT_TRUE(e::designRefusals(compiled.design()).empty());
    // The same design, with a delay slot's store changed.
    const auto changed = [&](bool constant) {
        auto design = compiled.design();
        const auto nonzero =
            kirimasim::sir::ConstId{static_cast<std::uint32_t>(design.constants.size())};
        design.constants.push_back({kirimasim::sir::u2(64), {5}, {}, {}});
        for (auto& process : design.processes)
            for (auto& block : process.blocks)
                for (auto& in : block.instrs) {
                    if (in.op != kirimasim::sir::Op::Store || in.operands.size() != 2 ||
                        in.operands[0].kind != kirimasim::sir::Operand::Kind::Slot)
                        continue;
                    const auto& name = design.slots[in.operands[0].id].name;
                    if (name.find("$delay") == std::string::npos) continue;
                    in.operands[1] = constant
                                         ? kirimasim::sir::Operand::constant(nonzero)
                                         : kirimasim::sir::Operand::temp(kirimasim::sir::TempId{0});
                    return e::designRefusals(design);
                }
        ADD_FAILURE() << "no delay slot";
        return std::vector<e::Refusal>{};
    };
    const auto later = changed(true);
    ASSERT_EQ(later.size(), 1U);
    EXPECT_NE(later[0].message.find("that is not 0"), std::string::npos) << later[0].message;
    const auto runTime = changed(false);
    ASSERT_EQ(runTime.size(), 1U);
    EXPECT_NE(runTime[0].message.find("known only at run time"), std::string::npos)
        << runTime[0].message;
    // A delay that is not a load of such a slot, and a delay operand that
    // is a slot itself, are known only at run time.
    for (const bool asSlot : {false, true}) {
        auto design = compiled.design();
        bool done = false;
        for (auto& process : design.processes)
            for (auto& block : process.blocks)
                for (auto& in : block.instrs) {
                    if (done) break;
                    if (asSlot && in.op == kirimasim::sir::Op::StrengthDriveDelay) {
                        in.operands[2] = kirimasim::sir::Operand::slot(kirimasim::sir::SlotId{1});
                        done = true;
                    }
                    if (!asSlot && in.op == kirimasim::sir::Op::Load &&
                        design.slots[in.operands[0].id].name.find("$delay") != std::string::npos) {
                        in.op = kirimasim::sir::Op::Not;
                        done = true;
                    }
                }
        ASSERT_TRUE(done);
        const auto refusals = e::designRefusals(design);
        ASSERT_EQ(refusals.size(), 1U) << asSlot;
        EXPECT_NE(refusals[0].message.find("known only at run time"), std::string::npos)
            << refusals[0].message;
    }
}

std::vector<e::PortFacts> facts(const f::CompileResult& compiled) {
    std::vector<e::PortFacts> list;
    list.reserve(compiled.topPorts.size());
    for (const auto& p : compiled.topPorts)
        list.push_back({p.name, p.loc, static_cast<e::PortDirection>(p.direction), p.integral,
                        p.width, p.fourState, p.scalar, p.slot, p.spelling, p.isSigned});
    return list;
}

TEST(EmbedCheck, PortsAreInputsAndOutputsOfIntegralTypes) {
    constexpr std::string_view text = R"(module top(
  input logic a,
  input bit b,
  input logic [0:0] c,
  input logic signed [64:0] d,
  output int o,
  input struct packed { logic [2:0] x; bit y; } p,
  inout wire g,
  input real q,
  input logic u [2],
  input string s);
  assign o = a + b + c + d + p + int'(q) + u[0] + s.len();
endmodule
)";
    const auto compiled = compile(text);
    ASSERT_TRUE(compiled.success);
    std::vector<e::Refusal> refusals;
    const auto all = facts(compiled);
    const auto shapes = e::portShapes(compiled.design(), all, false, refusals);
    ASSERT_EQ(shapes.size(), 6U);
    const std::array<std::string_view, 6> names{"a", "b", "c", "d", "o", "p"};
    const std::array<std::uint32_t, 6> widths{1, 1, 1, 65, 32, 4};
    const std::array<bool, 6> four{true, false, true, true, false, true};
    const std::array<bool, 6> scalar{true, true, false, false, false, false};
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        SCOPED_TRACE(names[i]);
        EXPECT_EQ(shapes[i].name, names[i]);
        EXPECT_EQ(shapes[i].path, "top." + std::string(names[i]));
        EXPECT_EQ(shapes[i].width, widths[i]);
        EXPECT_EQ(shapes[i].fourState, four[i]);
        EXPECT_EQ(shapes[i].scalar, scalar[i]);
        EXPECT_EQ(shapes[i].output, names[i] == "o");
    }
    const std::array<std::string_view, 4> refused{
        "'g' is an inout port", "'q' is not of an integral type", "'u' is not of an integral type",
        "'s' is not of an integral type"};
    ASSERT_EQ(refusals.size(), refused.size());
    for (std::size_t i = 0; i < refused.size(); ++i) {
        EXPECT_NE(refusals[i].message.find(refused[i]), std::string::npos) << refusals[i].message;
        EXPECT_EQ(refusals[i].loc.line, 8 + i);
    }
    // A two-state library passes every port as bit.
    refusals.clear();
    for (const auto& s : e::portShapes(compiled.design(), all, true, refusals))
        EXPECT_FALSE(s.fourState) << s.name;
}

TEST(EmbedCheck, TheFrontGivesWhatTheWrapperRepeats) {
    // The top's name, its time unit, its value parameters with the values
    // elaboration gave them, and how its ports' names are written
    // (LIB_EXPORT_SPEC.md 2 and 3).
    constexpr std::string_view text = R"(`timescale 1ns/1ps
module \top-1 #(parameter N = 4, parameter logic [3:0] B = 4'b1x0z,
    parameter signed S = 8'd3, parameter unsigned U = -2, parameter real R = 0.5,
    parameter Q = 1.5, parameter shortreal F = 2.0, parameter string T = "a\"b",
    parameter type Y = logic, parameter int A [2] = '{1, 2})
   (input logic signed [N-1:0] \in+a , input bit begin_, output logic \module );
  localparam L = 3;
  assign \module = ^\in+a ^ begin_;
endmodule
)";
    const auto compiled = compile(text);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics;
    ASSERT_EQ(compiled.topModules.size(), 1U);
    const auto& top = compiled.topModules[0];
    EXPECT_EQ(top.spelling, "\\top-1 ");
    EXPECT_TRUE(top.timeUnit);
    using P = f::TopParameter;
    ASSERT_EQ(top.parameters.size(), 8U);
    const auto& n = top.parameters[0];
    EXPECT_EQ(n.spelling, "N");
    EXPECT_EQ(n.kind, P::Kind::Integral);
    EXPECT_EQ(n.typeFrom, P::TypeFrom::Value);
    EXPECT_EQ(n.width, 32U);
    EXPECT_TRUE(n.isSigned);
    EXPECT_EQ(n.value, std::string(29, '0') + "100");
    const auto& b = top.parameters[1];
    EXPECT_EQ(b.typeFrom, P::TypeFrom::Declaration);
    EXPECT_EQ(b.value, "1x0z");
    EXPECT_TRUE(b.fourState);
    EXPECT_FALSE(b.isSigned);
    // With `signed` and no range, the width is the value's (6.20.2).
    const auto& sv = top.parameters[2];
    EXPECT_EQ(sv.typeFrom, P::TypeFrom::Value);
    EXPECT_EQ(sv.signing, "signed");
    EXPECT_EQ(sv.width, 8U);
    EXPECT_TRUE(sv.isSigned);
    EXPECT_EQ(top.parameters[3].signing, "unsigned");
    EXPECT_FALSE(top.parameters[3].isSigned);
    EXPECT_EQ(top.parameters[4].kind, P::Kind::Real);
    EXPECT_EQ(top.parameters[4].typeFrom, P::TypeFrom::Declaration);
    EXPECT_EQ(top.parameters[4].realBits, 0x3fe0000000000000U);
    EXPECT_EQ(top.parameters[5].kind, P::Kind::Real);
    EXPECT_EQ(top.parameters[5].typeFrom, P::TypeFrom::Value);
    EXPECT_EQ(top.parameters[6].kind, P::Kind::ShortReal);
    EXPECT_EQ(top.parameters[6].realBits, 0x40000000U);
    EXPECT_EQ(top.parameters[7].kind, P::Kind::String);
    EXPECT_EQ(top.parameters[7].value, "a\"b");
    // Neither the type parameter nor the unpacked array; never the local one.
    EXPECT_EQ(top.undeclared, (std::vector<std::string>{"Y", "A"}));
    ASSERT_EQ(compiled.topPorts.size(), 3U);
    EXPECT_EQ(compiled.topPorts[0].spelling, "\\in+a ");
    EXPECT_TRUE(compiled.topPorts[0].isSigned);
    EXPECT_EQ(compiled.topPorts[1].spelling, "begin_");
    EXPECT_FALSE(compiled.topPorts[1].isSigned);
    // A keyword is escaped too.
    EXPECT_EQ(compiled.topPorts[2].spelling, "\\module ");
    std::vector<e::Refusal> refusals;
    const auto shapes = e::portShapes(compiled.design(), facts(compiled), false, refusals);
    ASSERT_EQ(shapes.size(), 3U);
    EXPECT_EQ(shapes[0].spelling, "\\in+a ");
    EXPECT_TRUE(shapes[0].isSigned);
}

TEST(EmbedCheck, ATopWithNoTimeUnitHasNone) {
    const auto compiled = compile("module top(input logic a, output logic y);\n"
                                  "assign y = a;\nendmodule\n");
    ASSERT_TRUE(compiled.success);
    ASSERT_EQ(compiled.topModules.size(), 1U);
    EXPECT_EQ(compiled.topModules[0].spelling, "top");
    EXPECT_FALSE(compiled.topModules[0].timeUnit);
    EXPECT_TRUE(compiled.topModules[0].parameters.empty());
    EXPECT_TRUE(compiled.topModules[0].undeclared.empty());
}

TEST(EmbedCheck, APortThatIsNotOneVariableOrNetIsRefused) {
    // An explicit port expression of a part of a variable (23.2.2.2).
    const auto compiled = compile("module top(.p(v[1:0]), y);\ninput [3:0] v;\noutput y;\n"
                                  "assign y = ^v;\nendmodule\n");
    ASSERT_TRUE(compiled.success);
    std::vector<e::Refusal> refusals;
    const auto shapes = e::portShapes(compiled.design(), facts(compiled), false, refusals);
    ASSERT_EQ(shapes.size(), 1U);
    EXPECT_EQ(shapes[0].name, "y");
    ASSERT_EQ(refusals.size(), 1U);
    EXPECT_NE(refusals[0].message.find("'p' is not one variable or net of the top"),
              std::string::npos)
        << refusals[0].message;
    // slang places such a port at the declaration that its expression names.
    EXPECT_NE(refusals[0].loc.line, 0U);
    // slang refuses a ref or an interface port of a top-level module; the
    // check refuses them too, and a port of several parts, which the front
    // marks with no direction.
    for (const auto direction : {e::PortDirection::Ref, e::PortDirection::None}) {
        refusals.clear();
        const std::array<e::PortFacts, 1> one{
            e::PortFacts{"r", {}, direction, true, 8, true, false, std::nullopt}};
        EXPECT_TRUE(e::portShapes(compiled.design(), one, false, refusals).empty());
        ASSERT_EQ(refusals.size(), 1U);
        EXPECT_NE(refusals[0].message.find(direction == e::PortDirection::Ref
                                               ? "'r' is a ref port"
                                               : "'r' is not one input or output"),
                  std::string::npos);
    }
    // Facts of a type that is not integral, and of a slot that the design
    // does not have, from another front than this one.
    refusals.clear();
    const std::array<e::PortFacts, 2> odd{
        e::PortFacts{
            "q", {}, e::PortDirection::In, false, 64, false, false, compiled.topPorts[1].slot},
        e::PortFacts{
            "z", {}, e::PortDirection::In, true, 1, true, true, kirimasim::sir::SlotId{1000000}}};
    EXPECT_TRUE(e::portShapes(compiled.design(), odd, false, refusals).empty());
    ASSERT_EQ(refusals.size(), 2U);
    EXPECT_NE(refusals[0].message.find("'q' is not of an integral type"), std::string::npos);
    EXPECT_NE(refusals[1].message.find("'z' is not one variable or net of the top"),
              std::string::npos);
}

struct Capture {
    std::FILE* file = std::tmpfile();
    ~Capture() {
        if (file) std::fclose(file);
    }
    [[nodiscard]] std::string text() const {
        EXPECT_EQ(std::fflush(file), 0);
        EXPECT_EQ(std::fseek(file, 0, SEEK_SET), 0);
        std::string result;
        std::array<char, 512> buffer{};
        while (const auto count = std::fread(buffer.data(), 1, buffer.size(), file))
            result.append(buffer.data(), count);
        return result;
    }
};

TEST(EmbedCheck, TheCoreEndsAModelThatSchedulesLaterAllTheSame) {
    // lib-create refuses this design; the core, given it all the same,
    // ends M at the call that schedules the event.
    const auto compiled =
        compile("module top(input logic a, output logic y);\nalways @(a) #5 y = a;\nendmodule\n");
    ASSERT_TRUE(compiled.success);
    ASSERT_FALSE(e::designRefusals(compiled.design()).empty());
    if (!compiled.verified) FAIL();
    const auto sir = kirimasim::sir::print1(compiled.verified.value()).value_or("");
    ASSERT_FALSE(sir.empty());
    Capture out;
    Capture err;
    std::string error;
    const std::array<e::Port, 2> ports{e::Port{"top.a", false}, e::Port{"top.y", true}};
    auto m = e::Instance::create(sir, ports, {0, out.file, err.file}, error);
    ASSERT_NE(m, nullptr) << error;
    std::array<std::uint64_t, 2> in{0, 0};
    std::array<std::uint64_t, 2> outputs{};
    std::array<std::uint32_t, 1> now{};
    std::array<std::uint32_t, 1> after{};
    // The first call drives a from z to 1, which wakes the process.
    in[0] = 1;
    EXPECT_EQ(m->eval(3, in, outputs, now, after), e::State::Fatal);
    EXPECT_NE(err.text().find("scheduled an event at a later time than the host's time 3"),
              std::string::npos)
        << err.text();
    EXPECT_EQ(m->eval(4, in, outputs, now, after), e::State::Ended);
}

}  // namespace
