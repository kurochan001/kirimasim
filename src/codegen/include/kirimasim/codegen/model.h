// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/analysis/islands.h"
#include <span>

namespace kirimasim::codegen {
/// Verified process-frame cells supported by generated counted loops.
inline bool supportsLoopField(const sir::FrameVar& field) {
    return field.home == sir::FrameHome::Ordinary &&
           (field.type == sir::s2(32) || field.type == sir::u2(32)) && field.dims.empty() &&
           !field.readonly && field.captureSource == sir::kNone &&
           field.activationScope == sir::kNone;
}

inline bool supportsWaitingField(const sir::FrameVar& field) {
    return field.home == sir::FrameHome::Ordinary && sir::isIntegral(field.type) &&
           field.type.width <= 64 && field.dims.empty() && !field.readonly &&
           field.captureSource == sir::kNone && field.activationScope == sir::kNone;
}

/// An entry of a body that waits, kept on the VM (CODEGEN_SPEC, entries).
struct VmSegment {
    std::uint32_t block = 0;  ///< The entry's first block.
    std::string reason;
};

struct BodyEmission {
    bool attempted = false;
    std::string rejection;
    /// For a body that waits and is generated in part, the entries kept on
    /// the VM in block order.
    std::vector<VmSegment> vmSegments;
};

/// For a body that enters its own waits, whether each entry runs generated
/// code, by token: 0 is the body's entry and 1 + b the continuation block b
/// of a wait (CODEGEN_SPEC, entries).
struct WaitEntries {
    sir::ProcessId process;
    std::vector<bool> generated;
};

struct CountedLoopSlot {
    sir::ProcessId process;
    sir::SlotId slot;
};

struct VariableSite {
    std::uint32_t process, ordinal, slot, element, lsb, width, elementWidth, domain;
};

struct Model {
    std::vector<VariableSite> variableSites;
    std::string source;
    bool hasFusion = false;
    bool hasClock = false;
    bool codeCoverage = false;        ///< This module emits service 23 probes.
    bool expressionCoverage = false;  ///< Its probes need version 2.
    bool hasLevels = false;           ///< It carries level functions (service 24).
    /// Bodies the VM binds to a process activation: callers of a waiting task
    /// (service 22) and bodies that enter their own waits (RUNTIME_ABI 4.3).
    std::vector<sir::ProcessId> waitingCallers;
    bool callsWaitingTasks = false;        ///< Some body requires service 22.
    bool ownWaits = false;                 ///< Some body registers its own waits.
    std::vector<WaitEntries> waitEntries;  ///< One per body that enters its own waits.
    std::vector<sir::ProcessId> bodies;
    std::vector<CountedLoopSlot> countedLoopSlots;
    std::vector<sir::ProcessId> checkpointBodies;  ///< Replay original SIR branch checkpoints.
    /// Island members retained on the VM, in process order (P15 M1).
    std::vector<sir::ProcessId> fallbackMembers;
    /// Optional diagnostics for the regular model, indexed by SIR process ID.
    std::vector<BodyEmission> emissions;
};
/// Emit deterministic C++20 for eligible members. A finite longest
/// path inside the member bounds the instruction budget on every evaluation.
struct EmissionOptions {
    bool includeOrdinary = false;
    bool allowWaitingTasks = false;
    bool allowFrameLoops = false;
    bool allowScalarFunctions = false;
    bool approximateTwoState = false;
    bool reportEmissions = false;
    bool checkFusion = false;
    /// The runtime must retain the full iteration table when binding a
    /// partial island. An empty span requests whole-island fallback.
    std::span<const analysis::IterationRow> iterations = {};
    /// The design digest the run has computed, which the table is checked
    /// against; computed again when absent (CODEGEN_SPEC, P7 W3).
    const analysis::Digest* design = nullptr;
};
Model emitModel(const sir::VerifiedDesign&, const analysis::TableData&, std::uint64_t maxSteps,
                bool checkBounds, EmissionOptions options = {});
struct KnownIsland {
    std::uint32_t island;
    std::vector<sir::SlotRange> inputs;
};
struct KnownModel {
    Model model;
    std::vector<KnownIsland> guards;
};
/// A second instance of the same C module ABI. Guards include internal state
/// the island may read. Only islands closed over known inputs have an entry.
KnownModel emitKnownModel(const sir::VerifiedDesign&, const analysis::TableData&,
                          std::uint64_t maxSteps, bool checkBounds, bool checkFusion = false,
                          const analysis::Digest* design = nullptr);
}  // namespace kirimasim::codegen
