// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The evaluation of bound constraint rows and the exact choice of values
// (UNSPECIFIED_BEHAVIOR.md K7). The rows are two-state bit-vectors at
// their widths (18.3); division and remainder by zero follow SMT-LIB's
// bit-vectors, as the solver does (UNSPECIFIED_BEHAVIOR.md K8), so this
// evaluation and the solver agree.

#include "constraint_problem.h"

#include <algorithm>
#include <array>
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

namespace {

namespace sa = solver_adapter;

/// The problem's nodes as the solver's terms: a bit-vector term per node,
/// conditions of one bit made bit-vectors and back.
class Terms {
public:
    Terms(const ConstraintProblem& p, sa::BitVectorProblem& s) : p_(p), s_(s) {
        for (const auto& v : p.variables)
            variables_.push_back(s.variable(v.width));
        for (std::size_t i = 0; i < p.nodes.size(); ++i)
            terms_.push_back(make(p.nodes[i]));
    }
    sa::Term variable(std::uint32_t v) const { return variables_[v]; }
    sa::Term condition(std::uint32_t node) {
        return s_.apply(sa::Operator::Equal,
                        std::array{terms_[node], s_.constant(p_.nodes[node].width, 1)});
    }
    sa::Term between(std::uint32_t v, std::uint64_t lo, std::uint64_t hi) {
        const auto w = p_.variables[v].width;
        const auto low = s_.apply(sa::Operator::UnsignedLessEqual,
                                  std::array{s_.constant(w, lo), variables_[v]});
        const auto high = s_.apply(sa::Operator::UnsignedLessEqual,
                                   std::array{variables_[v], s_.constant(w, hi)});
        return s_.apply(sa::Operator::BoolAnd, std::array{low, high});
    }

private:
    sa::Term bit(sa::Term condition, std::uint32_t width) {
        return s_.apply(sa::Operator::IfThenElse,
                        std::array{condition, s_.constant(width, 1), s_.constant(width, 0)});
    }
    sa::Term truth(std::uint32_t node) { return condition(node); }
    sa::Term range(const ConstraintNode& n, std::size_t step) {
        // inside and dist: the subject in one of the ranges (18.5.3, 18.5.4).
        const auto& subject = p_.nodes[n.operands[0]];
        const bool s = subject.isSigned;
        const auto x = terms_[n.operands[0]];
        std::optional<sa::Term> any;
        for (std::size_t k = 1; k + step - 1 < n.operands.size(); k += step) {
            const auto lo = terms_[n.operands[k]];
            const auto hi = terms_[n.operands[k + 1]];
            const auto le = s ? sa::Operator::SignedLessEqual : sa::Operator::UnsignedLessEqual;
            const auto in =
                s_.apply(sa::Operator::BoolAnd, std::array{s_.apply(le, std::array{lo, x}),
                                                           s_.apply(le, std::array{x, hi})});
            any = any ? s_.apply(sa::Operator::BoolOr, std::array{*any, in}) : in;
        }
        return any ? *any : s_.apply(sa::Operator::NotEqual, std::array{x, x});
    }
    sa::Term make(const ConstraintNode& n) {
        using O = sa::Operator;
        if (n.kind == Kind::Constant) return s_.constant(n.width, n.value);
        if (n.kind == Kind::Variable) return variables_[n.variable];
        const auto a = [&](std::size_t k) { return terms_[n.operands[k]]; };
        const auto two = [&](O op) { return s_.apply(op, std::array{a(0), a(1)}); };
        const bool bothSigned = n.operands.size() >= 2 && p_.nodes[n.operands[0]].isSigned &&
                                p_.nodes[n.operands[1]].isSigned;
        const auto less = bothSigned ? O::SignedLess : O::UnsignedLess;
        const auto lessEqual = bothSigned ? O::SignedLessEqual : O::UnsignedLessEqual;
        switch (n.op) {
            case CO::Add: return two(O::Add);
            case CO::Sub: return two(O::Sub);
            case CO::Mul: return two(O::Mul);
            case CO::Div: return two(n.isSigned ? O::SignedDiv : O::UnsignedDiv);
            case CO::Mod: return two(n.isSigned ? O::SignedRem : O::UnsignedRem);
            case CO::And: return two(O::And);
            case CO::Or: return two(O::Or);
            case CO::Xor: return two(O::Xor);
            case CO::Not: return s_.apply(O::Not, std::array{a(0)});
            case CO::Shl: return two(O::ShiftLeft);
            case CO::Shr: return two(O::ShiftRightLogical);
            case CO::AShr: return two(O::ShiftRightArithmetic);
            case CO::Eq: return bit(two(O::Equal), n.width);
            case CO::Ne: return bit(two(O::NotEqual), n.width);
            case CO::Lt: return bit(s_.apply(less, std::array{a(0), a(1)}), n.width);
            case CO::Le: return bit(s_.apply(lessEqual, std::array{a(0), a(1)}), n.width);
            case CO::Gt: return bit(s_.apply(less, std::array{a(1), a(0)}), n.width);
            case CO::Ge: return bit(s_.apply(lessEqual, std::array{a(1), a(0)}), n.width);
            case CO::BoolAnd:
            case CO::BoolOr:
            case CO::Implies: {
                const auto op = n.op == CO::BoolAnd  ? O::BoolAnd
                                : n.op == CO::BoolOr ? O::BoolOr
                                                     : O::Implies;
                return bit(s_.apply(op, std::array{truth(n.operands[0]), truth(n.operands[1])}),
                           n.width);
            }
            case CO::BoolNot:
                return bit(s_.apply(O::BoolNot, std::array{truth(n.operands[0])}), n.width);
            case CO::Conditional:
                return s_.apply(O::IfThenElse, std::array{truth(n.operands[0]), a(1), a(2)});
            case CO::Extract: return s_.extract(a(0), n.index + n.width - 1, n.index);
            case CO::Concat: {
                auto r = a(0);
                for (std::size_t k = 1; k < n.operands.size(); ++k)
                    r = s_.apply(O::Concat, std::array{r, a(k)});
                return r;
            }
            case CO::ZeroExtend:
            case CO::SignExtend: {
                const auto from = p_.nodes[n.operands[0]].width;
                return from == n.width ? a(0)
                                       : s_.extend(a(0), n.width - from, n.op == CO::SignExtend);
            }
            case CO::Inside: return bit(range(n, 2), n.width);
            case CO::Dist: return bit(range(n, 3), n.width);
        }
        return s_.constant(n.width, 0);
    }

    const ConstraintProblem& p_;
    sa::BitVectorProblem& s_;
    std::vector<sa::Term> variables_;
    std::vector<sa::Term> terms_;
};

}  // namespace

SolverChoice chooseWithSolver(const ConstraintProblem& p, kernel::Rng& rng,
                              solver_adapter::Solver& solver) {
    SolverChoice result;
    auto problem = solver.problem();
    if (!problem) return result;
    auto& s = *problem;
    Terms terms(p, s);
    for (const auto& item : p.items)
        if (!item.soft) s.require(terms.condition(item.node));
    const auto answer = [&](sa::Answer a) {
        return a == sa::Answer::Unknown || s.failed() ? std::optional<bool>{}
                                                      : std::optional{a == sa::Answer::Satisfiable};
    };
    std::vector<sa::Assignment> chosen;
    const auto can = [&](std::span<const sa::Term> conditions) {
        return answer(s.check(chosen, conditions));
    };
    const auto first = can({});
    if (!first) return result;
    if (!*first) {
        result.status = SolverChoice::Status::Contradiction;
        return result;
    }
    // Soft items from the highest rank down (18.5.13).
    std::vector<std::size_t> softs;
    for (std::size_t i = 0; i < p.items.size(); ++i)
        if (p.items[i].soft) softs.push_back(i);
    std::stable_sort(softs.begin(), softs.end(), [&](std::size_t a, std::size_t b) {
        return p.items[a].rank > p.items[b].rank;
    });
    std::vector<bool> kept(p.items.size(), false);
    for (const auto i : softs) {
        const auto c = terms.condition(p.items[i].node);
        const auto ok = can(std::array{c});
        if (!ok) return result;
        if (*ok) {
            s.require(c);
            kept[i] = true;
        }
    }
    // The order: solve before's first variables, then the rest.
    auto order = firstVariables(p);
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (std::find(order.begin(), order.end(), v) == order.end()) order.push_back(v);
    result.values.assign(p.variables.size(), 0);
    for (const auto v : order) {
        const auto width = p.variables[v].width;
        const std::uint64_t top = mask(width);
        std::uint64_t lo = 0, hi = top;
        // A dist item that names the variable alone: one of its ranges by
        // weight, among those with a completable value (18.5.3).
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const auto& item = p.items[i];
            const auto& n = p.nodes[item.node];
            if ((item.soft && !kept[i]) || n.kind != Kind::Operation || n.op != CO::Dist ||
                p.nodes[n.operands[0]].kind != Kind::Variable ||
                p.nodes[n.operands[0]].variable != v)
                continue;
            std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
            std::vector<double> weights;
            std::vector<std::uint64_t> values;
            evaluate(p, result.values, values);  // Constants of the ranges and weights.
            for (std::size_t k = 1, at = 0; k + 2 < n.operands.size(); k += 3, ++at) {
                const auto a = values[n.operands[k]], b = values[n.operands[k + 1]];
                if (less(b, a, width, p.variables[v].isSigned)) continue;
                const auto c = terms.between(v, std::min(a, b), std::max(a, b));
                const auto ok = can(std::array{c});
                if (!ok) return result;
                if (!*ok) continue;
                const double w = static_cast<double>(values[n.operands[k + 2]]);
                const double size = static_cast<double>(b - a) + 1;
                const bool perRange = at < n.spread.size() && n.spread[at] == 1;
                ranges.emplace_back(a, b);
                weights.push_back(perRange ? w : w * size);
            }
            if (!ranges.empty()) {
                const auto picked = ranges[chooseWeighted(rng, weights)];
                lo = picked.first;
                hi = picked.second;
            }
            break;
        }
        // A random descent over [lo, hi]: halve it, keep the halves that hold
        // a completable value, choose between two such with one random bit,
        // until one value is left (UNSPECIFIED_BEHAVIOR.md K7, beyond the
        // bound: every completable value can be chosen, not each alike).
        const auto exists = [&](std::uint64_t a, std::uint64_t b) {
            return can(std::array{terms.between(v, a, b)});
        };
        std::optional<std::uint64_t> value;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            const auto left = exists(lo, mid);
            if (!left) return result;
            const auto right = exists(mid + 1, hi);
            if (!right) return result;
            if (!*left && !*right) return result;  // The solver said otherwise before.
            const bool upper = *left && *right ? (rng.next() >> 63) != 0 : *right;
            if (upper)
                lo = mid + 1;
            else
                hi = mid;
        }
        value = lo;
        result.values[v] = *value & top;
        chosen.push_back({terms.variable(v), result.values[v]});
    }
    result.status = SolverChoice::Status::Chosen;
    return result;
}

Choice choose(const ConstraintProblem& p, kernel::Rng& rng, solver_adapter::Solver* solver) {
    // The variables some item or solve-before pair reads.
    std::vector<bool> read(p.variables.size(), false);
    std::vector<bool> seen(p.nodes.size(), false);
    std::vector<std::uint32_t> todo;
    todo.reserve(p.items.size());
    for (const auto& item : p.items)
        todo.push_back(item.node);
    while (!todo.empty()) {
        const auto n = todo.back();
        todo.pop_back();
        if (seen[n]) continue;
        seen[n] = true;
        const auto& node = p.nodes[n];
        if (node.kind == Kind::Variable) read[node.variable] = true;
        for (const auto o : node.operands)
            todo.push_back(o);
    }
    for (const auto& [first, after] : p.orders)
        read[first] = read[after] = true;
    // The problem of those variables alone, numbered anew.
    ConstraintProblem bound = p;
    std::vector<std::uint32_t> number(p.variables.size(), 0);
    bound.variables.clear();
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (read[v]) {
            number[v] = static_cast<std::uint32_t>(bound.variables.size());
            bound.variables.push_back(p.variables[v]);
        }
    for (auto& node : bound.nodes)
        if (node.kind == Kind::Variable) node.variable = number[node.variable];
    for (auto& [first, after] : bound.orders) {
        first = number[first];
        after = number[after];
    }
    Choice result;
    std::vector<std::uint64_t> values;
    if (randomBits(bound) <= kExactBits) {
        const auto exact = chooseExact(bound, rng);
        if (!exact) {
            result.status = Choice::Status::Contradiction;
            return result;
        }
        values = *exact;
    } else if (solver == nullptr) {
        result.status = Choice::Status::NoSolver;
        return result;
    } else {
        auto solved = chooseWithSolver(bound, rng, *solver);
        if (solved.status != SolverChoice::Status::Chosen) {
            result.status = solved.status == SolverChoice::Status::Contradiction
                                ? Choice::Status::Contradiction
                                : Choice::Status::Unknown;
            return result;
        }
        values = std::move(solved.values);
    }
    result.values.assign(p.variables.size(), 0);
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (read[v]) result.values[v] = values[number[v]];
    for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
        if (read[v]) continue;
        const auto w = p.variables[v].width;
        result.values[v] = w >= 64 ? rng.next() : uniformIndex(rng, std::uint64_t{1} << w);
    }
    result.status = Choice::Status::Chosen;
    return result;
}

}  // namespace kirimasim::vm::detail
