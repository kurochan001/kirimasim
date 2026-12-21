// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The VM takes only a Design that has passed the gate
// (docs/notes/verified-design.md): a plain Design cannot be given to
// vm::run, which is checked at compile time, and a verified one runs.

#include <algorithm>
#include <cstdint>
#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <utility>

#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/types.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"

namespace {

namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;

template <class D>
concept Runnable =
    requires(const D& design, k::Context& context) { kirimasim::vm::run(design, context); };

static_assert(!Runnable<s::Design>, "a plain Design cannot be run");
static_assert(Runnable<s::VerifiedDesign>, "a verified Design can be run");

TEST(VmGate, AVerifiedDesignRuns) {
    // One initial process that returns at once, as in verified_design_test.cpp.
    s::Design d;
    d.sources = {"gate.sv"};
    d.instances = {{"top", "top", s::kNone}};
    s::Process p;
    p.name = "top.initial0";
    p.loc = {0, 1, 1};
    p.blocks.resize(1);
    p.blocks[0].instrs = {{s::Op::Ret, s::voidType(), s::kNone, {}, {0, 1, 1}}};
    d.processes.push_back(std::move(p));
    auto outcome = s::verifyDesign(std::move(d));
    if (!outcome.verified.has_value()) {
        FAIL() << "a minimal Design does not pass the gate";
    }
    k::Context context;
    const auto result = kirimasim::vm::run(*outcome.verified, context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
}

// a && (b || c), with b constant. The catalog here is independent
// of the builder that front and the SIR verifier share.
s::Design expressionDesign() {
    s::Design d;
    d.sources = {"terms.sv"};
    d.instances = {{"top", "top", s::kNone}};
    d.codeKinds = {"expression"};
    d.codeScopes = {"top"};
    d.codeExpressions = {
        {"ttt|&", {{false, false, false}, {true, false, true}, {false, true, true}}, 0}};
    const s::SourceLoc at{0, 1, 1};
    for (const std::string_view arm :
         {"true@0", "false@0", "true-masked@0", "false-masked@0", "1", "true@2", "false@2",
          "true-masked@2", "false-masked@2", "unknown@2", "skipped@2"})
        d.codePoints.push_back({"expression", "top", at,
                                static_cast<std::uint32_t>(d.codePoints.size()), std::string(arm),
                                arm == "1" ? "constant" : ""});
    d.constants = {
        {s::u2(32), {0}, {}}, {s::u2(1), {1}, {}}, {s::u2(1), {0}, {}}, {s::u4(1), {0}, {1}}};
    const auto arg = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    s::Process p;
    p.name = "top.initial0";
    p.kind = s::ProcessKind::Initial;
    p.loc = at;
    p.blocks.resize(1);
    p.blocks[0].instrs = {
        {s::Op::CodeExpr, s::voidType(), s::kNone, {arg(0), arg(1), arg(2), arg(3)}, at},
        {s::Op::CodeExpr, s::voidType(), s::kNone, {arg(0), arg(2), arg(2), arg(3)}, at},
        {s::Op::Ret, s::voidType(), s::kNone, {}, at}};
    d.processes.push_back(std::move(p));
    return d;
}

TEST(ExpressionCoverage, RoundTripCountsOnlyMeasuredTerms) {
    const auto compiled = s::verifyDesign(expressionDesign());
    if (!compiled.verified) FAIL() << "the expression binding was rejected";
    const auto saved = s::print1(*compiled.verified);
    if (!saved) FAIL() << "the design could not be saved";
    EXPECT_NE(saved->find("codeExpressions=["), std::string::npos);
    const auto parsed = s::parse1(*saved);
    if (!parsed.verified) FAIL() << "the saved expression could not be read";
    EXPECT_EQ(s::print1(*parsed.verified), saved);
    k::Context context;
    const auto result = kirimasim::vm::run(*parsed.verified, context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    // a is true-masked then false. c is unknown then skipped.
    const std::uint64_t expected[] = {0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1};
    EXPECT_TRUE(std::ranges::equal(context.coverage().codeCounts(), expected));
}

TEST(ExpressionCoverage, VerifyShapeBindingCatalogAndProbeTogether) {
    for (const auto& error : s::verify(expressionDesign()))
        FAIL() << error.where << ": " << error.message;
    const auto reject = [](auto change) {
        auto d = expressionDesign();
        change(d, d.codeExpressions[0], d.processes[0].blocks[0].instrs[0]);
        return !s::verify(d).empty();
    };
    for (const auto* bad : {"tt", "!tt&", "tt&|", "ttt?&", "tttt&&&", "ttt=="})
        EXPECT_TRUE(reject([&](auto&, auto& e, auto&) { e.shape = bad; })) << bad;
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.codeKinds.clear(); }));
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.codeExpressions.clear(); }));
    EXPECT_TRUE(reject([](auto& d, auto& e, auto&) { d.codeExpressions.push_back(e); }));
    EXPECT_TRUE(reject([](auto&, auto& e, auto&) { e.terms[0].maySkip = true; }));
    EXPECT_TRUE(reject([](auto&, auto& e, auto&) { e.terms[2].fourState = false; }));
    EXPECT_TRUE(reject([](auto&, auto& e, auto&) { e.first = UINT32_MAX; }));
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.codePoints.pop_back(); }));
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.codePoints[2].arm = "false@0"; }));
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.codePoints[4].reason.clear(); }));
    EXPECT_TRUE(reject([](auto& d, auto&, auto&) { d.constants[0].aWords[0] = 1; }));
    EXPECT_TRUE(reject([](auto&, auto&, auto& in) { in.operands.clear(); }));
    EXPECT_TRUE(reject([](auto&, auto&, auto& in) { in.operands.pop_back(); }));
    EXPECT_TRUE(reject([](auto&, auto&, auto& in) { in.operands[1] = in.operands[0]; }));
    EXPECT_TRUE(reject([](auto&, auto&, auto& in) { in.operands[1] = in.operands[3]; }));
    EXPECT_TRUE(reject([](auto&, auto&, auto& in) {
        in.op = s::Op::CodeHit;
        in.operands.resize(1);
    }));
}

}  // namespace
