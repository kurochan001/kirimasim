// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The evaluation of bound constraint rows and the exact choice of values
// (UNSPECIFIED_BEHAVIOR.md K7). The rows are two-state bit-vectors at
// their widths (18.3); division and remainder by zero follow SMT-LIB's
// bit-vectors, as the solver does (UNSPECIFIED_BEHAVIOR.md K8), so this
// evaluation and the solver agree.

#include "constraint_problem.h"
#include "constraint_bounds.h"
#include "kirimasim/sir/constraints.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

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

std::size_t selectedElement(const ConstraintNode& n, std::span<const std::uint64_t> values,
                            std::uint64_t subject) {
    const auto key = [&](std::size_t k) { return values[n.operands[1 + 2 * k]]; };
    std::size_t low = 0, high = (n.operands.size() - 1) / 2;
    if (n.index == 1 && subject >= key(0) && subject - key(0) < high)
        return static_cast<std::size_t>(subject - key(0));
    while (high - low > 1) {
        const auto middle = low + (high - low) / 2;
        (subject < key(middle) ? high : low) = middle;
    }
    return low;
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
            case CO::Select:
                if (n.operands.size() > 1) r = operand(2 + 2 * selectedElement(n, out, operand(0)));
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
        if (n.op == CO::BoolAnd || (n.op == CO::And && n.width == 1)) {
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

/// The weights of candidates, ready for a choice among them.
struct Weights {
    std::size_t count = 0;
    std::vector<double> each;  ///< Empty when they are all alike.
    /// Of each weight and those before it; empty when the choice is uniform.
    std::vector<double> sums;
};

Weights weigh(std::vector<double> each) {
    Weights w{.count = each.size(), .each = {}, .sums = {}};
    if (std::ranges::all_of(each, [&](double x) { return x == each[0]; })) return w;
    w.sums.reserve(each.size());
    double total = 0;
    for (const double x : each)
        w.sums.push_back(total += x);
    if (!(total > 0) || !std::isfinite(total)) w.sums.clear();
    w.each = std::move(each);
    return w;
}

/// A choice among weighted candidates: uniform when every weight is the
/// same, otherwise in proportion to the weights.
std::size_t chooseWeighted(kernel::Rng& rng, const Weights& w) {
    if (w.sums.empty()) return static_cast<std::size_t>(uniformIndex(rng, w.count));
    const double r = static_cast<double>(rng.next() >> 11) * 0x1.0p-53 * w.sums.back();
    const auto at = std::ranges::upper_bound(w.sums, r);
    if (at != w.sums.end()) return static_cast<std::size_t>(at - w.sums.begin());
    // Rounded up to the total: the last one that has a weight.
    auto last = w.each.size() - 1;
    while (last > 0 && w.each[last] <= 0)
        --last;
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

/// The rows of each combination in turn, the first variable's value changing
/// first: what reads no variable that changed keeps its value.
template <class Each>
void forCombinations(const ConstraintProblem& p, std::uint64_t count,
                     std::span<const std::uint64_t> offsets, Each&& each) {
    std::vector<std::uint64_t> values(p.variables.size(), 0), rows;
    const auto offset = [&](std::uint32_t v) { return v < offsets.size() ? offsets[v] : 0; };
    for (std::uint32_t v = 0; v < values.size(); ++v)
        values[v] = offset(v);
    evaluate(p, values, rows);
    // The variables with more than one value, and the rows that read one of
    // them up to each.
    struct Level {
        std::uint32_t variable = 0;
        std::uint64_t values = 0, at = 0;
        std::vector<std::uint32_t> rows;
    };
    std::vector<Level> levels;
    std::vector<std::uint32_t> level(p.variables.size(), sir::kNone);
    for (std::uint32_t v = 0; v < values.size(); ++v) {
        const auto& of = p.variables[v];
        const auto radix = of.limit != 0 ? of.limit : mask(of.width);  // Up to 2^64 - 1.
        if (radix == 1 && of.limit != 0) continue;
        level[v] = static_cast<std::uint32_t>(levels.size());
        levels.push_back({v, of.limit != 0 || of.width >= 64 ? radix : radix + 1, 0, {}});
    }
    std::vector<std::uint32_t> lowest(p.nodes.size(), sir::kNone);
    for (std::uint32_t i = 0; i < p.nodes.size(); ++i) {
        const auto& n = p.nodes[i];
        if (n.kind == Kind::Variable) lowest[i] = level[n.variable];
        for (const auto operand : n.operands)
            lowest[i] = std::min(lowest[i], lowest[operand]);
        for (auto k = lowest[i]; k < levels.size(); ++k)
            levels[k].rows.push_back(i);
    }
    for (std::uint64_t c = 0;;) {
        each(c, rows);
        if (++c >= count) return;
        std::size_t k = 0;
        for (; ++levels[k].at == levels[k].values; ++k)
            levels[k].at = 0;
        for (std::size_t to = 0; to <= k; ++to) {
            const auto v = levels[to].variable;
            values[v] = (offset(v) + levels[to].at) & mask(p.variables[v].width);
        }
        for (const auto i : levels[k].rows)
            rows[i] = p.nodes[i].kind == Kind::Variable
                          ? values[p.nodes[i].variable] & mask(p.nodes[i].width)
                          : evaluateNode(p, i, rows);
    }
}

/// Adds a number, with its length: seven bits to a byte.
void putNumber(std::string& description, std::uint64_t n) {
    while (n >= 128) {
        description.push_back(static_cast<char>((n & 127U) | 128U));
        n >>= 7;
    }
    description.push_back(static_cast<char>(n));
}

/// The bound constraints of a problem, to compare them: those of just one
/// connected group (18.4.2). A length-prefixed encoding is exact and
/// independent of addresses, word order and the numbering of variables and
/// nodes in unrelated groups.
std::string describe(const ConstraintProblem& p) {
    std::string description;
    const auto put = [&](std::uint64_t n) { putNumber(description, n); };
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
}  // namespace

namespace {
/// The tuples of values that some variables have together in combinations.
struct Tuples {
    std::vector<std::uint32_t> of;  ///< The tuple of each combination.
    Weights weights;                ///< Of the tuples, in the order they come.
};
}  // namespace

struct ExactLists::List {
    std::vector<std::uint64_t> combinations;  ///< The legal ones that meet the soft items kept.
    Weights weights;            ///< Of the combinations: the products of their dist items.
    std::vector<bool> applies;  ///< The items in force: the hard ones and the soft ones kept.
    DistShares shares;
    /// What the variables chosen first divide the combinations into, unless
    /// a permutation chooses.
    std::unique_ptr<Tuples> first;
};

namespace {
/// The variables' values in a combination, in mixed radix: each variable
/// takes as many values as it has, from its offset on.
void decode(const ConstraintProblem& p, std::span<const std::uint64_t> offsets,
            std::uint64_t combination, std::vector<std::uint64_t>& values) {
    values.resize(p.variables.size());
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
}

/// The legal combinations with their weights: all that the choice needs to
/// know of the constraints, which no random number and no permutation changes.
ExactLists::List listExact(const ConstraintProblem& p, std::span<const std::uint64_t> offsets) {
    ExactLists::List list;
    // The legal combinations, with the truth of every soft item.
    std::vector<std::size_t> softs;
    for (std::size_t i = 0; i < p.items.size(); ++i)
        if (p.items[i].soft) softs.push_back(i);
    std::stable_sort(softs.begin(), softs.end(), [&](std::size_t a, std::size_t b) {
        return p.items[a].rank > p.items[b].rank;
    });
    auto& legal = list.combinations;
    std::vector<std::vector<bool>> softTruth;
    forCombinations(p, combinations(p), offsets,
                    [&](std::uint64_t c, const std::vector<std::uint64_t>& rows) {
                        for (const auto& item : p.items)
                            if (!item.soft && (rows[item.node] & 1) == 0) return;
                        legal.push_back(c);
                        if (softs.empty()) return;
                        std::vector<bool> truth(softs.size());
                        for (std::size_t s = 0; s < softs.size(); ++s)
                            truth[s] = (rows[p.items[softs[s]].node] & 1) != 0;
                        softTruth.push_back(std::move(truth));
                    });
    list.applies.assign(p.items.size(), true);
    if (legal.empty()) return list;
    // Soft items from the highest rank down, each kept while some legal
    // combination still meets it with those kept (18.5.13).
    std::vector<std::size_t> alive(softs.empty() ? 0 : legal.size());
    for (std::size_t i = 0; i < alive.size(); ++i)
        alive[i] = i;
    for (std::size_t s = 0; s < softs.size(); ++s) {
        std::vector<std::size_t> next;
        for (const auto i : alive)
            if (softTruth[i][s]) next.push_back(i);
        list.applies[softs[s]] = !next.empty();
        if (!next.empty()) alive = std::move(next);
    }
    if (!softs.empty() && alive.size() < legal.size()) {
        std::vector<std::uint64_t> met;
        met.reserve(alive.size());
        for (const auto i : alive)
            met.push_back(legal[i]);
        legal = std::move(met);
    }
    // How many values of each dist range the combinations left hold.
    list.weights.count = legal.size();
    std::vector<std::uint64_t> values, out;
    if (std::ranges::any_of(
            p.nodes, [](const auto& n) { return n.kind == Kind::Operation && n.op == CO::Dist; })) {
        std::map<std::pair<std::uint32_t, std::size_t>, std::set<std::uint64_t>> held;
        for (const auto c : legal) {
            decode(p, offsets, c, values);
            evaluate(p, values, out);
            for (std::size_t i = 0; i < p.items.size(); ++i) {
                if (!list.applies[i]) continue;
                const auto dist = weighingDist(p, p.items[i].node, out);
                if (!dist) continue;
                distRanges(p, p.nodes[*dist], out,
                           [&](std::size_t range, std::uint64_t, std::uint64_t, std::uint64_t x) {
                               held[{*dist, range}].insert(x);
                           });
            }
        }
        for (const auto& [range, of] : held)
            list.shares[range] = of.size();
        // The weight of each combination: the product of its dist items'.
        std::vector<double> weights(legal.size(), 1.0);
        for (std::size_t a = 0; a < legal.size(); ++a) {
            decode(p, offsets, legal[a], values);
            evaluate(p, values, out);
            for (std::size_t i = 0; i < p.items.size(); ++i)
                if (list.applies[i]) weights[a] *= itemWeight(p, p.items[i].node, out, list.shares);
        }
        list.weights = weigh(std::move(weights));
    }
    return list;
}

/// solve before: a set's values together, every tuple that some combination
/// left has weighted alike but by the set's own dist items.
Tuples tuplesOf(const ConstraintProblem& p, std::span<const std::uint64_t> offsets,
                const std::vector<std::uint32_t>& set, std::span<const std::uint64_t> left,
                const ExactLists::List& list) {
    Tuples tuples;
    std::map<std::vector<std::uint64_t>, std::uint32_t> seen;
    std::vector<double> weights;
    std::vector<std::uint64_t> values, out, tuple(set.size());
    tuples.of.reserve(left.size());
    for (const auto c : left) {
        decode(p, offsets, c, values);
        for (std::size_t k = 0; k < set.size(); ++k)
            tuple[k] = values[set[k]];
        const auto [at, isNew] =
            seen.try_emplace(tuple, static_cast<std::uint32_t>(weights.size()));
        tuples.of.push_back(at->second);
        if (!isNew) continue;
        // The set's own dist items: those whose subject is one of its
        // variables.
        evaluate(p, values, out);
        double w = 1;
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const auto& n = p.nodes[p.items[i].node];
            if (!list.applies[i] || n.kind != Kind::Operation || n.op != CO::Dist) continue;
            const auto subject = distVariable(p, n);
            if (subject && std::find(set.begin(), set.end(), *subject) != set.end())
                w *= distWeight(p, p.items[i].node, out, list.shares);
        }
        weights.push_back(w);
    }
    tuples.weights = weigh(std::move(weights));
    return tuples;
}

/// The choice from a list: the sets that are chosen first one after the
/// other, then a combination among those with the chosen values.
std::optional<std::vector<std::uint64_t>> chooseListed(const ConstraintProblem& p, kernel::Rng& rng,
                                                       std::span<const std::uint64_t> offsets,
                                                       ExactLists::List& list) {
    if (list.combinations.empty()) return std::nullopt;
    const auto sets = orderedSets(p);
    if (!sets) return std::nullopt;
    std::span<const std::uint64_t> left = list.combinations;
    const auto* weights = &list.weights;
    // What the sets chosen so far leave.
    std::vector<std::uint64_t> kept, values;
    Weights keptWeights;
    const auto keep = [&](auto&& holds) {
        std::vector<std::uint64_t> next;
        std::vector<double> each;
        for (std::size_t a = 0; a < left.size(); ++a) {
            if (!holds(a)) continue;
            next.push_back(left[a]);
            if (!weights->each.empty()) each.push_back(weights->each[a]);
        }
        const auto count = next.size();
        kept = std::move(next);
        keptWeights = weigh(std::move(each));
        keptWeights.count = count;
        left = kept;
        weights = &keptWeights;
    };
    const auto valueOf = [&](std::uint64_t combination, std::uint32_t v) {
        decode(p, offsets, combination, values);
        return values[v];
    };
    for (std::size_t s = 0; s < sets->size(); ++s) {
        const auto& set = (*sets)[s];
        const auto v = set.front();
        if (auto* cycle = set.size() == 1 ? p.variables[v].cycle : nullptr) {
            CycleMask domain(cycleWords(p.variables[v].width), 0), possible = domain;
            for (const auto c : list.combinations)
                includeValue(domain, valueOf(c, v));
            for (const auto c : left)
                includeValue(possible, valueOf(c, v));
            const auto pick = chooseCyclic(*cycle, domain, possible, rng);
            keep([&](std::size_t a) { return valueOf(left[a], v) == pick; });
            continue;
        }
        std::unique_ptr<Tuples> later;
        auto& made = s == 0 ? list.first : later;
        if (!made) made = std::make_unique<Tuples>(tuplesOf(p, offsets, set, left, list));
        const auto& tuples = *made;
        const auto chosen = chooseWeighted(rng, tuples.weights);
        keep([&](std::size_t a) { return tuples.of[a] == chosen; });
    }
    decode(p, offsets, left[chooseWeighted(rng, *weights)], values);
    return values;
}
}  // namespace

ExactLists::ExactLists() = default;
ExactLists::~ExactLists() = default;

ExactLists::List* ExactLists::find(std::string_view key) {
    const auto at = std::ranges::find(entries_, key, &Entry::key);
    if (at == entries_.end()) return nullptr;
    // The one used last stands at the end.
    std::rotate(at, at + 1, entries_.end());
    return entries_.back().list.get();
}

ExactLists::List& ExactLists::keep(std::string key, List list) {
    // With the place of a tuple for each combination, which may come later.
    const auto words = key.size() / sizeof(std::uint64_t) + 2 * list.combinations.size() +
                       list.weights.each.size() + list.weights.sums.size();
    words_ += words;
    entries_.push_back({std::move(key), std::make_unique<List>(std::move(list)), words});
    while (entries_.size() > 1 && (words_ > kWords || entries_.size() > kMost)) {
        words_ -= entries_.front().words;
        entries_.erase(entries_.begin());
    }
    return *entries_.back().list;
}

std::optional<std::vector<std::uint64_t>> chooseExact(const ConstraintProblem& p, kernel::Rng& rng,
                                                      std::span<const std::uint64_t> offsets,
                                                      ExactLists* lists) {
    if (lists == nullptr || combinations(p) < ExactLists::kLeast) {
        auto list = listExact(p, offsets);
        return chooseListed(p, rng, offsets, list);
    }
    auto key = describe(p);
    for (const auto offset : offsets)
        putNumber(key, offset);
    auto* list = lists->find(key);
    if (list == nullptr) list = &lists->keep(std::move(key), listExact(p, offsets));
    return chooseListed(p, rng, offsets, *list);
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
    /// The variable from a to b, in signed or unsigned order.
    sa::Term between(std::uint32_t v, std::uint64_t a, std::uint64_t b, bool isSigned) {
        const auto width = p_.variables[v].width;
        const auto le = isSigned ? sa::Operator::SignedLessEqual : sa::Operator::UnsignedLessEqual;
        const auto low = s_.apply(le, std::array{s_.constant(width, a), variables_[v]});
        const auto high = s_.apply(le, std::array{variables_[v], s_.constant(width, b)});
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
    /// The element that a Select gives of those from `from` up to `to`
    /// (selectedElement), found by halves.
    sa::Term selected(const ConstraintNode& n, std::size_t from, std::size_t to) {
        if (to - from == 1) return terms_[n.operands[2 + 2 * from]];
        const auto middle = from + (to - from) / 2;
        const auto below =
            s_.apply(sa::Operator::UnsignedLess,
                     std::array{terms_[n.operands[0]], terms_[n.operands[1 + 2 * middle]]});
        return s_.apply(sa::Operator::IfThenElse,
                        std::array{below, selected(n, from, middle), selected(n, middle, to)});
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
            case CO::Select:
                return n.operands.size() > 1 ? selected(n, 0, (n.operands.size() - 1) / 2)
                                             : s_.constant(n.width, 0);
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

/// Whether a choice can be completed: whether a combination exists that meets
/// the hard items, what was required since, the values chosen so far and one
/// condition more. A combination that is known answers for itself, and so does
/// one that differs from it in the variable that the condition is about, as
/// evaluate() counts it. Only what these do not show is asked of the solver,
/// whose answer gives a new combination. The answers are the solver's own.
class Completions {
public:
    /// A variable from lo to hi in the order of value ^ flip, all of them
    /// values that it can have.
    struct Range {
        std::uint32_t variable = 0;
        std::uint64_t lo = 0, hi = 0, flip = 0;
    };
    using Held = HeldItem;
    /// The item of a row that holds.
    struct Row {
        std::uint32_t node = 0;
    };
    using Condition = std::variant<std::monostate, Range, Held, Row>;

    /// `bounds` are those of the hard items.
    Completions(const ConstraintProblem& p, sa::Solver* solver, const ConstraintReaders& readers,
                const ConstraintBounds& bounds)
        : p_(p), solver_(solver), readers_(readers), all_(bounds), here_(bounds) {}

    /// Nothing when the solver gave up.
    std::optional<bool> can(const Condition& c) { return exists(c, chosen_, here_); }
    /// The same without the values chosen so far.
    std::optional<bool> legal(const Condition& c = {}) { return exists(c, {}, all_); }
    void require(const Condition& c) {
        std::erase_if(known_, [&](const Known& k) { return !holds(k, c); });
        required_.push_back(c);
        hold(all_, c);
        hold(here_, c);
        if (asked_) asked_->problem->require(term(*asked_, c));
    }
    void choose(std::uint32_t variable, std::uint64_t value) {
        std::erase_if(known_, [&](const Known& k) { return k.values[variable] != value; });
        chosen_.push_back({variable, value});
        here_.restrict(variable, {value, value});
    }
    bool nothingChosen() const { return chosen_.empty(); }

private:
    struct Known {
        std::vector<std::uint64_t> values;  ///< Of the variables.
        std::vector<std::uint64_t> nodes;
    };
    struct Chosen {
        std::uint32_t variable = 0;
        std::uint64_t value = 0;
    };
    struct Asked {
        std::unique_ptr<sa::BitVectorProblem> problem;
        Terms terms;
    };
    static constexpr std::size_t kKept = 16;
    static constexpr std::size_t kGuessed = 4;  ///< So many are changed for a guess.
    /// Up to this, counting with ranges costs less than a question.
    static constexpr std::size_t kQuickWork = 100'000;

    static void hold(ConstraintBounds& bounds, const Condition& c) {
        if (const auto* range = std::get_if<Range>(&c))
            bounds.restrict(range->variable, {range->lo ^ range->flip, range->hi ^ range->flip});
        if (const auto* held = std::get_if<Held>(&c)) bounds.require(*held);
        if (const auto* row = std::get_if<Row>(&c)) bounds.require(row->node);
    }

    std::optional<bool> exists(const Condition& c, std::span<const Chosen> chosen,
                               ConstraintBounds& bounds) {
        if (std::ranges::any_of(known_, [&](const Known& k) { return holds(k, c); })) return true;
        if (const auto* range = std::get_if<Range>(&c);
            range != nullptr &&
            !bounds.possible(range->variable, {range->lo ^ range->flip, range->hi ^ range->flip}))
            return false;
        if (guess(c)) return true;
        if (readers_.work() <= kQuickWork) {
            auto left = bounds;
            hold(left, c);
            if (!left.shrink()) return false;
            if (const auto found = tryAll(c, left)) return found;
            if (adapt(c, std::move(left))) return true;
        }
        return ask(c, chosen);
    }

    bool holds(const Known& k, const Condition& c) const {
        if (const auto* range = std::get_if<Range>(&c)) {
            const auto key = k.values[range->variable] ^ range->flip;
            return key >= range->lo && key <= range->hi;
        }
        if (const auto* held = std::get_if<Held>(&c))
            return distHolds(p_, p_.nodes[held->node], held->place, k.nodes);
        if (const auto* row = std::get_if<Row>(&c)) return k.nodes[row->node] == 1;
        return true;
    }

    /// Whether values that the variables can have meet all that is required
    /// and the condition; then they are known.
    bool learn(std::vector<std::uint64_t> values, const Condition& c = {}) {
        Known k{std::move(values), {}};
        evaluate(p_, k.values, k.nodes);
        for (const auto& item : p_.items)
            if (!item.soft && k.nodes[item.node] != 1) return false;
        if (!holds(k, c) ||
            !std::ranges::all_of(required_, [&](const Condition& of) { return holds(k, of); }))
            return false;
        // What was found without the choices may not meet them.
        if (std::ranges::all_of(
                chosen_, [&](const Chosen& of) { return k.values[of.variable] == of.value; }))
            keep(std::move(k));
        return true;
    }

    /// Whether a known combination with another value of the variable meets
    /// all that is required and the condition; then it is known.
    bool change(Known& of, const Range& range, std::uint64_t key) {
        const auto v = range.variable;
        const auto value = (key ^ range.flip) & mask(p_.variables[v].width);
        // In place, and back again: a copy of all rows costs more.
        const auto& rows = readers_.of(v);
        const auto old = std::exchange(of.values[v], value);
        saved_.clear();
        for (const auto row : rows) {
            saved_.push_back(of.nodes[row]);
            of.nodes[row] =
                p_.nodes[row].kind == Kind::Variable ? value : evaluateNode(p_, row, of.nodes);
        }
        const bool solves =
            std::ranges::all_of(itemsOf(v),
                                [&](auto i) { return of.nodes[p_.items[i].node] == 1; }) &&
            std::ranges::all_of(required_, [&](const Condition& c) { return holds(of, c); });
        auto found = solves ? std::optional{of} : std::nullopt;
        of.values[v] = old;
        for (std::size_t k = 0; k < rows.size(); ++k)
            of.nodes[rows[k]] = saved_[k];
        if (found) keep(std::move(*found));
        return solves;
    }
    /// The hard items that read a variable.
    const std::vector<std::size_t>& itemsOf(std::uint32_t v) {
        if (itemsOf_.empty()) {
            itemsOf_.resize(p_.variables.size());
            for (std::uint32_t of = 0; of < itemsOf_.size(); ++of)
                for (std::size_t i = 0; i < p_.items.size(); ++i)
                    if (!p_.items[i].soft &&
                        std::ranges::binary_search(readers_.of(of), p_.items[i].node))
                        itemsOf_[of].push_back(i);
        }
        return itemsOf_[v];
    }
    void keep(Known k) {
        if (known_.size() == kKept) known_.erase(known_.begin());
        known_.push_back(std::move(k));
    }

    bool guess(const Condition& c) {
        if (std::holds_alternative<std::monostate>(c))
            return learn(std::vector<std::uint64_t>(p_.variables.size(), 0));
        const auto* range = std::get_if<Range>(&c);
        if (range == nullptr) return false;
        // What is known has the values chosen so far, which stay.
        for (const auto& of : chosen_)
            if (of.variable == range->variable) return false;
        const auto last = range->hi - range->lo;
        for (std::size_t back = 1; back <= std::min(known_.size(), kGuessed); ++back) {
            auto& from = known_[known_.size() - back];
            // The value as far from the first one, modulo the range's size:
            // of a half, the one with the same bits below.
            const auto away = (from.values[range->variable] ^ range->flip) - range->lo;
            for (const auto key :
                 {range->lo + (last == ~std::uint64_t{0} ? away : away % (last + 1)), range->lo,
                  range->hi})
                if (change(from, *range, key)) return true;
        }
        return false;
    }

    /// A known combination, or the first one that `left` leaves, whose
    /// variables move as little as the ranges ask for once the condition
    /// holds: those that a sum or an order ties together give way one after
    /// the other.
    bool adapt(const Condition& c, ConstraintBounds left) {
        std::vector<std::uint64_t> values;
        std::uint64_t moved = 0;
        for (std::uint32_t v = 0; v < p_.variables.size(); ++v) {
            const auto& keys = left.keys(v);
            if (keys.lo == keys.hi) {
                values.push_back(keys.lo ^ keys.flip);
                continue;
            }
            const auto key =
                known_.empty() ? keys.lo
                               : std::clamp(known_.back().values[v] ^ keys.flip, keys.lo, keys.hi);
            const auto fits = [&](std::uint64_t of) {
                return left.possible(v, {of ^ keys.flip, of ^ keys.flip});
            };
            bool found = fits(key);
            auto place = key;
            const auto take = [&](std::uint64_t of) {
                found = fits(of);
                if (found) place = of;
            };
            const auto near = [&](std::uint64_t step) {
                if (!found && keys.hi - key >= step) take(key + step);
                if (!found && key - keys.lo >= step) take(key - step);
            };
            // As far as the variable before it moved, or one more; then each
            // place near it, and some further away.
            if (!found && moved != 0) near(moved);
            if (!found) near(moved + 1);
            for (std::uint64_t step = 1; !found && step <= keys.hi - keys.lo;
                 step += step < 64 ? 1 : step) {
                near(step);
                if (step > (keys.hi - keys.lo) / 2) break;
            }
            if (!found) {
                if (!left.shrink(v)) return false;
                place = std::clamp(key, keys.lo, keys.hi);
            }
            if (place != key) moved = std::max(place, key) - std::min(place, key);
            values.push_back(place ^ keys.flip);
            left.restrict(v, {values[v], values[v]});
        }
        return learn(std::move(values), c);
    }

    /// The answer from the combinations of the values that `left` leaves the
    /// variables: from the first and the last one, or from all of them when
    /// they are few; otherwise nothing.
    std::optional<bool> tryAll(const Condition& c, const ConstraintBounds& left) {
        // As much work as a question at most.
        const auto most = std::clamp<std::uint64_t>(50'000 / (p_.nodes.size() + 1), 1, 256);
        std::vector<std::uint64_t> first, last;
        std::uint64_t all = 1;
        for (std::uint32_t v = 0; v < p_.variables.size(); ++v) {
            const auto& keys = left.keys(v);
            first.push_back(keys.lo ^ keys.flip);
            last.push_back(keys.hi ^ keys.flip);
            all = keys.hi - keys.lo >= most || all > most ? most + 1 : all * keys.size();
        }
        if (learn(std::move(first), c) || learn(std::move(last), c)) return true;
        if (all > most) return {};
        for (std::uint64_t at = 1; at + 1 < all; ++at) {
            std::vector<std::uint64_t> values;
            auto rest = at;
            for (std::uint32_t v = 0; v < p_.variables.size(); ++v) {
                const auto& keys = left.keys(v);
                values.push_back((keys.lo + rest % keys.size()) ^ keys.flip);
                rest /= keys.size();
            }
            if (learn(std::move(values), c)) return true;
        }
        return false;
    }

    std::optional<bool> ask(const Condition& c, std::span<const Chosen> chosen) {
        if (!asked_) make();
        if (!asked_) return {};
        auto& [problem, terms] = *asked_;
        std::vector<sa::Assignment> given;
        given.reserve(chosen.size());
        for (const auto& of : chosen)
            given.push_back({terms.variable(of.variable), of.value});
        std::vector<sa::Term> conditions;
        if (!std::holds_alternative<std::monostate>(c)) conditions.push_back(term(*asked_, c));
        const auto answer = problem->check(given, conditions);
        if (answer == sa::Answer::Unknown || problem->failed()) return {};
        if (answer == sa::Answer::Unsatisfiable) return false;
        std::vector<std::uint64_t> values(p_.variables.size());
        for (std::uint32_t v = 0; v < p_.variables.size(); ++v)
            values[v] = problem->value(terms.variable(v)).value_or(0);
        learn(std::move(values));
        return true;
    }

    /// The solver's form of the problem, with all that is required so far.
    void make() {
        auto problem = solver_ != nullptr ? solver_->problem() : nullptr;
        if (!problem) return;
        Terms terms(p_, *problem);
        asked_ = std::make_unique<Asked>(std::move(problem), std::move(terms));
        for (std::uint32_t v = 0; v < p_.variables.size(); ++v)
            if (p_.variables[v].limit != 0)
                asked_->problem->require(term(*asked_, Range{v, 0, p_.variables[v].limit - 1, 0}));
        for (const auto& item : p_.items)
            if (!item.soft) asked_->problem->require(asked_->terms.condition(item.node));
        for (const auto& c : required_)
            asked_->problem->require(term(*asked_, c));
    }

    static sa::Term term(Asked& of, const Condition& c) {
        if (const auto* range = std::get_if<Range>(&c))
            return of.terms.between(range->variable, range->lo ^ range->flip,
                                    range->hi ^ range->flip, range->flip != 0);
        if (const auto* held = std::get_if<Held>(&c))
            return of.terms.heldBy(held->node, held->place);
        return of.terms.condition(std::get<Row>(c).node);
    }

    const ConstraintProblem& p_;
    sa::Solver* solver_;
    const ConstraintReaders& readers_;
    ConstraintBounds all_;          ///< Without the values chosen so far.
    ConstraintBounds here_;         ///< With them.
    std::unique_ptr<Asked> asked_;  ///< None before the first question to the solver.
    std::vector<Known> known_;
    std::vector<std::uint64_t> saved_;
    std::vector<std::vector<std::size_t>> itemsOf_;
    std::vector<Condition> required_;
    std::vector<Chosen> chosen_;
};

SolverChoice chooseCompletable(const ConstraintProblem& p, kernel::Rng& rng, Completions& s) {
    using Range = Completions::Range;
    SolverChoice result;
    const auto first = s.legal();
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
        const Completions::Row holds{p.items[i].node};
        const auto ok = s.can(holds);
        if (!ok) return result;
        if (*ok) {
            s.require(holds);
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
                const auto x = searchCyclic(*cycle, width, s.nothingChosen(), rng, [&](auto value) {
                    return s.can(Range{v, value, value});
                });
                if (!x) return result;
                result.values[v] = *x;
                s.choose(v, *x);
                continue;
            }
            CycleMask domain(cycleWords(width), 0), possible = domain;
            for (std::uint64_t x = 0; x <= hi; ++x) {
                const auto legal = s.legal(Range{v, x, x});
                if (!legal) return result;
                if (!*legal) continue;
                includeValue(domain, x);
                const auto allowed = s.nothingChosen() ? legal : s.can(Range{v, x, x});
                if (!allowed) return result;
                if (*allowed) includeValue(possible, x);
            }
            if (possible == CycleMask(possible.size(), 0)) return result;
            const auto x = chooseCyclic(*cycle, domain, possible, rng);
            result.values[v] = x;
            s.choose(v, x);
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
                const auto ok = s.can(Completions::Held{item.node, at});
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
                const auto picked = ranges[chooseWeighted(rng, weigh(std::move(weights)))];
                s.require(Completions::Held{item.node, picked});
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
        const auto exists = [&](std::uint64_t a, std::uint64_t b) { return s.can(Range{v, a, b}); };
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
        result.values[v] = lo;
        s.choose(v, lo);
    }
    result.status = SolverChoice::Status::Chosen;
    return result;
}

NarrowedRanges narrow(const ConstraintProblem& p, Completions& s, std::uint64_t bound) {
    NarrowedRanges result;
    const auto first = s.legal();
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
            const auto found = s.can(Completions::Range{v, a, b, flip});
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
}  // namespace

SolverChoice chooseWithSolver(const ConstraintProblem& p, kernel::Rng& rng,
                              solver_adapter::Solver& solver) {
    const ConstraintReaders readers(p);
    ConstraintBounds bounds(p, readers);
    if (!bounds.shrink()) return {SolverChoice::Status::Contradiction, {}};
    Completions s(p, &solver, readers, bounds);
    return chooseCompletable(p, rng, s);
}

NarrowedRanges narrowRanges(const ConstraintProblem& p, solver_adapter::Solver& solver,
                            std::uint64_t bound) {
    const ConstraintReaders readers(p);
    ConstraintBounds bounds(p, readers);
    if (!bounds.shrink()) return {NarrowedRanges::Status::Contradiction, {}, {}};
    Completions s(p, &solver, readers, bounds);
    return narrow(p, s, bound);
}

namespace {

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

/// Fewer combinations than this are tried at once.
constexpr std::uint64_t kQuickCombinations = 64;

/// How many combinations the bounds leave, at most 2^64 - 1.
std::uint64_t boxed(const ConstraintProblem& p, const ConstraintBounds& bounds) {
    auto box = p;
    for (std::uint32_t v = 0; v < box.variables.size(); ++v)
        box.variables[v].limit = bounds.keys(v).size();
    return combinations(box);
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
        const auto description = describe(part(p, g, nodeNumbers, variableNumbers));
        for (const auto v : g.variables)
            if (open(v)) bindCycle(*p.variables[v].cycle, description);
    }
    for (std::uint32_t v = 0; v < p.variables.size(); ++v)
        if (!split.read[v] && open(v)) bindCycle(*p.variables[v].cycle, {});
}

Choice choose(const ConstraintProblem& p, kernel::Rng& rng, solver_adapter::Solver* solver,
              std::uint64_t exactCombinations, ExactLists* lists) {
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
        const auto all = combinations(sub);
        const ConstraintReaders readers(sub);
        ConstraintBounds bounds(sub, readers);
        if (all > kQuickCombinations && !bounds.shrink()) {
            result.status = Choice::Status::Contradiction;
            return result;
        }
        // The exact choice over what the bounds leave: the same combinations
        // in the same order, and so the same choice.
        if (all <= exactCombinations || boxed(sub, bounds) <= exactCombinations) {
            auto box = sub;
            std::vector<std::uint64_t> least(box.variables.size(), 0);
            for (std::uint32_t v = 0; v < box.variables.size(); ++v) {
                const auto& keys = bounds.keys(v);
                const auto lo = keys.lo ^ keys.flip, hi = keys.hi ^ keys.flip;
                // Within the bound values are counted from 0 on, also those
                // of a signed variable.
                if ((all <= exactCombinations && lo > hi) || keys.size() == 0) continue;
                least[v] = lo;
                box.variables[v].limit = keys.size();
            }
            const auto exact = chooseExact(box, rng, least, lists);
            if (!exact) {
                result.status = Choice::Status::Contradiction;
                return result;
            }
            chosen = *exact;
        } else {
            // Beyond the bound, the ranges the legal combinations span; the
            // exact choice over them when they are few enough (K7).
            const auto unknown =
                solver == nullptr ? Choice::Status::NoSolver : Choice::Status::Unknown;
            Completions completions(sub, solver, readers, bounds);
            const auto narrowed = narrow(sub, completions, exactCombinations);
            if (narrowed.status == NarrowedRanges::Status::Contradiction) {
                result.status = Choice::Status::Contradiction;
                return result;
            }
            if (narrowed.status == NarrowedRanges::Status::Unknown) {
                result.status = unknown;
                return result;
            }
            if (narrowed.status == NarrowedRanges::Status::Narrowed) {
                auto box = sub;
                for (std::size_t v = 0; v < box.variables.size(); ++v)
                    box.variables[v].limit = narrowed.sizes[v];
                const auto exact = chooseExact(box, rng, narrowed.least, lists);
                if (!exact) {
                    result.status = Choice::Status::Contradiction;
                    return result;
                }
                for (std::size_t k = 0; k < members.size(); ++k)
                    result.values[members[k]] = (*exact)[k];
                continue;
            }
            auto solved = chooseCompletable(sub, rng, completions);
            if (solved.status != SolverChoice::Status::Chosen) {
                result.status = solved.status == SolverChoice::Status::Contradiction
                                    ? Choice::Status::Contradiction
                                    : unknown;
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
