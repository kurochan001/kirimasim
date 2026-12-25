// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// A generated module (tier 2) attached to a run: the checks of its table
// against the design it was made for, and the binding of its bodies to the
// processes of the run. A direct run attaches the module that it loads, and
// an embedded library the modules linked into it (LIB_EXPORT_SPEC.md 1), in
// this one place.

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/vm/vm.h"

namespace kirimasim::vm {

/// A store of generated code into a variable, as the emitter numbered it.
struct NativeSite {
    std::uint32_t process, ordinal, slot, element, lsb, width, elementWidth, domain;
};

/// What the emitter recorded of a generated module, beside its table: the
/// facts that attaching and binding it need.
struct NativeFacts {
    std::vector<sir::ProcessId> bodies;          ///< In the order of the module's bodies.
    std::vector<sir::ProcessId> waitingCallers;  ///< Sorted.
    bool callsWaitingTasks = false;
    bool hasFusion = false;
    bool codeCoverage = false;        ///< This module emits service 23 probes.
    bool expressionCoverage = false;  ///< Its probes need version 2.
    std::vector<NativeSite> variableSites;
    /// For each body that enters its own waits, which of its entries are
    /// generated.
    std::vector<std::pair<sir::ProcessId, std::vector<bool>>> waitEntries;
    std::vector<std::pair<sir::ProcessId, sir::SlotId>> countedLoopSlots;
    std::vector<sir::ProcessId> checkpointBodies;
};

/// A module whose table agrees with its design.
struct AttachedModule {
    const kirima_module_table* descriptor = nullptr;
    const kirima_fusion_body* fusion = nullptr;
    const kirima_site_module_v1* sites = nullptr;
    const kirima_clock_domain_v2* clock = nullptr;
    const kirima_level_module_v2* levels = nullptr;
};

/// Checks the table of a generated module against `design`, made for the
/// design whose digest is `digest`: its identity and frame layouts, the
/// services its bodies need, and its fusion and variable-site tables. An
/// error message, or empty with `out` set.
[[nodiscard]] std::string attachModule(const sir::VerifiedDesign& design, const NativeFacts& facts,
                                       const kirima_module_table* descriptor,
                                       const std::array<std::uint8_t, 32>& digest,
                                       AttachedModule& out);

/// Binds the bodies of an attached module, and of the alternate module of
/// known two-state values with its guards when there is one, to the
/// processes of `run`, whose islands are already listed.
void bindModules(RunOptions& run, const NativeFacts& regular, const AttachedModule& four,
                 const NativeFacts* known, const AttachedModule* two,
                 const std::vector<KnownIsland>& guards);

}  // namespace kirimasim::vm
