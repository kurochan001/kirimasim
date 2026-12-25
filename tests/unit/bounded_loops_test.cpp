// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// CODEGEN_SPEC "Locals, counted loops and wide values": what the generator
// computes itself equals the reference semantics, and the number of rounds
// that it finds for a loop is the number that the loop takes.
#include "bounded_loops.h"
#include "kirimasim/front/front.h"
#include "kirimasim/valsem/value.h"
#include "known_values.h"
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {
namespace c = kirimasim::codegen;
namespace f = kirimasim::front;
namespace s = kirimasim::sir;
namespace v = kirimasim::valsem;
using s::Op;

s::Type type(bool isSigned, bool four, std::uint32_t width) {
    if (four) return isSigned ? s::s4(width) : s::u4(width);
    return isSigned ? s::s2(width) : s::u2(width);
}

v::Value reference(Op op, const v::Value& x, const v::Value& y, s::Type to) {
    switch (op) {
        case Op::Add: return v::add(x, y);
        case Op::Sub: return v::sub(x, y);
        case Op::Mul: return v::mul(x, y);
        case Op::Div: return v::div(x, y);
        case Op::Mod: return v::mod(x, y);
        case Op::Neg: return v::neg(x);
        case Op::Not: return v::bitNot(x);
        case Op::And: return v::bitAnd(x, y);
        case Op::Or: return v::bitOr(x, y);
        case Op::Xor: return v::bitXor(x, y);
        case Op::Shl: return v::shl(x, y);
        case Op::Shr: return v::shr(x, y);
        case Op::Pow: return v::pow(x, y);
        case Op::Lt: return v::lt(x, y);
        case Op::Le: return v::le(x, y);
        case Op::Gt: return v::gt(x, y);
        case Op::Ge: return v::ge(x, y);
        case Op::Eq: return v::eq(x, y);
        case Op::Ne: return v::ne(x, y);
        case Op::Partsel: return v::indexedPartSelect(x, y, to.width);
        case Op::Zext: return v::zext(x, to.width, s::isSigned(to));
        case Op::Sext: return v::sext(x, to.width, s::isSigned(to));
        case Op::Trunc: return v::trunc(x, to.width, s::isSigned(to));
        default: return x;  // To2 and To4 of a known value.
    }
}

TEST(KnownValues, EqualTheReference) {
    constexpr std::array ops{
        Op::Add, Op::Sub, Op::Mul,     Op::Div, Op::Pow, Op::Lt,      Op::Le,   Op::Gt,   Op::Ge,
        Op::Eq,  Op::Ne,  Op::Partsel, Op::To2, Op::To4, Op::Partsel, Op::Zext, Op::Sext, Op::Trunc,
        Op::Mod, Op::Neg, Op::Not,     Op::And, Op::Or,  Op::Xor,     Op::Shl,  Op::Shr};
    constexpr std::array widths{1U, 2U, 7U, 31U, 32U, 33U, 63U, 64U};
    std::mt19937_64 random(1);  // NOLINT(bugprone-random-generator-seed)
    const auto pick = [&](std::uint64_t n) { return random() % n; };
    std::array<unsigned, ops.size()> known{};
    for (unsigned round = 0; round < 100000; ++round) {
        const auto which = pick(ops.size());
        const auto op = ops[which];
        const bool wide = op == Op::Partsel && pick(2);
        const auto from = wide ? static_cast<std::uint32_t>(65 + pick(200)) : widths[pick(8)];
        s::Design d;
        std::vector<v::Value> values;
        const auto constant = [&](s::Type t, std::uint64_t small) {
            s::Constant value{t, {}, {}, {}};
            for (std::uint32_t bit = 0; bit < t.width; bit += 64) {
                const auto left = t.width - bit;
                const auto keep = left >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << left) - 1;
                auto a = small != UINT64_MAX ? (bit ? 0 : small) : random();
                if (small == UINT64_MAX && pick(3) == 0) a = std::uint64_t{0} - pick(4);
                value.aWords.push_back(a & keep);
                value.bWords.push_back(
                    s::isFourState(t) && pick(4) == 0 ? random() & random() & random() & keep : 0);
            }
            values.push_back(v::fromWords(value.aWords, value.bWords, t.width, s::isSigned(t)));
            d.constants.push_back(value);
            return s::Operand::constant(
                s::ConstId{static_cast<std::uint32_t>(d.constants.size() - 1)});
        };
        s::Instr in;
        in.op = op;
        in.result = s::TempId{0};
        const auto operand = type(pick(2), pick(2), from);
        in.operands.push_back(constant(operand, UINT64_MAX));
        in.type = operand;
        if (op == Op::Partsel) {
            in.type = type(false, s::isFourState(operand),
                           static_cast<std::uint32_t>(1 + pick(std::min(from, 100U))));
            in.operands.push_back(constant(type(pick(2), pick(2), 32), pick(from + 3)));
        } else if (op == Op::Pow || op == Op::Shl || op == Op::Shr) {
            in.operands.push_back(
                constant(type(pick(2), s::isFourState(operand), widths[pick(8)]), pick(70)));
        } else if (op == Op::Zext || op == Op::Sext) {
            in.type.width = static_cast<std::uint32_t>(from + pick(65 - from));
        } else if (op == Op::Trunc) {
            in.type.width = static_cast<std::uint32_t>(1 + pick(from));
        } else if (op == Op::Neg || op == Op::Not) {
            // The type of the operand.
        } else if (op == Op::To2 || op == Op::To4) {
            in.type = type(s::isSigned(operand), op == Op::To4, from);
        } else {
            in.operands.push_back(constant(operand, pick(4) ? UINT64_MAX : pick(3)));
            if (op == Op::Lt || op == Op::Le || op == Op::Gt || op == Op::Ge || op == Op::Eq ||
                op == Op::Ne)
                in.type = type(false, s::isFourState(operand), 1);
        }
        const auto result = c::knownResult(d, in, {});
        if (!result) continue;
        ++known[which];
        ASSERT_EQ(result->type, in.type);
        // A wide part names the bits of the constant.
        const auto made = result->words
                              ? v::bits(v::fromWords(result->words->aWords, result->words->bWords,
                                                     result->words->type.width, false),
                                        static_cast<std::int64_t>(result->lsb), in.type.width)
                              : v::fromUint(result->bits, in.type.width, false);
        auto expected =
            reference(op, values[0], values.size() > 1 ? values[1] : values[0], in.type);
        expected.isSigned = false;
        ASSERT_EQ(v::toBinary(made), v::toBinary(expected))
            << static_cast<int>(op) << ' ' << v::toBinary(values[0]) << ' '
            << v::toBinary(values.back());
    }
    for (std::size_t i = 0; i < ops.size(); ++i)
        EXPECT_GT(known[i], 100U) << i;
}

struct Loop {
    std::string_view head;
    // The rounds that generated code allows for, or -1 for a loop that stays
    // in the VM.
    int rounds;
};

std::optional<c::BoundedLoops> plan(const std::string& body, std::size_t& visits) {
    auto name =
        (std::filesystem::temp_directory_path() / "kirimasim-bounded-loops-XXXXXX").string();
    if (mkdtemp(name.data()) == nullptr) return {};
    const auto path = std::filesystem::path(name) / "design.sv";
    std::ofstream(path) << R"(package p;
 typedef struct packed { int unsigned rows; logic [99:0] wide; } config_t;
endpackage
module top import p::*; #(parameter int N = 6, parameter config_t C = '{9, 100'd5 << 70})
 (input logic [15:0] in, output logic o);
 always_comb begin
  o = 1'b0;
)" << body << "\n end\nendmodule\n";
    const auto file = std::filesystem::relative(std::filesystem::canonical(path)).string();
    const auto compiled = f::compile(std::vector<std::string>{file});
    std::error_code ignored;
    std::filesystem::remove_all(name, ignored);
    EXPECT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    if (!compiled.success) return {};
    const auto& d = compiled.design();
    for (std::uint32_t p = 0; p < d.processes.size(); ++p) {
        const auto& process = d.processes[p];
        if (process.kind != s::ProcessKind::Comb || process.frame.empty()) continue;
        auto loops = c::frameLoops(d, s::ProcessId{p});
        if (!loops) return {};
        // The block that inverts the output runs once in each round.
        visits = 0;
        for (std::size_t b = 0; b < process.blocks.size(); ++b)
            for (const auto& in : process.blocks[b].instrs)
                if (in.op == Op::Not) visits = std::size_t{1} + loops->extraVisits[b];
        return loops;
    }
    ADD_FAILURE() << "no process with a local in " << body;
    return {};
}

TEST(BoundedLoops, FindsTheRoundsThatALoopTakes) {
    constexpr std::array<Loop, 35> loops{{
        {"for (int i = 0; i < 6; i++)", 6},
        {"for (int i = 0; i < N; i++)", 6},
        {"for (int i = -3; i < 6; i++)", 9},
        {"for (int i = -3; i <= -1; i++)", 3},
        {"for (int unsigned i = 0; i < C.rows; i++)", 9},
        {"for (int unsigned i = 0; i < C.wide[75:70]; i++)", 5},
        {"for (int i = 0; i < 2 ** 5 - 1; i++)", 31},
        {"for (int i = 0; i < 2 ** N; i++)", 64},
        {"for (int i = 0; i < 1 << N; i++)", 64},
        {"for (int i = 0; i < (N | 1) % 4; i++)", 3},
        {"for (int i = 0; i < -N / -2; i++)", -1},
        {"for (int i = N - 1; i >= 0; i--)", 6},
        {"for (int i = 1; i <= N * 2; i = i * 2)", 4},
        {"for (int i = 1; i < 100; i += i)", 7},
        {"for (int i = 0; i != 12; i += 4)", 3},
        {"for (int unsigned i = 64; i / 3 > 1; i = i / 2)", 4},
        {"for (byte i = 0; i < 100; i++)", 100},
        {"for (byte unsigned i = 250; i > 5; i++)", 6},
        {"for (logic [3:0] i = 0; i < 12; i++)", 12},
        {"for (logic signed [3:0] i = -8; i < 7; i++)", 15},
        {"for (longint i = 0; i < 64'sd3; i++)", 3},
        {"for (int i = 0; i < 4096; i++)", 4096},
        {"for (int i = 0; i < 0; i++)", 0},
        {"for (int i = 0; i < 3; i++) for (int j = 0; j < 5; j++)", 15},
        {"for (int i = 0; i < 3; i++) for (int j = 7; j > 4; j--) for (int k = 0; k < 2; k++)", 18},
        {"for (int i = 0; i < 9; i++) if (in[i]) break; else", 9},
        {"for (int i = 0; i < 9; i++) if (in[i]) continue; else", 9},
        // More rounds than the limit, or none that is known.
        {"for (int i = 0; i < 4097; i++)", -1},
        {"for (logic [3:0] i = 0; i < 16; i++)", -1},
        {"for (int i = 0; i < in[3:0]; i++)", -1},
        {"for (int i = in[2:0]; i < 9; i++)", -1},
        {"for (int i = 0; i < 9; i += in[0])", -1},
        {"for (int i = 0; i < 3; i++) for (int j = 0; j < i; j++)", -1},
        {"for (int i = 0; i < 9; i++) if (in[i]) i++; else", -1},
        {"for (int i = 0; i < 6 + 1'bx; i++)", -1},
    }};
    for (const auto& loop : loops) {
        std::size_t visits = 0;
        const auto found = plan(std::string(loop.head) + " o = ~o;", visits);
        EXPECT_EQ(found.has_value(), loop.rounds >= 0) << loop.head;
        if (found && loop.rounds >= 0) {
            EXPECT_GE(visits, static_cast<std::size_t>(loop.rounds)) << loop.head;
            // A loop that takes no round keeps the one visit of its blocks.
            EXPECT_EQ(visits, static_cast<std::size_t>(std::max(loop.rounds, 1))) << loop.head;
        }
    }
}
}  // namespace
