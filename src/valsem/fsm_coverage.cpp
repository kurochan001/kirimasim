// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/valsem/fsm_coverage.h"

#include <algorithm>

namespace kirimasim::valsem {
FsmHits fsmCoverage(const Value* previous, const Value& now, std::span<const Value> states,
                    std::span<const std::pair<std::size_t, std::size_t>> arcs, bool other) {
    if (previous && previous->bits == now.bits) return {};
    const auto index = [&](const Value& v) {
        if (v.hasUnknown()) return states.size() + other;
        for (std::size_t i = 0; i < states.size(); ++i)
            if (v.bits == states[i].bits) return i;
        return states.size();
    };
    const auto to = index(now);
    FsmHits result{to, std::nullopt};
    if (previous && to < states.size()) {
        const auto from = index(*previous);
        if (from < states.size())
            result.arc = std::ranges::find(arcs, std::pair{from, to}) - arcs.begin();
    }
    return result;
}
}  // namespace kirimasim::valsem
