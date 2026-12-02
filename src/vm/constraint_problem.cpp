// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The evaluation of bound constraint rows and the exact choice of values
// (UNSPECIFIED_BEHAVIOR.md K7). The rows are two-state bit-vectors at
// their widths (18.3); division and remainder by zero follow SMT-LIB's
// bit-vectors, as the solver does (UNSPECIFIED_BEHAVIOR.md K8), so this
// evaluation and the solver agree.

#include "constraint_problem.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kirimasim::vm::detail {
namespace {

using CO = sir::ConstraintOp;
using Kind = ConstraintNode::Kind;

std::uint64_t mask(std::uint32_t width) {
    return width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
}

std::int64_t signedValue(std::uint64_t v, std::uint32_t width) {
    if (width >= 64) return static_cast<std::int64_t>(v);
    const std::uint64_t sign = std::uint64_t{1} << (width - 1);
    return static_cast<std::int64_t>((v ^ sign) - sign);
}

bool less(std::uint64_t a, std::uint64_t b, std::uint32_t width, bool isSigned) {
    return isSigned ? signedValue(a, width) < signedValue(b, width) : a < b;
}

// SMT-LIB's bvudiv, bvurem, bvsdiv and bvsrem at a width.
std::uint64_t divide(std::uint64_t a, std::uint64_t b, std::uint32_t width, bool isSigned,
                     bool remainder) {
    const auto m = mask(width);
    if (!isSigned) {
        if (b == 0) return remainder ? a : m;
        return remainder ? a % b : a / b;
    }
    const std::uint64_t sign = std::uint64_t{1} << (width - 1);
    const bool negA = (a & sign) != 0;
    const bool negB = (b & sign) != 0;
    const std::uint64_t absA = negA ? (~a + 1) & m : a;
    const std::uint64_t absB = negB ? (~b + 1) & m : b;
    const std::uint64_t q = divide(absA, absB, width, false, remainder);
    // The quotient is negative when the signs differ; the remainder has
    // the dividend's sign.
    const bool negate = remainder ? negA : negA != negB;
    return (negate ? ~q + 1 : q) & m;
}

}  // namespace

void evaluate(const ConstraintProblem& p, std::span<const std::uint64_t> values,
              std::vector<std::uint64_t>& out) {
    out.resize(p.nodes.size());
    for (std::size_t i = 0; i < p.nodes.size(); ++i) {
        const auto& n = p.nodes[i];
        const auto m = mask(n.width);
        if (n.kind == Kind::Constant) {
            out[i] = n.value & m;
            continue;
        }
        if (n.kind == Kind::Variable) {
            out[i] = values[n.variable] & m;
            continue;
        }
        const auto operand = [&](std::size_t k) { return out[n.operands[k]]; };
        const auto operandNode = [&](std::size_t k) -> const ConstraintNode& {
            return p.nodes[n.operands[k]];
        };
        const auto in = [&](std::uint64_t x, std::uint64_t lo, std::uint64_t hi,
                            const ConstraintNode& subject) {
            return !less(x, lo, subject.width, subject.isSigned) &&
                   !less(hi, x, subject.width, subject.isSigned);
        };
        std::uint64_t r = 0;
        switch (n.op) {
            case CO::Add: r = operand(0) + operand(1); break;
            case CO::Sub: r = operand(0) - operand(1); break;
            case CO::Mul: r = operand(0) * operand(1); break;
            case CO::Div: r = divide(operand(0), operand(1), n.width, n.isSigned, false); break;
            case CO::Mod: r = divide(operand(0), operand(1), n.width, n.isSigned, true); break;
            case CO::And: r = operand(0) & operand(1); break;
            case CO::Or: r = operand(0) | operand(1); break;
            case CO::Xor: r = operand(0) ^ operand(1); break;
            case CO::Not: r = ~operand(0); break;
            case CO::Shl: r = operand(1) >= n.width ? 0 : operand(0) << operand(1); break;
            case CO::Shr: r = operand(1) >= n.width ? 0 : operand(0) >> operand(1); break;
            case CO::AShr: {
                const auto s = signedValue(operand(0), n.width);
                const auto amount = std::min<std::uint64_t>(operand(1), n.width - 1);
                r = static_cast<std::uint64_t>(s >> amount);
                break;
            }
            case CO::Eq: r = operand(0) == operand(1); break;
            case CO::Ne: r = operand(0) != operand(1); break;
            case CO::Lt:
            case CO::Le:
            case CO::Gt:
            case CO::Ge: {
                const auto& a = operandNode(0);
                const bool s = a.isSigned && operandNode(1).isSigned;
                const auto x = operand(0), y = operand(1);
                r = n.op == CO::Lt   ? less(x, y, a.width, s)
                    : n.op == CO::Le ? !less(y, x, a.width, s)
                    : n.op == CO::Gt ? less(y, x, a.width, s)
                                     : !less(x, y, a.width, s);
                break;
            }
            case CO::BoolAnd: r = (operand(0) & operand(1)) & 1; break;
            case CO::BoolOr: r = (operand(0) | operand(1)) & 1; break;
            case CO::BoolNot: r = (operand(0) & 1) ^ 1; break;
            case CO::Implies: r = ((operand(0) & 1) == 0) || ((operand(1) & 1) != 0); break;
            case CO::Conditional: r = (operand(0) & 1) != 0 ? operand(1) : operand(2); break;
            case CO::Extract: r = operand(0) >> n.index; break;
            case CO::Concat:
                for (std::size_t k = 0; k < n.operands.size(); ++k) {
                    const auto w = operandNode(k).width;
                    r = (w >= 64 ? 0 : r << w) | operand(k);
                }
                break;
            case CO::ZeroExtend: r = operand(0); break;
            case CO::SignExtend:
                r = static_cast<std::uint64_t>(signedValue(operand(0), operandNode(0).width));
                break;
            case CO::Inside: {
                for (std::size_t k = 1; k + 1 < n.operands.size() && r == 0; k += 2)
                    r = in(operand(0), operand(k), operand(k + 1), operandNode(0));
                break;
            }
            case CO::Dist: {
                // A distribution holds when the value is in one of its
                // ranges (18.5.3); the weights act in the choice only.
                for (std::size_t k = 1; k + 2 < n.operands.size() && r == 0; k += 3)
                    r = in(operand(0), operand(k), operand(k + 1), operandNode(0));
                break;
            }
        }
        out[i] = r & m;
    }
}

std::uint64_t uniformIndex(kernel::Rng& rng, std::uint64_t n) {
    // 2^64 mod n draws are rejected at the bottom of the range.
    const std::uint64_t threshold = (std::uint64_t{0} - n) % n;
    for (;;) {
        const std::uint64_t r = rng.next();
        if (r >= threshold) return r % n;
    }
}

std::uint64_t randomBits(const ConstraintProblem& p) {
    std::uint64_t bits = 0;
    for (const auto& v : p.variables)
        bits += v.width;
    return bits;
}

namespace {

/// A choice among weighted candidates: uniform when every weight is the
/// same, otherwise in proportion to the weights.
std::size_t chooseWeighted(kernel::Rng& rng, const std::vector<double>& weights) {
    const bool same =
        std::all_of(weights.begin(), weights.end(), [&](double w) { return w == weights[0]; });
    double total = 0;
    for (const double w : weights)
        total += w;
    if (same || !(total > 0) || !std::isfinite(total))
        return static_cast<std::size_t>(uniformIndex(rng, weights.size()));
    const double r = static_cast<double>(rng.next() >> 11) * 0x1.0p-53 * total;
    double sum = 0;
    std::size_t last = 0;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (weights[i] <= 0) continue;
        sum += weights[i];
        last = i;
        if (r < sum) return i;
    }
    return last;
}

/// The weight a dist row gives a value: its weight, or for :/ the weight
/// over the range's size, summed over the items that hold the value.
double distWeight(const ConstraintProblem& p, const ConstraintNode& n,
                  const std::vector<std::uint64_t>& out) {
    const auto& subject = p.nodes[n.operands[0]];
    const auto x = out[n.operands[0]];
    double weight = 0;
    for (std::size_t k = 1, item = 0; k + 2 < n.operands.size(); k += 3, ++item) {
        const auto lo = out[n.operands[k]];
        const auto hi = out[n.operands[k + 1]];
        if (less(x, lo, subject.width, subject.isSigned) ||
            less(hi, x, subject.width, subject.isSigned))
            continue;
        const auto& wn = p.nodes[n.operands[k + 2]];
        const auto w = wn.isSigned
                           ? static_cast<double>(signedValue(out[n.operands[k + 2]], wn.width))
                           : static_cast<double>(out[n.operands[k + 2]]);
        if (item < n.spread.size() && n.spread[item] == 1) {
            const auto size = subject.isSigned
                                  ? static_cast<double>(signedValue(hi, subject.width)) -
                                        static_cast<double>(signedValue(lo, subject.width)) + 1
                                  : static_cast<double>(hi - lo) + 1;
            weight += w / size;
        } else {
            weight += w;
        }
    }
    return weight;
}

/// The weight of an item for one combination: a dist row under guards
/// that hold gives its weight; anything else 1.
double itemWeight(const ConstraintProblem& p, std::uint32_t node,
                  const std::vector<std::uint64_t>& out) {
    for (;;) {
        const auto& n = p.nodes[node];
        if (n.kind != Kind::Operation) return 1;
        if (n.op == CO::Implies) {
            if ((out[n.operands[0]] & 1) == 0) return 1;
            node = n.operands[1];
            continue;
        }
        return n.op == CO::Dist ? distWeight(p, n, out) : 1;
    }
}

/// The variables solve before chooses first, in an order that puts each
/// before those it must precede, declaration order otherwise.
std::vector<std::uint32_t> firstVariables(const ConstraintProblem& p) {
    std::vector<std::uint32_t> before;
    for (const auto& [first, after] : p.orders)
        if (std::find(before.begin(), before.end(), first) == before.end()) before.push_back(first);
    std::sort(before.begin(), before.end());
    std::vector<std::uint32_t> order;
    std::vector<bool> placed(p.variables.size(), false);
    while (order.size() < before.size()) {
        bool progress = false;
        for (const auto v : before) {
            if (placed[v]) continue;
            // Ready when no variable not yet placed must come before it.
            const bool ready = std::none_of(p.orders.begin(), p.orders.end(), [&](const auto& o) {
                return o.second == v && !placed[o.first] &&
                       std::find(before.begin(), before.end(), o.first) != before.end();
            });
            if (!ready) continue;
            placed[v] = true;
            order.push_back(v);
            progress = true;
            break;
        }
        if (!progress) {
            // A cycle (18.5.10 makes it an error; slang reports it): the
            // rest in declaration order.
            for (const auto v : before)
                if (!placed[v]) {
                    placed[v] = true;
                    order.push_back(v);
                }
        }
    }
    return order;
}

}  // namespace

std::optional<std::vector<std::uint64_t>> chooseExact(const ConstraintProblem& p,
                                                      kernel::Rng& rng) {
    const auto bits = randomBits(p);
    const std::uint64_t count = std::uint64_t{1} << bits;
    const auto decode = [&](std::uint64_t combination) {
        std::vector<std::uint64_t> values(p.variables.size());
        for (std::size_t i = 0; i < p.variables.size(); ++i) {
            values[i] = combination & mask(p.variables[i].width);
            combination = p.variables[i].width >= 64 ? 0 : combination >> p.variables[i].width;
        }
        return values;
    };
    // The legal combinations, with the truth of every soft item.
    std::vector<std::size_t> softs;
    for (std::size_t i = 0; i < p.items.size(); ++i)
        if (p.items[i].soft) softs.push_back(i);
    std::stable_sort(softs.begin(), softs.end(), [&](std::size_t a, std::size_t b) {
        return p.items[a].rank > p.items[b].rank;
    });
    std::vector<std::uint64_t> legal;
    std::vector<std::vector<bool>> softTruth;
    std::vector<std::uint64_t> out;
    for (std::uint64_t c = 0; c < count; ++c) {
        evaluate(p, decode(c), out);
        bool ok = true;
        for (const auto& item : p.items)
            if (!item.soft && (out[item.node] & 1) == 0) {
                ok = false;
                break;
            }
        if (!ok) continue;
        legal.push_back(c);
        std::vector<bool> truth(softs.size());
        for (std::size_t s = 0; s < softs.size(); ++s)
            truth[s] = (out[p.items[softs[s]].node] & 1) != 0;
        softTruth.push_back(std::move(truth));
    }
    if (legal.empty()) return std::nullopt;
    // Soft items from the highest rank down, each kept while some legal
    // combination still meets it with those kept (18.5.13).
    std::vector<bool> kept(softs.size(), false);
    std::vector<std::size_t> alive(legal.size());
    for (std::size_t i = 0; i < alive.size(); ++i)
        alive[i] = i;
    for (std::size_t s = 0; s < softs.size(); ++s) {
        std::vector<std::size_t> next;
        for (const auto i : alive)
            if (softTruth[i][s]) next.push_back(i);
        if (!next.empty()) {
            kept[s] = true;
            alive = std::move(next);
        }
    }
    // The weight of each combination: the product of its dist items'.
    std::vector<double> weights(alive.size(), 1.0);
    for (std::size_t a = 0; a < alive.size(); ++a) {
        evaluate(p, decode(legal[alive[a]]), out);
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const auto& item = p.items[i];
            if (item.soft) {
                const auto at = std::find(softs.begin(), softs.end(), i) - softs.begin();
                if (!kept[static_cast<std::size_t>(at)]) continue;
            }
            weights[a] *= itemWeight(p, item.node, out);
        }
    }
    // solve before: each first variable's value, every value that some
    // combination left has weighted alike but by that variable's own dist
    // items; then a combination among those with the chosen values.
    for (const auto v : firstVariables(p)) {
        std::vector<std::uint64_t> values;
        std::vector<double> valueWeights;
        for (std::size_t a = 0; a < alive.size(); ++a) {
            const auto x = decode(legal[alive[a]])[v];
            if (std::find(values.begin(), values.end(), x) != values.end()) continue;
            values.push_back(x);
            // The variable's own dist items: those whose subject is it.
            evaluate(p, decode(legal[alive[a]]), out);
            double w = 1;
            for (const auto& item : p.items) {
                const auto& n = p.nodes[item.node];
                if (n.kind == Kind::Operation && n.op == CO::Dist &&
                    p.nodes[n.operands[0]].kind == Kind::Variable &&
                    p.nodes[n.operands[0]].variable == v)
                    w *= distWeight(p, n, out);
            }
            valueWeights.push_back(w);
        }
        const auto chosen = values[chooseWeighted(rng, valueWeights)];
        std::vector<std::size_t> nextAlive;
        std::vector<double> nextWeights;
        for (std::size_t a = 0; a < alive.size(); ++a)
            if (decode(legal[alive[a]])[v] == chosen) {
                nextAlive.push_back(alive[a]);
                nextWeights.push_back(weights[a]);
            }
        alive = std::move(nextAlive);
        weights = std::move(nextWeights);
    }
    return decode(legal[alive[chooseWeighted(rng, weights)]]);
}

}  // namespace kirimasim::vm::detail
