// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The timing checks of 31.3 and 31.4 (P6 M3). The rule of every check is
// here, in one place for both tiers: changes of the terminals are recorded
// when they are committed (captureTimingChecks) and evaluated in the
// Pre-Postponed region of the same time slot (runTimingChecks), where the
// conditions are read and the notifiers written (UNSPECIFIED_BEHAVIOR.md O8
// to O11, docs/notes/p6-timing-checks-proposal.md).

#include <algorithm>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/timing_check.h"

namespace kirimasim::kernel {
namespace {
bool validEvent(const TimingCheckEventSpec& e, const Store& store) {
    if (e.terminal.slot.index() >= store.size() || e.terminal.width == 0 || e.edges > 63)
        return false;
    const auto& layout = store.layout(e.terminal.slot);
    if (layout.domain != Domain::Four || e.terminal.elem >= layout.elements ||
        e.terminal.lsb > layout.width || e.terminal.width > layout.width - e.terminal.lsb)
        return false;
    return e.condition == kNoTimingCondition ? e.enable == 0 : e.enable != 0 && e.enable < 16;
}

unsigned bitOf(const std::uint64_t* words, std::uint32_t bit) {
    const auto word = std::size_t{2} * (bit / 64);
    return logicOf(((words[word] >> (bit % 64)) & 1U) != 0,
                   ((words[word + 1] >> (bit % 64)) & 1U) != 0);
}

bool rangeChanged(const std::uint64_t* old, const std::uint64_t* now, std::uint32_t lsb,
                  std::uint32_t width) {
    for (std::uint32_t bit = lsb; bit < lsb + width;) {
        const auto word = std::size_t{2} * (bit / 64);
        const auto shift = bit % 64;
        const auto count = std::min<std::uint32_t>(64 - shift, lsb + width - bit);
        const auto mask = (count == 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << count) - 1))
                          << shift;
        if (((old[word] ^ now[word]) & mask) != 0 || ((old[word + 1] ^ now[word + 1]) & mask) != 0)
            return true;
        bit += count;
    }
    return false;
}

std::uint64_t saturatingAdd(std::uint64_t a, std::int64_t b) {
    if (b <= 0) return a;
    const auto u = static_cast<std::uint64_t>(b);
    return u > UINT64_MAX - a ? UINT64_MAX : a + u;
}
}  // namespace

/// The latest event of a role before the current time slot.
bool Scheduler::timingLatestBefore(const TimingRole& role, std::uint64_t now,
                                   std::uint64_t& at) noexcept {
    if (role.hasLast && role.last < now) {
        at = role.last;
        return true;
    }
    if (role.hasLast && role.hasPrev) {
        at = role.prev;
        return true;
    }
    return false;
}

void Scheduler::timingStamp(TimingRole& role, std::uint64_t now) noexcept {
    if (role.hasLast && role.last == now) return;
    role.prev = role.last;
    role.hasPrev = role.hasLast;
    role.last = now;
    role.hasLast = true;
    role.unreported = false;
}

bool Scheduler::configureTimingChecks(std::span<const TimingCheckSpec> checks,
                                      ModulePathEvaluator evaluator,
                                      TimingViolationHook hook) noexcept {
    if (begun_ || !timingChecks_.empty() || checks.empty() || checks.size() >= UINT32_MAX / 2)
        return false;
    try {
        const auto memory = ctx_.heap().memoryResource();
        std::pmr::vector<TimingCheckState> staged(memory);
        std::pmr::vector<PathSpan> sources(store_.size(), PathSpan{}, memory);
        std::pmr::vector<std::uint32_t> order(memory);
        staged.reserve(checks.size());
        for (const auto& spec : checks) {
            const bool single =
                spec.kind == TimingCheckKind::Width || spec.kind == TimingCheckKind::Period;
            if (spec.kind > TimingCheckKind::NoChange || !validEvent(spec.reference, store_) ||
                (!single && !validEvent(spec.data, store_)))
                return false;
            const auto conditionOk = [&](std::uint32_t id, std::uint8_t enable) {
                return id == kNoTimingCondition
                           ? enable == 0
                           : evaluator.read != nullptr && id < evaluator.count && enable != 0 &&
                                 enable <= 15;
            };
            const bool combined =
                spec.kind == TimingCheckKind::SetupHold || spec.kind == TimingCheckKind::RecRem;
            if (!conditionOk(spec.reference.condition, spec.reference.enable) ||
                (!single && !conditionOk(spec.data.condition, spec.data.enable)) ||
                !conditionOk(spec.timestampCondition, spec.timestampEnable) ||
                !conditionOk(spec.timecheckCondition, spec.timecheckEnable) ||
                (!combined && (spec.timestampCondition != kNoTimingCondition ||
                               spec.timecheckCondition != kNoTimingCondition)))
                return false;
            if (spec.hasNotifier) {
                const auto& n = spec.notifier;
                if (n.slot.index() >= store_.size() || n.width != 1) return false;
                const auto& layout = store_.layout(n.slot);
                if ((layout.domain != Domain::Four && layout.domain != Domain::Two) ||
                    n.elem >= layout.elements || n.lsb >= layout.width)
                    return false;
            }
            const bool skew = spec.kind == TimingCheckKind::Skew ||
                              spec.kind == TimingCheckKind::TimeSkew ||
                              spec.kind == TimingCheckKind::FullSkew;
            if (spec.referenceDelay > static_cast<std::uint64_t>(INT64_MAX) ||
                spec.dataDelay > static_cast<std::uint64_t>(INT64_MAX) ||
                (skew && (spec.referenceDelay != 0 || spec.dataDelay != 0)) ||
                (single && spec.referenceDelay != spec.dataDelay))
                return false;
            TimingCheckState state;
            state.spec = spec;
            staged.push_back(state);
            ++sources[spec.reference.terminal.slot.index()].count;
            if (!single) ++sources[spec.data.terminal.slot.index()].count;
        }
        std::uint32_t first = 0;
        for (auto& span : sources) {
            span.first = first;
            first += span.count;
            span.count = 0;
        }
        order.resize(first);
        for (std::uint32_t i = 0; i < staged.size(); ++i) {
            const auto& spec = staged[i].spec;
            auto& r = sources[spec.reference.terminal.slot.index()];
            order[r.first + r.count++] = i * 2;
            if (spec.kind == TimingCheckKind::Width || spec.kind == TimingCheckKind::Period)
                continue;
            auto& d = sources[spec.data.terminal.slot.index()];
            order[d.first + d.count++] = i * 2 + 1;
        }
        std::pmr::vector<TimingEvent> pending(memory);
        timingChecks_.swap(staged);
        timingSources_.swap(sources);
        timingSourceOrder_.swap(order);
        timingPending_.swap(pending);
        timingEvaluator_ = evaluator;
        timingHook_ = hook;
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}

void Scheduler::detachTimingChecks(void* owner) noexcept {
    if (timingEvaluator_.user == owner) timingEvaluator_ = {};
    if (timingHook_.frame == owner) timingHook_ = {};
}

void Scheduler::captureTimingChecks(SlotId slot, std::uint32_t elem, std::uint32_t lsb,
                                    std::uint32_t width, const std::uint64_t* old,
                                    const std::uint64_t* now) noexcept {
    if (slot.index() >= timingSources_.size()) return;
    const auto span = timingSources_[slot.index()];
    for (std::uint32_t i = 0; i < span.count; ++i) {
        const auto entry = timingSourceOrder_[span.first + i];
        const auto& check = timingChecks_[entry / 2];
        const bool reference = entry % 2 == 0;
        const auto& event = reference ? check.spec.reference : check.spec.data;
        const auto& at = event.terminal;
        if (at.elem != elem) continue;
        if (width != 0 && (at.lsb >= lsb + width || lsb >= at.lsb + at.width)) continue;
        if (!rangeChanged(old, now, at.lsb, at.width)) continue;
        const auto transition = timingTransition(bitOf(old, at.lsb), bitOf(now, at.lsb));
        // $width and $nochange also see the opposite edge of their reference.
        auto edges = event.edges;
        if (reference && (check.spec.kind == TimingCheckKind::Width ||
                          check.spec.kind == TimingCheckKind::NoChange))
            edges |= reversedTimingEdges(edges);
        if (edges != 0 && (edges & transition) == 0) continue;
        try {
            timingPending_.push_back({entry / 2, reference, transition});
        } catch (const std::bad_alloc&) {
            outOfMemory();
            return;
        } catch (const std::length_error&) {
            outOfMemory();
            return;
        }
    }
}

void Scheduler::runTimingChecks() noexcept {
    // Notifier writes wake processes as a VPI write with no delay does.
    struct Restore {
        Group& group;
        Group saved;
        ~Restore() { group = saved; }
    } restore{evaluationGroup_, evaluationGroup_};
    evaluationGroup_ = Group::Active;
    try {
        auto batch = std::pmr::vector<TimingEvent>(ctx_.heap().memoryResource());
        batch.swap(timingPending_);
        // Within one pass, reference events come before data events, each
        // in the order of commit (O8): a timestamp of the same time counts
        // as the tables of 31.3 say, whichever change was committed first.
        std::ranges::stable_sort(batch, [](const TimingEvent& a, const TimingEvent& b) {
            return a.reference && !b.reference;
        });
        // Conditions are read once in a pass, on settled values (O8).
        std::pmr::vector<std::pair<std::uint32_t, unsigned>> read(ctx_.heap().memoryResource());
        const auto enabled = [&](std::uint32_t condition,
                                 std::uint8_t enable) -> std::optional<bool> {
            if (condition == kNoTimingCondition) return true;
            for (const auto& [id, value] : read)
                if (id == condition) return ((enable >> value) & 1U) != 0;
            W4 value{};
            if (timingEvaluator_.read == nullptr ||
                !timingEvaluator_.read(timingEvaluator_.user, condition, value))
                return std::nullopt;
            const auto logic = logicOf((value.a & 1U) != 0, (value.b & 1U) != 0);
            read.emplace_back(condition, logic);
            return ((enable >> logic) & 1U) != 0;
        };
        for (const auto& event : batch) {
            if (ending_) return;
            const auto& spec = timingChecks_[event.check].spec;
            const auto& own = event.reference ? spec.reference : spec.data;
            // The event enabled as a timestamp and as a timecheck: they
            // differ only by the conditions of 31.9.2.
            const auto on = enabled(own.condition, own.enable);
            const auto stamp = enabled(spec.timestampCondition, spec.timestampEnable);
            const auto check = enabled(spec.timecheckCondition, spec.timecheckEnable);
            if (!on || !stamp || !check) {
                if (!ending_) fail("timing-check condition evaluation failed");
                return;
            }
            timingEvent(event.check, event.reference, event.transition, *on && *stamp,
                        *on && *check);
        }
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
}

void Scheduler::timingEvent(std::uint32_t index, bool reference, std::uint8_t transition,
                            bool enabled, bool checkEnabled) {
    auto& c = timingChecks_[index];
    const auto& spec = c.spec;
    const auto t = time_;
    TimingViolation v;
    v.check = index;
    const auto report = [&](TimingPart part, std::uint64_t referenceTime, std::uint64_t dataTime,
                            std::int64_t limit) {
        v.part = part;
        v.referenceTime = referenceTime;
        v.dataTime = dataTime;
        v.limit = limit;
        timingViolation(index, v);
    };
    // A window before the timecheck event: timestamp role `from`, limit L,
    // tc - L < ts < tc ($setup, $removal).
    const auto before = [&](TimingRole& from, TimingPart part, std::int64_t limit,
                            bool timestampIsData) {
        std::uint64_t ts = 0;
        if (limit > 0 && timingLatestBefore(from, t, ts) &&
            t - ts < static_cast<std::uint64_t>(limit)) {
            if (timestampIsData)
                report(part, t, ts, limit);
            else
                report(part, ts, t, limit);
        }
    };
    // A window after the timestamp: ts <= tc < ts + L ($hold, $recovery).
    // The timestamp is the reference; `checkData` is a data event at t.
    const auto after = [&](TimingPart part, std::int64_t limit) {
        if (limit <= 0) return;
        if (c.reference.hasLast && t - c.reference.last < static_cast<std::uint64_t>(limit)) {
            report(part, c.reference.last, t, limit);
            c.data.unreported = false;
        } else {
            c.data.unreported = true;  // a reference event later in this slot pairs with it
            c.data.unreportedAt = t;
        }
    };
    // A reference event at t pairs with a data event at t that did not
    // violate in an earlier pass (31.3.2, 31.3.5: same-time events violate).
    const auto pairLater = [&](TimingPart part, std::int64_t limit) {
        if (limit > 0 && c.data.unreported && c.data.unreportedAt == t) {
            report(part, t, t, limit);
            c.data.unreported = false;
        }
    };
    switch (spec.kind) {
        case TimingCheckKind::Setup:
        case TimingCheckKind::Removal: {
            if (!enabled) return;
            if (reference)
                before(c.data, TimingPart::Whole, spec.limits[0], true);
            else
                timingStamp(c.data, t);
            return;
        }
        case TimingCheckKind::Hold:
        case TimingCheckKind::Recovery:
            if (!enabled) return;
            if (reference) {
                timingStamp(c.reference, t);
                pairLater(TimingPart::Whole, spec.limits[0]);
            } else {
                timingStamp(c.data, t);
                after(TimingPart::Whole, spec.limits[0]);
            }
            return;
        case TimingCheckKind::SetupHold:
        case TimingCheckKind::RecRem: {
            // $setuphold(ref, data, setup, hold) is $setup(data, ref, setup)
            // with $hold(ref, data, hold); $recrem(ref, data, recovery,
            // removal) is $removal(ref, data, removal) with $recovery(ref,
            // data, recovery) (31.3.3, 31.3.6, O9).
            const bool sh = spec.kind == TimingCheckKind::SetupHold;
            const auto windowBefore = sh ? spec.limits[0] : spec.limits[1];
            const auto windowAfter = sh ? spec.limits[1] : spec.limits[0];
            const auto partBefore = sh ? TimingPart::Setup : TimingPart::Removal;
            const auto partAfter = sh ? TimingPart::Hold : TimingPart::Recovery;
            // An event takes part as a timestamp when `enabled` and as a
            // timecheck when `checkEnabled` (31.9.2).
            if (reference) {
                if (checkEnabled) before(c.data, partBefore, windowBefore, true);
                if (enabled) {
                    timingStamp(c.reference, t);
                    pairLater(partAfter, windowAfter);
                }
            } else {
                if (enabled) timingStamp(c.data, t);
                if (checkEnabled) after(partAfter, windowAfter);
            }
            return;
        }
        case TimingCheckKind::Skew:
            if (!enabled) return;
            if (reference) {
                timingStamp(c.reference, t);
            } else if (c.reference.hasLast &&
                       t - c.reference.last > static_cast<std::uint64_t>(spec.limits[0])) {
                report(TimingPart::Whole, c.reference.last, t, spec.limits[0]);
            }
            return;
        case TimingCheckKind::TimeSkew: {
            const auto limit = static_cast<std::uint64_t>(spec.limits[0]);
            if (spec.eventBased && spec.remainActive) {  // exactly $skew (31.4.2)
                if (!enabled) return;
                if (reference) {
                    timingStamp(c.reference, t);
                } else if (c.reference.hasLast && t - c.reference.last > limit) {
                    report(TimingPart::Whole, c.reference.last, t, spec.limits[0]);
                }
                return;
            }
            if (reference) {
                if (!enabled) {
                    if (!spec.remainActive) closeTimingWindow(c);
                    return;
                }
                closeTimingWindow(c);
                c.active = true;
                c.window = t;
                if (!spec.eventBased) {
                    c.windowLimit = spec.limits[0];
                    scheduleTimingTimer(index, limit);
                }
                return;
            }
            if (!enabled || !c.active) return;
            if (spec.eventBased) {
                if (t - c.window > limit) {
                    report(TimingPart::Whole, c.window, t, spec.limits[0]);
                    c.active = false;
                }
                return;
            }
            closeTimingWindow(c);  // within the limit, or the timer would have fired
            return;
        }
        case TimingCheckKind::FullSkew: {
            const auto limitOf = [&](bool data) {
                return static_cast<std::uint64_t>(data ? spec.limits[1] : spec.limits[0]);
            };
            const bool data = !reference;
            if (!enabled) {
                if (c.active && c.windowData == data && !spec.remainActive) closeTimingWindow(c);
                return;
            }
            if (c.active && c.windowData != data) {
                const auto limit = limitOf(c.windowData);
                if (spec.eventBased && t - c.window > limit) {
                    if (c.windowData)
                        report(TimingPart::Whole, t, c.window, static_cast<std::int64_t>(limit));
                    else
                        report(TimingPart::Whole, c.window, t, static_cast<std::int64_t>(limit));
                    c.window = t;  // the late event opens a new window
                    c.windowData = data;
                    return;
                }
                closeTimingWindow(c);
                return;
            }
            closeTimingWindow(c);
            c.active = true;
            c.window = t;
            c.windowData = data;
            if (!spec.eventBased) {
                c.windowLimit = data ? spec.limits[1] : spec.limits[0];
                scheduleTimingTimer(index, limitOf(data));
            }
            return;
        }
        case TimingCheckKind::Width: {
            if (!enabled) return;
            const auto limit = spec.limits[0];
            if ((transition & spec.reference.edges) != 0) {
                c.stamped = true;
                c.stamp = t;
            } else if (c.stamped) {
                const auto w = t - c.stamp;
                if (w > spec.threshold && limit > 0 && w < static_cast<std::uint64_t>(limit))
                    report(TimingPart::Whole, c.stamp, t, limit);
                c.stamped = false;
            }
            return;
        }
        case TimingCheckKind::Period: {
            if (!enabled) return;
            const auto limit = spec.limits[0];
            if (c.stamped && limit > 0 && t - c.stamp < static_cast<std::uint64_t>(limit))
                report(TimingPart::Whole, c.stamp, t, limit);
            c.stamped = true;
            c.stamp = t;
            return;
        }
        case TimingCheckKind::NoChange: {
            if (!enabled) return;
            const auto start = spec.limits[0], end = spec.limits[1];
            if (reference) {
                if ((transition & spec.reference.edges) != 0) {
                    if (c.open) return;  // a leading edge while open changes nothing
                    c.open = true;
                    c.leading = t;
                    c.closing = false;
                    // The latest data event in the part of the window before
                    // the leading edge: one of this time slot that did not
                    // violate, or the latest before it.
                    std::uint64_t td = 0;
                    if (start > 0 && c.data.unreported && c.data.unreportedAt == t) {
                        report(TimingPart::Whole, t, t, start);
                        c.data.unreported = false;
                    } else if (start > 0 && timingLatestBefore(c.data, t, td) &&
                               t - td < static_cast<std::uint64_t>(start)) {
                        report(TimingPart::Whole, t, td, start);
                    }
                } else if (c.open) {
                    c.open = false;
                    c.closing = true;
                    c.trailing = t;
                }
                return;
            }
            timingStamp(c.data, t);
            bool inside = false;
            if (c.open || c.closing) {
                // The window is (leading - start, trailing + end): t is past
                // its start always when start > 0, after the leading edge
                // when 0, and past leading + |start| when negative.
                const auto since = t - c.leading;
                inside = (start > 0 ||
                          (start == 0 ? since > 0
                                      : since > static_cast<std::uint64_t>(-(start + 1)) + 1)) &&
                         (c.open || t < saturatingAdd(c.trailing, end));
            }
            if (inside) {
                report(TimingPart::Whole, c.leading, t, start);
            } else {
                c.data.unreported = true;  // a leading edge later in this slot may pair with it
                c.data.unreportedAt = t;
            }
            return;
        }
    }
}

// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays"; 38.32):
// the run takes the limits written as its own. Each event is compared with
// the limits in force when the check evaluates it, as the cases above read
// `spec.limits` then; a skew window that a timer closes keeps the time and
// the limit it opened with (windowLimit), as a scheduled transition of a
// module path keeps its time.
StrengthError Scheduler::writeTimingCheckLimits(std::uint32_t check,
                                                std::array<std::int64_t, 2> limits,
                                                unsigned count) noexcept {
    if (check >= timingChecks_.size()) return StrengthError::InvalidTarget;
    auto& spec = timingChecks_[check].spec;
    if (count != timingCheckLimitCount(spec.kind)) return StrengthError::InvalidShape;
    for (unsigned i = 0; i < count; ++i)
        if (limits[i] < 0 && !(spec.kind == TimingCheckKind::NoChange && i == 0))
            return StrengthError::InvalidValue;
    for (unsigned i = 0; i < count; ++i)
        spec.limits[i] = limits[i];
    return StrengthError::None;
}

std::optional<std::array<std::int64_t, 2>>
Scheduler::timingCheckLimits(std::uint32_t check) const noexcept {
    if (check >= timingChecks_.size()) return std::nullopt;
    const auto& spec = timingChecks_[check].spec;
    return std::array<std::int64_t, 2>{spec.limits[0], spec.limits[1]};
}

void Scheduler::closeTimingWindow(TimingCheckState& c) noexcept {
    if (!c.active) return;
    c.active = false;
    ++c.generation;
    if (c.timer) {
        c.timer = false;
        ++timingStaleTimers_;
    }
}

void Scheduler::scheduleTimingTimer(std::uint32_t index, std::uint64_t delay) {
    // A window whose end is past the largest time never closes in time.
    if (delay > UINT64_MAX - time_) return;
    auto& c = timingChecks_[index];
    schedule(Region::PrePostponed,
             Event{Kind::TimingTimer, Region::PrePostponed, index, c.generation}, delay);
    c.timer = true;
    ++timingTimers_;
}

void Scheduler::dropStaleTimingTimers() {
    // A closed window's timer is no longer an event and must not make a time
    // slot of its own (SCHEDULER_SPEC.md 3), as for canceled VPI events.
    const auto stale = [&](const Future& f) {
        if (f.event.kind != Kind::TimingTimer) return false;
        const auto& c = timingChecks_[f.event.id];
        return !c.active || c.generation != f.event.gen;
    };
    std::uint64_t dropped = 0;
    for (auto& bucket : wheel_) {
        const auto n = std::erase_if(bucket, stale);
        wheelCount_ -= n;
        dropped += n;
    }
    if (std::any_of(heap_.begin(), heap_.end(), stale)) {
        auto previous = std::move(heap_);
        heap_.clear();
        for (const auto& f : previous)
            if (stale(f))
                ++dropped;
            else
                pushHeap(f);
    }
    timingTimers_ -= std::min(timingTimers_, dropped);
    timingStaleTimers_ = 0;
}

bool Scheduler::onlyTimingTimers() const noexcept {
    return timingTimers_ != 0 && wheelCount_ + heap_.size() == timingTimers_;
}

void Scheduler::timingTimer(std::uint32_t index, std::uint64_t generation) noexcept {
    if (timingTimers_ != 0) --timingTimers_;
    if (index >= timingChecks_.size()) return;
    auto& c = timingChecks_[index];
    if (!c.active || c.generation != generation) return;
    c.active = false;
    c.timer = false;
    TimingViolation v;
    v.check = index;
    v.expired = true;
    v.dataFirst = c.windowData;
    v.limit = c.windowLimit;
    if (c.windowData) {
        v.dataTime = c.window;
        v.referenceTime = time_;
    } else {
        v.referenceTime = c.window;
        v.dataTime = time_;
    }
    timingViolation(index, v);
}

void Scheduler::timingViolation(std::uint32_t index, const TimingViolation& delayed) noexcept {
    ++timingViolations_;
    const auto& spec = timingChecks_[index].spec;
    // A check on delayed signals reports the original events, each at its
    // delayed time less its signal's delay, and the limit in their terms
    // (31.9.1, UNSPECIFIED_BEHAVIOR O14).
    TimingViolation violation = delayed;
    violation.referenceTime -= std::min(violation.referenceTime, spec.referenceDelay);
    violation.dataTime -= std::min(violation.dataTime, spec.dataDelay);
    violation.shift =
        static_cast<std::int64_t>(spec.referenceDelay) - static_cast<std::int64_t>(spec.dataDelay);
    bool before = false, after = false;
    switch (violation.part) {
        case TimingPart::Setup:
        case TimingPart::Removal: before = true; break;
        case TimingPart::Hold:
        case TimingPart::Recovery: after = true; break;
        case TimingPart::Whole:
            before = spec.kind == TimingCheckKind::Setup || spec.kind == TimingCheckKind::Removal ||
                     spec.kind == TimingCheckKind::NoChange;
            after = spec.kind == TimingCheckKind::Hold || spec.kind == TimingCheckKind::Recovery;
            break;
    }
    std::int64_t limit = 0;
    if (before && !__builtin_sub_overflow(violation.limit, violation.shift, &limit))
        violation.limit = limit;
    if (after && !__builtin_add_overflow(violation.limit, violation.shift, &limit))
        violation.limit = limit;
    if (spec.kind == TimingCheckKind::NoChange &&
        !__builtin_add_overflow(spec.limits[1], violation.shift, &limit))
        violation.end = limit;
    if (timingHook_.fn != nullptr) timingHook_.fn(timingHook_.frame, violation);
    if (!spec.hasNotifier || ending_) return;
    // 0 becomes 1, 1 becomes 0, x becomes 1 and z stays z (31.6, O10).
    const auto& n = spec.notifier;
    const auto& layout = store_.layout(n.slot);
    const auto* words = store_.element(n.slot, n.elem);
    const bool four = layout.domain == Domain::Four;
    const auto word = std::size_t{four ? 2U : 1U} * (n.lsb / 64);
    const bool a = ((words[word] >> (n.lsb % 64)) & 1U) != 0;
    const bool b = four && ((words[word + 1] >> (n.lsb % 64)) & 1U) != 0;
    const auto logic = logicOf(a, b);
    if (logic == 2) return;
    const std::uint64_t value[2] = {logic == 1 ? 0U : 1U, 0U};
    try {
        write(n, value);
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
}

void Scheduler::publishTimingCounts() {
    if (timingChecks_.empty()) return;
    counters_.set(counters_.add("timing.violations"), timingViolations_);
}
}  // namespace kirimasim::kernel
