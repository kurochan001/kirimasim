// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace kirimasim::kernel {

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
            if (left >= i || right >= i || left == right || items[left].cross || items[right].cross)
                return {};
            const auto product = std::uint64_t{items[left].bins} * items[right].bins;
            if (product > UINT32_MAX) return {};
            item.bins = static_cast<std::uint32_t>(product);
        }
        if (item.bins > UINT32_MAX - descriptor.offsets.back()) return {};
        descriptor.offsets.push_back(descriptor.offsets.back() + item.bins);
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
    instances_.push_back({type, std::vector<std::uint64_t>(definition.offsets.back()), true,
                          definition.constructed});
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
    instances_[h - 1].enabled = enabled;
    return true;
}

std::optional<bool> Coverage::enabled(Handle h) const {
    if (h == 0 || h > instances_.size()) return {};
    return instances_[h - 1].enabled;
}

bool Coverage::sample(Handle h, std::span<const CoverageSample> inputs) {
    if (h == 0 || h > instances_.size()) return false;
    auto& inst = instances_[h - 1];
    const auto& type = types_[inst.type];
    if (inputs.size() != type.items.size()) return false;
    if (!inst.enabled) return true;
    // Validate the entire sample before any counter is updated. Each hit
    // maps to a distinct counter, including combinations of overlapping bins.
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& item = type.items[i];
        const auto hits = inputs[i].hits;
        if (item.cross && !hits.empty()) return false;
        for (std::size_t j = 0; j < hits.size(); ++j)
            if (hits[j] >= item.bins || (j != 0 && hits[j - 1] >= hits[j])) return false;
    }
    const auto visit = [&](auto func) {
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (!inputs[i].enabled) continue;
            const auto& item = type.items[i];
            const auto offset = type.offsets[i];
            if (!item.cross) {
                for (const auto bin : inputs[i].hits)
                    if (!func(inst.counts[offset + bin])) return false;
            } else {
                const auto [left, right] = *item.cross;
                if (!inputs[left].enabled || !inputs[right].enabled) continue;
                for (const auto a : inputs[left].hits)
                    for (const auto b : inputs[right].hits)
                        if (!func(inst.counts[offset + a * type.items[right].bins + b]))
                            return false;
            }
        }
        return true;
    };
    if (!visit([](std::uint64_t count) { return count != UINT64_MAX; })) return false;
    return visit([](std::uint64_t& count) {
        ++count;
        return true;
    });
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
