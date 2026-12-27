// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Small constraint problems at random, whose combinations a test can all try.
#pragma once

#include "constraint_problem.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace kirimasim::vm::detail {

class RandomProblem {
public:
    /// Up to three variables of up to `bits` bits, rows of every operator, and
    /// some of the rows of one bit as items.
    RandomProblem(std::uint64_t seed, std::uint32_t bits) : rng_(seed) {
        const auto variables = 1 + below(3);
        for (std::uint64_t v = 0; v < variables; ++v) {
            const auto width = static_cast<std::uint32_t>(1 + below(bits));
            const bool isSigned = below(2) != 0;
            p.variables.push_back({width, isSigned});
            if (!isSigned && below(4) == 0)
                p.variables.back().limit = 1 + below(std::uint64_t{1} << width);
            ConstraintNode n;
            n.kind = ConstraintNode::Kind::Variable;
            n.width = width;
            n.isSigned = isSigned;
            n.variable = static_cast<std::uint32_t>(v);
            add(n);
        }
        for (int k = 0; k < 6; ++k)
            operation();
        const auto items = 1 + below(3);
        for (std::uint64_t k = 0; k < items; ++k)
            p.items.push_back({condition(), below(4) == 0, below(3)});
        if (variables > 1 && below(3) == 0) p.orders.emplace_back(variables - 1, 0);
    }
    ConstraintProblem p;

    std::uint64_t below(std::uint64_t n) { return uniformIndex(rng_, n); }

    /// One more item, on the remainder of a product of all variables: ranges
    /// say little about it.
    void tie() {
        constexpr std::uint32_t kWidth = 20;
        std::uint32_t product = sir::kNone;
        for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
            const auto wide = make(CO::ZeroExtend, kWidth, false, {v});
            const auto more = make(CO::Add, kWidth, false, {wide, number(kWidth, 3 + v)});
            product = v == 0 ? more : make(CO::Mul, kWidth, false, {product, more});
        }
        const auto rest = make(CO::Mod, kWidth, false, {product, number(kWidth, 29)});
        p.items.push_back({make(CO::Eq, 1, false, {rest, number(kWidth, below(29))})});
    }

    /// Every combination of the variables' values.
    template <class Each> void combinations(Each&& each) const {
        std::vector<std::uint64_t> values(p.variables.size(), 0);
        for (;;) {
            each(values);
            std::size_t v = 0;
            for (; v < values.size(); ++v) {
                const auto& of = p.variables[v];
                if (++values[v] < (of.limit != 0 ? of.limit : std::uint64_t{1} << of.width)) break;
                values[v] = 0;
            }
            if (v == values.size()) return;
        }
    }

private:
    using CO = sir::ConstraintOp;
    std::uint32_t add(ConstraintNode n) {
        p.nodes.push_back(std::move(n));
        return static_cast<std::uint32_t>(p.nodes.size() - 1);
    }
    std::uint32_t make(CO op, std::uint32_t width, bool isSigned,
                       std::vector<std::uint32_t> operands, std::uint32_t index = 0) {
        ConstraintNode n;
        n.kind = ConstraintNode::Kind::Operation;
        n.op = op;
        n.width = width;
        n.isSigned = isSigned;
        n.index = index;
        n.operands = std::move(operands);
        return add(std::move(n));
    }
    std::uint32_t number(std::uint32_t width, std::uint64_t value, bool isSigned = false) {
        ConstraintNode n;
        n.width = width;
        n.isSigned = isSigned;
        n.value = value;
        return add(n);
    }
    std::uint32_t constant(std::uint32_t width, bool isSigned) {
        return number(width, below(std::uint64_t{1} << width), isSigned);
    }
    std::uint32_t any() { return static_cast<std::uint32_t>(below(p.nodes.size())); }
    /// A row of this width and sign: a constant, or any row converted.
    std::uint32_t operand(std::uint32_t width, bool isSigned) {
        if (below(3) == 0) return constant(width, isSigned);
        const auto from = any();
        const auto has = p.nodes[from].width;
        if (has > width) {
            const auto index = static_cast<std::uint32_t>(below(has - width + 1));
            return make(CO::Extract, width, isSigned, {from}, below(2) != 0 ? index : 0);
        }
        return make(p.nodes[from].isSigned ? CO::SignExtend : CO::ZeroExtend, width, isSigned,
                    {from});
    }
    std::uint32_t condition() {
        const auto width = static_cast<std::uint32_t>(1 + below(5));
        const bool isSigned = below(2) != 0;
        const auto two = [&](CO op) {
            const auto a = operand(width, isSigned), b = operand(width, below(4) != 0 && isSigned);
            return make(op, 1, false, {a, b});
        };
        switch (below(10)) {
            case 0: return two(CO::Eq);
            case 1: return two(CO::Ne);
            case 2: return two(CO::Lt);
            case 3: return two(CO::Le);
            case 4: return two(CO::Gt);
            case 5: return two(CO::Ge);
            case 6: {
                std::vector<std::uint32_t> list{operand(width, isSigned)};
                for (std::uint64_t k = 0; k < 2 * (1 + below(2)); ++k)
                    list.push_back(operand(width, isSigned));
                if (list.size() % 2 == 0) list.push_back(operand(width, isSigned));
                return make(CO::Inside, 1, false, std::move(list));
            }
            case 7: {
                std::vector<std::uint32_t> list{operand(width, isSigned)};
                std::vector<std::uint32_t> spread;
                const auto count = 1 + below(3);
                for (std::uint64_t k = 0; k < count; ++k) {
                    const auto low = constant(width, isSigned);
                    list.insert(list.end(),
                                {low, below(2) != 0 ? low : constant(width, isSigned),
                                 below(4) == 0 ? operand(2, false) : constant(2, false)});
                    spread.push_back(static_cast<std::uint32_t>(below(k + 1 == count ? 3 : 2)));
                }
                const auto dist = make(CO::Dist, 1, false, std::move(list));
                p.nodes[dist].spread = std::move(spread);
                return dist;
            }
            case 8: {
                const auto a = condition(), b = condition();
                constexpr CO kOps[]{CO::BoolAnd, CO::BoolOr, CO::Implies};
                return make(kOps[below(3)], 1, false, {a, b});
            }
            default: return make(CO::BoolNot, 1, false, {condition()});
        }
    }
    /// The element that a row selects, of a list with any keys (selectedElement).
    void selection(std::uint32_t width, bool isSigned) {
        const auto keys = static_cast<std::uint32_t>(1 + below(4));
        std::vector<std::uint32_t> list{operand(keys, below(2) != 0)};
        std::uint64_t last = 0;
        bool follow = true;
        for (std::uint64_t key = 0; key < std::uint64_t{1} << keys; ++key) {
            if (below(4) == 0) continue;
            follow = follow && (list.size() == 1 || key == last + 1);
            last = key;
            const auto value = operand(width, isSigned);
            list.insert(list.end(), {number(keys, key), value});
        }
        const auto run = follow && list.size() > 1 && below(4) != 0 ? 1U : 0U;
        make(CO::Select, width, isSigned, std::move(list), run);
    }
    void operation() {
        const auto width = static_cast<std::uint32_t>(1 + below(6));
        const bool isSigned = below(2) != 0;
        constexpr CO kOps[]{CO::Add, CO::Sub, CO::Mul, CO::Div, CO::Mod, CO::And,
                            CO::Or,  CO::Xor, CO::Shl, CO::Shr, CO::AShr};
        const auto pick = below(std::size(kOps) + 4);
        if (pick < std::size(kOps)) {
            const auto a = operand(width, isSigned), b = operand(width, isSigned);
            make(kOps[pick], width, isSigned, {a, b});
        } else if (pick == std::size(kOps)) {
            const auto a = operand(width, isSigned);
            make(CO::Not, width, isSigned, {a});
        } else if (pick == std::size(kOps) + 1) {
            const auto c = condition(), a = operand(width, isSigned), b = operand(width, isSigned);
            make(CO::Conditional, width, isSigned, {c, a, b});
        } else if (pick == std::size(kOps) + 2) {
            selection(width, isSigned);
        } else {
            const auto a = operand(width, false), b = operand(2, false);
            make(CO::Concat, width + 2, false, {a, b});
        }
    }

    kernel::Rng rng_;
};

}  // namespace kirimasim::vm::detail
