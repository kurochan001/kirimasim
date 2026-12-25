// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/module_path.h"

#include <algorithm>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <tuple>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"

namespace kirimasim::kernel {

std::optional<ModulePathDelays> modulePathDelays(std::span<const std::uint64_t> values) noexcept {
    std::array<std::optional<std::uint64_t>, 12> given{};
    if (values.size() > given.size()) return std::nullopt;
    std::copy(values.begin(), values.end(), given.begin());
    return spreadTransitions<std::uint64_t>(std::span(given.data(), values.size()));
}

unsigned modulePathTransition(unsigned from, unsigned to) noexcept {
    constexpr unsigned index[4][4] = {{12, 0, 2, 6}, {1, 12, 4, 8}, {5, 3, 12, 11}, {9, 7, 10, 12}};
    return from >= 4 || to >= 4 ? 12 : index[from][to];
}

std::optional<std::uint64_t> modulePathDelay(const ModulePathDelays& d, unsigned from,
                                             unsigned to) noexcept {
    const auto t = modulePathTransition(from, to);
    if (t >= 12) return 0;
    return d[t];
}

std::optional<std::uint64_t> netDelay(const std::array<std::optional<std::uint64_t>, 3>& delays,
                                      unsigned from, unsigned to) noexcept {
    if (from >= 4 || to >= 4 || from == to) return 0;
    if (to == 3) {
        // Into x: the smallest; no value is larger than any other.
        std::optional<std::uint64_t> least;
        for (const auto& d : delays)
            if (d && (!least || *d < *least)) least = d;
        return least;
    }
    return delays[to == 1 ? 0 : to == 0 ? 1 : 2];
}

StrengthError Scheduler::configureNetDelays(std::span<const NetDelaySpec> delays) noexcept {
    const auto& bank = ctx_.strengthDrivers();
    if (begun_ || !netDelays_.empty() || !bank.configured_ || bank.started_)
        return StrengthError::InvalidTarget;
    if (delays.empty() || delays.size() >= UINT32_MAX) return StrengthError::InvalidShape;
    try {
        const auto memory = ctx_.heap().memoryResource();
        std::pmr::vector<std::uint32_t> origins(bank.origins_.size(), UINT32_MAX, memory);
        std::pmr::vector<NetDelaySpec> staged(delays.begin(), delays.end(), memory);
        for (std::uint32_t i = 0; i < staged.size(); ++i) {
            const auto origin = staged[i].origin;
            if (origin >= origins.size() || origins[origin] != UINT32_MAX ||
                (origin < modulePathOrigins_.size() && modulePathOrigins_[origin].count != 0))
                return StrengthError::InvalidTarget;
            const auto held = staged[i].held;
            if (held &&
                (*held >= bank.nodes_.size() || bank.nodes_[*held].spec.kind != NetKind::Trireg))
                return StrengthError::InvalidTarget;
            origins[origin] = i;
        }
        netDelayOrigins_.swap(origins);
        netDelays_.swap(staged);
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        return StrengthError::ResourceLimit;
    }
}

StrengthError Scheduler::configureModulePaths(std::span<const ModulePathSpec> paths,
                                              ModulePathEvaluator evaluator) noexcept {
    const auto& bank = ctx_.strengthDrivers();
    if (begun_ || modulePathsConfigured_ || !bank.configured_ || bank.started_)
        return StrengthError::InvalidTarget;
    if (paths.empty() || paths.size() >= UINT32_MAX) return StrengthError::InvalidShape;
    try {
        const auto memory = ctx_.heap().memoryResource();
        std::pmr::vector<ModulePathState> staged(memory);
        std::pmr::vector<PathSpan> origins(bank.origins_.size(), PathSpan{}, memory);
        std::pmr::vector<PathSpan> sources(store_.size(), PathSpan{}, memory);
        std::pmr::vector<std::uint32_t> order(memory);
        std::pmr::vector<ModulePathCondition> conditions(memory);
        staged.reserve(paths.size());
        conditions.reserve(static_cast<std::size_t>(std::ranges::count_if(
            paths, [](const auto& path) { return path.enable == ModulePathEnable::Condition; })));
        for (const auto& path : paths) {
            const auto& at = path.source;
            if (at.slot.index() >= store_.size() || path.origin >= origins.size() ||
                (path.origin < netDelayOrigins_.size() &&
                 netDelayOrigins_[path.origin] != UINT32_MAX))
                return StrengthError::InvalidTarget;
            const auto& layout = store_.layout(at.slot);
            if (layout.domain != Domain::Four || at.width != 1 || at.elem >= layout.elements ||
                at.lsb >= layout.width)
                return StrengthError::InvalidTarget;
            if (path.edge != ModulePathEdge::Any && path.edge != ModulePathEdge::Pos &&
                path.edge != ModulePathEdge::Neg && path.edge != ModulePathEdge::Both)
                return StrengthError::InvalidValue;
            if (path.enable != ModulePathEnable::Always &&
                path.enable != ModulePathEnable::Condition &&
                path.enable != ModulePathEnable::IfNone)
                return StrengthError::InvalidValue;
            if ((path.sourceIdentity == kNoModulePathCondition) !=
                (path.destinationIdentity == kNoModulePathCondition))
                return StrengthError::InvalidTarget;
            // P6 M2 (30.7, 30.7.2): the error limit is never below the
            // reject limit, and percentages run from 0 to 100.
            if ((path.pulseLimits != ModulePathPulseLimits::Percent &&
                 path.pulseLimits != ModulePathPulseLimits::Ticks) ||
                path.pulseError < path.pulseReject ||
                (path.pulseLimits == ModulePathPulseLimits::Percent && path.pulseError > 100))
                return StrengthError::InvalidValue;
            if (path.enable == ModulePathEnable::Always) {
                if (path.condition != kNoModulePathCondition ||
                    path.group != kNoModulePathCondition)
                    return StrengthError::InvalidTarget;
            } else {
                // A conditional path may be edge-sensitive (30.4.4.3); the
                // fallback is a simple path (30.4.4.4).
                if ((path.enable == ModulePathEnable::IfNone && path.edge != ModulePathEdge::Any) ||
                    path.group == kNoModulePathCondition)
                    return StrengthError::InvalidTarget;
                if (path.sourceIdentity == kNoModulePathCondition)
                    return StrengthError::InvalidTarget;
                if (path.enable == ModulePathEnable::Condition) {
                    if (evaluator.read == nullptr || path.condition >= evaluator.count)
                        return StrengthError::InvalidTarget;
                    conditions.push_back({path.condition});
                } else if (path.condition != kNoModulePathCondition) {
                    return StrengthError::InvalidTarget;
                }
            }
            // The path's origin is one driver of its node; the drivers
            // outside the cell are others, and the other bits of a vector
            // net share its component (P6 M1, O12). The component may have
            // edges (P6 M8 step 1): the network resolves the delayed origin
            // with the others, from its committed value, by the kind that
            // the joined bit has (Table 23-1), such as wand. Only charge is
            // not a path's to drive (a trireg destination is unsupported).
            const auto& node = bank.nodes_[bank.origins_[path.origin].node];
            if (node.spec.kind == NetKind::Trireg) return StrengthError::InvalidTarget;
            staged.push_back({path, 0, path.edge == ModulePathEdge::Any, kNoModulePathCondition,
                              static_cast<std::uint32_t>(staged.size())});
        }
        const auto key = [](const ModulePathState& p) {
            return std::tuple{p.spec.origin,
                              p.spec.source.slot.index(),
                              p.spec.source.elem,
                              p.spec.source.lsb,
                              p.spec.edge,
                              p.spec.enable,
                              p.spec.condition,
                              p.spec.sourceIdentity,
                              p.spec.destinationIdentity};
        };
        // A path declared twice is two paths (O12): rows with equal keys
        // stay, in the order given.
        std::stable_sort(staged.begin(), staged.end(),
                         [&](const auto& a, const auto& b) { return key(a) < key(b); });
        for (std::uint32_t i = 0; i < staged.size(); ++i) {
            auto& span = origins[staged[i].spec.origin];
            if (span.count++ == 0) span.first = i;
            order.push_back(i);
            // The paths of one destination bit share its style and its
            // showcancelled setting (O15).
            const auto& first = staged[span.first].spec;
            if (first.onDetect != staged[i].spec.onDetect ||
                first.showCancelled != staged[i].spec.showCancelled)
                return StrengthError::InvalidValue;
        }
        // An identity names a terminal as written, one or more bits of one
        // declaration (P6 M1): its rows share a slot and an element.
        const auto pairKey = [](const ModulePathSpec& p) {
            return std::tuple{p.sourceIdentity, p.destinationIdentity};
        };
        for (const auto& path : staged) {
            if (path.spec.enable == ModulePathEnable::Always) continue;
            for (const auto& other : staged) {
                const bool samePair = pairKey(path.spec) == pairKey(other.spec);
                const bool samePhysical = path.spec.origin == other.spec.origin &&
                                          path.spec.source.slot == other.spec.source.slot &&
                                          path.spec.source.elem == other.spec.source.elem &&
                                          path.spec.source.lsb == other.spec.source.lsb;
                if (other.spec.sourceIdentity != kNoModulePathCondition &&
                    path.spec.sourceIdentity == other.spec.sourceIdentity &&
                    (path.spec.source.slot != other.spec.source.slot ||
                     path.spec.source.elem != other.spec.source.elem))
                    return StrengthError::InvalidTarget;
                if (other.spec.enable != ModulePathEnable::Always &&
                    (path.spec.group == other.spec.group) != samePair)
                    return StrengthError::InvalidTarget;
                const bool legacySamePair =
                    samePhysical && other.spec.sourceIdentity == kNoModulePathCondition;
                // 30.4.4.4: the paths that correspond to a fallback are
                // conditional, simple or edge-sensitive. An unconditional
                // simple path may not stand beside it; an unconditional
                // edge-sensitive one may, and does not turn it off (O12).
                if ((samePair || legacySamePair) && path.spec.enable == ModulePathEnable::IfNone &&
                    other.spec.enable == ModulePathEnable::Always &&
                    other.spec.edge == ModulePathEdge::Any)
                    return StrengthError::InvalidTarget;
            }
        }
        std::sort(conditions.begin(), conditions.end(),
                  [](const auto& a, const auto& b) { return a.id < b.id; });
        conditions.erase(std::unique(conditions.begin(), conditions.end(),
                                     [](const auto& a, const auto& b) { return a.id == b.id; }),
                         conditions.end());
        for (auto& path : staged)
            if (path.spec.enable == ModulePathEnable::Condition)
                path.conditionIndex = static_cast<std::uint32_t>(
                    std::lower_bound(conditions.begin(), conditions.end(), path.spec.condition,
                                     [](const auto& c, auto id) { return c.id < id; }) -
                    conditions.begin());
        std::sort(order.begin(), order.end(), [&](auto a, auto b) {
            return staged[a].spec.source.slot < staged[b].spec.source.slot;
        });
        for (std::uint32_t i = 0; i < order.size(); ++i) {
            auto& span = sources[staged[order[i]].spec.source.slot.index()];
            if (span.count++ == 0) span.first = i;
        }
        std::pmr::vector<std::uint32_t> place(staged.size(), 0, memory);
        for (std::uint32_t i = 0; i < staged.size(); ++i)
            place[staged[i].order] = i;
        std::pmr::vector<std::uint64_t> headTimes(origins.size(), 0, memory);
        std::pmr::vector<std::pmr::vector<PathTransition>> later(memory);
        later.resize(origins.size());
        modulePaths_.swap(staged);
        modulePathOrigins_.swap(origins);
        modulePathHeadTimes_.swap(headTimes);
        modulePathLater_.swap(later);
        modulePathSources_.swap(sources);
        modulePathSourceOrder_.swap(order);
        modulePathConditions_.swap(conditions);
        modulePathPlace_.swap(place);
        modulePathEvaluator_ = evaluator;
        modulePathsConfigured_ = true;
        // The timing checks and their delay lines come first: a run
        // configures them before it starts the strength network.
        linkModulePathLines();
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        return StrengthError::ResourceLimit;
    }
}

const ModulePathSpec* Scheduler::modulePathAt(std::uint32_t order) const noexcept {
    return order < modulePathPlace_.size() ? &modulePaths_[modulePathPlace_[order]].spec : nullptr;
}

Scheduler::PulseLimits Scheduler::pulseLimitsOf(const ModulePathState& path,
                                                unsigned transition) const noexcept {
    const auto& spec = path.spec;
    if (spec.pulseLimits != ModulePathPulseLimits::Transitions)
        return {spec.pulseLimits, spec.pulseReject, spec.pulseLimits, spec.pulseError};
    // A change of strength alone forms no pulse; no limit applies to it.
    if (transition >= 12) return {ModulePathPulseLimits::Ticks, 0, ModulePathPulseLimits::Ticks, 0};
    const auto& written =
        modulePathTransitionLimits_[static_cast<std::size_t>(&path - modulePaths_.data())];
    const auto kind = [](bool percent) {
        return percent ? ModulePathPulseLimits::Percent : ModulePathPulseLimits::Ticks;
    };
    return {kind(written.rejectPercent[transition]), written.reject[transition],
            kind(written.errorPercent[transition]), written.error[transition]};
}

std::optional<std::pair<std::uint64_t, std::uint64_t>>
Scheduler::modulePathLimitTicks(std::uint32_t order, unsigned transition) const noexcept {
    if (order >= modulePathPlace_.size() || transition >= 12) return std::nullopt;
    const auto& path = modulePaths_[modulePathPlace_[order]];
    const auto limits = pulseLimitsOf(path, transition);
    if (limits.rejectKind != ModulePathPulseLimits::Percent &&
        limits.errorKind != ModulePathPulseLimits::Percent)
        return std::pair{limits.reject, limits.error};
    // A percentage of a delay of 2^64 ticks or more names no whole number.
    const auto& delay = path.spec.delays[transition];
    if (!delay) return std::nullopt;
    return std::pair{pulseLimitTicks(limits.rejectKind, limits.reject, *delay),
                     pulseLimitTicks(limits.errorKind, limits.error, *delay)};
}

std::optional<ModulePathTransitionLimits>
Scheduler::modulePathLimits(std::uint32_t order) const noexcept {
    if (order >= modulePathPlace_.size()) return std::nullopt;
    const auto& path = modulePaths_[modulePathPlace_[order]];
    ModulePathTransitionLimits made{};
    for (unsigned t = 0; t < 12; ++t) {
        const auto limits = pulseLimitsOf(path, t);
        made.reject[t] = limits.reject;
        made.error[t] = limits.error;
        made.rejectPercent[t] = limits.rejectKind == ModulePathPulseLimits::Percent;
        made.errorPercent[t] = limits.errorKind == ModulePathPulseLimits::Percent;
    }
    return made;
}

std::uint64_t Scheduler::modulePathWrites(std::uint32_t order) const noexcept {
    return order < modulePathPlace_.size() && !modulePathTransitionLimits_.empty()
               ? modulePathWrites_[modulePathPlace_[order]]
               : 0;
}

// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays"; 38.32):
// the rows of one declaration take the new delays, and the limits given or,
// with none, the limits each transition had, as ticks. Every check comes
// before the first change. A transition already scheduled keeps its time and
// what was decided about it; the next one takes the new values.
StrengthError Scheduler::writeModulePathDelays(std::span<const std::uint32_t> orders,
                                               const ModulePathDelays& delays,
                                               const ModulePathTransitionLimits* limits) noexcept {
    if (!modulePathsConfigured_) return StrengthError::InvalidTarget;
    if (orders.empty()) return StrengthError::InvalidShape;
    for (const auto& delay : delays)
        if (!delay) return StrengthError::InvalidValue;
    if (limits)
        for (std::size_t t = 0; t < 12; ++t) {
            // Percentages of one delay compare as they are; a percentage
            // with a time, as the ticks it names of the new delay.
            const auto reject =
                limits->rejectPercent[t] != limits->errorPercent[t] && limits->rejectPercent[t]
                    ? pulseLimitTicks(ModulePathPulseLimits::Percent, limits->reject[t],
                                      delays[t].value_or(0))
                    : limits->reject[t];
            const auto error =
                limits->rejectPercent[t] != limits->errorPercent[t] && limits->errorPercent[t]
                    ? pulseLimitTicks(ModulePathPulseLimits::Percent, limits->error[t],
                                      delays[t].value_or(0))
                    : limits->error[t];
            if (error < reject) return StrengthError::InvalidValue;
            if ((limits->rejectPercent[t] && limits->reject[t] > 100) ||
                (limits->errorPercent[t] && limits->error[t] > 100))
                return StrengthError::InvalidValue;
        }
    try {
        std::pmr::vector<ModulePathTransitionLimits> kept(ctx_.heap().memoryResource());
        kept.reserve(orders.size());
        for (const auto order : orders) {
            if (order >= modulePathPlace_.size()) return StrengthError::InvalidShape;
            ModulePathTransitionLimits now{};
            if (limits) {
                now = *limits;
            } else {
                for (unsigned t = 0; t < 12; ++t) {
                    const auto ticks = modulePathLimitTicks(order, t);
                    if (!ticks) return StrengthError::InvalidValue;
                    now.reject[t] = ticks->first;
                    now.error[t] = ticks->second;
                }
            }
            kept.push_back(now);
        }
        if (modulePathTransitionLimits_.size() != modulePaths_.size()) {
            modulePathWrites_.resize(modulePaths_.size());
            modulePathTransitionLimits_.resize(modulePaths_.size());
        }
        for (std::size_t i = 0; i < orders.size(); ++i) {
            const auto place = modulePathPlace_[orders[i]];
            auto& spec = modulePaths_[place].spec;
            spec.delays = delays;
            spec.pulseLimits = ModulePathPulseLimits::Transitions;
            modulePathTransitionLimits_[place] = kept[i];
            ++modulePathWrites_[place];
        }
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        return StrengthError::ResourceLimit;
    }
}

void Scheduler::detachModulePathEvaluator(void* owner) noexcept {
    if (modulePathEvaluator_.user == owner) modulePathEvaluator_ = {};
}

void Scheduler::captureModulePathSources(SlotId slot, std::uint32_t elem, std::uint32_t lsb,
                                         std::uint32_t width, const std::uint64_t* old,
                                         const std::uint64_t* now) noexcept {
    if (slot.index() >= modulePathSources_.size()) return;
    const auto span = modulePathSources_[slot.index()];
    for (std::uint32_t i = 0; i < span.count; ++i) {
        auto& path = modulePaths_[modulePathSourceOrder_[span.first + i]];
        const auto& at = path.spec.source;
        if (at.elem != elem || at.lsb < lsb || (width != 0 && at.lsb - lsb >= width)) continue;
        const auto word = 2 * (at.lsb / 64);
        const auto bit = at.lsb % 64;
        const auto from = logicOf((old[word] >> bit) & 1U, (old[word + 1] >> bit) & 1U);
        const auto to = logicOf((now[word] >> bit) & 1U, (now[word + 1] >> bit) & 1U);
        if (from == to) continue;
        path.time = time_;
        switch (path.spec.edge) {
            case ModulePathEdge::Any: path.eligible = true; break;
            case ModulePathEdge::Pos: path.eligible = isPosedge(from, to); break;
            case ModulePathEdge::Neg: path.eligible = isNegedge(from, to); break;
            case ModulePathEdge::Both:
                path.eligible = isPosedge(from, to) || isNegedge(from, to);
                break;
        }
    }
}

namespace {
/// The x that hides two values: their strength ranges joined (O15).
constexpr StrengthRange spanOf(StrengthRange a, StrengthRange b) noexcept {
    return {std::min(a.lo, b.lo), std::max(a.hi, b.hi)};
}
}  // namespace

// P6 M2 (30.7, UNSPECIFIED_BEHAVIOR.md O15, docs/notes/
// p6-pulse-control-proposal.md section 4): the one place where a module
// path output's pulses are rejected, filtered to x, passed, cancelled or
// shown, for both tiers. The procedure runs on a copy of the scheduled
// transitions, so that nothing changes until every step that can fail has
// passed. Under the default limits (100% of the delay), at most one
// transition is pending, and the procedure does what the scalar contract's
// section 4 says.
StrengthError Scheduler::driveModulePath(std::uint32_t origin, StrengthRange value) noexcept {
    auto& state = ctx_.strengthDrivers().origins_[origin].state;
    auto& later = modulePathLater_[origin];
    const auto lastScheduled = !state.hasPending ? state.committed
                               : later.empty()   ? state.pending
                                                 : later.back().value;
    if (value == lastScheduled) return StrengthError::None;
    if (state.generation == UINT64_MAX) {
        resourceLimit();
        return StrengthError::ResourceLimit;
    }
    const auto span = modulePathOrigins_[origin];
    // Snapshot each evaluator once for this selection, never on a source
    // event, and only when a path is selected.
    bool snapshot = false;
    const auto evaluate = [&] {
        if (snapshot) return true;
        snapshot = true;
        for (std::uint32_t i = 0; i < span.count; ++i) {
            const auto index = modulePaths_[span.first + i].conditionIndex;
            if (index != kNoModulePathCondition) modulePathConditions_[index].evaluated = false;
        }
        for (std::uint32_t i = 0; i < span.count; ++i) {
            const auto index = modulePaths_[span.first + i].conditionIndex;
            if (index == kNoModulePathCondition) continue;
            auto& condition = modulePathConditions_[index];
            if (condition.evaluated) continue;
            W4 read{};
            if (modulePathEvaluator_.read == nullptr ||
                !modulePathEvaluator_.read(modulePathEvaluator_.user, condition.id, read)) {
                if (!ending_) {
                    try {
                        fail("module-path condition evaluation failed");
                    } catch (const std::bad_alloc&) {
                        outOfMemory();
                    } catch (const std::length_error&) {
                        outOfMemory();
                    }
                }
                return false;
            }
            condition.enabled = modulePathEnabled(read);
            condition.evaluated = true;
        }
        return true;
    };
    // Full inertial filtering: every path's reject limit is its delay and
    // negative pulses are hidden, so a pulse is always removed (contract
    // section 4) and no path need be selected to decide it.
    bool inertial = !modulePaths_[span.first].spec.showCancelled;
    for (std::uint32_t i = 0; i < span.count && inertial; ++i) {
        const auto& limits = modulePaths_[span.first + i].spec;
        inertial =
            limits.pulseLimits == ModulePathPulseLimits::Percent && limits.pulseReject == 100;
    }
    const auto enabled = [&](const ModulePathState& path) {
        if (!path.eligible) return false;
        if (path.spec.enable == ModulePathEnable::Condition)
            return modulePathConditions_[path.conditionIndex].enabled;
        if (path.spec.enable == ModulePathEnable::IfNone)
            for (std::uint32_t j = 0; j < span.count; ++j) {
                const auto& member = modulePaths_[span.first + j];
                if (member.spec.group == path.spec.group &&
                    member.spec.enable == ModulePathEnable::Condition &&
                    modulePathConditions_[member.conditionIndex].enabled)
                    return false;
            }
        return true;
    };
    // The transition from `before` to `value`: the path of the latest source
    // event, then of the smallest delay, the first as given on a tie (30.5,
    // O15), and its deadline. False when the deadline passes the largest time.
    struct Choice {
        const ModulePathState* path = nullptr;
        std::uint64_t delay = 0, deadline = 0;
        unsigned transition = 12;
    };
    const auto choose = [&](StrengthRange before, Choice& out) {
        if (!evaluate()) return false;
        const auto from4 = strengthValue(before), to4 = strengthValue(value);
        const auto from = logicOf(from4.a, from4.b), to = logicOf(to4.a, to4.b);
        const ModulePathState* chosen = nullptr;
        std::optional<std::uint64_t> delay = 0;
        for (std::uint32_t i = 0; i < span.count; ++i) {
            const auto& path = modulePaths_[span.first + i];
            if (!enabled(path)) continue;
            // A source bit whose delayed timing check signal is later than
            // the path delay moves the output to that time (31.9.1, O14).
            auto selected = modulePathDelay(path.spec.delays, from, to);
            if (selected) selected = std::max(*selected, modulePathLineDelay(path));
            if (chosen == nullptr || path.time > chosen->time ||
                (path.time == chosen->time &&
                 ((selected && (!delay || *selected < *delay)) ||
                  (selected == delay && path.order < chosen->order)))) {
                chosen = &path;
                delay = selected;
            }
        }
        out = {chosen, 0, time_, modulePathTransition(from, to)};
        if (chosen == nullptr) return true;
        if (!delay || *delay > UINT64_MAX - chosen->time) {
            overflow_ = true;
            out.path = nullptr;
            return false;
        }
        out.delay = *delay;
        out.deadline = std::max(time_, chosen->time + *delay);
        return true;
    };
    const auto& style = modulePaths_[span.first].spec;
    try {
        auto& list = modulePathScratch_;
        auto& outcomes = modulePathOutcomes_;
        list.clear();
        outcomes.clear();
        if (state.hasPending) {
            list.push_back({modulePathHeadTimes_[origin], state.pending});
            list.insert(list.end(), later.begin(), later.end());
        }
        // Every value the scheduled transitions from `at` on hide, with the
        // value before them.
        const auto hidden = [&](std::size_t at) {
            auto x = at == 0 ? state.committed : list[at - 1].value;
            for (auto i = at; i < list.size(); ++i)
                x = spanOf(x, list[i].value);
            return x;
        };
        for (;;) {
            const auto last = list.empty() ? state.committed : list.back().value;
            if (value == last) break;
            Choice choice;
            if (list.empty()) {
                if (!choose(last, choice)) return StrengthError::InvalidValue;
                list.push_back({choice.deadline, value});
                break;
            }
            const auto lastLogic = strengthValue(last), valueLogic = strengthValue(value);
            // A change of strength alone is not an edge of a pulse.
            if (logicOf(lastLogic.a, lastLogic.b) == logicOf(valueLogic.a, valueLogic.b)) {
                list.pop_back();
                outcomes.push_back(PulseKind::ModulePathRejected);
                continue;
            }
            const auto lastTime = list.back().time;
            if (inertial) {
                // Removed whatever its width; a path is selected only for the
                // note that names the outcome.
                auto kind = PulseKind::ModulePathRejected;
                if (pulseHook_.fn != nullptr) {
                    if (!choose(last, choice)) return StrengthError::InvalidValue;
                    if (choice.deadline <= lastTime) kind = PulseKind::ModulePathCancelled;
                }
                list.pop_back();
                outcomes.push_back(kind);
                continue;
            }
            if (!choose(last, choice)) return StrengthError::InvalidValue;
            if (choice.deadline <= lastTime) {
                // A negative pulse (30.7.4.2).
                const auto end = lastTime;
                const auto begin = style.onDetect ? time_ : choice.deadline;
                if (!style.showCancelled || begin == end) {
                    list.pop_back();
                    outcomes.push_back(PulseKind::ModulePathCancelled);
                    continue;
                }
                auto keep = list.size();
                while (keep > 0 && list[keep - 1].time >= choice.deadline)
                    --keep;
                if (style.onDetect) keep = 0;
                const auto x = hidden(keep);
                list.resize(keep);
                list.push_back({begin, x});
                list.push_back({end, value});
                outcomes.push_back(PulseKind::ModulePathShown);
                break;
            }
            // A pulse of positive width: the path is eligible, as an
            // undelayed change cannot come after a pending transition.
            const auto width = choice.deadline - lastTime;
            const auto limits = pulseLimitsOf(*choice.path, choice.transition);
            if (pulseBelow(limits.rejectKind, width, limits.reject, choice.delay)) {
                list.pop_back();
                outcomes.push_back(PulseKind::ModulePathRejected);
                continue;
            }
            if (pulseBelow(limits.errorKind, width, limits.error, choice.delay)) {
                // Filtered to x (30.7.4.1).
                if (style.onDetect) {
                    const auto x = hidden(0);
                    list.clear();
                    list.push_back({time_, x});
                } else {
                    list.back().value = hidden(list.size() - 1);
                }
                list.push_back({choice.deadline, value});
                outcomes.push_back(PulseKind::ModulePathFiltered);
                break;
            }
            list.push_back({choice.deadline, value});
            break;
        }
        if (list.empty()) {
            if (state.hasPending) ++state.generation;
            state.hasPending = false;
            later.clear();
        } else {
            later.reserve(list.size() - 1);
            const auto& head = list.front();
            const bool same = state.hasPending && modulePathHeadTimes_[origin] == head.time &&
                              state.pending == head.value;
            auto generation = state.generation;
            if (!same) {
                begin();
                ++generation;
                schedule(Region::Active, {Kind::StrengthDrive, Region::Active, origin, generation},
                         head.time - time_);
            }
            state.pending = head.value;
            state.generation = generation;
            state.hasPending = true;
            modulePathHeadTimes_[origin] = head.time;
            later.assign(list.begin() + 1, list.end());
        }
        for (const auto kind : outcomes)
            pulseRemoved(kind, origin);
        return StrengthError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    } catch (const std::length_error&) {
        outOfMemory();
        return StrengthError::ResourceLimit;
    }
}

void Scheduler::nextModulePathTransition(std::uint32_t origin) noexcept {
    if (origin >= modulePathLater_.size()) return;
    auto& later = modulePathLater_[origin];
    auto& state = ctx_.strengthDrivers().origins_[origin].state;
    if (later.empty() || state.hasPending) return;
    if (state.generation == UINT64_MAX) {
        resourceLimit();
        return;
    }
    const auto next = later.front();
    try {
        schedule(Region::Active,
                 {Kind::StrengthDrive, Region::Active, origin, state.generation + 1},
                 next.time - time_);
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return;
    } catch (const std::length_error&) {
        outOfMemory();
        return;
    }
    later.erase(later.begin());
    state.pending = next.value;
    ++state.generation;
    state.hasPending = true;
    modulePathHeadTimes_[origin] = next.time;
}
}  // namespace kirimasim::kernel
