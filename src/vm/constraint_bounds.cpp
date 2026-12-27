// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "constraint_bounds.h"

#include <algorithm>
#include <array>
#include <bit>
#include <utility>

namespace kirimasim::vm::detail {
namespace {

using CO = sir::ConstraintOp;
using Kind = ConstraintNode::Kind;

std::uint64_t mask(std::uint32_t width) {
    return width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
}
std::uint64_t signBit(std::uint32_t width) { return std::uint64_t{1} << (width - 1); }

/// The number of values but one.
std::uint64_t length(const ValueSpan& s, std::uint32_t width) {
    return (s.hi - s.lo) & mask(width);
}
ValueSpan all(std::uint32_t width) { return {0, mask(width)}; }

/// The least and the greatest value in unsigned order of value ^ flip.
ValueSpan ends(const ValueSpan& s, std::uint32_t width, std::uint64_t flip) {
    const ValueSpan keys{s.lo ^ flip, s.hi ^ flip};
    return keys.lo <= keys.hi ? keys : all(width);
}

bool covers(const ValueSpan& outer, const ValueSpan& s, std::uint32_t width) {
    const auto from = (s.lo - outer.lo) & mask(width);
    const auto size = length(outer, width);
    return from <= size && length(s, width) <= size - from;
}

/// A span that has the values of both.
ValueSpan join(const ValueSpan& a, const ValueSpan& b, std::uint32_t width) {
    ValueSpan best = all(width);
    for (const auto& s : {a, b, ValueSpan{a.lo, b.hi}, ValueSpan{b.lo, a.hi}})
        if (covers(s, a, width) && covers(s, b, width) && length(s, width) < length(best, width))
            best = s;
    return best;
}

/// All ones up to the highest one of v.
std::uint64_t filled(std::uint64_t v) {
    return v == 0 ? 0 : mask(static_cast<std::uint32_t>(std::bit_width(v)));
}

/// The span of products, whose operands' ends are in unsigned order, or in
/// signed order as small numbers.
ValueSpan product(const ValueSpan& a, const ValueSpan& b, std::uint32_t width) {
    const auto x = ends(a, width, 0), y = ends(b, width, 0);
    if (x.hi == 0 || y.hi <= mask(width) / x.hi) return {x.lo * y.lo, x.hi * y.hi};
    const auto sign = signBit(width);
    const auto s = ends(a, width, sign), t = ends(b, width, sign);
    const auto number = [&](std::uint64_t key) { return static_cast<std::int64_t>(key - sign); };
    constexpr std::int64_t most = std::int64_t{1} << 31;
    const std::array factors{number(s.lo), number(s.hi), number(t.lo), number(t.hi)};
    if (std::ranges::any_of(factors, [](auto f) { return f < -most || f > most; }))
        return all(width);
    const auto [low, high] =
        std::ranges::minmax({factors[0] * factors[2], factors[0] * factors[3],
                             factors[1] * factors[2], factors[1] * factors[3]});
    // As many products as values or more: any of them.
    if (static_cast<std::uint64_t>(high) - static_cast<std::uint64_t>(low) >= mask(width))
        return all(width);
    return {static_cast<std::uint64_t>(low) & mask(width),
            static_cast<std::uint64_t>(high) & mask(width)};
}

}  // namespace

bool contains(const ValueSpan& s, std::uint64_t value, std::uint32_t width) {
    return ((value - s.lo) & mask(width)) <= length(s, width);
}

ConstraintReaders::ConstraintReaders(const ConstraintProblem& p) : of_(p.variables.size()) {
    std::vector<std::vector<std::uint32_t>> reads(p.nodes.size());
    for (std::uint32_t i = 0; i < p.nodes.size() && !tooMany(); ++i) {
        const auto& n = p.nodes[i];
        auto& read = reads[i];
        if (n.kind == Kind::Variable) read.push_back(n.variable);
        for (const auto operand : n.operands)
            read.insert(read.end(), reads[operand].begin(), reads[operand].end());
        std::ranges::sort(read);
        const auto [first, last] = std::ranges::unique(read);
        read.erase(first, last);
        for (const auto v : read)
            of_[v].push_back(i);
        work_ += read.size();
    }
}

ConstraintBounds::ConstraintBounds(const ConstraintProblem& p, const ConstraintReaders& readers)
    : p_(&p), readers_(&readers), nodes_(p.nodes.size()), lows_(p.nodes.size()),
      required_(p.nodes.size(), false) {
    for (const auto& v : p.variables) {
        const auto top = v.limit != 0 ? v.limit - 1 : mask(v.width);
        const auto flip = v.isSigned && v.limit == 0 ? signBit(v.width) : 0;
        keys_.push_back({0, top, flip});
        variables_.push_back({flip, top ^ flip});
    }
    for (std::uint32_t i = 0; i < p.nodes.size() && !readers.tooMany(); ++i)
        count(i);
    for (const auto& item : p.items)
        if (!item.soft) required_[item.node] = true;
}

ConstraintBounds::Truth ConstraintBounds::truth(std::uint32_t node) const {
    const auto& s = nodes_[node];
    if (s.lo != s.hi) return Truth::Open;
    return (s.lo & 1) != 0 ? Truth::Yes : Truth::No;
}

// The subject from operand `from` to the next one, in the subject's order.
ConstraintBounds::Truth ConstraintBounds::within(const ConstraintNode& n, std::size_t from) const {
    const auto& subject = p_->nodes[n.operands[0]];
    const auto flip = subject.isSigned ? signBit(subject.width) : 0;
    const auto x = ends(nodes_[n.operands[0]], subject.width, flip);
    const auto low = ends(nodes_[n.operands[from]], subject.width, flip);
    const auto high = ends(nodes_[n.operands[from + 1]], subject.width, flip);
    if (x.hi < low.lo || x.lo > high.hi) return Truth::No;
    return x.lo >= low.hi && x.hi <= high.lo ? Truth::Yes : Truth::Open;
}

ConstraintBounds::Truth ConstraintBounds::heldBy(const ConstraintNode& n, std::size_t place) const {
    if (!isDefault(n, place)) return within(n, 1 + 3 * place);
    auto result = Truth::Yes;
    for (std::size_t at = 0; 3 * at + 3 < n.operands.size(); ++at) {
        if (at == place) continue;
        const auto other = within(n, 1 + 3 * at);
        if (other == Truth::Yes) return Truth::No;
        if (other == Truth::Open) result = Truth::Open;
    }
    return result;
}

ValueSpan ConstraintBounds::operation(const ConstraintNode& n, std::uint32_t at) const {
    const auto m = mask(n.width);
    const auto span = [&](std::size_t k) -> const ValueSpan& { return nodes_[n.operands[k]]; };
    const auto width = [&](std::size_t k) { return p_->nodes[n.operands[k]].width; };
    const auto from = [&](Truth t) {
        return t == Truth::Open ? ValueSpan{0, 1} : ValueSpan{t == Truth::Yes, t == Truth::Yes};
    };
    if (std::ranges::all_of(n.operands, [&](auto k) { return nodes_[k].lo == nodes_[k].hi; })) {
        const auto value = evaluateNode(*p_, at, lows_);
        return {value, value};
    }
    switch (n.op) {
        case CO::Add:
        case CO::Sub: {
            const auto a = span(0), b = span(1);
            const auto size = length(a, n.width);
            if (length(b, n.width) > m - size) return all(n.width);
            if (n.op == CO::Add) return {(a.lo + b.lo) & m, (a.hi + b.hi) & m};
            return {(a.lo - b.hi) & m, (a.hi - b.lo) & m};
        }
        case CO::Mul: return product(span(0), span(1), n.width);
        case CO::Div:
        case CO::Mod: {
            const auto a = ends(span(0), n.width, 0), b = ends(span(1), n.width, 0);
            if (b.lo == 0 || (n.isSigned && std::max(a.hi, b.hi) >= signBit(n.width)))
                return all(n.width);
            if (n.op == CO::Div) return {a.lo / b.hi, a.hi / b.lo};
            if (a.hi < b.lo) return a;
            if (b.lo == b.hi && a.lo / b.lo == a.hi / b.lo) return {a.lo % b.lo, a.hi % b.lo};
            return {0, std::min(a.hi, b.hi - 1)};
        }
        case CO::And:
            return {0, std::min(ends(span(0), n.width, 0).hi, ends(span(1), n.width, 0).hi)};
        case CO::Or:
        case CO::Xor: {
            const auto a = ends(span(0), n.width, 0), b = ends(span(1), n.width, 0);
            return {n.op == CO::Or ? std::max(a.lo, b.lo) : 0, filled(a.hi | b.hi)};
        }
        case CO::Not: return {~span(0).hi & m, ~span(0).lo & m};
        case CO::Shl: {
            const auto a = ends(span(0), n.width, 0), b = ends(span(1), width(1), 0);
            if (b.hi >= n.width || a.hi > m >> b.hi) return all(n.width);
            return {a.lo << b.lo, a.hi << b.hi};
        }
        case CO::Shr:
        case CO::AShr: {
            const auto a = ends(span(0), n.width, 0), b = ends(span(1), width(1), 0);
            if (n.op == CO::AShr && a.hi >= signBit(n.width)) return all(n.width);
            const auto shifted = [&](std::uint64_t v, std::uint64_t by) {
                return by >= n.width ? 0 : v >> by;
            };
            return {shifted(a.lo, b.hi), shifted(a.hi, b.lo)};
        }
        case CO::Eq:
        case CO::Ne: {
            const auto w = width(0);
            const bool apart =
                !contains(span(0), span(1).lo, w) && !contains(span(1), span(0).lo, w);
            if (!apart) return {0, 1};
            return from(n.op == CO::Ne ? Truth::Yes : Truth::No);
        }
        case CO::Lt:
        case CO::Le:
        case CO::Gt:
        case CO::Ge: {
            const auto& of = p_->nodes[n.operands[0]];
            const bool isSigned = of.isSigned && p_->nodes[n.operands[1]].isSigned;
            const auto flip = isSigned ? signBit(of.width) : 0;
            auto a = ends(span(0), of.width, flip), b = ends(span(1), of.width, flip);
            // a > b is b < a, and a >= b is not a < b.
            if (n.op == CO::Gt || n.op == CO::Le) std::swap(a, b);
            const bool negated = n.op == CO::Ge || n.op == CO::Le;
            if (a.hi < b.lo) return from(negated ? Truth::No : Truth::Yes);
            if (a.lo >= b.hi) return from(negated ? Truth::Yes : Truth::No);
            return {0, 1};
        }
        case CO::BoolAnd:
        case CO::BoolOr:
        case CO::Implies: {
            const auto a = truth(n.operands[0]), b = truth(n.operands[1]);
            // For each operand one value decides the result.
            const auto first = n.op == CO::BoolOr ? Truth::Yes : Truth::No;
            const auto second = n.op == CO::BoolAnd ? Truth::No : Truth::Yes;
            if (a == first || b == second)
                return from(n.op == CO::BoolAnd ? Truth::No : Truth::Yes);
            return {0, 1};
        }
        case CO::BoolNot: return {0, 1};
        case CO::Conditional: {
            const auto condition = truth(n.operands[0]);
            if (condition != Truth::Open) return span(condition == Truth::Yes ? 1 : 2);
            return join(span(1), span(2), n.width);
        }
        case CO::Extract: {
            if (n.index == 0) {
                if (length(span(0), width(0)) >= m) return all(n.width);
                return {span(0).lo & m, span(0).hi & m};
            }
            const auto a = ends(span(0), width(0), 0);
            const auto low = a.lo >> n.index, high = a.hi >> n.index;
            return high - low >= m ? all(n.width) : ValueSpan{low & m, high & m};
        }
        case CO::Concat: {
            ValueSpan r;
            for (std::size_t k = 0; k < n.operands.size(); ++k) {
                const auto w = width(k);
                const auto part = ends(span(k), w, 0);
                r = {(w >= 64 ? 0 : r.lo << w) | part.lo, (w >= 64 ? 0 : r.hi << w) | part.hi};
            }
            return r;
        }
        case CO::CheckedState: return span(0);
        case CO::Select: {
            // Those from the element of the lowest subject to that of the highest.
            constexpr std::size_t most = 4096;
            if (n.operands.size() == 1) return {0, 0};
            const auto s = ends(span(0), width(0), 0);
            const auto last = selectedElement(n, lows_, s.hi);
            auto at = selectedElement(n, lows_, s.lo);
            if (last - at >= most) return all(n.width);
            auto r = span(2 + 2 * at);
            while (++at <= last)
                r = join(r, span(2 + 2 * at), n.width);
            return r;
        }
        case CO::ZeroExtend: return ends(span(0), width(0), 0);
        case CO::SignExtend: {
            const auto sign = signBit(width(0));
            const auto a = ends(span(0), width(0), sign);
            return {(a.lo - sign) & m, (a.hi - sign) & m};
        }
        case CO::Inside:
        case CO::Dist: {
            const std::size_t step = n.op == CO::Inside ? 2 : 3;
            auto result = Truth::No;
            for (std::size_t k = 1, place = 0; k + step - 1 < n.operands.size();
                 k += step, ++place) {
                auto one = step == 2 ? within(n, k) : heldBy(n, place);
                if (step == 3) {
                    const auto& weight = span(k + 2);
                    if (weight == ValueSpan{}) one = Truth::No;
                    if (one == Truth::Yes && weight.lo != weight.hi) one = Truth::Open;
                }
                if (one == Truth::Yes) return from(one);
                if (one == Truth::Open) result = one;
            }
            return from(result);
        }
    }
    return all(n.width);
}

void ConstraintBounds::count(std::uint32_t node) {
    const auto& n = p_->nodes[node];
    const auto m = mask(n.width);
    auto& s = nodes_[node];
    switch (n.kind) {
        case Kind::Constant: s = {n.value & m, n.value & m}; break;
        case Kind::Variable: s = variables_[n.variable]; break;
        case Kind::Operation: s = operation(n, node); break;
        case Kind::Call: s = all(n.width); break;
    }
    lows_[node] = s.lo;
}

void ConstraintBounds::set(std::uint32_t variable, const ValueSpan& span) {
    variables_[variable] = span;
    for (const auto node : readers_->of(variable))
        count(node);
}

bool ConstraintBounds::possible(std::uint32_t row) const {
    return readers_->tooMany() || truth(row) != Truth::No;
}
bool ConstraintBounds::possible(const HeldItem& held) const {
    return readers_->tooMany() || heldBy(p_->nodes[held.node], held.place) != Truth::No;
}
/// Whether each of these rows that has to hold still may, and each dist item.
bool ConstraintBounds::open(std::span<const std::uint32_t> rows) const {
    return std::ranges::none_of(
               rows, [&](auto row) { return required_[row] && truth(row) == Truth::No; }) &&
           std::ranges::all_of(held_, [&](const auto& held) { return possible(held); });
}

bool ConstraintBounds::possible(std::uint32_t variable, const ValueSpan& span) {
    if (readers_->tooMany()) return true;
    const auto before = variables_[variable];
    set(variable, span);
    const bool result = open(readers_->of(variable));
    set(variable, before);
    return result;
}

void ConstraintBounds::restrict(std::uint32_t variable, const ValueSpan& span) {
    auto& keys = keys_[variable];
    const auto width = p_->variables[variable].width;
    const auto wanted = ends(span, width, keys.flip);
    keys.lo = std::max(keys.lo, wanted.lo);
    keys.hi = std::min(keys.hi, wanted.hi);
    set(variable, {keys.lo ^ keys.flip, keys.hi ^ keys.flip});
}

bool ConstraintBounds::shrink(std::uint32_t v) {
    if (readers_->tooMany()) return true;
    auto& keys = keys_[v];
    const auto before = keys;
    const auto none = [&](std::uint64_t lo, std::uint64_t hi) {
        return !possible(v, {lo ^ keys.flip, hi ^ keys.flip});
    };
    // The longest run without a solution, from the highest bit of its length
    // down. When the value at the end may do, there is none.
    if (keys.lo < keys.hi && none(keys.lo, keys.lo))
        for (auto step = std::bit_floor(keys.hi - keys.lo); step != 0; step >>= 1)
            if (step <= keys.hi - keys.lo && none(keys.lo, keys.lo + (step - 1))) keys.lo += step;
    if (keys.lo < keys.hi && none(keys.hi, keys.hi))
        for (auto step = std::bit_floor(keys.hi - keys.lo); step != 0; step >>= 1)
            if (step <= keys.hi - keys.lo && none(keys.hi - (step - 1), keys.hi)) keys.hi -= step;
    if (keys.lo == before.lo && keys.hi == before.hi) return true;
    set(v, {keys.lo ^ keys.flip, keys.hi ^ keys.flip});
    return open(readers_->of(v));
}

bool ConstraintBounds::shrink() {
    if (readers_->tooMany()) return true;
    if (std::ranges::any_of(keys_, [](const Keys& k) { return k.lo > k.hi; })) return false;
    for (std::uint32_t row = 0; row < nodes_.size(); ++row)
        if (!open({&row, 1})) return false;
    // Each pass can only take more away; most problems need one or two.
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (std::uint32_t v = 0; v < keys_.size(); ++v) {
            const auto before = keys_[v];
            if (!shrink(v)) return false;
            changed = changed || keys_[v].lo != before.lo || keys_[v].hi != before.hi;
        }
        if (!changed) break;
    }
    return true;
}

}  // namespace kirimasim::vm::detail
