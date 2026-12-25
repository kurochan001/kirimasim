// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The tables of assertion points and of the coverage functions
// (SIR_SPEC, "Assertion points and coverage functions in format 1").

#include <cstdint>
#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

#include "kirimasim/sir/code_coverage.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/types.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"

namespace {

namespace s = kirimasim::sir;

/// Two assertions; the first has two sites. One call of each function.
s::Design assertionDesign() {
    s::Design d;
    const s::SourceLoc at{0, 1, 1};
    const s::SourceLoc below{0, 2, 1};
    d.sources = {"assertions.sv"};
    d.instances = {{"top", "top", s::kNone}, {"top.u", "u", s::InstanceId{0}}};
    d.dumpScopes = {{"top", "top", s::DumpScopeKind::Module, s::kNone}};
    d.assertionSites = {{4, 1, 0}, {4, 1, 0}, {4, 2, 0}};
    d.codeKinds = {"assertion"};
    d.codeScopes = {"top"};
    for (const auto& place : {at, below}) {
        std::uint32_t ordinal = 0;
        for (const auto arm : s::kAssertionArms)
            d.codePoints.push_back({"assertion", "top", place, ordinal++, std::string(arm), {}});
    }
    d.codeAssertions = {{0, 0}, {1, 0}, {2, 6}};
    d.coverageDefinitions = {
        {"leaf", {s::InstanceId{1}}}, {"never", {}}, {"top", {s::InstanceId{0}}}};
    d.constants = {{s::s2(32), {22}, {}}, {s::u2(1), {1}, {}}, {s::u2(32), {1}, {}}};
    const auto type = s::Operand::constant(s::ConstId{0});
    const auto covered = s::Operand::constant(s::ConstId{1});
    const auto row = s::Operand::constant(s::ConstId{2});
    s::Process p;
    p.name = "top.initial0";
    p.loc = at;
    p.blocks.resize(1);
    p.numTemps = 2;
    const auto call = [&](std::uint32_t result, std::vector<s::Operand> ops) {
        p.blocks[0].instrs.push_back(
            {s::Op::Syscall, s::s2(32), s::TempId{result}, std::move(ops), at});
    };
    call(0, {s::Operand::str("$coverage.control"), type, type, type, row});
    call(1, {s::Operand::str("$coverage.items"), covered, type, type, row});
    p.blocks[0].instrs.push_back({s::Op::Ret, s::voidType(), s::kNone, {}, at});
    d.processes.push_back(std::move(p));
    return d;
}

TEST(CodeAssertions, TheTablesSurviveTheText) {
    for (const auto& error : s::verify(assertionDesign()))
        FAIL() << error.where << " " << error.message;
    const auto compiled = s::verifyDesign(assertionDesign());
    if (!compiled.verified) FAIL() << "the design was rejected";
    const auto text = s::print1(*compiled.verified);
    if (!text) FAIL() << "the design was not serialized";
    EXPECT_NE(text->find("codeAssertions=["), std::string::npos);
    EXPECT_NE(text->find("coverageDefinitions=["), std::string::npos);
    const auto parsed = s::parse1(*text);
    if (!parsed.verified) FAIL() << "the design was not read back";
    EXPECT_EQ(s::print1(*parsed.verified), text);
}

TEST(CodeAssertions, InconsistentTablesAreRejected) {
    const auto reject = [](auto change) {
        auto d = assertionDesign();
        change(d);
        return !s::verify(d).empty();
    };
    EXPECT_FALSE(reject([](auto&) {}));
    EXPECT_FALSE(reject([](auto& d) { d.codeAssertions.pop_back(); }));
    EXPECT_TRUE(reject([](auto& d) { d.codeKinds = {"line"}; }));
    EXPECT_TRUE(reject([](auto& d) {
        d.codeKinds.clear();
        d.codeScopes.clear();
        d.codePoints.clear();
    }));
    EXPECT_TRUE(reject([](auto& d) { d.codePoints.pop_back(); }));
    EXPECT_TRUE(reject([](auto& d) { std::swap(d.codePoints[1].arm, d.codePoints[2].arm); }));
    EXPECT_TRUE(reject([](auto& d) { d.codePoints[3].loc.line = 2; }));
    EXPECT_TRUE(reject([](auto& d) { d.codePoints[3].reason = "unpacked"; }));
    EXPECT_TRUE(reject([](auto& d) { d.codeAssertions[2].first = 5; }));
    EXPECT_TRUE(reject([](auto& d) { d.codeAssertions[2].first = 12; }));
    EXPECT_TRUE(reject([](auto& d) { d.codeAssertions[2].site = 3; }));
    EXPECT_TRUE(reject([](auto& d) { std::swap(d.codeAssertions[0], d.codeAssertions[2]); }));
    EXPECT_TRUE(reject([](auto& d) { d.codeAssertions[1].site = 0; }));
    EXPECT_TRUE(reject([](auto& d) { d.coverageDefinitions.clear(); }));
    EXPECT_TRUE(reject([](auto& d) { d.coverageDefinitions[1].name.clear(); }));
    EXPECT_TRUE(reject([](auto& d) { d.coverageDefinitions[1].name = "leaf"; }));
    EXPECT_TRUE(reject([](auto& d) { d.coverageDefinitions[1].instances = {s::InstanceId{0}}; }));
    EXPECT_TRUE(reject([](auto& d) { d.coverageDefinitions[1].instances = {s::InstanceId{2}}; }));
    EXPECT_TRUE(reject(
        [](auto& d) { d.coverageDefinitions = {{"top", {s::InstanceId{1}, s::InstanceId{0}}}}; }));
}

TEST(CodeAssertions, MalformedCallsAreRejected) {
    const auto reject = [](std::size_t at, auto change) {
        auto d = assertionDesign();
        change(d, d.processes[0].blocks[0].instrs[at]);
        return !s::verify(d).empty();
    };
    for (const std::size_t at : {std::size_t{0}, std::size_t{1}}) {
        EXPECT_TRUE(reject(at, [](auto&, auto& in) { in.operands.pop_back(); }));
        EXPECT_TRUE(reject(at, [](auto&, auto& in) { in.type = s::u2(32); }));
        for (std::size_t k = 1; k < 4; ++k)
            EXPECT_TRUE(reject(at, [k](auto&, auto& in) { in.operands[k] = in.operands[4]; }));
        EXPECT_TRUE(reject(at, [](auto&, auto& in) { in.operands[4] = in.operands[2]; }));
        EXPECT_TRUE(reject(at, [](auto& d, auto&) { d.constants[2].aWords[0] = 2; }));
        EXPECT_FALSE(reject(at, [](auto& d, auto&) { d.constants[2].aWords[0] = s::kNone; }));
    }
}

}  // namespace
