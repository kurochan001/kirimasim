// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <utility>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/entry_list.h"
#include "kirimasim/kernel/w4ops.h"

namespace kirimasim::kernel {

W4 Scheduler::readCoverage(const CoverageRead& input) {
    if (const auto* literal = std::get_if<W4>(&input.storage)) return *literal;
    if (const auto* slot = std::get_if<SlotId>(&input.storage)) {
        const auto* words = store_.element(*slot, 0);
        return {words[0], store_.layout(*slot).domain == Domain::Four ? words[1] : 0};
    }
    const auto cell = std::get<ObjectCell>(input.storage);
    W4 value{};
    // Reading a coverage input during another process's heap operation is
    // not a language-level read of the process whose write triggered it.
    auto& heap = ctx_.heap();
    const auto old = heap.setReadHook({});
    const auto ok = heap.readCell(cell.layout, cell.cell, {&value, 1});
    heap.setReadHook(old);
    if (!ok) resourceLimit();
    return value;
}

bool Scheduler::addCoverageClock(Coverage::Handle handle, CoverageRead clock, bool positive,
                                 std::vector<ClockedCoverageItem> items) {
    const auto definition = ctx_.coverage().describe(handle);
    if (!definition || definition->items.size() != items.size() || clock.width != 1 ||
        std::holds_alternative<W4>(clock.storage) || coverageClocks_.contains(handle))
        return false;
    ensureSlotTables();
    CoverageClock state;
    state.clock = clock;
    state.positive = positive;
    state.items = std::move(items);
    state.samples.resize(state.items.size());
    state.hits.resize(state.items.size());
    state.guardBits.resize(state.items.size());
    const auto observe = [&](const CoverageRead& input) {
        if (input.width == 0 || input.width > 64) return false;
        if (const auto* slot = std::get_if<SlotId>(&input.storage)) {
            if (slot->index() >= store_.size()) return false;
            const auto& layout = store_.layout(*slot);
            if ((layout.domain != Domain::Four && layout.domain != Domain::Two) ||
                layout.width != input.width || layout.elements != 1)
                return false;
            state.observedSlots.push_back(*slot);
        } else if (const auto* cell = std::get_if<ObjectCell>(&input.storage)) {
            if (!ctx_.heap().validCell(cell->layout, cell->cell)) return false;
        }
        return true;
    };
    if (!observe(clock)) return false;
    for (auto& item : state.items) {
        if (item.subject.width > 64) continue;
        for (auto* bins : {&item.bins, &item.illegal})
            for (auto& bin : *bins)
                orderCoverageRanges(bin.ranges, item.subject.width, item.subject.isSigned);
    }
    for (std::size_t i = 0; i < state.items.size(); ++i) {
        const auto& item = state.items[i];
        const auto& declared = definition->items[i];
        const auto values = declared.cross ? 0U : declared.bins - declared.countedTransitions();
        if (item.bins.size() != values || item.guards.size() != declared.guards ||
            item.guard.width != 1 || !observe(item.guard) || !observe(item.subject))
            return false;
        if (declared.matchesValues() &&
            (item.subject.width > 64 ||
             (declared.width &&
              (declared.width != item.subject.width ||
               (declared.ordered() && declared.isSigned != item.subject.isSigned)))))
            return false;
        for (const auto* bins : {&item.bins, &item.illegal})
            for (const auto& bin : *bins)
                if (bin.guard && (bin.guard->width != 1 || !observe(*bin.guard))) return false;
        for (const auto& guard : item.guards)
            if (guard.width != 1 || !observe(guard)) return false;
        state.hits[i].reserve(item.bins.size());
        state.guardBits[i].resize(item.guards.size());
    }
    std::sort(state.observedSlots.begin(), state.observedSlots.end());
    state.observedSlots.erase(std::unique(state.observedSlots.begin(), state.observedSlots.end()),
                              state.observedSlots.end());
    const auto level = readCoverage(clock);
    state.level = logicOf(level.a & 1, level.b & 1);
    std::vector<Coverage::Handle>* at = nullptr;
    const auto* cell = std::get_if<ObjectCell>(&clock.storage);
    if (cell)
        at = &coverageCellClocks_[cell->cell.bits];
    else {
        const auto slot = std::get<SlotId>(clock.storage).index();
        if (coverageSlotClocks_.size() <= slot) coverageSlotClocks_.resize(slot + 1);
        at = &coverageSlotClocks_[slot];
    }
    reserveMore(*at);
    auto& registered = coverageClocks_.emplace(handle, std::move(state)).first->second;
    at->push_back(handle);
    for (const auto slot : registered.observedSlots) {
        observersChanged(subscriptions_[slot.index()]);
        ++monitorSlot_[slot.index()];
    }
    if (cell) {
        retainHeapHook();
        ctx_.heap().watch(HeapRoot::cell(cell->cell), true);
    }
    return true;
}

void Scheduler::removeCoverageClock(Coverage::Handle handle) {
    const auto it = coverageClocks_.find(handle);
    if (it == coverageClocks_.end()) return;
    const auto& state = it->second;
    if (const auto* cell = std::get_if<ObjectCell>(&state.clock.storage)) {
        auto at = coverageCellClocks_.find(cell->cell.bits);
        std::erase(at->second, handle);
        if (at->second.empty()) coverageCellClocks_.erase(at);
        ctx_.heap().watch(HeapRoot::cell(cell->cell), false);
        releaseHeapHook();
    } else {
        std::erase(coverageSlotClocks_[std::get<SlotId>(state.clock.storage).index()], handle);
    }
    for (const auto slot : state.observedSlots) {
        observersChanged(subscriptions_[slot.index()]);
        --monitorSlot_[slot.index()];
    }
    coverageClocks_.erase(it);
}

void Scheduler::sampleCoverageClocks(std::span<const Coverage::Handle> clocks) {
    auto& coverage = ctx_.coverage();
    for (const auto handle : clocks) {
        auto& state = coverageClocks_.at(handle);
        const auto value = readCoverage(state.clock);
        const auto level = logicOf(value.a & 1, value.b & 1);
        const auto old = std::exchange(state.level, level);
        if (!(state.positive ? isPosedge(old, level) : isNegedge(old, level)) ||
            !coverage.enabled(handle).value_or(false))
            continue;
        const auto isTrue = [&](const CoverageRead& read) {
            const auto bit = readCoverage(read);
            return bit.a == 1 && bit.b == 0;
        };
        for (std::size_t i = 0; i < state.items.size(); ++i) {
            const auto& item = state.items[i];
            const bool enabled = isTrue(item.guard);
            auto& hits = state.hits[i];
            hits.clear();
            auto& sample = state.samples[i];
            sample = {};
            sample.enabled = enabled;
            if (enabled) {
                const auto input = readCoverage(item.subject);
                const auto matches = [&](const ClockedCoverageItem::Bin& bin) {
                    return (!bin.guard || isTrue(*bin.guard)) &&
                           coverageMatches(bin.ranges, input, item.subject.width,
                                           item.subject.isSigned);
                };
                for (const auto& bin : item.illegal) {
                    if (matches(bin)) {
                        ctx_.report(KIRIMA_REPORT_RUNTIME, 0, item.site,
                                    "illegal coverage bin '" + bin.name + "' matched");
                        return;
                    }
                }
                for (std::uint32_t b = 0; b < item.bins.size(); ++b)
                    if (matches(item.bins[b])) hits.push_back(b);
                auto& bits = state.guardBits[i];
                for (std::size_t g = 0; g < item.guards.size(); ++g)
                    bits[g] = isTrue(item.guards[g]);
                sample.value = input;
                sample.width = item.subject.width;
                sample.isSigned = item.subject.isSigned;
                sample.guards = bits;
            }
            sample.hits = hits;
        }
        const auto outcome = coverage.sample(handle, state.samples);
        if (!outcome.valid) resourceLimit();
        if (outcome.illegal) {
            ctx_.report(KIRIMA_REPORT_RUNTIME, 0, state.items[outcome.item].site,
                        "illegal coverage bin '" + *outcome.illegal + "' matched");
            return;
        }
    }
}

}  // namespace kirimasim::kernel
