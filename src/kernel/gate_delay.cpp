// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Gate tables (P6 M6 step 3, SIR_SPEC.md "gate-delay"): the one place that
// reads and writes the delays of a gate that SDF's DEVICE annotates.

#include <algorithm>
#include <new>
#include <stdexcept>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/sim.h"

namespace kirimasim::kernel {
namespace {

constexpr std::uint32_t kTableBits = 3 * kGateDelayBits;

/// The `k`th delay of a table's words: none when it is 2^64 or more.
std::optional<std::uint64_t> field(const std::uint64_t* words, std::uint32_t k) {
    const std::uint32_t at = k * kGateDelayBits;
    std::uint64_t low = words[at / 64] >> (at % 64);
    if (at % 64 != 0) low |= words[at / 64 + 1] << (64 - at % 64);
    const std::uint32_t top = at + 64;
    if (((words[top / 64] >> (top % 64)) & 1) != 0) return std::nullopt;
    return low;
}

}  // namespace

bool Scheduler::configureGateDelays(std::span<const GateDelaySpec> gates) noexcept {
    if (begun_ || !gates_.empty() || gates.size() >= UINT32_MAX) return false;
    try {
        std::pmr::vector<GateState> staged(ctx_.heap().memoryResource());
        staged.reserve(gates.size());
        for (const auto& gate : gates) {
            if (gate.table.index() >= store_.size()) return false;
            const auto& l = store_.layout(gate.table);
            if (l.elements != 1 || l.domain != Domain::Two || l.width != kTableBits) return false;
            staged.push_back({gate, 0});
        }
        gates_.swap(staged);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}

bool Scheduler::gateDelayed(std::uint32_t gate) const noexcept {
    return gate < gates_.size() && (gates_[gate].spec.delayed || gates_[gate].writes != 0);
}

std::uint64_t Scheduler::gateWrites(std::uint32_t gate) const noexcept {
    return gate < gates_.size() ? gates_[gate].writes : 0;
}

std::optional<std::array<std::optional<std::uint64_t>, 3>>
Scheduler::gateDelays(std::uint32_t gate) const noexcept {
    if (gate >= gates_.size()) return std::nullopt;
    const std::uint64_t* words = store_.element(gates_[gate].spec.table, 0);
    return std::array<std::optional<std::uint64_t>, 3>{field(words, 0), field(words, 1),
                                                       field(words, 2)};
}

StrengthError
Scheduler::writeGateDelays(std::uint32_t gate,
                           const std::array<std::optional<std::uint64_t>, 3>& delays) noexcept {
    if (gate >= gates_.size()) return StrengthError::InvalidTarget;
    std::array<std::uint64_t, (kTableBits + 63) / 64> words{};
    for (std::uint32_t k = 0; k < 3; ++k) {
        const std::uint32_t at = k * kGateDelayBits;
        const std::uint64_t value = delays[k].value_or(0);
        words[at / 64] |= value << (at % 64);
        if (at % 64 != 0) words[at / 64 + 1] |= value >> (64 - at % 64);
        if (!delays[k]) words[(at + 64) / 64] |= std::uint64_t{1} << ((at + 64) % 64);
    }
    auto& state = gates_[gate];
    try {
        if (!begun_)
            std::copy(words.begin(), words.end(), store_.element(state.spec.table, 0));
        else
            (void)write({state.spec.table, 0, 0, kTableBits}, words.data());  // changed or not
    } catch (const std::bad_alloc&) {
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        return StrengthError::ResourceLimit;
    }
    ++state.writes;
    return StrengthError::None;
}

}  // namespace kirimasim::kernel
