// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// The designs that a library accepts (LIB_EXPORT_SPEC.md 2), decided here
// for `kirimasim lib-create`: the ports of the top, and the constructs that
// would make M schedule an event at a later time than the host's present
// or call outside the design. Every refusal has its position.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "kirimasim/embed/generate.h"
#include "kirimasim/sir/design.h"

namespace kirimasim::embed {

/// A construct that a library refuses, at its position (missing when the
/// design has none for it).
struct Refusal {
    sir::SourceLoc loc;
    std::string message;
};

enum class PortDirection : std::uint8_t { In, Out, InOut, Ref, None };

/// A port of the top as the front reads it (front::TopPort).
struct PortFacts {
    std::string name;
    sir::SourceLoc loc;
    /// None for an interface port or a port with several parts.
    PortDirection direction = PortDirection::None;
    bool integral = false;
    std::uint32_t width = 0;
    bool fourState = false;
    bool scalar = false;
    std::optional<sir::SlotId> slot;
    std::string spelling;  ///< As source text writes it; `name` when empty.
    bool isSigned = false;
};

/// The ports of the library in the order of the top (LIB_EXPORT_SPEC.md 2,
/// "Ports"), with a refusal in `refusals` for each port that it cannot
/// pass. A two-state library (`--state=2`) passes every port as `bit`.
[[nodiscard]] std::vector<PortShape> portShapes(const sir::Design& design,
                                                std::span<const PortFacts> ports, bool twoState,
                                                std::vector<Refusal>& refusals);

/// The constructs of `design` that would schedule an event at a later time
/// than the present, and its foreign calls (LIB_EXPORT_SPEC.md 2, "Time"
/// and "Foreign calls"), in the order of their positions.
[[nodiscard]] std::vector<Refusal> designRefusals(const sir::Design& design);

}  // namespace kirimasim::embed
