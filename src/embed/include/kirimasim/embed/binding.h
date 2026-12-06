// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// What a direct run gives its VM beside the design, carried into a library
// (LIB_EXPORT_SPEC.md 1: the library is a direct run of the same SIR): the
// islands of the analysis, the facts of the generated modules linked into
// the library, the limits of a direct run without options, and the
// waveform options of `lib-create` with the version that made it. `lib-create`
// computes them as a direct run does and writes them as text; the core reads
// them back, so that the library needs neither the analysis nor the
// generator.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/vm/native_module.h"
#include "kirimasim/vm/vm.h"

namespace kirimasim::embed {

/// The limits of a direct run (CLI.md 2.6), as the driver's defaults set them.
struct RunLimits {
    std::uint64_t maxSteps = 0;
    std::uint64_t maxZeroDelay = 0;
    std::uint64_t maxSlotEvents = 0;
    std::uint64_t maxSccIter = 0;
    std::uint64_t maxProcs = 0;
};

struct Binding {
    RunLimits limits;
    /// "kirimasim <version>" of the kirimasim that made the library, for
    /// the header of its dumps (WAVEFORM.md 8).
    std::string version;
    /// `lib-create`'s --wave, --wave-scope and --wave-glitches (CLI.md 1).
    std::string waveFile;
    std::vector<std::string> waveScopes;
    bool waveGlitches = false;
    /// The island members, without their generated bodies.
    std::vector<vm::IslandMember> islands;
    /// With `--tier=native`: the digest of the design the modules were made
    /// for, and their facts; `known` only when the library holds the module
    /// of known two-state values.
    bool native = false;
    std::array<std::uint8_t, 32> digest{};
    vm::NativeFacts regular;
    bool hasKnown = false;
    vm::NativeFacts known;
    std::vector<vm::KnownIsland> guards;
};

/// The text of a binding (one record per line, numbers in decimal).
[[nodiscard]] std::string bindingText(const Binding& binding);

/// Reads the text of a binding. False, with `error` set, when the text is
/// not one that bindingText writes.
[[nodiscard]] bool parseBinding(std::string_view text, Binding& out, std::string& error);

/// Whether every process, slot and subroutine that `binding` names is one
/// of `design`. An error message, or empty.
[[nodiscard]] std::string checkBinding(const sir::Design& design, const Binding& binding);

}  // namespace kirimasim::embed
