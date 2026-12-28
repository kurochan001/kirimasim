// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/strength_drivers.h"

#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <tuple>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/module_path.h"

namespace kirimasim::kernel {
namespace {
bool validRange(StrengthRange value) noexcept {
    return value.lo >= -7 && value.hi <= 7 && value.lo <= value.hi;
}
constexpr std::uint32_t strengthQueueBit(Group group) noexcept {
    return group == Group::Active ? 1U : 2U;
}
bool explicitRoots(NetKind kind) noexcept {
    switch (kind) {
        case NetKind::Wire:
        case NetKind::Tri:
        case NetKind::Wand:
        case NetKind::Triand:
        case NetKind::Wor:
        case NetKind::Trior:
        case NetKind::Uwire:
        case NetKind::Trireg: return true;
        default: return false;
    }
}
}  // namespace

std::optional<W4> StrengthDrivers::stored(std::uint32_t node) const noexcept {
    if (node >= nodes_.size() || nodes_[node].spec.kind != NetKind::Trireg) return std::nullopt;
    const auto code = charges_[node].stored;
    return W4{static_cast<std::uint64_t>(code == 1 || code == 2 ? 1U : 0U),
              static_cast<std::uint64_t>(code >= 2 ? 1U : 0U)};
}
bool StrengthDrivers::decaying(std::uint32_t node) const noexcept {
    return node < nodes_.size() && nodes_[node].spec.kind == NetKind::Trireg &&
           charges_[node].decayPending;
}

std::optional<W4> StrengthDrivers::forced(std::uint32_t node) const noexcept {
    if (node >= forces_.size()) return std::nullopt;
    const auto range = forces_[node];
    if (!range) return std::nullopt;
    return strengthValue(*range);
}

void StrengthDrivers::setDeposit(std::uint32_t node, std::optional<StrengthRange> value) noexcept {
    if (deposits_[node].has_value() != value.has_value()) {
        if (value)
            ++depositedNodes_;
        else
            --depositedNodes_;
    }
    deposits_[node] = value;
}

std::optional<W4> StrengthDrivers::deposited(std::uint32_t node) const noexcept {
    if (node >= deposits_.size()) return std::nullopt;
    const auto range = deposits_[node];
    return range ? std::optional{strengthValue(*range)} : std::nullopt;
}

std::optional<StrengthOriginState> StrengthDrivers::origin(std::uint32_t id) const noexcept {
    if (id >= origins_.size()) return std::nullopt;
    return origins_[id].state;
}

StrengthError StrengthDrivers::configure(const StrengthStorage& storage,
                                         std::span<const StrengthNodeSpec> nodes,
                                         std::span<const StrengthOriginSpec> origins,
                                         std::span<const StrengthEdgeSpec> edges) noexcept {
    if (configured_) return StrengthError::InvalidTarget;
    if (nodes.empty() || nodes.size() >= UINT32_MAX || origins.size() >= UINT32_MAX)
        return StrengthError::InvalidShape;
    try {
        // Build privately: failed validation/allocation leaves registration
        // retryable, with no published bits, pending events or partial table.
        StrengthDrivers staged(memory_);
        staged.nodes_.reserve(nodes.size());
        staged.values_.resize(nodes.size());
        staged.updates_.resize(nodes.size());
        staged.forces_.resize(nodes.size());
        staged.savedForces_.resize(nodes.size());
        staged.deposits_.resize(nodes.size());
        staged.savedDeposits_.resize(nodes.size());
        staged.forceSeen_.resize(nodes.size());
        std::pmr::vector<std::uint32_t> byTarget(memory_);
        byTarget.reserve(nodes.size());
        std::uint32_t maxComponent = 0;
        for (std::uint32_t i = 0; i < nodes.size(); ++i) {
            const auto& node = nodes[i];
            StrengthRange initial;
            if (node.at.width != 1 || storage.read(node.at, {&initial, 1}) != StrengthError::None)
                return StrengthError::InvalidTarget;
            if (!explicitRoots(node.kind)) return StrengthError::InvalidValue;
            const bool trireg = node.kind == NetKind::Trireg;
            if (trireg != (node.charge != 0) || (node.decay && !trireg) ||
                (trireg && node.charge != 1 && node.charge != 2 && node.charge != 4))
                return StrengthError::InvalidValue;
            staged.charged_ = staged.charged_ || trireg;
            if (node.component >= nodes.size()) return StrengthError::InvalidShape;
            maxComponent = std::max(maxComponent, node.component);
            staged.nodes_.push_back({node});
            byTarget.push_back(i);
        }
        const auto key = [&](std::uint32_t i) {
            const auto& at = nodes[i].at;
            return std::tuple{at.slot.index(), at.elem, at.lsb};
        };
        std::sort(byTarget.begin(), byTarget.end(),
                  [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
        for (std::size_t i = 1; i < byTarget.size(); ++i)
            if (key(byTarget[i - 1]) == key(byTarget[i])) return StrengthError::InvalidTarget;
        staged.components_.resize(std::size_t{maxComponent} + 1);
        staged.forceComponents_.resize(staged.components_.size());
        staged.componentNodes_.resize(nodes.size());
        for (const auto& node : nodes)
            ++staged.components_[node.component].count;
        std::uint32_t firstNode = 0;
        for (auto& component : staged.components_) {
            if (component.count == 0) return StrengthError::InvalidShape;
            component.first = firstNode;
            firstNode += component.count;
            component.count = 0;
        }
        for (std::uint32_t n = 0; n < nodes.size(); ++n) {
            auto& component = staged.components_[nodes[n].component];
            staged.componentNodes_[component.first + component.count++] = n;
        }
        staged.origins_.reserve(origins.size());
        staged.order_.resize(origins.size());
        for (const auto& origin : origins) {
            if (origin.node >= nodes.size()) return StrengthError::InvalidTarget;
            if (!validRange(origin.initial)) return StrengthError::InvalidValue;
            staged.origins_.push_back({origin.node, {origin.initial, {}, 0, false}});
            ++staged.nodes_[origin.node].count;
        }
        std::uint32_t first = 0;
        for (auto& node : staged.nodes_) {
            if (node.spec.kind == NetKind::Uwire && node.count > 1)
                return StrengthError::InvalidTarget;
            node.first = first;
            first += node.count;
            node.count = 0;
        }
        for (std::uint32_t i = 0; i < origins.size(); ++i) {
            auto& node = staged.nodes_[origins[i].node];
            staged.order_[node.first + node.count++] = i;
        }
        const auto edgeError = staged.configureEdges(edges);
        if (edgeError != StrengthError::None) return edgeError;
        if (staged.charged_) {
            staged.charges_.resize(nodes.size());
            staged.physical_.resize(nodes.size());
            staged.chargeStates_.resize(nodes.size());
            staged.open_.resize(nodes.size());
        }
        nodes_.swap(staged.nodes_);
        origins_.swap(staged.origins_);
        order_.swap(staged.order_);
        components_.swap(staged.components_);
        componentNodes_.swap(staged.componentNodes_);
        values_.swap(staged.values_);
        updates_.swap(staged.updates_);
        edges_.swap(staged.edges_);
        componentEdges_.swap(staged.componentEdges_);
        adjacencyOffsets_.swap(staged.adjacencyOffsets_);
        adjacency_.swap(staged.adjacency_);
        routes_.swap(staged.routes_);
        inQueue_.swap(staged.inQueue_);
        queue_.swap(staged.queue_);
        choices_.swap(staged.choices_);
        states_.swap(staged.states_);
        islands_.swap(staged.islands_);
        islandNodes_.swap(staged.islandNodes_);
        islandEdges_.swap(staged.islandEdges_);
        deposits_.swap(staged.deposits_);
        savedDeposits_.swap(staged.savedDeposits_);
        forces_.swap(staged.forces_);
        savedForces_.swap(staged.savedForces_);
        forceSeen_.swap(staged.forceSeen_);
        forceComponents_.swap(staged.forceComponents_);
        charges_.swap(staged.charges_);
        physical_.swap(staged.physical_);
        chargeStates_.swap(staged.chargeStates_);
        open_.swap(staged.open_);
        charged_ = staged.charged_;
        configured_ = true;
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        return StrengthError::ResourceLimit;
    }
}

StrengthError
Scheduler::configureStrengthDrivers(std::span<const StrengthNodeSpec> nodes,
                                    std::span<const StrengthOriginSpec> origins,
                                    std::span<const StrengthEdgeSpec> edges) noexcept {
    return ctx_.strengthDrivers().configure(ctx_.strengths(), nodes, origins, edges);
}

StrengthError Scheduler::queueStrengthComponent(std::uint32_t component, Group group) noexcept {
    auto& bank = ctx_.strengthDrivers();
    const auto bit = strengthQueueBit(group);
    if ((bank.components_[component].queued & bit) != 0) return StrengthError::None;
    try {
        begin();
        const auto region = group == Group::Active ? Region::Active : Region::Reactive;
        schedule(region, {Kind::StrengthResolve, region, component, 0}, 0);
        bank.components_[component].queued |= bit;
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    }
}

StrengthError Scheduler::startStrengthDrivers(bool queue) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.configured_ || bank.started_) return StrengthError::InvalidTarget;
    bank.started_ = true;
    if (!queue) return StrengthError::None;
    const auto error = queueStrengthStart();
    bank.started_ = error == StrengthError::None;
    return error;
}

void Scheduler::settleStrengthStart() noexcept {
    // Nothing waits before time 0, so the values that the networks start
    // from make no events (SCHEDULER_SPEC.md 6.1, step 2).
    for (std::uint32_t c = 0; c < ctx_.strengthDrivers().components_.size(); ++c)
        resolveStrengthComponent(c);
}

StrengthError Scheduler::queueStrengthStart() noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.started_) return StrengthError::InvalidTarget;
    for (std::uint32_t c = 0; c < bank.components_.size(); ++c) {
        // Startup stays Active even when a native Reactive callback starts it.
        const auto error = queueStrengthComponent(c, Group::Active);
        if (error != StrengthError::None) return error;
    }
    return StrengthError::None;
}

StrengthPublication
Scheduler::setStrengthForces(std::span<const StrengthForceUpdate> updates) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (bank.forcing_ || ctx_.strengths().publishing_) return {StrengthError::Reentrant};
    if (!bank.started_) return {StrengthError::InvalidTarget};
    if (updates.empty() || updates.size() > bank.nodes_.size())
        return {StrengthError::InvalidShape};
    std::fill(bank.forceSeen_.begin(), bank.forceSeen_.end(), 0);
    std::fill(bank.forceComponents_.begin(), bank.forceComponents_.end(), 0);
    bool different = false;
    for (const auto& update : updates) {
        if (update.node >= bank.nodes_.size()) return {StrengthError::InvalidTarget};
        if (bank.forceSeen_[update.node] != 0) return {StrengthError::InvalidShape};
        bank.forceSeen_[update.node] = 1;
        std::optional<StrengthRange> range;
        if (update.value) {
            if (update.value->a > 1 || update.value->b > 1) return {StrengthError::InvalidValue};
            W4 packed;
            if (!makeStrengthValue({&packed, 1}, 1, {&*update.value, 1}, 6, 6))
                return {StrengthError::InvalidValue};
            range = update.strength ? update.strength : strengthRangeAt({&packed, 1}, 0);
        }
        different = different || bank.forces_[update.node] != range;
        bank.savedForces_[update.node] = bank.forces_[update.node];
        bank.savedDeposits_[update.node] = bank.deposits_[update.node];
        bank.forceComponents_[bank.nodes_[update.node].spec.component] = 1;
    }
    if (!different) return {StrengthError::None, true, false};
    struct Reset {
        bool& flag;
        ~Reset() { flag = false; }
    } reset{bank.forcing_};
    bank.forcing_ = true;
    for (const auto& update : updates) {
        if (!update.value) {
            bank.forces_[update.node].reset();
            continue;
        }
        bank.setDeposit(update.node, {});
        W4 packed;
        static_cast<void>(makeStrengthValue({&packed, 1}, 1, {&*update.value, 1}, 6, 6));
        bank.forces_[update.node] =
            update.strength ? update.strength : strengthRangeAt({&packed, 1}, 0);
    }
    const auto rollback = [&] {
        for (const auto& update : updates) {
            bank.forces_[update.node] = bank.savedForces_[update.node];
            bank.setDeposit(update.node, bank.savedDeposits_[update.node]);
        }
    };
    std::uint32_t used = 0;
    for (std::uint32_t component = 0; component < bank.components_.size(); ++component) {
        if (bank.forceComponents_[component] == 0) continue;
        if (!computeStrengthComponent(component)) {
            rollback();
            return {reason_ == EndReason::ResourceLimit ? StrengthError::ResourceLimit
                                                        : StrengthError::Interrupted};
        }
        const auto& part = bank.components_[component];
        for (std::uint32_t j = 0; j < part.count; ++j) {
            const auto n = bank.componentNodes_[part.first + j];
            bank.updates_[used++] = {bank.nodes_[n].spec.at, {&bank.values_[n], 1}};
        }
    }
    // Internal notices remain guarded by publication; ordinary callbacks may reenter.
    bank.forcing_ = false;
    auto publication = publishStrengths(std::span(bank.updates_).first(used));
    if (!publication.committed) {
        rollback();
        publication.changed = false;
    } else {
        for (std::uint32_t component = 0; component < bank.components_.size(); ++component)
            if (bank.forceComponents_[component] != 0) {
                commitStrengthCharges(component);
                publishLoadPoints(component);
            }
        for (const auto& update : updates) {
            if (update.node >= loadPointOfNode_.size()) break;  // no load points
            const auto point = loadPointOfNode_[update.node];
            if (point == UINT32_MAX || loadPointsInside(point).empty()) continue;
            loadPointForced_ = true;
            publishLoadPointsInside(point);
        }
    }
    return publication;
}

template <typename State, typename Value>
void Scheduler::updateStrengthState(State& state, Value value, PulseKind kind,
                                    std::uint32_t id) noexcept {
    if (state.committed != value && kind == PulseKind::StrengthDrive) {
        auto& bank = ctx_.strengthDrivers();
        if (bank.depositedNodes_ != 0) {
            const auto target = bank.nodes_[bank.origins_[id].node].spec.at;
            // A driver belongs to the whole physical declaration, even when
            // its bit origins are independently normalized.
            for (std::uint32_t n = 0; n < bank.nodes_.size(); ++n)
                if (bank.nodes_[n].spec.at.slot == target.slot &&
                    bank.nodes_[n].spec.at.elem == target.elem)
                    bank.setDeposit(n, {});
        }
    }
    state.committed = value;
}

template <typename State, typename Value>
StrengthError Scheduler::setStrengthState(State& state, Value value, std::uint32_t component,
                                          PulseKind kind, std::uint32_t id) noexcept {
    if (state.hasPending && state.generation == UINT64_MAX) {
        resourceLimit();
        return StrengthError::ResourceLimit;
    }
    if (state.committed != value) {
        const auto error = queueStrengthComponent(component, evaluationGroup_);
        if (error != StrengthError::None) return error;
    }
    const bool removed = state.hasPending && state.pending != value;
    if (state.hasPending) ++state.generation;
    state.hasPending = false;
    updateStrengthState(state, value, kind, id);
    if (removed) pulseRemoved(kind, id);
    return StrengthError::None;
}

template <typename State, typename Value>
StrengthError Scheduler::delayStrengthState(State& state, Value value, std::uint64_t delay,
                                            Kind kind, std::uint32_t id) noexcept {
    if (state.hasPending && state.pending == value) return StrengthError::None;
    if (!state.hasPending && state.committed == value) return StrengthError::None;
    if (state.generation == UINT64_MAX) {
        resourceLimit();
        return StrengthError::ResourceLimit;
    }
    const bool removed = state.hasPending;
    const auto pulseKind =
        kind == Kind::StrengthDrive ? PulseKind::StrengthDrive : PulseKind::StrengthEdge;
    if (state.committed == value) {
        state.hasPending = false;
        ++state.generation;
        if (removed) pulseRemoved(pulseKind, id);
        return StrengthError::None;
    }
    try {
        begin();
        // Reject overflow before replacing any owned pending state.
        if (delay > std::numeric_limits<std::uint64_t>::max() - time_) {
            overflow_ = true;
            return StrengthError::InvalidValue;
        }
        const auto generation = state.generation + 1;
        const auto region = evaluationGroup_ == Group::Active
                                ? (delay == 0 ? Region::Inactive : Region::Active)
                                : (delay == 0 ? Region::ReInactive : Region::Reactive);
        schedule(region, {kind, region, id, generation}, delay);
        state.pending = value;
        state.generation = generation;
        state.hasPending = true;
        if (removed) pulseRemoved(pulseKind, id);
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    }
}

template <typename State>
void Scheduler::commitStrengthState(State& state, std::uint32_t component, std::uint64_t generation,
                                    PulseKind kind, std::uint32_t id) noexcept {
    if (!state.hasPending || state.generation != generation) return;
    const auto error = queueStrengthComponent(component, evaluationGroup_);
    if (error != StrengthError::None) return;
    updateStrengthState(state, state.pending, kind, id);
    state.hasPending = false;
}

StrengthError Scheduler::driveStrength(std::uint32_t origin, StrengthRange value) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.started_ || origin >= bank.origins_.size()) return StrengthError::InvalidTarget;
    if (!validRange(value)) return StrengthError::InvalidValue;
    // An unwritten load point's relay publishes at once (P6 M6 step 4).
    if (origin < modulePathOrigins_.size() && modulePathOrigins_[origin].count != 0 &&
        (origin >= loadPointPassing_.size() || loadPointPassing_[origin] == 0))
        return driveModulePath(origin, value);
    if (origin < netDelayOrigins_.size() && netDelayOrigins_[origin] != UINT32_MAX)
        return driveNetDelay(origin, value);
    auto& row = bank.origins_[origin];
    return setStrengthState(row.state, value, bank.nodes_[row.node].spec.component,
                            PulseKind::StrengthDrive, origin);
}
StrengthError Scheduler::driveStrengthDelayed(std::uint32_t origin, StrengthRange value,
                                              std::uint64_t rise, std::uint64_t fall,
                                              std::uint64_t off) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.started_ || origin >= bank.origins_.size()) return StrengthError::InvalidTarget;
    if (!validRange(value)) return StrengthError::InvalidValue;
    if ((origin < modulePathOrigins_.size() && modulePathOrigins_[origin].count != 0) ||
        (origin < netDelayOrigins_.size() && netDelayOrigins_[origin] != UINT32_MAX))
        return StrengthError::InvalidTarget;
    const auto projected = strengthValue(value);
    const auto delay = projected.b ? (projected.a ? std::min({rise, fall, off}) : off)
                                   : (projected.a ? rise : fall);
    return delayStrengthState(bank.origins_[origin].state, value, delay, Kind::StrengthDrive,
                              origin);
}
StrengthError Scheduler::driveNetDelay(std::uint32_t origin, StrengthRange value) noexcept {
    // O13: the delay is selected from the bit's transition from its current
    // value (Table 28-9), and the update is filtered and scheduled as a
    // continuous assignment's delayed update is (10.3.3).
    auto& bank = ctx_.strengthDrivers();
    auto& state = bank.origins_[origin].state;
    const auto& spec = netDelays_[netDelayOrigins_[origin]];
    const auto before = strengthValue(state.committed), after = strengthValue(value);
    auto delay = netDelay(spec.delays, logicOf(before.a, before.b), logicOf(after.a, after.b));
    // P6 M5 (O16): a trireg's decay publishes x at the decay time, without
    // its rise or fall delay.
    if (spec.held && bank.charges_[*spec.held].decayedAt == time_) delay = 0;
    // Only a delay that passes the largest time is missing. A value that
    // cancels the pending one keeps the current logic value, so it takes
    // delay 0; one that keeps the pending value was scheduled with the same
    // delay, so it was accepted before.
    if (!delay) {
        overflow_ = true;
        return StrengthError::InvalidValue;
    }
    return delayStrengthState(state, value, *delay, Kind::StrengthDrive, origin);
}

void Scheduler::deliverStrengthDrive(std::uint32_t origin, std::uint64_t generation) noexcept {
    auto& bank = ctx_.strengthDrivers();
    auto& row = bank.origins_[origin];
    const bool current = row.state.hasPending && row.state.generation == generation;
    commitStrengthState(row.state, bank.nodes_[row.node].spec.component, generation,
                        PulseKind::StrengthDrive, origin);
    // P6 M2 (O15): a module path output with limits below its delay may have
    // more transitions scheduled.
    if (current && !row.state.hasPending) nextModulePathTransition(origin);
}

StrengthError Scheduler::setStrengthEdge(std::uint32_t edge, StrengthConduction value) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.started_ || edge >= bank.edges_.size()) return StrengthError::InvalidTarget;
    if (value != StrengthConduction::Off && value != StrengthConduction::On &&
        value != StrengthConduction::Uncertain)
        return StrengthError::InvalidValue;
    auto& row = bank.edges_[edge];
    return setStrengthState(row.state, value, bank.nodes_[row.spec.first].spec.component,
                            PulseKind::StrengthEdge, edge);
}
StrengthError Scheduler::setStrengthEdgeDelayed(std::uint32_t edge, StrengthConduction value,
                                                std::uint64_t on, std::uint64_t off) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.started_ || edge >= bank.edges_.size()) return StrengthError::InvalidTarget;
    if (value != StrengthConduction::Off && value != StrengthConduction::On &&
        value != StrengthConduction::Uncertain)
        return StrengthError::InvalidValue;
    const auto delay = value == StrengthConduction::On    ? on
                       : value == StrengthConduction::Off ? off
                                                          : std::min(on, off);
    return delayStrengthState(bank.edges_[edge].state, value, delay, Kind::StrengthEdge, edge);
}
void Scheduler::deliverStrengthEdge(std::uint32_t edge, std::uint64_t generation) noexcept {
    auto& bank = ctx_.strengthDrivers();
    auto& row = bank.edges_[edge];
    commitStrengthState(row.state, bank.nodes_[row.spec.first].spec.component, generation,
                        PulseKind::StrengthEdge, edge);
}

bool Scheduler::takeStrengthInterrupt() noexcept {
    try {
        return takeInterrupt();
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return true;
    } catch (const std::length_error&) {
        outOfMemory();
        return true;
    }
}

bool Scheduler::computeStrengthComponent(std::uint32_t component) noexcept {
    auto& bank = ctx_.strengthDrivers();
    const auto& part = bank.components_[component];
    if (part.edgeCount != 0) {
        if (!solvePassiveStrengthComponent(component)) return false;
        // A force clamps this readout, without blocking routes through it.
        for (std::uint32_t j = 0; j < part.count; ++j) {
            const auto n = bank.componentNodes_[part.first + j];
            const auto forced = bank.forces_[n];
            if (forced) bank.values_[n] = *forced;
        }
    } else {
        for (std::uint32_t j = 0; j < part.count; ++j) {
            if (takeStrengthInterrupt()) return false;
            const auto n = bank.componentNodes_[part.first + j];
            const auto forced = bank.forces_[n];
            if (forced) {
                bank.values_[n] = *forced;
                continue;
            }
            const auto deposited = bank.deposits_[n];
            if (deposited) {
                bank.values_[n] = *deposited;
                continue;
            }
            const auto& node = bank.nodes_[n];
            auto states = detail::stateBit(0, 1);
            for (std::uint32_t i = 0; i < node.count; ++i) {
                if (takeStrengthInterrupt()) return false;
                const auto& range = bank.origins_[bank.order_[node.first + i]].state.committed;
                states = detail::addRange(states, range.lo, range.hi);
            }
            bank.values_[n] = detail::finishRange(node.spec.kind, states);
            if (node.spec.kind == NetKind::Trireg) {
                // P6 M5 (O16): alone, a trireg node's charge is its own.
                auto& charge = bank.charges_[n];
                charge.driven = bank.values_[n] != StrengthRange{};
                bank.values_[n] = detail::withCharge(
                    bank.values_[n], detail::chargeRange(charge.stored, node.spec.charge));
            }
        }
    }
    if (bank.charged_) {
        // A force or a deposit is a driver: the trireg node holds it.
        for (std::uint32_t j = 0; j < part.count; ++j) {
            const auto n = bank.componentNodes_[part.first + j];
            if (bank.nodes_[n].spec.kind != NetKind::Trireg) continue;
            auto& charge = bank.charges_[n];
            if (bank.forces_[n] || bank.deposits_[n]) charge.driven = true;
            charge.next = detail::heldCode(bank.values_[n]);
        }
    }
    return true;
}

void Scheduler::commitStrengthCharges(std::uint32_t component) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (!bank.charged_) return;
    const auto& part = bank.components_[component];
    for (std::uint32_t j = 0; j < part.count; ++j) {
        const auto n = bank.componentNodes_[part.first + j];
        const auto& node = bank.nodes_[n];
        if (node.spec.kind != NetKind::Trireg) continue;
        auto& charge = bank.charges_[n];
        charge.stored = charge.next;
        if (charge.driven) {
            // 28.16.2.1 b): a driver turned on ends the decay.
            if (charge.decayPending) {
                charge.decayPending = false;
                ++charge.decayGeneration;
            }
        } else if (charge.wasDriven && !charge.decayPending && node.spec.decay &&
                   charge.stored <= 1) {
            // 28.16.2.1: the decay starts when the drivers turn off. Charge
            // sharing during it does not restart it (O16).
            const auto delay = *node.spec.decay;
            if (delay > std::numeric_limits<std::uint64_t>::max() - time_ ||
                charge.decayGeneration == UINT64_MAX) {
                overflow_ = true;
                return;
            }
            try {
                begin();
                const auto generation = charge.decayGeneration + 1;
                const auto region = delay == 0 ? Region::Inactive : Region::Active;
                schedule(region, {Kind::StrengthDecay, region, n, generation}, delay);
                charge.decayGeneration = generation;
                charge.decayPending = true;
            } catch (const std::bad_alloc&) {
                outOfMemory();
                return;
            } catch (const std::length_error&) {
                outOfMemory();
                return;
            }
        }
        charge.wasDriven = charge.driven;
    }
}

void Scheduler::deliverStrengthDecay(std::uint32_t node, std::uint64_t generation) noexcept {
    auto& bank = ctx_.strengthDrivers();
    auto& charge = bank.charges_[node];
    if (!charge.decayPending || charge.decayGeneration != generation) return;
    charge.decayPending = false;
    if (charge.stored > 1) return;
    // 28.16.2.1 a): the held 0 or 1 becomes x; the network shows it now.
    charge.stored = 2;
    charge.decayedAt = time_;
    const auto error = queueStrengthComponent(bank.nodes_[node].spec.component, Group::Active);
    if (error != StrengthError::None && error != StrengthError::ResourceLimit)
        requestEnd(EndReason::Internal, 1);
}

void Scheduler::resolveStrengthComponent(std::uint32_t component) noexcept {
    auto& bank = ctx_.strengthDrivers();
    // Startup may still have an Active solve pending when Reactive-origin
    // updates settle first. Never clear another evaluation set's queued bit.
    bank.components_[component].queued &= ~strengthQueueBit(evaluationGroup_);
    // The preallocated output buffer never feeds resolution as an origin.
    if (!computeStrengthComponent(component)) return;
    std::uint32_t used = 0;
    const auto& part = bank.components_[component];
    for (std::uint32_t j = 0; j < part.count; ++j) {
        const auto n = bank.componentNodes_[part.first + j];
        bank.updates_[used++] = {bank.nodes_[n].spec.at, {&bank.values_[n], 1}};
    }
    // Publication copies all intervals before callbacks may drive origins
    // and queue a subsequent solve in the updating set. There is no
    // recursive solve.
    const auto result = publishStrengths(std::span(bank.updates_).first(used));
    if (result.error != StrengthError::None && result.error != StrengthError::ResourceLimit)
        requestEnd(EndReason::Internal, 1);
    if (result.committed) {
        commitStrengthCharges(component);
        publishLoadPoints(component);
    }
}
}  // namespace kirimasim::kernel
