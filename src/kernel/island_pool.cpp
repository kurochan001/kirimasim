// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "island_pool.h"

#include <algorithm>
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
    std::size_t widest = 0, largest = 0;
    std::vector<std::size_t> sizes(owner_.registeredIslands_.size());
    for (const auto& member : members_) {
        const auto p = member.process.index();
        if (p >= byProcess_.size() || byProcess_[p] || !member.native || !scalar(member.output) ||
            !std::ranges::all_of(member.reads, scalar))
            return false;
        const auto& proc = owner_.processes_[p];
        if (proc.island >= sizes.size() || proc.component != UINT32_MAX ||
            proc.clocked != member.nba)
            return false;
        largest = std::max(largest, ++sizes[proc.island]);
        widest = std::max(widest, member.reads.size());
        byProcess_[p] = &member;
    }
    const auto capacity =
        std::min<std::size_t>({threads, std::thread::hardware_concurrency(), largest, kWindow});
    if (capacity < 2) return false;
    for (auto& task : tasks_)
        task.inputs.resize(widest);
    workers_ = std::make_unique<Worker[]>(capacity - 1);
    for (; created_ < capacity - 1; ++created_) {
        workers_[created_].thread = std::thread([this, rank = created_] {
            auto& worker = workers_[rank];
            for (;;) {
                worker.start.acquire();
                if (worker.stop) break;
                evaluate(rank + 1);
                worker.finished.release();
            }
        });
    }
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
    for (std::size_t i = rank; i < count_; i += participants_)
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
    const auto* member = byProcess_[entry.process];
    if (!member || !current(entry)) return false;
    for (std::size_t k = 0; k < count_; ++k) {
        const auto& prior = *tasks_[k].member;
        if (prior.output == member->output ||
            std::ranges::find(prior.reads, member->output) != prior.reads.end() ||
            std::ranges::find(member->reads, prior.output) != member->reads.end())
            return false;
    }
    auto& task = tasks_[count_++];
    task.entry = entry;
    task.member = member;
    task.body =
        member->known && owner_.runningKnownIsland_ != UINT32_MAX ? member->known : member->native;
    task.four = owner_.store_.layout(member->output).domain == Domain::Four;
    task.failed = task.recorded = false;
    for (std::size_t i = 0; i < member->reads.size(); ++i) {
        const auto slot = member->reads[i];
        std::copy_n(owner_.store_.element(slot, 0), owner_.store_.layout(slot).elemWords,
                    task.inputs[i].begin());
    }
    return true;
}

void Scheduler::IslandPool::discard() noexcept {
    owner_.parallelActivity_.discarded += count_ - next_;
    count_ = next_ = 0;
}

void Scheduler::IslandPool::prepare(const std::vector<DirtyMember>& dirty) {
    // The serial heap remains authoritative. A notification can insert an
    // earlier member or invalidate a wait between two commits.
    if (next_ < count_) {
        const auto& old = tasks_[next_].entry;
        const auto& head = dirty.front();
        if (old.process == head.process && old.generation == head.generation &&
            old.order == head.order && current(head) && allowed())
            return;
    }
    discard();
    if (dirty.size() < 2 || !allowed()) return;
    // Walk a bounded prefix without popping or reordering the live heap.
    std::array<std::size_t, kWindow + 1> frontier{};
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
    if (count_ < 2) {
        count_ = 0;
        return;
    }
    participants_ = std::min(count_, created_ + 1);
    for (std::size_t i = 0; i < participants_ - 1; ++i)
        workers_[i].start.release();
    evaluate(0);
    for (std::size_t i = 0; i < participants_ - 1; ++i)
        workers_[i].finished.acquire();
    ++owner_.parallelActivity_.dispatches;
    owner_.parallelActivity_.workerEvaluations +=
        count_ - (count_ + participants_ - 1) / participants_;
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
}  // namespace kirimasim::kernel
