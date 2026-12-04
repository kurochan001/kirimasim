// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_ranges.h"

#include <algorithm>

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

void excludeCoverageValues(std::vector<std::vector<CoverageRange>>& bins,
                           std::span<const CoverageRange> excluded) {
    if (excluded.empty()) return;
    std::vector<SVInt> removed;
    for (const auto& range : excluded)
        appendPatterns(range, removed);
    for (auto& bin : bins) {
        std::vector<SVInt> current;
        for (const auto& range : bin)
            appendPatterns(range, current);
        std::vector<SVInt> next;
        for (const auto& pattern : removed) {
            next.clear();
            for (const auto& value : current)
                subtractPattern(value, pattern, next);
            current.swap(next);
            if (current.empty()) break;
        }
        bin.clear();
        for (const auto& value : current)
            bin.push_back({value, value, value.hasUnknown()});
    }
    std::erase_if(bins, [](const auto& bin) { return bin.empty(); });
}
}  // namespace kirimasim::front
