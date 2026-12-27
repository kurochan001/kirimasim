// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Owned delayed-readiness payloads and common NBA issue ordering.
// Approved event-NBA contract, scheduler items 4/5 and payload lifetime.
#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <new>
#include <stdexcept>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"

namespace kirimasim::kernel {

bool Scheduler::liveNba(NbaTicket ticket, NbaState state) const noexcept {
    return ticket.index < capturedNbas_.size() && ticket.serial != 0 &&
           capturedNbas_[ticket.index].serial == ticket.serial &&
           capturedNbas_[ticket.index].state == state;
}

NbaCapture Scheduler::captureNba(ProcessId origin, std::span<const NbaWrite> writes) noexcept {
    if (ending_ || runningFinal_) return {{}, NbaError::InvalidPhase};
    if (origin.index() >= processes_.size() || processes_[origin.index()].fn == nullptr)
        return {{}, NbaError::InvalidOrigin};
    if (nextNbaIssue_ == UINT64_MAX) {
        resourceLimit();
        return {{}, NbaError::ResourceLimit};
    }
    for (const auto& write : writes) {
        const auto at = write.target;
        if (write.event) {
            if (at.slot != kNone || at.elem != 0 || at.lsb != 0 || at.width != 0 ||
                write.character || write.property)
                return {{}, NbaError::InvalidTarget};
            if (!write.value.empty()) return {{}, NbaError::InvalidValue};
            continue;
        }
        if (write.property) {
            const auto& prop = *write.property;
            if (at.slot != kNone || at.elem != 0 || write.character || !prop.width ||
                (at.width == 0 && at.lsb != 0) || at.width > prop.width ||
                at.lsb > prop.width - at.width)
                return {{}, NbaError::InvalidTarget};
            if (!write.value.empty() ||
                prop.value.size() != wordsFor(at.width ? at.width : prop.width))
                return {{}, NbaError::InvalidValue};
            continue;
        }
        if (at.slot.index() >= store_.size() || ctx_.strengths().registered(at.slot))
            return {{}, NbaError::InvalidTarget};
        const auto& layout = store_.layout(at.slot);
        if (write.character) {
            // A whole string element; the byte is written when it applies.
            if (layout.domain != Domain::Handle || at.elem >= layout.elements || at.lsb != 0 ||
                at.width != 0)
                return {{}, NbaError::InvalidTarget};
            if (!write.value.empty()) return {{}, NbaError::InvalidValue};
            continue;
        }
        const auto width = at.width == 0 ? layout.width : at.width;
        const auto lsb = at.width == 0 ? 0 : at.lsb;
        if (at.elem >= layout.elements || width > layout.width || lsb > layout.width - width)
            return {{}, NbaError::InvalidTarget};
        const bool scalar = layout.domain == Domain::Real || layout.domain == Domain::Handle;
        if (scalar && (lsb != 0 || width != layout.width)) return {{}, NbaError::InvalidTarget};
        const auto words = scalar ? 1 : wordsFor(width) * (layout.domain == Domain::Four ? 2 : 1);
        if (write.value.size() != words) return {{}, NbaError::InvalidValue};
    }
    try {
        begin();
        // Stage every allocation before the record/issue/counters are published.
        CapturedNba staged(ctx_.heap().memoryResource());
        staged.fields.reserve(writes.size());
        std::uint64_t triggers = 0;
        for (const auto& write : writes) {
            if (write.event) {
                auto bound = bindEventValue(*write.event);
                if (!bound)
                    return {{},
                            bound.error == ManagedEventError::ResourceLimit
                                ? NbaError::ResourceLimit
                                : NbaError::InvalidValue};
                if (staged.events.size() >= kNone) throw std::bad_alloc{};
                const auto index = static_cast<std::uint32_t>(staged.events.size());
                usedEventValues_ = usedEventValues_ || bound.value.pin.token().bits != 0;
                staged.events.push_back(std::move(bound.value));
                staged.fields.push_back({write.target, 0, 0, {}, kNone, index});
                ++triggers;
                continue;
            }
            if (write.property) {
                const auto& prop = *write.property;
                const auto target = ctx_.heap().nbaProperty(prop.field, prop.first, prop.width,
                                                            prop.fourState, prop.handle);
                if (!target) return {{}, NbaError::InvalidTarget};
                auto owner = ctx_.heap().pinObject(target.value.object);
                if (!owner) return {{}, NbaError::ResourceLimit};
                if (staged.properties.size() >= kNone) throw std::bad_alloc{};
                const auto index = static_cast<std::uint32_t>(staged.properties.size());
                staged.properties.push_back(
                    {std::move(owner.value),
                     target.value,
                     {prop.value.begin(), prop.value.end(), ctx_.heap().memoryResource()},
                     prop.handle});
                staged.fields.push_back({write.target, 0, 0, {}, index});
                continue;
            }
            staged.fields.push_back({write.target, staged.value.size(),
                                     static_cast<std::uint32_t>(write.value.size()),
                                     write.character});
            staged.value.insert(staged.value.end(), write.value.begin(), write.value.end());
        }
        std::uint32_t index = freeCapturedNba_;
        if (index == kNone) {
            if (capturedNbas_.size() >= kNone) throw std::bad_alloc{};
            index = static_cast<std::uint32_t>(capturedNbas_.size());
            capturedNbas_.emplace_back(ctx_.heap().memoryResource());
        } else {
            freeCapturedNba_ = capturedNbas_[index].next;
        }
        auto& record = capturedNbas_[index];
        const auto serial = record.serial + 1;
        record.serial = serial;
        record.group = processes_[origin.index()].group;
        record.origin = origin;
        record.issue = detail::takeNbaIssue(nextNbaIssue_);
        record.control = kNone;
        record.fields.swap(staged.fields);
        record.value.swap(staged.value);
        record.properties.swap(staged.properties);
        record.events.swap(staged.events);
        record.state = NbaState::Waiting;
        for (std::size_t i = triggers; i < writes.size(); ++i)
            counters_.increment(cNbaScheduled_);
        return {{index, serial}, NbaError::None};
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
    return {{}, NbaError::ResourceLimit};
}

// Fresh ordinary issues append in O(1), preserving their existing ordering.
// Only an older capture needs to find its unexecuted suffix. Some NBA events
// may already have moved into Active/Reactive when a callback makes it ready.
void Scheduler::enqueueNba(Region region, Event event, std::uint64_t issue) {
    event.origin = region;
    if (issue != nextNbaIssue_ - 1) {
        const auto after = [&](const Event& pending) {
            if (pending.origin != region) return false;
            if (pending.kind == Kind::Nba) return pending.gen > issue;
            if (pending.kind != Kind::NbaCaptured ||
                !liveNba({pending.id, pending.gen}, NbaState::Ready))
                return false;
            return capturedNbas_[pending.id].issue > issue;
        };
        auto& running =
            regions_[static_cast<int>(region == Region::Nba ? Region::Active : Region::Reactive)];
        const auto first = std::find_if(running.begin(), running.end(), after);
        if (first != running.end()) {
            running.insert(first, event);
            return;
        }
        auto& queued = regions_[static_cast<int>(region)];
        queued.insert(std::find_if(queued.begin(), queued.end(), after), event);
        occupiedRegions_ |= regionBit(region);
        return;
    }
    enqueueRegion(region, event);
}

NbaError Scheduler::readyNba(NbaTicket ticket, std::uint64_t delay) noexcept {
    if (!liveNba(ticket, NbaState::Waiting)) return NbaError::InvalidTicket;
    if (capturedNbas_[ticket.index].control != kNone) return NbaError::InvalidTicket;
    if (ending_ || runningFinal_) return NbaError::InvalidPhase;
    if (delay > UINT64_MAX - time_) return NbaError::InvalidValue;
    if (capturedNbas_[ticket.index].fields.empty()) {
        releaseCapturedNba(ticket.index);
        return NbaError::None;
    }
    const auto group = capturedNbas_[ticket.index].group;
    const auto issue = capturedNbas_[ticket.index].issue;
    const auto region = group == Group::Active ? Region::Nba : Region::ReNba;
    try {
        const Event event{Kind::NbaCaptured, region, ticket.index, ticket.serial};
        if (delay) {
            // Already due at the start of a later time slot, like NbaDelayed.
            // An older event control becoming ready there cannot overtake it.
            schedule(region, event, delay);
            capturedNbas_[ticket.index].issue = 0;
        } else {
            enqueueNba(region, event, issue);
        }
        capturedNbas_[ticket.index].due = time_ + delay;
        capturedNbas_[ticket.index].state = NbaState::Ready;
        return NbaError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
    return NbaError::ResourceLimit;
}

void Scheduler::releaseCapturedNba(std::uint32_t index) noexcept {
    auto& record = capturedNbas_[index];
    // Free payload storage without allocating, even when its high-water size
    // was large. Only the reusable small descriptor/generation row remains.
    CapturedNba empty(ctx_.heap().memoryResource());
    record.fields.swap(empty.fields);
    record.value.swap(empty.value);
    record.properties.swap(empty.properties);
    record.events.swap(empty.events);
    record.state = NbaState::Free;
    if (record.serial != UINT64_MAX) {
        record.next = freeCapturedNba_;
        freeCapturedNba_ = index;
    }
}

NbaError Scheduler::discardNba(NbaTicket ticket) noexcept {
    if (!liveNba(ticket, NbaState::Waiting)) return NbaError::InvalidTicket;
    if (capturedNbas_[ticket.index].control != kNone) return NbaError::InvalidTicket;
    releaseCapturedNba(ticket.index);
    return NbaError::None;
}

void Scheduler::cancelCapturedNbas() noexcept {
    for (std::uint32_t i = 0; i < capturedNbas_.size(); ++i)
        if (capturedNbas_[i].state != NbaState::Free) releaseCapturedNba(i);
}

void Scheduler::deliverCapturedNba(NbaTicket ticket) {
    if (!liveNba(ticket, NbaState::Ready)) return;
    capturedNbas_[ticket.index].state = NbaState::Executing;
    const auto count = capturedNbas_[ticket.index].fields.size();
    // The fields are the writes of one assignment (SCHEDULER_SPEC.md 9.5).
    const bool joined = count > 1;
    if (joined) beginWrites();
    for (std::size_t i = 0; i < count && !ending_; ++i) {
        // write consumes the input before invoking callbacks. They can grow
        // the record table; reacquire by stable ticket for the next field.
        const auto field = capturedNbas_[ticket.index].fields[i];
        if (field.event != kNone) {
            // This local pin survives the trigger and its callbacks.
            const auto binding = std::move(capturedNbas_[ticket.index].events[field.event]);
            const auto error = triggerValue(binding.value);
            if (error == ManagedEventError::ResourceLimit)
                outOfMemory();
            else if (error != ManagedEventError::None)
                runtimeError("invalid captured event");
            continue;
        }
        if (field.property != kNone) {
            const auto& prop = capturedNbas_[ticket.index].properties[field.property];
            const auto at = field.target;
            const auto error =
                at.width ? ctx_.heap().writeObject(ObjectBitRef{prop.target, at.lsb, at.width},
                                                   prop.value)
                         : ctx_.heap().writeObject(prop.target, prop.value);
            if (error == ObjectError::ResourceLimit)
                outOfMemory();
            else if (error != ObjectError::None)
                runtimeError("invalid captured object property");
            else
                flushHeapChanges();
            continue;
        }
        if (field.character) {
            writeStringChar(field.target.slot, field.target.elem, field.character->index,
                            field.character->byte);
            continue;
        }
        const auto* value = capturedNbas_[ticket.index].value.data() + field.offset;
        write(field.target, value);
    }
    if (joined) endWrites();
    releaseCapturedNba(ticket.index);
}

NbaStorageStats Scheduler::nbaStorageStats() const noexcept {
    NbaStorageStats stats;
    stats.records = capturedNbas_.size();
    for (const auto& record : capturedNbas_) {
        stats.live += record.state != NbaState::Free ? 1 : 0;
        stats.ready += record.state == NbaState::Ready && record.due <= time_ ? 1 : 0;
    }
    return stats;
}
}  // namespace kirimasim::kernel
