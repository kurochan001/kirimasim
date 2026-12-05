// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Scalar module paths: approved specify contract sections 1–8.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

/// Internal order: 01,10,0z,z1,1z,z0,0x,x1,1x,x0,xz,zx.
/// No value represents a normalized delay beyond UINT64_MAX ticks.
using ModulePathDelays = std::array<std::optional<std::uint64_t>, 12>;
/// Input delays have already been selected, clamped, rounded and scaled.
std::optional<ModulePathDelays> modulePathDelays(std::span<const std::uint64_t> values) noexcept;
/// Logic encoding is 0,1,Z=2,X=3. Equal logic values have zero delay.
std::optional<std::uint64_t> modulePathDelay(const ModulePathDelays& delays, unsigned from,
                                             unsigned to) noexcept;

/// Any change, posedge, negedge, or `edge` (either of the two, 9.4.2).
enum class ModulePathEdge : std::uint8_t { Any, Pos, Neg, Both };
enum class ModulePathEnable : std::uint8_t { Always, Condition, IfNone };
inline constexpr std::uint32_t kNoModulePathCondition = UINT32_MAX;
/// A static read-only evaluator; false propagates an existing execution error.
struct ModulePathEvaluator {
    bool (*read)(void*, std::uint32_t, W4&) noexcept = nullptr;
    void* user = nullptr;
    std::uint32_t count = 0;
};
/// A delay declared on a net (P6 M1, UNSPECIFIED_BEHAVIOR.md O13): its
/// rise, fall and turn-off delays (28.16), already selected, rounded and
/// scaled, for one bit of the net. `origin` is the relay's driver of that
/// bit, which publishes the resolved value of the net's drivers. No value
/// is a delay beyond UINT64_MAX ticks.
struct NetDelaySpec {
    std::uint32_t origin = 0;
    std::array<std::optional<std::uint64_t>, 3> delays{};
};
/// Table 28-9: a transition to 1 takes the rise delay, to 0 the fall delay,
/// to z the turn-off delay and to x the smallest. Logic encoding is 0,1,Z=2,
/// X=3; equal logic values (a change of strength alone) take none.
std::optional<std::uint64_t> netDelay(const std::array<std::optional<std::uint64_t>, 3>& delays,
                                      unsigned from, unsigned to) noexcept;
/// Fast implementation of the independent valsem path-enable rule.
inline bool modulePathEnabled(W4 value) noexcept { return ((value.a | value.b) & 1U) != 0; }
struct ModulePathSpec {
    SlotBits source;           ///< One bit of a four-state slot.
    std::uint32_t origin = 0;  ///< The relay's driver of one destination bit (O12).
    ModulePathEdge edge = ModulePathEdge::Any;
    ModulePathDelays delays{};
    ModulePathEnable enable = ModulePathEnable::Always;
    std::uint32_t condition = kNoModulePathCondition;
    std::uint32_t group = kNoModulePathCondition;
    /// The terminals as written, distinct when ports share physical storage;
    /// one names a declaration's bits, and its rows share a slot and element.
    std::uint32_t sourceIdentity = kNoModulePathCondition;
    std::uint32_t destinationIdentity = kNoModulePathCondition;
};
}  // namespace kirimasim::kernel
