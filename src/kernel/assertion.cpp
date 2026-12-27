// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/entry_list.h"

namespace kirimasim::kernel {

unsigned Scheduler::propertyClockLevel(SlotId clock) const {
    const auto* v = store_.element(clock, 0);
    return logicOf(v[0] & 1, store_.layout(clock).domain == Domain::Four ? v[1] & 1 : 0);
}

std::optional<std::uint32_t> Scheduler::addProperty(PropertyBinding binding) {
    if (clockingSealed_ || !binding.test || !binding.predicates ||
        ((binding.passAction || binding.failAction) && !binding.action) ||
        (!binding.localChunks.empty() && (!binding.testIn || !binding.apply)) ||
        binding.clocks.empty() || properties_.size() == UINT32_MAX)
        return {};
    // A clock is an event, also one that never occurs, or a one-bit slot.
    for (const auto& clock : binding.clocks) {
        if (clock.event) {
            if (*clock.event != kNone && clock.event->index() >= events_.size()) return {};
            continue;
        }
        if (clock.slot.index() >= store_.size()) return {};
        const auto& layout = store_.layout(clock.slot);
        if ((layout.domain != Domain::Two && layout.domain != Domain::Four) || layout.width != 1 ||
            layout.elements != 1)
            return {};
    }
    auto engine = PropertyEngine::compile(binding.program, binding.predicates, binding.matches,
                                          PropertyEngine::kNodeLimit, binding.localChunks,
                                          static_cast<std::uint32_t>(binding.clocks.size()));
    if (!engine) return {};
    const auto unique = [](auto& slots) {
        std::ranges::sort(slots);
        slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    };
    unique(binding.disableInputs);
    auto changes = binding.disableInputs;
    std::vector<EventId> occurs;
    for (const auto& clock : binding.clocks) {
        if (!clock.event)
            changes.push_back(clock.slot);
        else if (*clock.event != kNone)
            occurs.push_back(*clock.event);
    }
    if (binding.future) {
        if (binding.future->tick != kNone) {
            if (binding.future->tick.index() >= events_.size()) return {};
            occurs.push_back(binding.future->tick);
        }
        for (const auto& [from, to] : binding.future->kept)
            if (from.index() >= store_.size() || to.index() >= store_.size() ||
                store_.layout(from).elements != store_.layout(to).elements ||
                store_.layout(from).elemWords != store_.layout(to).elemWords)
                return {};
    }
    unique(changes);
    unique(occurs);
    auto observed = changes;
    observed.insert(observed.end(), binding.sampledInputs.begin(), binding.sampledInputs.end());
    unique(observed);
    if (!observed.empty() && observed.back().index() >= store_.size()) return {};
    ensureSlotTables();
    // Reserve all observer links before assigning an identity. A failed
    // allocation leaves no subscribed callbacks or incremented observer counts.
    if (!changes.empty())
        propertiesByInput_.resize(
            std::max(propertiesByInput_.size(), std::size_t{changes.back().index()} + 1));
    if (!occurs.empty())
        propertiesByEvent_.resize(
            std::max(propertiesByEvent_.size(), std::size_t{occurs.back().index()} + 1));
    for (const auto event : occurs) {
        auto& entries = propertiesByEvent_[event.index()];
        reserveMore(entries);
    }
    reserveMore(abortable_);
    for (const auto slot : changes) {
        auto& entries = propertiesByInput_[slot.index()];
        reserveMore(entries);
    }
    const auto id = static_cast<std::uint32_t>(properties_.size());
    if (binding.site != UINT32_MAX) {
        if (binding.site >= siteProperties_.size())
            siteProperties_.resize(std::size_t{binding.site} + 1, kNone);
        siteProperties_[binding.site] = id;
    }
    std::vector<unsigned> levels;
    levels.reserve(binding.clocks.size());
    for (const auto& clock : binding.clocks)
        levels.push_back(clock.event ? 0U : propertyClockLevel(clock.slot));
    auto& state = properties_.emplace_back();
    state.binding = std::move(binding);
    state.observed = std::move(observed);
    state.levels = std::move(levels);
    state.engine = std::move(engine);
    for (const auto event : occurs)
        propertiesByEvent_[event.index()].push_back(id);
    for (const auto slot : changes)
        propertiesByInput_[slot.index()].push_back(id);
    if (!state.engine->asyncAborts().empty()) abortable_.push_back(id);
    for (const auto slot : properties_.back().observed) {
        observersChanged(subscriptions_[slot.index()]);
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
        observersChanged(subscriptions_[slot.index()]);
    }
    for (const auto& clock : state.binding.clocks)
        if (clock.event && clock.event->index() < propertiesByEvent_.size())
            std::erase(propertiesByEvent_[clock.event->index()], id);
    std::erase(abortable_, id);
    if (const auto& future = state.binding.future;
        future && future->tick.index() < propertiesByEvent_.size())
        std::erase(propertiesByEvent_[future->tick.index()], id);
    // What names a cover statement stays for the coverage file; the
    // callbacks go with the interpreter that bound them.
    PropertyBinding kept;
    kept.name = std::move(state.binding.name);
    kept.cover = state.binding.cover;
    kept.source = state.binding.source;
    kept.matches = state.binding.matches;
    state.binding = std::move(kept);
    if (state.engine) {
        state.counts.pendingAtRemoval = pendingAttempts(state);
        state.counts.residualsPeak = state.engine->residualsPeak();
    }
    state.engine.reset();
}

// Those that began at a step still waiting for the global clock are pending too.
std::uint64_t Scheduler::pendingAttempts(const Property& property) {
    if (!property.engine) return property.counts.pendingAtRemoval;
    std::uint64_t pending = property.engine->live();
    for (const auto& step : property.steps)
        pending += step.plain + step.captured.size();
    return pending;
}

std::uint64_t Scheduler::pendingPropertyAttempts() const {
    std::uint64_t pending = 0;
    for (const auto& property : properties_)
        pending += pendingAttempts(property);
    return pending;
}

// A disable or a control. With steps that wait, it reaches what does not end
// at them, which is known when they are taken (16.9.4).
void Scheduler::endAttempts(Property& property, AttemptEnd how) {
    if (!property.engine) return;
    if (property.steps.empty()) {
        tellEnds(property, how, time_);
        property.counts.disabled += property.engine->disableAll();
        return;
    }
    if (property.steps.back().ends != AttemptEnd::None && !property.steps.back().only) return;
    auto& step = property.steps.emplace_back();
    step.ends = how;
    step.time = time_;
}

// --- What VPI is told (39.4) ----------------------------------------------------

void Scheduler::watchAssertion(std::uint32_t site, std::uint8_t what) {
    if (site >= watchedSites_.size()) watchedSites_.resize(std::size_t{site} + 1);
    watchedSites_[site] = static_cast<std::uint8_t>((watched(site) & kWatchCoverage) | what);
}

void Scheduler::countAssertion(std::uint32_t site, std::uint32_t first) {
    if (site >= watchedSites_.size()) watchedSites_.resize(std::size_t{site} + 1);
    watchedSites_[site] |= kWatchCoverage;
    if (site >= sitePoints_.size()) sitePoints_.resize(std::size_t{site} + 1);
    sitePoints_[site] = first;
}

namespace {
/// The point of an event among the six of its assertion
/// (ASSERTION_COVERAGE_SPEC, "Assertion points").
std::optional<std::uint32_t> pointOf(AssertionEvent::Kind kind) {
    using K = AssertionEvent::Kind;
    switch (kind) {
        case K::Start: return 0;
        case K::Success: return 1;
        case K::VacuousSuccess: return 2;
        case K::Failure: return 3;
        case K::Disabled: return 4;
        case K::Kill: return 5;
        case K::StepSuccess:
        case K::StepFailure:
        case K::Control: break;
    }
    return std::nullopt;
}
}  // namespace

void Scheduler::tellSteps(std::uint32_t site, std::uint64_t start, bool on) {
    if (on)
        steppedAttempts_[site].insert(start);
    else if (const auto found = steppedAttempts_.find(site); found != steppedAttempts_.end())
        found->second.erase(start);
}

// The one place that says who hears of an event: the points of the assertion;
// of all assertions the watcher always, of one when it is watched, and for one
// with a function of the next global tick at that tick (39.4.2.1).
void Scheduler::tell(AssertionEvent event) {
    const auto what = event.site == UINT32_MAX ? kWatchEvents : watched(event.site);
    if ((what & kWatchCoverage) != 0)
        if (const auto point = pointOf(event.kind))
            ctx_.coverage().hitCode(sitePoints_[event.site] + *point);
    if (!assertionWatcher_ || (what & ~unsigned{kWatchCoverage}) == 0) return;
    auto* property = event.site == UINT32_MAX ? nullptr : propertyOf(event.site);
    auto& to = property && property->binding.future ? property->told : assertionEvents_;
    to.push_back(std::move(event));
}

// Calls the watcher from a place where the application may do anything that a
// system task may. What happens meanwhile is told after it, in order.
void Scheduler::tellAssertions() {
    if (assertionEvents_.empty() || tellingAssertions_) return;
    tellingAssertions_ = true;
    for (std::size_t i = 0; i < assertionEvents_.size(); ++i) {
        const auto event = std::move(assertionEvents_[i]);
        assertionWatcher_(assertionWatcherContext_, event);
    }
    assertionEvents_.clear();
    tellingAssertions_ = false;
}

// From a place where it may not, the Observed region of this time step tells it.
void Scheduler::tellLater() {
    if (!assertionEvents_.empty())
        schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, 0, 5}, 0);
}

namespace {
std::uint64_t startOf(std::span<const std::pair<std::uint64_t, std::uint64_t>> begun,
                      std::uint64_t attempt) {
    const auto after =
        std::upper_bound(begun.begin(), begun.end(), attempt,
                         [](std::uint64_t n, const auto& entry) { return n < entry.first; });
    return after == begun.begin() ? 0 : std::prev(after)->second;
}
}  // namespace

void Scheduler::tellEnds(const Property& property, AttemptEnd how, std::uint64_t time) {
    const auto site = property.binding.site;
    if (!watched(site) || !property.engine ||
        (how != AttemptEnd::Disabled && how != AttemptEnd::Killed))
        return;
    for (const auto attempt : property.engine->liveAttempts())
        tell({.kind = how == AttemptEnd::Killed ? AssertionEvent::Kind::Kill
                                                : AssertionEvent::Kind::Disabled,
              .site = site,
              .time = time,
              .start = startOf(property.begun, attempt)});
}

// What the attempts of a property did at one step: the steps that VPI asked for,
// and then what ended, with the condition where a failure happened.
void Scheduler::tellSteps(const Property& property, const Property::Step& taken) {
    const auto site = property.binding.site;
    const auto stepped = steppedAttempts_.find(site);
    const auto found = [&](std::uint64_t attempt) {
        return std::ranges::find(propertySteps_, attempt, &PropertyEngine::Step::attempt);
    };
    // The predicates that matched, and at last the one that did not.
    const auto matched = [](const PropertyEngine::Step& step, bool failed) {
        std::vector<std::uint32_t> predicates;
        std::optional<std::uint32_t> wrong;
        for (const auto& [predicate, holds] : step.read)
            if (holds)
                predicates.push_back(predicate);
            else
                wrong = predicate;
        if (failed && !wrong && !predicates.empty()) wrong = predicates.back();
        if (failed && wrong) {
            std::erase(predicates, *wrong);
            predicates.push_back(*wrong);
        }
        return predicates;
    };
    const auto fails = [&](const PropertyEngine::Step& step) {
        return step.unmatched ||
               std::ranges::any_of(propertyResolved_, [&](const PropertyEngine::Resolved& r) {
                   return r.attempt == step.attempt && r.outcome == PropertyEngine::Outcome::Fail;
               });
    };
    const auto failure = [&](std::uint64_t attempt) {
        const auto step = found(attempt);
        return AssertionEvent{.kind = AssertionEvent::Kind::Failure,
                              .site = site,
                              .time = taken.time,
                              .start = startOf(property.begun, attempt),
                              .predicates = step == propertySteps_.end()
                                                ? std::vector<std::uint32_t>{}
                                                : matched(*step, true)};
    };
    for (const auto& step : propertySteps_) {
        const auto start = startOf(property.begun, step.attempt);
        if (stepped == steppedAttempts_.end() || !stepped->second.contains(start)) continue;
        // A step is one at a clock event that the attempt goes on at (39.5.2).
        if (taken.ticks == 0 || (step.read.empty() && step.from == step.to)) continue;
        const bool failed = fails(step);
        tell(
            {.kind = failed ? AssertionEvent::Kind::StepFailure : AssertionEvent::Kind::StepSuccess,
             .site = site,
             .time = taken.time,
             .start = start,
             .predicates = matched(step, failed),
             .from = step.from,
             .to = step.to});
    }
    for (const auto& resolved : propertyResolved_)
        if (resolved.outcome == PropertyEngine::Outcome::Fail)
            tell(failure(resolved.attempt));
        else
            tell({.kind = resolved.outcome == PropertyEngine::Outcome::Vacuous
                              ? AssertionEvent::Kind::VacuousSuccess
                              : AssertionEvent::Kind::Success,
                  .site = site,
                  .time = taken.time,
                  .start = startOf(property.begun, resolved.attempt)});
    for (const auto& step : propertySteps_)
        if (step.unmatched) tell(failure(step.attempt));
}

void Scheduler::assertionResult(ProcessId p, std::uint32_t site, bool pass, bool deferred,
                                bool final, std::uint32_t assertion) {
    if (!watched(site)) return;
    tell({.kind = AssertionEvent::Kind::Start, .site = site, .time = time_, .start = time_});
    if (deferred) {
        PendingReport r;
        r.result = pass;
        r.final = final;
        r.assertion = assertion;
        r.site = site;
        addPending(p, std::move(r));
    } else {
        tellResult(site, pass);
    }
    tellAssertions();
}

void Scheduler::tellResult(std::uint32_t site, bool pass) {
    tell({.kind = pass ? AssertionEvent::Kind::Success : AssertionEvent::Kind::Failure,
          .site = site,
          .time = time_,
          .start = time_});
}

std::vector<CoverResult> Scheduler::coverResults() const {
    std::vector<CoverResult> covers;
    for (const auto& property : properties_)
        if (property.binding.cover)
            covers.push_back({property.binding.name, property.binding.source,
                              property.binding.matches, property.counts});
    std::ranges::sort(covers, {}, [](const CoverResult& c) { return std::tie(c.name, c.source); });
    return covers;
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
        if (state.engine && (state.engine->live() || !state.steps.empty()) &&
            std::ranges::binary_search(binding.disableInputs, slot) &&
            binding.test(binding.frame, binding.predicates)) {
            endAttempts(state, AttemptEnd::Disabled);
            tellLater();
            // A process goes on after the Observed region (16.17).
            if (binding.expect)
                schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id, 2}, 0);
        }
        for (std::uint32_t k = 0; k < binding.clocks.size(); ++k) {
            if (binding.clocks[k].event || slot != binding.clocks[k].slot) continue;
            const auto level = propertyClockLevel(slot);
            if (isPosedge(std::exchange(state.levels[k], level), level)) tickProperty(id, k);
        }
    }
}

// The clocks that tick before the same Observed region tick at one instant
// (UNSPECIFIED_BEHAVIOR.md L20).
void Scheduler::tickProperty(std::uint32_t id, std::uint32_t clock) {
    auto& state = properties_[id];
    if (clock == 0) ++state.ticks;
    for (const auto set : state.freeSets)
        freeSetDue(set);
    const auto bit = std::uint64_t{1} << clock;
    for (auto& instant : state.instants)
        if ((instant & bit) == 0) {
            instant |= bit;
            return;
        }
    state.instants.push_back(bit);
    schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id}, 0);
}

std::uint64_t Scheduler::unpublished(EventId event) const {
    std::uint64_t count = 0;
    for (const auto& block : clocking_)
        if (block.event == event) count += block.occurred - block.count;
    return count;
}

// One instant of a property: a disable ends every attempt and this one
// (16.12.13); otherwise a new attempt starts and every live attempt steps
// (ASSERTION_COVERAGE_SPEC, "Sequences and properties"). The detectors of
// sequence methods step at every instant (16.13.6). Calls of match items and
// then actions run in Reactive, oldest attempt first (16.11). Attempts begin
// only when the leading clock ticks.
//
// The attempts of a queued property begin with the instances that matured
// (16.14.6): at a clock event, or `late`, alone, when they matured after the
// clock event of this time slot. Those of an `expect` begin with the processes
// that reached it before the event (16.17).
void Scheduler::evaluateProperty(std::uint32_t id, bool late) {
    auto& state = properties_[id];
    const auto& binding = state.binding;
    if (!binding.test || !state.engine) return;
    if (!late) {
        // An event that a clocking block publishes later in this region is of
        // the same instant.
        if (binding.clocks.size() > 1 && std::ranges::any_of(binding.clocks, [&](const auto& c) {
                return c.event && unpublished(*c.event) != 0;
            })) {
            schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id}, 0);
            return;
        }
    }
    // What matures late belongs to the last instant of the leading clock.
    std::uint64_t ticks = state.leading;
    if (!late) {
        ticks = state.instants.front();
        state.instants.erase(state.instants.begin());
    }
    const bool leads = (ticks & 1) != 0;
    if (leads) state.leading = ticks;
    if (!late && leads) {
        state.evaluatedAt = time_;
        ++state.evaluated;
    }
    // A site that is off starts no attempt; the live ones go on (20.11).
    // The instances of a queued property were let in when it was reached.
    Property::Step step;
    step.time = time_;
    step.ticks = ticks;
    step.site = assertionSite(binding.site);
    step.late = late;
    if (binding.expect)
        std::erase_if(state.expects, [&](const Property::Expect& e) {
            if (processes_[e.process.index()].gen == e.gen) return false;
            // Its process has ended or left the statement.
            if (e.attempt && state.engine->disable(*e.attempt)) ++state.counts.disabled;
            return true;
        });
    if (!leads) {
        // Nothing begins.
    } else if (binding.queued) {
        step.captured = std::exchange(state.maturedWith, {});
        step.plain = std::exchange(state.matured, 0);
    } else if (binding.expect) {
        auto attempt = state.engine->nextAttempt();
        for (auto& e : state.expects) {
            if (e.attempt || e.after >= state.evaluated) continue;
            e.attempt = attempt++;
            if (binding.localChunks.empty() || e.captured.empty())
                ++step.plain;
            else
                step.captured.push_back(std::move(e.captured));
        }
    } else if ((step.site & kSiteOn) != 0) {
        step.plain = 1;
    }
    if (binding.future)
        keepStep(state, std::move(step));
    else
        takeStep(id, step);
}

// A tick of the same time step reads the conditions itself. Without a true one
// nothing changes: whatever is not an abort waits for its clock, and what
// begins at the next instant may begin at a later one.
void Scheduler::abortProperty(std::uint32_t id) {
    const auto& state = properties_[id];
    const auto& binding = state.binding;
    if (!binding.test || !state.engine || !state.instants.empty()) return;
    if (std::ranges::none_of(state.engine->asyncAborts(), [&](std::uint32_t condition) {
            return binding.test(binding.frame, condition);
        }))
        return;
    Property::Step step;
    step.time = time_;
    step.site = assertionSite(binding.site);
    takeStep(id, step);
}

// A property with functions of the next global tick (16.9.4): the step waits
// for it with the sampled values, the disable condition and the attempts of
// its own clock event.
void Scheduler::keepStep(Property& state, Property::Step step) {
    const auto& binding = state.binding;
    const auto begun = step.plain + step.captured.size();
    if (!binding.future || (step.late && begun == 0)) return;
    state.counts.attempts += begun;
    step.disabled = binding.disable && binding.test(binding.frame, binding.predicates);
    if (step.disabled) {
        state.counts.disabled += begun;
        tellBegun(binding.site, begun, step.time, true);
        step.plain = 0;
        step.captured.clear();
    }
    for (const auto& kept : binding.future->kept) {
        const auto& layout = store_.layout(kept.first);
        const auto* words = store_.element(kept.first, 0);
        step.kept.insert(step.kept.end(), words,
                         words + std::size_t{layout.elements} * layout.elemWords);
    }
    state.steps.push_back(std::move(step));
}

// The global clock ticks: the steps of the time steps before this one are
// taken, in the order of their clock events.
void Scheduler::takeKeptSteps(std::uint32_t id) {
    auto& state = properties_[id];
    if (!state.engine || !state.binding.future) return;
    // An end after them needs no further tick.
    while (!state.steps.empty() &&
           (state.steps.front().time < time_ || state.steps.front().ends != AttemptEnd::None)) {
        const auto step = std::move(state.steps.front());
        state.steps.pop_front();
        if (step.only) {
            killAttempt(state, *step.only, step.time);
            continue;
        }
        if (step.ends != AttemptEnd::None) {
            tellEnds(state, step.ends, step.time);
            state.counts.disabled += state.engine->disableAll();
            continue;
        }
        const auto* words = step.kept.data();
        for (const auto& kept : state.binding.future->kept) {
            const auto& layout = store_.layout(kept.second);
            const auto count = std::size_t{layout.elements} * layout.elemWords;
            std::copy_n(words, count, store_.element(kept.second, 0));
            words += count;
        }
        takeStep(id, step);
    }
    // 39.4.2.1: what happened strictly before this tick.
    const auto now = std::ranges::stable_partition(
        state.told, [&](const AssertionEvent& event) { return event.time < time_; });
    assertionEvents_.insert(assertionEvents_.end(), std::make_move_iterator(state.told.begin()),
                            std::make_move_iterator(now.begin()));
    state.told.erase(state.told.begin(), now.begin());
}

void Scheduler::tellBegun(std::uint32_t site, std::size_t attempts, std::uint64_t time,
                          bool disabled) {
    if (!watched(site)) return;
    for (; attempts != 0; --attempts) {
        tell({.kind = AssertionEvent::Kind::Start, .site = site, .time = time, .start = time});
        if (disabled)
            tell({.kind = AssertionEvent::Kind::Disabled,
                  .site = site,
                  .time = time,
                  .start = time});
    }
}

void Scheduler::takeStep(std::uint32_t id, const Property::Step& step) {
    auto& state = properties_[id];
    if (!state.engine) return;
    const auto& binding = state.binding;
    auto& counts = state.counts;
    auto& engine = *state.engine;
    const bool late = step.late;
    const std::uint8_t site = step.site;
    const PropertyEngine::Starts starts{step.plain, step.captured, late};
    const PropertyEngine::Hooks hooks{binding.test, binding.testIn, binding.apply, binding.frame,
                                      step.ticks};
    const auto overLimit = [&] {
        engine.disableAll();
        runtimeError("kirima-assert-limit: concurrent property " + binding.name +
                     " has more than " + std::to_string(PropertyEngine::kNodeLimit) +
                     " residual nodes, or an attempt with more than that many matches at "
                     "one clock event");
    };
    if (starts.count() == 0 && (late || !engine.live())) {
        if (late) return;
        if (engine.detects() && !engine.idle(hooks)) overLimit();
        return;
    }
    constexpr std::uint8_t kActions = kSitePass | kSiteVacuousPass | kSiteFail;
    auto& actions = state.actions;
    if (starts.count() != 0) {
        if (assertionWatcher_ && binding.site != UINT32_MAX)
            state.begun.emplace_back(engine.nextAttempt(), step.time);
        if (!binding.future) counts.attempts += starts.count();
        if (actions.empty() || actions.back().second != (site & kActions))
            actions.emplace_back(engine.nextAttempt(), static_cast<std::uint8_t>(site & kActions));
    }
    if (binding.future ? step.disabled
                       : binding.disable && binding.test(binding.frame, binding.predicates)) {
        tellEnds(state, AttemptEnd::Disabled, step.time);
        tellBegun(binding.site, starts.count(), step.time, true);
        counts.disabled += starts.count() + engine.disableAll();
        state.begun.clear();
        if (binding.expect) endDisabledExpects(id);
        if (!late && engine.detects() && !engine.idle(hooks)) overLimit();
        return;
    }
    propertyResolved_.clear();
    propertyCalls_.clear();
    propertySteps_.clear();
    const auto watching = watched(binding.site);
    if (!engine.step(hooks, starts, propertyResolved_, &propertyCalls_,
                     (watching & (kWatchFailures | kWatchSteps)) != 0 ? &propertySteps_
                                                                      : nullptr)) {
        overLimit();
        return;
    }
    if (watching != 0) {
        tellBegun(binding.site, starts.count(), step.time, false);
        tellSteps(state, step);
    }
    for (auto& call : propertyCalls_)
        schedulePropertyCall({id, call.item, std::move(call.valuation), {}});
    bool matched = false;
    for (auto& resolved : propertyResolved_) {
        const bool pass = resolved.outcome != PropertyEngine::Outcome::Fail;
        matched = matched || pass;
        if (!pass)
            ++counts.failures;
        else if (resolved.outcome == PropertyEngine::Outcome::Vacuous)
            ++counts.vacuous;
        else
            ++counts.successes;
        // The action controls in force when the attempt started (L8).
        const std::uint8_t allowed = !pass ? kSiteFail
                                     : resolved.outcome == PropertyEngine::Outcome::Vacuous
                                         ? kSiteVacuousPass
                                         : kSitePass;
        const auto from =
            std::upper_bound(actions.begin(), actions.end(), resolved.attempt,
                             [](std::uint64_t n, const auto& entry) { return n < entry.first; });
        const std::uint8_t controls = from == actions.begin() ? site : std::prev(from)->second;
        if (binding.expect) {
            const auto waiting = std::ranges::find(state.expects, std::optional(resolved.attempt),
                                                   &Property::Expect::attempt);
            if (waiting != state.expects.end()) {
                endExpect(*waiting, !(controls & allowed) ? ExpectEnd::None
                                    : pass                ? ExpectEnd::Pass
                                                          : ExpectEnd::Fail);
                state.expects.erase(waiting);
            }
        } else if ((pass ? binding.passAction : binding.failAction) && (controls & allowed)) {
            schedulePropertyCall({id, 0, std::move(resolved.captured), pass});
        }
    }
    if (matched && binding.matchEvent) trigger(*binding.matchEvent);
    // Only the entry of the oldest live attempt and those after it are read
    // again.
    const auto oldest = engine.oldestAttempt();
    std::size_t drop = 0;
    while (drop + 1 < actions.size() && actions[drop + 1].first <= oldest)
        ++drop;
    actions.erase(actions.begin(), actions.begin() + static_cast<std::ptrdiff_t>(drop));
    drop = 0;
    while (drop + 1 < state.begun.size() && state.begun[drop + 1].first <= oldest)
        ++drop;
    state.begun.erase(state.begun.begin(), state.begun.begin() + static_cast<std::ptrdiff_t>(drop));
}

void Scheduler::queueProperty(ProcessId p, std::uint32_t property,
                              std::vector<std::uint64_t> captured, std::uint32_t assertion) {
    const auto site = properties_[property].binding.site;
    if ((assertionSite(site) & kSiteOn) == 0) return;
    PendingReport r;
    r.property = property;
    r.captured = std::move(captured);
    r.assertion = assertion;
    r.site = site;
    addPending(p, std::move(r));
}

void Scheduler::expectProperty(ProcessId p, std::uint32_t property,
                               std::vector<std::uint64_t> captured, void (*ended)(void*, ExpectEnd),
                               void* frame) {
    auto& state = properties_[property];
    std::erase_if(state.expects, [&](const Property::Expect& e) {
        return !e.attempt && processes_[e.process.index()].gen != e.gen;
    });
    // The clock events of this time step that Observed has yet to evaluate
    // came before the statement; so did an event that its clocking block has
    // yet to publish.
    auto after = state.ticks;
    if (const auto event = state.binding.clocks.front().event) after += unpublished(*event);
    state.expects.push_back(
        {p, processes_[p.index()].gen, after, std::move(captured), ended, frame});
}

void Scheduler::endExpect(Property::Expect& e, ExpectEnd how) {
    if (processes_[e.process.index()].gen != e.gen) return;
    e.ended(e.frame, how);
    if (processes_[e.process.index()].suspended) [[unlikely]]
        endSuspendedWait(e.process, true);
    else
        wake(e.process, true);
}

void Scheduler::endDisabledExpects(std::uint32_t id) {
    auto& state = properties_[id];
    std::erase_if(state.expects, [&](Property::Expect& e) {
        if (!e.attempt || (state.engine && state.engine->live(*e.attempt))) return false;
        endExpect(e, ExpectEnd::None);
        return true;
    });
}

void Scheduler::matureProperty(std::uint32_t id, std::vector<std::uint64_t> captured) {
    auto& state = properties_[id];
    const bool first = state.matured == 0 && state.maturedWith.empty();
    if (captured.empty())
        ++state.matured;
    else
        state.maturedWith.push_back(std::move(captured));
    // One event starts all that mature together after the clock.
    if (first && state.evaluatedAt == time_)
        schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id, 1}, 0);
}

void Scheduler::setAssertionSites(std::vector<AssertionSite> sites,
                                  std::vector<AssertionScope> scopes) {
    siteStates_.assign(sites.size(), kSiteDefault);
    sites_ = std::move(sites);
    siteScopes_ = std::move(scopes);
}

// $assertcontrol (20.11; ASSERTION_COVERAGE_SPEC, "Assertion control"). A
// site is reached by its types and by its place: without a list, from the
// top scopes; with one, from each scope named (levels as $dumpvars counts
// them, WAVEFORM.md 4) or as the site named.
bool Scheduler::assertControl(AssertionControl control, std::uint32_t types,
                              std::uint32_t directives, std::uint32_t levels,
                              std::span<const AssertionTarget> targets) {
    std::vector<std::uint32_t> reached;
    const auto n = static_cast<std::uint32_t>(siteScopes_.size());
    // The level of row r below root, or 0 when r is not inside it.
    const auto level = [&](std::uint32_t r, std::uint32_t root) -> std::uint32_t {
        if (root >= n) return 0;
        std::uint32_t l = 1;
        while (r < n && r != root) {
            if (siteScopes_[r].module) ++l;
            r = siteScopes_[r].parent;
        }
        return r == root ? l : 0;
    };
    const auto within = [&](std::uint32_t r, std::uint32_t root) {
        const std::uint32_t l = level(r, root);
        return l != 0 && (levels == 0 || l <= levels);
    };
    for (std::uint32_t s = 0; s < sites_.size(); ++s) {
        const AssertionSite& site = sites_[s];
        if ((site.type & types) == 0 || (site.directive != 0 && (site.directive & directives) == 0))
            continue;
        bool placed = false;
        if (targets.empty()) {
            if (site.scope >= n) {
                placed = true;
            } else {
                std::uint32_t top = site.scope;
                while (siteScopes_[top].parent < n)
                    top = siteScopes_[top].parent;
                placed = within(site.scope, top);
            }
        }
        for (const AssertionTarget& t : targets)
            placed = placed || (t.site ? t.id == s : site.scope < n && within(site.scope, t.id));
        if (placed) reached.push_back(s);
    }
    return controlAssertions(control, reached, targets.empty());
}

std::vector<std::uint32_t> Scheduler::assertionSitesOf(std::uint32_t types) const {
    std::vector<std::uint32_t> found;
    for (std::uint32_t site = 0; site < sites_.size(); ++site)
        if ((sites_[site].type & types) != 0) found.push_back(site);
    return found;
}

bool Scheduler::controlAssertions(AssertionControl control, std::span<const std::uint32_t> sites,
                                  bool all) {
    bool ok = true;
    for (const auto site : sites)
        ok = controlSite(site, control, !all) && ok;
    // Table 20-8: without a list of assertions, one of the assertion system.
    if (all) tell({.control = control, .time = time_, .start = time_});
    tellAssertions();
    return ok;
}

// What a control does to one assertion (20.11, 39.5), whoever asks for it.
bool Scheduler::controlSite(std::uint32_t s, AssertionControl control, bool named) {
    using C = AssertionControl;
    std::uint8_t& state = siteStates_[s];
    const AssertionSite& site = sites_[s];
    const bool expect = site.type == 16;
    const bool report = site.directive == 0 && !expect;
    if (state & kSiteEnded) return true;
    if ((state & kSiteLocked) && control != C::Unlock && control != C::End) return true;
    // The action controls do not reach violation reports; On, Off and Kill do
    // not reach an expect.
    const bool acts = control >= C::PassOn && control <= C::VacuousOff;
    if ((report && acts) || (expect && !acts && control != C::Lock && control != C::Unlock))
        return true;
    bool ok = true;
    const auto discard = [&](AttemptEnd how) {
        if (auto* property = propertyOf(s)) {
            endAttempts(*property, how);
            property->matured = 0;
            property->maturedWith.clear();
        }
        ok = discardResults(s, how == AttemptEnd::Killed);
    };
    const auto without = [&](unsigned bits) { state = static_cast<std::uint8_t>(state & ~bits); };
    switch (control) {
        case C::None: break;
        case C::Lock: state |= kSiteLocked; break;
        case C::Unlock: without(kSiteLocked); break;
        case C::On: state |= kSiteOn; break;
        case C::Off: without(kSiteOn); break;
        case C::Kill:
            without(kSiteOn);
            discard(AttemptEnd::Killed);
            break;
        case C::PassOn: state |= kSitePass | kSiteVacuousPass; break;
        case C::PassOff: without(kSitePass | kSiteVacuousPass); break;
        case C::FailOn: state |= kSiteFail; break;
        case C::FailOff: without(kSiteFail); break;
        case C::NonvacuousOn: state |= kSitePass; break;
        case C::VacuousOff: without(kSiteVacuousPass); break;
        case C::Reset:
            state = kSiteDefault;
            steppedAttempts_.erase(s);
            discard(AttemptEnd::Discarded);
            break;
        case C::End:
            state = kSiteEnded;
            discard(AttemptEnd::Discarded);
            break;
    }
    if (named) tell({.control = control, .site = s, .time = time_, .start = time_});
    return ok;
}

// Drops what a deferred assertion has on the queues (39.5.3). Each result that
// VPI waits for is an attempt, which began at this time.
bool Scheduler::discardResults(std::uint32_t site, bool kill) {
    if (kill && watched(site))
        for (const auto& process : processes_)
            for (const auto& report : process.pending)
                if (report.site == site && report.result)
                    tell({.kind = AssertionEvent::Kind::Kill,
                          .site = site,
                          .time = time_,
                          .start = time_});
    return discardDeferredAssertions(std::nullopt, kNone, site);
}

void Scheduler::killAttempt(Property& property, std::uint64_t start, std::uint64_t time) {
    if (!property.engine) return;
    for (const auto attempt : property.engine->liveAttempts())
        if (startOf(property.begun, attempt) == start && property.engine->disable(attempt)) {
            ++property.counts.disabled;
            tell({.kind = AssertionEvent::Kind::Kill,
                  .site = property.binding.site,
                  .time = time,
                  .start = start});
        }
}

bool Scheduler::killAttempts(std::uint32_t site, std::uint64_t start) {
    if (site >= sites_.size() || (siteStates_[site] & (kSiteLocked | kSiteEnded)) != 0) return true;
    bool ok = true;
    if (auto* property = propertyOf(site)) {
        if (property->steps.empty()) {
            killAttempt(*property, start, time_);
        } else {
            // As endAttempts: what does not end at the steps that wait.
            auto& step = property->steps.emplace_back();
            step.ends = AttemptEnd::Killed;
            step.only = start;
            step.time = time_;
        }
    } else if (start == time_) {
        ok = discardResults(site, true);
    }
    tellAssertions();
    return ok;
}

void Scheduler::schedulePropertyCall(PendingPropertyCall call) {
    std::uint32_t slot = 0;
    if (!freePropertyCalls_.empty()) {
        slot = freePropertyCalls_.back();
        freePropertyCalls_.pop_back();
        pendingPropertyCalls_[slot] = std::move(call);
    } else {
        slot = static_cast<std::uint32_t>(pendingPropertyCalls_.size());
        pendingPropertyCalls_.push_back(std::move(call));
    }
    schedule(Region::Reactive, {Kind::PropertyCall, Region::Reactive, slot}, 0);
}

void Scheduler::propertyCall(std::uint32_t slot) {
    const PendingPropertyCall call = std::move(pendingPropertyCalls_[slot]);
    pendingPropertyCalls_[slot] = {};
    freePropertyCalls_.push_back(slot);
    const auto& binding = properties_[call.property].binding;
    if (call.pass) {
        if (binding.action) binding.action(binding.frame, *call.pass, call.valuation);
    } else if (binding.call) {
        binding.call(binding.frame, call.item, call.valuation);
    }
}

}  // namespace kirimasim::kernel
