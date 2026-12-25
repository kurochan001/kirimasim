// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <span>

#include "kirimasim/sir/verify.h"

namespace kirimasim::sir {
using ModulePathDelays = std::array<std::optional<std::uint64_t>, 12>;
/// Normalize 1/2/3/6/12 selected delays; a missing value is positive overflow.
std::optional<ModulePathDelays>
normalizeModulePathDelays(std::span<const std::optional<std::uint64_t>> values);
std::vector<VerifyError> verifyModulePaths(const Design& design);
/// P6 M7: a terminal as written names a declaration of `instance` with a
/// selection, or an expression with none (SIR_SPEC.md 6).
bool writtenTerminalValid(const Design& design, const WrittenTerminal& terminal,
                          InstanceId instance);
/// The `net-delay` rows (P6 M1, O13): each names a whole physical four-state
/// net, once, with no switch joining it, and the relay that owns every
/// process driver of the net, one per bit in order from `origin`.
std::vector<VerifyError> verifyNetDelays(const Design& design);
/// Whether `inner` is `outer` or one of its descendants: a driver in it is
/// inside the cell that `outer` is (P6 M1; UNSPECIFIED_BEHAVIOR.md O12).
bool insideInstance(const Design& design, InstanceId inner, InstanceId outer);

/// One source bit of a module path and the origin of one destination bit.
struct ModulePathBit {
    SlotRange source;  ///< One bit.
    StrengthOriginId origin = kNone;
};
/// The bit pairs of a row (O12): `=>` pairs the bits counted from the right
/// end of each terminal, `*>` every source bit with every destination bit
/// (30.4.5); an edge-sensitive row takes its events from the source's
/// rightmost bit alone (30.4.3). The one place that pairs bits, for every
/// tier.
std::vector<ModulePathBit> modulePathBits(const ModulePath& path);
/// `$setup` and the others, as a report names a timing check.
std::string_view timingCheckName(TimingCheckKind kind);
/// The number of limits that a check of this kind takes (31.3, 31.4).
unsigned timingCheckLimits(TimingCheckKind kind);
/// The type in the object model of what gives delays: 37.35, 37.39, 37.40.
enum class DelayedObject : std::uint8_t { Primitive, Path, Check };
/// Whether `row` is UINT32_MAX or a row for such an object.
bool delayedRow(const Design& design, std::uint32_t row, DelayedObject kind);
/// The opposite edge of `$width` and `$nochange`: each transition reversed.
std::uint8_t reversedTimingEdges(std::uint8_t edges);
std::vector<VerifyError> verifyTimingChecks(const Design& design);
/// The `gate-delay` rows (P6 M6 step 3): each names a continuous process
/// of its instance with a delayed write, once, and a table of its own of
/// 3 * kGateDelayBits two-state bits; each port it drives is named.
std::vector<VerifyError> verifyGateDelays(const Design& design);
/// The `interconnect-net` and `load-point` rows (P6 M6 step 4): each load
/// point is one bit of a wire or tri net of its own, which only its relay,
/// a continuous process, drives, through an origin of its own; its net is
/// a four-state bit with a name for each port of a load point on it; an
/// enclosing load point comes before it, on the same net.
std::vector<VerifyError> verifyLoadPoints(const Design& design);
}  // namespace kirimasim::sir
