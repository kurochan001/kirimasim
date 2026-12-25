// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/sim.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace kirimasim::kernel {

// The level functions of the static islands (CODEGEN_SPEC.md, P15 M1; service
// 24). While a batch of an island runs here, a woken member of a level
// function is a bit in ready_ instead of an entry of the batch's heap, and it
// keeps its registered wait. Every other member stays in the heap and runs at
// its own place in the order of level, then process.
class Scheduler::Levels {
public:
    Levels(Scheduler& owner, const kirima_level_module_v2& module, std::vector<ProcessId> rows,
           bool (*ready)(void*), void* host);
    Levels(const Levels&) = delete;
    Levels& operator=(const Levels&) = delete;

    /// While other Active work waits, a store cannot mark the members it wakes,
    /// and each level comes back as a batch of its own. A function then saves
    /// less than it costs, unless it evaluates several members at once.
    [[nodiscard]] bool worthwhile(const IslandBatch& batch) const {
        return activeEmpty() || batch.dirty.size() - batch.first >= 4;
    }
    /// Takes the members of level functions out of a batch that starts. False
    /// leaves the whole batch on the ordinary path.
    bool enter(std::uint32_t batch);
    /// Runs the next level function, up to the first member of the heap that
    /// comes before one of its members.
    enum class Step : std::uint8_t {
        Ran,
        Heap,   ///< A member of the heap is next.
        Leave,  ///< The rest of the batch takes the ordinary path.
    };
    Step step(const IslandBatch& pending) {
        while (at_ != end_ && !ready_[at_])
            ++at_;
        const auto* head =
            pending.first == pending.dirty.size() ? nullptr : &pending.dirty[pending.first];
        if (at_ == end_ || (head && head->level < functions_[at_].level)) return Step::Heap;
        if (functions_[at_].group != kNone32) return sweep(head);
        return run(head) ? Step::Ran : Step::Heap;
    }
    /// Whether a wake-up of p in the batch that runs here is only a bit.
    bool wake(ProcessId p) {
        if (p.index() >= rank_.size()) return false;
        const auto rank = rank_[p.index()];
        const auto f = rank / 64;
        if (rank == kNone32 || f < first_ || f >= end_) return false;
        const auto bit = UINT64_C(1) << (rank % 64);
        if (ready_[f] & bit) return true;  // Woken before, and not evaluated since.
        if (!activeEmpty()) return false;
        if (functions_[f].group != kNone32 && !follow(p)) {
            apart(rank);
            return false;
        }
        ready_[f] |= bit;
        at_ = std::min(at_, f);
        return true;
    }
    /// A store of the running function has put a later member of the round in
    /// the heap: the call ends before the members that follow it.
    void beside(ProcessId p) {
        if (!running_) return;
        limit_ = std::min(limit_, after_[p.index()]);
        view_.window &= below(limit_);
    }
    /// A member runs from the heap: from now on a store can wake it again.
    void taken(std::uint32_t process) {
        if (!anyApart_ || rank_[process] == kNone32) return;
        const auto bit = UINT64_C(1) << (rank_[process] % 64);
        apart_[rank_[process] / 64] &= ~bit;
        ready_[rank_[process] / 64] &= ~bit;
    }
    /// Whether a member outside the functions has brought in something that
    /// needs the ordinary path. Nothing else in allowed() changes in a batch.
    [[nodiscard]] bool disturbed() const {
        return owner_.liveNbaEvents_ || !owner_.heldOf_.empty();
    }
    /// Returns the members still to run to the heap of the batch.
    void leave(std::uint32_t batch);
    /// The batch has ended, with no member left to run or with the run.
    void finish();
    /// Another observer has come to a slot, or one has gone.
    void observe(std::uint32_t slot);
    /// Whether the tables of the module agree with the registered waits, for
    /// every island (--tier-check).
    [[nodiscard]] bool agrees();

private:
    static constexpr std::uint32_t kNone32 = UINT32_MAX;
    struct Function {
        const kirima_level_function_v2* body = nullptr;
        const ProcessId* members = nullptr;
        std::uint32_t level = 0;
        std::uint64_t ordered = 0;  ///< Members whose place in a list of waits matters.
        std::uint32_t firstPlane = 0, endPlane = 0;  ///< The bits of the members' wait counts.
        /// The functions of the feedback loops of one level, which a round
        /// goes through in order; none for the other functions.
        std::uint32_t group = kNone32, groupEnd = kNone32;
    };
    struct Range {
        std::uint32_t first = 0, end = 0;
    };

    /// Whether nothing in the run needs the ordinary path.
    [[nodiscard]] bool allowed() const;
    [[nodiscard]] bool activeEmpty() const {
        return owner_.regions_[static_cast<int>(Region::Active)].empty();
    }
    /// Runs the function at at_, up to `head` when that is of its level.
    bool run(const DirtyMember* head);
    /// The same for the feedback loops of a level, where a member that a store
    /// wakes runs in this round or in the next one, by its place.
    Step sweep(const DirtyMember* head);
    /// Calls the function `at` for members that are awake. One of a loop also
    /// runs those of `members` that wake during the call.
    template <bool Loop> void evaluate(std::uint32_t at, std::uint64_t members);
    /// The members of the running function before a place.
    [[nodiscard]] std::uint64_t below(std::uint32_t limit) const {
        const auto first = static_cast<std::uint32_t>(running_ - functions_.data()) * 64;
        if (limit <= first) return 0;
        return limit - first >= 64 ? UINT64_MAX : (UINT64_C(1) << (limit - first)) - 1;
    }
    /// Brings the sweep to the loop member that wakes p, and tells whether the
    /// sweep comes to p in its round. A member that forces a signal can wake
    /// one of a round that has passed.
    bool follow(ProcessId p);
    /// The member waits in the heap. A store that marks it does not wake it.
    void apart(std::uint32_t rank) {
        apart_[rank / 64] |= UINT64_C(1) << (rank % 64);
        anyApart_ = true;
    }
    void beforeWrite();
    void rearm(ProcessId p);
    void bind();
    [[nodiscard]] bool placeRows(std::vector<bool>& declined);
    void compareMarks(std::vector<bool>& declined) const;
    void placeOthers();
    void watchSlots();
    [[nodiscard]] bool observed(std::uint32_t slot) const;
    // What a process outside the batch does next comes before what a store of
    // the batch wakes, so stores mark members only while Active is empty.
    [[nodiscard]] std::uint32_t mode() const {
        return activeEmpty() ? island_ + 1 : KIRIMA_LEVEL_QUEUED;
    }

    Scheduler& owner_;
    const kirima_level_module_v2& module_;
    std::vector<ProcessId> rows_;  ///< By SIR process.
    bool (*hostReady_)(void*);
    void* host_;
    kirima_kernel_api api_;

    bool bound_ = false, agrees_ = false;
    std::vector<ProcessId> members_;    ///< Of all functions, one after the other.
    std::vector<Function> functions_;   ///< By function of the module.
    std::vector<Range> islands_;        ///< The functions of each island; none when declined.
    std::vector<std::uint32_t> rank_;   ///< By process: 64 * function + member, or kNone32.
    std::vector<std::uint32_t> after_;  ///< By process outside: the first rank after it.
    std::vector<std::uint64_t> planes_, ready_, offsets_;
    std::vector<std::uint64_t> apart_;  ///< By function: members that wait in the heap.
    bool anyApart_ = false;
    std::vector<std::uint32_t> direct_;  ///< By slot (kirima_level_batch_v2).

    kirima_level_batch_v2 view_{};
    std::uint32_t island_ = 0, at_ = 0, first_ = 0, end_ = 0;
    // The loops that are being evaluated: members from floor_ on belong to
    // round_, those before it to the next round.
    std::uint32_t group_ = kNone32, floor_ = 0;
    std::uint32_t limit_ = 0;  ///< Where the call that runs has to end.
    std::uint64_t round_ = 1;
    const Function* running_ = nullptr;  ///< The function of a loop that runs.
    std::uint64_t rearmed_ = 0;          ///< Its ordered members that wait again.
};

}  // namespace kirimasim::kernel
