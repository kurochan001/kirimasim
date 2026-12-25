// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P5 V8d (SIR_SPEC.md, "Delays with min:typ:max"): the three values that the
// front keeps for what VPI asks (38.10), and the verifier's checks of them.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/front/front.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"

namespace {

namespace f = kirimasim::front;
namespace s = kirimasim::sir;
using Choices = std::vector<s::DelayChoice>;

constexpr std::string_view kDesign = "`timescale 1ns/1ns\n"
                                     "module cell_(input a, b, output y);\n"
                                     "  buf (y, a);\n"
                                     "  specify\n"
                                     "    specparam PATHPULSE$ = (1:2:3, 2:3:4);\n"
                                     "    (a => y) = (4:5:6, 7);\n"
                                     "    $setuphold(posedge a, b, 1:2:3, 4);\n"
                                     "    $setup(b, posedge a, 8);\n"
                                     "  endspecify\n"
                                     "endmodule\n"
                                     "module top;\n"
                                     "  reg a, b; wire y, n, m;\n"
                                     "  cell_ u(a, b, y);\n"
                                     "  and #(1:2:3, 4:5:6) g(n, a, b);\n"
                                     "  or #(2) h(m, a, b);\n"
                                     "endmodule\n";

s::Design lowered(const char* member, bool vpi = true) {
    auto pattern =
        (std::filesystem::temp_directory_path() / "kirimasim-delay-choice-XXXXXX").string();
    if (mkdtemp(pattern.data()) == nullptr) return {};
    const std::filesystem::path directory = pattern;
    std::ofstream(directory / "design.sv") << kDesign;
    const std::vector<std::string> args{std::string("--timing=") + member,
                                        (directory / "design.sv").string()};
    f::CompileOptions options;
    options.foreignEnabled = options.vpiDelays = vpi;
    auto result = f::compile(args, options);
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);
    EXPECT_TRUE(result.success) << result.diagnostics << result.verifyErrors;
    if (!result.verified) return {};
    return std::move(*result.verified).release();
}

const s::GateDelay& gate(const s::Design& d, std::string_view name) {
    return *std::ranges::find(d.gateDelays, name, &s::GateDelay::name);
}

s::WrittenTimingCheck check(const s::Design& d, s::TimingCheckKind kind) {
    const auto& written = std::ranges::find(d.timingChecks, kind, &s::TimingCheck::kind)->written;
    EXPECT_TRUE(written);
    return written.value_or(s::WrittenTimingCheck{});
}

TEST(DelayChoices, TheThreeValuesStayWithTheirObjects) {
    for (const auto& [member, index] : {std::pair{"min", -1}, {"typ", 0}, {"max", 1}}) {
        SCOPED_TRACE(member);
        const auto d = lowered(member);
        EXPECT_EQ(d.delayMember, index);
        ASSERT_EQ(d.pathDeclarations.size(), 1U);
        const auto& path = d.pathDeclarations.front();
        EXPECT_EQ(path.delays, (Choices{{4, 5, 6}, {7, 7, 7}}));
        EXPECT_EQ(path.limits, (Choices{{1, 2, 3}, {2, 3, 4}}));
        ASSERT_LT(path.object, d.objectModel.size());
        EXPECT_EQ(d.objectModel[path.object].type, 31);  // vpiModPath
        const auto& both = check(d, s::TimingCheckKind::SetupHold);
        EXPECT_EQ(both.choices, (Choices{{1, 2, 3}, {4, 4, 4}}));
        ASSERT_LT(both.object, d.objectModel.size());
        EXPECT_EQ(d.objectModel[both.object].type, 61);  // vpiTchk
        // One value written needs no three.
        EXPECT_TRUE(check(d, s::TimingCheckKind::Setup).choices.empty());
        const auto& and_ = gate(d, "top.g");
        ASSERT_LT(and_.object, d.objectModel.size());
        EXPECT_EQ(d.objectModel[and_.object].delays, (Choices{{1, 2, 3}, {4, 5, 6}}));
        const auto& or_ = gate(d, "top.h");
        ASSERT_LT(or_.object, d.objectModel.size());
        EXPECT_TRUE(d.objectModel[or_.object].delays.empty());
        EXPECT_TRUE(s::verify(d).empty());
        const auto text = s::toText(d);
        EXPECT_EQ(text.find("delays min\n") != std::string::npos, index < 0);
        EXPECT_EQ(text.find("delays max\n") != std::string::npos, index > 0);
        EXPECT_NE(text.find(" delays=(4:5:6,7:7:7) limits=(1:2:3,2:3:4) object="),
                  std::string::npos)
            << text;
        EXPECT_NE(text.find(" written-choices=(1:2:3,4:4:4) object="), std::string::npos) << text;
    }
}

TEST(DelayChoices, ADesignWithoutVpiHasNone) {
    const auto d = lowered("max", false);
    EXPECT_TRUE(d.pathDeclarations.empty());
    EXPECT_TRUE(d.objectModel.empty());
    EXPECT_TRUE(d.gateDelays.empty());
    for (const auto& one : d.timingChecks) {
        if (one.written) {
            EXPECT_TRUE(one.written->choices.empty());
        }
    }
}

TEST(DelayChoices, VerifierRefusesRowsThatDisagree) {
    const auto at = [](s::Design& d, std::string_view name) -> s::GateDelay& {
        return *std::ranges::find(d.gateDelays, name, &s::GateDelay::name);
    };
    const auto written = [](s::Design& d) -> s::WrittenTimingCheck& {
        return *std::ranges::find(d.timingChecks, s::TimingCheckKind::SetupHold,
                                  &s::TimingCheck::kind)
                    ->written;
    };
    const std::vector<std::pair<const char*, std::function<void(s::Design&)>>> changes{
        {"no such member", [](auto& d) { d.delayMember = 2; }},
        {"another member", [](auto& d) { d.delayMember = 1; }},
        {"another path delay", [](auto& d) { ++d.pathDeclarations[0].delays[0].typ; }},
        {"four path delays", [](auto& d) { d.pathDeclarations[0].delays.resize(4); }},
        {"one path limit", [](auto& d) { d.pathDeclarations[0].limits.pop_back(); }},
        {"another reject limit", [](auto& d) { ++d.pathDeclarations[0].limits[0].typ; }},
        {"another error limit", [](auto& d) { ++d.pathDeclarations[0].limits[1].typ; }},
        {"a path without a row",
         [](auto& d) {
             d.pathDeclarations[0].object = static_cast<std::uint32_t>(d.objectModel.size());
         }},
        {"a path of a check", [&](auto& d) { d.pathDeclarations[0].object = written(d).object; }},
        {"another limit", [&](auto& d) { ++written(d).choices[0].typ; }},
        {"one limit of two", [&](auto& d) { written(d).choices.pop_back(); }},
        {"a check of a path", [&](auto& d) { written(d).object = d.pathDeclarations[0].object; }},
        {"a gate of a path",
         [&](auto& d) { at(d, "top.g").object = d.pathDeclarations[0].object; }},
        {"two gates of an object", [&](auto& d) { at(d, "top.g").object = at(d, "top.h").object; }},
        {"four delays of an object",
         [&](auto& d) { d.objectModel[at(d, "top.g").object].delays.resize(4); }}};
    for (const auto& [name, change] : changes) {
        SCOPED_TRACE(name);
        auto d = lowered("typ");
        ASSERT_TRUE(s::verify(d).empty());
        change(d);
        EXPECT_FALSE(s::verify(d).empty());
    }
}

TEST(DelayChoices, ASavedDesignKeepsThem) {
    const auto verified = s::verifyDesign(lowered("min")).verified;
    if (!verified) FAIL() << "the design did not verify";
    const auto saved = s::print1(*verified);
    if (!saved) FAIL() << "the design was not saved";
    const auto loaded = s::parse1(*saved).verified;
    if (!loaded) FAIL() << "the saved design did not load";
    const auto& before = verified->design();
    const auto& after = loaded->design();
    EXPECT_EQ(after.delayMember, -1);
    EXPECT_EQ(after.pathDeclarations[0].delays, before.pathDeclarations[0].delays);
    EXPECT_EQ(after.pathDeclarations[0].limits, before.pathDeclarations[0].limits);
    EXPECT_EQ(check(after, s::TimingCheckKind::SetupHold),
              check(before, s::TimingCheckKind::SetupHold));
    EXPECT_EQ(gate(after, "top.g").object, gate(before, "top.g").object);
}

}  // namespace
