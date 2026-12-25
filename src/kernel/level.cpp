// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "level.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"

namespace kirimasim::kernel {

void Scheduler::bindLevels(const kirima_level_module_v2& module, std::vector<ProcessId> rows,
                           bool (*ready)(void*), void* host, bool run) {
    const auto* api = kirima_get_kernel_api();
    const auto* service = static_cast<const kirima_level_api_v2*>(
        api->query_service(KIRIMA_SERVICE_LEVEL, KIRIMA_LEVEL_VERSION));
    if (!service || service->table_bytes < sizeof(*service) || !ready || levels_) return;
    levels_ = std::make_unique<Levels>(*this, module, std::move(rows), ready, host);
    runLevels_ = run;
}

bool Scheduler::levelsAgree() { return !levels_ || levels_->agrees(); }

void Scheduler::observersChanged(SlotSubscriptions& list) {
    list.changeObservers();
    if (levels_) levels_->observe(static_cast<std::uint32_t>(&list - subscriptions_.data()));
}

Scheduler::Levels::Levels(Scheduler& owner, const kirima_level_module_v2& module,
                          std::vector<ProcessId> rows, bool (*ready)(void*), void* host)
    : owner_(owner), module_(module), rows_(std::move(rows)), hostReady_(ready), host_(host),
      api_(*kirima_get_kernel_api()) {
    // A level function stores in the slot itself only while it may. Any other
    // change comes here, and what it wakes decides how the next one goes.
    api_.write = [](kirima_context* c, std::uint32_t slot, std::uint32_t elem, std::uint32_t lsb,
                    std::uint32_t width, const std::uint64_t* value) -> int {
        auto& s = fromC(c).scheduler();
        bool changed = false;
        if (s.levels_->running_) s.levels_->beforeWrite();
        try {
            changed = s.write({SlotId{slot}, elem, lsb, width}, value);
        } catch (const std::bad_alloc&) {
            s.outOfMemory();
        } catch (const std::length_error&) {
            s.outOfMemory();
        }
        if (s.levels_->running_) s.activeComponent_ = kNone32;
        s.levels_->view_.island = s.levels_->mode();
        return changed ? 1 : 0;
    };
}

bool Scheduler::Levels::allowed() const {
    const auto& s = owner_;
    // Half of the range of the wait order is far more than one batch takes.
    return s.time_ != 0 && !s.ending_ && !s.raceOrder_ && !s.tracingRace() && !s.wallTimeLimit_ &&
           !s.parallel_ && !s.clockDomain_ && !s.liveNbaEvents_ && !s.ctx_.vpi().enabled() &&
           !s.ctx_.dump().glitches() && s.heldOf_.empty() && s.clocking_.empty() &&
           s.samplesByClock_.empty() && s.lateChanges_.empty() && !s.walking_ && !s.draining_ &&
           s.waitOrder_ < UINT64_MAX / 2 && hostReady_(host_);
}

bool Scheduler::Levels::agrees() {
    if (!bound_) bind();
    return agrees_;
}

// --- Comparing the module with the run ---------------------------------------

void Scheduler::Levels::bind() {
    bound_ = true;
    auto& s = owner_;
    if (s.subscriptions_.size() < s.store_.size()) s.ensureSlotTables();
    islands_.assign(s.registeredIslands_.size(), {});
    rank_.assign(s.processes_.size(), kNone32);
    std::vector<bool> declined(islands_.size(), false);
    if (placeRows(declined))
        compareMarks(declined);
    else
        declined.assign(declined.size(), true);
    agrees_ = std::ranges::find(declined, true) == declined.end();
    for (std::uint32_t island = 0; island < islands_.size(); ++island)
        if (declined[island]) islands_[island] = {};
    for (auto& rank : rank_) {
        if (rank == kNone32) continue;
        const auto island = functions_[rank / 64].body->island;
        if (declined[island]) rank = kNone32;
    }
    ready_.assign(functions_.size(), 0);
    apart_.assign(functions_.size(), 0);
    placeOthers();
    watchSlots();
}

// The members of each function are processes of its island and level that wait
// for plain changes, and all functions and members are in evaluation order.
// False when the tables cannot be read at all.
bool Scheduler::Levels::placeRows(std::vector<bool>& declined) {
    const auto& s = owner_;
    if (!module_.function_count || !module_.functions || !module_.first || !module_.marks ||
        module_.slot_count > s.store_.size() || module_.function_count > kNone32 / 64)
        return false;
    const std::span bodies(module_.functions, module_.function_count);
    std::size_t total = 0;
    for (const auto& body : bodies) {
        if (body.island >= islands_.size() || !s.registeredIslands_[body.island] || !body.members ||
            !body.evaluate || !body.member_count || body.member_count > 64)
            return false;
        total += body.member_count;
    }
    members_.reserve(total);
    functions_.resize(bodies.size());
    const auto last = [&](std::uint32_t f) {
        return std::tuple{bodies[f].level, bodies[f].cyclic != 0,
                          functions_[f].members[bodies[f].member_count - 1]};
    };
    for (std::uint32_t f = 0; f < bodies.size(); ++f) {
        const auto& body = bodies[f];
        auto& range = islands_[body.island];
        const bool opens = range.first == range.end;
        if (opens) range.first = f;
        if (!opens && range.end != f) return false;
        range.end = f + 1;
        functions_[f].body = &body;
        functions_[f].level = body.level;
        if (body.cyclic) {
            const bool same = !opens && functions_[f - 1].group != kNone32 &&
                              functions_[f - 1].level == body.level;
            functions_[f].group = same ? functions_[f - 1].group : f;
            for (auto g = functions_[f].group; g <= f; ++g)
                functions_[g].groupEnd = f + 1;
        }
        functions_[f].members = members_.data() + members_.size();
        functions_[f].firstPlane = static_cast<std::uint32_t>(planes_.size());
        for (std::uint32_t i = 0; i < body.member_count; ++i) {
            const auto row = body.members[i];
            const auto p = row < rows_.size() ? rows_[row] : ProcessId{kNone};
            if (p == ProcessId{kNone} || p.index() >= s.processes_.size() ||
                p.index() >= s.boundWaits_.size() || rank_[p.index()] != kNone32)
                return false;
            members_.push_back(p);
            rank_[p.index()] = f * 64 + i;
            const auto& proc = s.processes_[p.index()];
            const auto& wait = s.boundWaits_[p.index()].wait;
            if (proc.island != body.island || proc.islandLevel != body.level || proc.clocked ||
                proc.done || (proc.component != kNone32) != (body.cyclic != 0) || !wait.count ||
                (i && !(members_[members_.size() - 2] < p)))
                declined[body.island] = true;
            for (std::uint32_t arm = 0; arm < wait.count; ++arm) {
                const auto& item = s.preparedArms_[wait.first + arm].item;
                if (item.edge != Edge::Any || item.guard) declined[body.island] = true;
            }
            for (std::uint32_t bit = 0; wait.count >> bit; ++bit) {
                const auto plane = functions_[f].firstPlane + bit;
                if (plane == planes_.size()) planes_.push_back(0);
                if ((wait.count >> bit) & 1U) planes_[plane] |= UINT64_C(1) << i;
            }
        }
        functions_[f].endPlane = static_cast<std::uint32_t>(planes_.size());
        if (!opens &&
            !(last(f - 1) < std::tuple{body.level, body.cyclic != 0, functions_[f].members[0]}))
            declined[body.island] = true;
    }
    return true;
}

// The marks of the module name, for each slot of one element and at most 64
// bits, the same members and bits as the registered waits.
void Scheduler::Levels::compareMarks(std::vector<bool>& declined) const {
    const auto& s = owner_;
    using Mark = std::tuple<std::uint32_t, std::uint32_t, std::uint64_t>;  // Slot, rank, bits.
    std::vector<Mark> generated, registered;
    for (std::uint32_t slot = 0; slot < module_.slot_count; ++slot) {
        if (module_.first[slot] > module_.first[slot + 1]) {
            declined.assign(declined.size(), true);
            return;
        }
        for (auto i = module_.first[slot]; i < module_.first[slot + 1]; ++i) {
            const auto& mark = module_.marks[i];
            if (mark.function >= functions_.size()) {
                declined.assign(declined.size(), true);
                return;
            }
            for (auto members = mark.members; members; members &= members - 1)
                generated.emplace_back(slot,
                                       mark.function * 64 +
                                           static_cast<std::uint32_t>(std::countr_zero(members)),
                                       mark.bits);
        }
    }
    for (const auto p : members_) {
        const auto& wait = s.boundWaits_[p.index()].wait;
        for (std::uint32_t i = 0; i < wait.count; ++i) {
            const auto& part = s.preparedArms_[wait.first + i].item.part;
            const auto& layout = s.store_.layout(part.slot);
            if (layout.width > 64 || layout.elements != 1 ||
                (layout.domain != Domain::Two && layout.domain != Domain::Four))
                continue;
            const auto width = part.width ? part.width : layout.width;
            registered.emplace_back(part.slot.index(), rank_[p.index()],
                                    mask(width) << (part.width ? part.lsb : 0));
        }
    }
    const auto merge = [](std::vector<Mark>& marks) {
        std::ranges::sort(marks);
        std::size_t kept = 0;
        for (const auto& [slot, rank, bits] : marks) {
            if (kept && std::get<0>(marks[kept - 1]) == slot &&
                std::get<1>(marks[kept - 1]) == rank)
                std::get<2>(marks[kept - 1]) |= bits;
            else
                marks[kept++] = {slot, rank, bits};
        }
        marks.resize(kept);
    };
    merge(generated);
    merge(registered);
    std::vector<Mark> different;
    std::ranges::set_symmetric_difference(generated, registered, std::back_inserter(different));
    for (const auto& mark : different)
        declined[functions_[std::get<1>(mark) / 64].body->island] = true;
}

// A member outside the functions runs before the first level member of a later
// process in its level, and before every later level. One of a function has its
// own place while it runs from the heap.
void Scheduler::Levels::placeOthers() {
    const auto& s = owner_;
    after_.assign(s.processes_.size(), 0);
    for (std::uint32_t p = 0; p < s.processes_.size(); ++p) {
        const auto& proc = s.processes_[p];
        if (rank_[p] != kNone32) after_[p] = rank_[p];
        if (proc.island >= islands_.size() || rank_[p] != kNone32) continue;
        const auto [first, end] = islands_[proc.island];
        const std::span functions(functions_.data() + first, end - first);
        const bool loops = proc.component != kNone32;
        const auto at = std::ranges::partition_point(functions, [&](const Function& f) {
            const auto place = std::pair{f.level, f.group != kNone32};
            const auto own = std::pair{proc.islandLevel, loops};
            return place < own || (place == own && f.members[f.body->member_count - 1].index() < p);
        });
        auto rank = static_cast<std::uint32_t>(at - functions.begin() + first) * 64;
        if (at != functions.end() && at->level == proc.islandLevel &&
            (at->group != kNone32) == loops)
            while (at->members[rank % 64].index() < p)
                ++rank;
        after_[p] = rank;
    }
}

bool Scheduler::Levels::observed(std::uint32_t slot) const {
    const auto& s = owner_;
    const auto& list = s.subscriptions_[slot];
    const SlotId id{slot};
    return list.dynamicOrder || !list.entries.empty() || !s.slotMonitors_[slot].empty() ||
           s.monitorSlot_[slot] || s.hasCoverageClock(id) || s.hasPropertyInput(id) ||
           s.ctx_.strengths().registered(id) || s.hasHoldStorage(id) ||
           (slot < s.modulePathSources_.size() && s.modulePathSources_[slot].count) ||
           (slot < s.timingSources_.size() && s.timingSources_[slot].count);
}

void Scheduler::Levels::watchSlots() {
    const auto& s = owner_;
    const auto islandOf = [&](const BoundArm& arm) {
        const auto p = arm.process.index();
        return rank_[p] == kNone32 ? kNone32 : s.processes_[p].island;
    };
    offsets_.resize(s.store_.size());
    direct_.assign(s.store_.size(), KIRIMA_LEVEL_UNWATCHED);
    for (std::uint32_t slot = 0; slot < s.store_.size(); ++slot) {
        offsets_[slot] = s.store_.layout(SlotId{slot}).offset;
        const auto& waits = s.subscriptions_[slot].bound;
        const auto island = waits.empty() ? kNone32 : islandOf(waits.front());
        if (observed(slot) || std::ranges::any_of(waits, [&](const BoundArm& arm) {
                return island == kNone32 || islandOf(arm) != island;
            }))
            observe(slot);
        else if (!waits.empty())
            direct_[slot] = island + 1;
    }
    // A wait on a list in registration order has left the bound arms.
    for (const auto p : members_)
        if (const auto rank = rank_[p.index()];
            rank != kNone32 && !s.boundWaits_[p.index()].sharedWithDynamic.empty())
            functions_[rank / 64].ordered |= UINT64_C(1) << (rank % 64);
}

void Scheduler::Levels::observe(std::uint32_t slot) {
    if (slot >= direct_.size() || direct_[slot] == KIRIMA_LEVEL_KERNEL) return;
    direct_[slot] = KIRIMA_LEVEL_KERNEL;
    // From now on the readers' places among all waits for the slot matter.
    for (const auto& arm : owner_.subscriptions_[slot].bound)
        if (const auto rank = rank_[arm.process.index()]; rank != kNone32)
            functions_[rank / 64].ordered |= UINT64_C(1) << (rank % 64);
}

// --- Running a batch ---------------------------------------------------------

bool Scheduler::Levels::enter(std::uint32_t batch) {
    if (!allowed()) return false;
    if (!bound_) bind();
    auto& s = owner_;
    auto& pending = s.islandBatches_[batch];
    const auto [first, end] = islands_[pending.island];
    if (first == end || pending.phase) return false;
    group_ = kNone32;
    auto& dirty = pending.dirty;
    std::size_t kept = 0;
    const auto count = dirty.size();
    for (auto i = pending.first; i < count; ++i) {
        const auto entry = dirty[i];
        const auto rank = rank_[entry.process];
        auto& proc = s.processes_[entry.process];
        if (rank != kNone32 && (proc.done || proc.gen != entry.generation)) continue;
        // A loop that ran while other work was queued left members of later
        // rounds. The sweep starts with round one, and they stay in the heap.
        if (rank != kNone32 && entry.iteration > 1) apart(rank);
        if (rank == kNone32 || entry.iteration > 1) {
            dirty[kept++] = entry;
            continue;
        }
        // Its bit stands for the ended wait until the function has run.
        ready_[rank / 64] |= UINT64_C(1) << (rank % 64);
        s.boundWaits_[entry.process].generation = proc.gen;
        proc.flushOnResume = false;
    }
    if (kept != count) {
        dirty.resize(kept);
        pending.first = 0;
        pending.ordered = false;
        std::make_heap(dirty.begin(), dirty.end());
    }
    s.batchLevels_ = this;
    island_ = pending.island;
    at_ = first_ = first;
    end_ = end;
    view_ = {{s.store_.domainWords(Domain::Two).data(), s.store_.domainWords(Domain::Four).data()},
             offsets_.data(),
             direct_.data(),
             ready_.data(),
             0,
             0,
             toC(s.ctx_),
             &api_,
             KIRIMA_LEVEL_QUEUED,
             0,
             0,
             0};
    return true;
}

template <bool Loop>
[[gnu::always_inline]] inline void Scheduler::Levels::evaluate(std::uint32_t at,
                                                               std::uint64_t members) {
    auto& s = owner_;
    const auto& function = functions_[at];
    s.issuingRun_ = nullptr;
    view_.island = mode();
    if constexpr (Loop) {
        view_.window = members;
        view_.done = rearmed_ = 0;
    }
    const auto done = function.body->evaluate(&view_, members);
    // The member that ended the run was evaluated, but waits no more.
    auto rest = members & ~done;
    auto ordered = done & function.ordered;
    // A member does not wait while it runs: it keeps its bit until then, and
    // its own stores do not wake it. The function of a loop clears each bit,
    // as a later member can wake an earlier one.
    if constexpr (Loop) {
        running_ = nullptr;
        rest = ~done & (UINT64_C(1) << view_.member);
        ordered &= ~rearmed_;
    } else {
        ready_[at] &= ~members;
    }
    if (!s.lateChanges_.empty()) s.flushHeapChanges();
    const auto evaluated = done | (rest & (~rest + 1));
    s.counters_.increment(s.cMemberEvals_, static_cast<std::uint64_t>(std::popcount(evaluated)));
    if (rest && !s.ending_) s.fail("a generated level function did not complete");
    std::uint64_t arms = 0;
    for (auto plane = function.firstPlane; plane != function.endPlane; ++plane)
        arms += static_cast<std::uint64_t>(std::popcount(planes_[plane] & done & ~function.ordered))
                << (plane - function.firstPlane);
    s.counters_.increment(s.cSubscriptions_, arms);
    for (; ordered; ordered &= ordered - 1)
        rearm(function.members[std::countr_zero(ordered)]);
    if (!s.fusedEvals_.empty())
        for (auto left = evaluated; left; left &= left - 1)
            ++s.fusedEvals_[function.members[std::countr_zero(left)].index()];
}

bool Scheduler::Levels::run(const DirtyMember* head) {
    const auto& s = owner_;
    const auto& function = functions_[at_];
    auto members = ready_[at_];
    if (head && head->level == function.level) {
        // Of its level, a clocked or cyclic member comes later.
        const auto& proc = s.processes_[head->process];
        if (!proc.clocked && proc.component == kNone32) {
            const auto after = after_[head->process];
            if (after / 64 < at_) return false;
            if (after / 64 == at_) members &= (UINT64_C(1) << (after % 64)) - 1;
            if (!members) return false;
        }
    }
    evaluate<false>(at_, members);
    return true;
}

Scheduler::Levels::Step Scheduler::Levels::sweep(const DirtyMember* head) {
    const auto& function = functions_[at_];
    const auto group = function.group, end = function.groupEnd;
    const bool beside = head && head->level == function.level;
    if (group_ != group) {
        group_ = group;
        floor_ = group * 64;
        round_ = 1;
    }
    const auto most = owner_.limits_.maxSccIter;
    for (;;) {
        // The last two rounds before the limit are recorded for its report.
        if (most && round_ + 1 >= most) return Step::Leave;
        auto rank = kNone32;
        for (auto f = floor_ / 64; f < end; ++f) {
            const auto ready = ready_[f] & ~apart_[f] &
                               (f == floor_ / 64 ? UINT64_MAX << (floor_ % 64) : UINT64_MAX);
            if (!ready) continue;
            rank = f * 64 + static_cast<std::uint32_t>(std::countr_zero(ready));
            break;
        }
        if (rank == kNone32) {
            // The next member of the heap, or none, when no function is due.
            if ((beside && head->iteration <= round_) || floor_ == group * 64) return Step::Heap;
            ++round_;
            floor_ = group * 64;
            continue;
        }
        const auto f = rank / 64;
        limit_ = (f + 1) * 64;
        // The other members of the level have no iteration and come first.
        if (beside && head->iteration <= round_) {
            const auto before = after_[head->process];
            if (before <= rank) return Step::Heap;
            limit_ = std::min(limit_, before);
        }
        running_ = &functions_[f];
        evaluate<true>(f, (UINT64_MAX << (rank % 64)) & below(limit_) & ~apart_[f]);
        floor_ = limit_;
        at_ = group;
        return Step::Ran;
    }
}

bool Scheduler::Levels::follow(ProcessId p) {
    const auto& s = owner_;
    const auto rank = rank_[p.index()];
    const auto& function = functions_[rank / 64];
    const auto component = s.activeComponent_;
    if (component != kNone32 && s.processes_[s.activeMember_].islandLevel == function.level) {
        // Every member that is ready comes after the one that runs.
        group_ = function.group;
        round_ = s.activeRound_;
        floor_ = after_[s.activeMember_];
    } else if (group_ != function.group) {
        return true;  // The sweep of another level starts with round one.
    }
    const auto round = component != s.processes_[p.index()].component
                           ? 1
                           : s.activeRound_ + (p.index() <= s.activeMember_);
    return round == round_ + (rank < floor_);
}

// What a loop member stores through the kernel meets the waits that the
// members before it have taken again, and wakes others by its own place.
void Scheduler::Levels::beforeWrite() {
    auto& s = owner_;
    for (auto left = view_.done & running_->ordered & ~rearmed_; left; left &= left - 1)
        rearm(running_->members[std::countr_zero(left)]);
    rearmed_ = view_.done;
    const auto p = running_->members[view_.member].index();
    s.activeComponent_ = s.processes_[p].component;
    s.activeMember_ = p;
    s.activeRound_ = round_;
}

void Scheduler::Levels::rearm(ProcessId p) {
    auto& s = owner_;
    const auto& binding = s.boundWaits_[p.index()];
    if (binding.sharedWithDynamic.empty())
        s.rearmComb(p);
    else
        s.waitPrepared(p, binding.wait);
}

void Scheduler::Levels::leave(std::uint32_t batch) {
    auto& s = owner_;
    auto& pending = s.islandBatches_[batch];
    for (auto f = first_; f != end_; ++f)
        for (auto rest = std::exchange(ready_[f], 0) & ~apart_[f]; rest; rest &= rest - 1) {
            const auto bit = static_cast<std::uint32_t>(std::countr_zero(rest));
            const auto p = functions_[f].members[bit].index();
            const auto group = functions_[f].group;
            const std::uint64_t round = group == kNone32        ? 0
                                        : group != group_       ? 1
                                        : f * 64 + bit < floor_ ? round_ + 1
                                                                : round_;
            auto& proc = s.processes_[p];
            ++proc.gen;
            proc.flushOnResume = true;
            pending.dirty.push_back({proc.islandLevel, p, p, proc.gen, round});
            pending.ordered = false;
            std::push_heap(pending.dirty.begin() + static_cast<std::ptrdiff_t>(pending.first),
                           pending.dirty.end());
        }
    finish();
}

void Scheduler::Levels::finish() {
    auto& s = owner_;
    s.counters_.increment(s.cWrites_, view_.writes);
    s.counters_.increment(s.cChanges_, view_.changes);
    std::fill(ready_.begin() + first_, ready_.begin() + end_, 0);
    if (std::exchange(anyApart_, false))
        std::fill(apart_.begin() + first_, apart_.begin() + end_, 0);
    s.batchLevels_ = nullptr;
}

}  // namespace kirimasim::kernel
