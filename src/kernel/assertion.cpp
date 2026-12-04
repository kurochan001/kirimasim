// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <utility>

#include "kirimasim/kernel/edge.h"

namespace kirimasim::kernel {

unsigned Scheduler::propertyClockLevel(SlotId clock) const {
    const auto* v = store_.element(clock, 0);
    return logicOf(v[0] & 1, store_.layout(clock).domain == Domain::Four ? v[1] & 1 : 0);
}

std::optional<std::uint32_t> Scheduler::addProperty(PropertyBinding binding) {
    if (clockingSealed_ || !binding.test || !binding.predicates ||
        (binding.next && binding.predicates != 2) ||
        ((binding.passAction || binding.failAction) && !binding.action) ||
        binding.clock.index() >= store_.size() || properties_.size() == UINT32_MAX)
        return {};
    const auto& clock = store_.layout(binding.clock);
    if ((clock.domain != Domain::Two && clock.domain != Domain::Four) || clock.width != 1 ||
        clock.elements != 1)
        return {};
    const auto unique = [](auto& slots) {
        std::ranges::sort(slots);
        slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    };
    unique(binding.disableInputs);
    auto changes = binding.disableInputs;
    changes.push_back(binding.clock);
    unique(changes);
    auto observed = changes;
    observed.insert(observed.end(), binding.sampledInputs.begin(), binding.sampledInputs.end());
    unique(observed);
    if (observed.back().index() >= store_.size()) return {};
    ensureSlotTables();
    // Reserve all observer links before assigning an identity. A failed
    // allocation leaves no subscribed callbacks or incremented observer counts.
    propertiesByInput_.resize(
        std::max(propertiesByInput_.size(), std::size_t{changes.back().index()} + 1));
    for (const auto slot : changes) {
        auto& entries = propertiesByInput_[slot.index()];
        entries.reserve(entries.size() + 1);
    }
    const auto id = static_cast<std::uint32_t>(properties_.size());
    const auto level = propertyClockLevel(binding.clock);
    properties_.push_back({std::move(binding), {}, std::move(observed), level});
    for (const auto slot : changes)
        propertiesByInput_[slot.index()].push_back(id);
    for (const auto slot : properties_.back().observed) {
        subscriptions_[slot.index()].changeObservers();
        ++monitorSlot_[slot.index()];
    }
    return id;
}

void Scheduler::removeProperty(std::uint32_t id) {
    if (id >= properties_.size() || !properties_[id].binding.test) return;
    auto& state = properties_[id];
    for (const auto slot : state.observed) {
        if (slot.index() < propertiesByInput_.size())
            std::erase(propertiesByInput_[slot.index()], id);
        --monitorSlot_[slot.index()];
        subscriptions_[slot.index()].changeObservers();
    }
    state.binding = {};
}

std::uint64_t Scheduler::pendingPropertyAttempts() const {
    return std::ranges::count_if(properties_,
                                 [](const auto& property) { return property.counts.pending; });
}

void Scheduler::publishPropertyCounts() {
    if (properties_.empty()) return;
    std::uint64_t attempts = 0, successes = 0, vacuous = 0, failures = 0, disabled = 0;
    for (const auto& property : properties_) {
        const auto& counts = property.counts;
        attempts += counts.attempts;
        successes += counts.successes;
        vacuous += counts.vacuous;
        failures += counts.failures;
        disabled += counts.disabled;
    }
    counters_.set(counters_.add("assertion.attempts"), attempts);
    counters_.set(counters_.add("assertion.successes"), successes);
    counters_.set(counters_.add("assertion.vacuous"), vacuous);
    counters_.set(counters_.add("assertion.failures"), failures);
    counters_.set(counters_.add("assertion.disabled"), disabled);
    counters_.set(counters_.add("assertion.pending"), pendingPropertyAttempts());
}

void Scheduler::propertyInputChanged(SlotId slot) {
    for (const auto id : propertiesByInput_[slot.index()]) {
        auto& state = properties_[id];
        const auto& binding = state.binding;
        if (state.counts.pending && std::ranges::binary_search(binding.disableInputs, slot) &&
            binding.test(binding.frame, binding.predicates)) {
            ++state.counts.disabled;
            state.counts.pending = false;
        }
        if (slot == binding.clock) {
            const auto level = propertyClockLevel(slot);
            if (isPosedge(std::exchange(state.level, level), level))
                schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id}, 0);
        }
    }
}

void Scheduler::evaluateProperty(std::uint32_t id) {
    auto& state = properties_[id];
    const auto& binding = state.binding;
    if (!binding.test) return;
    auto& counts = state.counts;
    ++counts.attempts;
    if (binding.disable && binding.test(binding.frame, binding.predicates)) {
        counts.disabled += 1U + static_cast<unsigned>(counts.pending);
        counts.pending = false;
        return;
    }
    const auto complete = [&](bool pass, bool vacuous) {
        if (!pass)
            ++counts.failures;
        else if (vacuous)
            ++counts.vacuous;
        else
            ++counts.successes;
        if (pass ? binding.passAction : binding.failAction)
            schedule(Region::Reactive, {Kind::PropertyAction, Region::Reactive, id, pass}, 0);
    };
    const auto consequent = binding.predicates - 1;
    if (std::exchange(counts.pending, false))
        complete(binding.test(binding.frame, consequent), false);
    for (std::uint32_t i = 0; i < consequent; ++i) {
        if (!binding.test(binding.frame, i)) {
            complete(true, true);
            return;
        }
    }
    if (binding.next)
        counts.pending = true;
    else
        complete(binding.test(binding.frame, consequent), false);
}

void Scheduler::propertyAction(std::uint32_t id, bool pass) {
    const auto& binding = properties_[id].binding;
    if (binding.action) binding.action(binding.frame, pass);
}

}  // namespace kirimasim::kernel
