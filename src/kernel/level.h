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
    Levels(Scheduler& owner, const kirima_level_module_v1& module, std::vector<ProcessId> rows,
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
    /// comes before one of its members. False when the heap is next.
    bool step(const IslandBatch& pending) {
        while (at_ != end_ && !ready_[at_])
            ++at_;
        if (at_ == end_) return false;
        const bool alone = pending.first == pending.dirty.size();
        if (!alone && pending.dirty[pending.first].level < functions_[at_].level) return false;
        return run(alone ? nullptr : &pending.dirty[pending.first]);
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
        ready_[f] |= bit;
        at_ = std::min(at_, f);
        return true;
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
        const kirima_level_function_v1* body = nullptr;
        const ProcessId* members = nullptr;
        std::uint32_t level = 0;
        std::uint64_t ordered = 0;  ///< Members whose place in a list of waits matters.
        std::uint32_t firstPlane = 0, endPlane = 0;  ///< The bits of the members' wait counts.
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
    const kirima_level_module_v1& module_;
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
    std::vector<std::uint32_t> direct_;  ///< By slot (kirima_level_batch_v1).

    kirima_level_batch_v1 view_{};
    std::uint32_t island_ = 0, at_ = 0, first_ = 0, end_ = 0;
};

}  // namespace kirimasim::kernel
