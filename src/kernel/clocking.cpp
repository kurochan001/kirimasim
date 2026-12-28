// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <cstddef>
#include <new>
#include <stdexcept>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/entry_list.h"

namespace kirimasim::kernel {

ClockingError Scheduler::addClockingBlock(WaitItem clock, EventId event,
                                          std::span<const ClockingInput> inputs,
                                          std::span<const ClockingOutput> outputs,
                                          std::optional<ClockingCondition> condition) noexcept {
    const ClockingTrigger trigger{clock, condition};
    return addClockingBlock({&trigger, 1}, event, inputs, outputs);
}

ClockingError Scheduler::addClockingBlock(std::span<const ClockingTrigger> triggers, EventId event,
                                          std::span<const ClockingInput> inputs,
                                          std::span<const ClockingOutput> outputs) noexcept {
    // Registration belongs to setup, after static initialization, before run.
    const auto valid = [&](SlotBits at) {
        if (at.slot.index() >= store_.size()) return false;
        const auto& l = store_.layout(at.slot);
        const auto width = at.width == 0 ? l.width : at.width;
        return (l.domain == Domain::Two || l.domain == Domain::Four) && at.elem < l.elements &&
               at.lsb < l.width && width <= l.width - at.lsb && (at.width != 0 || at.lsb == 0);
    };
    if (clockingSealed_ || triggers.empty() || event.index() >= events_.size())
        return ClockingError::Invalid;
    for (const auto& [clock, condition] : triggers) {
        const auto& part = clock.part;
        if (condition &&
            (!condition->evaluator.read || condition->id >= condition->evaluator.count))
            return ClockingError::Invalid;
        if (clock.guard != nullptr || clock.guardFrame != nullptr || part.numElems > 1 ||
            !valid({part.slot, part.firstElem, part.lsb, part.width}) ||
            (part.numElems == 0 && store_.layout(part.slot).elements != 1) ||
            static_cast<unsigned>(clock.edge) > static_cast<unsigned>(Edge::Both))
            return ClockingError::Invalid;
    }
    const auto isClock = [&](SlotId slot) {
        return std::ranges::any_of(
            triggers, [&](const auto& trigger) { return trigger.clock.part.slot == slot; });
    };
    for (const auto& block : clocking_) {
        if (block.event == event) return ClockingError::Invalid;
        for (const auto& in : block.inputs)
            if (isClock(in.at.target.slot)) return ClockingError::Invalid;
    }
    for (const auto& trigger : triggers) {
        const auto slot = trigger.clock.part.slot;
        for (const auto& row : sampled_)
            if (row.current == slot || (row.history && row.history->holds(slot)))
                return ClockingError::Invalid;
    }
    const auto widthOf = [&](SlotBits at) {
        return at.width == 0 ? store_.layout(at.slot).width : at.width;
    };
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& in = inputs[i];
        if (!valid(in.target)) return ClockingError::Invalid;
        const auto& dst = store_.layout(in.target.slot);
        if (const auto& expr = in.expression) {
            if (!expr->read || expr->id >= expr->count || in.source.slot != kNone ||
                in.source.elem != 0 || in.source.lsb != 0 || in.source.width != 0)
                return ClockingError::Invalid;
        } else if (!valid(in.source) || store_.layout(in.source.slot).domain != dst.domain ||
                   widthOf(in.source) != widthOf(in.target)) {
            return ClockingError::Invalid;
        }
        if (in.target.elem != 0 || in.target.lsb != 0 || dst.elements != 1 ||
            widthOf(in.target) != dst.width || isClock(in.target.slot))
            return ClockingError::Invalid;
        for (std::size_t j = 0; j < inputs.size(); ++j)
            if ((i != j && inputs[j].target.slot == in.target.slot) ||
                inputs[j].source.slot == in.target.slot)
                return ClockingError::Invalid;
        for (const auto& block : clocking_) {
            if (block.anyTrigger(
                    [&](const auto& trigger) { return trigger.clock.part.slot == in.target.slot; }))
                return ClockingError::Invalid;
            for (const auto& other : block.inputs)
                if (other.at.target.slot == in.target.slot ||
                    other.at.source.slot == in.target.slot ||
                    other.at.target.slot == in.source.slot)
                    return ClockingError::Invalid;
        }
        for (const auto& row : sampled_) {
            if (row.source.slot == in.target.slot || row.current == in.target.slot ||
                row.current == in.source.slot ||
                (row.history &&
                 (row.history->holds(in.target.slot) || row.history->holds(in.source.slot) ||
                  row.history->watches(in.target.slot))))
                return ClockingError::Invalid;
        }
    }
    // A drive may change the clock itself (14.16). The underlying variable
    // is ordinary writable storage. Private samples remain read-only.
    for (const auto& out : outputs) {
        const auto& at = out.target;
        if (!valid(at) || at.elem != 0 || store_.layout(at.slot).elements != 1)
            return ClockingError::Invalid;
        for (const auto& in : inputs)
            if (in.target.slot == at.slot) return ClockingError::Invalid;
        for (const auto& block : clocking_)
            for (const auto& other : block.inputs)
                if (other.at.target.slot == at.slot) return ClockingError::Invalid;
        for (const auto& row : sampled_)
            if (row.current == at.slot || (row.history && row.history->holds(at.slot)))
                return ClockingError::Invalid;
    }
    try {
        auto* memory = ctx_.heap().memoryResource();
        ClockingState state{
            triggers.front(),
            std::pmr::vector<ClockingTrigger>(triggers.begin() + 1, triggers.end(), memory), event,
            std::pmr::vector<ClockingState::Input>(memory),
            std::pmr::vector<ClockingOutput>(outputs.begin(), outputs.end(), memory)};
        state.inputs.reserve(inputs.size());
        for (const auto& in : inputs) {
            std::pmr::vector<std::uint64_t> sample(memory);
            const auto stride = store_.layout(in.target.slot).domain == Domain::Four ? 2U : 1U;
            sample.resize(std::size_t{wordsFor(widthOf(in.target))} * stride);
            ClockingState::Input input{
                in, std::move(sample), std::pmr::vector<std::uint64_t>(memory),
                std::pmr::vector<std::pair<std::uint64_t, std::pmr::vector<std::uint64_t>>>(
                    memory)};
            state.inputs.push_back(std::move(input));
        }
        // Only the final move publishes registration; failures leave no watcher.
        clocking_.push_back(std::move(state));
        return ClockingError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
    return ClockingError::ResourceLimit;
}

void Scheduler::detachSampleConditions(void* owner) noexcept {
    const auto detach = [&](ClockingTrigger& trigger) {
        if (trigger.condition && trigger.condition->evaluator.user == owner)
            trigger.condition->evaluator = {};
    };
    for (auto& block : clocking_) {
        detach(block.first);
        for (auto& trigger : block.alternatives)
            detach(trigger);
    }
    for (auto& row : sampled_)
        if (row.history && row.history->evaluator.user == owner) row.history->evaluator = {};
}

ClockingError Scheduler::addSampledInput(SlotBits source, SlotId current,
                                         std::span<const std::uint64_t> initial,
                                         std::optional<SampleHistory> history, bool wholeArray,
                                         bool snapshotContainer) noexcept {
    if (clockingSealed_ || source.slot.index() >= store_.size() || current.index() >= store_.size())
        return ClockingError::Invalid;
    const auto& src = store_.layout(source.slot);
    const auto width = source.width == 0 ? src.width : source.width;
    if (wholeArray && (source.elem != 0 || source.lsb != 0 || source.width != 0))
        return ClockingError::Invalid;
    const auto elements = wholeArray ? src.elements : 1U;
    const auto target = [&](SlotId id) {
        if (id.index() >= store_.size() || id == source.slot) return false;
        const auto& dst = store_.layout(id);
        return dst.width == width && dst.domain == src.domain && dst.elements == elements;
    };
    if (snapshotContainer) {
        if (src.domain != Domain::Handle || wholeArray || src.elements != 1 || source.lsb ||
            source.width || source.elem)
            return ClockingError::Invalid;
    } else if (src.domain == Domain::Handle || (src.domain == Domain::Real && source.width != 0)) {
        return ClockingError::Invalid;
    }
    if (!target(current) || source.elem >= src.elements || source.lsb >= src.width ||
        width > src.width - source.lsb ||
        initial.size() != static_cast<std::size_t>(elements) * store_.layout(current).elemWords)
        return ClockingError::Invalid;
    const auto writes = [&](SlotId id) { return id == current || (history && history->holds(id)); };
    const auto collides = [&](SlotId dst) {
        return writes(dst) || dst == source.slot || (history && history->watches(dst));
    };
    if (history) {
        const auto invalid = [&](const auto& term) {
            if (term.conditions.size() > 2 ||
                std::ranges::any_of(term.conditions, [&](const auto id) {
                    return !history->evaluator.read || id >= history->evaluator.count;
                }))
                return true;
            if (const auto* event = std::get_if<EventId>(&term.clock))
                return event->index() >= events_.size() || events_[event->index()].managed;
            const auto* clock = std::get_if<WaitItem>(&term.clock);
            if (!clock) return true;
            const auto& part = clock->part;
            if (writes(part.slot) || clock->guard || clock->guardFrame ||
                static_cast<unsigned>(clock->edge) > static_cast<unsigned>(Edge::Both) ||
                part.slot.index() >= store_.size())
                return true;
            const auto& l = store_.layout(part.slot);
            return (l.domain != Domain::Two && l.domain != Domain::Four) || l.elements != 1 ||
                   part.firstElem != 0 || part.numElems > 1 || part.lsb >= l.width ||
                   (part.width == 0 ? part.lsb != 0 : part.width > l.width - part.lsb);
        };
        if (!target(history->previous) || history->previous == current ||
            history->anyTrigger(invalid))
            return ClockingError::Invalid;
        for (std::size_t i = 0; i < history->earlier.size(); ++i) {
            const auto id = history->earlier[i];
            if (!target(id) || id == current || id == history->previous ||
                std::ranges::find(history->earlier.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                                  history->earlier.end(), id) != history->earlier.end())
                return ClockingError::Invalid;
        }
    }
    for (const auto& row : sampled_) {
        if (writes(row.source.slot) || collides(row.current) ||
            (row.history && (row.history->anySlot(writes) || collides(row.history->previous) ||
                             std::ranges::any_of(row.history->earlier, collides))))
            return ClockingError::Invalid;
    }
    for (const auto& block : clocking_) {
        if (block.anyTrigger([&](const auto& trigger) { return writes(trigger.clock.part.slot); }))
            return ClockingError::Invalid;
        for (const auto& in : block.inputs)
            if (writes(in.at.source.slot) || collides(in.at.target.slot))
                return ClockingError::Invalid;
    }
    try {
        std::pmr::vector<std::uint64_t> scratch(initial.size(), 0, ctx_.heap().memoryResource());
        // Reserve all subscriptions before publishing the row. Repeated
        // terms on one source share a subscription.
        const auto subscribe = [&](const auto& operation) {
            if (!history) return;
            history->eachSource([&](const auto& binding) {
                if (const auto* item = std::get_if<WaitItem>(&binding))
                    operation(samplesByClock_, item->part.slot.index());
                else if (const auto* event = std::get_if<EventId>(&binding))
                    operation(samplesByEvent_, event->index());
            });
        };
        subscribe([](auto& table, std::uint32_t id) {
            if (table.size() <= id) table.resize(std::size_t{id} + 1);
            auto& watchers = table[id];
            reserveMore(watchers);
        });
        const auto index = sampled_.size();
        sampled_.push_back({source, current, history, std::move(scratch)});
        subscribe([&](auto& table, std::uint32_t id) {
            auto& watchers = table[id];
            if (watchers.empty() || watchers.back() != index) watchers.push_back(index);
        });
        std::ranges::copy(initial, store_.element(current, 0));
        if (history) {
            std::ranges::copy(initial, store_.element(history->previous, 0));
            for (const auto id : history->earlier)
                std::ranges::copy(initial, store_.element(id, 0));
        }
        return ClockingError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
    return ClockingError::ResourceLimit;
}

void Scheduler::prepareSampleChange(std::pmr::vector<LateChange>& changes, SlotId target,
                                    std::span<const std::uint64_t> value) {
    const auto& layout = store_.layout(target);
    for (std::uint32_t elem = 0; elem < layout.elements; ++elem) {
        const auto words = value.first(layout.elemWords);
        value = value.subspan(layout.elemWords);
        const auto* old = store_.element(target, elem);
        if (std::equal(words.begin(), words.end(), old)) continue;
        auto& change = changes.emplace_back();
        change.slot = target;
        change.elem = elem;
        change.width = layout.width;
        change.old.assign(old, old + words.size());
        change.now.assign(words.begin(), words.end());
    }
}

void Scheduler::publishSampleChanges(std::pmr::vector<LateChange>& changes, std::size_t writes) {
    reserveMore(lateChanges_, changes.size());
    for (const auto& change : changes)
        std::ranges::copy(change.now, store_.element(change.slot, change.elem));
    counters_.increment(cWrites_, writes);
    counters_.increment(cChanges_, changes.size());
    if (tracingRace())
        for (const auto& change : changes)
            observeRaceSlot(change.slot, change.elem);
    if (ctx_.dump().glitches())
        for (const auto& change : changes)
            ctx_.dump().changed(change.slot, time_);
    const auto savedWalking = walking_;
    const auto savedDraining = draining_;
    beginWalk();
    for (auto& change : changes)
        lateChanges_.push_back(std::move(change));
    try {
        endWalk();
    } catch (...) {
        walking_ = savedWalking;
        draining_ = savedDraining;
        if (savedWalking == 0 && !savedDraining) lateChanges_.clear();
        throw;
    }
}

// The value of a source that is no container, as it is now, into the row's
// scratch.
void Scheduler::readSample(SampleState& row) {
    const auto& layout = store_.layout(row.current);
    if (layout.elements > 1) {
        // Whole arrays occupy consecutive words in declaration order.
        std::copy_n(store_.element(row.source.slot, 0), row.scratch.size(), row.scratch.data());
        return;
    }
    const auto stride = store_.layout(row.source.slot).domain == Domain::Four ? 2U : 1U;
    for (unsigned plane = 0; plane < stride; ++plane)
        copyBits(row.scratch.data() + plane, stride, 0,
                 store_.element(row.source.slot, row.source.elem) + plane, stride, row.source.lsb,
                 layout.width);
}

void Scheduler::sampleInputs() {
    if (sampledTime_ == time_) return;
    sampledTime_ = time_;
    // Prepare all new values and notices before publishing any one of them.
    // Snapshot destinations are private; a qualifying edge only marks the
    // current sample for promotion on the next distinct simulation time.
    try {
        std::pmr::vector<LateChange> changes(ctx_.heap().memoryResource());
        std::size_t writes = 0;
        for (auto& row : sampled_) {
            const auto& layout = store_.layout(row.current);
            writes += layout.elements;
            if (row.ticked && row.history) {
                // Shift the history by one event; every value is read before
                // any is published.
                const auto& history = *row.history;
                const auto& earlier = history.earlier;
                for (auto i = earlier.size(); i-- > 0;) {
                    writes += layout.elements;
                    prepareSampleChange(
                        changes, earlier[i],
                        {store_.element(i == 0 ? history.previous : earlier[i - 1], 0),
                         row.scratch.size()});
                }
                writes += layout.elements;
                prepareSampleChange(changes, history.previous,
                                    {store_.element(row.current, 0), row.scratch.size()});
            }
            if (layout.domain == Domain::Handle) {
                // Values promoted into history are already private. Only
                // the live source can be mutated later in this time slot.
                const auto value = ctx_.heap().snapshot({*store_.element(row.source.slot, 0)});
                if (!value) {
                    if (value.status.error == HeapError::ResourceLimit)
                        resourceLimit();
                    else
                        requestEnd(EndReason::Internal, 1);
                    return;
                }
                row.scratch[0] = value.value.bits;
            } else {
                readSample(row);
            }
            prepareSampleChange(changes, row.current, row.scratch);
            row.ticked = false;
        }
        publishSampleChanges(changes, writes);
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        resourceLimit();
    }
}

bool Scheduler::hasClocking(SlotId slot) const noexcept {
    for (const auto& block : clocking_)
        if (block.anyTrigger([&](const auto& trigger) { return trigger.clock.part.slot == slot; }))
            return true;
    return slot.index() < samplesByClock_.size() && !samplesByClock_[slot.index()].empty();
}

bool Scheduler::readClockingInput(ClockingState::Input& in) {
    if (const auto& expr = in.at.expression) {
        if (expr->read(expr->user, expr->id, in.sample)) return true;
        if (!ending_) fail("clocking input evaluation failed");
        return false;
    }
    const auto& src = in.at.source;
    const auto& l = store_.layout(src.slot);
    const auto width = src.width == 0 ? l.width : src.width;
    const unsigned stride = l.domain == Domain::Four ? 2U : 1U;
    for (unsigned plane = 0; plane < stride; ++plane)
        copyBits(in.sample.data() + plane, stride, 0, store_.element(src.slot, src.elem) + plane,
                 stride, src.lsb, width);
    return true;
}

void Scheduler::sampleClocking() noexcept {
    if (clocking_.empty() || (clockingSampled_ && clockingSampleTime_ == time_)) return;
    clockingSampled_ = true;
    clockingSampleTime_ = time_;
    try {
        for (auto& block : clocking_)
            for (auto& in : block.inputs) {
                if (in.at.skew && *in.at.skew == 0) continue;  // Only at publication.
                if (!readClockingInput(in)) return;
                const auto d = in.at.skew.value_or(0);  // None: #1step.
                if (d == 0) continue;
                // An input of d ticks: before the first time slot the
                // sample is the value after static initialization, and
                // afterwards the value at the end of the previous time step
                // (SCHEDULER_SPEC, "Approved clocking blocks (2026-12-05)").
                if (!clockingSlotSeen_) {
                    in.initial.assign(in.sample.begin(), in.sample.end());
                    continue;
                }
                const auto& latest = in.history.empty() ? in.initial : in.history.back().second;
                if (!std::ranges::equal(latest, in.sample))
                    in.history.emplace_back(
                        clockingLastSlot_,
                        std::pmr::vector<std::uint64_t>(in.sample.begin(), in.sample.end(),
                                                        ctx_.heap().memoryResource()));
                // Events from now on look back to time_ - d at the earliest.
                if (time_ >= d) {
                    std::size_t keep = 0;
                    while (keep + 1 < in.history.size() && in.history[keep + 1].first <= time_ - d)
                        ++keep;
                    if (keep > 0 && in.history[keep].first <= time_ - d)
                        in.history.erase(in.history.begin(),
                                         in.history.begin() + static_cast<std::ptrdiff_t>(keep));
                }
            }
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        resourceLimit();
    }
    clockingSlotSeen_ = true;
    clockingLastSlot_ = time_;
}

void Scheduler::publishClocking(std::uint32_t id) noexcept {
    const auto savedWalking = walking_;
    const auto savedDraining = draining_;
    const auto limited = [&]() noexcept {
        walking_ = savedWalking;
        draining_ = savedDraining;
        if (savedWalking == 0 && !savedDraining) lateChanges_.clear();
        resourceLimit();
    };
    try {
        ensureSlotTables();
        auto& block = clocking_[id];
        // The event is counted when it is published (SCHEDULER_SPEC,
        // "Approved clocking blocks (2026-12-05)").
        ++block.count;
        block.last = time_;
        std::pmr::vector<LateChange> notices(ctx_.heap().memoryResource());
        notices.reserve(block.inputs.size());
        // Prepare every notification before any destination changes.
        for (auto& in : block.inputs) {
            if (in.at.skew && *in.at.skew == 0) {
                // #0: the value of the source now.
                if (!readClockingInput(in)) return;
            } else if (in.at.skew) {
                // #d: the value at the end of the latest time step at or
                // before d ticks ago, or after static initialization.
                const auto d = *in.at.skew;
                const std::pmr::vector<std::uint64_t>* value = &in.initial;
                if (time_ >= d)
                    for (const auto& [when, words] : in.history)
                        if (when <= time_ - d) value = &words;
                if (value->size() == in.sample.size()) std::ranges::copy(*value, in.sample.begin());
            }
            prepareSampleChange(notices, in.at.target.slot, in.sample);
        }
        publishSampleChanges(notices, block.inputs.size());
        // Drives that mature at this event, in the order they executed.
        for (auto& pending : clockingPending_)
            if (pending.block == id && pending.matures == block.count) {
                matureClocking(pending.block, pending.output, std::move(pending.bits));
                pending.block = UINT32_MAX;
            }
        std::erase_if(clockingPending_,
                      [](const ClockingPending& p) { return p.block == UINT32_MAX; });
        if (!ending_) trigger(block.event);
        return;
    } catch (const std::bad_alloc&) {
        limited();
    } catch (const std::length_error&) {
        limited();
    }
}

ClockingError Scheduler::driveClocking(std::uint32_t block, std::uint32_t output,
                                       std::uint32_t position, std::uint32_t width,
                                       std::span<const W4> value, std::uint64_t cycles) noexcept {
    if (block >= clocking_.size() || output >= clocking_[block].outputs.size() || width == 0 ||
        value.size() < wordsFor(width))
        return ClockingError::Invalid;
    auto& b = clocking_[block];
    const auto& target = b.outputs[output].target;
    const auto& l = store_.layout(target.slot);
    const auto bits = target.width == 0 ? l.width : target.width;
    // Bits past the output are dropped, as for a write of a select.
    if (position >= bits) return ClockingError::None;
    width = std::min(width, bits - position);
    try {
        const unsigned stride = l.domain == Domain::Four ? 2U : 1U;
        ClockingBits drive{++clockingOrder_, position, width,
                           std::pmr::vector<std::uint64_t>(std::size_t{wordsFor(width)} * stride,
                                                           ctx_.heap().memoryResource())};
        for (std::uint32_t w = 0; w < wordsFor(width); ++w) {
            drive.value[std::size_t{w} * stride] = value[w].a;
            if (stride == 2) drive.value[std::size_t{w} * 2 + 1] = value[w].b;
        }
        // A drive coincident with its event (the block's event has occurred
        // in this time step) matures at event k + n, any other at event
        // k + max(n, 1) (SCHEDULER_SPEC, "Approved clocking blocks
        // (2026-12-05)"; IEEE 1800-2023 14.16).
        const auto k = b.count;
        const bool coincident = k > 0 && b.last == time_;
        const auto n = coincident ? cycles : std::max<std::uint64_t>(cycles, 1);
        const auto matures = n > UINT64_MAX - k ? UINT64_MAX : k + n;
        if (matures == k)
            matureClocking(block, output, std::move(drive));
        else
            clockingPending_.push_back({block, output, matures, std::move(drive)});
        return ClockingError::None;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        resourceLimit();
    }
    return ClockingError::ResourceLimit;
}

void Scheduler::matureClocking(std::uint32_t block, std::uint32_t output, ClockingBits bits) {
    // The update comes in the Re-NBA region of this time step plus the
    // output skew; drives of one output due in the same region merge.
    const auto skew = clocking_[block].outputs[output].skew;
    if (skew > UINT64_MAX - time_) {
        overflow_ = true;
        return;
    }
    const auto due = time_ + skew;
    for (auto& u : clockingUpdates_)
        if (u.open && u.block == block && u.output == output && u.time == due) {
            u.drives.push_back(std::move(bits));
            return;
        }
    std::uint32_t index = 0;
    while (index < clockingUpdates_.size() && clockingUpdates_[index].open)
        ++index;
    if (index == clockingUpdates_.size())
        clockingUpdates_.emplace_back(ctx_.heap().memoryResource());
    auto& u = clockingUpdates_[index];
    u.block = block;
    u.output = output;
    u.time = due;
    u.open = true;
    u.drives.clear();
    u.drives.push_back(std::move(bits));
    schedule(Region::ReNba, {Kind::ClockingDrive, Region::ReNba, index}, skew);
}

void Scheduler::applyClocking(std::uint32_t update) noexcept {
    if (update >= clockingUpdates_.size() || !clockingUpdates_[update].open) return;
    auto& u = clockingUpdates_[update];
    u.open = false;
    const auto& target = clocking_[u.block].outputs[u.output].target;
    const auto& l = store_.layout(target.slot);
    const auto width = target.width == 0 ? l.width : target.width;
    const unsigned stride = l.domain == Domain::Four ? 2U : 1U;
    try {
        // The target's bits now, with each drive's bits over them in the
        // order the drives executed; the target changes once (14.16.2).
        std::pmr::vector<std::uint64_t> now(std::size_t{wordsFor(width)} * stride,
                                            ctx_.heap().memoryResource());
        for (unsigned plane = 0; plane < stride; ++plane)
            copyBits(now.data() + plane, stride, 0,
                     store_.element(target.slot, target.elem) + plane, stride, target.lsb, width);
        std::ranges::stable_sort(u.drives, {}, &ClockingBits::order);
        for (const auto& d : u.drives)
            for (unsigned plane = 0; plane < stride; ++plane)
                copyBits(now.data() + plane, stride, d.position, d.value.data() + plane, stride, 0,
                         d.width);
        u.drives.clear();
        static_cast<void>(write({target.slot, target.elem, target.lsb, width}, now.data()));
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        resourceLimit();
    }
}

}  // namespace kirimasim::kernel
