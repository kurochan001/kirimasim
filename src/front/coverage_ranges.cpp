// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_ranges.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <tuple>

namespace kirimasim::front {
namespace {
using slang::SVInt;

// Map an inclusive interval to aligned binary prefixes. Flipping the sign
// bit maps signed order to unsigned order without changing adjacency.
void appendPatterns(const CoverageRange& range, std::vector<SVInt>& out) {
    if (range.wildcard || exactlyEqual(range.low, range.high)) {
        out.push_back(range.low);
        return;
    }
    const auto width = range.low.getBitWidth();
    const bool sign = range.low.isSigned();
    const SVInt one(width, 1, false);
    const auto bias = sign ? one.shl(width - 1) : SVInt(width, 0, false);
    auto low = range.low ^ bias;
    auto high = range.high ^ bias;
    low.setSigned(false);
    high.setSigned(false);
    while (true) {
        const auto remaining = high - low;
        auto free = remaining.getActiveBits();
        if (remaining.countOnes() != free) --free;
        std::uint32_t aligned = 0;
        while (aligned < free && !bool(low[static_cast<std::int32_t>(aligned)]))
            ++aligned;
        auto pattern = low ^ bias;
        pattern.setSigned(sign);
        auto end = low;
        if (aligned) {
            const auto msb = static_cast<std::int32_t>(aligned - 1);
            SVInt ones(aligned, 0, false);
            ones.setAllOnes();
            end.set(msb, 0, ones);
            pattern.set(msb, 0, SVInt::createFillX(aligned, false));
        }
        out.push_back(std::move(pattern));
        if (exactlyEqual(end, high)) break;
        low = end + one;
    }
}

// The first fixed bit which differs from the excluded pattern identifies a
// disjoint surviving subset. The subset matching all its fixed bits is removed.
void subtractPattern(const SVInt& input, const SVInt& excluded, std::vector<SVInt>& result) {
    const auto width = static_cast<std::int32_t>(input.getBitWidth());
    for (std::int32_t bit = 0; bit < width; ++bit) {
        const auto x = input[bit], y = excluded[bit];
        if (!x.isUnknown() && !y.isUnknown() && bool(x) != bool(y)) {
            result.push_back(input);
            return;
        }
    }
    auto matching = input;
    for (std::int32_t bit = width - 1; bit >= 0; --bit) {
        const auto y = excluded[bit];
        if (y.isUnknown() || !input[bit].isUnknown()) continue;
        auto opposite = matching;
        opposite.set(bit, bit, SVInt(slang::logic_t(!bool(y))));
        result.push_back(std::move(opposite));
        matching.set(bit, bit, SVInt(y));
    }
}
}  // namespace

bool coverageRangesIntersect(std::span<const CoverageRange> x, std::span<const CoverageRange> y) {
    for (const auto& a : x)
        for (const auto& b : y)
            if (a.exact && b.exact && exactlyEqual(a.low, b.low)) return true;
    const auto plain = [](const CoverageRange& r) { return !r.exact && !r.wildcard; };
    for (const auto& a : x)
        for (const auto& b : y)
            if (plain(a) && plain(b) && bool(a.low <= b.high) && bool(b.low <= a.high)) return true;
    // A wildcard has no order: patterns tell what it shares with the others.
    const auto wildcard = [](const CoverageRange& r) { return r.wildcard; };
    if (std::ranges::none_of(x, wildcard) && std::ranges::none_of(y, wildcard)) return false;
    std::vector<SVInt> px, py;
    for (const auto& r : x)
        if (!r.exact) appendPatterns(r, px);
    for (const auto& r : y)
        if (!r.exact) appendPatterns(r, py);
    // Two patterns share a value unless a bit fixed in both differs.
    const auto overlap = [](const SVInt& a, const SVInt& b) {
        const auto width = static_cast<std::int32_t>(a.getBitWidth());
        for (std::int32_t bit = 0; bit < width; ++bit) {
            const auto u = a[bit], v = b[bit];
            if (!u.isUnknown() && !v.isUnknown() && bool(u) != bool(v)) return false;
        }
        return true;
    };
    return std::ranges::any_of(px, [&](const SVInt& a) {
        return std::ranges::any_of(py, [&](const SVInt& b) { return overlap(a, b); });
    });
}

std::optional<std::vector<SVInt>> coverageMembers(std::span<const CoverageRange> ranges,
                                                  std::size_t limit) {
    std::vector<std::uint64_t> known;
    std::vector<SVInt> unknown;
    std::uint32_t width = 0;
    bool isSigned = false;
    const auto add = [&](const SVInt& v) {
        width = v.getBitWidth();
        isSigned = v.isSigned();
        auto u = v;
        u.setSigned(false);
        known.push_back(u.as<std::uint64_t>().value_or(0));
        if (known.size() <= 2 * limit + 64) return true;
        std::ranges::sort(known);
        known.erase(std::unique(known.begin(), known.end()), known.end());
        return known.size() <= limit;
    };
    for (const auto& range : ranges) {
        if (range.low.getBitWidth() > 64) return std::nullopt;
        if (range.exact) {
            if (std::ranges::none_of(unknown,
                                     [&](const SVInt& v) { return exactlyEqual(v, range.low); }))
                unknown.push_back(range.low);
            if (unknown.size() > limit) return std::nullopt;
            continue;
        }
        std::vector<SVInt> patterns;
        appendPatterns(range, patterns);
        for (const auto& pattern : patterns) {
            std::vector<std::int32_t> free;
            for (std::int32_t bit = 0; bit < static_cast<std::int32_t>(pattern.getBitWidth());
                 ++bit)
                if (pattern[bit].isUnknown()) free.push_back(bit);
            if (free.size() >= 63 || (std::uint64_t{1} << free.size()) > limit) return std::nullopt;
            for (std::uint64_t n = 0; n < (std::uint64_t{1} << free.size()); ++n) {
                auto v = pattern;
                for (std::size_t k = 0; k < free.size(); ++k)
                    v.set(free[k], free[k], SVInt(slang::logic_t((n >> k) & 1U)));
                if (!add(v)) return std::nullopt;
            }
        }
    }
    // Increasing order of the type: flipping the sign bit orders signed values.
    const auto bias = isSigned && width ? std::uint64_t{1} << (width - 1) : 0;
    std::ranges::sort(known, {}, [&](std::uint64_t v) { return v ^ bias; });
    known.erase(std::unique(known.begin(), known.end()), known.end());
    if (known.size() + unknown.size() > limit) return std::nullopt;
    std::vector<SVInt> out;
    out.reserve(known.size() + unknown.size());
    for (const auto v : known)
        out.emplace_back(width, v, isSigned);
    out.insert(out.end(), unknown.begin(), unknown.end());
    return out;
}

bool sameCoverageRanges(std::span<const CoverageRange> x, std::span<const CoverageRange> y) {
    return std::ranges::equal(x, y, [](const CoverageRange& a, const CoverageRange& b) {
        return a.wildcard == b.wildcard && a.exact == b.exact && exactlyEqual(a.low, b.low) &&
               exactlyEqual(a.high, b.high);
    });
}

void excludeCoverageValues(std::vector<CoverageBin>& bins,
                           std::span<const CoverageRange> excluded) {
    if (excluded.empty()) return;
    // Without wildcards the ranges keep their order, and what is left of a
    // range is a range on each side of an excluded one.
    const auto plain = [](const CoverageRange& r) { return !r.wildcard && !r.exact; };
    if (std::ranges::all_of(excluded, plain) && std::ranges::all_of(bins, [&](const auto& bin) {
            return std::ranges::all_of(bin.ranges, plain);
        })) {
        for (auto& bin : bins) {
            for (const auto& out : excluded) {
                std::vector<CoverageRange> kept;
                for (auto& range : bin.ranges) {
                    if (bool(range.high < out.low) || bool(range.low > out.high)) {
                        kept.push_back(std::move(range));
                        continue;
                    }
                    auto below = out.low, above = out.high;
                    if (bool(range.low < out.low)) kept.push_back({range.low, --below});
                    if (bool(range.high > out.high)) kept.push_back({++above, range.high});
                }
                bin.ranges = std::move(kept);
            }
        }
        std::erase_if(bins, [](const auto& bin) { return bin.ranges.empty(); });
        return;
    }
    std::vector<SVInt> removed;
    std::vector<const SVInt*> removedExact;
    for (const auto& range : excluded) {
        if (range.exact)
            removedExact.push_back(&range.low);
        else
            appendPatterns(range, removed);
    }
    for (auto& bin : bins) {
        std::vector<SVInt> current;
        std::vector<CoverageRange> exact;
        for (const auto& range : bin.ranges) {
            if (!range.exact)
                appendPatterns(range, current);
            else if (std::ranges::none_of(removedExact, [&](const SVInt* value) {
                         return exactlyEqual(*value, range.low);
                     }))
                exact.push_back(range);
        }
        std::vector<SVInt> next;
        for (const auto& pattern : removed) {
            next.clear();
            for (const auto& value : current)
                subtractPattern(value, pattern, next);
            current.swap(next);
            if (current.empty()) break;
        }
        bin.ranges.clear();
        for (const auto& value : current)
            bin.ranges.push_back({value, value, value.hasUnknown()});
        bin.ranges.insert(bin.ranges.end(), exact.begin(), exact.end());
    }
    std::erase_if(bins, [](const auto& bin) { return bin.ranges.empty(); });
}
namespace {
// Values of up to 64 bits in unsigned order: the sign bit flipped.
struct Ordered {
    std::uint32_t width;
    bool isSigned;
    std::uint64_t bias() const { return isSigned ? std::uint64_t{1} << (width - 1) : 0; }
    std::uint64_t top() const {
        return width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
    }
    std::uint64_t key(const SVInt& v) const {
        auto u = v;
        u.setSigned(false);
        // The value has at most 64 bits, all known, so it has a word.
        return (u.as<std::uint64_t>().value_or(0) ^ bias()) & top();
    }
    SVInt value(std::uint64_t k) const {
        SVInt v(width, (k ^ bias()) & top(), false);
        v.setSigned(isSigned);
        return v;
    }
};
}  // namespace

std::vector<CoverageRange> mergeCoverageRanges(std::span<const CoverageRange> ranges) {
    std::vector<CoverageRange> plain, rest;
    for (const auto& range : ranges)
        (range.wildcard || range.exact || range.low.hasUnknown() || range.high.hasUnknown() ? rest
                                                                                            : plain)
            .push_back(range);
    if (plain.empty()) return rest;
    const auto width = plain.front().low.getBitWidth();
    if (width > 64) {
        plain.insert(plain.end(), rest.begin(), rest.end());
        return plain;
    }
    const Ordered order{width, plain.front().low.isSigned()};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> keys;
    keys.reserve(plain.size());
    for (const auto& range : plain)
        keys.emplace_back(order.key(range.low), order.key(range.high));
    std::ranges::sort(keys);
    std::vector<CoverageRange> merged;
    auto [low, high] = keys.front();
    for (const auto& [l, h] : keys) {
        if (high != order.top() && l > high + 1) {
            merged.push_back({order.value(low), order.value(high)});
            low = l;
        }
        high = std::max(high, h);
    }
    merged.push_back({order.value(low), order.value(high)});
    merged.insert(merged.end(), rest.begin(), rest.end());
    return merged;
}

std::optional<std::vector<SVInt>> coverageComplement(std::span<const CoverageRange> ranges,
                                                     std::uint32_t width, bool isSigned,
                                                     std::size_t limit) {
    const Ordered order{width, isSigned};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> taken;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> patterns;  // mask of known bits, bits
    for (const auto& range : ranges) {
        if (range.exact) continue;
        if (!range.wildcard) {
            taken.emplace_back(order.key(range.low), order.key(range.high));
            continue;
        }
        std::uint64_t mask = 0, bits = 0;
        for (std::uint32_t i = 0; i < width; ++i) {
            const auto bit = range.low[static_cast<std::int32_t>(i)];
            if (bit.isUnknown()) continue;
            mask |= std::uint64_t{1} << i;
            if (bool(bit)) bits |= std::uint64_t{1} << i;
        }
        patterns.emplace_back(mask, bits);
    }
    std::ranges::sort(taken);
    std::vector<SVInt> values;
    std::uint64_t next = 0;
    bool done = false;
    const auto visit = [&](std::uint64_t from, std::uint64_t to) {
        for (auto k = from;; ++k) {
            const auto raw = (k ^ order.bias()) & order.top();
            if (std::ranges::none_of(patterns,
                                     [&](const auto& p) { return (raw & p.first) == p.second; })) {
                if (values.size() == limit) return false;
                values.push_back(order.value(k));
            }
            if (k == to) return true;
        }
    };
    for (const auto& [low, high] : taken) {
        if (done) break;
        if (low > next && !visit(next, low - 1)) return std::nullopt;
        if (high == order.top())
            done = true;
        else
            next = std::max(next, high + 1);
    }
    if (!done && !visit(next, order.top())) return std::nullopt;
    return values;
}
std::optional<bool>
coverageTransitionExcluded(std::span<const CoverageTransitionItem> alternative,
                           std::span<const std::vector<CoverageTransitionItem>> excluded,
                           std::uint32_t width, bool isSigned, bool fourState, std::size_t limit) {
    if (excluded.empty() || alternative.empty() || width == 0 || width > 64) return false;
    const Ordered order{width, isSigned};
    // The sets of values the items take: the alternative's, then those of
    // each excluded transition.
    std::vector<std::span<const CoverageRange>> sets;
    for (const auto& item : alternative)
        sets.push_back(item.values);
    for (const auto& transition : excluded)
        for (const auto& item : transition)
            sets.push_back(item.values);
    // A sample is one value of each class of values that no set tells
    // apart: the intervals between the bounds of the ranges, each value
    // with x or z that a set names, and one other value with x or z.
    bool wildcard = false;
    std::vector<SVInt> exact;
    for (const auto set : sets)
        for (const auto& range : set) {
            wildcard = wildcard || range.wildcard;
            if (range.exact && std::ranges::none_of(exact, [&](const SVInt& v) {
                    return exactlyEqual(v, range.low);
                }))
                exact.push_back(range.low);
        }
    if (wildcard && width > 16) return std::nullopt;
    std::vector<std::uint64_t> starts;
    if (wildcard) {
        for (std::uint64_t k = 0; k <= order.top(); ++k)
            starts.push_back(k);
    } else {
        starts.push_back(0);
        for (const auto set : sets)
            for (const auto& range : set) {
                if (range.exact) continue;
                starts.push_back(order.key(range.low));
                if (const auto high = order.key(range.high); high != order.top())
                    starts.push_back(high + 1);
            }
        std::ranges::sort(starts);
        starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    }
    const auto holds = [&](std::span<const CoverageRange> set, std::uint64_t k) {
        const auto raw = (k ^ order.bias()) & order.top();
        return std::ranges::any_of(set, [&](const CoverageRange& range) {
            if (range.exact) return false;
            if (!range.wildcard) return order.key(range.low) <= k && k <= order.key(range.high);
            for (std::uint32_t i = 0; i < width; ++i) {
                const auto bit = range.low[static_cast<std::int32_t>(i)];
                if (!bit.isUnknown() && bool(bit) != (((raw >> i) & 1U) != 0)) return false;
            }
            return true;
        });
    };
    // Each class as the sets that hold it.
    std::set<std::vector<bool>> classes;
    for (const auto k : starts) {
        std::vector<bool> in;
        in.reserve(sets.size());
        for (const auto set : sets)
            in.push_back(holds(set, k));
        classes.insert(std::move(in));
    }
    for (const auto& v : exact) {
        std::vector<bool> in;
        in.reserve(sets.size());
        for (const auto set : sets)
            in.push_back(std::ranges::any_of(set, [&](const CoverageRange& range) {
                return range.exact && exactlyEqual(range.low, v);
            }));
        classes.insert(std::move(in));
    }
    if (fourState) {
        // There are more values with x or z than the sets name.
        const auto named = exact.size();
        const auto values = width >= 32
                                ? std::uint64_t{1} << 63
                                : (std::uint64_t{1} << (2 * width)) - (std::uint64_t{1} << width);
        if (named < values) classes.insert(std::vector<bool>(sets.size(), false));
    }
    // The alternative's state: its item, the occurrences of that item, and
    // whether a sample outside the item followed the last one. Its last
    // item done, it has matched.
    using Step = std::tuple<std::uint32_t, std::uint32_t, bool>;
    const auto n = static_cast<std::uint32_t>(alternative.size());
    const auto close = [&](Step s, std::vector<Step>& out) {
        out.push_back(s);
        while (true) {
            const auto [i, c, gap] = s;
            if (i == n) return;
            const auto& item = alternative[i];
            if (c < item.min || (item.kind == 1 && gap)) return;
            s = {i + 1, 0, false};
            out.push_back(s);
        }
    };
    // An excluded transition's partial match: the transition, its item and
    // the samples of that item so far.
    using Partial = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    std::vector<std::size_t> first;  // the index of each excluded transition's first set
    {
        std::size_t at = alternative.size();
        for (const auto& transition : excluded) {
            first.push_back(at);
            at += transition.size();
        }
    }
    // The partial matches after a sample of class `in`, or nothing when one
    // of them ends.
    const auto advance = [&](const std::vector<Partial>& from,
                             const std::vector<bool>& in) -> std::optional<std::vector<Partial>> {
        std::vector<Partial> next;
        auto active = from;
        for (std::uint32_t t = 0; t < excluded.size(); ++t)
            active.emplace_back(t, 0, 0);
        for (const auto& [t, j, c] : active) {
            const auto& item = excluded[t][j];
            if (!in[first[t] + j] || c >= item.max) continue;
            const auto count = c + 1;
            if (count >= item.min) {
                if (j + 1 == excluded[t].size()) return std::nullopt;
                next.emplace_back(t, j + 1, 0);
            }
            if (count < item.max) next.emplace_back(t, j, count);
        }
        std::ranges::sort(next);
        next.erase(std::unique(next.begin(), next.end()), next.end());
        return next;
    };
    std::set<std::pair<Step, std::vector<Partial>>> seen;
    std::deque<std::pair<Step, std::vector<Partial>>> queue;
    queue.emplace_back(Step{0, 0, false}, std::vector<Partial>{});
    seen.insert(queue.back());
    while (!queue.empty()) {
        const auto [step, partials] = queue.front();
        queue.pop_front();
        std::vector<Step> here;
        close(step, here);
        for (const auto& in : classes) {
            const auto after = advance(partials, in);
            if (!after) continue;
            for (const auto& [i, c, gap] : here) {
                if (i == n) continue;
                const auto& item = alternative[i];
                std::vector<Step> to;
                if (in[i] && c < item.max)
                    to.emplace_back(i, c + 1, false);
                else if (!in[i] && ((item.kind == 1 && c < item.max) || item.kind == 2))
                    to.emplace_back(i, c, true);
                for (const auto& s : to) {
                    std::vector<Step> closed;
                    close(s, closed);
                    if (std::ranges::any_of(closed,
                                            [&](const Step& x) { return std::get<0>(x) == n; }))
                        return false;
                    if (seen.size() >= limit) return std::nullopt;
                    if (seen.emplace(s, *after).second) queue.emplace_back(s, *after);
                }
            }
        }
    }
    return true;
}

namespace {
// v resized to `width` bits: truncated, or extended by its sign if `sign`.
SVInt resized(const SVInt& v, std::uint32_t width, bool sign) {
    if (v.getBitWidth() > width) return v.trunc(width);
    if (v.getBitWidth() < width) return v.extend(width, sign);
    return v;
}
}  // namespace

SVInt coverageTypeLimit(std::uint32_t width, bool isSigned, bool highest) {
    if (!isSigned) {
        SVInt v(width, 0, false);
        if (highest) v.setAllOnes();
        return v;
    }
    const auto lowest = SVInt(width, 1, true).shl(width - 1);
    return highest ? lowest - SVInt(width, 1, true) : lowest;
}

std::optional<SVInt> resolveCoverageValue(const SVInt& b, std::uint32_t width, bool isSigned,
                                          bool fourState) {
    if (!b.hasUnknown() && !isSigned && b.isSigned() && b.isNegative()) return std::nullopt;
    auto cast = resized(b, width, b.isSigned());
    cast.setSigned(isSigned);
    const bool both = isSigned && b.isSigned();
    const auto common = std::max<std::uint32_t>(width, b.getBitWidth());
    if (!exactlyEqual(resized(cast, common, both), resized(b, common, both))) return std::nullopt;
    if (cast.hasUnknown() && !fourState) return std::nullopt;
    return cast;
}

std::optional<CoverageRange> resolveCoverageRange(const SVInt& low, const SVInt& high,
                                                  std::uint32_t width, bool isSigned,
                                                  bool& narrowed) {
    narrowed = false;
    if (low.hasUnknown() || high.hasUnknown()) {
        narrowed = true;
        return std::nullopt;
    }
    // Every bound and the limits of the type as signed numbers wide enough
    // to hold them all.
    const auto common = std::max({width, low.getBitWidth(), high.getBitWidth()}) + std::uint32_t{2};
    const auto wide = [&](const SVInt& v, bool sign) {
        auto r = resized(v, common, sign);
        r.setSigned(true);
        return r;
    };
    auto lo = wide(low, low.isSigned()), hi = wide(high, high.isSigned());
    // A range whose left bound is the greater is empty (11.4.13).
    if (bool(hi < lo)) return std::nullopt;
    const auto first = wide(coverageTypeLimit(width, isSigned, false), isSigned);
    const auto last = wide(coverageTypeLimit(width, isSigned, true), isSigned);
    if (bool(lo < first)) {
        lo = first;
        narrowed = true;
    }
    if (bool(hi > last)) {
        hi = last;
        narrowed = true;
    }
    if (bool(hi < lo)) {
        narrowed = true;
        return std::nullopt;
    }
    auto a = lo.trunc(width), z = hi.trunc(width);
    a.setSigned(isSigned);
    z.setSigned(isSigned);
    return CoverageRange{std::move(a), std::move(z)};
}

}  // namespace kirimasim::front
