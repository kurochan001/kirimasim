// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Stable physical origins and scalar inertial state (approved MOS/switch
// contract 1/3/6/7). Passive worlds preserve physical origin identity.
#pragma once

#include <cstdint>
#include <memory_resource>
#include <optional>
#include <span>
#include <vector>

#include "kirimasim/kernel/mos.h"
#include "kirimasim/kernel/strength_store.h"

namespace kirimasim::kernel {

struct StrengthNodeSpec {
    SlotBits at;  ///< One normalized scalar bit, width exactly one.
    NetKind kind = NetKind::Wire;
    std::uint32_t component = 0;  ///< Dense IDs, starting at zero.
    /// A trireg node (P6 M5, VALUE_SEMANTICS.md 5.7): its size on the scale
    /// of 5.2 (1, 2 or 4), and its decay time in ticks, absent when it holds
    /// its charge forever. Zero and absent for every other kind.
    std::uint8_t charge = 0;
    std::optional<std::uint64_t> decay;
};
struct StrengthOriginSpec {
    std::uint32_t node = 0;
    StrengthRange initial;
};
/// The final force value of one normalized node; no value releases it.
/// Ownership and overlapping statement targets are decided by the caller.
struct StrengthForceUpdate {
    std::uint32_t node = 0;
    std::optional<W4> value;  ///< Scalar a/b fields, each exactly 0 or 1.
    /// Of the force, which is strong unless it says otherwise (38.34).
    std::optional<StrengthRange> strength{};
};
enum class NetWriteKind : std::uint8_t { Deposit, Force, Release };

struct StrengthOriginState {
    StrengthRange committed, pending;
    std::uint64_t generation = 0;
    bool hasPending = false;
};

enum class StrengthConduction : std::uint8_t { Off, On, Uncertain };
/// Scalar four-state control, independent of the source container (contract 3).
constexpr StrengthConduction strengthConduction(W4 control, bool activeHigh) noexcept {
    if ((control.b & 1U) != 0) return StrengthConduction::Uncertain;
    return ((control.a & 1U) != 0) == activeHigh ? StrengthConduction::On : StrengthConduction::Off;
}
struct StrengthEdgeSpec {
    std::uint32_t first = 0, second = 0;
    StrengthTransfer transfer = StrengthTransfer::Nonresistive;
    StrengthConduction initial = StrengthConduction::On;
};
struct StrengthEdgeState {
    StrengthConduction committed = StrengthConduction::Off;
    StrengthConduction pending = StrengthConduction::Off;
    std::uint64_t generation = 0;
    bool hasPending = false;
};

class StrengthDrivers {
public:
    explicit StrengthDrivers(std::pmr::memory_resource* memory) noexcept
        : memory_(memory), nodes_(memory), origins_(memory), order_(memory), components_(memory),
          componentNodes_(memory), values_(memory), updates_(memory), edges_(memory),
          componentEdges_(memory), adjacencyOffsets_(memory), adjacency_(memory), routes_(memory),
          inQueue_(memory), queue_(memory), choices_(memory), states_(memory), islands_(memory),
          islandNodes_(memory), islandEdges_(memory), forces_(memory), savedForces_(memory),
          forceSeen_(memory), forceComponents_(memory), deposits_(memory), savedDeposits_(memory),
          charges_(memory), physical_(memory), chargeStates_(memory), open_(memory) {}
    StrengthDrivers(const StrengthDrivers&) = delete;
    StrengthDrivers& operator=(const StrengthDrivers&) = delete;
    [[nodiscard]] bool configured() const noexcept { return configured_; }
    [[nodiscard]] std::size_t nodeCount() const noexcept { return nodes_.size(); }
    [[nodiscard]] std::size_t originCount() const noexcept { return origins_.size(); }
    [[nodiscard]] std::optional<StrengthOriginState> origin(std::uint32_t id) const noexcept;
    /// The current force value. Unforced and invalid nodes return no value;
    /// use nodeCount() to distinguish an invalid ID.
    [[nodiscard]] std::optional<W4> forced(std::uint32_t node) const noexcept;
    /// A temporary public deposit, separate from every physical origin.
    [[nodiscard]] std::optional<W4> deposited(std::uint32_t node) const noexcept;

    [[nodiscard]] std::size_t edgeCount() const noexcept { return edges_.size(); }
    [[nodiscard]] std::optional<StrengthEdgeState> edge(std::uint32_t id) const noexcept;
    /// The value a trireg node holds (P6 M5); nothing for other nodes.
    [[nodiscard]] std::optional<W4> stored(std::uint32_t node) const noexcept;
    /// Whether a trireg node's charge is decaying.
    [[nodiscard]] bool decaying(std::uint32_t node) const noexcept;

private:
    friend class Scheduler;
    struct Node {
        StrengthNodeSpec spec;
        std::uint32_t first = 0, count = 0;
    };
    struct Origin {
        std::uint32_t node = 0;
        StrengthOriginState state;
    };
    struct Edge {
        StrengthEdgeSpec spec;
        StrengthEdgeState state;
    };
    /// The charge of a trireg node (P6 M5): the value it holds (0, 1, x as
    /// 2, z as 3), the value its last resolution computed, whether a driver
    /// reached it then and at the commit before, and its decay.
    struct Charge {
        std::uint8_t stored = 2, next = 2;
        bool driven = false, wasDriven = false, decayPending = false;
        std::uint64_t decayGeneration = 0;
        std::uint64_t decayedAt = UINT64_MAX;  ///< The time of its last decay.
    };
    struct Component {
        std::uint32_t first = 0, count = 0;
        /// One pending solve in each evaluation set: Active bit 0, Reactive bit 1.
        std::uint32_t queued = 0;
        std::uint32_t edgeFirst = 0, edgeCount = 0;
        std::uint32_t islandFirst = 0, islandCount = 0;
    };
    std::pmr::memory_resource* memory_;
    std::pmr::vector<Node> nodes_;
    std::pmr::vector<Origin> origins_;
    std::pmr::vector<std::uint32_t> order_;
    std::pmr::vector<Component> components_;
    std::pmr::vector<std::uint32_t> componentNodes_;
    std::pmr::vector<StrengthRange> values_;
    std::pmr::vector<StrengthUpdate> updates_;
    std::pmr::vector<Edge> edges_;
    std::pmr::vector<std::uint32_t> componentEdges_;
    std::pmr::vector<std::size_t> adjacencyOffsets_;
    std::pmr::vector<std::uint32_t> adjacency_;
    std::pmr::vector<std::uint8_t> routes_, inQueue_;
    std::pmr::vector<std::uint32_t> queue_;
    std::pmr::vector<std::uint8_t> choices_;
    std::pmr::vector<std::uint32_t> states_;
    std::pmr::vector<Component> islands_;  ///< Potential connectivity, independent of publication.
    std::pmr::vector<std::uint32_t> islandNodes_, islandEdges_;
    std::pmr::vector<std::optional<StrengthRange>> forces_, savedForces_;
    std::pmr::vector<std::uint8_t> forceSeen_, forceComponents_;
    std::pmr::vector<std::optional<StrengthRange>> deposits_, savedDeposits_;
    /// P6 M5: one row per node, used only for trireg nodes; the drivers'
    /// range and the charge states of one world; the nodes charge may enter.
    std::pmr::vector<Charge> charges_;
    std::pmr::vector<StrengthRange> physical_;
    std::pmr::vector<std::uint32_t> chargeStates_;
    std::pmr::vector<std::uint8_t> open_;
    bool charged_ = false;  ///< Some node is a trireg.
    std::uint32_t depositedNodes_ = 0;
    bool configured_ = false, started_ = false, forcing_ = false;
    void setDeposit(std::uint32_t node, std::optional<StrengthRange> value) noexcept;

    StrengthError configure(const StrengthStorage& storage, std::span<const StrengthNodeSpec> nodes,
                            std::span<const StrengthOriginSpec> origins,
                            std::span<const StrengthEdgeSpec> edges) noexcept;
    StrengthError configureEdges(std::span<const StrengthEdgeSpec> edges);
};
}  // namespace kirimasim::kernel
