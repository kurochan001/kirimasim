// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <string>
#include <utility>

#include "kirimasim/kernel/edge.h"

namespace kirimasim::kernel {

unsigned Scheduler::propertyClockLevel(SlotId clock) const {
    const auto* v = store_.element(clock, 0);
    return logicOf(v[0] & 1, store_.layout(clock).domain == Domain::Four ? v[1] & 1 : 0);
}

std::optional<std::uint32_t> Scheduler::addProperty(PropertyBinding binding) {
    if (clockingSealed_ || !binding.test || !binding.predicates ||
        ((binding.passAction || binding.failAction) && !binding.action) ||
        binding.clock.index() >= store_.size() || properties_.size() == UINT32_MAX)
        return {};
    auto engine = PropertyEngine::compile(binding.program, binding.predicates, binding.matches);
    if (!engine) return {};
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
    properties_.push_back({std::move(binding), {}, std::move(observed), level, std::move(engine)});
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
    if (state.engine) {
        state.counts.pendingAtRemoval = state.engine->live();
        state.counts.residualsPeak = state.engine->residualsPeak();
    }
    state.engine.reset();
}

std::uint64_t Scheduler::pendingPropertyAttempts() const {
    std::uint64_t pending = 0;
    for (const auto& property : properties_)
        pending += property.engine ? property.engine->live() : property.counts.pendingAtRemoval;
    return pending;
}

void Scheduler::publishPropertyCounts() {
    if (properties_.empty()) return;
    std::uint64_t attempts = 0, successes = 0, vacuous = 0, failures = 0, disabled = 0,
                  residuals = 0;
    for (const auto& property : properties_) {
        const auto& counts = property.counts;
        residuals = std::max<std::uint64_t>(
            residuals, property.engine ? property.engine->residualsPeak() : counts.residualsPeak);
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
    counters_.set(counters_.add("assertion.residuals_peak"), residuals);
}

void Scheduler::propertyInputChanged(SlotId slot) {
    for (const auto id : propertiesByInput_[slot.index()]) {
        auto& state = properties_[id];
        const auto& binding = state.binding;
        if (state.engine && state.engine->live() &&
            std::ranges::binary_search(binding.disableInputs, slot) &&
            binding.test(binding.frame, binding.predicates))
            state.counts.disabled += state.engine->disableAll();
        if (slot == binding.clock) {
            const auto level = propertyClockLevel(slot);
            if (isPosedge(std::exchange(state.level, level), level))
                schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id}, 0);
        }
    }
}

// One clock event of a property: a disable ends every attempt and this one
// (16.12.13); otherwise a new attempt starts and every live attempt steps
// (ASSERTION_COVERAGE_SPEC, "Sequences and properties"). Actions run in
// Reactive, oldest attempt first.
void Scheduler::evaluateProperty(std::uint32_t id) {
    auto& state = properties_[id];
    const auto& binding = state.binding;
    if (!binding.test || !state.engine) return;
    auto& counts = state.counts;
    auto& engine = *state.engine;
    ++counts.attempts;
    if (binding.disable && binding.test(binding.frame, binding.predicates)) {
        counts.disabled += 1U + engine.disableAll();
        return;
    }
    propertyResolved_.clear();
    if (!engine.step(binding.test, binding.frame, true, propertyResolved_)) {
        engine.disableAll();
        runtimeError("kirima-assert-limit: concurrent property " + binding.name +
                     " has more than " + std::to_string(PropertyEngine::kNodeLimit) +
                     " residual nodes");
        return;
    }
    for (const auto& resolved : propertyResolved_) {
        const bool pass = resolved.outcome != PropertyEngine::Outcome::Fail;
        if (!pass)
            ++counts.failures;
        else if (resolved.outcome == PropertyEngine::Outcome::Vacuous)
            ++counts.vacuous;
        else
            ++counts.successes;
        if (pass ? binding.passAction : binding.failAction)
            schedule(Region::Reactive, {Kind::PropertyAction, Region::Reactive, id, pass}, 0);
    }
}

void Scheduler::propertyAction(std::uint32_t id, bool pass) {
    const auto& binding = properties_[id].binding;
    if (binding.action) binding.action(binding.frame, pass);
}

}  // namespace kirimasim::kernel
