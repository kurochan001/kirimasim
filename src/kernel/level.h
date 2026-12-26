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
    Levels(Scheduler& owner, const kirima_level_module_v3& module, std::vector<ProcessId> rows,
           bool (*ready)(void*), void* host);
    Levels(const Levels&) = delete;
    Levels& operator=(const Levels&) = delete;

    /// While other Active work waits, a store cannot mark the members it wakes,
    /// and each level comes back as a batch of its own. A function then saves
    /// less than it costs, unless it evaluates several members at once.
    [[nodiscard]] bool worthwhile(const IslandBatch& pending) const {
        return activeEmpty() || pending.dirty.size() - pending.first >= 4 || pending.marked;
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
        // Of one level, the clocked rows come after the plain functions and
        // before the feedback loops.
        if (pending.nextRow != pending.rows.size()) {
            const auto& row = pending.rows[pending.nextRow];
            if (at_ == end_ || row.level < functions_[at_].level ||
                (row.level == functions_[at_].level && functions_[at_].group != kNone32)) {
                if (head &&
                    (head->level < row.level ||
                     (head->level == row.level && !head->iteration && head->order < row.order)))
                    return Step::Heap;
                runRow();
                return Step::Ran;
            }
        }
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
        if (functions_[f].body->kind == KIRIMA_LEVEL_CLOCKED) return false;
        if (!activeEmpty()) return false;
        if (functions_[f].group != kNone32 && !follow(p)) {
            apart(rank);
            return false;
        }
        ready_[f] |= bit;
        at_ = std::min(at_, f);
        return true;
    }
    /// Whether p waits as a bit, or in a row, for the batch that will run it.
    [[nodiscard]] bool marked(ProcessId p) const {
        if (p.index() >= rank_.size() || rank_[p.index()] == kNone32) return false;
        const auto rank = rank_[p.index()];
        const auto awake = ready_[rank / 64] | later_[rank / 64] | awake_[rank / 64];
        return (awake >> (rank % 64) & 1U) != 0;
    }
    /// The members marked for a batch that takes the ordinary path go to its heap.
    void unmark(std::uint32_t batch);
    /// Whether a change of the slot may take edge().
    [[nodiscard]] bool clock(SlotId slot) const { return clockOf_[slot.index()] != kNone32; }
    /// Wakes what waits for a clock. False leaves the change to the ordinary path.
    bool edge(SlotId slot, const SlotLayout& layout, const std::uint64_t* old,
              const std::uint64_t* now);
    /// Whether a change of the slot may take deliver().
    [[nodiscard]] bool marks(SlotId slot) const { return marks_[slot.index()] != 0; }
    /// Marks the members that wait for a change of a slot that only plain
    /// members of one island read. False leaves the change to the ordinary path.
    bool deliver(SlotId slot, const SlotLayout& layout, std::uint32_t elem, std::uint32_t lsb,
                 std::uint32_t width, const std::uint64_t* old, const std::uint64_t* now);
    /// Gives the clocked members the wait order that they would have on the
    /// ordinary path, before anything looks at it.
    void settleOrders() {
        if (stamped_) storeOrders();
    }
    /// A clocked member that wakes on the ordinary path leaves its pass.
    void loosen(ProcessId p) {
        if (p.index() < passOf_.size() && passOf_[p.index()] != kNone32)
            passes_[passOf_[p.index()]].valid = false;
    }
    /// Applies the assignments of clocked functions that one event stands for.
    void apply(const Event& event);
    [[nodiscard]] std::size_t nbas() const { return nbaCount_; }
    void clearNbas() {
        nbaCount_ = wordCount_ = 0;
        runs_.clear();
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
        later_[rank_[process] / 64] &= ~bit;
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
    /// The first wait that is not bound has come to a slot.
    void share(std::uint32_t slot);
    /// Whether the tables of the module agree with the registered waits, for
    /// every island (--tier-check).
    [[nodiscard]] bool agrees();

private:
    static constexpr std::uint32_t kNone32 = UINT32_MAX;
    struct Function {
        const kirima_level_function_v3* body = nullptr;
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
    /// The part of it that also holds while a change is being told of.
    [[nodiscard]] bool ordinary() const;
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
    /// Whether store() may take what a level function writes in a slot now, as
    /// the function itself does for a slot of one word.
    [[nodiscard]] bool stores(std::uint32_t slot) const {
        const auto own = direct_[slot];
        return wordsOf_[slot] != kNone32 && (own == view_.island || own == KIRIMA_LEVEL_UNWATCHED);
    }
    struct Stored {
        bool changed = false, woke = false;
    };
    /// Stores in a slot of several words and marks the members that wait for
    /// the bits that change. Nothing else waits for the slot or looks at it.
    Stored store(SlotBits at, const std::uint64_t* value, std::uint64_t* marks);
    void queueNbas();
    [[nodiscard]] bool markable(std::uint32_t island) const;
    void toHeap(std::uint32_t batch, std::uint32_t f, std::uint32_t bit, std::uint64_t round,
                std::uint64_t order);
    void bind();
    [[nodiscard]] bool placeRows(std::vector<bool>& declined);
    void compareMarks(std::vector<bool>& declined) const;
    void placeOthers();
    void watchSlots();
    void placeReaders();
    bool bindClock(std::uint32_t slot);
    [[nodiscard]] bool observed(std::uint32_t slot) const;
    // What a process outside the batch does next comes before what a store of
    // the batch wakes. Stores mark members for this batch while Active is empty,
    // and for the next one of the island once it waits at the end of Active.
    void chooseMarks(bool loop) {
        const bool here = activeEmpty();
        view_.ready = ready_.data();
        view_.island = here ? island_ + 1 : KIRIMA_LEVEL_QUEUED;
        if (here || loop || !large_[island_] || !owner_.runLevels_ ||
            !owner_.waitingBatches_[island_] || !markable(island_))
            return;
        mark(owner_.regions_[static_cast<int>(Region::Active)].back().id);
        view_.ready = later_.data();
        view_.island = island_ + 1;
        anyLater_ = true;
    }
    /// A member of the function that is awake now did not wait for what the
    /// batch has stored.
    void dropLater(std::uint32_t f) {
        if (anyLater_) later_[f] &= ~(ready_[f] | apart_[f]);
    }

    Scheduler& owner_;
    const kirima_level_module_v3& module_;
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
    bool anyApart_ = false, anyLater_ = false;
    // By function: the members that the running batch has woken behind other
    // work in Active. The next batch of the island takes them.
    std::vector<std::uint64_t> later_;
    std::vector<std::uint32_t> direct_;  ///< By slot (kirima_level_batch_v3).
    std::vector<bool> looped_;           ///< By slot: whether a member of a loop waits for it.
    std::vector<std::uint8_t> marks_;    ///< By slot: whether deliver() takes its changes.
    /// By island: whether it has members enough for marks to save more outside
    /// a batch, and behind other work, than they cost.
    std::vector<std::uint8_t> large_;
    // The marks of the slots of several words, which the module does not have.
    // They come from the registered waits. A change in `bits` of one word of an
    // element wakes `members` when the element is one of those from `first` to
    // before `end`.
    struct Reader {
        std::uint32_t first, end;
        std::uint64_t bits, members;
        std::uint32_t function;
    };
    std::vector<Reader> readers_;
    // Where the readers of each word of an element begin, and after the last
    // word where they end.
    std::vector<std::uint32_t> firstReader_;
    std::vector<std::uint32_t> wordsOf_;  ///< By slot: its first word in firstReader_, or kNone32.
    // The clocks. A change of a clock wakes its members in the order of their
    // waits, which is the order in which they last ran. While the same members
    // wake together, that order stays, and a pass keeps it as rows: members of
    // one function in ascending order, or one member of the heap.
    struct Row {
        std::uint32_t function;  ///< kNone32 for a member that runs from the heap.
        std::uint32_t process, level, place;
        std::uint64_t members;
        std::uint64_t stamp;  ///< The wait order of its first member; 0 when they are stored.
        std::uint32_t turn;   ///< The outside waits before it at this edge (edgeInTurn).
    };
    struct Pass {
        std::vector<Row> rows;
        std::uint32_t slot, count = 0, due = 0;  ///< Rows that wait to run.
        Edge edge;
        bool valid = false;
        std::uint32_t island = kNone32;
    };
    struct Wake {
        std::uint64_t bits, members;
        std::uint32_t function;
    };
    struct Clock {
        std::uint32_t island = 0, bit = 0;
        std::uint32_t rise = 0, fall = 0;  ///< In passes_.
        std::vector<Wake> wakes;           ///< The unclocked members of functions.
        std::vector<BoundArm> others;      ///< The other unclocked members.
        std::vector<BoundArm> outside;     ///< Members of other islands, and other processes.
    };
    /// A wait that a change ends, besides those of a pass.
    struct Turn {
        std::uint64_t order;
        ProcessId process;
        std::uint64_t gen;
        bool outside;  ///< What it wakes does not run in the batch of the pass.
    };
    [[nodiscard]] bool leftBatch(std::uint32_t island) const;
    bool edgeInTurn(const Clock& clock, std::uint32_t pass, SlotId slot, const SlotLayout& layout,
                    const std::uint64_t* old, const std::uint64_t* now);
    [[nodiscard]] bool current(const Pass& pass) const;
    [[nodiscard]] bool placeTurns(Pass& pass) const;
    void keepOrders(std::uint32_t slot);
    void buildPass(std::uint32_t id);
    void wakePass(std::uint32_t id);
    void wakeRows(std::uint32_t id, std::uint32_t first, std::uint32_t end, std::uint64_t base);
    void runRow();
    void rowsToHeap(std::uint32_t batch);
    void storeOrders();
    IslandBatch& mark(std::uint32_t batch) {
        auto& pending = owner_.islandBatches_[batch];
        if (!std::exchange(pending.marked, true)) ++owner_.markedBatches_;
        return pending;
    }
    std::vector<std::uint32_t> clockOf_;  ///< By slot: a place in clocks_, or kNone32.
    std::vector<Clock> clocks_;
    std::vector<Pass> passes_;
    std::vector<Turn> turns_;            ///< Those of the edge that is being told of.
    std::vector<std::uint32_t> passOf_;  ///< By process: where a clocked member last woke.
    std::vector<std::uint64_t> awake_;   ///< By function: the members in rows that wait to run.
    bool stamped_ = false;
    // The assignments of clocked functions that wait in the NBA region.
    struct Run {
        std::size_t first, count;
    };
    std::vector<Run> runs_;
    std::vector<kirima_level_nba_v3> nbas_;
    std::vector<std::uint64_t> words_;
    std::size_t nbaCount_ = 0, wordCount_ = 0;

    kirima_level_batch_v3 view_{};
    std::uint32_t island_ = 0, batch_ = 0, at_ = 0, first_ = 0, end_ = 0;
    // The loops that are being evaluated: members from floor_ on belong to
    // round_, those before it to the next round.
    std::uint32_t group_ = kNone32, floor_ = 0;
    std::uint32_t limit_ = 0;  ///< Where the call that runs has to end.
    std::uint64_t round_ = 1;
    const Function* running_ = nullptr;  ///< The function of a loop that runs.
    std::uint64_t rearmed_ = 0;          ///< Its ordered members that wait again.
};

}  // namespace kirimasim::kernel
