// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

#include "kirimasim/kernel/w4ops.h"

namespace kirimasim::kernel {

bool coverageMatches(std::span<const CoverageRange> ranges, W4 value, unsigned width,
                     bool isSigned) {
    return std::ranges::any_of(ranges, [&](const CoverageRange& range) {
        switch (range.kind) {
            case CoverageRange::Kind::Exact:
                return value.a == range.low.a && value.b == range.low.b;
            case CoverageRange::Kind::Wildcard: return !value.b && weq4(value, range.low).a != 0;
            case CoverageRange::Kind::Range:
                return !value.b && le4(range.low, value, width, isSigned).a != 0 &&
                       le4(value, range.high, width, isSigned).a != 0;
        }
        return false;
    });
}

bool CoverageItem::ordered() const {
    const auto any = [](const std::vector<CoverageRange>& set) {
        return std::ranges::any_of(
            set, [](const CoverageRange& r) { return r.kind == CoverageRange::Kind::Range; });
    };
    return std::ranges::any_of(sets, any) ||
           std::ranges::any_of(defaults, [&](const CoverageDefault& d) {
               return std::ranges::any_of(d.sets, any);
           });
}

std::uint32_t CoverageItem::countedTransitions() const {
    return static_cast<std::uint32_t>(std::ranges::count(
        transitions, CoverageTransition::Role::Counted, &CoverageTransition::role));
}

std::uint32_t CoverageItem::defaultCounters() const {
    std::uint64_t n = 0;
    for (const auto& d : defaults)
        n += d.kind == CoverageDefault::Kind::Array     ? d.sets.size()
             : d.kind == CoverageDefault::Kind::Illegal ? 0
                                                        : 1;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(n, UINT32_MAX));
}

std::optional<Coverage::Type> Coverage::define(std::vector<CoverageItem> items, Site site,
                                               std::string name,
                                               std::optional<Declaration> declaration) {
    if (items.empty() || types_.size() >= UINT32_MAX) return {};
    Definition descriptor;
    descriptor.offsets.push_back(0);
    for (std::size_t i = 0; i < items.size(); ++i) {
        auto& item = items[i];
        if (item.threshold == 0) return {};
        if (item.cross) {
            const auto [left, right] = *item.cross;
            if (left >= i || right >= i || left == right || items[left].cross ||
                items[right].cross || item.matchesValues() || !item.sets.empty())
                return {};
            const auto product = std::uint64_t{items[left].bins} * items[right].bins;
            if (product > UINT32_MAX) return {};
            item.bins = static_cast<std::uint32_t>(product);
        }
        if (item.countedTransitions() > item.bins) return {};
        // Every step names a set, and every guard index is below the count.
        for (const auto& transition : item.transitions) {
            if (transition.alternatives.empty() ||
                (transition.guard != UINT32_MAX && transition.guard >= item.guards))
                return {};
            for (const auto& alternative : transition.alternatives) {
                if (alternative.empty()) return {};
                for (const auto& step : alternative)
                    if (step.set >= item.sets.size() || step.min == 0 || step.min > step.max)
                        return {};
            }
        }
        for (const auto& d : item.defaults)
            if (d.guard != UINT32_MAX && d.guard >= item.guards) return {};
        if (item.width > 64 || (item.width == 0 && (!item.sets.empty() || item.ordered())))
            return {};
        const auto counters = std::uint64_t{item.bins} + item.defaultCounters();
        if (counters > UINT32_MAX - descriptor.offsets.back()) return {};
        descriptor.offsets.push_back(descriptor.offsets.back() +
                                     static_cast<std::uint32_t>(counters));
    }
    // Each construction site has its own record. Constant layouts let us
    // identify a bin of a merged declaration by the same item and bin ordinal.
    if (declaration) {
        for (const auto& other : types_) {
            if (!other.declaration || other.declaration->ordinal != declaration->ordinal) continue;
            if (declaration->merge != other.declaration->merge) return {};
            if (declaration->merge &&
                (other.items != items || other.declaration->individual != declaration->individual))
                return {};
        }
    }
    descriptor.items = std::move(items);
    descriptor.site = site;
    descriptor.declaration = declaration;
    descriptor.name = std::move(name);
    const auto id = static_cast<Type>(types_.size());
    types_.push_back(std::move(descriptor));
    return id;
}

std::optional<Coverage::Handle> Coverage::construct(Type type) {
    if (type >= types_.size()) return {};
    auto& definition = types_[type];
    instances_.push_back({type,
                          std::vector<std::uint64_t>(definition.offsets.back()),
                          true,
                          definition.constructed,
                          {}});
    instances_.back().points.resize(definition.items.size());
    ++definition.constructed;
    return static_cast<Handle>(instances_.size());
}

std::optional<Coverage::View> Coverage::describe(Handle h) const {
    if (h == 0 || h > instances_.size()) return {};
    const auto& instance = instances_[h - 1];
    const auto& type = types_[instance.type];
    const auto& [kind, body, block, instruction] = type.site;
    return View{{kind, body, block, instruction, instance.ordinal},
                type.name,
                type.items,
                instance.counts,
                type.declaration ? type.declaration->weight : 1};
}

bool Coverage::enable(Handle h, bool enabled) {
    if (h == 0 || h > instances_.size()) return false;
    auto& instance = instances_[h - 1];
    // A transition does not cross stop() (19.5.2, 19.8).
    if (instance.enabled && !enabled)
        for (auto& point : instance.points)
            point = PointState{};
    instance.enabled = enabled;
    return true;
}

std::optional<bool> Coverage::enabled(Handle h) const {
    if (h == 0 || h > instances_.size()) return {};
    return instances_[h - 1].enabled;
}

Coverage::Advance Coverage::advance(const CoverageTransition& transition,
                                    std::vector<Position>& live, std::span<const std::uint8_t> sets,
                                    std::uint64_t index) {
    Advance result;
    auto& next = positionScratch_;
    next.clear();
    const auto& alternatives = transition.alternatives;
    // An attempt that has not met its first occurrence is the same as one
    // that starts at the next sample, which is always made.
    const auto keep = [&](std::uint32_t alternative, std::uint32_t step, std::uint32_t count,
                          std::uint64_t start, bool old) {
        if (step == 0 && count == 0) return;
        next.push_back({alternative, step, count, start, old});
    };
    const auto done = [&](std::uint32_t alternative, std::uint32_t step, std::uint64_t start,
                          bool old) {
        if (step + 1 == alternatives[alternative].size()) {
            result.start = result.completed ? std::max(result.start, start) : start;
            result.completed = true;
        } else {
            keep(alternative, step + 1, 0, start, old);
        }
    };
    const auto read = [&](Position p, bool old) {
        p.old = old;
        const auto& step = alternatives[p.alternative][p.step];
        const bool hit = sets[step.set] != 0;
        auto count = p.count;
        switch (step.kind) {
            case CoverageStep::Kind::Consecutive:
                if (!hit) return;
                if (++count < step.max) keep(p.alternative, p.step, count, p.start, p.old);
                if (count >= step.min) done(p.alternative, p.step, p.start, p.old);
                return;
            case CoverageStep::Kind::Goto:
                // The step ends at an occurrence; the next one follows at once.
                if (!hit) {
                    keep(p.alternative, p.step, count, p.start, p.old);
                    return;
                }
                if (++count < step.max) keep(p.alternative, p.step, count, p.start, p.old);
                if (count >= step.min) done(p.alternative, p.step, p.start, p.old);
                return;
            case CoverageStep::Kind::Nonconsecutive:
                // Samples without an occurrence may also follow the last one.
                if (hit && ++count > step.max) return;
                keep(p.alternative, p.step, count, p.start, p.old);
                if (count >= step.min) done(p.alternative, p.step, p.start, p.old);
                return;
        }
    };
    for (const auto& p : live)
        read(p, true);
    for (std::uint32_t a = 0; a < alternatives.size(); ++a)
        read({a, 0, 0, index, false}, false);
    std::ranges::sort(next, {},
                      [](const Position& p) { return std::tuple{p.alternative, p.step, p.count}; });
    live.clear();
    for (const auto& p : next) {
        if (!live.empty() && live.back().alternative == p.alternative &&
            live.back().step == p.step && live.back().count == p.count) {
            live.back().start = std::max(live.back().start, p.start);
            live.back().old = live.back().old || p.old;
        } else {
            live.push_back(p);
        }
        result.pending = result.pending || p.old;
    }
    return result;
}

CoverageOutcome Coverage::sample(Handle h, std::span<const CoverageSample> inputs) {
    const CoverageOutcome invalid{false, nullptr};
    if (h == 0 || h > instances_.size()) return invalid;
    auto& inst = instances_[h - 1];
    const auto& type = types_[inst.type];
    if (inputs.size() != type.items.size()) return invalid;
    if (!inst.enabled) return {};
    // Validate the entire sample before any counter is updated. Each hit
    // maps to a distinct counter, including combinations of overlapping bins.
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& item = type.items[i];
        const auto hits = inputs[i].hits;
        const auto values = item.bins - item.countedTransitions();
        if (item.cross && !hits.empty()) return invalid;
        for (std::size_t j = 0; j < hits.size(); ++j)
            if (hits[j] >= values || (j != 0 && hits[j - 1] >= hits[j])) return invalid;
        // The sampled value has the type of the bins' bounds, if they have any.
        const auto& input = inputs[i];
        if (item.matchesValues() && input.enabled &&
            (input.guards.size() != item.guards || input.width == 0 || input.width > 64 ||
             (item.width &&
              (input.width != item.width || (item.ordered() && input.isSigned != item.isSigned)))))
            return invalid;
    }
    hitScratch_.resize(inputs.size());
    defaultScratch_.resize(inputs.size());
    const std::string* illegal = nullptr;
    std::size_t illegalItem = 0;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& item = type.items[i];
        const auto& input = inputs[i];
        auto& hits = hitScratch_[i];
        auto& defaults = defaultScratch_[i];
        hits.assign(input.hits.begin(), input.hits.end());
        defaults.clear();
        if (!input.enabled || !item.matchesValues()) continue;
        const auto guard = [&](std::uint32_t g) { return g == UINT32_MAX || input.guards[g] != 0; };
        const auto matches = [&](const std::vector<CoverageRange>& ranges) {
            return coverageMatches(ranges, input.value, input.width, input.isSigned);
        };
        setScratch_.resize(item.sets.size());
        for (std::size_t s = 0; s < item.sets.size(); ++s)
            setScratch_[s] = matches(item.sets[s]);
        auto& point = inst.points[i];
        point.live.resize(item.transitions.size());
        const auto index = ++point.index;
        advanceScratch_.resize(item.transitions.size());
        bool anyMatch = false, pending = false;
        for (std::size_t t = 0; t < item.transitions.size(); ++t) {
            const auto& transition = item.transitions[t];
            const auto step = advance(transition, point.live[t], setScratch_, index);
            advanceScratch_[t] = step;
            anyMatch = anyMatch || step.completed;
            pending = pending || step.pending;
            if (!step.completed || transition.role == CoverageTransition::Role::Counted) continue;
            point.excluded = std::max(point.excluded, step.start + 1);
            if (transition.role == CoverageTransition::Role::Illegal && guard(transition.guard)) {
                illegal = &transition.name;
                illegalItem = i;
            }
        }
        // A counted sequence that contains an excluded one is removed.
        std::uint32_t ordinal = item.bins - item.countedTransitions();
        for (std::size_t t = 0; t < item.transitions.size(); ++t) {
            const auto& transition = item.transitions[t];
            if (transition.role != CoverageTransition::Role::Counted) continue;
            const auto& step = advanceScratch_[t];
            if (step.completed && guard(transition.guard) && point.excluded <= step.start)
                hits.push_back(ordinal);
            ++ordinal;
        }
        const bool known = input.value.b == 0;
        std::uint32_t counter = item.bins;
        for (const auto& d : item.defaults) {
            switch (d.kind) {
                case CoverageDefault::Kind::Bin:
                    if (known && guard(d.guard) && !matches(d.sets[0])) defaults.push_back(counter);
                    ++counter;
                    break;
                case CoverageDefault::Kind::Array:
                    for (const auto& set : d.sets) {
                        if (known && guard(d.guard) && matches(set)) defaults.push_back(counter);
                        ++counter;
                    }
                    break;
                case CoverageDefault::Kind::Illegal:
                    if (known && guard(d.guard) && !matches(d.sets[0])) {
                        illegal = &d.name;
                        illegalItem = i;
                    }
                    break;
                case CoverageDefault::Kind::Sequence:
                    // A transition that no other transition bin takes and that
                    // ends no attempt still pending (19.5.2).
                    if (point.previous && !anyMatch && !pending && guard(d.guard))
                        defaults.push_back(counter);
                    ++counter;
                    break;
            }
        }
        point.previous = true;
    }
    if (illegal) return {true, illegal, illegalItem};
    const auto visit = [&](auto func) {
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (!inputs[i].enabled) continue;
            const auto& item = type.items[i];
            const auto offset = type.offsets[i];
            if (!item.cross) {
                for (const auto bin : hitScratch_[i])
                    if (!func(inst.counts[offset + bin])) return false;
                for (const auto bin : defaultScratch_[i])
                    if (!func(inst.counts[offset + bin])) return false;
            } else {
                const auto [left, right] = *item.cross;
                if (!inputs[left].enabled || !inputs[right].enabled) continue;
                for (const auto a : hitScratch_[left])
                    for (const auto b : hitScratch_[right])
                        if (!func(inst.counts[offset + a * type.items[right].bins + b]))
                            return false;
            }
        }
        return true;
    };
    if (!visit([](std::uint64_t count) { return count != UINT64_MAX; })) return invalid;
    visit([](std::uint64_t& count) {
        ++count;
        return true;
    });
    return {};
}

std::span<const std::uint64_t> Coverage::hits(Handle h) const {
    if (h == 0 || h > instances_.size()) return {};
    return instances_[h - 1].counts;
}

bool Coverage::mergeHits(Handle h, std::span<const std::uint64_t> counts) {
    if (h == 0 || h > instances_.size()) return false;
    auto& totals = instances_[h - 1].counts;
    if (totals.size() != counts.size()) return false;
    for (std::size_t i = 0; i < totals.size(); ++i)
        if (counts[i] > std::numeric_limits<std::uint64_t>::max() - totals[i]) return false;
    for (std::size_t i = 0; i < totals.size(); ++i)
        totals[i] += counts[i];
    return true;
}

std::optional<CoverageScore> Coverage::itemScore(Handle h, std::uint32_t i) const {
    if (h == 0 || h > instances_.size()) return {};
    const auto& inst = instances_[h - 1];
    const auto& type = types_[inst.type];
    if (i >= type.items.size()) return {};
    const auto& item = type.items[i];
    const auto counts = hits(h).subspan(type.offsets[i], item.bins);
    const auto covered = static_cast<std::uint32_t>(
        std::count_if(counts.begin(), counts.end(), [&](auto n) { return n >= item.threshold; }));
    const double percentage = item.bins ? 100.0 * covered / item.bins : (item.weight ? 0.0 : 100.0);
    return CoverageScore{covered, item.bins, percentage};
}

std::optional<CoverageScore> Coverage::instanceScore(Handle h, std::uint32_t item) const {
    if (item != UINT32_MAX) return itemScore(h, item);
    if (h == 0 || h > instances_.size()) return {};
    const auto& type = types_[instances_[h - 1].type];
    CoverageScore result;
    std::uint64_t weights = 0;
    for (std::size_t i = 0; i < type.items.size(); ++i) {
        const auto weight = type.items[i].weight;
        const auto score = itemScore(h, static_cast<std::uint32_t>(i));
        if (!score) return {};
        if (!score->total) continue;
        result.covered += score->covered;
        result.total += score->total;
        result.percentage += weight * score->percentage;
        weights += weight;
    }
    if (!weights)
        return CoverageScore{0, 0, type.declaration && !type.declaration->weight ? 100.0 : 0.0};
    result.percentage /= static_cast<double>(weights);
    return result;
}

std::optional<double> Coverage::groupScore(Handle h) const {
    const auto score = instanceScore(h);
    if (!score) return {};
    return score->percentage;
}

std::optional<CoverageScore> Coverage::instanceQuery(Handle h, std::uint32_t item) const {
    if (h == 0 || h > instances_.size()) return {};
    const auto& type = types_[instances_[h - 1].type];
    if (type.declaration && type.declaration->merge && !type.declaration->individual)
        return mergedScore(type, item);
    return instanceScore(h, item);
}

std::optional<CoverageScore> Coverage::mergedScore(const Definition& type,
                                                   std::uint32_t item) const {
    const bool group = item == UINT32_MAX;
    if (!type.declaration || (!group && item >= type.items.size())) return {};
    const auto declaration = type.declaration->ordinal;
    const std::size_t first = group ? 0 : item;
    const std::size_t last = group ? type.items.size() : first + 1;
    CoverageScore result;
    double weights = 0;
    for (std::size_t i = first; i < last; ++i) {
        const auto& point = type.items[i];
        if (!point.bins) {
            if (!group && !point.typeWeight) result.percentage = 100.0;
            continue;
        }
        const auto begin = type.offsets[i];
        // A query needs to know only whether a bin reached its threshold.
        // Saturation also keeps the result exact for 64-bit instance counters.
        std::vector<std::uint32_t> totals(point.bins);
        for (const auto& instance : instances_) {
            const auto& other = types_[instance.type].declaration;
            if (!other || other->ordinal != declaration) continue;
            for (std::size_t b = 0; b < totals.size(); ++b) {
                const auto needed = point.threshold - totals[b];
                totals[b] += static_cast<std::uint32_t>(
                    std::min<std::uint64_t>(instance.counts[begin + b], needed));
            }
        }
        const auto covered = std::ranges::count(totals, point.threshold);
        result.covered += covered;
        result.total += point.bins;
        const double percentage = 100.0 * covered / point.bins;
        if (!group)
            return CoverageScore{static_cast<std::uint64_t>(covered), point.bins, percentage};
        result.percentage += point.typeWeight * percentage;
        weights += point.typeWeight;
    }
    if (group && !weights) return CoverageScore{};
    if (weights) result.percentage /= weights;
    return result;
}

std::optional<CoverageScore> Coverage::typeScore(std::uint32_t declaration,
                                                 std::uint32_t item) const {
    CoverageScore result;
    double weights = 0;
    for (std::size_t i = 0; i < instances_.size(); ++i) {
        const auto& type = types_[instances_[i].type];
        if (!type.declaration || type.declaration->ordinal != declaration) continue;
        if (type.declaration->merge) return mergedScore(type, item);
        const auto score = instanceScore(i + 1, item);
        if (!score) return {};
        if (!score->total) continue;
        const auto weight = item == UINT32_MAX ? type.declaration->weight : type.items[item].weight;
        weights += weight;
        result.covered += score->covered;
        result.total += score->total;
        result.percentage += weight * score->percentage;
    }
    if (!weights) return CoverageScore{};
    result.percentage /= weights;
    return result;
}

}  // namespace kirimasim::kernel
