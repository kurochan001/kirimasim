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

void Scheduler::bindLevels(const kirima_level_module_v3& module, std::vector<ProcessId> rows,
                           bool (*ready)(void*), void* host, bool run) {
    const auto* api = kirima_get_kernel_api();
    const auto* service = static_cast<const kirima_level_api_v3*>(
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

void Scheduler::shareSlot(SlotSubscriptions& list) {
    if (list.shared) return;
    list.shared = true;
    list.changeObservers();
    if (levels_) levels_->share(static_cast<std::uint32_t>(&list - subscriptions_.data()));
}

Scheduler::Levels::Levels(Scheduler& owner, const kirima_level_module_v3& module,
                          std::vector<ProcessId> rows, bool (*ready)(void*), void* host)
    : owner_(owner), module_(module), rows_(std::move(rows)), hostReady_(ready), host_(host),
      api_(*kirima_get_kernel_api()) {
    // A level function stores in the slot itself only while it may. Any other
    // change comes here, and what it wakes decides how the next one goes.
    api_.write = [](kirima_context* c, std::uint32_t slot, std::uint32_t elem, std::uint32_t lsb,
                    std::uint32_t width, const std::uint64_t* value) -> int {
        auto& s = fromC(c).scheduler();
        if (s.levels_->stores(slot)) {
            const bool changed =
                s.levels_->store({SlotId{slot}, elem, lsb, width}, value, s.levels_->view_.ready)
                    .changed;
            ++s.levels_->view_.writes;
            s.levels_->view_.changes += changed;
            return changed ? 1 : 0;
        }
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
        s.levels_->chooseMarks(s.levels_->running_ != nullptr);
        return changed ? 1 : 0;
    };
}

bool Scheduler::Levels::allowed() const {
    return owner_.lateChanges_.empty() && !owner_.walking_ && !owner_.draining_ && ordinary();
}

bool Scheduler::Levels::ordinary() const {
    const auto& s = owner_;
    // Half of the range of the wait order is far more than one batch takes.
    return s.time_ != 0 && !s.ending_ && !s.raceOrder_ && !s.tracingRace() && !s.wallTimeLimit_ &&
           !s.parallel_ && !s.clockDomain_ && !s.liveNbaEvents_ && !s.ctx_.vpi().enabled() &&
           !s.ctx_.dump().glitches() && s.heldOf_.empty() && s.clocking_.empty() &&
           s.samplesByClock_.empty() && s.waitOrder_ < UINT64_MAX / 2 && hostReady_(host_);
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
    awake_.assign(functions_.size(), 0);
    later_.assign(functions_.size(), 0);
    placeOthers();
    watchSlots();
    if (!s.runLevels_ || (clocks_.empty() && !std::ranges::contains(large_, 1))) return;
    // The batch that starts now has left Active.
    s.levelMarks_ = true;
    s.waitingBatches_.assign(islands_.size(), 0);
    for (const auto& event : s.regions_[static_cast<int>(Region::Active)])
        if (event.kind == Kind::Island) ++s.waitingBatches_[s.islandBatches_[event.id].island];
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
        return std::tuple{bodies[f].level, bodies[f].kind,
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
        if (body.kind == KIRIMA_LEVEL_CYCLIC) {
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
            if (proc.island != body.island || proc.islandLevel != body.level ||
                proc.clocked != (body.kind == KIRIMA_LEVEL_CLOCKED) || proc.done ||
                (proc.component != kNone32) != (body.kind == KIRIMA_LEVEL_CYCLIC) || !wait.count ||
                (i && !(members_[members_.size() - 2] < p)))
                declined[body.island] = true;
            for (std::uint32_t arm = 0; arm < wait.count; ++arm) {
                const auto& item = s.preparedArms_[wait.first + arm].item;
                if ((item.edge != Edge::Any) != proc.clocked || item.guard || item.twoState)
                    declined[body.island] = true;
            }
            for (std::uint32_t bit = 0; wait.count >> bit; ++bit) {
                const auto plane = functions_[f].firstPlane + bit;
                if (plane == planes_.size()) planes_.push_back(0);
                if ((wait.count >> bit) & 1U) planes_[plane] |= UINT64_C(1) << i;
            }
        }
        functions_[f].endPlane = static_cast<std::uint32_t>(planes_.size());
        if (!opens && !(last(f - 1) < std::tuple{body.level, body.kind, functions_[f].members[0]}))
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
        if (s.processes_[p.index()].clocked) continue;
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
        const auto kind =
            static_cast<std::uint32_t>(proc.clocked                ? KIRIMA_LEVEL_CLOCKED
                                       : proc.component != kNone32 ? KIRIMA_LEVEL_CYCLIC
                                                                   : KIRIMA_LEVEL_PLAIN);
        const auto at = std::ranges::partition_point(functions, [&](const Function& f) {
            const auto place = std::pair{f.level, f.body->kind};
            const auto own = std::pair{proc.islandLevel, kind};
            return place < own || (place == own && f.members[f.body->member_count - 1].index() < p);
        });
        auto rank = static_cast<std::uint32_t>(at - functions.begin() + first) * 64;
        if (at != functions.end() && at->level == proc.islandLevel && at->body->kind == kind)
            while (at->members[rank % 64].index() < p)
                ++rank;
        after_[p] = rank;
    }
}

bool Scheduler::Levels::observed(std::uint32_t slot) const {
    const auto& s = owner_;
    const SlotId id{slot};
    return !s.slotMonitors_[slot].empty() || s.monitorSlot_[slot] || s.hasCoverageClock(id) ||
           s.hasPropertyInput(id) || s.ctx_.strengths().registered(id) || s.hasHoldStorage(id) ||
           (slot < s.modulePathSources_.size() && s.modulePathSources_[slot].count) ||
           (slot < s.timingSources_.size() && s.timingSources_[slot].count);
}

void Scheduler::Levels::watchSlots() {
    const auto& s = owner_;
    // The marks of a slot tell only of the members that wait for any change.
    const auto islandOf = [&](const BoundArm& arm) {
        const auto p = arm.process.index();
        const auto& proc = s.processes_[p];
        return rank_[p] == kNone32 || proc.clocked ? kNone32 : proc.island;
    };
    offsets_.resize(s.store_.size());
    clockOf_.assign(s.store_.size(), kNone32);
    passOf_.assign(s.processes_.size(), kNone32);
    direct_.assign(s.store_.size(), KIRIMA_LEVEL_UNWATCHED);
    looped_.assign(s.store_.size(), false);
    marks_.assign(s.store_.size(), 0);
    large_.assign(islands_.size(), 0);
    for (std::uint32_t i = 0; i < islands_.size(); ++i) {
        std::uint32_t members = 0;
        for (auto f = islands_[i].first; f != islands_[i].end; ++f)
            members += functions_[f].body->member_count;
        large_[i] = members >= 8;
    }
    for (std::uint32_t slot = 0; slot < s.store_.size(); ++slot) {
        offsets_[slot] = s.store_.layout(SlotId{slot}).offset;
        const auto& waits = s.subscriptions_[slot].bound;
        if (bindClock(slot)) continue;
        const auto island = waits.empty() ? kNone32 : islandOf(waits.front());
        if (observed(slot) || s.subscriptions_[slot].shared ||
            std::ranges::any_of(waits, [&](const BoundArm& arm) {
                return island == kNone32 || islandOf(arm) != island;
            }))
            observe(slot);
        else if (!waits.empty()) {
            direct_[slot] = island + 1;
            marks_[slot] = large_[island];
            looped_[slot] = std::ranges::any_of(waits, [&](const BoundArm& arm) {
                return functions_[rank_[arm.process.index()] / 64].group != kNone32;
            });
        }
    }
    placeReaders();
}

void Scheduler::Levels::placeReaders() {
    const auto& s = owner_;
    readers_.clear();
    firstReader_.clear();
    wordsOf_.assign(s.store_.size(), kNone32);
    std::vector<std::vector<Reader>> words;
    for (std::uint32_t slot = 0; slot < s.store_.size(); ++slot) {
        const auto& layout = s.store_.layout(SlotId{slot});
        if (direct_[slot] == KIRIMA_LEVEL_KERNEL || (layout.width <= 64 && layout.elements == 1) ||
            (layout.domain != Domain::Two && layout.domain != Domain::Four))
            continue;
        words.assign(wordsFor(layout.width), {});
        for (const auto& arm : s.subscriptions_[slot].bound) {
            const auto& part = s.preparedArms_[arm.index].item.part;
            const auto rank = rank_[arm.process.index()];
            const auto first = part.numElems ? part.firstElem : 0;
            const auto count = part.numElems ? part.numElems : layout.elements;
            const auto lsb = part.width ? part.lsb : 0;
            const auto end = lsb + (part.width ? part.width : layout.width);
            for (auto w = lsb / 64; w * 64 < end; ++w) {
                const auto low = std::max(lsb, w * 64), high = std::min(end, w * 64 + 64);
                words[w].push_back({first, first + count, mask(high - low) << (low % 64),
                                    UINT64_C(1) << (rank % 64), rank / 64});
            }
        }
        wordsOf_[slot] = static_cast<std::uint32_t>(firstReader_.size());
        for (auto& list : words) {
            firstReader_.push_back(static_cast<std::uint32_t>(readers_.size()));
            const auto place = [](const Reader& r) {
                return std::tuple{r.first, r.end, r.function, r.bits};
            };
            // Members of one function that wait for the same bits share a row.
            std::ranges::sort(list, {}, place);
            for (const auto& reader : list)
                if (readers_.size() > firstReader_.back() &&
                    place(readers_.back()) == place(reader))
                    readers_.back().members |= reader.members;
                else
                    readers_.push_back(reader);
        }
        firstReader_.push_back(static_cast<std::uint32_t>(readers_.size()));
    }
}

Scheduler::Levels::Stored Scheduler::Levels::store(SlotBits at, const std::uint64_t* value,
                                                   std::uint64_t* marks) {
    auto& store = owner_.store_;
    const auto& layout = store.layout(at.slot);
    const auto lsb = at.width ? at.lsb : 0;
    const auto end = lsb + (at.width ? at.width : layout.width);
    const bool four = layout.domain == Domain::Four, known = four && store.approximateTwoState();
    const unsigned planes = four ? 2 : 1;
    auto* element = store.element(at.slot, at.elem);
    const auto* readers = firstReader_.data() + wordsOf_[at.slot.index()];
    Stored stored;
    for (auto w = lsb / 64; w * 64 < end; ++w) {
        const auto low = std::max(lsb, w * 64), count = std::min(end, w * 64 + 64) - low;
        const auto bits = mask(count) << (low % 64);
        auto a = readField(value, planes, low - lsb, count) << (low % 64);
        auto b = four ? readField(value + 1, planes, low - lsb, count) << (low % 64) : 0;
        if (known) {
            a &= ~b;
            b = 0;
        }
        auto* word = element + std::size_t{w} * planes;
        const auto changed = ((word[0] ^ a) & bits) | (four ? (word[1] ^ b) & bits : 0);
        if (!changed) continue;
        stored.changed = true;
        word[0] = (word[0] & ~bits) | a;
        if (four) word[1] = (word[1] & ~bits) | b;
        for (auto r = readers[w]; r != readers[w + 1]; ++r) {
            const auto& reader = readers_[r];
            if (!(changed & reader.bits) || at.elem < reader.first || at.elem >= reader.end)
                continue;
            marks[reader.function] |= reader.members;
            stored.woke = true;
        }
    }
    return stored;
}

// What a store of a level function does itself, for the writes of the others:
// the members wake in the batch that islandBatch() gives. While a batch of the
// island runs behind other work, that is the next one.
bool Scheduler::Levels::deliver(SlotId slot, const SlotLayout& layout, std::uint32_t elem,
                                std::uint32_t lsb, std::uint32_t width, const std::uint64_t* old,
                                const std::uint64_t* now) {
    auto& s = owner_;
    const auto island = direct_[slot.index()] - 1;
    const bool running =
        s.runningBatch_ != kNone32 && s.islandBatches_[s.runningBatch_].island == island;
    if ((running && !s.batchLevels_) || !ordinary()) return false;
    const bool here = running && activeEmpty();
    // The place of a member of a loop depends on the one that runs.
    if (looped_[slot.index()] && (here || s.activeComponent_ != kNone32)) return false;
    if (!here && !markable(island)) return false;
    bool woke = false;
    const auto wake = [&](std::uint32_t f, std::uint64_t members) {
        if (here) {
            at_ = std::min(at_, f);
        } else if (running) {
            members &= ~(ready_[f] | apart_[f]);  // Awake, and not evaluated since.
            later_[f] |= members;
            woke |= members != 0;
            return;
        }
        ready_[f] |= members;
        woke = true;
    };
    const unsigned planes = layout.domain == Domain::Four ? 2 : 1;
    const auto changes = [&](std::uint32_t w) {
        const auto* x = old + std::size_t{w} * planes;
        const auto* y = now + std::size_t{w} * planes;
        return (x[0] ^ y[0]) | (planes == 2 ? x[1] ^ y[1] : 0);
    };
    if (wordsOf_[slot.index()] == kNone32) {
        const auto changed = changes(0);
        for (auto m = module_.first[slot.index()]; m != module_.first[slot.index() + 1]; ++m)
            if (changed & module_.marks[m].bits)
                wake(module_.marks[m].function, module_.marks[m].members);
    } else {
        const auto* readers = firstReader_.data() + wordsOf_[slot.index()];
        for (auto w = lsb / 64; w * 64 < lsb + width; ++w)
            if (const auto changed = changes(w))
                for (auto r = readers[w]; r != readers[w + 1]; ++r)
                    if ((changed & readers_[r].bits) && elem >= readers_[r].first &&
                        elem < readers_[r].end)
                        wake(readers_[r].function, readers_[r].members);
    }
    if (woke && !here) {
        mark(s.islandBatch(island));
        anyLater_ |= running;
    }
    return true;
}

// A clock: the clocked members that wait on the slot wait for the edges of the
// same bit. The kernel then finds the edge once for all of them.
bool Scheduler::Levels::bindClock(std::uint32_t slot) {
    const auto& s = owner_;
    const auto& waits = s.subscriptions_[slot].bound;
    const auto& layout = s.store_.layout(SlotId{slot});
    if (observed(slot) || layout.width > 64 || layout.elements != 1 ||
        (layout.domain != Domain::Two && layout.domain != Domain::Four))
        return false;
    const auto inPass = [&](const BoundArm& arm) {
        const auto p = arm.process.index();
        return rank_[p] != kNone32 && s.processes_[p].clocked;
    };
    // For fewer members a pass saves less than it costs.
    if (std::ranges::count_if(waits, inPass) < 4) return false;
    Clock clock;
    clock.island = s.processes_[std::ranges::find_if(waits, inPass)->process.index()].island;
    bool placed = false;
    for (const auto& arm : waits) {
        const auto p = arm.process.index();
        const auto& proc = s.processes_[p];
        const auto& item = s.preparedArms_[arm.index].item;
        if (item.twoState) return false;  // The wakes below compare stored bits.
        if (proc.island != clock.island) {
            if (inPass(arm)) return false;
            clock.outside.push_back(arm);
        } else if (proc.clocked) {
            if (item.edge == Edge::Any || (placed && clock.bit != item.part.lsb)) return false;
            placed = true;
            clock.bit = item.part.lsb;
        } else if (rank_[p] == kNone32) {
            clock.others.push_back(arm);
        } else {
            const auto bits = mask(item.part.width ? item.part.width : layout.width)
                              << (item.part.width ? item.part.lsb : 0);
            clock.wakes.push_back({bits, UINT64_C(1) << (rank_[p] % 64), rank_[p] / 64});
        }
    }
    if (s.subscriptions_[slot].shared || !clock.outside.empty()) keepOrders(slot);
    direct_[slot] = KIRIMA_LEVEL_KERNEL;
    clockOf_[slot] = static_cast<std::uint32_t>(clocks_.size());
    for (const auto edge : {Edge::Pos, Edge::Neg}) {
        (edge == Edge::Pos ? clock.rise : clock.fall) = static_cast<std::uint32_t>(passes_.size());
        passes_.push_back({{}, slot, 0, 0, edge, false, clock.island});
    }
    clocks_.push_back(std::move(clock));
    return true;
}

bool Scheduler::Levels::edge(SlotId slot, const SlotLayout& layout, const std::uint64_t* old,
                             const std::uint64_t* now) {
    const auto& clock = clocks_[clockOf_[slot.index()]];
    const bool four = layout.domain == Domain::Four;
    const auto level = [&](const std::uint64_t* v) {
        return four && (v[1] >> clock.bit & 1U) ? 1 : v[0] >> clock.bit & 1U ? 2 : 0;
    };
    const auto from = level(old), to = level(now);
    const auto pass = to > from ? clock.rise : to < from ? clock.fall : kNone32;
    // Members that still wait to run since the last such edge do not wake.
    if (pass != kNone32 && passes_[pass].due) return false;
    // The change is being told of now, so a walk is under way.
    if (owner_.batchLevels_ != this && (!ordinary() || leftBatch(clock.island))) return false;
    if (!clock.outside.empty() || !owner_.subscriptions_[slot.index()].entries.empty())
        return edgeInTurn(clock, pass, slot, layout, old, now);
    const auto changed = (old[0] ^ now[0]) | (four ? old[1] ^ now[1] : 0);
    const auto wake = [&](ProcessId p) {
        const auto& bind = owner_.boundWaits_[p.index()];
        if (bind.order && bind.generation == owner_.processes_[p.index()].gen) owner_.wake(p, true);
    };
    for (const auto& w : clock.wakes)
        if (changed & w.bits) wake(functions_[w.function].members[std::countr_zero(w.members)]);
    for (const auto& arm : clock.others)
        if (arm.anyBits & changed) wake(arm.process);
    if (pass != kNone32) wakePass(pass);
    return true;
}

// The same for a clock that others wait for too. What it wakes is queued in the
// order of all these waits, so an outside process ends the batch before it.
bool Scheduler::Levels::edgeInTurn(const Clock& clock, std::uint32_t id, SlotId slot,
                                   const SlotLayout& layout, const std::uint64_t* old,
                                   const std::uint64_t* now) {
    auto& s = owner_;
    auto& list = s.subscriptions_[slot.index()];
    const auto waits = [&](const Subscription& sub) {
        return s.processes_[sub.process.index()].gen == sub.gen;
    };
    // A condition can call any function: the ordinary path evaluates it.
    for (std::size_t i = 0; i < list.entries.size(); ++i)
        if (waits(list.entries[i]) && list.entries[i].prepared == UINT32_MAX &&
            list.dynamic[i].guard)
            return false;
    turns_.clear();
    const auto take = [&](ProcessId p, bool outside) {
        const auto& bind = s.boundWaits_[p.index()];
        if (bind.order && bind.generation == s.processes_[p.index()].gen)
            turns_.push_back({bind.order, p, bind.generation, outside});
    };
    const auto matches = [&](std::uint32_t match) {
        return s.preparedMatches(match, slot, layout, 0, 0, layout.width, old, now);
    };
    const auto changed = (old[0] ^ now[0]) | (layout.domain == Domain::Four ? old[1] ^ now[1] : 0);
    for (const auto& w : clock.wakes)
        if (changed & w.bits)
            take(functions_[w.function].members[std::countr_zero(w.members)], false);
    for (const auto& arm : clock.others)
        if (arm.anyBits & changed) take(arm.process, false);
    for (const auto& arm : clock.outside)
        if (matches(s.preparedArms_[arm.index].match)) take(arm.process, true);
    std::size_t keep = 0;
    for (std::size_t i = 0; i < list.entries.size(); ++i) {
        const auto sub = list.entries[i];
        if (!waits(sub)) continue;
        if (sub.prepared == UINT32_MAX
                ? s.slotEventMatches(list.dynamic[i], slot, layout, 0, 0, layout.width, old, now)
                : matches(sub.prepared))
            turns_.push_back({sub.order, sub.process, sub.gen, true});
        else
            list.retain(keep++, i);
    }
    list.entries.resize(keep);
    std::ranges::sort(turns_, {}, &Turn::order);

    std::uint32_t next = 0, before = 0;
    std::uint64_t base = 0;
    if (id != kNone32) {
        if (!current(passes_[id]) || !placeTurns(passes_[id])) buildPass(id);
        base = s.islandOrder_ + 1;
        s.islandOrder_ += passes_[id].count;
    }
    const auto wakeUntil = [&](std::uint32_t turn) {
        if (id == kNone32) return;
        const auto& rows = passes_[id].rows;
        const auto first = next;
        while (next != rows.size() && rows[next].turn <= turn)
            ++next;
        wakeRows(id, first, next, base);
    };
    for (const auto& turn : turns_) {
        if (turn.outside) wakeUntil(before++);
        // Another change that the same process waits for has ended its wait.
        if (s.processes_[turn.process.index()].gen == turn.gen) s.wake(turn.process, true);
    }
    wakeUntil(before);
    turns_.clear();
    return true;
}

// Finds the outside waits that come before each row. False when rows that ran in
// two batches come into one, where they may share calls.
bool Scheduler::Levels::placeTurns(Pass& pass) const {
    std::uint32_t before = 0, last = 0, lastTurn = 0;
    auto turn = turns_.begin();
    for (auto& row : pass.rows) {
        const auto order = row.stamp ? row.stamp : owner_.boundWaits_[row.process].order;
        for (; turn != turns_.end() && turn->order < order; ++turn)
            before += turn->outside;
        if (&row != pass.rows.data() && row.turn != lastTurn && before == last) return false;
        lastTurn = std::exchange(row.turn, last = before);
    }
    return true;
}

// Whether a member of the island that wakes now goes to a running batch that
// has taken the ordinary path.
bool Scheduler::Levels::leftBatch(std::uint32_t island) const {
    const auto running = owner_.runningBatch_;
    return running != kNone32 && activeEmpty() && owner_.islandBatches_[running].island == island;
}

// The members that an edge wakes now, in the order of their waits. One that is
// awake already is missing, and the next edge has to look again.
void Scheduler::Levels::buildPass(std::uint32_t id) {
    auto& s = owner_;
    auto& pass = passes_[id];
    settleOrders();
    auto& list = s.subscriptions_[pass.slot];
    s.orderBoundArms(list);
    pass.rows.clear();
    pass.count = 0;
    pass.valid = true;
    struct Member {
        std::uint32_t process, turn, level;
    };
    std::vector<Member> members;
    std::uint32_t before = 0;
    auto turn = turns_.begin();
    for (const auto& arm : list.bound) {
        const auto p = arm.process.index();
        const auto edge = s.preparedArms_[arm.index].item.edge;
        if (!s.processes_[p].clocked || s.processes_[p].island != pass.island ||
            (edge != pass.edge && edge != Edge::Both))
            continue;
        const auto& bind = s.boundWaits_[p];
        if (!bind.order || bind.generation != s.processes_[p].gen || marked(arm.process)) {
            pass.valid = false;
            continue;
        }
        if (!members.empty() && members.back().process == p) continue;
        for (; turn != turns_.end() && turn->order < bind.order; ++turn)
            before += turn->outside;
        if (passOf_[p] != kNone32) passes_[passOf_[p]].valid = passOf_[p] == id && pass.valid;
        passOf_[p] = id;
        members.push_back({p, before, s.processes_[p].islandLevel});
    }
    std::ranges::stable_sort(members, {},
                             [](const Member& m) { return std::pair{m.turn, m.level}; });
    auto last = kNone32;
    for (const auto& [p, turns, level] : members) {
        const auto rank = rank_[p];
        const auto place = pass.count++;
        if (rank != kNone32 && last != kNone32 && rank > last && rank / 64 == last / 64 &&
            pass.rows.back().turn == turns)
            pass.rows.back().members |= UINT64_C(1) << (rank % 64);
        else
            pass.rows.push_back({rank == kNone32 ? kNone32 : rank / 64, p, level, place,
                                 rank == kNone32 ? 0 : UINT64_C(1) << (rank % 64), 0, turns});
        last = rank;
    }
}

// Whether the rows are the members that wait for the edge now.
bool Scheduler::Levels::current(const Pass& pass) const {
    // A member that ran from the heap may not wait again yet.
    return pass.valid && std::ranges::none_of(pass.rows, [&](const Row& row) {
               const auto& bind = owner_.boundWaits_[row.process];
               return row.function == kNone32 &&
                      (!bind.order || bind.generation != owner_.processes_[row.process].gen);
           });
}

void Scheduler::Levels::wakePass(std::uint32_t id) {
    auto& pass = passes_[id];
    // Rows that an outside wait has kept apart may share calls now.
    if (!current(pass) || (!pass.rows.empty() && pass.rows.front().turn != pass.rows.back().turn))
        buildPass(id);
    const auto base = owner_.islandOrder_ + 1;
    owner_.islandOrder_ += pass.count;
    wakeRows(id, 0, static_cast<std::uint32_t>(pass.rows.size()), base);
}

void Scheduler::Levels::wakeRows(std::uint32_t id, std::uint32_t first, std::uint32_t end,
                                 std::uint64_t base) {
    if (first == end) return;
    auto& s = owner_;
    auto& pass = passes_[id];
    auto& pending = mark(s.islandBatch(pass.island));
    for (auto i = first; i != end; ++i) {
        auto& row = pass.rows[i];
        const auto order = (base + row.place) | (UINT64_C(1) << 63);
        row.stamp = 0;  // The wait is over.
        if (row.function == kNone32) {
            auto& proc = s.processes_[row.process];
            ++proc.gen;
            proc.flushOnResume = true;
            pending.dirty.push_back({row.level, row.process, order, proc.gen, 0});
            pending.ordered = false;
            std::push_heap(pending.dirty.begin() + static_cast<std::ptrdiff_t>(pending.first),
                           pending.dirty.end());
            continue;
        }
        awake_[row.function] |= row.members;
        ++pass.due;
        const auto place = std::ranges::upper_bound(
            pending.rows.begin() + static_cast<std::ptrdiff_t>(pending.nextRow), pending.rows.end(),
            std::pair{row.level, order}, {},
            [](const ClockedRow& r) { return std::pair{r.level, r.order}; });
        pending.rows.insert(place, {order, row.level, id, i});
    }
}

void Scheduler::Levels::runRow() {
    auto& s = owner_;
    auto& pending = s.islandBatches_[batch_];
    const auto due = pending.rows[pending.nextRow++];
    auto& row = passes_[due.pass].rows[due.row];
    awake_[row.function] &= ~row.members;
    const auto& body = *functions_[row.function].body;
    // Every call fits: a member assigns at most once at each place.
    if (nbas_.size() < nbaCount_ + body.nbas) nbas_.resize(2 * (nbaCount_ + body.nbas));
    if (words_.size() < wordCount_ + body.words) words_.resize(2 * (wordCount_ + body.words));
    view_.nbas = nbas_.data();
    view_.words = words_.data();
    view_.nba_count = nbaCount_;
    view_.word_count = wordCount_;
    evaluate<false>(row.function, row.members);
    row.stamp = s.waitOrder_ + 1;
    s.waitOrder_ += static_cast<std::uint64_t>(std::popcount(row.members));
    stamped_ = true;
    --passes_[due.pass].due;
    queueNbas();
}

void Scheduler::Levels::storeOrders() {
    stamped_ = false;
    for (auto& pass : passes_)
        for (auto& row : pass.rows) {
            auto order = std::exchange(row.stamp, 0);
            if (!order) continue;
            for (auto left = row.members; left; left &= left - 1)
                owner_.boundWaits_[functions_[row.function].members[std::countr_zero(left)].index()]
                    .order = order++;
        }
}

void Scheduler::Levels::observe(std::uint32_t slot) {
    settleOrders();
    if (slot >= direct_.size()) return;
    const bool clock = std::exchange(clockOf_[slot], kNone32) != kNone32;
    marks_[slot] = 0;
    if (std::exchange(direct_[slot], KIRIMA_LEVEL_KERNEL) == KIRIMA_LEVEL_KERNEL && !clock) return;
    keepOrders(slot);
}

void Scheduler::Levels::share(std::uint32_t slot) {
    if (slot < clockOf_.size() && clockOf_[slot] != kNone32)
        keepOrders(slot);
    else
        observe(slot);
}

// From now on the readers' places among all waits for the slot matter.
void Scheduler::Levels::keepOrders(std::uint32_t slot) {
    for (const auto& arm : owner_.subscriptions_[slot].bound)
        if (const auto rank = rank_[arm.process.index()];
            rank != kNone32 && !owner_.processes_[arm.process.index()].clocked)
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
        if (rank == kNone32 || entry.iteration > 1 || proc.clocked) {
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
    batch_ = batch;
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
             0,
             nullptr,
             nullptr,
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
    if constexpr (Loop) dropLater(at);
    chooseMarks(Loop);
    if constexpr (Loop) {
        view_.window = members;
        view_.done = rearmed_ = 0;
    }
    // Running again discards what a member has not reported yet
    // (SCHEDULER_SPEC 15.3), as executeMember does. No member of a loop reports.
    if constexpr (!Loop)
        if (s.pendingProcesses_) [[unlikely]]
            for (auto left = members; left; left &= left - 1)
                s.flushReports(function.members[std::countr_zero(left)]);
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
        dropLater(at);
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
        s.rearmComb(function.members[std::countr_zero(ordered)]);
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

void Scheduler::Levels::queueNbas() {
    auto& s = owner_;
    const auto first = std::exchange(nbaCount_, view_.nba_count);
    wordCount_ = view_.word_count;
    const auto count = nbaCount_ - first;
    if (!count) return;
    s.waitingSlotNbas_ += count;
    s.counters_.increment(s.cNbaScheduled_, count);
    const auto held = s.slotNbas_.size() + nbaCount_;
    if (held > s.counters_.value(s.cNbaSlotPeak_)) s.counters_.set(s.cNbaSlotPeak_, held);
    // One event stands for assignments that follow each other. No function
    // runs while an older one waits for an event, which would come between.
    const auto& queue = s.regions_[static_cast<int>(Region::Nba)];
    if (!queue.empty() && queue.back().kind == Kind::NbaBatch) {
        runs_[queue.back().id].count += count;
        return;
    }
    runs_.push_back({first, count});
    s.enqueueRegion(Region::Nba,
                    {Kind::NbaBatch, Region::Nba, static_cast<std::uint32_t>(runs_.size() - 1), 0});
}

// Whether what wakes in an island may wait as bits: only its last batch takes
// them, and no other one may wait, as a member that it has woken would be
// marked again.
bool Scheduler::Levels::markable(std::uint32_t island) const {
    const auto& s = owner_;
    if (!s.waitingBatches_[island]) return true;
    if (s.waitingBatches_[island] != 1) return false;
    const auto& last = s.regions_[static_cast<int>(Region::Active)].back();
    return last.kind == Kind::Island && s.islandBatches_[last.id].island == island &&
           !s.islandBatches_[last.id].phase;
}

void Scheduler::Levels::apply(const Event& event) {
    auto& s = owner_;
    auto& run = runs_[event.id];
    const auto first = run.first;
    auto count = run.count;
    // Each assignment is an event of the time slot, and those past the limit
    // do not run. The first one is counted already.
    if (const auto limit = s.limits_.maxSlotEvents;
        limit && limit - s.eventsThisSlot_ < count - 1) {
        count = limit - s.eventsThisSlot_ + 1;
        run.first += count;
        run.count -= count;
        s.regions_[static_cast<int>(s.executingRegion_)].push_front(event);
        s.occupiedRegions_ |= s.regionBit(s.executingRegion_);
    }
    const bool direct = allowed();
    s.eventsThisSlot_ += count - 1;
    s.counters_.increment(s.cEvents_[static_cast<int>(event.origin)], count - 1);
    std::uint64_t writes = 0, changes = 0;
    for (auto i = first; i != first + count && !s.ending_; ++i) {
        const auto& n = nbas_[i];
        const SlotId slot{n.slot};
        const auto& layout = s.store_.layout(slot);
        const bool four = layout.domain == Domain::Four;
        const std::uint64_t value[] = {n.a, n.b};
        if (n.width <= 64 && layout.width <= 64 && layout.elements == 1) {
            auto* words = s.store_.domainWords(layout.domain).data() + offsets_[n.slot];
            const auto bits = mask(n.width) << n.lsb;
            const auto a = (n.a << n.lsb) & bits, b = four ? (n.b << n.lsb) & bits : 0;
            const auto changed = ((words[0] ^ a) & bits) | (four ? (words[1] ^ b) & bits : 0);
            if (!changed) {
                ++writes;
                continue;
            }
            const auto own = direct_[n.slot];
            const bool plain = own == KIRIMA_LEVEL_UNWATCHED;
            if (direct && (plain || (own != KIRIMA_LEVEL_KERNEL && markable(own - 1)))) {
                ++writes;
                ++changes;
                words[0] = (words[0] & ~bits) | a;
                if (four) words[1] = (words[1] & ~bits) | b;
                bool woke = false;
                for (auto m = module_.first[n.slot]; m != module_.first[n.slot + 1]; ++m) {
                    const auto& row = module_.marks[m];
                    if (!(changed & row.bits)) continue;
                    ready_[row.function] |= row.members;
                    woke = true;
                }
                if (woke) mark(s.islandBatch(own - 1));
                continue;
            }
        } else if (const auto own = direct_[n.slot];
                   direct && wordsOf_[n.slot] != kNone32 &&
                   (own == KIRIMA_LEVEL_UNWATCHED ||
                    (own != KIRIMA_LEVEL_KERNEL && markable(own - 1)))) {
            const auto stored = store({slot, n.elem, n.lsb, n.width},
                                      n.width > 64 ? words_.data() + n.a : value, ready_.data());
            ++writes;
            changes += stored.changed;
            if (stored.woke) mark(s.islandBatch(own - 1));
            continue;
        } else if (n.width <= 64) {
            const auto planes = four ? 2U : 1U;
            const auto* words = s.store_.element(slot, n.elem);
            if (equalBits(words, planes, n.lsb, value, 1, 0, n.width) &&
                (!four || equalBits(words + 1, planes, n.lsb, value + 1, 1, 0, n.width))) {
                ++writes;
                continue;
            }
        }
        s.write({slot, n.elem, n.lsb, n.width}, n.width > 64 ? words_.data() + n.a : value);
    }
    s.counters_.increment(s.cWrites_, writes);
    s.counters_.increment(s.cChanges_, changes);
    s.nbasApplied(count);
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
        s.rearmComb(running_->members[std::countr_zero(left)]);
    rearmed_ = view_.done;
    const auto p = running_->members[view_.member].index();
    s.activeComponent_ = s.processes_[p].component;
    s.activeMember_ = p;
    s.activeRound_ = round_;
}

void Scheduler::Levels::leave(std::uint32_t batch) {
    rowsToHeap(batch);
    for (auto f = first_; f != end_; ++f) {
        dropLater(f);
        for (auto rest = std::exchange(ready_[f], 0) & ~apart_[f]; rest; rest &= rest - 1) {
            const auto bit = static_cast<std::uint32_t>(std::countr_zero(rest));
            const auto group = functions_[f].group;
            const std::uint64_t round = group == kNone32        ? 0
                                        : group != group_       ? 1
                                        : f * 64 + bit < floor_ ? round_ + 1
                                                                : round_;
            toHeap(batch, f, bit, round, functions_[f].members[bit].index());
        }
    }
    finish();
}

void Scheduler::Levels::toHeap(std::uint32_t batch, std::uint32_t f, std::uint32_t bit,
                               std::uint64_t round, std::uint64_t order) {
    auto& s = owner_;
    auto& pending = s.islandBatches_[batch];
    const auto p = functions_[f].members[bit].index();
    auto& proc = s.processes_[p];
    ++proc.gen;
    proc.flushOnResume = true;
    pending.dirty.push_back({proc.islandLevel, p, order, proc.gen, round});
    pending.ordered = false;
    std::push_heap(pending.dirty.begin() + static_cast<std::ptrdiff_t>(pending.first),
                   pending.dirty.end());
}

// The rows of a batch that takes the ordinary path. Each member keeps its place.
void Scheduler::Levels::rowsToHeap(std::uint32_t batch) {
    auto& pending = owner_.islandBatches_[batch];
    for (; pending.nextRow != pending.rows.size(); ++pending.nextRow) {
        const auto due = pending.rows[pending.nextRow];
        auto& pass = passes_[due.pass];
        const auto& row = pass.rows[due.row];
        awake_[row.function] &= ~row.members;
        pass.valid = false;
        --pass.due;
        auto order = due.order;
        for (auto left = row.members; left; left &= left - 1)
            toHeap(batch, row.function, static_cast<std::uint32_t>(std::countr_zero(left)), 0,
                   order++);
    }
}

void Scheduler::Levels::unmark(std::uint32_t batch) {
    rowsToHeap(batch);
    if (!owner_.islandBatches_[batch].marked) return;
    const auto [first, end] = islands_[owner_.islandBatches_[batch].island];
    for (auto f = first; f != end; ++f)
        for (auto rest = std::exchange(ready_[f], 0); rest; rest &= rest - 1)
            toHeap(batch, f, static_cast<std::uint32_t>(std::countr_zero(rest)),
                   functions_[f].group == kNone32 ? 0 : 1,
                   functions_[f].members[std::countr_zero(rest)].index());
}

void Scheduler::Levels::finish() {
    auto& s = owner_;
    s.counters_.increment(s.cWrites_, view_.writes);
    s.counters_.increment(s.cChanges_, view_.changes);
    std::fill(ready_.begin() + first_, ready_.begin() + end_, 0);
    // The marks for the next batch of the island.
    if (std::exchange(anyLater_, false))
        std::swap_ranges(ready_.begin() + first_, ready_.begin() + end_, later_.begin() + first_);
    if (std::exchange(anyApart_, false))
        std::fill(apart_.begin() + first_, apart_.begin() + end_, 0);
    s.batchLevels_ = nullptr;
}

}  // namespace kirimasim::kernel
