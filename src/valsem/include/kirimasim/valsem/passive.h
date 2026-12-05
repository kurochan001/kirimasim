// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Enumerated reference for approved MOS/switch contract 1/3/5/6.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "kirimasim/valsem/mos.h"

namespace kirimasim::valsem {
enum class Conduction : std::uint8_t { Off, On, Uncertain };
Conduction passiveConduction(Logic control, bool activeHigh);
struct PassiveEdge {
    std::uint32_t first = 0, second = 0;
    StrengthTransfer transfer = StrengthTransfer::Nonresistive;
    Conduction state = Conduction::On;
};
struct PassiveRoot {
    std::uint32_t node = 0;
    Signal value;
};
/// Enumerate edge worlds, root points and simple paths separately, then
/// resolve each destination's physical roots before taking the final hull.
/// Net kinds have no implicit roots; callers materialize those explicitly.
/// Invalid input or multiple possible physical roots at a uwire give nothing.
std::optional<std::vector<Signal>> resolvePassive(std::span<const NetKind> kinds,
                                                  std::span<const PassiveRoot> roots,
                                                  std::span<const PassiveEdge> edges);
/// Optional force per node. Empty means no forces; otherwise the size must
/// match kinds. Validate underlying uwire ownership before suppressing forced
/// local roots. Each force is one virtual strong root, with an exact readout
/// at its node; remote roots still traverse that node.
std::optional<std::vector<Signal>> resolvePassive(std::span<const NetKind> kinds,
                                                  std::span<const PassiveRoot> roots,
                                                  std::span<const PassiveEdge> edges,
                                                  std::span<const std::optional<Logic>> forced);

/// The charge of one node (P6 M5, VALUE_SEMANTICS.md 5.7): its size on the
/// scale of 5.2 (small 1, medium 2, large 4), 0 for a node that is not a
/// trireg, and the value it holds.
struct Charge {
    std::uint8_t size = 0;
    Logic stored = Logic::X;
};
struct ChargedNetwork {
    std::vector<Signal> values;
    std::vector<Logic> stored;  ///< The held values after this resolution.
    std::vector<bool> driven;   ///< Whether a driver reaches the node in some world.
};
/// One resolution of a network with trireg nodes (UNSPECIFIED_BEHAVIOR.md
/// O16). In each world of the uncertain edges: the drivers' range P of each
/// node, as resolvePassive gives it with the edges fixed; then the charge C
/// that the trireg nodes whose P may be z hold, routed only through nodes
/// whose P may be z; then P where it cannot be z, C where P is z, and the
/// hull of P without its z end and C where P is L or H and C is not z. The
/// value is the hull over the worlds; a trireg node holds its four-state
/// value. `charges` is empty or has one row per node.
std::optional<ChargedNetwork> resolveCharged(std::span<const NetKind> kinds,
                                             std::span<const Charge> charges,
                                             std::span<const PassiveRoot> roots,
                                             std::span<const PassiveEdge> edges,
                                             std::span<const std::optional<Logic>> forced);
}  // namespace kirimasim::valsem
