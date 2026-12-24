// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The free variables of checkers (IEEE 1800-2023 17.7.2; ASSERTION_COVERAGE_SPEC,
// "Checkers"). Before the Observed region of a time step with a clock event of
// an assume set, its variables take values with which no assumption fails in
// this step, if such values are found.

#include <algorithm>
#include <map>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/sim.h"

namespace kirimasim::kernel {

namespace {

/// With more bits than this, not every value is tried.
constexpr std::uint32_t kExhaustiveBits = 12;
constexpr std::uint32_t kDraws = 1024;

}  // namespace

// The values that the variables are tried with, in the storage itself, where
// the predicates of the assumptions read them. Nothing learns of a trial: the
// values from before are back when the last one is over, and then the chosen
// ones are written as one change.
class Scheduler::FreeTrial {
public:
    explicit FreeTrial(Scheduler& scheduler) : s_(scheduler) {}
    FreeTrial(const FreeTrial&) = delete;
    FreeTrial& operator=(const FreeTrial&) = delete;

    void add(const FreeSetBinding& set) {
        for (const auto& variable : set.variables) {
            const auto& layout = s_.store_.layout(variable.slot);
            Place place{
                variable, layout.width, layout.domain == Domain::Four ? 2U : 1U, set.random, {}};
            keep(variable.slot, variable.elem);
            // The sampled value of an active free variable is its current one
            // (16.5.1), so the samples follow it.
            for (std::size_t i = 0; i < s_.sampled_.size(); ++i) {
                const auto& row = s_.sampled_[i];
                if (row.source.slot != variable.slot) continue;
                const bool whole = s_.store_.layout(row.current).elements > 1;
                if (!whole && row.source.elem != variable.elem) continue;
                keep(row.current, whole ? variable.elem : 0);
                place.samples.push_back(i);
            }
            bits_ += layout.width;
            places_.push_back(std::move(place));
        }
        for (const auto id : set.assumptions) {
            const bool clocked = !s_.properties_[id].instants.empty();
            if (clocked && !std::ranges::contains(clocked_, id, &Assumption::property))
                clocked_.push_back({id, {}});
        }
    }

    void solve() {
        draw();
        if (hold()) return;
        const auto first = values();
        if (bits_ <= kExhaustiveBits) {
            const auto count = std::uint32_t{1} << bits_;
            const auto start = places_.front().random->draw();
            for (std::uint32_t k = 0; k < count; ++k) {
                std::uint32_t value = (start + k) % count;
                for (auto& place : places_) {
                    write(place, std::span(&value, 1));
                    value >>= place.width;
                }
                if (hold()) return;
            }
        } else {
            for (std::uint32_t k = 1; k < kDraws; ++k) {
                draw();
                if (hold()) return;
            }
        }
        // Any values may be chosen (17.7.2).
        restore(first);
    }

    void finish() {
        std::pmr::vector<LateChange> changes(s_.ctx_.heap().memoryResource());
        const auto chosen = values();
        restore(before_);
        for (std::size_t i = 0; i < kept_.size(); ++i) {
            if (chosen[i] == before_[i]) continue;
            auto& change = changes.emplace_back();
            change.slot = kept_[i].slot;
            change.elem = kept_[i].elem;
            change.width = s_.store_.layout(change.slot).width;
            change.old = before_[i];
            change.now = chosen[i];
        }
        s_.publishSampleChanges(changes, kept_.size());
    }

private:
    struct Place {
        FreeSetBinding::Variable variable;
        std::uint32_t width, stride;
        Rng* random;
        std::vector<std::size_t> samples;
    };
    struct Assumption {
        std::uint32_t property;
        /// Whether it holds, for truth values of its predicates.
        std::map<std::vector<bool>, bool> known;
    };
    using Values = std::vector<std::vector<std::uint64_t>>;

    void keep(SlotId slot, std::uint32_t elem) {
        kept_.push_back({slot, elem});
        const auto* words = s_.store_.element(slot, elem);
        before_.emplace_back(words, words + s_.store_.layout(slot).elemWords);
    }
    Values values() const {
        Values result;
        result.reserve(kept_.size());
        for (const auto& at : kept_) {
            const auto* words = s_.store_.element(at.slot, at.elem);
            result.emplace_back(words, words + s_.store_.layout(at.slot).elemWords);
        }
        return result;
    }
    void restore(const Values& values) {
        for (std::size_t i = 0; i < kept_.size(); ++i)
            std::ranges::copy(values[i], s_.store_.element(kept_[i].slot, kept_[i].elem));
    }
    void draw() {
        std::vector<std::uint32_t> value;
        for (auto& place : places_) {
            value.clear();
            for (std::uint32_t bit = 0; bit < place.width; bit += 32)
                value.push_back(place.random->draw());
            write(place, value);
        }
    }
    /// The low bits of `value`, 32 in each, for a variable and its samples.
    void write(const Place& place, std::span<const std::uint32_t> value) {
        auto* words = s_.store_.element(place.variable.slot, place.variable.elem);
        for (std::size_t chunk = 0; 64 * chunk < place.width; ++chunk) {
            std::uint64_t word = value[2 * chunk];
            if (2 * chunk + 1 < value.size()) word |= std::uint64_t{value[2 * chunk + 1]} << 32;
            const auto left = place.width - 64 * chunk;
            if (left < 64) word &= (std::uint64_t{1} << left) - 1;
            words[place.stride * chunk] = word;
            if (place.stride == 2) words[2 * chunk + 1] = 0;
        }
        for (const auto i : place.samples) {
            auto& row = s_.sampled_[i];
            const auto& layout = s_.store_.layout(row.current);
            if (layout.elements > 1) {
                std::copy_n(words, layout.elemWords,
                            s_.store_.element(row.current, place.variable.elem));
            } else {
                s_.readSample(row);
                std::ranges::copy(row.scratch, s_.store_.element(row.current, 0));
            }
        }
    }

    bool hold() {
        return std::ranges::all_of(clocked_, [&](Assumption& a) { return holds(a); });
    }
    /// Whether the clock event of an assumption makes no attempt fail.
    bool holds(Assumption& assumption) {
        const auto& property = s_.properties_[assumption.property];
        const auto& binding = property.binding;
        if (!property.engine) return true;
        // The set exists at every time step, also that of a checker in a
        // procedure: an attempt begins in each (17.7.2).
        const auto ticks = property.instants.front();
        PropertyEngine::Starts starts;
        starts.plain = (ticks & 1) != 0 && (s_.assertionSite(binding.site) & kSiteOn) != 0 ? 1 : 0;
        if (starts.plain == 0 && property.engine->live() == 0) return true;
        if (binding.disable && binding.test(binding.frame, binding.predicates)) return true;
        const auto attempt = [&](const PropertyEngine::Hooks& hooks) {
            auto engine = *property.engine;
            std::vector<PropertyEngine::Resolved> resolved;
            engine.step(hooks, starts, resolved, nullptr);
            return std::ranges::none_of(
                resolved, [](const auto& r) { return r.outcome == PropertyEngine::Outcome::Fail; });
        };
        if (!binding.localChunks.empty())
            return attempt({binding.test, binding.testIn, binding.apply, binding.frame, ticks});
        std::vector<bool> truth(binding.predicates);
        for (const auto guard : property.guards)
            truth[guard] = binding.test(binding.frame, guard);
        const auto [found, added] = assumption.known.try_emplace(truth, false);
        if (added)
            found->second = attempt({[](void* values, std::uint32_t k) {
                                         return bool{(*static_cast<std::vector<bool>*>(values))[k]};
                                     },
                                     nullptr, nullptr, &truth, ticks});
        return found->second;
    }

    Scheduler& s_;
    std::vector<Place> places_;
    std::uint32_t bits_ = 0;
    std::vector<Assumption> clocked_;
    std::vector<FreeSetBinding::Variable> kept_;  ///< Every element that a trial writes.
    Values before_;
};

bool Scheduler::addFreeSet(FreeSetBinding binding) {
    if (binding.variables.empty() || binding.random == nullptr) return false;
    for (const auto& variable : binding.variables) {
        if (variable.slot.index() >= store_.size()) return false;
        const auto& layout = store_.layout(variable.slot);
        if ((layout.domain != Domain::Two && layout.domain != Domain::Four) || layout.width == 0 ||
            variable.elem >= layout.elements)
            return false;
    }
    if (std::ranges::any_of(binding.assumptions,
                            [&](std::uint32_t id) { return id >= properties_.size(); }))
        return false;
    ensureSlotTables();
    const auto set = static_cast<std::uint32_t>(freeSets_.size());
    if (binding.assumptions.empty()) unclockedFreeSets_.push_back(set);
    auto& added = freeSets_.emplace_back();
    added.group = set;
    for (const auto id : binding.assumptions) {
        auto& property = properties_[id];
        // One group from the sets that share an assumption.
        for (const auto other : property.freeSets) {
            const auto joined = freeSets_[other].group;
            for (auto& row : freeSets_)
                if (row.group == joined) row.group = set;
        }
        property.freeSets.push_back(set);
        if (!property.guards.empty()) continue;
        for (const auto& node : property.binding.program)
            switch (node.op) {
                case PropertyOp::Bool:
                case PropertyOp::Goto:
                case PropertyOp::NonConsecutive:
                case PropertyOp::Throughout:
                case PropertyOp::If:
                case PropertyOp::AcceptOn:
                case PropertyOp::RejectOn:
                    if (!std::ranges::contains(property.guards, node.pred))
                        property.guards.push_back(node.pred);
                    break;
                default: break;
            }
    }
    freeSets_[set].binding = std::move(binding);
    return true;
}

// The values are sought when the Observed region is about to begin (17.7.2).
void Scheduler::freeSetDue(std::uint32_t set) {
    freeSets_[set].due = true;
    const auto group = freeSets_[set].group;
    if (std::exchange(freeSets_[group].scheduled, true)) return;
    schedule(Region::PreObserved, {Kind::FreeSolve, Region::PreObserved, group}, 0);
}

void Scheduler::solveFreeSets(std::uint32_t group) {
    freeSets_[group].scheduled = false;
    FreeTrial trial(*this);
    for (auto& set : freeSets_)
        if (set.group == group && std::exchange(set.due, false)) trial.add(set.binding);
    trial.solve();
    trial.finish();
}

}  // namespace kirimasim::kernel
