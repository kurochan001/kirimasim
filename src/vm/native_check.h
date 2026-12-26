// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/shared_body_abi.h"
#include "kirimasim/kernel/signal_abi.h"

namespace kirimasim::vm::detail {
/// Compare one generated body against the VM's actual input snapshots and
/// ordered effects. Kernel observers run exactly once, in the reference run.
class NativeCheck {
public:
    struct Budget {
        bool checkBranches = false;
        std::size_t accesses = 0, words = 0, widest = 2;
    };
    struct Nba {
        kernel::ProcessId process;
        std::uint64_t delay;
        bool operator==(const Nba&) const = default;
    };
    /// A wait one entry registers: a delay, or an event control whose only
    /// item is an unguarded slot range. `others` counts anything else.
    struct Wait {
        enum Kind : std::uint32_t { None, Delay, Event } kind = None;
        std::uint64_t ticks = 0;
        std::uint32_t slot = 0, firstElem = 0, numElems = 0, lsb = 0, width = 0, edge = 0;
        std::uint32_t others = 0;
        std::uint32_t token = 0;  ///< One plus the continuation block.
        bool operator==(const Wait&) const = default;
    };
    explicit NativeCheck(kernel::Store& store) : store_(store) {}
    void reset(Budget budget, std::span<const kernel::W4> frame,
               kernel::SlotId countedSlot = kernel::kNone);
    void codeHit(std::uint32_t point, std::span<const std::uint64_t> states = {}) {
        hits_.push_back({point, {states.begin(), states.end()}});
    }
    /// The reference VM reported a violation (sir::violationSites).
    void violation(std::uint32_t site) { hits_.push_back({site, {}, true}); }
    [[nodiscard]] std::string codeMismatch(std::uint32_t body) const;
    void branch(bool interrupted) {
        ++referenceBranches_;
        if (interrupted) interruptedBranch_ = referenceBranches_;
    }
    [[nodiscard]] bool matchesFrame(std::span<const kernel::W4> frame) const;
    [[nodiscard]] bool matchesBranches() const { return referenceBranches_ == replayBranches_; }
    struct BoundSite {
        std::size_t index;
        kernel::SlotId slot;
        std::uint32_t element;
    };
    void setVariableSites(const kirima_site_binding_v1*, std::span<const BoundSite>,
                          std::size_t count);
    kirima_status evaluate(kirima_resume_fn fn, std::uint32_t process,
                           kirima_site_resume_v1 site = nullptr, uint32_t continuation = 0);
    void expectTask(uint32_t block, uint32_t token,
                    const std::vector<std::vector<kernel::W4>>& args);
    std::span<const kernel::W4> taskInputs() const { return inputs_; }
    /// The reference VM stopped where the body is handed over, with this token.
    void handedOver(std::uint32_t token) { handOver_ = token; }
    /// The instructions that a shared body counted (kirima_shared_activation).
    [[nodiscard]] std::uint64_t steps() const { return steps_; }
    /// The reference VM took an interrupt.
    [[nodiscard]] bool interrupted() const { return interruptedBranch_ != 0; }
    /// The entry being checked may end at a wait of its own body.
    void acceptWaits() { acceptWaits_ = true; }
    /// The reference VM registered this wait; only the committed run registers.
    void registered(const Wait& wait);
    [[nodiscard]] bool waited() const { return expectedWait_.kind != Wait::None; }
    void endAfterEffect() {
        if (!end_) end_ = expected_.size();
    }
    void read(kernel::SlotId slot, std::uint32_t ordinal);
    void observe(kernel::SlotBits at, const std::uint64_t* value, std::optional<Nba> nba);
    [[nodiscard]] std::optional<std::uint32_t> mismatch() const;
    /// The violations of the reference run, in order.
    template <class Visit> void eachViolation(Visit visit) const {
        for (const auto& hit : hits_)
            if (hit.violation) visit(hit.point);
    }
    /// The immediate stores of the reference run, in order.
    template <class Visit> void eachStore(Visit visit) const { each(false, visit); }
    /// Its nonblocking assignments, in order.
    template <class Visit> void eachNba(Visit visit) const { each(true, visit); }

private:
    template <class Visit> void each(bool nba, Visit visit) const {
        for (const auto& e : expected_)
            if (e.nba.has_value() == nba)
                visit(kernel::SlotBits{kernel::SlotId{e.slot}, e.element, e.lsb, e.width},
                      values_.data() + e.valueOffset);
    }

    struct Hit {
        std::uint32_t point;
        std::vector<std::uint64_t> states;
        bool violation = false;
    };
    std::vector<Hit> hits_;
    kirima_status compareHit(std::uint32_t point, const std::uint64_t* states,
                             bool violation = false);
    std::size_t nextHit_ = 0;
    std::optional<std::uint32_t> wrongHit_;
    std::vector<kernel::W4> inputs_;
    std::optional<uint32_t> callBlock_;
    uint32_t returnToken_ = 0;
    bool sawCall_ = false;
    bool acceptWaits_ = false, sawWait_ = false;
    std::uint32_t handOver_ = 0;
    std::uint64_t steps_ = 0;
    Wait expectedWait_;
    void shadowWait(std::uint32_t process, Wait wait);
    kirima_model_activation* activation_ = nullptr;
    struct Effect {
        std::optional<Nba> nba;
        std::uint32_t slot, element, lsb, width;
        std::size_t valueOffset;
        std::array<std::uint64_t, 2> old{};
        bool siteValid = false;
        bool equal = false;
    };
    const kirima_site_binding_v1* liveSites_ = nullptr;
    kirima_site_binding_v1 shadowSites_{};
    std::span<const BoundSite> processSites_;
    std::vector<const std::uint64_t*> shadowElements_;
    std::uint64_t shadowWrites_ = 0;
    void prepareSiteEffect();
    kernel::Store& store_;
    std::vector<kernel::W4> frame_;
    std::size_t referenceBranches_ = 0, replayBranches_ = 0, interruptedBranch_ = 0;
    struct Cell {
        std::uint32_t slot, ordinal;
        std::size_t epoch;
        std::size_t offset;
    };
    std::vector<Cell> reads_;
    std::vector<std::uint64_t> words_, scratch_, values_;
    std::size_t readStart_ = 0;
    std::vector<Effect> expected_;
    std::size_t cursor_ = 0;
    std::optional<std::size_t> end_;
    std::optional<std::uint32_t> wrong_;
    struct CountedSlot {
        kernel::SlotId slot = kernel::kNone;
        kernel::W4 initial{}, last{};
        std::uint64_t writes = 0, changes = 0, witnessed = 0;
        bool prepared = false, committed = false;
    } counted_;
    std::uint64_t countedSerial_ = 0;
    std::uint32_t process_ = UINT32_MAX;
    std::uint32_t prepareCounted(std::uint32_t process, std::uint32_t slot,
                                 kirima_counted_slot* token, kirima_w4* initial);
    std::uint32_t recordCounted(kirima_counted_slot token, kirima_w4 value);
    std::uint32_t commitCounted(kirima_counted_slot token, kirima_w4 value, std::uint64_t writes,
                                std::uint64_t changes);
    [[nodiscard]] bool validCounted(kirima_counted_slot token) const;
    std::uint64_t* element(std::uint32_t slot, std::uint32_t elem);
    void record(kernel::SlotBits at, const std::uint64_t* value, std::optional<Nba> nba);
};
}  // namespace kirimasim::vm::detail
