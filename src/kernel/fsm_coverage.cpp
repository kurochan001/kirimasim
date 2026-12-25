// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"

#include <algorithm>

#include "kirimasim/kernel/bits.h"

namespace kirimasim::kernel {
void Coverage::bindFsm(const Store& store, std::vector<FsmPart> parts, std::uint32_t first,
                       std::vector<std::vector<std::uint64_t>> states,
                       std::vector<std::pair<std::uint32_t, std::uint32_t>> arcs, bool other,
                       bool unknown) {
    std::uint32_t width = 0;
    for (const auto& part : parts)
        width += part.width;
    const auto& layout = store.layout(parts.front().slot);
    const bool whole = parts.size() == 1 && width == layout.width;
    // The copy of the parts has both planes, whatever the slots have.
    const bool four = !whole || layout.domain == Domain::Four;
    const auto n = wordsFor(width);
    fsms_.push_back({std::move(parts), whole, four, first, std::move(states), std::move(arcs),
                     other, unknown, std::vector<std::uint64_t>(four ? 2 * n : n),
                     std::vector<std::uint64_t>(n), std::vector<std::uint64_t>(whole ? 0 : 2 * n)});
}

void Coverage::sampleFsms(const Store& store) {
    for (auto& f : fsms_) {
        // Compare both planes. X to Z counts even though both classify as unknown.
        const auto* data = store.element(f.parts.front().slot, 0);
        if (!f.whole) {
            std::uint32_t at = 0;
            for (auto i = f.parts.rbegin(); i != f.parts.rend(); ++i) {
                const auto& part = *i;
                const unsigned planes = store.layout(part.slot).domain == Domain::Four ? 2 : 1;
                const auto* from = store.element(part.slot, 0);
                for (unsigned plane = 0; plane < planes; ++plane)
                    copyBits(f.copy.data() + plane, 2, at, from + plane, planes, part.offset,
                             part.width);
                at += part.width;
            }
            data = f.copy.data();
        }
        if (f.sampled && std::equal(f.previous.begin(), f.previous.end(), data)) continue;
        f.sampled = true;
        std::copy_n(data, f.previous.size(), f.previous.begin());
        bool xz = false;
        for (std::size_t i = 0; i < f.value.size(); ++i) {
            f.value[i] = data[f.four ? 2 * i : i];
            if (f.four && data[2 * i + 1]) xz = true;
        }
        const auto n = f.states.size();
        const auto from = std::exchange(f.last, UINT32_MAX);
        if (xz) {
            hitCode(f.first + n + f.other);
            continue;
        }
        const auto less = [](const auto& a, const auto& b) {
            return std::lexicographical_compare(a.rbegin(), a.rend(), b.rbegin(), b.rend());
        };
        const auto state = std::lower_bound(f.states.begin(), f.states.end(), f.value, less);
        if (state == f.states.end() || *state != f.value) {
            hitCode(f.first + n);
            continue;
        }
        f.last = static_cast<std::uint32_t>(state - f.states.begin());
        hitCode(f.first + f.last);
        if (from == UINT32_MAX) continue;
        const auto key = std::pair{from, f.last};
        const auto arc = std::ranges::lower_bound(f.arcs, key);
        const auto offset = arc != f.arcs.end() && *arc == key
                                ? static_cast<std::size_t>(arc - f.arcs.begin())
                                : f.arcs.size();
        hitCode(f.first + n + f.other + f.unknown + offset);
    }
}
}  // namespace kirimasim::kernel
