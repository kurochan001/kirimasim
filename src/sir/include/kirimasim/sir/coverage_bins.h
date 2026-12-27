// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

/// The bins that the declarations of a coverpoint define (IEEE 1800-2023
/// 19.5): which values a bound gives a point, how an array of bins shares its
/// members out, what ignored and illegal values take away, what `default` is
/// left with, and how the bins are called. These rules stand here and nowhere
/// else: `front` applies them to constants, and the VM to the values of a
/// construction (docs/notes/run-time-bins-proposal.md).
///
/// The rules do not depend on how a value is held. `front` has integers of
/// slang, which this library does not know, so the type of a value is the
/// parameter I, and BinInteger<I> says how to use one.
namespace kirimasim::sir {

enum class BinBit : std::uint8_t { Zero, One, X, Z };

/// What the rules ask of an integer type I, whose values have a width, a
/// sign and four states. The specialization for a type gives:
///
/// - `width(v)`, `isSigned(v)`, `hasUnknown(v)`, `bit(v, i)`, `setBit(v, i, bit)`
/// - `make(width, isSigned, n)`: the number n, cut to the width
/// - `filled(width, isSigned, bit)`: a value whose bits are all `bit`
/// - `resized(v, width, sign)`: v cut, or extended by its top bit if `sign`
///   and by zeros if not
/// - `withSign(v, isSigned)`: the same bits
/// - `same(x, y)`: whether two values of one width have the same bits
/// - `less(x, y)`: the order of two known values of one type
/// - `next(v)`, `previous(v)`: the known value one above or below, which wraps
/// - `word(v)`: the lowest 64 bits of a known value
/// - `text(v)`: a decimal number, or the bits with their base if some are
///   unknown
template <class I> struct BinInteger;

/// An inclusive range of known values, a wildcard pattern (19.5.4), or a
/// value with x or z bits that a sample matches by case equality.
template <class I> struct BinRange {
    I low, high;
    bool wildcard = false;
    bool exact = false;
};

/// The type of the values of a coverpoint, as its bins see it.
template <class I> struct BinType {
    std::uint32_t width = 0;
    bool isSigned = false;
    bool fourState = false;
    /// The constants of an enumeration, whose names its bins have.
    bool enumeration = false;
    std::vector<std::pair<I, std::string>> constants{};
};

/// The name of a bin (19.5.1 to 19.5.3): `text`, or `text[n]` or
/// `text[low:high]` with numbers, which a record of the covergroup holds as
/// runs.
struct BinName {
    std::string text;
    std::optional<std::pair<std::int64_t, std::int64_t>> numbers{};
};

/// The largest number of bins of an array, and of values that one shares out.
inline constexpr std::size_t kLargestBinArray = 65536;

namespace detail {
/// Values of up to 64 bits in unsigned order: the sign bit flipped.
template <class I> struct BinOrder {
    std::uint32_t width;
    bool isSigned;
    std::uint64_t bias() const { return isSigned ? std::uint64_t{1} << (width - 1) : 0; }
    std::uint64_t top() const {
        return width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
    }
    std::uint64_t raw(std::uint64_t key) const { return (key ^ bias()) & top(); }
    std::uint64_t key(const I& v) const { return raw(BinInteger<I>::word(v)); }
    I value(std::uint64_t key) const { return BinInteger<I>::make(width, isSigned, raw(key)); }
};

template <class I> bool isUnknownBit(const I& v, std::uint32_t i) {
    return BinInteger<I>::bit(v, i) >= BinBit::X;
}

/// The mask of the known bits of a pattern of up to 64 bits, and those bits.
template <class I> std::pair<std::uint64_t, std::uint64_t> maskOfPattern(const I& pattern) {
    std::uint64_t mask = 0, bits = 0;
    for (std::uint32_t i = 0; i < BinInteger<I>::width(pattern); ++i) {
        const auto bit = BinInteger<I>::bit(pattern, i);
        if (bit >= BinBit::X) continue;
        mask |= std::uint64_t{1} << i;
        if (bit == BinBit::One) bits |= std::uint64_t{1} << i;
    }
    return {mask, bits};
}

/// Whether two patterns share a known value: no bit that both fix differs.
template <class I> bool patternsMeet(const I& x, const I& y) {
    for (std::uint32_t i = 0; i < BinInteger<I>::width(x); ++i) {
        const auto a = BinInteger<I>::bit(x, i), b = BinInteger<I>::bit(y, i);
        if (a < BinBit::X && b < BinBit::X && a != b) return false;
    }
    return true;
}

/// Maps an inclusive interval to aligned binary prefixes. Flipping the sign
/// bit maps signed order to unsigned order without changing adjacency.
template <class I> void appendPatterns(const BinRange<I>& range, std::vector<I>& out) {
    using N = BinInteger<I>;
    if (range.wildcard || N::same(range.low, range.high)) {
        out.push_back(range.low);
        return;
    }
    const auto width = N::width(range.low);
    const bool sign = N::isSigned(range.low);
    const auto flipped = [&](I v) {
        if (sign)
            N::setBit(v, width - 1,
                      N::bit(v, width - 1) == BinBit::One ? BinBit::Zero : BinBit::One);
        return v;
    };
    auto low = N::withSign(flipped(range.low), false);
    const auto high = N::withSign(flipped(range.high), false);
    while (true) {
        // The largest block of 2**n values that begins at `low` and ends by
        // `high`.
        std::uint32_t aligned = 0;
        auto end = low;
        while (aligned < width && N::bit(low, aligned) == BinBit::Zero) {
            auto further = end;
            N::setBit(further, aligned, BinBit::One);
            if (N::less(high, further)) break;
            end = std::move(further);
            ++aligned;
        }
        auto pattern = N::withSign(flipped(low), sign);
        for (std::uint32_t i = 0; i < aligned; ++i)
            N::setBit(pattern, i, BinBit::X);
        out.push_back(std::move(pattern));
        if (N::same(end, high)) return;
        low = N::next(std::move(end));
    }
}

/// The first fixed bit which differs from the excluded pattern identifies a
/// disjoint surviving subset. The subset matching all its fixed bits is
/// removed.
template <class I> void subtractPattern(const I& input, const I& excluded, std::vector<I>& result) {
    using N = BinInteger<I>;
    if (!patternsMeet(input, excluded)) {
        result.push_back(input);
        return;
    }
    auto matching = input;
    for (auto i = N::width(input); i-- > 0;) {
        const auto y = N::bit(excluded, i);
        if (y >= BinBit::X || !isUnknownBit(input, i)) continue;
        auto opposite = matching;
        N::setBit(opposite, i, y == BinBit::One ? BinBit::Zero : BinBit::One);
        result.push_back(std::move(opposite));
        N::setBit(matching, i, y);
    }
}

/// Whether the numbers of a run of names, and the one after them, are of 64
/// bits.
inline bool runFits(std::int64_t first, std::int64_t size, std::int64_t count) {
    constexpr auto most = std::numeric_limits<std::int64_t>::max();
    return size <= (most - 1) / count && first <= most - size * count;
}

/// A known value as a signed number of 64 bits, if it is one.
template <class I> std::optional<std::int64_t> smallNumber(const I& v) {
    using N = BinInteger<I>;
    if (N::hasUnknown(v)) return {};
    const auto width = N::width(v);
    const auto top = N::isSigned(v) ? N::bit(v, width - 1) : BinBit::Zero;
    for (std::uint32_t i = 63; i < width; ++i)
        if (N::bit(v, i) != top) return {};
    auto n = N::word(v);
    if (width < 64 && top == BinBit::One) n |= ~std::uint64_t{0} << width;
    return static_cast<std::int64_t>(n);
}
}  // namespace detail

/// Whether two range lists spell the same values in the same way.
template <class I>
bool sameBinRanges(std::span<const BinRange<I>> x, std::span<const BinRange<I>> y) {
    return std::ranges::equal(x, y, [](const BinRange<I>& a, const BinRange<I>& b) {
        return a.wildcard == b.wildcard && a.exact == b.exact &&
               BinInteger<I>::same(a.low, b.low) && BinInteger<I>::same(a.high, b.high);
    });
}

/// The lowest or highest value of an integral type, which a `$` bound of a
/// range stands for (11.4.13, 19.5.1).
template <class I> I binTypeLimit(std::uint32_t width, bool isSigned, bool highest) {
    auto v = BinInteger<I>::filled(width, isSigned, highest ? BinBit::One : BinBit::Zero);
    if (isSigned) BinInteger<I>::setBit(v, width - 1, highest ? BinBit::Zero : BinBit::One);
    return v;
}

/// The value an element b of a bin gives a point (19.5.7): b cast to the
/// point's type, or nothing when it takes no part, with a warning: when b is
/// negative and the point unsigned, when the cast changes b under == (both
/// signed compare as signed, otherwise both zero-extended), or when b has x
/// or z bits and the point is two-state. A value with x or z that the cast
/// keeps is matched by case equality (19.5.4; UNSPECIFIED_BEHAVIOR L12).
template <class I>
std::optional<I> resolveBinValue(const I& b, std::uint32_t width, bool isSigned, bool fourState) {
    using N = BinInteger<I>;
    const bool own = N::isSigned(b);
    if (!N::hasUnknown(b) && !isSigned && own && N::bit(b, N::width(b) - 1) == BinBit::One)
        return std::nullopt;
    auto cast = N::withSign(N::resized(b, width, own), isSigned);
    const bool both = isSigned && own;
    const auto common = std::max(width, N::width(b));
    if (!N::same(N::resized(cast, common, both), N::resized(b, common, both))) return std::nullopt;
    if (N::hasUnknown(cast) && !fourState) return std::nullopt;
    return cast;
}

/// The part of the range [low, high], each bound read with its own type, that
/// the point's type holds (19.5.7): nothing when a bound has x or z or no
/// value of the range is held, and nothing for a range whose left bound is
/// the greater, which is empty (11.4.13). `narrowed` is set when values of
/// the range are left out.
template <class I>
std::optional<BinRange<I>> resolveBinRange(const I& low, const I& high, std::uint32_t width,
                                           bool isSigned, bool& narrowed) {
    using N = BinInteger<I>;
    narrowed = false;
    if (N::hasUnknown(low) || N::hasUnknown(high)) {
        narrowed = true;
        return std::nullopt;
    }
    // Every bound and the limits of the type as signed numbers wide enough to
    // hold them all.
    const auto common = std::max({width, N::width(low), N::width(high)}) + std::uint32_t{2};
    const auto wide = [&](const I& v) {
        return N::withSign(N::resized(v, common, N::isSigned(v)), true);
    };
    auto lo = wide(low), hi = wide(high);
    // A range whose left bound is the greater is empty (11.4.13).
    if (N::less(hi, lo)) return std::nullopt;
    const auto first = wide(binTypeLimit<I>(width, isSigned, false));
    const auto last = wide(binTypeLimit<I>(width, isSigned, true));
    if (N::less(lo, first)) {
        lo = first;
        narrowed = true;
    }
    if (N::less(last, hi)) {
        hi = last;
        narrowed = true;
    }
    if (N::less(hi, lo)) {
        narrowed = true;
        return std::nullopt;
    }
    return BinRange<I>{N::withSign(N::resized(lo, width, false), isSigned),
                       N::withSign(N::resized(hi, width, false), isSigned)};
}

/// The patterns that a value of a wildcard bin gives a point (19.5.4). A
/// wildcard in the source chooses one bit before the cast, so the copies of a
/// signed wildcard sign bit stay equal when it widens. `excluded` is set when
/// some of its values take no part (19.5.7). `unbased` marks an 'x or 'z,
/// which fills the point.
template <class I>
std::vector<I> wildcardBinPatterns(I value, std::uint32_t width, bool isSigned, bool unbased,
                                   bool& excluded) {
    using N = BinInteger<I>;
    if (unbased) return {N::filled(width, isSigned, BinBit::X)};
    const auto bits = N::width(value);
    const bool own = N::isSigned(value);
    const auto constrain = [](I& pattern, std::uint32_t i, bool required) {
        const auto current = N::bit(pattern, i);
        if (current >= BinBit::X) {
            N::setBit(pattern, i, required ? BinBit::One : BinBit::Zero);
            return true;
        }
        return (current == BinBit::One) == required;
    };
    if (own && !isSigned) {
        excluded = N::bit(value, bits - 1) != BinBit::Zero;
        if (!constrain(value, bits - 1, false)) return {};
    }
    std::vector<I> patterns;
    const bool signedCast = own && isSigned;
    const auto signBit = std::min(bits, width) - 1;
    const bool split = signedCast && bits != width;
    for (unsigned sign = 0; sign <= unsigned(split); ++sign) {
        auto pattern = value;
        if (split && !constrain(pattern, signBit, sign != 0)) continue;
        // Equality after a narrow cast extends its result back to the
        // original width, signed only if both operands are signed (19.5.7).
        bool fits = true;
        for (auto i = width; i < bits; ++i) {
            if (detail::isUnknownBit(pattern, i)) excluded = true;
            if (!constrain(pattern, i, signedCast && sign)) {
                excluded = true;
                fits = false;
                break;
            }
        }
        if (fits) patterns.push_back(N::withSign(N::resized(pattern, width, own), isSigned));
    }
    return patterns;
}

/// Whether some value lies in both lists of ranges of one type: a known value
/// in a range or a wildcard pattern of each, or a value with x or z that both
/// hold as an exact value (19.5.4).
template <class I>
bool binRangesMeet(std::span<const BinRange<I>> x, std::span<const BinRange<I>> y) {
    using N = BinInteger<I>;
    for (const auto& a : x)
        for (const auto& b : y)
            if (a.exact && b.exact && N::same(a.low, b.low)) return true;
    const auto plain = [](const BinRange<I>& r) { return !r.exact && !r.wildcard; };
    for (const auto& a : x)
        for (const auto& b : y)
            if (plain(a) && plain(b) && !N::less(b.high, a.low) && !N::less(a.high, b.low))
                return true;
    // A wildcard has no order: patterns tell what it shares with the others.
    const auto wildcard = [](const BinRange<I>& r) { return r.wildcard; };
    if (std::ranges::none_of(x, wildcard) && std::ranges::none_of(y, wildcard)) return false;
    std::vector<I> px, py;
    for (const auto& r : x)
        if (!r.exact) detail::appendPatterns(r, px);
    for (const auto& r : y)
        if (!r.exact) detail::appendPatterns(r, py);
    return std::ranges::any_of(px, [&](const I& a) {
        return std::ranges::any_of(py, [&](const I& b) { return detail::patternsMeet(a, b); });
    });
}

/// Merges overlapping and adjacent ranges of known values in increasing
/// order. Wildcard patterns and exact values follow, unchanged. Ranges of
/// more than 64 bits stay as they are.
template <class I> std::vector<BinRange<I>> mergeBinRanges(std::span<const BinRange<I>> ranges) {
    using N = BinInteger<I>;
    std::vector<BinRange<I>> plain, rest;
    for (const auto& range : ranges)
        (range.wildcard || range.exact || N::hasUnknown(range.low) || N::hasUnknown(range.high)
             ? rest
             : plain)
            .push_back(range);
    if (plain.empty()) return rest;
    const auto width = N::width(plain.front().low);
    if (width > 64) {
        plain.insert(plain.end(), rest.begin(), rest.end());
        return plain;
    }
    const detail::BinOrder<I> order{width, N::isSigned(plain.front().low)};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> keys;
    keys.reserve(plain.size());
    for (const auto& range : plain)
        keys.emplace_back(order.key(range.low), order.key(range.high));
    std::ranges::sort(keys);
    std::vector<BinRange<I>> merged;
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

/// Takes excluded values from bins, which have a list `ranges` each, after an
/// array has shared its members out (19.5.5, 19.5.6), and drops the bins that
/// are left without values. A wildcard pattern denotes only its matching
/// two-state values. A value with x or z is removed only by the same value.
template <class I, class Bin>
void excludeBinValues(std::vector<Bin>& bins, std::span<const BinRange<I>> excluded) {
    using N = BinInteger<I>;
    if (excluded.empty()) return;
    const auto empty = [](const Bin& bin) { return bin.ranges.empty(); };
    // Without wildcards the ranges keep their order, and what is left of a
    // range is a range on each side of an excluded one.
    const auto plain = [](const BinRange<I>& r) { return !r.wildcard && !r.exact; };
    if (std::ranges::all_of(excluded, plain) && std::ranges::all_of(bins, [&](const Bin& bin) {
            return std::ranges::all_of(bin.ranges, plain);
        })) {
        for (auto& bin : bins)
            for (const auto& out : excluded) {
                std::vector<BinRange<I>> kept;
                for (auto& range : bin.ranges) {
                    if (N::less(range.high, out.low) || N::less(out.high, range.low)) {
                        kept.push_back(std::move(range));
                        continue;
                    }
                    if (N::less(range.low, out.low))
                        kept.push_back({range.low, N::previous(out.low)});
                    if (N::less(out.high, range.high))
                        kept.push_back({N::next(out.high), range.high});
                }
                bin.ranges = std::move(kept);
            }
        std::erase_if(bins, empty);
        return;
    }
    std::vector<I> removed;
    std::vector<const I*> removedExact;
    for (const auto& range : excluded) {
        if (range.exact)
            removedExact.push_back(&range.low);
        else
            detail::appendPatterns(range, removed);
    }
    for (auto& bin : bins) {
        std::vector<I> current;
        std::vector<BinRange<I>> exact;
        for (const auto& range : bin.ranges) {
            if (!range.exact)
                detail::appendPatterns(range, current);
            else if (std::ranges::none_of(removedExact,
                                          [&](const I* v) { return N::same(*v, range.low); }))
                exact.push_back(range);
        }
        std::vector<I> next;
        for (const auto& pattern : removed) {
            next.clear();
            for (const auto& value : current)
                detail::subtractPattern(value, pattern, next);
            current.swap(next);
            if (current.empty()) break;
        }
        bin.ranges.clear();
        for (const auto& value : current)
            bin.ranges.push_back({value, value, N::hasUnknown(value)});
        bin.ranges.insert(bin.ranges.end(), exact.begin(), exact.end());
    }
    std::erase_if(bins, empty);
}

/// The members of ranges in the order of an array of bins, with repeats
/// (19.5.1); those of a wildcard pattern in increasing binary order. Nothing
/// if there are more than kLargestBinArray.
template <class I> std::optional<std::vector<I>> binMembers(std::span<const BinRange<I>> ranges) {
    using N = BinInteger<I>;
    std::vector<I> members;
    const auto append = [&](I value) {
        if (members.size() == kLargestBinArray) return false;
        members.push_back(std::move(value));
        return true;
    };
    for (const auto& range : ranges) {
        if (range.exact) {
            if (!append(range.low)) return std::nullopt;
            continue;
        }
        if (!range.wildcard) {
            for (auto value = range.low;; value = N::next(std::move(value))) {
                if (!append(value)) return std::nullopt;
                if (N::same(value, range.high)) break;
            }
            continue;
        }
        std::vector<std::uint32_t> free;
        auto value = range.low;
        for (std::uint32_t i = 0; i < N::width(value); ++i)
            if (detail::isUnknownBit(value, i)) free.push_back(i);
        if (free.size() > 16) return std::nullopt;
        for (std::uint32_t n = 0; n < std::uint32_t{1} << free.size(); ++n) {
            for (std::size_t k = 0; k < free.size(); ++k)
                N::setBit(value, free[k], ((n >> k) & 1U) != 0 ? BinBit::One : BinBit::Zero);
            if (!append(value)) return std::nullopt;
        }
    }
    return members;
}

/// The distinct values of the ranges of a type of 1 to 64 bits, known values
/// in increasing order and then the exact values with x or z, or nothing if
/// there are more than `limit` of them.
template <class I>
std::optional<std::vector<I>> distinctBinValues(std::span<const BinRange<I>> ranges,
                                                std::size_t limit) {
    using N = BinInteger<I>;
    std::vector<std::uint64_t> keys;
    std::vector<I> unknown;
    detail::BinOrder<I> order{1, false};
    const auto add = [&](std::uint64_t key) {
        keys.push_back(key);
        if (keys.size() <= 2 * limit + 64) return true;
        std::ranges::sort(keys);
        keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
        return keys.size() <= limit;
    };
    for (const auto& range : ranges) {
        order = {N::width(range.low), N::isSigned(range.low)};
        if (order.width > 64) return std::nullopt;
        if (range.exact) {
            if (std::ranges::none_of(unknown, [&](const I& v) { return N::same(v, range.low); }))
                unknown.push_back(range.low);
            if (unknown.size() > limit) return std::nullopt;
            continue;
        }
        if (!range.wildcard) {
            const auto low = order.key(range.low), high = order.key(range.high);
            if (high - low >= limit) return std::nullopt;
            for (auto key = low;; ++key) {
                if (!add(key)) return std::nullopt;
                if (key == high) break;
            }
            continue;
        }
        const auto [mask, bits] = detail::maskOfPattern(range.low);
        std::vector<std::uint32_t> free;
        for (std::uint32_t i = 0; i < order.width; ++i)
            if (((mask >> i) & 1U) == 0) free.push_back(i);
        if (free.size() >= 63 || (std::uint64_t{1} << free.size()) > limit) return std::nullopt;
        for (std::uint64_t n = 0; n < std::uint64_t{1} << free.size(); ++n) {
            auto raw = bits;
            for (std::size_t k = 0; k < free.size(); ++k)
                raw |= ((n >> k) & 1U) << free[k];
            if (!add(order.raw(raw))) return std::nullopt;
        }
    }
    std::ranges::sort(keys);
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    if (keys.size() + unknown.size() > limit) return std::nullopt;
    std::vector<I> out;
    out.reserve(keys.size() + unknown.size());
    for (const auto key : keys)
        out.push_back(order.value(key));
    out.insert(out.end(), unknown.begin(), unknown.end());
    return out;
}

/// The known values of a type of 1 to 64 bits that none of the ranges takes,
/// in increasing order, or nothing if there are more than `limit` of them.
template <class I>
std::optional<std::vector<I>> otherBinValues(std::span<const BinRange<I>> ranges,
                                             std::uint32_t width, bool isSigned,
                                             std::size_t limit) {
    const detail::BinOrder<I> order{width, isSigned};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> taken, patterns;
    for (const auto& range : ranges) {
        if (range.exact) continue;
        if (range.wildcard)
            patterns.push_back(detail::maskOfPattern(range.low));
        else
            taken.emplace_back(order.key(range.low), order.key(range.high));
    }
    std::ranges::sort(taken);
    std::vector<I> values;
    const auto visit = [&](std::uint64_t from, std::uint64_t to) {
        for (auto key = from;; ++key) {
            const auto raw = order.raw(key);
            if (std::ranges::none_of(patterns,
                                     [&](const auto& p) { return (raw & p.first) == p.second; })) {
                if (values.size() == limit) return false;
                values.push_back(order.value(key));
            }
            if (key == to) return true;
        }
    };
    std::uint64_t next = 0;
    for (const auto& [low, high] : taken) {
        if (low > next && !visit(next, low - 1)) return std::nullopt;
        if (high == order.top()) return values;
        next = std::max(next, high + 1);
    }
    if (!visit(next, order.top())) return std::nullopt;
    return values;
}

/// A value as the names of the bins write it: the constant that an
/// enumeration has for it, a decimal number, or the bits when some of them
/// are unknown.
template <class I> std::string binValueText(const BinType<I>& type, const I& value) {
    for (const auto& [constant, name] : type.constants)
        if (BinInteger<I>::same(constant, value)) return name;
    return BinInteger<I>::text(value);
}

/// The bin of `name` for the values from `low` to `high`.
template <class I>
BinName binValueName(std::string_view name, const BinType<I>& type, const I& low, const I& high) {
    std::string text(name);
    const auto first = detail::smallNumber(low), last = detail::smallNumber(high);
    if (first && last && !type.enumeration) {
        // The width between them may take 64 bits itself.
        const auto width = static_cast<std::uint64_t>(*last) - static_cast<std::uint64_t>(*first);
        if (width < std::uint64_t{1} << 62 &&
            detail::runFits(*first, static_cast<std::int64_t>(width) + 1, 1))
            return {std::move(text), std::pair{*first, *last}};
    }
    text += "[" + binValueText(type, low);
    if (!BinInteger<I>::same(low, high)) text += ":" + binValueText(type, high);
    return {text + "]"};
}

/// A name with its numbers.
inline std::string binNameText(const BinName& name) {
    if (!name.numbers) return name.text;
    const auto [low, high] = *name.numbers;
    return name.text + "[" + std::to_string(low) + (low == high ? "" : ":" + std::to_string(high)) +
           "]";
}

/// Element `index` of an array of bins of a fixed size.
inline BinName binIndexName(std::string_view name, std::uint64_t index) {
    const auto n = static_cast<std::int64_t>(index);
    return {std::string(name), std::pair{n, n}};
}

/// Successive names that differ in their numbers alone: `count` names from
/// the number `first` on, each with `size` of them, or, with a count of 0,
/// the text alone.
struct BinNameRun {
    std::string text;
    std::uint32_t count = 0;
    std::int64_t first = 0, size = 1;
};
inline std::vector<BinNameRun> binNameRuns(const std::vector<BinName>& names) {
    std::vector<BinNameRun> runs;
    for (const auto& [text, numbers] : names) {
        if (!numbers) {
            runs.push_back({text});
            continue;
        }
        const auto [low, high] = *numbers;
        const auto size = high - low + 1;
        if (!runs.empty()) {
            auto& run = runs.back();
            if (run.count != 0 && run.text == text && run.size == size &&
                detail::runFits(run.first, size, std::int64_t{run.count} + 1) &&
                low == run.first + size * run.count) {
                ++run.count;
                continue;
            }
        }
        runs.push_back({text, 1, low, size});
    }
    return runs;
}

/// The names of each two bins that share a value, as a message lists them
/// (option.detect_overlap, 19.7). `declarationOf` gives the declaration of a
/// bin and `nameOf` its name; a bin of an array has its place in it, too.
template <class I, class Bin, class DeclarationOf, class NameOf>
std::string overlappingBins(const std::vector<Bin>& bins, const DeclarationOf& declarationOf,
                            const NameOf& nameOf) {
    using Key = std::remove_cvref_t<decltype(declarationOf(bins.front()))>;
    std::map<Key, std::pair<std::size_t, std::size_t>> counts;
    for (const auto& bin : bins)
        ++counts[declarationOf(bin)].first;
    std::vector<std::string> names;
    names.reserve(bins.size());
    for (const auto& bin : bins) {
        auto& [total, next] = counts[declarationOf(bin)];
        names.push_back(std::string(nameOf(bin)) +
                        (total > 1 ? "[" + std::to_string(next) + "]" : ""));
        ++next;
    }
    std::string pairs;
    for (std::size_t a = 0; a < bins.size(); ++a)
        for (std::size_t b = a + 1; b < bins.size(); ++b)
            if (binRangesMeet<I>(bins[a].ranges, bins[b].ranges))
                pairs += std::string(pairs.empty() ? "" : ", ") + "'" + names[a] + "' and '" +
                         names[b] + "'";
    return pairs;
}

/// The warning of option.detect_overlap about a coverpoint.
inline std::string overlapWarning(std::string_view point, const std::string& pairs) {
    return "coverpoint '" + std::string(point) +
           "' has overlapping bins (detect_overlap): " + pairs;
}

/// What a warning says of values that take no part (19.5.7).
inline constexpr std::string_view kBinValueNotHeld =
    "a coverage bin value that the coverpoint type does not hold takes no part (19.5.7)";
inline constexpr std::string_view kBinRangeNotHeld =
    "only the values of a coverage bin range that the coverpoint type holds take part (19.5.7)";
inline constexpr std::string_view kBinValueUnknown =
    "a coverage bin value with x or z bits that its expression computes, without writing them, "
    "takes no part (19.5.7)";
inline constexpr std::string_view kBinPatternNotHeld =
    "wildcard bin values outside the coverpoint type";

/// A declaration of value bins: `bins b = {...}`, `b[] = {...}` or
/// `b[n] = {...}`, or one of ignored or illegal values.
template <class I> struct DeclaredBins {
    enum class Role : std::uint8_t { Counted, Ignored, Illegal };
    enum class Form : std::uint8_t {
        One,    ///< One bin of all values.
        Each,   ///< `[]`: one bin for each value.
        Shared  ///< `[n]`: `size` bins that share the values out.
    };
    std::string name;
    Role role = Role::Counted;
    Form form = Form::One;
    std::uint64_t size = 0;
    /// The values that the point holds of those in the source, in its order
    /// and with repeats.
    std::vector<BinRange<I>> ranges{};
    /// The values that a `with` clause was asked about, and whether it keeps
    /// each (19.5.1.1); nothing without a clause.
    struct Selection {
        std::vector<I> values;
        std::vector<bool> kept;
    };
    std::optional<Selection> with{};
    /// Of the members of an array on a point of a real expression, which are
    /// the ranges themselves: how the names write them.
    std::vector<std::string> texts{};
};

/// A bin that a declaration makes.
template <class I> struct LaidOutBin {
    std::vector<BinRange<I>> ranges;
    BinName name;
    std::uint32_t declaration = 0;  ///< The index of its declaration.
};

/// What the declarations of the value bins of a point make.
template <class I> struct BinLayout {
    enum class Error : std::uint8_t {
        None,
        TooMany,  ///< More than kLargestBinArray members of an array.
        NoBins    ///< An array of no bins.
    };
    Error error = Error::None;
    std::uint32_t at = 0;                ///< The declaration with the error.
    std::vector<LaidOutBin<I>> bins;     ///< Counted, in order.
    std::vector<LaidOutBin<I>> illegal;  ///< One for each declaration that has values.
    std::vector<BinRange<I>> excluded;   ///< Ignored and illegal values.
    std::vector<BinRange<I>> declared;   ///< Known values of all of them, for `default`.
};

/// Lays out the declarations of value bins (19.5.1). `distributeFirst` is
/// type_option.distribute_first: the values are shared out before the `with`
/// clause takes some away (19.7.1). Excluded values are still in the bins.
template <class I>
BinLayout<I> layOutBins(const BinType<I>& type, std::span<const DeclaredBins<I>> declarations,
                        bool distributeFirst) {
    using N = BinInteger<I>;
    using Form = typename DeclaredBins<I>::Form;
    using Role = typename DeclaredBins<I>::Role;
    BinLayout<I> out;
    const auto single = [](const I& v) { return BinRange<I>{v, v, false, N::hasUnknown(v)}; };
    for (std::uint32_t k = 0; k < declarations.size(); ++k) {
        const auto& d = declarations[k];
        const bool array = d.role == Role::Counted && d.form != Form::One;
        const auto failed = [&](auto error) {
            out.error = error;
            out.at = k;
            return std::move(out);
        };
        // What an array shares out, and whether the bins get each of it.
        std::vector<BinRange<I>> items;
        std::vector<bool> kept;
        auto ranges = d.ranges;
        if (d.with) {
            const bool shareFirst = distributeFirst && d.form == Form::Shared && array;
            ranges.clear();
            for (std::size_t i = 0; i < d.with->values.size(); ++i) {
                auto item = single(d.with->values[i]);
                if (d.with->kept[i]) ranges.push_back(item);
                if (d.with->kept[i] || shareFirst) items.push_back(std::move(item));
            }
            if (shareFirst) kept = d.with->kept;
        } else if (array && !d.texts.empty()) {
            items = ranges;
        } else if (array) {
            const auto members = binMembers<I>(ranges);
            if (!members) return failed(BinLayout<I>::Error::TooMany);
            for (const auto& v : *members)
                items.push_back(single(v));
        }
        for (const auto& range : ranges)
            if (!range.exact) out.declared.push_back(range);
        if (d.role != Role::Counted) {
            out.excluded.insert(out.excluded.end(), ranges.begin(), ranges.end());
            if (d.role == Role::Illegal && !ranges.empty())
                out.illegal.push_back({std::move(ranges), {d.name}, k});
            continue;
        }
        if (!array) {
            if (!ranges.empty()) out.bins.push_back({std::move(ranges), {d.name}, k});
            continue;
        }
        if (d.form == Form::Each) {
            // One bin for each distinct value or interval.
            std::set<std::string> seen;
            for (std::size_t i = 0; i < items.size(); ++i) {
                auto& item = items[i];
                BinName name;
                if (!d.texts.empty()) {
                    // An interval without its high end closes the name.
                    name.text = d.name + "[" + d.texts[i];
                    if (!d.texts[i].ends_with(')')) name.text += ']';
                } else {
                    name = binValueName(d.name, type, item.low, item.low);
                }
                auto key = d.texts.empty() ? N::text(item.low) : d.texts[i];
                if (seen.insert(std::move(key)).second)
                    out.bins.push_back({{std::move(item)}, std::move(name), k});
            }
            continue;
        }
        // An array of a fixed size shares the list out with its repeats.
        // Trailing empty bins do not contribute (19.5.1, 19.11.1).
        if (d.size == 0) return failed(BinLayout<I>::Error::NoBins);
        const auto count = std::min<std::uint64_t>(d.size, items.size());
        const auto per = count ? items.size() / count : 0;
        for (std::size_t i = 0; i < count; ++i) {
            LaidOutBin<I> bin{{}, binIndexName(d.name, i), k};
            const auto end = i + 1 == count ? items.size() : (i + 1) * per;
            for (auto j = i * per; j < end; ++j)
                if (kept.empty() || kept[j]) bin.ranges.push_back(std::move(items[j]));
            // A bin that the with clause leaves nothing is no bin.
            if (!bin.ranges.empty()) out.bins.push_back(std::move(bin));
        }
    }
    return out;
}

/// The bins of `bins name[] = default` or `name[size] = default` on a point
/// of 1 to 64 bits: the known values outside `declared` shared out as those
/// of any array (19.5.1). A size of 0 means `[]`. Nothing if there are more
/// than kLargestBinArray.
template <class I>
std::optional<std::vector<LaidOutBin<I>>>
layOutDefaultBins(const BinType<I>& type, std::string_view name, std::uint64_t size,
                  std::span<const BinRange<I>> declared) {
    if (type.width > 64) return std::nullopt;
    const auto values = otherBinValues<I>(declared, type.width, type.isSigned, kLargestBinArray);
    if (!values) return std::nullopt;
    std::vector<LaidOutBin<I>> out;
    const auto count = size ? std::min<std::uint64_t>(size, values->size()) : values->size();
    const auto per = count ? values->size() / count : 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto end = i + 1 == count ? values->size() : (i + 1) * per;
        std::vector<BinRange<I>> members;
        for (auto j = i * per; j < end; ++j)
            members.push_back({(*values)[j], (*values)[j]});
        const auto& first = (*values)[i * per];
        out.push_back({mergeBinRanges<I>(members),
                       size ? binIndexName(name, i) : binValueName(name, type, first, first), 0});
    }
    return out;
}

/// One item of a transition (19.5.2): the values it takes, and its
/// repetition: kind 0 consecutive (`[*min:max]`), 1 goto (`[->min:max]`),
/// 2 nonconsecutive (`[=min:max]`).
template <class I> struct BinTransitionItem {
    std::span<const BinRange<I>> values;
    std::uint32_t kind = 0, min = 1, max = 1;
};

/// Whether every sequence of samples of a point of 1 to 64 bits that the
/// items of `alternative` match holds, as consecutive samples, a match of
/// one of `excluded`, whose items are consecutive (19.5.5, 19.5.6): such an
/// alternative cannot be matched without matching an excluded transition.
/// Nothing when the check would visit more than `limit` states, or when a
/// wildcard value takes part on a point of more than 16 bits.
template <class I>
std::optional<bool>
binTransitionExcluded(std::span<const BinTransitionItem<I>> alternative,
                      std::span<const std::vector<BinTransitionItem<I>>> excluded,
                      std::uint32_t width, bool isSigned, bool fourState, std::size_t limit) {
    using N = BinInteger<I>;
    if (excluded.empty() || alternative.empty() || width == 0 || width > 64) return false;
    const detail::BinOrder<I> order{width, isSigned};
    // The sets of values the items take: the alternative's, then those of
    // each excluded transition.
    std::vector<std::span<const BinRange<I>>> sets;
    for (const auto& item : alternative)
        sets.push_back(item.values);
    for (const auto& transition : excluded)
        for (const auto& item : transition)
            sets.push_back(item.values);
    // A sample is one value of each class of values that no set tells
    // apart: the intervals between the bounds of the ranges, each value
    // with x or z that a set names, and one other value with x or z.
    bool wildcard = false;
    std::vector<I> exact;
    for (const auto set : sets)
        for (const auto& range : set) {
            wildcard = wildcard || range.wildcard;
            if (range.exact &&
                std::ranges::none_of(exact, [&](const I& v) { return N::same(v, range.low); }))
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
    const auto holds = [&](std::span<const BinRange<I>> set, std::uint64_t k) {
        return std::ranges::any_of(set, [&](const BinRange<I>& range) {
            if (range.exact) return false;
            if (!range.wildcard) return order.key(range.low) <= k && k <= order.key(range.high);
            const auto [mask, bits] = detail::maskOfPattern(range.low);
            return (order.raw(k) & mask) == bits;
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
            in.push_back(std::ranges::any_of(set, [&](const BinRange<I>& range) {
                return range.exact && N::same(range.low, v);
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

/// The most repetitions of an item of a transition.
inline constexpr std::uint32_t kLargestBinRepetition = 65536;
/// The most states that binTransitionExcluded visits for an alternative.
inline constexpr std::size_t kLargestBinExclusion = std::size_t{1} << 20;

/// A declaration of transitions (19.5.2): alternatives of items, each with its
/// values in the order of the source, with repeats, and its repetition as
/// BinTransitionItem has it.
template <class I> struct DeclaredTransitions {
    struct Item {
        std::vector<BinRange<I>> ranges;
        std::uint32_t kind = 0, min = 1, max = 1;
    };
    std::string name;
    typename DeclaredBins<I>::Role role = DeclaredBins<I>::Role::Counted;
    bool array = false;  ///< A bin for each sequence of values.
    std::vector<std::vector<Item>> alternatives;
};

/// What the declarations of the transitions of a point make.
template <class I> struct TransitionLayout {
    enum class Error : std::uint8_t {
        None,
        TooMany,  ///< More than kLargestBinArray bins or members of an item.
        States    ///< binTransitionExcluded has no answer.
    };
    struct Step {
        std::uint32_t set = 0, kind = 0, min = 1, max = 1;
    };
    struct Bin {
        std::uint32_t declaration = 0;
        BinName name;
        std::vector<std::vector<Step>> alternatives;
    };
    Error error = Error::None;
    std::uint32_t at = 0;  ///< The declaration with the error.
    /// The distinct sets of values of the items, and the first declaration
    /// that has each.
    std::vector<std::vector<BinRange<I>>> sets;
    std::vector<std::uint32_t> setOwners;
    /// The declarations that have an alternative whose items all have values,
    /// also when it cannot be matched.
    std::vector<std::uint32_t> declared;
    std::vector<Bin> bins;  ///< Ignored and illegal ones, too, in order.
};

/// Lays out the declarations of transitions. An alternative with an item that
/// is left without values matches nothing and is dropped (19.5.7), and so is
/// one of a counted bin that cannot be matched without matching an excluded
/// transition (19.5.5, 19.5.6). A bin without alternatives is no bin.
template <class I>
TransitionLayout<I> layOutTransitions(const BinType<I>& type,
                                      std::span<const DeclaredTransitions<I>> declarations) {
    using N = BinInteger<I>;
    using Role = typename DeclaredBins<I>::Role;
    using Layout = TransitionLayout<I>;
    using Error = typename Layout::Error;
    Layout out;
    std::uint32_t k = 0;
    const auto failed = [&](Error error, std::uint32_t at) {
        out.error = error;
        out.at = at;
        return std::move(out);
    };
    const auto setOf = [&](std::vector<BinRange<I>> ranges) {
        for (std::size_t s = 0; s < out.sets.size(); ++s)
            if (sameBinRanges<I>(out.sets[s], ranges)) return static_cast<std::uint32_t>(s);
        out.sets.push_back(std::move(ranges));
        out.setOwners.push_back(k);
        return static_cast<std::uint32_t>(out.sets.size() - 1);
    };
    for (; k < declarations.size(); ++k) {
        const auto& d = declarations[k];
        std::vector<const std::vector<typename DeclaredTransitions<I>::Item>*> alternatives;
        for (const auto& alternative : d.alternatives)
            if (std::ranges::none_of(alternative,
                                     [](const auto& item) { return item.ranges.empty(); }))
                alternatives.push_back(&alternative);
        if (alternatives.empty()) continue;
        out.declared.push_back(k);
        if (d.role != Role::Counted || !d.array) {
            auto& bin = out.bins.emplace_back(k, BinName{d.name});
            for (const auto* alternative : alternatives) {
                auto& steps = bin.alternatives.emplace_back();
                for (const auto& item : *alternative)
                    steps.push_back({setOf(item.ranges), item.kind, item.min, item.max});
            }
            continue;
        }
        // Each repetition of an item takes any of its values.
        for (const auto* alternative : alternatives) {
            std::vector<std::vector<std::uint32_t>> sequences{{}};
            for (const auto& item : *alternative) {
                const auto values = binMembers<I>(item.ranges);
                if (!values) return failed(Error::TooMany, k);
                std::vector<std::uint32_t> singles;
                std::set<std::string> seen;
                for (const auto& v : *values)
                    if (seen.insert(N::text(v)).second)
                        singles.push_back(setOf({{v, v, false, N::hasUnknown(v)}}));
                std::vector<std::vector<std::uint32_t>> next;
                for (const auto& prefix : sequences) {
                    std::vector<std::vector<std::uint32_t>> partial{prefix};
                    for (std::uint32_t c = 1; c <= item.max; ++c) {
                        std::vector<std::vector<std::uint32_t>> grown;
                        for (const auto& p : partial)
                            for (const auto v : singles) {
                                if (grown.size() + next.size() >= kLargestBinArray)
                                    return failed(Error::TooMany, k);
                                grown.push_back(p);
                                grown.back().push_back(v);
                            }
                        partial = std::move(grown);
                        if (c >= item.min) next.insert(next.end(), partial.begin(), partial.end());
                    }
                }
                sequences = std::move(next);
            }
            for (const auto& sequence : sequences) {
                if (out.bins.size() >= kLargestBinArray) return failed(Error::TooMany, k);
                auto& bin = out.bins.emplace_back(k, BinName{d.name});
                auto& steps = bin.alternatives.emplace_back();
                for (const auto s : sequence) {
                    bin.name.text += steps.empty() ? "[" : "=>";
                    bin.name.text += binValueText(type, out.sets[s].front().low);
                    steps.push_back({s});
                }
                bin.name.text += ']';
            }
        }
    }
    const auto itemsOf = [&](const std::vector<typename Layout::Step>& steps) {
        std::vector<BinTransitionItem<I>> items;
        items.reserve(steps.size());
        for (const auto& s : steps)
            items.push_back({out.sets[s.set], s.kind, s.min, s.max});
        return items;
    };
    std::vector<std::vector<BinTransitionItem<I>>> excluded;
    for (const auto& bin : out.bins)
        if (declarations[bin.declaration].role != Role::Counted)
            for (const auto& steps : bin.alternatives)
                excluded.push_back(itemsOf(steps));
    if (excluded.empty()) return out;
    std::optional<std::uint32_t> unknown;
    std::erase_if(out.bins, [&](auto& bin) {
        if (declarations[bin.declaration].role != Role::Counted || unknown) return false;
        std::erase_if(bin.alternatives, [&](const auto& steps) {
            const auto never =
                binTransitionExcluded<I>(itemsOf(steps), excluded, type.width, type.isSigned,
                                         type.fourState, kLargestBinExclusion);
            if (!never && !unknown) unknown = bin.declaration;
            return never.value_or(false);
        });
        return bin.alternatives.empty();
    });
    if (unknown) return failed(Error::States, *unknown);
    return out;
}
}  // namespace kirimasim::sir
