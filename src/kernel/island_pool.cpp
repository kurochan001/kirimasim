// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "island_pool.h"

#include <algorithm>
#include <bit>
#include <new>
#include <stdexcept>
#include <system_error>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/model_abi.h"

namespace kirimasim::kernel {

void Scheduler::bindParallel(std::uint32_t threads, std::vector<IndependentMember> members,
                             bool (*ready)(void*), void* host) noexcept {
    if (threads < 2 || members.size() < 2 || !ready || parallel_) return;
    try {
        auto pool = std::make_unique<IslandPool>(*this, std::move(members), ready, host);
        if (pool->start(threads)) parallel_ = std::move(pool);
    } catch (const std::system_error&) {
        // A partially started pool joins its workers on destruction.
        return;
    } catch (const std::bad_alloc&) {
        // Worker storage is optional. Keep the original execution path.
        return;
    } catch (const std::length_error&) {
        return;
    }
}

bool Scheduler::commitParallel(ProcessId id, ResumeFn body) {
    return parallel_ && parallel_->commit(id, body);
}

void Scheduler::IslandPool::Task::record(bool nba, std::uint32_t slot, std::uint32_t elem,
                                         std::uint32_t offset, std::uint32_t bits,
                                         const std::uint64_t* value) noexcept {
    if (recorded || nba != member->nba || slot != member->output.index() || elem || !value) {
        failed = true;
        return;
    }
    lsb = offset;
    width = bits;
    output = {value[0], four ? value[1] : 0};
    recorded = true;
}

Scheduler::IslandPool::IslandPool(Scheduler& owner, std::vector<IndependentMember> members,
                                  bool (*ready)(void*), void* host)
    : owner_(owner), members_(std::move(members)), byProcess_(owner.processes_.size()),
      ready_(ready), host_(host) {
    // No callback forwards the opaque pointer to the live kernel. The
    // verifier and the binding together restrict the generated entry to
    // scalar reads, one write or NBA and the ending check following it.
    api_.slot_words = [](kirima_context* ctx, std::uint32_t slot, std::uint32_t elem) {
        auto& task = *reinterpret_cast<Task*>(ctx);
        const auto& reads = task.member->reads;
        auto at = std::ranges::find(reads, SlotId{slot});
        if (elem || at == reads.end()) {
            task.failed = true;
            return task.invalidRead.data();
        }
        return task.inputs[at - reads.begin()].data();
    };
    api_.write = [](kirima_context* ctx, std::uint32_t slot, std::uint32_t elem, std::uint32_t lsb,
                    std::uint32_t width, const std::uint64_t* value) {
        reinterpret_cast<Task*>(ctx)->record(false, slot, elem, lsb, width, value);
        return 0;
    };
    api_.schedule_nba = [](kirima_context* ctx, std::uint32_t process, std::uint32_t slot,
                           std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                           const std::uint64_t* value, std::uint64_t delay) {
        auto& task = *reinterpret_cast<Task*>(ctx);
        if (process != task.entry.process || delay) task.failed = true;
        task.record(true, slot, elem, lsb, width, value);
    };
    api_.ending = [](kirima_context* ctx) -> int { return reinterpret_cast<Task*>(ctx)->failed; };
}

bool Scheduler::IslandPool::start(std::uint32_t threads) {
    const auto scalar = [&](SlotId slot) {
        if (slot.index() >= owner_.store_.size()) return false;
        const auto& layout = owner_.store_.layout(slot);
        return layout.elements == 1 && layout.width <= 64 &&
               (layout.domain == Domain::Two || layout.domain == Domain::Four);
    };
    std::size_t widest = 0;
    plans_.resize(owner_.registeredIslands_.size());
    // Partition the binding order into independent groups in one pass.
    // Group identifiers are unique process indices. A slot stamp belongs
    // only to that group, so starting a new group needs no table clear.
    struct Access {
        std::uint32_t reader = UINT32_MAX, writer = UINT32_MAX;
    };
    std::vector<Access> slots(owner_.store_.size());
    std::uint32_t island = UINT32_MAX, group = UINT32_MAX;
    for (const auto& member : members_) {
        const auto p = member.process.index();
        if (p >= byProcess_.size() || byProcess_[p].member || !member.native ||
            !scalar(member.output) || !std::ranges::all_of(member.reads, scalar))
            return false;
        const auto& proc = owner_.processes_[p];
        if (proc.island >= plans_.size() || proc.component != UINT32_MAX ||
            proc.clocked != member.nba)
            return false;
        auto& plan = plans_[proc.island];
        if (!proc.continuous) plan.minimum = 2;
        ++plan.members;
        plan.work += member.instructions;
        widest = std::max(widest, member.reads.size());
        auto& output = slots[member.output.index()];
        if (island != proc.island || output.writer == group || output.reader == group ||
            std::ranges::any_of(member.reads,
                                [&](SlotId s) { return slots[s.index()].writer == group; })) {
            island = proc.island;
            group = p;
        }
        output.writer = group;
        for (auto s : member.reads)
            slots[s.index()].reader = group;
        byProcess_[p] = {&member, group};
    }
    // Do not start workers that no batch could use. A fused evaluator
    // can have a lower minimum than the ordinary continuous path.
    std::size_t largest = 0;
    for (const auto& plan : plans_) {
        if (plan.members < plan.minimum && !owner_.combFusion_) continue;
        largest = std::max(largest, lanes(plan.members, plan.work));
    }
    const auto capacity =
        std::min<std::size_t>({threads, std::thread::hardware_concurrency(), largest, kWindow});
    if (capacity < 2) return false;
    for (auto& task : tasks_)
        task.inputs.resize(widest);
    // Allocate once before any thread takes a reference to its worker.
    workers_ = std::vector<Worker>(capacity - 1);
    for (; created_ < workers_.size(); ++created_) {
        workers_[created_].thread = std::thread([this, rank = created_] {
            auto& worker = workers_[rank];
            for (;;) {
                worker.start.acquire();
                if (worker.stop) break;
                evaluate(rank + 1);
                // The last arrival acquires all earlier publications and
                // wakes the owner once, regardless of the number of lanes.
                if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) finished_.release();
            }
        });
    }
    bindFused();
    return true;
}

Scheduler::IslandPool::~IslandPool() {
    for (std::size_t i = 0; i < created_; ++i) {
        workers_[i].stop = true;
        workers_[i].start.release();
    }
    for (std::size_t i = 0; i < created_; ++i)
        workers_[i].thread.join();
}

void Scheduler::IslandPool::Task::evaluate(const kirima_kernel_api& api) noexcept {
    kirima_model_activation activation{&api, entry.process, 0, nullptr, nullptr};
    const auto result = body(reinterpret_cast<kirima_context*>(this), &activation);
    if (result != KIRIMA_DONE || !recorded) failed = true;
}

void Scheduler::IslandPool::evaluate(std::size_t rank) noexcept {
    if (fused_ && fused_->active) {
        fused_->active->evaluate(nullptr, &fused_->lanes[rank].batch);
        return;
    }
    // Give each lane a contiguous range of private records. Adjacent
    // workers share at most one cache line at the range boundary.
    const auto first = count_ * rank / participants_;
    const auto last = count_ * (rank + 1) / participants_;
    for (auto i = first; i < last; ++i)
        tasks_[i].evaluate(api_);
}

bool Scheduler::IslandPool::allowed() const {
    const auto& s = owner_;
    return !s.ending_ && !s.raceOrder_ && !s.tracingRace() && !s.wallTimeLimit_ &&
           !s.liveNbaEvents_ && !s.ctx_.vpi().enabled() && !s.ctx_.dump().glitches() &&
           s.heldOf_.empty() && s.clocking_.empty() && s.samplesByClock_.empty() &&
           s.lateChanges_.empty() && !s.walking_ && !s.draining_ && ready_(host_);
}

bool Scheduler::IslandPool::current(const DirtyMember& entry) const {
    const auto& proc = owner_.processes_[entry.process];
    return !proc.done && proc.gen == entry.generation && proc.pending.empty() &&
           !proc.hasWaitResources() && !proc.resuming;
}

bool Scheduler::IslandPool::append(const DirtyMember& entry) {
    if (entry.process >= byProcess_.size()) return false;
    const auto& binding = byProcess_[entry.process];
    const auto* member = binding.member;
    if (!member || !current(entry)) return false;
    // A subset in increasing process order cannot repeat a member.
    // Across group boundaries or in notification order, check the actual
    // prefix instead. The live heap alone determines which entries run.
    if (!count_) {
        oneGroup_ = true;
    } else if (oneGroup_ && tasks_[count_ - 1].entry.process < entry.process &&
               byProcess_[tasks_[0].entry.process].group == binding.group) {
        owner_.parallelActivity_.certifiedPairs += count_;
    } else {
        oneGroup_ = false;
        for (std::size_t k = 0; k < count_; ++k) {
            if (conflict(*tasks_[k].member, *member)) return false;
        }
    }
    auto& task = tasks_[count_++];
    task.entry = entry;
    task.member = member;
    return true;
}

void Scheduler::IslandPool::snapshot(Task& task) const {
    const auto* member = task.member;
    task.body =
        member->known && owner_.runningKnownIsland_ != UINT32_MAX ? member->known : member->native;
    task.four = owner_.store_.layout(member->output).domain == Domain::Four;
    task.failed = task.recorded = false;
    for (std::size_t i = 0; i < member->reads.size(); ++i) {
        const auto slot = member->reads[i];
        std::copy_n(owner_.store_.element(slot, 0), owner_.store_.layout(slot).elemWords,
                    task.inputs[i].begin());
    }
}

void Scheduler::IslandPool::discard() noexcept {
    owner_.parallelActivity_.discarded += count_ - next_;
    count_ = next_ = 0;
    owner_.parallelPending_ = false;
}

bool Scheduler::IslandPool::History::enter() {
    if (!skip) return true;
    --skip;
    return false;
}

bool Scheduler::IslandPool::History::admit(bool qualified, std::size_t work) {
    if (qualified && work >= 2 * kLaneWork) {
        misses = skip = 0;
        return true;
    }
    // Try a cheap group once per sample. Failed searches also consume
    // the budget. Timers, worker arrival order and machine load play no part.
    const bool sample = qualified && !sampled;
    sampled |= qualified;
    if (++misses == 16) {
        misses = 0;
        sampled = false;
        skip = 255;
    }
    return sample;
}

bool Scheduler::IslandPool::beginBatch(std::uint32_t island) {
    if (island >= plans_.size()) return false;
    plan_ = &plans_[island];
    if (plan_->members >= plan_->minimum && plan_->history.enter()) return true;
    ++owner_.parallelActivity_.skippedBatches;
    return false;
}

void Scheduler::IslandPool::prepare(std::span<const DirtyMember> dirty, bool ordered) {
    // The serial heap remains authoritative. A notification can insert an
    // earlier member or invalidate a wait between two commits.
    if (next_ < count_) {
        const auto& old = tasks_[next_].entry;
        const auto& head = dirty.front();
        if (old.process == head.process && old.generation == head.generation &&
            old.order == head.order && current(head) && allowed())
            return;
    }
    if (count_) discard();
    auto& history = plan_->history;
    if (history.skip || dirty.size() < plan_->minimum) return;
    // Continuous assignments often form very short runs. Avoid waking a
    // worker (or scanning a short heap) for a handful of scalar copies.
    const auto head = dirty.front().process;
    if (head >= byProcess_.size() || !byProcess_[head].member) return;
    const std::size_t minimum = owner_.processes_[head].continuous ? kContinuous : 2;
    if (dirty.size() < minimum || !allowed()) return;
    ++owner_.parallelActivity_.searches;
    if (ordered) {
        for (const auto& entry : dirty)
            if (count_ == kWindow || !append(entry)) break;
    } else {
        // Walk a bounded prefix without popping or reordering the live heap.
        std::array<std::size_t, kWindow + 1> frontier;
        frontier[0] = 0;
        std::size_t size = 1;
        const auto later = [&](std::size_t a, std::size_t b) { return dirty[a] < dirty[b]; };
        while (size && count_ < kWindow) {
            std::pop_heap(frontier.begin(), frontier.begin() + size, later);
            const auto i = frontier[--size];
            if (!append(dirty[i])) break;
            for (const auto child : {2 * i + 1, 2 * i + 2}) {
                if (child >= dirty.size()) break;
                frontier[size++] = child;
                std::push_heap(frontier.begin(), frontier.begin() + size, later);
            }
        }
    }
    std::size_t work = 0;
    if (count_ >= minimum)
        for (const auto& task : std::span(tasks_).first(count_))
            work += task.member->instructions;
    if (!history.admit(count_ >= minimum, work)) {
        count_ = 0;
        return;
    }
    // A conflict or unbound member can leave the prefix too short.
    // Until it qualifies, the heap walk needs only the binding metadata.
    for (auto& task : std::span(tasks_).first(count_))
        snapshot(task);
    dispatch(count_, std::min(created_ + 1, lanes(count_, work)));
    owner_.parallelPending_ = true;
}

std::size_t Scheduler::IslandPool::lanes(std::size_t count, std::size_t work) {
    return std::min(count, std::max<std::size_t>(2, work / kLaneWork));
}

void Scheduler::IslandPool::dispatch(std::size_t count, std::size_t participants) {
    participants_ = participants;
    remaining_.store(participants - 1, std::memory_order_relaxed);
    for (std::size_t i = 0; i < participants - 1; ++i)
        workers_[i].start.release();
    evaluate(0);
    finished_.acquire();
    auto& activity = owner_.parallelActivity_;
    ++activity.dispatches;
    activity.workerStarts += participants - 1;
    activity.largestGroup = std::max<std::uint64_t>(activity.largestGroup, count);
    const auto local =
        fused_ && fused_->active ? (count + participants - 1) / participants : count / participants;
    activity.workerEvaluations += count - local;
}

bool Scheduler::IslandPool::commit(ProcessId id, ResumeFn body) {
    if (next_ == count_) return false;
    const auto& task = tasks_[next_];
    const auto& member = *task.member;
    if (task.failed || member.process != id || task.body != body || !allowed()) {
        discard();
        return false;
    }
    // A synchronous observer must never make a stale input visible.
    for (std::size_t i = 0; i < member.reads.size(); ++i) {
        const auto slot = member.reads[i];
        const auto* words = owner_.store_.element(slot, 0);
        if (!std::equal(words, words + owner_.store_.layout(slot).elemWords,
                        task.inputs[i].begin())) {
            discard();
            return false;
        }
    }
    ++next_;
    owner_.parallelPending_ = next_ != count_;
    ++owner_.parallelActivity_.committed;
    auto* ctx = toC(owner_.ctx_);
    const auto* api = kirima_get_kernel_api();
    if (member.nba)
        api->schedule_nba(ctx, id.index(), member.output.index(), 0, task.lsb, task.width,
                          task.output.data(), 0);
    else
        api->write(ctx, member.output.index(), 0, task.lsb, task.width, task.output.data());
    return true;
}

bool Scheduler::IslandPool::conflict(const IndependentMember& a, const IndependentMember& b) {
    return a.output == b.output || std::ranges::find(a.reads, b.output) != a.reads.end() ||
           std::ranges::find(b.reads, a.output) != b.reads.end();
}

void Scheduler::IslandPool::bindFused() {
    const auto* body = owner_.combFusion_;
    // Bound copying per lane. Larger descriptors keep their generated path.
    if (!body || body->slot_count > 256 || !owner_.ctx_.coverage().codeCounts().empty()) return;
    const auto slots = std::span(body->slots, body->slot_count);
    auto plan = std::make_unique<Fused>();
    const auto member = [&](std::size_t i) {
        return byProcess_[owner_.combSteps_[i].member.process.index()].member;
    };
    for (std::size_t i = 0; i < body->member_count; ++i) {
        const auto* current = member(i);
        const auto& m = owner_.combSteps_[i].member;
        if (!current || current->nba || current->output != m.output || m.writeSites != 1) continue;
        const auto it = std::ranges::find(slots, m.output.index(), &kirima_fusion_slot::slot);
        if (it == slots.end()) return;
        plan->outputs[i] = static_cast<std::uint32_t>(it - slots.begin());
        for (std::size_t j = 0; j < i; ++j)
            if (member(j) && conflict(*current, *member(j))) plan->conflicts[i] |= UINT64_C(1) << j;
        plan->eligible |= UINT64_C(1) << i;
    }
    if (std::popcount(plan->eligible) < 2) return;
    std::size_t words = 0;
    for (const auto& slot : slots) {
        plan->offsets.push_back(words);
        words += slot.planes;
    }
    plan->lanes.resize(created_ + 1);
    for (auto& lane : plan->lanes) {
        lane.words.resize(words);
        auto* data = lane.words.data();
        lane.batch = {nullptr, {data, data}, plan->offsets.data(), plan->noEdges.data(), 0, 0, 0,
                      0,       nullptr};
    }
    fused_ = std::move(plan);
}

bool Scheduler::IslandPool::evaluateFused(const kirima_fusion_body& body,
                                          kirima_fusion_batch& view) {
    if (!fused_ || std::popcount(view.ready) < 2 || !allowed()) return false;
    auto& plan = *fused_;
    if (!plan.history.enter()) return false;
    std::size_t work = 0;
    // Ranks are in the same order as the generated straight-line evaluator.
    // This prefix may be interrupted by a consumer made ready at commit.
    std::uint64_t prefix = 0;
    for (auto bits = view.ready; bits; bits &= bits - 1) {
        const auto i = std::countr_zero(bits);
        const auto bit = UINT64_C(1) << i;
        if (!(plan.eligible & bit) || (plan.conflicts[i] & prefix)) break;
        prefix |= bit;
        work += byProcess_[owner_.combSteps_[i].member.process.index()].member->instructions;
    }
    const auto size = static_cast<std::size_t>(std::popcount(prefix));
    if (!plan.history.admit(size >= 2, work)) return false;
    const auto n = std::min(created_ + 1, lanes(size, work));
    for (std::size_t i = 0; i < n; ++i) {
        auto& lane = plan.lanes[i];
        lane.batch.ready = lane.batch.visited = lane.batch.writes = lane.batch.changes = 0;
        for (std::size_t j = 0; j < body.slot_count; ++j) {
            const auto planes = body.slots[j].planes;
            std::copy_n(view.domains[planes - 1] + view.offsets[j], planes,
                        lane.words.data() + plan.offsets[j]);
        }
    }
    std::size_t task = 0;
    for (auto bits = prefix; bits; bits &= bits - 1)
        plan.lanes[task++ % n].batch.ready |= UINT64_C(1) << std::countr_zero(bits);
    plan.active = &body;
    dispatch(size, n);
    plan.active = nullptr;
    auto& activity = owner_.parallelActivity_;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& result = plan.lanes[i].batch;
        if (result.visited != result.ready ||
            result.writes != static_cast<std::uint64_t>(std::popcount(result.visited))) {
            activity.discarded += size;
            return false;
        }
    }
    // No observer can run between these commits. Each visited member has
    // exactly one full-width store. Publish even an unchanged write in the
    // logical counts, then take the original post-member interrupt check.
    bool interrupted = false;
    task = 0;
    for (auto bits = prefix; bits; bits &= bits - 1) {
        const auto i = std::countr_zero(bits);
        if (i != std::countr_zero(view.ready)) break;
        const auto slot = plan.outputs[i];
        const auto planes = body.slots[slot].planes;
        const auto* value = plan.lanes[task++ % n].words.data() + plan.offsets[slot];
        auto* dest = view.domains[planes - 1] + view.offsets[slot];
        const auto changed = (dest[0] ^ value[0]) | (planes == 2 ? dest[1] ^ value[1] : 0);
        const auto bit = UINT64_C(1) << i;
        ++view.writes;
        view.ready &= ~bit;
        view.visited |= bit;
        if (changed) {
            std::copy_n(value, planes, dest);
            ++view.changes;
            view.ready |= owner_.combSteps_[i].woken(changed);
        }
        interrupted = view.interrupt && *view.interrupt;
        if (interrupted) break;
    }
    activity.committed += task;
    activity.fusedCommitted += task;
    activity.discarded += size - task;
    // A newly ready earlier member or an uncertified suffix continues in
    // the original evaluator, without repeating the committed prefix.
    return !view.ready || interrupted;
}

}  // namespace kirimasim::kernel
