// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// $load_coverage_db (IEEE 1800-2023 19.9; ASSERTION_COVERAGE_SPEC, "Results of
// P5.5"): the instances of a coverage file join those of the run.

#include "kirimasim/kernel/coverage.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace kirimasim::kernel {

bool Coverage::fits(Type t, const LoadedCoverage& loaded) const {
    if (t >= types_.size()) return false;
    const auto& type = types_[t];
    if (loaded.type != type.name || !std::ranges::equal(type.site, std::span(loaded.id).first<4>()))
        return false;
    auto row = loaded.items.begin();
    for (std::uint32_t i = 0; i < type.items.size(); ++i) {
        const auto& item = type.items[i];
        if (!item.counted) continue;
        if (row == loaded.items.end() || row->ordinal != i ||
            row->cross != item.cross.has_value() || row->label != item.label ||
            row->source != item.source || row->bins != item.bins ||
            row->hits.size() != type.offsets[i + 1] - type.offsets[i])
            return false;
        // A design without the names of its bins compares their numbers.
        for (std::uint32_t k = 0; k < row->hits.size(); ++k)
            if (const auto name = binName(type, i, k);
                !name.empty() && !row->names[k].empty() && name != row->names[k])
                return false;
        ++row;
    }
    return row == loaded.items.end();
}

std::optional<Coverage::Type> Coverage::defineLoaded(std::vector<CoverageItem> items,
                                                     const LoadedCoverage& loaded,
                                                     std::optional<Declaration> declaration) {
    if (types_.size() >= UINT32_MAX) return {};
    // The instances of a declaration that merges them do so by the names of
    // their bins (19.11.3).
    if (declaration && declaration->merge)
        for (const auto& row : loaded.items)
            if (std::ranges::any_of(row.names, &std::string::empty)) return {};
    Definition definition;
    definition.offsets.push_back(0);
    definition.crosses.resize(items.size());
    definition.loadedNames.resize(items.size());
    auto row = loaded.items.begin();
    for (std::uint32_t i = 0; i < items.size(); ++i) {
        auto& item = items[i];
        std::size_t counters = 0;
        if (item.counted) {
            if (row == loaded.items.end() || row->ordinal != i || row->hits.size() < row->bins)
                return {};
            counters = row->hits.size();
            item.bins = row->bins;
            item.defaults.resize(counters - row->bins);
            definition.loadedNames[i] = row->names;
            // One entry stands for the names, which are those of the file.
            if (std::ranges::none_of(row->names, &std::string::empty)) item.names.resize(1);
            ++row;
        }
        if (counters > UINT32_MAX - definition.offsets.back()) return {};
        definition.offsets.push_back(definition.offsets.back() +
                                     static_cast<std::uint32_t>(counters));
    }
    if (row != loaded.items.end()) return {};
    definition.items = std::move(items);
    definition.bins = static_cast<Type>(types_.size());
    std::ranges::copy(std::span(loaded.id).first<4>(), definition.site.begin());
    definition.declaration = declaration;
    definition.name = loaded.type;
    types_.push_back(std::move(definition));
    return static_cast<Type>(types_.size() - 1);
}

std::optional<Coverage::Handle> Coverage::expect(Type type, const LoadedCoverage& loaded) {
    if (!fits(type, loaded)) return {};
    const auto& definition = types_[type];
    auto instance = make(type);
    instance.ordinal = loaded.id[4];
    const auto weight = instance.options[0].weight;
    instance.options[0] = loaded.options;
    if (loaded.options.weight != 0) instance.options[0].weight = weight;
    for (const auto& row : loaded.items)
        instance.options[row.ordinal + 1] = row.options;
    instance.generatedName = definition.name;
    // The declaration takes part in $get_coverage from now on.
    if (definition.declaration) declared_.try_emplace(definition.declaration->ordinal, 0);
    instances_.push_back(std::move(instance));
    const auto handle = static_cast<Handle>(instances_.size());
    expected_.emplace(std::pair{definition.site, loaded.id[4]}, handle);
    return handle;
}

bool Coverage::load(Handle h, const LoadedCoverage& loaded) {
    if (h == 0 || h > instances_.size()) return false;
    auto& instance = instances_[h - 1];
    if (!fits(instance.type, loaded)) return false;
    const auto& offsets = types_[instance.type].offsets;
    for (const auto& row : loaded.items) {
        auto count = instance.counts.begin() + offsets[row.ordinal];
        for (const auto hits : row.hits) {
            constexpr auto most = std::numeric_limits<std::uint64_t>::max();
            *count = hits > most - *count ? most : *count + hits;
            ++count;
        }
    }
    return true;
}

bool Coverage::sameCatalog(const Definition& a, const Definition& b) {
    if (a.offsets != b.offsets || a.items.size() != b.items.size()) return false;
    for (std::uint32_t i = 0; i < a.items.size(); ++i) {
        if (a.items[i].bins != b.items[i].bins && (a.items[i].counted || b.items[i].counted))
            return false;
        for (std::uint32_t k = 0; k < a.offsets[i + 1] - a.offsets[i]; ++k)
            if (binName(a, i, k) != binName(b, i, k)) return false;
    }
    return true;
}

}  // namespace kirimasim::kernel
