// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include "kirimasim/valsem/value.h"

namespace kirimasim::valsem {
/// Indices into the state and arc rows separately, including catch-all rows.
struct FsmHits {
    std::optional<std::size_t> state, arc;
};

/// VALUE_SEMANTICS, "FSM coverage". A null previous sample starts the sequence.
FsmHits fsmCoverage(const Value* previous, const Value& now, std::span<const Value> states,
                    std::span<const std::pair<std::size_t, std::size_t>> arcs, bool other);
}  // namespace kirimasim::valsem
