// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <array>
#include <string>

namespace kirimasim::kernel {
namespace {
std::string mismatch(std::uint32_t island, const Scheduler::ClockMember& member, std::uint64_t time,
                     const char* effect) {
    return "tier-check island=" + std::to_string(island) + " member=" + std::to_string(member.row) +
           " time=" + std::to_string(time) + " slot=" + std::to_string(member.output.index()) +
           " clock-domain " + effect + " disagrees with the reference";
}
}  // namespace

void Scheduler::bindClockDomain(std::vector<ClockMember> members, std::uint32_t clocked,
                                std::uint32_t producer, const kirima_clock_domain_v2* entry,
                                bool check, bool (*ready)(void*), void* host) {
    if (clocked < 2 || clocked >= members.size() || members.size() > 65 || producer >= clocked ||
        members[producer].output != members[clocked].input || !ready)
        return;
    const auto island = processes_[members.front().process.index()].island;
    auto* region = fusionFor(island);
    if (!region || region->mask) return;
    for (std::size_t i = 0; i < members.size(); ++i) {
        auto& m = members[i];
        const auto p = m.process.index();
        const auto& proc = processes_[p];
        const bool fanout = i >= clocked;
        const auto& output = store_.layout(m.output);
        if (proc.group != Group::Active || (proc.island == island) == fanout ||
            proc.island == UINT32_MAX || proc.clocked == fanout || boundWaits_[p].wait.count != 1 ||
            (output.domain != Domain::Two && output.domain != Domain::Four) ||
            store_.layout(m.input).domain != output.domain || output.width != m.width || !m.width ||
            m.width > 64 || store_.layout(m.input).width != m.width)
            return;
        const auto& list = subscriptions_[m.output.index()];
        const auto next = i == producer ? clocked : fanout ? i + 1 : members.size();
        const bool feeds = next < members.size();
        if (list.bound.size() != std::size_t(feeds) ||
            (feeds && (m.output != members[next].input ||
                       list.bound.front().process != members[next].process)))
            return;
        m.observationGeneration = list.observationGeneration;
    }
    auto& clock = clockDomain_.emplace(ClockDomain{});
    clock.entry = entry;
    clock.producer = producer;
    clock.island = island;
    clock.check = check;
    clock.ready = ready;
    clock.host = host;
    clock.inputs.resize(clocked);
    clock.records.resize(members.size());
    clock.members = std::move(members);
    region->counts.clockDomain = true;
}

// Prove the whole edge before publishing its first NBA. The actual queue
// still supplies each logical event, safe point and wait in reference order.
void Scheduler::beginClockEdge(ClockDomain& clock, const IslandBatch& pending,
                               FusionCounts& counts) {
    clock.count = clock.next = 0;
    if (clock.time != time_) {
        clock.time = time_;
        clock.single = true;
        if (reportFusion_) {
            ++counts.edgeSlots;
            ++counts.singleEntrySlots;
        }
    }
    const auto reject = [&](std::uint64_t& reason) {
        if (reportFusion_) {
            if (clock.single) --counts.singleEntrySlots;
            ++reason;
        }
        clock.single = false;
    };
    if (!clock.entry) return reject(counts.unsupportedFallbacks);
    if (ctx_.vpi().enabled() || ctx_.dump().glitches() || liveNbaEvents_ || !heldOf_.empty() ||
        !clocking_.empty() || !samplesByClock_.empty() || safePoint_.fn)
        return reject(counts.observerFallbacks);
    const auto n = static_cast<std::uint32_t>(clock.inputs.size());
    const auto total = static_cast<std::uint32_t>(clock.members.size());
    if (pending.phase || pending.dirty.size() != n || !clock.ready(clock.host) || raceOrder_ ||
        tracingRace() || wallTimeLimit_ || !lateChanges_.empty() || walking_ || draining_ ||
        waitingSlotNbas_ ||
        std::ranges::any_of(regions_, [](const auto& q) { return !q.empty(); }) ||
        (limits_.maxSlotEvents && limits_.maxSlotEvents - eventsThisSlot_ < total) ||
        (limits_.maxZeroDelay && movesThisSlot_ >= limits_.maxZeroDelay) ||
        (interruptFlag_ && *interruptFlag_))
        return reject(counts.schedulingFallbacks);
    if (waitOrder_ >= UINT64_MAX - total || !nextNbaIssue_ || nextNbaIssue_ > UINT64_MAX - n)
        return reject(counts.capacityFallbacks);

    std::array<DirtyMember, 64> order;
    std::ranges::copy(pending.dirty, order.begin());
    const auto sample = [&](SlotId s) {
        const auto* words = store_.element(s, 0);
        return kirima_clock_value_v2{words[0],
                                     store_.layout(s).domain == Domain::Four ? words[1] : 0};
    };
    // A settled direct chain changes at every level or at none. Check
    // this invariant before using a single change test for the chain.
    const auto old = sample(clock.members[n].input);
    for (std::uint32_t i = 0; i < total; ++i) {
        const auto& m = clock.members[i];
        const auto p = m.process.index(), s = m.output.index();
        const auto& proc = processes_[p];
        const auto& binding = boundWaits_[p];
        const auto& list = subscriptions_[s];
        if (list.observationGeneration != m.observationGeneration ||
            list.observationGeneration == UINT64_MAX || list.dynamicOrder ||
            !binding.sharedWithDynamic.empty() || !slotMonitors_[s].empty() || monitorSlot_[s])
            return reject(counts.observerFallbacks);
        if (!binding.order || proc.done || !proc.pending.empty() || proc.hasWaitResources() ||
            proc.gen >= UINT64_MAX - 2)
            return reject(counts.schedulingFallbacks);
        if (i >= n) {
            const auto out = sample(m.output);
            if (binding.generation != proc.gen || old.a != out.a || old.b != out.b)
                return reject(counts.schedulingFallbacks);
        } else {
            if (order.front().process != p || order.front().generation != proc.gen)
                return reject(counts.schedulingFallbacks);
            std::pop_heap(order.begin(), order.begin() + (n - i));
            clock.inputs[i] = sample(m.input);
        }
    }
    const auto value = clock.inputs[clock.producer];
    const auto expected = old.a != value.a || old.b != value.b ? total : n;
    kirima_clock_batch_v2 batch{
        interruptFlag_,       clock.inputs.data(), old, clock.records.data(), total, 0,
        KIRIMA_CLOCK_COMPLETE};
    clock.entry->evaluate(&batch);
    if (reportFusion_) ++counts.calls;
    if (batch.status == KIRIMA_CLOCK_OVERFLOW || batch.count > total)
        return reject(counts.capacityFallbacks);
    if (batch.status == KIRIMA_CLOCK_INTERRUPTED || (interruptFlag_ && *interruptFlag_))
        return reject(counts.schedulingFallbacks);
    // Validate the complete ordered trace, including the changed-only fan-out.
    for (std::uint32_t i = 0; i < std::max(expected, batch.count); ++i) {
        const auto& m = clock.members[i];
        const auto& r = clock.records[i];
        const auto input = i >= n ? value : clock.inputs[i];
        if (batch.status == KIRIMA_CLOCK_COMPLETE && i < batch.count && i < expected &&
            r.process == m.row && r.slot == m.output.index() && !r.lsb && r.width == m.width &&
            r.b == input.b && r.a == input.a)
            continue;
        if (clock.check) fail(mismatch(processes_[m.process.index()].island, m, time_, "trace"));
        return reject(counts.unsupportedFallbacks);
    }
    clock.count = expected;
}

void Scheduler::executeClockMember(ClockDomain& clock, ProcessId p) {
    auto& counts = fusionFor(clock.island)->counts;
    if (reportFusion_) ++counts.edgeEvals;
    if (clock.next >= clock.count) return executeMember(p);
    const auto& m = clock.members[clock.next];
    const auto& record = clock.records[clock.next++];
    if (m.process != p) return fail("clock-domain member order changed after admission");
    const bool comb = clock.next > clock.inputs.size();
    const bool four = store_.layout(m.output).domain == Domain::Four;
    if (reportFusion_) {
        ++counts.members;
        ++counts.singleEntryEvals;
    }
    if (clock.check) {
        const auto before = slotNbas_.size();
        executeMember(p);
        if (ending_) return;
        if (comb) {
            const auto* out = store_.element(m.output, 0);
            if (out[0] != record.a || (four && out[1] != record.b) || slotNbas_.size() != before)
                fail(mismatch(processes_[p.index()].island, m, time_, "fan-out"));
        } else if (slotNbas_.size() != before + 1 || slotNbas_.back().origin != p ||
                   slotNbas_.back().slot != m.output || slotNbas_.back().elem ||
                   slotNbas_.back().lsb ||
                   (slotNbas_.back().width && slotNbas_.back().width != m.width) ||
                   slotNbas_.back().words != (four ? 2U : 1U) ||
                   slotNbas_.back().sampled[0] != record.a ||
                   (four && slotNbas_.back().sampled[1] != record.b)) {
            fail(mismatch(clock.island, m, time_, "NBA"));
        }
        return;
    }
    processes_[p.index()].flushOnResume = false;
    const std::uint64_t words[]{record.a, record.b};
    if (comb)
        write({m.output}, words);
    else
        scheduleNba(p, {m.output}, words, 0);
    if (!ending_) rearmComb(p);
}

}  // namespace kirimasim::kernel
