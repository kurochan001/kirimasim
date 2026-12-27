// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <map>
#include <ranges>
#include <string>
#include <tuple>
#include <utility>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/w4ops.h"

namespace kirimasim::kernel {

void Coverage::bindToggle(const Store& store, SlotId slot, std::uint32_t first) {
    const auto& layout = store.layout(slot);
    const bool four = layout.domain == Domain::Four;
    const auto n = wordsFor(layout.width);
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto width = std::min(64U, layout.width - 64 * i);
        toggleWords_.push_back({slot, four ? 2 * i : i, first + 128 * i, four, mask(width)});
    }
}

void Coverage::sampleToggles(const Store& store) {
    for (auto& word : toggleWords_) {
        const auto* value = store.element(word.slot, 0) + word.offset;
        const auto a = value[0];
        const auto b = word.four ? value[1] : 0;
        auto changed = (word.a ^ a) & ~(word.b | b) & word.valid;
        // Advance across X and Z as well. Never bridge two known samples.
        word.a = a;
        word.b = b;
        if (stopped(word.first)) continue;
        word.zeros |= ~(a | b) & word.valid;
        word.ones |= a & ~b & word.valid;
        while (changed) {
            const auto bit = static_cast<unsigned>(std::countr_zero(changed));
            const auto fall = ((a >> bit) & 1) == 0;
            hitCode(word.first + 2 * bit + static_cast<unsigned>(fall));
            changed &= changed - 1;
        }
    }
}

// The words are in the order of their points, two for each bit.
const Coverage::ToggleWord* Coverage::toggleWord(std::uint32_t point) const {
    const auto after = std::ranges::upper_bound(toggleWords_, point, {}, &ToggleWord::first);
    if (after == toggleWords_.begin()) return nullptr;
    const auto& word = *std::prev(after);
    return point - word.first < 2 * std::uint32_t{std::numeric_limits<std::uint64_t>::digits}
               ? &word
               : nullptr;
}

unsigned Coverage::valuesSeen(std::uint32_t point) const {
    const auto* word = toggleWord(point);
    if (word == nullptr) return 0;
    const auto bit = (point - word->first) / 2;
    return static_cast<unsigned>((word->zeros >> bit) & 1) |
           static_cast<unsigned>((word->ones >> bit) & 1) << 1;
}

void Coverage::collectPoints(std::span<const std::uint32_t> points, bool on) {
    if (on && stopped_.empty()) return;
    stopped_.resize(codeCounts_.size(), false);
    for (const auto point : points)
        stopped_[point] = !on;
}

void Coverage::clearPoints(std::span<const std::uint32_t> points) {
    for (const auto point : points)
        codeCounts_[point] = 0;
    for (auto& word : toggleWords_)
        if (std::ranges::binary_search(points, word.first)) word.zeros = word.ones = 0;
}

void Coverage::addPoint(std::uint32_t point, std::uint64_t count, unsigned values) {
    auto& have = codeCounts_[point];
    have = count > UINT64_MAX - have ? UINT64_MAX : have + count;
    if (const auto* word = toggleWord(point); word != nullptr && values != 0) {
        auto& seen = toggleWords_[static_cast<std::size_t>(word - toggleWords_.data())];
        const auto bit = (point - word->first) / 2;
        seen.zeros |= std::uint64_t{values & 1} << bit;
        seen.ones |= std::uint64_t{values >> 1} << bit;
    }
}

namespace {

constexpr std::array<std::pair<std::string_view, CoverageOption>, 11> kOptions{{
    {"weight", CoverageOption::Weight},
    {"goal", CoverageOption::Goal},
    {"at_least", CoverageOption::AtLeast},
    {"auto_bin_max", CoverageOption::AutoBinMax},
    {"cross_num_print_missing", CoverageOption::CrossNumPrintMissing},
    {"cross_retain_auto_bins", CoverageOption::CrossRetainAutoBins},
    {"detect_overlap", CoverageOption::DetectOverlap},
    {"per_instance", CoverageOption::PerInstance},
    {"get_inst_coverage", CoverageOption::GetInstCoverage},
    {"name", CoverageOption::Name},
    {"comment", CoverageOption::Comment},
}};

constexpr std::array<std::pair<std::string_view, CoverageTypeOption>, 6> kTypeOptions{{
    {"weight", CoverageTypeOption::Weight},
    {"goal", CoverageTypeOption::Goal},
    {"comment", CoverageTypeOption::Comment},
    {"strobe", CoverageTypeOption::Strobe},
    {"merge_instances", CoverageTypeOption::MergeInstances},
    {"distribute_first", CoverageTypeOption::DistributeFirst},
}};

// Two layouts of one declaration have the same bins if they differ at most
// in the options that an instance keeps for itself.
bool sameBins(std::span<const CoverageItem> a, std::span<const CoverageItem> b) {
    return std::ranges::equal(a, b, [](const CoverageItem& x, const CoverageItem& y) {
        auto copy = x;
        copy.threshold = y.threshold;
        copy.weight = y.weight;
        return copy == y;
    });
}

// Whether two layouts of one declaration can merge by the names of their bins
// (19.11.3): the same points and crosses, whose counters all have a name.
bool sameItems(std::span<const CoverageItem> a, std::span<const CoverageItem> b) {
    return std::ranges::equal(a, b, [](const CoverageItem& x, const CoverageItem& y) {
        return x.label == y.label && x.cross.has_value() == y.cross.has_value() &&
               x.counted == y.counted && x.typeWeight == y.typeWeight && x.named() && y.named();
    });
}

}  // namespace

std::optional<CoverageOption> coverageOption(std::string_view name) {
    for (const auto& [text, option] : kOptions)
        if (text == name) return option;
    return {};
}

std::optional<CoverageTypeOption> coverageTypeOption(std::string_view name) {
    for (const auto& [text, option] : kTypeOptions)
        if (text == name) return option;
    return {};
}

const std::int32_t* CoverageOptions::number(CoverageOption option) const {
    switch (option) {
        case CoverageOption::Weight: return &weight;
        case CoverageOption::Goal: return &goal;
        case CoverageOption::AtLeast: return &atLeast;
        case CoverageOption::AutoBinMax: return &autoBinMax;
        case CoverageOption::CrossNumPrintMissing: return &crossNumPrintMissing;
        case CoverageOption::CrossRetainAutoBins: return &crossRetainAutoBins;
        case CoverageOption::DetectOverlap: return &detectOverlap;
        case CoverageOption::PerInstance: return &perInstance;
        case CoverageOption::GetInstCoverage: return &getInstCoverage;
        case CoverageOption::Name:
        case CoverageOption::Comment: return nullptr;
    }
    return nullptr;
}

std::string* CoverageOptions::text(CoverageOption option) {
    if (option == CoverageOption::Name) return &name;
    if (option == CoverageOption::Comment) return &comment;
    return nullptr;
}

namespace {
// Whether the bounds are known, so that the range has a place in the order.
bool hasPlace(const CoverageRange& range) {
    return range.kind == CoverageRange::Kind::Range && !range.low.b && !range.high.b;
}
// The place of a known value of `width` bits in the order of its type.
struct CoverageOrder {
    unsigned width;
    bool isSigned;
    std::uint64_t operator()(W4 value) const {
        const auto top = std::uint64_t{1} << (width - 1);
        return (value.a ^ (isSigned ? top : 0)) & (top | (top - 1));
    }
};
}  // namespace

void orderCoverageRanges(std::vector<CoverageRange>& ranges, unsigned width, bool isSigned) {
    if (width == 0) return;
    const CoverageOrder place{width, isSigned};
    const auto low = [&](const CoverageRange& range) { return place(range.low); };
    const auto others = std::ranges::stable_partition(ranges, hasPlace).begin();
    std::ranges::stable_sort(ranges.begin(), others, {}, low);
    auto kept = ranges.begin();
    for (auto next = ranges.begin(); next != others; ++next) {
        if (kept != ranges.begin()) {
            auto& last = *std::prev(kept);
            if (place(next->low) <= place(last.high) || place(next->low) - place(last.high) == 1) {
                if (place(next->high) > place(last.high)) last.high = next->high;
                continue;
            }
        }
        *kept++ = *next;
    }
    ranges.erase(kept, others);
}

bool coverageMatches(std::span<const CoverageRange> ranges, W4 value, unsigned width,
                     bool isSigned) {
    const auto others = std::ranges::partition_point(ranges, hasPlace);
    if (!value.b && others != ranges.begin()) {
        const CoverageOrder place{width, isSigned};
        const auto above =
            std::partition_point(ranges.begin(), others, [&](const CoverageRange& range) {
                return place(range.low) <= place(value);
            });
        if (above != ranges.begin() && place(value) <= place(std::prev(above)->high)) return true;
    }
    return std::any_of(others, ranges.end(), [&](const CoverageRange& range) {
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

std::uint32_t CoverageItem::countedValues() const {
    return static_cast<std::uint32_t>(std::ranges::count_if(
        values, [](const auto& v) { return v.role == CoverageValueBin::Role::Counted; }));
}

std::uint32_t CoverageItem::countedTransitions() const {
    return static_cast<std::uint32_t>(std::ranges::count(
        transitions, CoverageTransition::Role::Counted, &CoverageTransition::role));
}

std::uint32_t CoverageItem::defaultCounters() const {
    std::uint64_t n = 0;
    for (const auto& d : defaults)
        n += d.kind == CoverageDefault::Kind::Array ? d.sets.size()
             : d.kind == CoverageDefault::Kind::Illegal ||
                     d.kind == CoverageDefault::Kind::IllegalSequence
                 ? 0
                 : 1;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(n, UINT32_MAX));
}

bool CoverageItem::named() const {
    std::uint64_t counters = std::uint64_t{bins} + defaultCounters();
    // The automatic bins of a cross have the names of its points' bins.
    if (cross)
        counters = static_cast<std::uint64_t>(std::ranges::count(
            cross->bins, CoverageCrossBin::Role::Counted, &CoverageCrossBin::role));
    return !names.empty() || counters == 0;
}

std::string Coverage::binName(const Definition& type, std::size_t item, std::uint32_t counter) {
    if (!type.loadedNames.empty())
        return counter < type.loadedNames[item].size() ? type.loadedNames[item][counter]
                                                       : std::string{};
    const auto& of = type.items[item];
    // A counter of the names of a point, or a bin that a cross declares.
    const auto listed = [&of](std::uint32_t index) -> std::string {
        for (const auto& run : of.names) {
            const auto counters = std::max(run.count, 1U);
            if (index >= counters) {
                index -= counters;
                continue;
            }
            if (!run.count) return run.text;
            const auto low = run.first + run.size * index;
            auto name = run.text + "[" + std::to_string(low);
            if (run.size > 1) name += ":" + std::to_string(low + run.size - 1);
            return name + "]";
        }
        return {};
    };
    if (!of.cross) return listed(counter);
    const auto& table = type.crosses[item];
    auto tuple = counter;
    if (!of.cross->bins.empty()) {
        if (counter < table.own.size()) return listed(table.own[counter]);
        tuple = table.tuples[counter - table.own.size()];
    }
    // The bins of the tuple, the last point fastest (19.6).
    std::string name = ">";
    for (const auto point : of.cross->points | std::views::reverse) {
        const auto bins = type.items[point].bins;
        const auto part = binName(type, point, tuple % bins);
        if (part.empty()) return {};
        if (name.size() > 1) name.insert(name.begin(), ',');
        name.insert(0, part);
        tuple /= bins;
    }
    name.insert(name.begin(), '<');
    return name;
}

std::string Coverage::binName(Handle h, std::uint32_t item, std::uint32_t counter) const {
    if (h == 0 || h > instances_.size()) return {};
    return binName(types_[instances_[h - 1].type], item, counter);
}

bool Coverage::buildCrossTable(const CoverageItem::Cross& cross, std::uint32_t guards,
                               std::span<const CoverageItem> items, CrossTable& table) {
    const auto& points = cross.points;
    std::vector<std::uint32_t> radix;
    radix.reserve(points.size());
    std::uint32_t tuples = 1;
    for (const auto p : points) {
        radix.push_back(items[p].bins);
        tuples *= items[p].bins;
    }
    // Calls f with each tuple of a box, as its index; false if the box does
    // not fit the points.
    const auto forEach = [&](const std::vector<CoverageCrossBin::Ranges>& box, auto f) {
        if (box.size() != points.size()) return false;
        for (std::size_t k = 0; k < box.size(); ++k)
            for (const auto& [lo, hi] : box[k])
                if (lo > hi || hi >= radix[k]) return false;
        std::vector<std::uint32_t> values;
        std::vector<std::size_t> range(box.size(), 0);
        for (const auto& ranges : box) {
            if (ranges.empty()) return true;
            values.push_back(ranges.front().first);
        }
        while (true) {
            std::uint32_t index = 0;
            for (std::size_t k = 0; k < values.size(); ++k)
                index = index * radix[k] + values[k];
            f(index);
            // The next tuple, the last point fastest.
            std::size_t k = values.size();
            while (k-- > 0) {
                if (values[k] < box[k][range[k]].second) {
                    ++values[k];
                    break;
                }
                if (range[k] + 1 < box[k].size()) {
                    values[k] = box[k][++range[k]].first;
                    break;
                }
                range[k] = 0;
                values[k] = box[k][0].first;
            }
            if (k == SIZE_MAX) return true;
        }
    };
    enum : std::uint8_t { kSelected = 1, kIgnored = 2, kIllegal = 4 };
    std::vector<std::uint8_t> state(tuples, 0);
    for (const auto& bin : cross.bins) {
        if ((bin.guard != UINT32_MAX && bin.guard >= guards) ||
            (bin.role == CoverageCrossBin::Role::Ignored && bin.guard != UINT32_MAX) ||
            (bin.role == CoverageCrossBin::Role::Illegal) == bin.name.empty())
            return false;
        const std::uint8_t mark = bin.role == CoverageCrossBin::Role::Counted   ? kSelected
                                  : bin.role == CoverageCrossBin::Role::Ignored ? kIgnored
                                                                                : kIllegal;
        for (const auto& box : bin.boxes)
            if (!forEach(box, [&](std::uint32_t t) { state[t] |= mark; })) return false;
    }
    // Pairs of a tuple and an entry; a counted bin takes the tuples that are
    // neither ignored nor illegal, and an empty one has no counter (19.6.2).
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    std::vector<std::uint32_t> members;
    std::uint32_t ordinal = 0;
    for (const auto& bin : cross.bins) {
        if (bin.role != CoverageCrossBin::Role::Counted) continue;
        ++ordinal;
        members.clear();
        for (const auto& box : bin.boxes)
            forEach(box, [&](std::uint32_t t) {
                if (!(state[t] & (kIgnored | kIllegal))) members.push_back(t);
            });
        if (members.empty()) continue;
        const auto counter = static_cast<std::uint32_t>(table.guard.size());
        table.guard.push_back(bin.guard);
        table.own.push_back(ordinal - 1);
        for (const auto t : members)
            pairs.emplace_back(t, counter);
    }
    // One automatic bin for each other tuple (19.6.1), unless
    // cross_retain_auto_bins is false (19.7).
    for (std::uint32_t t = 0; t < tuples && cross.retainAutomatic; ++t)
        if (!state[t]) {
            pairs.emplace_back(t, static_cast<std::uint32_t>(table.guard.size()));
            table.guard.push_back(UINT32_MAX);
            table.tuples.push_back(t);
        }
    for (std::uint32_t b = 0; b < cross.bins.size(); ++b)
        if (cross.bins[b].role == CoverageCrossBin::Role::Illegal)
            for (const auto& box : cross.bins[b].boxes)
                forEach(box,
                        [&](std::uint32_t t) { pairs.emplace_back(t, CrossTable::kIllegal | b); });
    std::ranges::sort(pairs);
    pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
    table.start.assign(tuples + std::size_t{1}, 0);
    table.entries.reserve(pairs.size());
    for (const auto& [t, entry] : pairs) {
        ++table.start[t + std::size_t{1}];
        table.entries.push_back(entry);
    }
    for (std::size_t t = 0; t < tuples; ++t)
        table.start[t + 1] += table.start[t];
    return true;
}

std::optional<Coverage::Type> Coverage::define(std::vector<CoverageItem> items, Site site,
                                               std::string name,
                                               std::optional<Declaration> declaration) {
    if (types_.size() >= UINT32_MAX) return {};
    Definition descriptor;
    descriptor.offsets.push_back(0);
    for (std::size_t i = 0; i < items.size(); ++i) {
        auto& item = items[i];
        if (item.threshold == 0) return {};
        if (item.width <= 64) {
            for (auto& set : item.sets)
                orderCoverageRanges(set, item.width, item.isSigned);
            for (auto& d : item.defaults)
                for (auto& set : d.sets)
                    orderCoverageRanges(set, item.width, item.isSigned);
        }
        auto& table = descriptor.crosses.emplace_back();
        if (item.cross) {
            const auto& points = item.cross->points;
            if (points.size() < 2 || item.matchesValues() || !item.sets.empty()) return {};
            std::uint64_t product = 1;
            for (std::size_t k = 0; k < points.size(); ++k) {
                const auto p = points[k];
                if (p >= items.size() || items[p].cross ||
                    std::find(points.begin(), points.begin() + k, p) != points.begin() + k)
                    return {};
                product *= items[p].bins;
                if (product > UINT32_MAX) return {};
            }
            if (item.cross->bins.empty()) {
                if (item.guards) return {};
                item.bins = static_cast<std::uint32_t>(product);
            } else if (product > kCrossTuples ||
                       !buildCrossTable(*item.cross, item.guards, items, table)) {
                return {};
            } else {
                item.bins = static_cast<std::uint32_t>(table.guard.size());
            }
        }
        if (item.countedTransitions() > item.bins) return {};
        // Kernel-matched value bins are all the value bins of the item.
        if (!item.values.empty() && item.countedValues() + item.countedTransitions() != item.bins)
            return {};
        for (const auto& v : item.values)
            if (v.set >= item.sets.size() || (v.guard != UINT32_MAX && v.guard >= item.guards))
                return {};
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
    // Each construction site has its own record. Between definitions with the
    // same bins, a bin of a merged declaration has the same item and ordinal.
    descriptor.bins = static_cast<Type>(types_.size());
    if (declaration) {
        bool found = false;
        for (const auto& other : types_) {
            if (!other.declaration || other.declaration->ordinal != declaration->ordinal) continue;
            if (declaration->merge != other.declaration->merge ||
                other.declaration->individual != declaration->individual ||
                other.declaration->typeWeight != declaration->typeWeight)
                return {};
            const bool same = sameBins(other.items, items);
            // Bins that differ merge by their names (19.11.3).
            if (declaration->merge && !same && !sameItems(items, other.items)) return {};
            if (same && !found) {
                descriptor.bins = other.bins;
                found = true;
            }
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

Coverage::Instance Coverage::make(Type type) const {
    const auto& definition = types_[type];
    Instance instance;
    instance.type = type;
    instance.counts.resize(definition.offsets.back());
    instance.points.resize(definition.items.size());
    instance.stopped.assign(definition.items.size(), 0);
    // An instance starts with the options of its definition (19.7).
    instance.options.resize(definition.items.size() + 1);
    const auto clamp = [](std::uint32_t n) {
        return static_cast<std::int32_t>(std::min<std::uint32_t>(n, INT32_MAX));
    };
    if (definition.declaration) instance.options[0].weight = clamp(definition.declaration->weight);
    for (std::size_t i = 0; i < definition.items.size(); ++i) {
        instance.options[i + 1].weight = clamp(definition.items[i].weight);
        instance.options[i + 1].atLeast = clamp(definition.items[i].threshold);
    }
    return instance;
}

std::optional<Coverage::Handle> Coverage::construct(Type type, bool* dropped) {
    if (type >= types_.size()) return {};
    auto& definition = types_[type];
    auto instance = make(type);
    // A site whose constructions lay out their own bins has a definition for
    // each layout, and one count.
    instance.ordinal = constructedAt_[definition.site]++;
    // A unique name until option.name or set_inst_name gives one.
    const auto number = definition.declaration ? declared_[definition.declaration->ordinal]++
                                               : definition.constructed;
    instance.generatedName = definition.name + "_" + std::to_string(number);
    ++definition.constructed;
    if (const auto at = expected_.find({definition.site, instance.ordinal});
        at != expected_.end()) {
        const auto handle = at->second;
        expected_.erase(at);
        auto& waiting = instances_[handle - 1];
        if (waiting.type == type || sameCatalog(types_[waiting.type], definition))
            instance.counts = std::move(waiting.counts);
        else if (dropped)
            *dropped = true;
        waiting = std::move(instance);
        return handle;
    }
    instances_.push_back(std::move(instance));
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
                static_cast<std::uint32_t>(instance.options[0].weight),
                instance.options};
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

bool Coverage::enableItem(Handle h, std::uint32_t item, bool enabled) {
    if (h == 0 || h > instances_.size()) return false;
    auto& instance = instances_[h - 1];
    if (item >= instance.stopped.size()) return false;
    // As for the covergroup, a transition does not cross stop().
    if (!instance.stopped[item] && !enabled) instance.points[item] = PointState{};
    instance.stopped[item] = enabled ? 0 : 1;
    return true;
}

std::optional<std::int32_t> Coverage::option(Handle h, std::uint32_t item,
                                             CoverageOption which) const {
    if (h == 0 || h > instances_.size()) return {};
    const auto& instance = instances_[h - 1];
    const std::size_t at = item == UINT32_MAX ? 0 : std::size_t{item} + 1;
    if (at >= instance.options.size()) return {};
    const auto* value = instance.options[at].number(which);
    if (!value) return {};
    return *value;
}

const std::string* Coverage::textOption(Handle h, std::uint32_t item, CoverageOption which) const {
    if (h == 0 || h > instances_.size()) return nullptr;
    const auto& instance = instances_[h - 1];
    const std::size_t at = item == UINT32_MAX ? 0 : std::size_t{item} + 1;
    if (at >= instance.options.size()) return nullptr;
    const auto& options = instance.options[at];
    if (which == CoverageOption::Comment) return &options.comment;
    if (which != CoverageOption::Name || at != 0) return nullptr;
    return options.name.empty() ? &instance.generatedName : &options.name;
}

bool Coverage::setOption(Handle h, std::uint32_t item, CoverageOption which, std::int32_t value) {
    if (h == 0 || h > instances_.size()) return false;
    auto& instance = instances_[h - 1];
    const std::size_t at = item == UINT32_MAX ? 0 : std::size_t{item} + 1;
    if (at >= instance.options.size()) return false;
    // A weight is nonnegative (19.7); a bin needs at least one hit.
    if ((which == CoverageOption::Weight && value < 0) ||
        (which == CoverageOption::AtLeast && value < 1))
        return false;
    auto* slot = instance.options[at].number(which);
    if (!slot) return false;
    *slot = value;
    return true;
}

bool Coverage::setTextOption(Handle h, std::uint32_t item, CoverageOption which,
                             std::string value) {
    if (h == 0 || h > instances_.size()) return false;
    auto& instance = instances_[h - 1];
    const std::size_t at = item == UINT32_MAX ? 0 : std::size_t{item} + 1;
    if (at >= instance.options.size() || (which == CoverageOption::Name && at != 0)) return false;
    auto* slot = instance.options[at].text(which);
    if (!slot) return false;
    *slot = std::move(value);
    return true;
}

std::int32_t Coverage::typeOption(std::uint32_t declaration, std::uint32_t item,
                                  CoverageTypeOption which, std::int32_t declared) const {
    const auto it = typeNumbers_.find({declaration, item, which});
    return it == typeNumbers_.end() ? declared : it->second;
}

std::string Coverage::typeTextOption(std::uint32_t declaration, std::uint32_t item,
                                     CoverageTypeOption which, const std::string& declared) const {
    const auto it = typeTexts_.find({declaration, item, which});
    return it == typeTexts_.end() ? declared : it->second;
}

bool Coverage::setTypeOption(std::uint32_t declaration, std::uint32_t item,
                             CoverageTypeOption which, std::int32_t value) {
    if (which == CoverageTypeOption::Weight && value < 0) return false;
    typeNumbers_[{declaration, item, which}] = value;
    return true;
}

void Coverage::setTypeTextOption(std::uint32_t declaration, std::uint32_t item,
                                 CoverageTypeOption which, std::string value) {
    typeTexts_[{declaration, item, which}] = std::move(value);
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
    // A point or cross stopped by its own stop() is not sampled (19.8).
    const auto active = [&](std::size_t i) { return inputs[i].enabled && !inst.stopped[i]; };
    // Validate the entire sample before any counter is updated. Each hit
    // maps to a distinct counter, including combinations of overlapping bins.
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& item = type.items[i];
        const auto hits = inputs[i].hits;
        const auto values = item.bins - item.countedTransitions();
        if (item.cross &&
            (!hits.empty() || (inputs[i].enabled && inputs[i].guards.size() != item.guards)))
            return invalid;
        for (std::size_t j = 0; j < hits.size(); ++j)
            if (hits[j] >= values || (j != 0 && hits[j - 1] >= hits[j])) return invalid;
        if (!item.values.empty() && !hits.empty()) return invalid;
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
        hits.clear();
        defaults.clear();
        if (!active(i)) continue;
        hits.assign(input.hits.begin(), input.hits.end());
        if (!item.matchesValues()) continue;
        const auto guard = [&](std::uint32_t g) { return g == UINT32_MAX || input.guards[g] != 0; };
        const auto matches = [&](const std::vector<CoverageRange>& ranges) {
            return coverageMatches(ranges, input.value, input.width, input.isSigned);
        };
        setScratch_.resize(item.sets.size());
        for (std::size_t s = 0; s < item.sets.size(); ++s)
            setScratch_[s] = matches(item.sets[s]);
        // Value bins first: their counters precede the transitions'.
        std::uint32_t valueOrdinal = 0;
        for (const auto& v : item.values) {
            const bool hit = guard(v.guard) && setScratch_[v.set];
            if (v.role == CoverageValueBin::Role::Counted) {
                if (hit) hits.push_back(valueOrdinal);
                ++valueOrdinal;
            } else if (hit) {
                illegal = &v.name;
                illegalItem = i;
            }
        }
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
                case CoverageDefault::Kind::IllegalSequence: {
                    // A transition that no other transition bin takes and that
                    // ends no attempt still pending (19.5.2); an illegal one is
                    // an error (19.5.6).
                    const bool unmatched =
                        point.previous && !anyMatch && !pending && guard(d.guard);
                    if (d.kind == CoverageDefault::Kind::IllegalSequence) {
                        if (unmatched) {
                            illegal = &d.name;
                            illegalItem = i;
                        }
                        break;
                    }
                    if (unmatched) defaults.push_back(counter);
                    ++counter;
                    break;
                }
            }
        }
        point.previous = true;
    }
    // A cross takes the tuples of its points' bins that the sample hits
    // when every point is sampled (19.6); each bin counts once. A point that
    // is not sampled has no hits above, so it gives the cross no tuple.
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& item = type.items[i];
        if (!item.cross || !active(i)) continue;
        auto& counters = hitScratch_[i];
        counters.clear();
        const auto& points = item.cross->points;
        const auto& table = type.crosses[i];
        const auto guard = [&](std::uint32_t g) {
            return g == UINT32_MAX || inputs[i].guards[g] != 0;
        };
        auto& at = tupleScratch_;
        at.assign(points.size(), 0);
        if (std::ranges::any_of(points, [&](std::uint32_t p) { return hitScratch_[p].empty(); }))
            continue;
        while (true) {
            std::uint32_t tuple = 0;
            for (std::size_t k = 0; k < points.size(); ++k)
                tuple = tuple * type.items[points[k]].bins + hitScratch_[points[k]][at[k]];
            if (table.start.empty()) {
                counters.push_back(tuple);
            } else {
                for (auto e = table.start[tuple]; e < table.start[tuple + 1]; ++e) {
                    const auto entry = table.entries[e];
                    if (entry & CrossTable::kIllegal) {
                        const auto& bin = item.cross->bins[entry & ~CrossTable::kIllegal];
                        if (!illegal && guard(bin.guard)) {
                            illegal = &bin.name;
                            illegalItem = i;
                        }
                    } else if (guard(table.guard[entry])) {
                        counters.push_back(entry);
                    }
                }
            }
            std::size_t k = points.size();
            while (k-- > 0) {
                if (++at[k] < hitScratch_[points[k]].size()) break;
                at[k] = 0;
            }
            if (k == SIZE_MAX) break;
        }
        std::ranges::sort(counters);
        counters.erase(std::unique(counters.begin(), counters.end()), counters.end());
    }
    if (illegal) return {true, illegal, illegalItem};
    const auto visit = [&](auto func) {
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (!active(i)) continue;
            const auto offset = type.offsets[i];
            for (const auto bin : hitScratch_[i])
                if (!func(inst.counts[offset + bin])) return false;
            for (const auto bin : defaultScratch_[i])
                if (!func(inst.counts[offset + bin])) return false;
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
    // The instance's own at_least and weight, as last written (19.7).
    const auto& options = inst.options[i + 1];
    const auto threshold = static_cast<std::uint64_t>(options.atLeast);
    const auto counts = hits(h).subspan(type.offsets[i], item.bins);
    const auto covered = static_cast<std::uint32_t>(
        std::count_if(counts.begin(), counts.end(), [&](auto n) { return n >= threshold; }));
    const double percentage =
        item.bins ? 100.0 * covered / item.bins : (options.weight ? 0.0 : 100.0);
    return CoverageScore{covered, item.bins, percentage};
}

std::optional<CoverageScore> Coverage::instanceScore(Handle h, std::uint32_t item) const {
    if (item != UINT32_MAX) return itemScore(h, item);
    if (h == 0 || h > instances_.size()) return {};
    const auto& inst = instances_[h - 1];
    const auto& type = types_[inst.type];
    CoverageScore result;
    std::uint64_t weights = 0;
    for (std::size_t i = 0; i < type.items.size(); ++i) {
        if (!type.items[i].counted) continue;
        const auto weight = static_cast<std::uint64_t>(inst.options[i + 1].weight);
        const auto score = itemScore(h, static_cast<std::uint32_t>(i));
        if (!score) return {};
        if (!score->total) continue;
        result.covered += score->covered;
        result.total += score->total;
        result.percentage += weight * score->percentage;
        weights += weight;
    }
    if (!weights) return CoverageScore{0, 0, inst.options[0].weight == 0 ? 100.0 : 0.0};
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
    const auto& instance = instances_[h - 1];
    const auto& type = types_[instance.type];
    if (!type.declaration) return instanceScore(h, item);
    if (merged(type) && !type.declaration->individual) return mergedScore(instance, item);
    return instanceScore(h, item);
}

bool Coverage::merged(const Definition& type) const {
    if (!type.declaration) return false;
    return typeOption(type.declaration->ordinal, UINT32_MAX, CoverageTypeOption::MergeInstances,
                      type.declaration->merge ? 1 : 0) != 0;
}

std::optional<CoverageScore> Coverage::mergedScore(const Instance& reference,
                                                   std::uint32_t item) const {
    const auto& type = types_[reference.type];
    const bool group = item == UINT32_MAX;
    if (!type.declaration || (!group && item >= type.items.size())) return {};
    const auto declaration = type.declaration->ordinal;
    const auto ofDeclaration = [&](const Instance& instance) {
        const auto& other = types_[instance.type].declaration;
        return other && other->ordinal == declaration;
    };
    // Instances with the same bins merge bin by bin, and others by the names
    // of their bins (19.11.3).
    bool same = true, named = true;
    for (const auto& instance : instances_)
        if (ofDeclaration(instance)) {
            same = same && types_[instance.type].bins == type.bins;
            named = named && sameItems(types_[instance.type].items, type.items);
        }
    if (!same && !named) return {};
    const std::size_t first = group ? 0 : item;
    const std::size_t last = group ? type.items.size() : first + 1;
    CoverageScore result;
    double weights = 0;
    for (std::size_t i = first; i < last; ++i) {
        const auto& point = type.items[i];
        if (!point.counted) continue;
        const auto weight = static_cast<double>(typeWeight(type, static_cast<std::uint32_t>(i)));
        // A merged bin is covered when its hits reach the largest at_least
        // of the instances (19.11.1).
        std::uint64_t threshold = 1;
        for (const auto& instance : instances_)
            if (ofDeclaration(instance))
                threshold = std::max(threshold,
                                     static_cast<std::uint64_t>(instance.options[i + 1].atLeast));
        // A query needs to know only whether a bin reached its threshold.
        // Saturation also keeps the result exact for 64-bit instance counters.
        std::vector<std::uint64_t> totals(same ? point.bins : 0);
        std::map<std::string, std::size_t> places;
        for (const auto& instance : instances_) {
            if (!ofDeclaration(instance)) continue;
            const auto& other = types_[instance.type];
            for (std::uint32_t b = 0; b < other.items[i].bins; ++b) {
                std::size_t place = b;
                if (!same) {
                    place = places.try_emplace(binName(other, i, b), totals.size()).first->second;
                    if (place == totals.size()) totals.push_back(0);
                }
                auto& total = totals[place];
                total += std::min(instance.counts[other.offsets[i] + b], threshold - total);
            }
        }
        if (totals.empty()) {
            if (!group) return zeroDenominator(type, item);
            continue;
        }
        const auto covered = std::ranges::count(totals, threshold);
        result.covered += covered;
        result.total += totals.size();
        const double percentage = 100.0 * covered / static_cast<double>(totals.size());
        if (!group)
            return CoverageScore{static_cast<std::uint64_t>(covered), totals.size(), percentage};
        result.percentage += weight * percentage;
        weights += weight;
    }
    if (!result.total || !weights) return zeroDenominator(type, item);
    result.percentage /= weights;
    return result;
}

std::int32_t Coverage::typeWeight(const Definition& type, std::uint32_t item) const {
    // A definition without a declaration has no type options.
    const auto group = type.declaration ? type.declaration->typeWeight : 1U;
    const auto declared = static_cast<std::int32_t>(std::min<std::uint32_t>(
        item == UINT32_MAX ? group : type.items[item].typeWeight, INT32_MAX));
    if (!type.declaration) return declared;
    return typeOption(type.declaration->ordinal, item, CoverageTypeOption::Weight, declared);
}

CoverageScore Coverage::zeroDenominator(const Definition& type, std::uint32_t item) const {
    // An item or group without a bin to count, or whose weights are all
    // zero, has zero coverage, or full coverage if its own weight is zero
    // (19.11.1, 19.11.2; 19.11 for the group). Both counts are zero.
    return CoverageScore{0, 0, typeWeight(type, item) == 0 ? 100.0 : 0.0};
}

double Coverage::overall() const {
    // Each declaration with an instance counts with its group type weight; a
    // zero denominator leaves it out, and with nothing left, or every weight
    // 0, the result is 100 (19.11).
    double sum = 0, weights = 0;
    for (const auto& entry : declared_) {
        const auto declaration = entry.first;
        const auto score = typeScore(declaration, UINT32_MAX);
        if (!score || !score->total) continue;
        const auto type = std::ranges::find_if(types_, [&](const Definition& t) {
            return t.declaration && t.declaration->ordinal == declaration;
        });
        if (type == types_.end()) continue;
        const auto weight = static_cast<double>(typeWeight(*type, UINT32_MAX));
        sum += weight * score->percentage;
        weights += weight;
    }
    return weights == 0 ? 100.0 : sum / weights;
}

std::optional<CoverageScore> Coverage::typeScore(std::uint32_t declaration,
                                                 std::uint32_t item) const {
    CoverageScore result;
    double weights = 0;
    const Definition* last = nullptr;
    for (std::size_t i = 0; i < instances_.size(); ++i) {
        const auto& type = types_[instances_[i].type];
        if (!type.declaration || type.declaration->ordinal != declaration) continue;
        if (merged(type)) return mergedScore(instances_[i], item);
        if (item != UINT32_MAX && item >= type.items.size()) return {};
        last = &type;
        const auto score = instanceScore(i + 1, item);
        if (!score) return {};
        if (!score->total) continue;
        // Each instance counts with its own option.weight (19.11.3).
        const auto& options = instances_[i].options;
        if (item != UINT32_MAX && item + 1 >= options.size()) return {};
        const auto weight =
            static_cast<double>(options[item == UINT32_MAX ? 0 : std::size_t{item} + 1].weight);
        weights += weight;
        result.covered += score->covered;
        result.total += score->total;
        result.percentage += weight * score->percentage;
    }
    if ((!result.total || !weights) && last) return zeroDenominator(*last, item);
    if (!weights) return CoverageScore{};
    result.percentage /= weights;
    return result;
}

}  // namespace kirimasim::kernel
