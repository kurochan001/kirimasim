// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "coverage_bins.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/// The bins of a cross (IEEE 1800-2023 19.6): which tuples of bins of its
/// points a select expression chooses. As the rules of coverage_bins.h, they
/// stand here for `front` and for the VM, over an integer type I.
namespace kirimasim::sir {

/// The largest number of tuples of a cross that has bins of its own
/// (ASSERTION_COVERAGE_SPEC, "Crosses of P5.5"), and of the value tuples for
/// which its `with` clauses are evaluated. The kernel takes the same limit.
inline constexpr std::uint64_t kCoverageCrossTuples = std::uint64_t{1} << 20;

/// Inclusive ranges of the ordinals of a point's bins, and one list of them
/// for each point of a cross.
using CrossRanges = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
using CrossBox = std::vector<CrossRanges>;

/// The bins of one point that a cross takes: its value bins, then its counted
/// transition bins, whose values are those of their last items (19.6.1).
template <class I> struct CrossAxis {
    struct Bin {
        std::uint32_t declaration = 0;  ///< Which `bins` of the point declares it.
        std::vector<BinRange<I>> values;
    };
    std::vector<Bin> bins;
    /// The values of a point of more than 64 bits are not counted.
    bool counted = true;
};

/// The sets of bin tuples over the points of a cross. A set has one element
/// for each tuple, the bins of the first point most significant.
template <class I> class CrossTuples {
public:
    using Set = std::vector<std::uint8_t>;
    enum class Error : std::uint8_t {
        None,
        Uncounted,   ///< The values of a point of more than 64 bits.
        TooMany,     ///< A bin with too many values for a `with` clause.
        Exhausted,   ///< `with` clauses over too many value tuples in all.
        Unanswered,  ///< The filter of a `with` clause gave no answer.
    };

    /// Nothing if there are more than kCoverageCrossTuples tuples.
    static std::optional<CrossTuples> over(std::vector<CrossAxis<I>> axes) {
        CrossTuples out;
        for (const auto& axis : axes) {
            out.count_ *= axis.bins.size();
            if (out.count_ > kCoverageCrossTuples) return std::nullopt;
        }
        out.stride_.assign(axes.size(), 1);
        for (std::size_t k = axes.size(); k-- > 1;)
            out.stride_[k - 1] = out.stride_[k] * axes[k].bins.size();
        out.axes_ = std::move(axes);
        return out;
    }

    /// The name of the cross: every tuple.
    Set all() const { return Set(count_, 1); }

    /// `binsof` (19.6.1): the bins of a point, or of one declaration of it,
    /// whose values meet `list`, if there is one.
    Set binsOf(std::size_t axis, std::optional<std::uint32_t> declaration,
               const std::vector<BinRange<I>>* list) const {
        const auto& bins = axes_[axis].bins;
        Set chosen;
        chosen.reserve(bins.size());
        for (const auto& bin : bins)
            chosen.push_back((!declaration || bin.declaration == *declaration) &&
                             (!list || binRangesMeet<I>(bin.values, *list)));
        Set out(count_);
        for (std::size_t t = 0; t < count_; ++t)
            out[t] = chosen[component(t, axis)];
        return out;
    }

    /// The bins of a point with these ordinals.
    Set ofOrdinals(std::size_t axis, const CrossRanges& ordinals) const {
        Set out(count_);
        for (std::size_t t = 0; t < count_; ++t)
            out[t] = std::ranges::any_of(ordinals, [&, b = component(t, axis)](const auto& range) {
                return b >= range.first && b <= range.second;
            });
        return out;
    }

    static void complement(Set& set) {
        for (auto& b : set)
            b = !b;
    }
    static void intersect(Set& set, const Set& other) {
        for (std::size_t t = 0; t < set.size(); ++t)
            set[t] = set[t] && other[t];
    }
    static void unite(Set& set, const Set& other) {
        for (std::size_t t = 0; t < set.size(); ++t)
            set[t] = set[t] || other[t];
    }

    /// A `with` clause (19.6.1.2): keeps the tuples of `set` of which at least
    /// `need` value tuples, or all without it, satisfy `filter`. The filter
    /// gets one value for each of the points `used`, which the clause reads,
    /// and the position of these values among all that `set` has; it answers
    /// nothing if it cannot.
    template <class Filter>
    Error with(Set& set, std::span<const std::size_t> used, std::optional<std::uint64_t> need,
               const Filter& filter) {
        std::vector<std::vector<I>> values(used.size());
        std::size_t position = 0;
        for (std::size_t t = 0; t < count_; ++t) {
            if (!set[t]) continue;
            // Value tuples count with every value of the points the clause
            // does not read; only whether there are `need` of them matters.
            std::uint64_t others = 1;
            for (std::size_t k = 0; k < axes_.size(); ++k) {
                if (std::ranges::find(used, k) != used.end()) continue;
                if (!axes_[k].counted) return Error::Uncounted;
                const auto limit = need ? static_cast<std::size_t>(
                                              std::min<std::uint64_t>(*need, kCoverageCrossTuples))
                                        : 1;
                const auto m = members(t, k, limit);
                others = std::min<std::uint64_t>(others * (m ? m->size() : limit + 1),
                                                 std::uint64_t{1} << 40);
            }
            bool empty = others == 0;
            std::size_t tuples = empty ? 0 : 1;
            for (std::size_t u = 0; u < used.size() && !empty; ++u) {
                if (!axes_[used[u]].counted) return Error::Uncounted;
                auto m = members(t, used[u], budget_);
                if (!m) return Error::TooMany;
                values[u] = std::move(*m);
                empty = values[u].empty();
                tuples =
                    std::min<std::uint64_t>(tuples * values[u].size(), kCoverageCrossTuples + 1);
            }
            std::uint64_t satisfied = 0;
            bool every = !empty;
            std::vector<std::size_t> at(used.size(), 0);
            std::vector<const I*> tuple(used.size());
            for (std::size_t n = 0; !empty; ++n) {
                if (budget_-- == 0) return Error::Exhausted;
                for (std::size_t u = 0; u < used.size(); ++u)
                    tuple[u] = &values[u][at[u]];
                const std::optional<bool> kept =
                    filter(std::span<const I* const>(tuple), position + n);
                if (!kept) return Error::Unanswered;
                if (*kept)
                    satisfied += others;
                else
                    every = false;
                if (need ? satisfied >= *need : !every) break;
                if (!advance(at, [&](std::size_t u) { return values[u].size(); })) break;
            }
            position += empty ? 0 : tuples;
            set[t] = need ? satisfied >= *need : every;
        }
        return Error::None;
    }

    /// A set expression (19.6.1.4): the tuples that hold at least `need` of
    /// the value tuples, or that have no others without it. Equal value
    /// tuples count once.
    Error holding(const std::vector<std::vector<I>>& tuples, std::optional<std::uint64_t> need,
                  Set& out) const {
        std::map<std::vector<std::string>, const std::vector<I>*> distinct;
        for (const auto& tuple : tuples) {
            std::vector<std::string> key;
            key.reserve(tuple.size());
            for (const auto& v : tuple)
                key.push_back(BinInteger<I>::text(v));
            distinct.try_emplace(std::move(key), &tuple);
        }
        std::vector<std::uint32_t> present(count_, 0);
        std::vector<std::vector<std::size_t>> bins(axes_.size());
        for (const auto& [key, tuple] : distinct) {
            bool any = true;
            for (std::size_t k = 0; k < axes_.size(); ++k) {
                bins[k].clear();
                const auto& v = (*tuple)[k];
                const BinRange<I> single{v, v, false, BinInteger<I>::hasUnknown(v)};
                for (std::size_t b = 0; b < axes_[k].bins.size(); ++b)
                    if (binRangesMeet<I>(std::span(&single, 1), axes_[k].bins[b].values))
                        bins[k].push_back(b);
                any = any && !bins[k].empty();
            }
            if (!any) continue;
            std::vector<std::size_t> at(axes_.size(), 0);
            do {
                std::size_t t = 0;
                for (std::size_t k = 0; k < axes_.size(); ++k)
                    t += bins[k][at[k]] * stride_[k];
                ++present[t];
            } while (advance(at, [&](std::size_t k) { return bins[k].size(); }));
        }
        out.assign(count_, 0);
        for (std::size_t t = 0; t < count_; ++t) {
            if (!present[t]) continue;
            if (need) {
                out[t] = present[t] >= *need;
                continue;
            }
            // `$`: every value tuple of the bin tuple is in the set.
            std::uint64_t size = 1;
            for (std::size_t k = 0; k < axes_.size() && size <= present[t]; ++k) {
                if (!axes_[k].counted) return Error::Uncounted;
                const auto m = members(t, k, present[t]);
                size *= m ? m->size() : present[t] + std::uint64_t{1};
            }
            out[t] = size == present[t];
        }
        return Error::None;
    }

    /// Boxes whose union is a set. Bins of a point whose slices hold the same
    /// tuples share one box.
    std::vector<CrossBox> boxes(const Set& set) const {
        std::vector<CrossBox> out;
        if (count_) compress(set, 0, out);
        return out;
    }

private:
    CrossTuples() = default;

    std::size_t component(std::size_t t, std::size_t axis) const {
        return (t / stride_[axis]) % axes_[axis].bins.size();
    }
    /// The distinct values of the bin of a tuple, or nothing if there are more
    /// than `limit`.
    std::optional<std::vector<I>> members(std::size_t t, std::size_t axis,
                                          std::size_t limit) const {
        return distinctBinValues<I>(axes_[axis].bins[component(t, axis)].values, limit);
    }
    /// The next of all choices, the last position fastest; false after the
    /// last one.
    template <class Size> static bool advance(std::vector<std::size_t>& at, const Size& size) {
        for (std::size_t k = at.size(); k-- > 0;) {
            if (++at[k] < size(k)) return true;
            at[k] = 0;
        }
        return false;
    }
    void compress(std::span<const std::uint8_t> set, std::size_t axis,
                  std::vector<CrossBox>& out) const {
        if (axis == axes_.size()) {
            if (set[0]) out.emplace_back();
            return;
        }
        const auto n = static_cast<std::uint32_t>(axes_[axis].bins.size());
        const auto stride = stride_[axis];
        std::map<std::vector<std::uint8_t>, std::size_t> index;
        std::vector<std::pair<std::vector<std::uint8_t>, CrossRanges>> groups;
        for (std::uint32_t v = 0; v < n; ++v) {
            const auto slice = set.subspan(v * stride, stride);
            if (std::ranges::none_of(slice, [](std::uint8_t b) { return b != 0; })) continue;
            std::vector<std::uint8_t> key(slice.begin(), slice.end());
            const auto [it, added] = index.try_emplace(key, groups.size());
            if (added) groups.emplace_back(std::move(key), CrossRanges{});
            auto& ranges = groups[it->second].second;
            if (!ranges.empty() && ranges.back().second + 1 == v)
                ranges.back().second = v;
            else
                ranges.emplace_back(v, v);
        }
        for (const auto& [slice, ranges] : groups) {
            std::vector<CrossBox> rest;
            compress(slice, axis + 1, rest);
            for (auto& box : rest) {
                box.insert(box.begin(), ranges);
                out.push_back(std::move(box));
            }
        }
    }

    std::vector<CrossAxis<I>> axes_;
    std::vector<std::size_t> stride_;
    std::size_t count_ = 1;
    /// At most this many value tuples go through the `with` clauses.
    std::size_t budget_ = kCoverageCrossTuples;
};
}  // namespace kirimasim::sir
