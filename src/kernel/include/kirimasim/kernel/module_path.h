// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Scalar module paths: approved specify contract sections 1–8.
#pragma once

#include <algorithm>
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
/// The twelve transitions that 1, 2, 3, 6 or 12 values give (30.5.1, which
/// Table 32-4 repeats for SDF), in the order of ModulePathDelays. A value
/// may be absent (an empty SDF value, P6 M6): a transition that it gives, or
/// whose minimum or maximum names it, is absent too. Other counts: none.
template <class T>
std::optional<std::array<std::optional<T>, 12>>
spreadTransitions(std::span<const std::optional<T>> values) noexcept {
    std::array<std::optional<T>, 12> d{};
    const auto& v = values;
    switch (v.size()) {
        case 1: d.fill(v[0]); return d;
        case 2: d = {v[0], v[1], v[0], v[0], v[1], v[1]}; break;
        case 3: d = {v[0], v[1], v[2], v[0], v[2], v[1]}; break;
        case 6: std::copy(v.begin(), v.end(), d.begin()); break;
        case 12: std::copy(v.begin(), v.end(), d.begin()); return d;
        default: return std::nullopt;
    }
    const auto least = [](const std::optional<T>& a, const std::optional<T>& b) {
        return a && b ? std::optional<T>{std::min(*a, *b)} : std::nullopt;
    };
    const auto most = [](const std::optional<T>& a, const std::optional<T>& b) {
        return a && b ? std::optional<T>{std::max(*a, *b)} : std::nullopt;
    };
    d[6] = least(d[0], d[2]);
    d[7] = most(d[0], d[3]);
    d[8] = least(d[1], d[4]);
    d[9] = most(d[1], d[5]);
    d[10] = most(d[2], d[4]);
    d[11] = least(d[3], d[5]);
    return d;
}
/// Input delays have already been selected, clamped, rounded and scaled.
std::optional<ModulePathDelays> modulePathDelays(std::span<const std::uint64_t> values) noexcept;
/// Logic encoding is 0,1,Z=2,X=3. Equal logic values have zero delay.
std::optional<std::uint64_t> modulePathDelay(const ModulePathDelays& delays, unsigned from,
                                             unsigned to) noexcept;
/// The place in ModulePathDelays of the transition from `from` to `to`, in
/// the same encoding, or 12 when the logic value does not change.
unsigned modulePathTransition(unsigned from, unsigned to) noexcept;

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
    /// P6 M5 (28.16.2, O16): the trireg node that holds this bit's charge
    /// before the delay; its decay to x is published without a delay.
    std::optional<std::uint32_t> held;
};
/// P6 M6 step 3 (SIR's gate-delay rows): a gate whose rise, fall and
/// turn-off delays its table holds, kGateDelayBits two-state bits each,
/// 2^64 being a delay past the largest time; `delayed` when the gate was
/// written with a delay. Until it is, or until the table is written, the
/// gate's delayed writes take effect at once.
inline constexpr std::uint32_t kGateDelayBits = 65;
struct GateDelaySpec {
    SlotId table{0};
    bool delayed = false;
};
/// P6 M6 steps 4 and 5 (SIR's load-point rows, 32.4.4): a load point is
/// the module path row given at `path` to configureModulePaths, the only
/// row of its origin, which publishes at once until the load point is
/// written; `parent` is an earlier load point whose delays it takes until
/// it is written itself. Whenever the component of the strength node
/// `root` resolves, the kernel publishes on the row's origin the node's
/// value, or, unless `whole`, the resolution of the origins `drivers` of
/// the node, as the node's kind resolves them.
inline constexpr std::uint32_t kNoParentLoadPoint = UINT32_MAX;
struct LoadPointSpec {
    std::uint32_t path = 0;
    std::uint32_t parent = kNoParentLoadPoint;
    std::uint32_t root = 0;
    bool whole = true;
    std::span<const std::uint32_t> drivers{};
};
/// Table 28-9: a transition to 1 takes the rise delay, to 0 the fall delay,
/// to z the turn-off delay and to x the smallest. Logic encoding is 0,1,Z=2,
/// X=3; equal logic values (a change of strength alone) take none.
std::optional<std::uint64_t> netDelay(const std::array<std::optional<std::uint64_t>, 3>& delays,
                                      unsigned from, unsigned to) noexcept;
/// Pulse control (P6 M2, 30.7, UNSPECIFIED_BEHAVIOR.md O15): the reject and
/// error limits of a path's transition delays, as percentages of each delay
/// or as ticks. Transitions: ticks for each transition, which only a VPI
/// write gives (P6 M7, Scheduler::writeModulePathDelays).
enum class ModulePathPulseLimits : std::uint8_t { Percent, Ticks, Transitions };
/// P6 M7: the reject and error limits of each of the twelve transitions, in
/// ticks, in the order of ModulePathDelays. P6 M6: a limit marked percent is
/// a percentage of its transition's delay instead (SDF's PATHPULSEPERCENT and
/// the default limits of a delay that SDF gives alone).
struct ModulePathTransitionLimits {
    std::array<std::uint64_t, 12> reject{}, error{};
    std::array<bool, 12> rejectPercent{}, errorPercent{};
};
/// Whether a pulse of `width` ticks is narrower than a limit: `limit` ticks,
/// or `limit` percent of `delay` (at most 100), compared without rounding.
constexpr bool pulseBelow(ModulePathPulseLimits kind, std::uint64_t width, std::uint64_t limit,
                          std::uint64_t delay) noexcept {
    if (kind == ModulePathPulseLimits::Ticks) return width < limit;
    // 100 * width < limit * delay, without overflow: with delay = 100q + r,
    // limit * q is at most the delay.
    const std::uint64_t base = limit * (delay / 100);
    if (width < base) return true;
    const std::uint64_t rest = width - base;
    return rest < 100 && 100 * rest < limit * (delay % 100);
}
/// The whole number of ticks that a limit names (P6 M7, VPI_SPEC.md): `limit`
/// ticks, or the least not below `limit` percent of `delay`. A pulse of
/// `width` ticks is narrower than it exactly when pulseBelow says so.
constexpr std::uint64_t pulseLimitTicks(ModulePathPulseLimits kind, std::uint64_t limit,
                                        std::uint64_t delay) noexcept {
    if (kind == ModulePathPulseLimits::Ticks) return limit;
    return limit * (delay / 100) + (limit * (delay % 100) + 99) / 100;
}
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
    /// P6 M2: the limits of this path's transitions, and the style and
    /// showcancelled setting of its destination bit, which every path of
    /// that bit shares.
    ModulePathPulseLimits pulseLimits = ModulePathPulseLimits::Percent;
    std::uint64_t pulseReject = 100;
    std::uint64_t pulseError = 100;
    bool onDetect = false;
    bool showCancelled = false;
};
}  // namespace kirimasim::kernel
