// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "known_values.h"

namespace kirimasim::codegen {
namespace {
using sir::Op;
using sir::Operand;

std::uint64_t mask(std::uint32_t width) {
    return width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
}
std::int64_t extended(const KnownValue& v) {
    const auto unused = 64 - v.type.width;
    return static_cast<std::int64_t>(v.bits << unused) >> unused;
}
// Some bits of a constant, when all of them are known.
std::optional<std::uint64_t> part(const sir::Constant& c, std::uint64_t lsb, std::uint32_t width) {
    const auto take = [&](const std::vector<std::uint64_t>& words) {
        const auto at = [&](std::uint64_t i) { return i < words.size() ? words[i] : 0; };
        const auto word = lsb / 64, shift = lsb % 64;
        return ((at(word) >> shift) | (shift ? at(word + 1) << (64 - shift) : 0)) & mask(width);
    };
    if (take(c.bWords)) return {};
    return take(c.aWords);
}
// x to the power n, in the bits that a 64-bit result keeps.
std::uint64_t power(std::uint64_t x, std::uint64_t n) {
    std::uint64_t result = 1;
    for (; n; n >>= 1U, x *= x)
        if (n & 1U) result *= x;
    return result;
}
}  // namespace

std::optional<KnownValue> knownOperand(const sir::Design& d, const Operand& operand,
                                       const KnownValues& values) {
    if (operand.kind == Operand::Kind::Temp) {
        const auto found = values.find(operand.id);
        if (found == values.end()) return {};
        return found->second;
    }
    if (operand.kind != Operand::Kind::Const) return {};
    const auto& c = d.constant(operand.asConst());
    if (!sir::isIntegral(c.type) || !c.type.width) return {};
    if (c.type.width > 64) return KnownValue{0, &c, 0, c.type};
    const auto bits = part(c, 0, c.type.width);
    if (!bits) return {};
    return KnownValue{*bits, nullptr, 0, c.type};
}

std::optional<KnownValue> knownResult(const sir::Design& d, const sir::Instr& in,
                                      const KnownValues& values) {
    const auto type = in.type;
    if (in.result == sir::kNone || !sir::isIntegral(type) || !type.width || in.operands.empty() ||
        in.operands.size() > 2)
        return {};
    const auto made = [&](std::uint64_t bits) {
        return KnownValue{bits & mask(type.width), nullptr, 0, type};
    };
    const auto a = knownOperand(d, in.operands[0], values);
    if (!a) return {};
    if (in.operands.size() == 1) {
        if (a->words || type.width > 64) return {};
        switch (in.op) {
            case Op::To2:
            case Op::To4:
            case Op::Zext:
            case Op::Trunc: return made(a->bits);
            case Op::Sext: return made(static_cast<std::uint64_t>(extended(*a)));
            case Op::Neg: return made(std::uint64_t{0} - a->bits);
            case Op::Not: return made(~a->bits);
            default: return {};
        }
    }
    const auto b = knownOperand(d, in.operands[1], values);
    if (!b || b->words) return {};
    const bool negative = sir::isSigned(b->type) && extended(*b) < 0;
    if (in.op == Op::Partsel) {
        const auto from = std::uint64_t{a->type.width};
        if (negative || b->bits > from || type.width > from - b->bits) return {};
        const auto lsb = a->lsb + b->bits;
        if (!a->words) return made(a->bits >> b->bits);
        if (type.width > 64) return KnownValue{0, a->words, lsb, type};
        const auto bits = part(*a->words, lsb, type.width);
        if (!bits) return {};
        return made(*bits);
    }
    if (a->words || type.width > 64) return {};
    // The exponent and the distance of a shift have a type of their own.
    if (in.op == Op::Pow) {
        if (negative) return {};
        return made(power(a->bits, b->bits));
    }
    if (in.op == Op::Shl) return made(b->bits < 64 ? a->bits << b->bits : 0);
    if (in.op == Op::Shr) return made(b->bits < 64 ? a->bits >> b->bits : 0);
    if (a->type != b->type) return {};
    const bool less = sir::isSigned(a->type) ? extended(*a) < extended(*b) : a->bits < b->bits;
    const bool equal = a->bits == b->bits;
    switch (in.op) {
        case Op::Add: return made(a->bits + b->bits);
        case Op::Sub: return made(a->bits - b->bits);
        case Op::Mul: return made(a->bits * b->bits);
        case Op::And: return made(a->bits & b->bits);
        case Op::Or: return made(a->bits | b->bits);
        case Op::Xor: return made(a->bits ^ b->bits);
        case Op::Div:
        case Op::Mod:
            if (negative || (sir::isSigned(a->type) && extended(*a) < 0) || !b->bits) return {};
            return made(in.op == Op::Div ? a->bits / b->bits : a->bits % b->bits);
        case Op::Lt: return made(less);
        case Op::Le: return made(less || equal);
        case Op::Gt: return made(!less && !equal);
        case Op::Ge: return made(!less);
        case Op::Eq: return made(equal);
        case Op::Ne: return made(!equal);
        default: return {};
    }
}
}  // namespace kirimasim::codegen
