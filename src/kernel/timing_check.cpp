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
    if ((layout.domain != Domain::Four && layout.domain != Domain::Two) ||
        e.terminal.elem >= layout.elements || e.terminal.lsb > layout.width ||
        e.terminal.width > layout.width - e.terminal.lsb)
        return false;
    return e.condition == kNoTimingCondition ? e.enable == 0 : e.enable != 0 && e.enable < 16;
}

/// The words that each 64 bits of a terminal take: a net and a four-state
/// variable have two, a two-state variable one.
std::size_t planesOf(const SlotLayout& layout) { return layout.domain == Domain::Four ? 2 : 1; }

unsigned bitOf(const std::uint64_t* words, std::uint32_t bit, std::size_t planes) {
    const auto word = planes * (bit / 64);
    return logicOf(((words[word] >> (bit % 64)) & 1U) != 0,
                   planes == 2 && ((words[word + 1] >> (bit % 64)) & 1U) != 0);
}

bool rangeChanged(const std::uint64_t* old, const std::uint64_t* now, std::uint32_t lsb,
                  std::uint32_t width, std::size_t planes) {
    for (std::uint32_t bit = lsb; bit < lsb + width;) {
        const auto word = planes * (bit / 64);
        const auto shift = bit % 64;
        const auto count = std::min<std::uint32_t>(64 - shift, lsb + width - bit);
        const auto mask = (count == 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << count) - 1))
                          << shift;
        for (std::size_t plane = 0; plane < planes; ++plane)
            if (((old[word + plane] ^ now[word + plane]) & mask) != 0) return true;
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
                                      ModulePathEvaluator evaluator, TimingViolationHook hook,
                                      std::span<const DelayLineSpec> lines,
                                      NegativeTimingHook negativeHook) noexcept {
    if (begun_ || !timingChecks_.empty() || checks.empty() || checks.size() >= UINT32_MAX / 2 ||
        lines.size() >= UINT32_MAX)
        return false;
    try {
        const auto memory = ctx_.heap().memoryResource();
        std::pmr::vector<TimingCheckState> staged(memory);
        std::pmr::vector<PathSpan> sources(store_.size(), PathSpan{}, memory);
        std::pmr::vector<std::uint32_t> order(memory);
        // P6 M6 step 2b: each line's slots have one element, the queue and
        // the delayed signal the width of the original and four states, the
        // delays 64 two-state bits per bit and the mask one.
        std::pmr::vector<TimingLine> staging(memory);
        staging.reserve(lines.size());
        for (const auto& line : lines) {
            for (const auto slot :
                 {line.original, line.queue, line.delays, line.mask, line.delayed})
                if (slot.index() >= store_.size() || store_.layout(slot).elements != 1)
                    return false;
            const auto& original = store_.layout(line.original);
            const auto same = [&](SlotId slot) {
                const auto& l = store_.layout(slot);
                return l.domain == Domain::Four && l.width == original.width;
            };
            const auto& delays = store_.layout(line.delays);
            const auto& mask = store_.layout(line.mask);
            if ((original.domain != Domain::Four && original.domain != Domain::Two) ||
                original.width > UINT32_MAX / 64 || !same(line.queue) || !same(line.delayed) ||
                delays.domain != Domain::Two || delays.width != 64 * original.width ||
                mask.domain != Domain::Two || mask.width != original.width)
                return false;
            TimingLine staged_line;
            staged_line.spec = line;
            staged_line.width = original.width;
            staged_line.delays.assign(original.width, 0);
            staged_line.mask.assign((original.width + 63) / 64, 0);
            staging.push_back(std::move(staged_line));
        }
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
            // A terminal on a line is the whole element of its original; a
            // check with a line has a group, a grouped `$setuphold` or
            // `$recrem` both lines, and the skew checks none.
            const auto onLine = [&](const TimingCheckEventSpec& e, std::uint32_t line) {
                return line == kNoDelayLine ||
                       (line < staging.size() && e.terminal.slot == staging[line].spec.original &&
                        e.terminal.elem == 0);
            };
            const bool lined = spec.referenceLine != kNoDelayLine || spec.dataLine != kNoDelayLine;
            if (!onLine(spec.reference, spec.referenceLine) ||
                (single ? spec.dataLine != kNoDelayLine : !onLine(spec.data, spec.dataLine)) ||
                (lined && (skew || spec.group == kNoTimingGroup)) ||
                (combined && spec.group != kNoTimingGroup &&
                 (spec.referenceLine == kNoDelayLine || spec.dataLine == kNoDelayLine)))
                return false;
            TimingCheckState state;
            state.spec = spec;
            state.written[0] = spec.limits[0];
            state.written[1] = spec.limits[1];
            state.referenceOriginal = spec.reference.terminal.slot;
            state.dataOriginal = spec.data.terminal.slot;
            staged.push_back(state);
            // Each event's original and delayed signal are sources; the
            // capture takes the one the check reads.
            const auto source = [&](const TimingCheckEventSpec& e, std::uint32_t line) {
                ++sources[e.terminal.slot.index()].count;
                if (line != kNoDelayLine) ++sources[staging[line].spec.delayed.index()].count;
            };
            source(spec.reference, spec.referenceLine);
            if (!single) source(spec.data, spec.dataLine);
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
            const auto add = [&](SlotId slot, std::uint32_t entry) {
                auto& span = sources[slot.index()];
                order[span.first + span.count++] = entry;
            };
            add(spec.reference.terminal.slot, i * 2);
            if (spec.referenceLine != kNoDelayLine)
                add(staging[spec.referenceLine].spec.delayed, i * 2);
            if (spec.kind == TimingCheckKind::Width || spec.kind == TimingCheckKind::Period)
                continue;
            add(spec.data.terminal.slot, i * 2 + 1);
            if (spec.dataLine != kNoDelayLine) add(staging[spec.dataLine].spec.delayed, i * 2 + 1);
        }
        // The groups, each with its checks in order, in the order of their
        // first checks.
        std::pmr::vector<std::uint32_t> grouped(memory);
        for (std::uint32_t i = 0; i < staged.size(); ++i)
            if (staged[i].spec.group != kNoTimingGroup) grouped.push_back(i);
        std::stable_sort(grouped.begin(), grouped.end(), [&](std::uint32_t a, std::uint32_t b) {
            return staged[a].spec.group < staged[b].spec.group;
        });
        std::pmr::vector<PathSpan> groups(memory);
        for (std::uint32_t k = 0; k < grouped.size(); ++k) {
            const auto& spec = staged[grouped[k]].spec;
            if (k == 0 || staged[grouped[k - 1]].spec.group != spec.group) groups.push_back({k, 0});
            ++groups.back().count;
            staged[grouped[k]].group = static_cast<std::uint32_t>(groups.size() - 1);
        }
        std::stable_sort(groups.begin(), groups.end(), [&](const PathSpan& a, const PathSpan& b) {
            return grouped[a.first] < grouped[b.first];
        });
        for (std::uint32_t g = 0; g < groups.size(); ++g)
            for (std::uint32_t k = 0; k < groups[g].count; ++k)
                staged[grouped[groups[g].first + k]].group = g;
        std::pmr::vector<TimingEvent> pending(memory);
        timingChecks_.swap(staged);
        timingSources_.swap(sources);
        timingSourceOrder_.swap(order);
        timingPending_.swap(pending);
        timingLines_.swap(staging);
        timingGroups_.swap(groups);
        timingGroupOrder_.swap(grouped);
        timingEvaluator_ = evaluator;
        timingHook_ = hook;
        negativeTimingHook_ = negativeHook;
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
    if (negativeTimingHook_.frame == owner) negativeTimingHook_ = {};
}

void Scheduler::captureTimingChecks(SlotId slot, std::uint32_t elem, std::uint32_t lsb,
                                    std::uint32_t width, const std::uint64_t* old,
                                    const std::uint64_t* now) noexcept {
    if (slot.index() >= timingSources_.size()) return;
    const auto span = timingSources_[slot.index()];
    if (span.count == 0) return;
    const auto planes = planesOf(store_.layout(slot));
    for (std::uint32_t i = 0; i < span.count; ++i) {
        const auto entry = timingSourceOrder_[span.first + i];
        const auto& check = timingChecks_[entry / 2];
        const bool reference = entry % 2 == 0;
        const auto& event = reference ? check.spec.reference : check.spec.data;
        const auto& at = event.terminal;
        // A check on a delay line reads one of its two sources (P6 M6 step 2b).
        if (at.slot != slot || at.elem != elem) continue;
        if (width != 0 && (at.lsb >= lsb + width || lsb >= at.lsb + at.width)) continue;
        if (!rangeChanged(old, now, at.lsb, at.width, planes)) continue;
        const auto transition =
            timingTransition(bitOf(old, at.lsb, planes), bitOf(now, at.lsb, planes));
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
                                                std::array<std::int64_t, 2> limits, unsigned count,
                                                bool solve) noexcept {
    if (check >= timingChecks_.size()) return StrengthError::InvalidTarget;
    auto& c = timingChecks_[check];
    auto& spec = c.spec;
    if (count != timingCheckLimitCount(spec.kind)) return StrengthError::InvalidShape;
    const bool solved = c.group != UINT32_MAX;
    for (unsigned i = 0; i < count; ++i)
        if (!takesTimingLimit(check, i, limits[i])) return StrengthError::InvalidValue;
    const std::array<std::int64_t, 2> before{c.written[0], c.written[1]};
    for (unsigned i = 0; i < count; ++i)
        c.written[i] = limits[i];
    if (!solved) {
        for (unsigned i = 0; i < count; ++i)
            spec.limits[i] = limits[i];
        ++c.writes;
        return StrengthError::None;
    }
    const auto failure = solve ? solveTimingGroup(c.group) : NegativeTimingFailure{};
    if (failure.error == NegativeTimingError::None) {
        ++c.writes;
        return StrengthError::None;
    }
    c.written[0] = before[0];
    c.written[1] = before[1];
    if (failure.error == NegativeTimingError::OutOfMemory) outOfMemory();
    return StrengthError::ResourceLimit;
}

bool Scheduler::takesTimingLimit(std::uint32_t check, unsigned which,
                                 std::int64_t limit) const noexcept {
    if (check >= timingChecks_.size()) return false;
    const auto kind = timingChecks_[check].spec.kind;
    return limit >= 0 || (kind == TimingCheckKind::NoChange && which == 0) ||
           (timingChecks_[check].group != UINT32_MAX &&
            (kind == TimingCheckKind::SetupHold || kind == TimingCheckKind::RecRem));
}

std::uint64_t Scheduler::timingCheckWrites(std::uint32_t check) const noexcept {
    return check < timingChecks_.size() ? timingChecks_[check].writes : 0;
}

NegativeTimingFailure Scheduler::solveTimingCheckGroup(std::uint32_t check) noexcept {
    if (check >= timingChecks_.size() || timingChecks_[check].group == UINT32_MAX) return {};
    return solveTimingGroup(timingChecks_[check].group);
}

bool Scheduler::timingCheckSolved(std::uint32_t check) const noexcept {
    return check < timingChecks_.size() && timingChecks_[check].group != UINT32_MAX;
}

NegativeTimingFailure Scheduler::startNegativeTiming() noexcept {
    for (std::uint32_t g = 0; g < timingGroups_.size(); ++g) {
        const auto failure = solveTimingGroup(g);
        if (failure.error != NegativeTimingError::None) return failure;
    }
    return {};
}

NegativeTimingFailure Scheduler::solveTimingGroup(std::uint32_t group) noexcept {
    try {
        const auto span = timingGroups_[group];
        // The group's lines, in the order the checks name them.
        std::vector<std::uint32_t> lines;
        const auto local = [&](std::uint32_t line) {
            if (line == kNoDelayLine) return kNoDelayLine;
            const auto at = std::find(lines.begin(), lines.end(), line);
            if (at != lines.end()) return static_cast<std::uint32_t>(at - lines.begin());
            lines.push_back(line);
            return static_cast<std::uint32_t>(lines.size() - 1);
        };
        std::vector<NegativeTimingCheck> in;
        in.reserve(span.count);
        for (std::uint32_t k = 0; k < span.count; ++k) {
            const auto& c = timingChecks_[timingGroupOrder_[span.first + k]];
            NegativeTimingCheck x;
            x.kind = c.spec.kind;
            x.limits[0] = c.written[0];
            x.limits[1] = c.written[1];
            x.referenceLine = local(c.spec.referenceLine);
            x.referenceLsb = c.spec.reference.terminal.lsb;
            x.referenceWidth = c.spec.reference.terminal.width;
            if (c.spec.kind != TimingCheckKind::Width && c.spec.kind != TimingCheckKind::Period) {
                x.dataLine = local(c.spec.dataLine);
                x.dataLsb = c.spec.data.terminal.lsb;
                x.dataWidth = c.spec.data.terminal.width;
            }
            in.push_back(x);
        }
        std::vector<std::uint32_t> widths;
        widths.reserve(lines.size());
        for (const auto line : lines)
            widths.push_back(timingLines_[line].width);
        const auto result = solveNegativeTiming(in, widths);
        if (result.error != NegativeTimingError::None)
            return {result.error, result.error == NegativeTimingError::OutOfMemory
                                      ? 0
                                      : timingGroupOrder_[span.first + result.check]};
        for (std::size_t l = 0; l < lines.size(); ++l)
            applyTimingLine(timingLines_[lines[l]], result.delays[l]);
        for (std::uint32_t k = 0; k < span.count; ++k) {
            auto& c = timingChecks_[timingGroupOrder_[span.first + k]];
            const auto& row = result.rows[k];
            c.spec.limits[0] = row.limits[0];
            c.spec.limits[1] = row.limits[1];
            c.spec.referenceDelay = row.referenceDelay;
            c.spec.dataDelay = row.dataDelay;
            c.spec.reference.terminal.slot = row.delayedReference
                                                 ? timingLines_[c.spec.referenceLine].spec.delayed
                                                 : c.referenceOriginal;
            if (c.spec.dataLine != kNoDelayLine)
                c.spec.data.terminal.slot =
                    row.delayedData ? timingLines_[c.spec.dataLine].spec.delayed : c.dataOriginal;
        }
        for (auto warning : result.warnings) {
            warning.check = timingGroupOrder_[span.first + warning.check];
            if (negativeTimingHook_.fn != nullptr)
                negativeTimingHook_.fn(negativeTimingHook_.frame, warning);
        }
        return {};
    } catch (const std::bad_alloc&) {
        return {NegativeTimingError::OutOfMemory, 0};
    } catch (const std::length_error&) {
        return {NegativeTimingError::OutOfMemory, 0};
    }
}

void Scheduler::linkModulePathLines() noexcept {
    for (auto& path : modulePaths_) {
        path.line = kNoDelayLine;
        const auto& source = path.spec.source;
        if (source.elem != 0) continue;
        for (std::uint32_t l = 0; l < timingLines_.size(); ++l)
            if (timingLines_[l].spec.original == source.slot &&
                source.lsb < timingLines_[l].width) {
                path.line = l;
                break;
            }
    }
}

std::uint64_t Scheduler::modulePathLineDelay(const ModulePathState& path) const noexcept {
    if (path.line == kNoDelayLine) return 0;
    const auto& delays = timingLines_[path.line].delays;
    return path.spec.source.lsb < delays.size() ? delays[path.spec.source.lsb] : 0;
}

void Scheduler::applyTimingLine(TimingLine& line, const std::vector<std::uint64_t>& delays) {
    if (delays == line.delays) return;
    const auto width = line.width;
    std::vector<std::uint64_t> words(width);
    for (std::uint32_t b = 0; b < width; ++b)
        words[b] = delays[b];
    const auto bitOf = [](const std::vector<std::uint64_t>& v, std::uint32_t b) {
        return ((v[b / 64] >> (b % 64)) & 1U) != 0;
    };
    if (!begun_) {
        // Before the run, without events: the design's processes read them
        // when they first run. A bit goes through its queue when its delay
        // is not 0.
        line.mask.assign((width + 63) / 64, 0);
        for (std::uint32_t b = 0; b < width; ++b)
            if (delays[b] != 0) line.mask[b / 64] |= std::uint64_t{1} << (b % 64);
        std::copy(words.begin(), words.end(), store_.element(line.spec.delays, 0));
        std::copy(line.mask.begin(), line.mask.end(), store_.element(line.spec.mask, 0));
        line.delays = delays;
        return;
    }
    // During the run, a bit that goes through its queue keeps doing so, also
    // when its delay comes back to 0, so that the changes already scheduled
    // keep their times (SCHEDULER_SPEC P6 M6). A bit whose delay leaves 0
    // for the first time starts from its original's value now: the changes
    // before the write had no delay.
    const auto& layout = store_.layout(line.spec.queue);
    const auto* original = store_.element(line.spec.original, 0);
    const auto planes = planesOf(store_.layout(line.spec.original));
    const auto* current = store_.element(line.spec.queue, 0);
    std::vector<std::uint64_t> queue(current, current + layout.elemWords);
    auto mask = line.mask;
    for (std::uint32_t b = 0; b < width; ++b) {
        if (bitOf(mask, b) || delays[b] == 0) continue;
        mask[b / 64] |= std::uint64_t{1} << (b % 64);
        const auto word = std::size_t{2} * (b / 64);
        const auto from = planes * (b / 64);
        const auto bit = std::uint64_t{1} << (b % 64);
        for (std::size_t plane = 0; plane < 2; ++plane)
            queue[word + plane] =
                (queue[word + plane] & ~bit) | (plane < planes ? original[from + plane] & bit : 0);
    }
    const bool started = mask != line.mask;
    line.delays = delays;
    line.mask = mask;
    if (started) write({line.spec.queue, 0, 0, width}, queue.data());
    write({line.spec.delays, 0, 0, 64 * width}, words.data());
    if (started) write({line.spec.mask, 0, 0, width}, mask.data());
}

std::optional<std::array<std::int64_t, 2>>
Scheduler::timingCheckLimits(std::uint32_t check) const noexcept {
    if (check >= timingChecks_.size()) return std::nullopt;
    const auto& c = timingChecks_[check];
    return std::array<std::int64_t, 2>{c.written[0], c.written[1]};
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
    ctx_.vpi().timingViolation(index);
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
