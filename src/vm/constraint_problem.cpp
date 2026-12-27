// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The evaluation of bound constraint rows and the exact choice of values
// (UNSPECIFIED_BEHAVIOR.md K7). The rows are two-state bit-vectors at
// their widths (18.3); division and remainder by zero follow SMT-LIB's
// bit-vectors, as the solver does (UNSPECIFIED_BEHAVIOR.md K8), so this
// evaluation and the solver agree.

#include "constraint_problem.h"
#include "kirimasim/sir/constraints.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string_view>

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

/// Whether an item of a dist row holds the row's value, from the values of
/// the nodes: a range, or for `default` what no other item names (18.5.3).
bool distHolds(const ConstraintProblem& p, const ConstraintNode& n, std::size_t item,
               std::span<const std::uint64_t> out) {
    const auto& subject = p.nodes[n.operands[0]];
    const auto x = out[n.operands[0]];
    const auto inRange = [&](std::size_t at) {
        return !less(x, out[n.operands[1 + 3 * at]], subject.width, subject.isSigned) &&
               !less(out[n.operands[2 + 3 * at]], x, subject.width, subject.isSigned);
    };
    if (!isDefault(n, item)) return inRange(item);
    for (std::size_t at = 0; 3 * at + 3 < n.operands.size(); ++at)
        if (at != item && inRange(at)) return false;
    return true;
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
        out[i] = evaluateNode(p, static_cast<std::uint32_t>(i), out);
    }
}

std::uint64_t evaluateNode(const ConstraintProblem& p, std::uint32_t i,
                           std::span<const std::uint64_t> out) {
    const auto& n = p.nodes[i];
    const auto m = mask(n.width);
    {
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
            case CO::CheckedState:  // The binder has checked validity before solving.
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
                // A value needs a positive weight from at least one matching
                // item, including when ranges overlap (18.5.3).
                for (std::size_t at = 0; 3 * at + 3 < n.operands.size() && r == 0; ++at)
                    r = operand(3 * at + 3) != 0 && distHolds(p, n, at, out);
                break;
            }
        }
        return r & m;
    }
}

std::uint32_t appendConstraintNode(ConstraintProblem& problem, ConstraintNode n,
                                   std::vector<bool>& isKnown, std::vector<std::uint64_t>& known,
                                   bool fold) {
    problem.nodes.push_back(std::move(n));
    const auto at = static_cast<std::uint32_t>(problem.nodes.size() - 1);
    const auto& made = problem.nodes[at];
    bool value = made.kind == ConstraintNode::Kind::Constant;
    if (made.kind == ConstraintNode::Kind::Operation) {
        value = true;
        for (const auto o : made.operands)
            value = value && isKnown[o];
    }
    isKnown.push_back(value);
    known.push_back(0);
    if (value)
        known[at] = made.kind == ConstraintNode::Kind::Constant ? made.value
                                                                : evaluateNode(problem, at, known);
    if (value && fold) {
        auto& folded = problem.nodes[at];
        folded.kind = ConstraintNode::Kind::Constant;
        folded.value = known[at];
        folded.operands.clear();
    }
    return at;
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

std::uint64_t combinations(const ConstraintProblem& p) {
    constexpr auto most = ~std::uint64_t{0};
    std::uint64_t count = 1;
    for (const auto& v : p.variables) {
        const std::uint64_t values = v.limit != 0    ? v.limit
                                     : v.width >= 64 ? most
                                                     : std::uint64_t{1} << v.width;
        if (values != 0 && count > most / values) return most;
        count *= values;
    }
    return count;
}

// Nonnegative int sizes have 31 value bits. Restrict the domain only when
// the active predicates prove a bound. For comparisons with constants,
// every value between two successive comparison endpoints gives the same
// truth values. Above the allocation bound we need only one representative
// of each such interval to decide whether an oversized solution exists.
void prepareSizeDomain(ConstraintProblem& p, std::uint32_t v, std::uint64_t maximum) {
    auto& variable = p.variables[v];
    auto upper = variable.limit - 1;
    std::vector<bool> direct(p.nodes.size(), false);
    std::vector<std::uint64_t> endpoints{maximum + 1};
    bool comparisonsOnly = true;
    for (std::size_t i = 0; i < p.nodes.size(); ++i) {
        const auto& n = p.nodes[i];
        if (n.kind == Kind::Variable) direct[i] = n.variable == v;
        if (n.kind != Kind::Operation) continue;
        if ((n.op == CO::ZeroExtend || n.op == CO::SignExtend ||
             (n.op == CO::Extract && n.index == 0 && n.width >= 32)) &&
            direct[n.operands[0]]) {
            direct[i] = true;
            continue;
        }
        if (std::none_of(n.operands.begin(), n.operands.end(), [&](auto o) { return direct[o]; }))
            continue;
        if (n.op != CO::Eq && n.op != CO::Ne && n.op != CO::Le && n.op != CO::Lt &&
            n.op != CO::Ge && n.op != CO::Gt && n.op != CO::Inside && n.op != CO::Dist) {
            comparisonsOnly = false;
            continue;
        }
        for (const auto o : n.operands) {
            if (direct[o]) continue;
            const auto& value = p.nodes[o];
            if (value.kind != Kind::Constant) {
                comparisonsOnly = false;
            } else if (value.value > maximum && value.value <= upper) {
                endpoints.push_back(value.value);
                if (value.value < upper) endpoints.push_back(value.value + 1);
            }
        }
    }
    // Bounds in a conjunction of hard requirements apply to every solution.
    std::vector<std::uint32_t> required;
    for (const auto& item : p.items)
        if (!item.soft) required.push_back(item.node);
    while (!required.empty()) {
        const auto& n = p.nodes[required.back()];
        required.pop_back();
        if (n.kind != Kind::Operation) continue;
        if (n.op == CO::BoolAnd) {
            required.insert(required.end(), n.operands.begin(), n.operands.end());
            continue;
        }
        if (n.op == CO::Inside || n.op == CO::Dist) {
            if (!direct[n.operands.front()]) continue;
            std::uint64_t high = 0;
            const unsigned step = n.op == CO::Inside ? 2 : 3;
            for (std::size_t k = 2; k < n.operands.size(); k += step) {
                const auto& bound = p.nodes[n.operands[k]];
                high = std::max(high, bound.kind == Kind::Constant ? bound.value : upper);
            }
            upper = std::min(upper, high);
            continue;
        }
        if (n.operands.size() != 2) continue;
        for (unsigned side = 0; side < 2; ++side) {
            if (!direct[n.operands[side]]) continue;
            const auto& bound = p.nodes[n.operands[1 - side]];
            if (bound.kind != Kind::Constant) continue;
            const bool strict = n.op == (side == 0 ? CO::Lt : CO::Gt);
            if (strict || n.op == CO::Eq || n.op == (side == 0 ? CO::Le : CO::Ge))
                upper = std::min(upper, bound.value - (strict && bound.value != 0 ? 1U : 0U));
        }
    }
    variable.limit = upper + 1;
    if (upper <= maximum || !comparisonsOnly) return;
    std::sort(endpoints.begin(), endpoints.end());
    endpoints.erase(std::unique(endpoints.begin(), endpoints.end()), endpoints.end());
    endpoints.erase(std::upper_bound(endpoints.begin(), endpoints.end(), upper), endpoints.end());
    variable.limit = maximum + 1 + endpoints.size();
    // Keep ordinary sizes equal to their ordinal. Only oversized ordinals
    // are decoded (and these are rejected before any resizing).
    if (endpoints.size() == 1) return;
    auto old = std::move(p.nodes);
    p.nodes.clear();
    std::vector<std::uint32_t> remap;
    for (auto n : old) {
        for (auto& o : n.operands)
            o = remap[o];
        const auto raw = static_cast<std::uint32_t>(p.nodes.size());
        p.nodes.push_back(n);
        auto decoded = raw;
        if (n.kind == Kind::Variable && n.variable == v) {
            for (std::size_t k = 1; k < endpoints.size(); ++k) {
                const auto ordinal = static_cast<std::uint32_t>(p.nodes.size());
                p.nodes.push_back({.width = n.width, .value = maximum + 1 + k});
                p.nodes.push_back({.kind = Kind::Operation,
                                   .op = CO::Eq,
                                   .width = 1,
                                   .operands = {raw, ordinal}});
                p.nodes.push_back({.width = n.width, .value = endpoints[k]});
                p.nodes.push_back({.kind = Kind::Operation,
                                   .op = CO::Conditional,
                                   .width = n.width,
                                   .isSigned = n.isSigned,
                                   .operands = {ordinal + 1, ordinal + 2, decoded}});
                decoded = ordinal + 3;
            }
        }
        remap.push_back(decoded);
    }
    for (auto& item : p.items)
        item.node = remap[item.node];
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

/// For each range of each dist row (its node and the range's place), how
/// many of its values the combinations left hold: a range's weight is
/// shared among them alike (18.5.3).
using DistShares = std::map<std::pair<std::uint32_t, std::size_t>, std::uint64_t>;

/// The dist row an item weighs a combination by: under guards that hold,
/// or none.
std::optional<std::uint32_t> weighingDist(const ConstraintProblem& p, std::uint32_t node,
                                          const std::vector<std::uint64_t>& out) {
    for (;;) {
        const auto& n = p.nodes[node];
        if (n.kind != Kind::Operation) return std::nullopt;
        if (n.op == CO::Implies) {
            if ((out[n.operands[0]] & 1) == 0) return std::nullopt;
            node = n.operands[1];
            continue;
        }
        if (n.op == CO::Dist) return node;
        return std::nullopt;
    }
}

/// The variable a dist row's subject is, through extensions, which keep
/// its values apart, or none.
std::optional<std::uint32_t> distVariable(const ConstraintProblem& p, const ConstraintNode& n) {
    auto at = n.operands[0];
    for (;;) {
        const auto& s = p.nodes[at];
        if (s.kind == Kind::Variable) return s.variable;
        if (s.kind != Kind::Operation || (s.op != CO::ZeroExtend && s.op != CO::SignExtend) ||
            s.operands.empty())
            return std::nullopt;
        at = s.operands[0];
    }
}

/// Each item of a dist row that holds the row's value, with its bounds.
template <typename Each>
void distRanges(const ConstraintProblem& p, const ConstraintNode& n,
                const std::vector<std::uint64_t>& out, Each&& each) {
    const auto x = out[n.operands[0]];
    for (std::size_t item = 0; 3 * item + 3 < n.operands.size(); ++item)
        if (distHolds(p, n, item, out))
            each(item, out[n.operands[1 + 3 * item]], out[n.operands[2 + 3 * item]], x);
}

/// The weight a dist row gives a value, summed over the ranges that hold
/// it: a range's weight (:= the weight times its full size, :/ the
/// weight) over the number of its values the combinations left hold.
double distWeight(const ConstraintProblem& p, std::uint32_t node,
                  const std::vector<std::uint64_t>& out, const DistShares& shares) {
    const auto& n = p.nodes[node];
    const auto& subject = p.nodes[n.operands[0]];
    double weight = 0;
    distRanges(p, n, out, [&](std::size_t item, std::uint64_t lo, std::uint64_t hi, std::uint64_t) {
        // Row evaluation has already masked the value to the width of the
        // expression. Distribution weights are unsigned (18.5.3).
        const auto w = static_cast<double>(out[n.operands[1 + 3 * item + 2]]);
        const auto size = subject.isSigned
                              ? static_cast<double>(signedValue(hi, subject.width)) -
                                    static_cast<double>(signedValue(lo, subject.width)) + 1
                              : static_cast<double>(hi - lo) + 1;
        const bool whole = item < n.spread.size() && n.spread[item] != 0;
        const auto found = shares.find({node, item});
        const auto held = found == shares.end() ? 1.0 : static_cast<double>(found->second);
        weight += (whole ? w : w * size) / held;
    });
    return weight;
}

/// The weight of an item for one combination: a dist row under guards
/// that hold gives its weight; anything else 1.
double itemWeight(const ConstraintProblem& p, std::uint32_t node,
                  const std::vector<std::uint64_t>& out, const DistShares& shares) {
    const auto dist = weighingDist(p, node, out);
    return dist ? distWeight(p, *dist, out, shares) : 1;
}

void includeValue(CycleMask& mask, std::uint64_t value) {
    mask[value / 64] |= std::uint64_t{1} << (value % 64);
}

CycleMask allValues(std::uint32_t width) {
    CycleMask all(cycleWords(width), 0);
    const auto count = std::uint64_t{1} << width;
    if (count < 64)
        all[0] = (std::uint64_t{1} << count) - 1;
    else
        std::fill_n(all.begin(), count / 64, ~std::uint64_t{0});
    return all;
}

/// One of the values in `from` and not in `without`, each alike, or none.
std::optional<std::uint64_t> drawValue(const CycleMask& from, const CycleMask& without,
                                       kernel::Rng& rng) {
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < from.size(); ++i)
        count += static_cast<std::uint64_t>(std::popcount(from[i] & ~without[i]));
    if (count == 0) return std::nullopt;
    auto left = uniformIndex(rng, count);
    for (std::size_t i = 0;; ++i) {
        auto word = from[i] & ~without[i];
        const auto here = static_cast<std::uint64_t>(std::popcount(word));
        if (left >= here) {
            left -= here;
            continue;
        }
        for (; left != 0; --left)
            word &= word - 1;
        return i * 64 + static_cast<std::uint64_t>(std::countr_zero(word));
    }
}

std::uint64_t chooseCyclic(CycleHistory& history, const CycleMask& domain,
                           const CycleMask& possible, kernel::Rng& rng) {
    history.domain = domain;
    if (history.used.empty()) history.used.assign(domain.size(), 0);
    // When every possible value is used, a new permutation begins.
    if (std::ranges::equal(possible, history.used,
                           [](auto from, auto used) { return (from & ~used) == 0; }))
        history.used.assign(domain.size(), 0);
    const auto value = drawValue(possible, history.used, rng).value_or(0);
    includeValue(history.used, value);
    return value;
}

/// The same choice for a variable of more than eight bits whose values only
/// the solver can judge: one value of the permutation at a time, drawn alike
/// from those not yet refused, so the first that can be completed is uniform
/// among those that can. The domain keeps the values not refused by the
/// constraints alone, so that a permutation asks for each value once.
/// `alone`: no variable has its value yet. None when nothing can be completed;
/// an error of the solver ends the search through `ask`.
template <class Ask>
std::optional<std::uint64_t> searchCyclic(CycleHistory& history, std::uint32_t width, bool alone,
                                          kernel::Rng& rng, const Ask& ask) {
    if (history.domain.empty()) history.domain = allValues(width);
    if (history.used.empty()) history.used.assign(history.domain.size(), 0);
    auto without = history.used;
    for (bool renewed = false;;) {
        const auto value = drawValue(history.domain, without, rng);
        if (!value) {
            if (renewed) return std::nullopt;
            renewed = true;  // A new permutation; the refused values stay out.
            for (std::size_t i = 0; i < without.size(); ++i)
                without[i] &= ~history.used[i];
            history.used.assign(history.used.size(), 0);
            continue;
        }
        const auto allowed = ask(*value);
        if (!allowed) return std::nullopt;
        if (*allowed) {
            includeValue(history.used, *value);
            return value;
        }
        includeValue(without, *value);
        if (alone) history.domain[*value / 64] &= ~(std::uint64_t{1} << (*value % 64));
    }
}

/// The sets of variables chosen in turn before the rest (18.5.9): each
/// randc variable and each size chosen first alone, the sizes in the order
/// that solve before gives them, then the levels of solve before but the last,
/// each variable as late as its orderings allow (a variable that must precede
/// no other is in the last level, the rest), in declaration order within a
/// level. None when the orderings are circular.
std::optional<std::vector<std::vector<std::uint32_t>>> orderedSets(const ConstraintProblem& p) {
    const auto count = static_cast<std::uint32_t>(p.variables.size());
    std::vector<std::vector<std::uint32_t>> sets;
    std::vector<bool> alone(count, false);
    for (std::uint32_t v = 0; v < count; ++v) {
        if (!p.variables[v].cycle && (!p.variables[v].sizeFirst || count == 1)) continue;
        sets.push_back({v});
        alone[v] = true;
    }
    // A variable's height: the longest chain of orderings from it on.
    std::vector<std::vector<std::uint32_t>> next(count);
    for (const auto& [first, after] : p.orders)
        if (first < count && after < count) next[first].push_back(after);
    std::vector<std::uint32_t> height(count, 0);
    std::vector<std::uint8_t> state(count, 0);  // Unvisited, open, done.
    for (std::uint32_t root = 0; root < count; ++root) {
        if (state[root] != 0) continue;
        std::vector<std::pair<std::uint32_t, std::size_t>> stack{{root, 0}};
        state[root] = 1;
        while (!stack.empty()) {
            const auto v = stack.back().first;
            const auto k = stack.back().second;
            if (k < next[v].size()) {
                ++stack.back().second;
                const auto w = next[v][k];
                if (state[w] == 1) return std::nullopt;
                if (state[w] == 0) {
                    state[w] = 1;
                    stack.emplace_back(w, 0);
                }
                continue;
            }
            for (const auto w : next[v])
                height[v] = std::max(height[v], height[w] + 1);
            state[v] = 2;
            stack.pop_back();
        }
    }
    std::vector<std::uint32_t> sizes;
    for (const auto& set : sets)
        if (!p.variables[set[0]].cycle) sizes.push_back(set[0]);
    std::ranges::stable_sort(sizes, std::ranges::greater{},
                             [&](std::uint32_t v) { return height[v]; });
    for (std::size_t at = 0; auto& set : sets)
        if (!p.variables[set[0]].cycle) set[0] = sizes[at++];
    const auto top = count == 0 ? 0 : *std::max_element(height.begin(), height.end());
    for (auto level = top; level > 0; --level) {
        std::vector<std::uint32_t> set;
        for (std::uint32_t v = 0; v < count; ++v)
            if (!alone[v] && height[v] == level) set.push_back(v);
        if (!set.empty()) sets.push_back(std::move(set));
    }
    return sets;
}

}  // namespace

std::optional<std::vector<std::uint64_t>> chooseExact(const ConstraintProblem& p, kernel::Rng& rng,
                                                      std::span<const std::uint64_t> offsets) {
    const std::uint64_t count = combinations(p);
    const auto decode = [&](std::uint64_t combination) {
        // Mixed radix: each variable takes as many values as it has, from
        // its offset on.
        std::vector<std::uint64_t> values(p.variables.size());
        for (std::size_t i = 0; i < p.variables.size(); ++i) {
            const auto& v = p.variables[i];
            const std::uint64_t radix = v.limit != 0    ? v.limit
                                        : v.width >= 64 ? 0
                                                        : std::uint64_t{1} << v.width;
            if (radix == 0) {
                values[i] = combination;
                combination = 0;
            } else {
                values[i] = combination % radix;
                combination /= radix;
            }
            if (i < offsets.size()) values[i] = (values[i] + offsets[i]) & mask(v.width);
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
    // The items in force: the hard ones and the soft ones kept.
    std::vector<bool> applies(p.items.size(), true);
    for (std::size_t s = 0; s < softs.size(); ++s)
        applies[softs[s]] = kept[s];
    // How many values of each dist range the combinations left hold.
    DistShares shares;
    {
        std::map<std::pair<std::uint32_t, std::size_t>, std::set<std::uint64_t>> held;
        for (const auto a : alive) {
            evaluate(p, decode(legal[a]), out);
            for (std::size_t i = 0; i < p.items.size(); ++i) {
                if (!applies[i]) continue;
                const auto dist = weighingDist(p, p.items[i].node, out);
                if (!dist) continue;
                distRanges(p, p.nodes[*dist], out,
                           [&](std::size_t range, std::uint64_t, std::uint64_t, std::uint64_t x) {
                               held[{*dist, range}].insert(x);
                           });
            }
        }
        for (const auto& [range, values] : held)
            shares[range] = values.size();
    }
    // The weight of each combination: the product of its dist items'.
    std::vector<double> weights(alive.size(), 1.0);
    for (std::size_t a = 0; a < alive.size(); ++a) {
        evaluate(p, decode(legal[alive[a]]), out);
        for (std::size_t i = 0; i < p.items.size(); ++i)
            if (applies[i]) weights[a] *= itemWeight(p, p.items[i].node, out, shares);
    }
    // solve before: each set's values together, every tuple that some
    // combination left has weighted alike but by the set's own dist
    // items; then a combination among those with the chosen values.
    std::vector<std::size_t> original;
    if (std::any_of(p.variables.begin(), p.variables.end(),
                    [](const auto& var) { return var.cycle != nullptr; }))
        original = alive;
    const auto sets = orderedSets(p);
    if (!sets) return std::nullopt;
    for (const auto& set : *sets) {
        const auto v = set.front();
        if (auto* cycle = set.size() == 1 ? p.variables[v].cycle : nullptr) {
            CycleMask domain(cycleWords(p.variables[v].width), 0), possible = domain;
            for (const auto i : original)
                includeValue(domain, decode(legal[i])[v]);
            for (const auto i : alive)
                includeValue(possible, decode(legal[i])[v]);
            const auto pick = chooseCyclic(*cycle, domain, possible, rng);
            std::vector<std::size_t> filtered;
            std::vector<double> filteredWeights;
            for (std::size_t a = 0; a < alive.size(); ++a)
                if (decode(legal[alive[a]])[v] == pick) {
                    filtered.push_back(alive[a]);
                    filteredWeights.push_back(weights[a]);
                }
            alive = std::move(filtered);
            weights = std::move(filteredWeights);
            continue;
        }
        const auto tupleOf = [&](std::size_t a) {
            const auto values = decode(legal[alive[a]]);
            std::vector<std::uint64_t> tuple;
            tuple.reserve(set.size());
            for (const auto x : set)
                tuple.push_back(values[x]);
            return tuple;
        };
        std::map<std::vector<std::uint64_t>, std::size_t> seen;
        std::vector<std::vector<std::uint64_t>> tuples;
        std::vector<double> tupleWeights;
        for (std::size_t a = 0; a < alive.size(); ++a) {
            auto tuple = tupleOf(a);
            if (!seen.try_emplace(tuple, tuples.size()).second) continue;
            // The set's own dist items: those whose subject is one of its
            // variables.
            evaluate(p, decode(legal[alive[a]]), out);
            double w = 1;
            for (std::size_t i = 0; i < p.items.size(); ++i) {
                const auto& n = p.nodes[p.items[i].node];
                if (!applies[i] || n.kind != Kind::Operation || n.op != CO::Dist) continue;
                const auto subject = distVariable(p, n);
                if (subject && std::find(set.begin(), set.end(), *subject) != set.end())
                    w *= distWeight(p, p.items[i].node, out, shares);
            }
            tuples.push_back(std::move(tuple));
            tupleWeights.push_back(w);
        }
        const auto chosen = tuples[chooseWeighted(rng, tupleWeights)];
        std::vector<std::size_t> nextAlive;
        std::vector<double> nextWeights;
        for (std::size_t a = 0; a < alive.size(); ++a)
            if (tupleOf(a) == chosen) {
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
    /// A dist row's subject held by its item at `place` (distHolds).
    sa::Term heldBy(std::uint32_t node, std::size_t place) { return heldBy(p_.nodes[node], place); }
    /// The variable from a to b in its own order: signed for a signed
    /// variable without a limit, unsigned otherwise.
    sa::Term within(std::uint32_t v, std::uint64_t a, std::uint64_t b) {
        const auto& var = p_.variables[v];
        const auto le = var.isSigned && var.limit == 0 ? sa::Operator::SignedLessEqual
                                                       : sa::Operator::UnsignedLessEqual;
        const auto low = s_.apply(le, std::array{s_.constant(var.width, a), variables_[v]});
        const auto high = s_.apply(le, std::array{variables_[v], s_.constant(var.width, b)});
        return s_.apply(sa::Operator::BoolAnd, std::array{low, high});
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
    /// The subject of an inside or dist row from operand k to operand k + 1,
    /// in the subject's order.
    sa::Term inRange(const ConstraintNode& n, std::size_t k) {
        const auto le = p_.nodes[n.operands[0]].isSigned ? sa::Operator::SignedLessEqual
                                                         : sa::Operator::UnsignedLessEqual;
        const auto x = terms_[n.operands[0]];
        return s_.apply(sa::Operator::BoolAnd,
                        std::array{s_.apply(le, std::array{terms_[n.operands[k]], x}),
                                   s_.apply(le, std::array{x, terms_[n.operands[k + 1]]})});
    }
    sa::Term heldBy(const ConstraintNode& n, std::size_t place) {
        if (!isDefault(n, place)) return inRange(n, 1 + 3 * place);
        const auto x = terms_[n.operands[0]];
        auto rest = s_.apply(sa::Operator::Equal, std::array{x, x});
        for (std::size_t at = 0; 3 * at + 3 < n.operands.size(); ++at)
            if (at != place)
                rest = s_.apply(sa::Operator::BoolAnd,
                                std::array{rest, s_.apply(sa::Operator::BoolNot,
                                                          std::array{inRange(n, 1 + 3 * at)})});
        return rest;
    }
    sa::Term range(const ConstraintNode& n, std::size_t step) {
        // inside and dist: the subject in one of the ranges (18.5.3, 18.5.4).
        const auto x = terms_[n.operands[0]];
        std::optional<sa::Term> any;
        for (std::size_t k = 1; k + step - 1 < n.operands.size(); k += step) {
            auto in = n.op == CO::Dist ? heldBy(n, (k - 1) / 3) : inRange(n, k);
            if (n.op == CO::Dist) {
                const auto weight = n.operands[k + 2];
                const auto positive =
                    s_.apply(sa::Operator::NotEqual,
                             std::array{terms_[weight], s_.constant(p_.nodes[weight].width, 0)});
                in = s_.apply(sa::Operator::BoolAnd, std::array{in, positive});
            }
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
            case CO::CheckedState: return a(0);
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
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (p.variables[v].limit != 0) s.require(terms.between(v, 0, p.variables[v].limit - 1));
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
    // The order: solve before's sets in turn, then the rest, each in
    // declaration order.
    const auto sets = orderedSets(p);
    if (!sets) return result;
    std::vector<std::uint32_t> order;
    for (const auto& set : *sets)
        order.insert(order.end(), set.begin(), set.end());
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (std::find(order.begin(), order.end(), v) == order.end()) order.push_back(v);
    result.values.assign(p.variables.size(), 0);
    for (const auto v : order) {
        const auto width = p.variables[v].width;
        const std::uint64_t top = mask(width);
        std::uint64_t lo = 0, hi = p.variables[v].limit != 0 ? p.variables[v].limit - 1 : top;
        if (auto* cycle = p.variables[v].cycle) {
            if (width > 8) {
                const auto x = searchCyclic(*cycle, width, chosen.empty(), rng, [&](auto value) {
                    return can(std::array{terms.between(v, value, value)});
                });
                if (!x) return result;
                result.values[v] = *x;
                chosen.push_back({terms.variable(v), *x});
                continue;
            }
            CycleMask domain(cycleWords(width), 0), possible = domain;
            for (std::uint64_t x = 0; x <= hi; ++x) {
                const std::array test{terms.between(v, x, x)};
                const auto legal = answer(s.check({}, test));
                if (!legal) return result;
                if (!*legal) continue;
                includeValue(domain, x);
                const auto allowed = chosen.empty() ? legal : can(test);
                if (!allowed) return result;
                if (*allowed) includeValue(possible, x);
            }
            if (possible == CycleMask(possible.size(), 0)) return result;
            const auto x = chooseCyclic(*cycle, domain, possible, rng);
            result.values[v] = x;
            chosen.push_back({terms.variable(v), x});
            continue;
        }
        // A dist item whose subject is the variable (through extensions):
        // one of its ranges by its whole weight, among those with a
        // completable value (18.5.3), then the variable within it.
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const auto& item = p.items[i];
            const auto& n = p.nodes[item.node];
            if ((item.soft && !kept[i]) || n.kind != Kind::Operation || n.op != CO::Dist ||
                distVariable(p, n) != v)
                continue;
            const auto& subject = p.nodes[n.operands[0]];
            std::vector<std::size_t> ranges;
            std::vector<double> weights;
            std::vector<std::uint64_t> values;
            evaluate(p, result.values, values);  // Constants of the ranges and weights.
            for (std::size_t k = 1, at = 0; k + 2 < n.operands.size(); k += 3, ++at) {
                const auto a = values[n.operands[k]], b = values[n.operands[k + 1]];
                if (less(b, a, subject.width, subject.isSigned)) continue;
                const auto ok = can(std::array{terms.heldBy(item.node, at)});
                if (!ok) return result;
                if (!*ok) continue;
                const double w = static_cast<double>(values[n.operands[k + 2]]);
                const double size = subject.isSigned
                                        ? static_cast<double>(signedValue(b, subject.width)) -
                                              static_cast<double>(signedValue(a, subject.width)) + 1
                                        : static_cast<double>(b - a) + 1;
                const bool perRange = at < n.spread.size() && n.spread[at] != 0;
                ranges.push_back(at);
                weights.push_back(perRange ? w : w * size);
            }
            if (!ranges.empty()) {
                const auto picked = ranges[chooseWeighted(rng, weights)];
                s.require(terms.heldBy(item.node, picked));
                // The variable's own unsigned order is the range's.
                if (subject.kind == Kind::Variable && !subject.isSigned) {
                    lo = values[n.operands[1 + 3 * picked]];
                    hi = values[n.operands[2 + 3 * picked]];
                }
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

NarrowedRanges narrowRanges(const ConstraintProblem& p, solver_adapter::Solver& solver,
                            std::uint64_t bound) {
    NarrowedRanges result;
    auto problem = solver.problem();
    if (!problem) return result;
    auto& s = *problem;
    Terms terms(p, s);
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (p.variables[v].limit != 0) s.require(terms.between(v, 0, p.variables[v].limit - 1));
    for (const auto& item : p.items)
        if (!item.soft) s.require(terms.condition(item.node));
    const auto answer = [&](sa::Answer a) {
        return a == sa::Answer::Unknown || s.failed() ? std::optional<bool>{}
                                                      : std::optional{a == sa::Answer::Satisfiable};
    };
    const auto first = answer(s.check({}, {}));
    if (!first) return result;
    if (!*first) {
        result.status = NarrowedRanges::Status::Contradiction;
        return result;
    }
    std::uint64_t product = 1;
    for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
        const auto& var = p.variables[v];
        // Keys in the variable's own order: a signed value with its sign
        // bit flipped.
        const std::uint64_t flip =
            var.isSigned && var.limit == 0 ? std::uint64_t{1} << (var.width - 1) : 0;
        const std::uint64_t top = var.limit != 0 ? var.limit - 1 : mask(var.width);
        std::optional<bool> failed;
        const auto exists = [&](std::uint64_t a, std::uint64_t b) {
            const auto found = answer(s.check({}, std::array{terms.within(v, a ^ flip, b ^ flip)}));
            if (!found) failed = true;
            return found.value_or(false);
        };
        // The least key that some legal combination has.
        std::uint64_t lo = 0, hi = top;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (exists(lo, mid))
                hi = mid;
            else
                lo = mid + 1;
            if (failed) return result;
        }
        const auto least = lo;
        // Passing the bound: some legal key at least the budget above it.
        const auto budget = bound / product;
        if (budget == 0 || (top - least >= budget && exists(least + budget, top))) {
            result.status = failed ? NarrowedRanges::Status::Unknown : NarrowedRanges::Status::Wide;
            return result;
        }
        if (failed) return result;
        // The greatest key, within the budget.
        hi = top - least >= budget ? least + budget - 1 : top;
        lo = least;
        while (lo < hi) {
            const auto mid = lo + (hi - lo + 1) / 2;
            if (exists(mid, hi))
                lo = mid;
            else
                hi = mid - 1;
            if (failed) return result;
        }
        result.least.push_back(least ^ flip);
        result.sizes.push_back(lo - least + 1);
        product *= lo - least + 1;
    }
    result.status = NarrowedRanges::Status::Narrowed;
    return result;
}

namespace {

// Compare the bound constraints of just this connected group (18.4.2).
// A length-prefixed encoding is exact and independent of addresses, word
// order and the numbering of variables and nodes in unrelated groups.
std::string cycleConstraints(const ConstraintProblem& p) {
    std::string description;
    const auto put = [&](std::uint64_t n) {
        while (n >= 128) {
            description.push_back(static_cast<char>((n & 127U) | 128U));
            n >>= 7;
        }
        description.push_back(static_cast<char>(n));
    };
    put(p.variables.size());
    for (const auto& v : p.variables) {
        put(v.width);
        put(v.isSigned);
        put(v.limit);
        put(v.sizeFirst);
        put(v.cycle != nullptr);
    }
    put(p.nodes.size());
    for (const auto& n : p.nodes) {
        put(static_cast<unsigned>(n.kind));
        put(n.width);
        put(n.isSigned);
        if (n.kind == Kind::Variable) {
            put(n.variable);
            put(n.fieldPath.size());
            for (const auto& field : n.fieldPath) {
                put(field.declaring.index());
                put(field.index);
            }
            put(n.element);
        } else if (n.kind == Kind::Constant) {
            put(n.value);
        } else {
            put(static_cast<unsigned>(n.op));
            // A call by its row: its number is one of this randomization.
            put(n.kind == Kind::Call ? n.element : n.index);
            put(n.operands.size());
            for (const auto operand : n.operands)
                put(operand);
            put(n.spread.size());
            for (const auto spread : n.spread)
                put(spread);
        }
    }
    // Soft priority is relative to the other soft items in this group.
    std::vector<std::uint64_t> ranks;
    for (const auto& item : p.items)
        if (item.soft) ranks.push_back(item.rank);
    std::ranges::sort(ranks);
    put(p.items.size());
    for (const auto& item : p.items) {
        put(item.node);
        put(item.soft);
        if (item.soft)
            put(static_cast<std::uint64_t>(std::ranges::lower_bound(ranks, item.rank) -
                                           ranks.begin()));
    }
    put(p.orders.size());
    for (const auto& [first, after] : p.orders) {
        put(first);
        put(after);
    }
    return description;
}

void bindCycle(CycleHistory& cycle, std::string_view description) {
    if (cycle.constraints == description) return;
    cycle.used.clear();
    cycle.domain.clear();
    cycle.constraints = description;
}

/// The part of a problem that some items and variables make: the nodes
/// they reach, in order, and the variables numbered anew.
struct Group {
    std::vector<std::uint32_t> variables;
    std::vector<std::size_t> items;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> orders;
};

ConstraintProblem part(const ConstraintProblem& p, const Group& g, std::vector<std::uint32_t>& node,
                       std::vector<std::uint32_t>& variable) {
    const auto& variables = g.variables;
    std::vector<std::uint32_t> reached;
    std::vector<std::uint32_t> todo;
    todo.reserve(g.items.size());
    for (const auto i : g.items)
        todo.push_back(p.items[i].node);
    while (!todo.empty()) {
        const auto n = todo.back();
        todo.pop_back();
        if (node[n] != sir::kNone) continue;
        node[n] = 0;
        reached.push_back(n);
        todo.insert(todo.end(), p.nodes[n].operands.begin(), p.nodes[n].operands.end());
    }
    std::sort(reached.begin(), reached.end());
    ConstraintProblem out;
    for (std::uint32_t k = 0; k < variables.size(); ++k) {
        variable[variables[k]] = k;
        out.variables.push_back(p.variables[variables[k]]);
    }
    for (const auto n : reached) {
        auto copy = p.nodes[n];
        if (copy.kind == Kind::Variable) copy.variable = variable[copy.variable];
        for (auto& o : copy.operands)
            o = node[o];
        node[n] = static_cast<std::uint32_t>(out.nodes.size());
        out.nodes.push_back(std::move(copy));
    }
    for (const auto i : g.items) {
        auto item = p.items[i];
        item.node = node[item.node];
        out.items.push_back(item);
    }
    for (const auto& [first, after] : g.orders)
        out.orders.emplace_back(variable[first], variable[after]);
    for (const auto n : reached)
        node[n] = sir::kNone;
    return out;
}

/// The variables each item reads, and groups of variables that items join:
/// independent groups are chosen apart, which keeps every legal combination
/// alike (K7), each exactly when it is small; variables no item reads are
/// drawn after them. An ordering between groups changes nothing (18.5.9);
/// within a group, it counts with those it implies through other groups.
struct Partition {
    std::vector<bool> read;
    std::vector<std::vector<std::uint32_t>> itemVariables;
    std::vector<Group> groups;
};

Partition partition(const ConstraintProblem& p) {
    std::vector<std::uint32_t> group(p.variables.size());
    for (std::uint32_t v = 0; v < group.size(); ++v)
        group[v] = v;
    const auto find = [&](std::uint32_t v) {
        while (group[v] != v)
            v = group[v] = group[group[v]];
        return v;
    };
    const auto join = [&](std::uint32_t a, std::uint32_t b) {
        a = find(a);
        b = find(b);
        if (a != b) group[std::max(a, b)] = std::min(a, b);
    };
    Partition result;
    auto& [read, itemVariables, groups] = result;
    read.assign(p.variables.size(), false);
    itemVariables.resize(p.items.size());
    std::vector<std::size_t> seen(p.nodes.size(), p.items.size());
    for (std::size_t i = 0; i < p.items.size(); ++i) {
        std::vector<std::uint32_t> todo{p.items[i].node};
        while (!todo.empty()) {
            const auto n = todo.back();
            todo.pop_back();
            if (seen[n] == i) continue;
            seen[n] = i;
            const auto& node = p.nodes[n];
            if (node.kind == Kind::Variable) itemVariables[i].push_back(node.variable);
            todo.insert(todo.end(), node.operands.begin(), node.operands.end());
        }
        for (const auto v : itemVariables[i]) {
            read[v] = true;
            join(itemVariables[i][0], v);
        }
    }
    groups.resize(p.variables.size());
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (read[v]) groups[find(v)].variables.push_back(v);
    for (std::size_t i = 0; i < p.items.size(); ++i)
        if (!itemVariables[i].empty()) groups[find(itemVariables[i][0])].items.push_back(i);
    {
        std::vector<std::vector<std::uint32_t>> next(p.variables.size());
        for (const auto& [first, after] : p.orders)
            next[first].push_back(after);
        std::vector<std::uint32_t> mark(p.variables.size(), sir::kNone);
        for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
            if (next[v].empty() || !read[v]) continue;
            std::vector<std::uint32_t> todo = next[v];
            while (!todo.empty()) {
                const auto w = todo.back();
                todo.pop_back();
                if (mark[w] == v) continue;
                mark[w] = v;
                if (read[w] && find(w) == find(v)) groups[find(v)].orders.emplace_back(v, w);
                todo.insert(todo.end(), next[w].begin(), next[w].end());
            }
        }
    }
    return result;
}

}  // namespace

void bindCycles(const ConstraintProblem& p, std::span<const std::optional<std::uint64_t>> given) {
    const auto open = [&](std::uint32_t v) {
        return p.variables[v].cycle != nullptr && (v >= given.size() || !given[v]);
    };
    const auto split = partition(p);
    std::vector<std::uint32_t> nodeNumbers(p.nodes.size(), sir::kNone);
    std::vector<std::uint32_t> variableNumbers(p.variables.size());
    for (const auto& g : split.groups) {
        if (std::ranges::none_of(g.variables, open)) continue;
        const auto description = cycleConstraints(part(p, g, nodeNumbers, variableNumbers));
        for (const auto v : g.variables)
            if (open(v)) bindCycle(*p.variables[v].cycle, description);
    }
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (!split.read[v] && open(v)) bindCycle(*p.variables[v].cycle, {});
}

Choice choose(const ConstraintProblem& p, kernel::Rng& rng, solver_adapter::Solver* solver,
              std::uint64_t exactCombinations) {
    if (!sir::validConstraintOrdering(p.variables.size(), p.orders))
        return {Choice::Status::CircularOrder, {}};
    const auto split = partition(p);
    const auto& [read, itemVariables, groups] = split;
    if (!p.cyclesBound) bindCycles(p);
    Choice result;
    // An item that reads no variable holds or not by itself.
    std::vector<std::uint64_t> values;
    {
        bool constantItems = false;
        for (std::size_t i = 0; i < p.items.size(); ++i)
            constantItems = constantItems || itemVariables[i].empty();
        if (constantItems) {
            evaluate(p, std::vector<std::uint64_t>(p.variables.size(), 0), values);
            for (std::size_t i = 0; i < p.items.size(); ++i)
                if (itemVariables[i].empty() && !p.items[i].soft &&
                    (values[p.items[i].node] & 1) == 0) {
                    result.status = Choice::Status::Contradiction;
                    return result;
                }
        }
    }
    result.values.assign(p.variables.size(), 0);
    std::vector<std::uint32_t> nodeNumbers(p.nodes.size(), sir::kNone);
    std::vector<std::uint32_t> variableNumbers(p.variables.size());
    for (const auto& g : groups) {
        const auto& members = g.variables;
        if (members.empty()) continue;
        const auto sub = part(p, g, nodeNumbers, variableNumbers);
        std::vector<std::uint64_t> chosen;
        if (combinations(sub) <= exactCombinations) {
            const auto exact = chooseExact(sub, rng);
            if (!exact) {
                result.status = Choice::Status::Contradiction;
                return result;
            }
            chosen = *exact;
        } else if (solver == nullptr) {
            result.status = Choice::Status::NoSolver;
            return result;
        } else {
            // Beyond the bound, the ranges the legal combinations span; the
            // exact choice over them when they are few enough (K7).
            const auto narrowed = narrowRanges(sub, *solver, exactCombinations);
            if (narrowed.status == NarrowedRanges::Status::Contradiction) {
                result.status = Choice::Status::Contradiction;
                return result;
            }
            if (narrowed.status == NarrowedRanges::Status::Unknown) {
                result.status = Choice::Status::Unknown;
                return result;
            }
            if (narrowed.status == NarrowedRanges::Status::Narrowed) {
                auto box = sub;
                for (std::size_t v = 0; v < box.variables.size(); ++v)
                    box.variables[v].limit = narrowed.sizes[v];
                const auto exact = chooseExact(box, rng, narrowed.least);
                if (!exact) {
                    result.status = Choice::Status::Contradiction;
                    return result;
                }
                for (std::size_t k = 0; k < members.size(); ++k)
                    result.values[members[k]] = (*exact)[k];
                continue;
            }
            auto solved = chooseWithSolver(sub, rng, *solver);
            if (solved.status != SolverChoice::Status::Chosen) {
                result.status = solved.status == SolverChoice::Status::Contradiction
                                    ? Choice::Status::Contradiction
                                    : Choice::Status::Unknown;
                return result;
            }
            chosen = std::move(solved.values);
        }
        for (std::size_t k = 0; k < members.size(); ++k)
            result.values[members[k]] = chosen[k];
    }
    for (std::uint32_t v = 0; v < p.variables.size(); ++v) {
        if (read[v]) continue;
        const auto& var = p.variables[v];
        if (var.cycle) {
            const auto all = allValues(var.width);
            result.values[v] = chooseCyclic(*var.cycle, all, all, rng);
            continue;
        }
        result.values[v] = var.limit != 0    ? uniformIndex(rng, var.limit)
                           : var.width >= 64 ? rng.next()
                                             : uniformIndex(rng, std::uint64_t{1} << var.width);
    }
    result.status = Choice::Status::Chosen;
    return result;
}

}  // namespace kirimasim::vm::detail
