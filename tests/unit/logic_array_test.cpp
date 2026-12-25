// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The output terms of the PLA tasks (1800-2023 20.16; SYSTEM_TASKS.md 18),
// and the operands of $pla.term.
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/logic_array.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;

TEST(LogicArrays, NamesAndWideTerms) {
    for (const auto* bad : {"", "and", "xor$array", "and$", "n$array", "and$planes", "$plane"})
        EXPECT_FALSE(k::logicArrayOf(bad).has_value()) << bad;
    const auto term = [](const char* name, std::vector<k::W4> word, std::vector<k::W4> in,
                         std::uint32_t width) {
        return k::logicArrayTerm(k::logicArrayOf(name).value(), word, in, width);
    };
    const auto is = [](k::W4 got, std::uint64_t a, std::uint64_t b) {
        return got.a == a && got.b == b;
    };
    // Only bit 64 of 65 counts, and the bits above the width never do.
    EXPECT_TRUE(is(term("and$array", {{0, 0}, {~0ULL, 0}}, {{0, 0}, {1, 0}}, 65), 1, 0));
    EXPECT_TRUE(is(term("nor$array", {{0, 0}, {~0ULL, 0}}, {{~0ULL, 0}, {~1ULL, 0}}, 65), 1, 0));
    EXPECT_TRUE(is(term("nand$plane", {{0, ~0ULL}, {0, 1}}, {{0, 0}, {0, 0}}, 65), 0, 0));
    EXPECT_TRUE(is(term("or$plane", {{0, ~0ULL}, {1, 1}}, {{0, 0}, {0, 0}}, 65), 1, 1));
}

TEST(SystemCalls, OperandsOfPlaTerm) {
    // A program with one call, and the errors that its operands give.
    const auto errors = [](s::Type result, std::vector<s::Operand> operands) {
        s::Design d;
        d.instances = {{"top", "top", s::kNone}};
        d.constants = {{s::u4(3), {1}, {0}}, {s::u4(4), {1}, {0}}, {s::u2(3), {1}, {}}};
        d.sources.emplace_back("t.sv");
        const s::SourceLoc at{0, 1, 1};
        s::Process p;
        p.name = "top.initial0";
        p.kind = s::ProcessKind::Initial;
        p.numTemps = 1;
        p.blocks.resize(1);
        p.blocks[0].instrs = {{s::Op::Syscall, result, s::TempId{0}, std::move(operands), at},
                              {s::Op::Ret, s::voidType(), s::kNone, {}, at}};
        d.processes.push_back(std::move(p));
        std::string out;
        for (const auto& error : s::verify(d))
            out += error.message + '\n';
        return out;
    };
    const auto c = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    const auto t = [](const char* text) { return s::Operand::str(text); };
    EXPECT_EQ(errors(s::u4(1), {t("$pla.term"), t("nor$plane"), c(0), c(0)}), "");
    const std::string wrong =
        "syscall: $pla.term takes a logic and two four-state values of one width\n";
    EXPECT_EQ(errors(s::u4(1), {t("$pla.term"), t("xor$plane"), c(0), c(0)}), wrong);
    EXPECT_EQ(errors(s::u4(1), {t("$pla.term"), t("and$array"), c(0), c(1)}), wrong);
    EXPECT_EQ(errors(s::u4(1), {t("$pla.term"), t("and$array"), c(2), c(2)}), wrong);
    EXPECT_EQ(errors(s::u4(1), {t("$pla.term"), t("and$array"), c(0), c(0), c(0)}), wrong);
}
}  // namespace
