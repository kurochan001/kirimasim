// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P5 V9 (SIR_SPEC.md, "Object model rows"): the rows of the object model that
// coverage counts (40.5.2), and the verifier's checks of their code points.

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

#include "../../src/front/vpi_numbers.h"
#include "kirimasim/front/front.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"

namespace {

namespace f = kirimasim::front;
namespace s = kirimasim::sir;
namespace vpi = kirimasim::front::vpi;

constexpr std::string_view kDesign = "module top;\n"
                                     "  bit clk, a;\n"
                                     "  enum logic {IDLE, BUSY} state = IDLE;\n"
                                     "  always @(posedge clk) begin\n"
                                     "    ;\n"
                                     "    if (state == IDLE) state <= BUSY;\n"
                                     "    if (state == BUSY) state <= IDLE;\n"
                                     "  end\n"
                                     "  p: assert property (@(posedge clk) a);\n"
                                     "endmodule\n";

s::Design lowered(std::vector<std::string> kinds) {
    auto pattern =
        (std::filesystem::temp_directory_path() / "kirimasim-vpi-coverage-XXXXXX").string();
    if (mkdtemp(pattern.data()) == nullptr) return {};
    const std::filesystem::path directory = pattern;
    std::ofstream(directory / "design.sv") << kDesign;
    const std::vector<std::string> args{(directory / "design.sv").string()};
    f::CompileOptions options;
    options.foreignEnabled = true;
    options.codeKinds = kinds;
    auto result = f::compile(args, options);
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);
    EXPECT_TRUE(result.success) << result.diagnostics << result.verifyErrors;
    if (!result.verified) return {};
    return std::move(*result.verified).release();
}

s::ModelObject& row(s::Design& d, vpi::N type) {
    static thread_local s::ModelObject none;
    const auto found = std::ranges::find(d.objectModel, type, &s::ModelObject::type);
    EXPECT_NE(found, d.objectModel.end()) << type;
    return found == d.objectModel.end() ? none = {} : *found;
}

TEST(VpiCoverage, RowsNameTheirCodePoints) {
    auto d = lowered({"line", "fsm", "assertion"});
    for (const auto type : {vpi::If, vpi::Assignment}) {
        const auto& statement = row(d, type);
        EXPECT_TRUE(statement.coverable);
        ASSERT_LT(statement.point, d.codePoints.size());
        EXPECT_EQ(d.codePoints[statement.point].kind, "line");
        EXPECT_EQ(d.codePoints[statement.point].loc.line, 6U);
    }
    EXPECT_NE(row(d, vpi::If).point, row(d, vpi::Assignment).point);
    for (const auto type : {vpi::Begin, vpi::NullStmt, vpi::Always}) {
        EXPECT_FALSE(row(d, type).coverable);
        EXPECT_EQ(row(d, type).point, UINT32_MAX);
    }
    const auto& state = row(d, vpi::FsmHandle);
    EXPECT_TRUE(state.coverable);
    ASSERT_LT(state.point, d.codePoints.size());
    EXPECT_EQ(d.codePoints[state.point].arm, "state@0");
    const auto& assertion = row(d, vpi::Assert);
    EXPECT_FALSE(assertion.coverable);  // It is in no procedure.
    ASSERT_LT(assertion.outcomes, d.codePoints.size());
    EXPECT_EQ(d.codePoints[assertion.outcomes].arm, "attempt");
}

TEST(VpiCoverage, RowsAreThereWithoutCoverage) {
    auto d = lowered({});
    EXPECT_TRUE(d.codePoints.empty());
    for (const auto type : {vpi::If, vpi::FsmHandle}) {
        EXPECT_TRUE(row(d, type).coverable);
        EXPECT_EQ(row(d, type).point, UINT32_MAX);
    }
    EXPECT_EQ(row(d, vpi::Assert).outcomes, UINT32_MAX);
}

TEST(VpiCoverage, VerifierRefusesPointsThatDoNotCountTheRow) {
    const std::vector<std::pair<const char*, std::function<void(s::Design&)>>> changes{
        {"a point outside",
         [](auto& d) { row(d, vpi::If).point = static_cast<std::uint32_t>(d.codePoints.size()); }},
        {"a point of an assertion",
         [](auto& d) { row(d, vpi::If).point = row(d, vpi::Assert).outcomes; }},
        {"a point of a block", [](auto& d) { row(d, vpi::Begin).point = row(d, vpi::If).point; }},
        {"outcomes outside",
         [](auto& d) {
             row(d, vpi::Assert).outcomes = static_cast<std::uint32_t>(d.codePoints.size());
         }},
        {"outcomes of a statement",
         [](auto& d) { row(d, vpi::Assert).outcomes = row(d, vpi::If).point; }},
        {"outcomes from the second", [](auto& d) { ++row(d, vpi::Assert).outcomes; }}};
    for (const auto& [name, change] : changes) {
        SCOPED_TRACE(name);
        auto d = lowered({"line", "fsm", "assertion"});
        ASSERT_TRUE(s::verify(d).empty());
        change(d);
        EXPECT_FALSE(s::verify(d).empty());
    }
}

}  // namespace
