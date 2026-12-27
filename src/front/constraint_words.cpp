// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Constraint expressions on values of more than 64 bits, as operations on their
// words (RANDOMIZE_SPEC.md, "Random values of more than 64 bits").

#include "constraint_words.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <iterator>
#include <stdexcept>

#include "kirimasim/sir/constraints.h"

namespace kirimasim::front {

namespace {
constexpr std::uint32_t kWord = 64;

std::uint32_t wordCount(sir::Type type) { return (type.width + kWord - 1) / kWord; }

CO strict(CO op) { return op == CO::Lt || op == CO::Le ? CO::Lt : CO::Gt; }
}  // namespace

const ConstraintRows::Words* ConstraintRows::wide(Row r) const {
    return r != sir::kNone && r.index() >= kWide ? &wide_[r.index() - kWide] : nullptr;
}

sir::Type ConstraintRows::type(Row r) const {
    const auto* const list = wide(r);
    return list != nullptr ? list->type : design_.constraintExprs[r.index()].type;
}

std::vector<Row> ConstraintRows::words(Row r) const {
    const auto* const list = wide(r);
    return list != nullptr ? list->rows : std::vector<Row>{r};
}

Row ConstraintRows::addWhole(sir::ConstraintExpr row) {
    const Row id{static_cast<std::uint32_t>(design_.constraintExprs.size())};
    design_.constraintExprs.push_back(std::move(row));
    return id;
}

Row ConstraintRows::add(sir::ConstraintExpr row) {
    const auto type = row.type;
    if (!sir::isIntegral(type) || type.width <= kWord) return addWhole(std::move(row));
    std::vector<Row> rows;
    const auto operand = row.kind == RowKind::Reduce ? words(row.operands[0]) : std::vector<Row>{};
    for (std::uint32_t k = 0; k < wordCount(type); ++k) {
        auto one = row;
        one.type = sir::wordType(type, k);
        if (operand.empty())
            one.word = k;
        else
            one.operands[0] = operand[k];
        rows.push_back(addWhole(std::move(one)));
    }
    return joined(type, std::move(rows));
}

Row ConstraintRows::simple(CO op, sir::Type type, std::vector<Row> operands, std::uint32_t index) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Operation;
    row.type = type;
    row.op = op;
    row.operands = std::move(operands);
    row.index = index;
    return addWhole(std::move(row));
}

Row ConstraintRows::constant(std::uint32_t width, std::uint64_t value) {
    sir::Constant c;
    c.type = sir::u2(width);
    c.aWords = {value};
    sir::ConstraintExpr row;
    row.kind = RowKind::Constant;
    row.type = c.type;
    row.constant = sir::ConstId{static_cast<std::uint32_t>(design_.constants.size())};
    design_.constants.push_back(std::move(c));
    return addWhole(std::move(row));
}

/// The value of a row that is a constant, also one that has been converted.
std::optional<std::uint64_t> ConstraintRows::known(Row r) const {
    const auto& row = design_.constraintExprs[r.index()];
    if (row.kind == RowKind::Constant)
        return design_.constants[row.constant.index()].aWords[row.word];
    if (row.kind != RowKind::Operation) return {};
    if (row.op != CO::ZeroExtend && (row.op != CO::Extract || row.index != 0)) return {};
    auto value = known(row.operands[0]);
    if (value && row.type.width < kWord) *value &= (std::uint64_t{1} << row.type.width) - 1;
    return value;
}

/// The same bits as a value of another type.
Row ConstraintRows::retyped(Row r, sir::Type type) {
    const auto from = design_.constraintExprs[r.index()].type;
    if (from.width != type.width) throw std::logic_error("a retyped row of another width");
    return sir::isSigned(from) == sir::isSigned(type) ? r : simple(CO::Extract, type, {r});
}

/// The value of the given words, the lowest first.
Row ConstraintRows::joined(sir::Type type, std::vector<Row> rows) {
    for (std::uint32_t k = 0; k < rows.size(); ++k)
        rows[k] = retyped(rows[k], sir::wordType(type, k));
    if (rows.size() == 1) return rows.front();
    wide_.push_back({type, std::move(rows)});
    return Row{kWide + static_cast<std::uint32_t>(wide_.size() - 1)};
}

/// At most 64 bits of the parts of a value, whose lowest part is the first.
Row ConstraintRows::bits(std::span<const Row> parts, std::uint64_t lsb, std::uint32_t width) {
    std::vector<Row> found;  // The lowest first.
    std::uint64_t at = 0;    // The lowest bit of the part.
    for (const auto part : parts) {
        const std::uint64_t end = at + type(part).width;
        const auto from = std::max(at, lsb), to = std::min(end, lsb + width);
        if (from < to) {
            const auto n = static_cast<std::uint32_t>(to - from);
            found.push_back(n == end - at ? part
                                          : simple(CO::Extract, sir::u2(n), {part},
                                                   static_cast<std::uint32_t>(from - at)));
        }
        at = end;
    }
    if (found.size() == 1) return found.front();
    std::ranges::reverse(found);
    return simple(CO::Concat, sir::u2(width), std::move(found));
}

/// The bits from `lsb` of the parts as a value.
Row ConstraintRows::valueOf(sir::Type type, std::span<const Row> parts, std::uint64_t lsb) {
    std::vector<Row> rows;
    rows.reserve(wordCount(type));
    for (std::uint32_t k = 0; k < wordCount(type); ++k)
        rows.push_back(bits(parts, lsb + std::uint64_t{kWord} * k, sir::wordType(type, k).width));
    return joined(type, std::move(rows));
}

/// More parts of `width` bits in all, each like `sign`, a row of one bit, or 0.
void ConstraintRows::fill(std::vector<Row>& parts, std::uint64_t width, std::optional<Row> sign) {
    while (width != 0) {
        const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(width, kWord));
        parts.push_back(!sign    ? constant(n, 0)
                        : n == 1 ? *sign
                                 : simple(CO::SignExtend, sir::u2(n), {*sign}));
        width -= n;
    }
}

/// left + right or left - right, which is left + ~right + 1, with a carry from
/// each word to the next.
Row ConstraintRows::sum(sir::Type type, Row left, Row right, bool subtract) {
    const auto a = words(left), b = words(right);
    std::vector<Row> rows;
    Row carry = constant(1, subtract ? 1 : 0);
    for (std::size_t k = 0; k < a.size(); ++k) {
        const auto t = sir::u2(this->type(a[k]).width);
        const auto x = retyped(a[k], t);
        const auto y = subtract ? simple(CO::Not, t, {b[k]}) : retyped(b[k], t);
        const auto half = simple(CO::Add, t, {x, y});
        const auto in = t.width == 1 ? carry : simple(CO::ZeroExtend, t, {carry});
        rows.push_back(simple(CO::Add, t, {half, in}));
        // A sum that is less than what was added to has gone past the end.
        carry = simple(CO::Or, sir::u2(1),
                       {simple(CO::Lt, sir::u2(1), {half, x}),
                        simple(CO::Lt, sir::u2(1), {rows.back(), half})});
    }
    return joined(type, std::move(rows));
}

/// The highest words that differ decide. The words are one operand of the
/// source: && and || would let one of them hide an invalid value of the state in
/// another one (18.5.12), so the results are joined by the bitwise operators.
Row ConstraintRows::compared(CO op, Row left, Row right) {
    const auto bit = sir::u2(1);
    const auto a = words(left), b = words(right);
    auto result = simple(op, bit, {a[0], b[0]});
    for (std::size_t k = 1; k < a.size(); ++k) {
        if (op == CO::Eq || op == CO::Ne) {
            result = simple(op == CO::Eq ? CO::And : CO::Or, bit,
                            {simple(op, bit, {a[k], b[k]}), result});
        } else {
            const auto same = simple(CO::Eq, bit, {a[k], b[k]});
            result = simple(
                CO::Or, bit,
                {simple(strict(op), bit, {a[k], b[k]}), simple(CO::And, bit, {same, result})});
        }
    }
    return result;
}

Row ConstraintRows::shiftedBy(CO op, sir::Type type, Row value, std::uint64_t amount) {
    auto parts = words(value);
    amount = std::min<std::uint64_t>(amount, type.width);
    if (op == CO::Shl) {
        std::vector<Row> moved;
        fill(moved, amount, {});
        moved.insert(moved.end(), parts.begin(), parts.end());
        return valueOf(type, moved);
    }
    std::optional<Row> sign;
    if (op == CO::AShr) sign = bits(parts, type.width - 1, 1);
    fill(parts, amount, sign);
    return valueOf(type, parts, amount);
}

/// A shift by any amount: by each power of two that is in it.
Row ConstraintRows::shifted(CO op, sir::Type type, Row value, Row amount) {
    const auto by = words(amount);
    if (std::ranges::all_of(by, [&](Row r) { return known(r).has_value(); })) {
        const bool beyond = std::ranges::any_of(by.begin() + 1, by.end(),
                                                [&](Row r) { return known(r).value_or(0) != 0; });
        return shiftedBy(op, type, value, beyond ? type.width : known(by[0]).value_or(0));
    }
    const auto bit = sir::u2(1);
    auto result = value;
    const auto stages = static_cast<std::uint32_t>(std::bit_width(type.width - 1));
    for (std::uint32_t k = 0; k < stages; ++k)
        result = operation(CO::Conditional, type,
                           {simple(CO::Extract, bit, {by[0]}, k),
                            shiftedBy(op, type, result, std::uint64_t{1} << k), result});
    auto beyond = simple(CO::Ge, bit, {by[0], constant(this->type(by[0]).width, type.width)});
    for (std::size_t k = 1; k < by.size(); ++k)
        beyond =
            simple(CO::Or, bit,
                   {beyond, simple(CO::Ne, bit, {by[k], constant(this->type(by[k]).width, 0)})});
    result =
        operation(CO::Conditional, type, {beyond, shiftedBy(op, type, value, type.width), result});
    // The amount is no condition of the source. It is read outside one first, so
    // that an invalid value of the state is the error that it is in a narrow shift.
    auto valid = simple(CO::Ge, bit, {by[0], constant(this->type(by[0]).width, 0)});
    for (std::size_t k = 1; k < by.size(); ++k)
        valid = simple(CO::And, bit,
                       {valid, simple(CO::Ge, bit, {by[k], constant(this->type(by[k]).width, 0)})});
    return operation(CO::CheckedState, type, {result, valid});
}

Row ConstraintRows::operation(CO op, sir::Type type, std::vector<Row> operands,
                              std::uint32_t index) {
    if (type.width <= kWord &&
        std::ranges::none_of(operands, [&](Row r) { return wide(r) != nullptr; }))
        return simple(op, type, std::move(operands), index);
    // The same operation on each word, with the operands that all share.
    const auto each = [&](std::size_t shared) {
        std::vector<std::vector<Row>> of;
        of.reserve(operands.size());
        for (const auto operand : operands)
            of.push_back(words(operand));
        std::vector<Row> rows;
        rows.reserve(wordCount(type));
        for (std::uint32_t k = 0; k < wordCount(type); ++k) {
            std::vector<Row> own;
            own.reserve(of.size());
            for (std::size_t i = 0; i < of.size(); ++i)
                own.push_back(of[i][i == shared ? 0 : k]);
            const auto result = this->type(own[shared == 0 ? 1 : 0]);
            rows.push_back(simple(op, result, std::move(own)));
        }
        return joined(type, std::move(rows));
    };
    constexpr std::size_t none = ~std::size_t{0};
    switch (op) {
        case CO::And:
        case CO::Or:
        case CO::Xor:
        case CO::Not: return each(none);
        case CO::Conditional: return each(0);
        case CO::CheckedState: return each(1);
        case CO::Add:
        case CO::Sub: return sum(type, operands[0], operands[1], op == CO::Sub);
        case CO::Eq:
        case CO::Ne:
        case CO::Lt:
        case CO::Le:
        case CO::Gt:
        case CO::Ge: return compared(op, operands[0], operands[1]);
        case CO::Shl:
        case CO::Shr:
        case CO::AShr: return shifted(op, type, operands[0], operands[1]);
        case CO::Extract: return valueOf(type, words(operands[0]), index);
        case CO::Concat: {
            std::vector<Row> parts;
            for (auto it = operands.rbegin(); it != operands.rend(); ++it)
                std::ranges::copy(words(*it), std::back_inserter(parts));
            return valueOf(type, parts);
        }
        case CO::ZeroExtend:
        case CO::SignExtend: {
            const auto width = this->type(operands[0]).width;
            auto parts = words(operands[0]);
            std::optional<Row> sign;
            if (op == CO::SignExtend) sign = bits(parts, width - 1, 1);
            fill(parts, type.width - width, sign);
            return valueOf(type, parts);
        }
        case CO::Inside: {
            std::optional<Row> result;
            for (std::size_t k = 1; k + 1 < operands.size(); k += 2) {
                const auto low = operands[k], high = operands[k + 1];
                const auto in = low == high ? compared(CO::Eq, operands[0], low)
                                            : simple(CO::And, type,
                                                     {compared(CO::Ge, operands[0], low),
                                                      compared(CO::Le, operands[0], high)});
                result = result ? simple(CO::Or, type, {*result, in}) : in;
            }
            return result.value_or(operands.front());
        }
        default: break;  // The others have operands and results of 64 bits at most.
    }
    throw std::logic_error("an operator of constraints over wide operands");
}

}  // namespace kirimasim::front
