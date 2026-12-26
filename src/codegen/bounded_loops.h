// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "known_values.h"
#include <optional>
#include <span>

namespace kirimasim::codegen {
struct BoundedLoops {
    std::vector<bool> latch;
    std::vector<std::uint32_t> extraVisits;
    sir::SlotId slotCounter = sir::kNone;
    explicit BoundedLoops(std::size_t blocks) : latch(blocks), extraVisits(blocks) {}
};

// The loops of a body that keeps scalar locals and never waits: each counts in
// one local with a known number of rounds, and loops can nest. A plan without
// a latch belongs to a body without a loop; nothing is returned for a body
// whose locals or loops generated code cannot take. The caller must also prove
// that removing the latch edges leaves the entire process acyclic.
std::optional<BoundedLoops> frameLoops(const sir::Design&, sir::ProcessId);
// The loops of a function that keeps its values in locals. `constants` are the
// temporaries that are known when code is generated.
std::optional<BoundedLoops> functionLoops(const sir::Design&, const sir::Subroutine&,
                                          const KnownValues& constants);
// A module variable used as an induction counter must have no other writer or
// writable alias. An empty table means the design has unanalysed capabilities.
std::vector<sir::ProcessId> exclusiveSlotOwners(const sir::Design&);
std::optional<BoundedLoops> slotLoops(const sir::Design&, sir::ProcessId,
                                      std::span<const sir::ProcessId> owners);
}  // namespace kirimasim::codegen
