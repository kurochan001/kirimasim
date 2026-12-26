// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "native_check.h"
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/code_coverage_abi.h"
#include "kirimasim/kernel/process_abi.h"
#include "kirimasim/kernel/violation_abi.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include <algorithm>

namespace kirimasim::vm::detail {
void NativeCheck::reset(Budget budget, std::span<const kernel::W4> frame,
                        kernel::SlotId countedSlot) {
    hits_.clear();
    nextHit_ = 0;
    wrongHit_.reset();
    callBlock_.reset();
    inputs_.clear();
    sawCall_ = false;
    acceptWaits_ = sawWait_ = false;
    handOver_ = 0;
    steps_ = 0;
    expectedWait_ = {};
    counted_ = {};
    counted_.slot = countedSlot;
    ++countedSerial_;
    if (countedSlot != kernel::kNone) {
        const auto* words = store_.element(countedSlot, 0);
        counted_.initial = counted_.last = {words[0], words[1]};
    }
    frame_.assign(frame.begin(), frame.end());
    referenceBranches_ = replayBranches_ = interruptedBranch_ = 0;
    reads_.clear();
    expected_.clear();
    words_.clear();
    values_.clear();
    readStart_ = 0;
    cursor_ = 0;
    end_.reset();
    wrong_.reset();
    scratch_.resize(budget.widest);
    reads_.reserve(budget.accesses);
    expected_.reserve(budget.accesses);
    words_.reserve(budget.words);
    values_.reserve(budget.words);
}
void NativeCheck::setVariableSites(const kirima_site_binding_v1* live,
                                   std::span<const BoundSite> sites, std::size_t count) {
    liveSites_ = live && live->generation ? live : nullptr;
    processSites_ = sites;
    shadowSites_ = {0, 1, nullptr, nullptr};
    if (!liveSites_) return;
    shadowElements_.resize(count);
    shadowWrites_ = 0;
    shadowSites_ = {1, 1, shadowElements_.data(), &shadowWrites_};
}

// A synchronous observer may change storage or revoke eligibility between writes.
// Replay the reference's before-image at each effect, independently of live memory.
void NativeCheck::prepareSiteEffect() {
    if (!liveSites_) return;
    shadowSites_.generation = 0;
    if (cursor_ >= expected_.size()) return;
    const auto& effect = expected_[cursor_];
    if (!effect.siteValid) return;
    shadowSites_.generation = 1;
    for (const auto& site : processSites_)
        shadowElements_[site.index] =
            site.slot.index() == effect.slot && site.element == effect.element ? effect.old.data()
                                                                               : nullptr;
}

void NativeCheck::read(kernel::SlotId slot, std::uint32_t ordinal) {
    // A cached projection can replace several loads in one effect interval.
    // A synchronous observer of a write can change even an unrelated input.
    for (auto i = reads_.size(); i && reads_[i - 1].epoch == expected_.size(); --i)
        if (reads_[i - 1].slot == slot.index() && reads_[i - 1].ordinal == ordinal) return;
    const auto* data = store_.element(slot, ordinal);
    reads_.push_back({slot.index(), ordinal, expected_.size(), words_.size()});
    words_.insert(words_.end(), data, data + store_.layout(slot).elemWords);
}
std::uint64_t* NativeCheck::element(std::uint32_t slot, std::uint32_t ordinal) {
    while (readStart_ < reads_.size() && reads_[readStart_].epoch < cursor_)
        ++readStart_;
    for (auto i = readStart_; i < reads_.size() && reads_[i].epoch == cursor_; ++i)
        if (reads_[i].slot == slot && reads_[i].ordinal == ordinal)
            return words_.data() + reads_[i].offset;
    if (!wrong_) wrong_ = slot;
    return scratch_.data();
}
void NativeCheck::observe(kernel::SlotBits at, const std::uint64_t* value, std::optional<Nba> nba) {
    const auto& layout = store_.layout(at.slot);
    const unsigned width = at.width ? at.width : layout.width;
    const unsigned stride = layout.domain == kernel::Domain::Four ? 2 : 1;
    const auto n = std::size_t{kernel::wordsFor(width)} * stride;
    if (at.slot == counted_.slot) {
        if (nba || at.elem || at.lsb || width != 32 || layout.domain != kernel::Domain::Four) {
            wrong_ = at.slot.index();
        } else {
            const bool two = store_.approximateTwoState();
            const kernel::W4 next{(two ? value[0] & ~value[1] : value[0]) & kernel::mask(32),
                                  two ? 0 : value[1] & kernel::mask(32)};
            ++counted_.writes;
            counted_.changes += counted_.last.a != next.a || counted_.last.b != next.b;
            counted_.last = next;
        }
    }
    expected_.push_back({nba, at.slot.index(), at.elem, at.lsb, width, values_.size()});
    if (liveSites_ && liveSites_->generation && !nba && layout.width <= 64 &&
        (layout.domain == kernel::Domain::Two || layout.domain == kernel::Domain::Four)) {
        auto& effect = expected_.back();
        effect.siteValid = true;
        const auto* old = store_.element(at.slot, at.elem);
        effect.old = {old[0], stride == 2 ? old[1] : 0};
        const bool normalize = stride == 2 && store_.approximateTwoState();
        const auto a = normalize ? value[0] & ~value[1] : value[0];
        const auto b = stride == 2 && !normalize ? value[1] : 0;
        const auto bits = kernel::mask(width);
        effect.equal = ((effect.old[0] >> at.lsb) & bits) == (a & bits) &&
                       ((effect.old[1] >> at.lsb) & bits) == (b & bits);
    }
    values_.insert(values_.end(), value, value + n);
}
bool NativeCheck::validCounted(kirima_counted_slot token) const {
    return counted_.prepared && !counted_.committed && token.serial &&
           token.serial == countedSerial_ &&
           token.owner == reinterpret_cast<const kirima_context*>(this);
}

std::uint32_t NativeCheck::prepareCounted(std::uint32_t process, std::uint32_t slot,
                                          kirima_counted_slot* token, kirima_w4* initial) {
    if (process != process_ || counted_.prepared || !token || !initial)
        return KIRIMA_COUNTED_SLOT_INVALID;
    if (counted_.slot == kernel::kNone) return KIRIMA_COUNTED_SLOT_DECLINED;
    if (slot != counted_.slot.index() || !countedSerial_) return KIRIMA_COUNTED_SLOT_INVALID;
    counted_.prepared = true;
    *token = {reinterpret_cast<const kirima_context*>(this), countedSerial_};
    *initial = {counted_.initial.a, counted_.initial.b};
    return KIRIMA_COUNTED_SLOT_OK;
}

std::uint32_t NativeCheck::recordCounted(kirima_counted_slot token, kirima_w4 value) {
    if (!validCounted(token)) return KIRIMA_COUNTED_SLOT_INVALID;
    const std::uint64_t words[]{value.a, value.b};
    ++counted_.witnessed;
    record({.slot = counted_.slot}, words, {});
    return KIRIMA_COUNTED_SLOT_OK;
}

std::uint32_t NativeCheck::commitCounted(kirima_counted_slot token, kirima_w4 value,
                                         std::uint64_t writes, std::uint64_t changes) {
    if (!validCounted(token)) return KIRIMA_COUNTED_SLOT_INVALID;
    counted_.committed = true;
    if (!writes || cursor_ != expected_.size() || writes != counted_.writes ||
        writes != counted_.witnessed || changes != counted_.changes || value.a != counted_.last.a ||
        value.b != counted_.last.b)
        wrong_ = counted_.slot.index();
    return KIRIMA_COUNTED_SLOT_OK;
}

void NativeCheck::expectTask(uint32_t block, uint32_t token,
                             const std::vector<std::vector<kernel::W4>>& args) {
    callBlock_ = block;
    returnToken_ = token;
    for (const auto& arg : args) {
        if (arg.size() != 1) {
            wrong_ = UINT32_MAX;
            return;
        }
        inputs_.push_back(arg.front());
    }
}

void NativeCheck::registered(const Wait& wait) {
    if (!acceptWaits_) return;
    // One entry registers at most one wait, after all of its effects.
    if (waited()) wrong_ = UINT32_MAX;
    expectedWait_ = wait;
}

void NativeCheck::shadowWait(std::uint32_t process, Wait wait) {
    if (!wrong_ && (sawWait_ || process != process_ || cursor_ != expected_.size() ||
                    !(wait == expectedWait_)))
        wrong_ = UINT32_MAX;
    sawWait_ = true;
}

kirima_status NativeCheck::evaluate(kirima_resume_fn fn, std::uint32_t process,
                                    kirima_site_resume_v1 site, uint32_t continuation) {
    process_ = process;
    kirima_kernel_api api{};
    api.slot_words = [](kirima_context* ctx, std::uint32_t s, std::uint32_t e) {
        return reinterpret_cast<NativeCheck*>(ctx)->element(s, e);
    };
    api.write = [](kirima_context* ctx, std::uint32_t s, std::uint32_t e, std::uint32_t l,
                   std::uint32_t w, const std::uint64_t* v) {
        auto& check = *reinterpret_cast<NativeCheck*>(ctx);
        const auto charged = check.shadowWrites_;
        const bool admitted =
            check.shadowSites_.generation && check.cursor_ < check.expected_.size() &&
            check.expected_[check.cursor_].equal &&
            std::ranges::any_of(
                check.processSites_,
                [&](const auto& site) { return site.slot.index() == s && site.element == e; });
        check.record({kernel::SlotId{s}, e, l, w}, v, {});
        // Only the checking site entry consumes this receipt. Other ordinary
        // writes can address the same bits and keep their existing path.
        return charged == static_cast<unsigned>(admitted) ? int(admitted) : -1;
    };
    api.schedule_nba = [](kirima_context* ctx, std::uint32_t processId, std::uint32_t s,
                          std::uint32_t e, std::uint32_t l, std::uint32_t w, const std::uint64_t* v,
                          std::uint64_t delay) {
        reinterpret_cast<NativeCheck*>(ctx)->record({kernel::SlotId{s}, e, l, w}, v,
                                                    Nba{kernel::ProcessId{processId}, delay});
    };
    // The shadow records the wait; only the committed VM registers it.
    api.wait_delay = [](kirima_context* ctx, std::uint32_t processId, std::uint64_t ticks) {
        auto& check = *reinterpret_cast<NativeCheck*>(ctx);
        check.shadowWait(
            processId,
            {.kind = Wait::Delay, .ticks = ticks, .token = check.activation_->continuation});
    };
    api.wait_event = [](kirima_context* ctx, std::uint32_t processId, const kirima_wait_item* items,
                        std::uint32_t count) {
        auto& check = *reinterpret_cast<NativeCheck*>(ctx);
        Wait wait{.kind = Wait::Event, .token = check.activation_->continuation};
        if (count == 1 && items && !items[0].guard) {
            const auto& part = items[0].part;
            wait.slot = part.slot;
            wait.firstElem = part.first_elem;
            wait.numElems = part.num_elems;
            wait.lsb = part.lsb;
            wait.width = part.width;
            wait.edge = items[0].edge;
        } else {
            wait.others = count;
        }
        check.shadowWait(processId, wait);
    };
    api.ending = [](kirima_context* ctx) -> int {
        const auto& trace = *reinterpret_cast<NativeCheck*>(ctx);
        return trace.end_ && trace.cursor_ >= *trace.end_;
    };
    // Replay the precise branch at which the reference VM took SIGINT or
    // reached its deadline. Reading the live clock again would move that stop.
    api.query_service = [](std::uint32_t id, std::uint32_t version) -> const void* {
        if (id == KIRIMA_SERVICE_CODE_COVERAGE) {
            // Compare online. No allocation or live counter access in the shadow.
            static constexpr kirima_code_coverage_api_v2 coverage{
                {sizeof(kirima_code_coverage_api_v2),
                 [](kirima_context* ctx, uint32_t point) {
                     return reinterpret_cast<NativeCheck*>(ctx)->compareHit(point, nullptr);
                 }},
                [](kirima_context* ctx, uint32_t index, const std::uint64_t* states) {
                    if (!states) return KIRIMA_ERROR;
                    return reinterpret_cast<NativeCheck*>(ctx)->compareHit(index, states);
                }};
            if (version == KIRIMA_CODE_COVERAGE_VERSION) return &coverage.v1;
            if (version == KIRIMA_CODE_COVERAGE_EXPR_VERSION) return &coverage;
            return nullptr;
        }
        if (id == KIRIMA_SERVICE_VIOLATION && version == KIRIMA_VIOLATION_VERSION) {
            static constexpr kirima_violation_api_v1 violations{
                sizeof(kirima_violation_api_v1), [](kirima_context* ctx, uint32_t, uint32_t site) {
                    return reinterpret_cast<NativeCheck*>(ctx)->compareHit(site, nullptr, true);
                }};
            return &violations;
        }
        static constexpr auto service = [] {
            kirima_process_api table{};
            table.checkpoint = [](kirima_context* ctx, std::uint32_t kind,
                                  std::uint32_t* taken) -> std::uint32_t {
                if (kind != KIRIMA_TAKE_INTERRUPT) return KIRIMA_PROCESS_INVALID;
                auto& trace = *reinterpret_cast<NativeCheck*>(ctx);
                *taken = ++trace.replayBranches_ == trace.interruptedBranch_;
                return KIRIMA_PROCESS_OK;
            };
            return table;
        }();
        if (id == KIRIMA_SERVICE_WAITING_TASK && version == KIRIMA_WAITING_TASK_VERSION) {
            static constexpr kirima_waiting_task_api_v1 task{
                sizeof(kirima_waiting_task_api_v1),
                [](kirima_context* ctx, uint32_t process, uint32_t block, const kirima_w4* inputs,
                   uint32_t count) {
                    auto& check = *reinterpret_cast<NativeCheck*>(ctx);
                    if (process != check.process_ || check.callBlock_ != block || check.sawCall_ ||
                        check.activation_->continuation != check.returnToken_ ||
                        check.cursor_ != check.expected_.size() || check.inputs_.size() != count ||
                        (count && !inputs))
                        return KIRIMA_ERROR;
                    for (uint32_t i = 0; i < count; ++i)
                        if (inputs[i].a != check.inputs_[i].a || inputs[i].b != check.inputs_[i].b)
                            return KIRIMA_ERROR;
                    check.sawCall_ = true;
                    // Private stop at the verified transfer; only the committed VM registers a
                    // wait.
                    return KIRIMA_STOP;
                }};
            return &task;
        }
        if (id == KIRIMA_SERVICE_SIGNAL && version == KIRIMA_SIGNAL_COUNTED_VERSION) {
            static constexpr kirima_signal_api_v2 counted{
                {},
                [](kirima_context* c, std::uint32_t p, std::uint32_t s, kirima_counted_slot* token,
                   kirima_w4* value) {
                    return reinterpret_cast<NativeCheck*>(c)->prepareCounted(p, s, token, value);
                },
                [](kirima_context* c, kirima_counted_slot token, kirima_w4 value,
                   std::uint64_t writes, std::uint64_t changes) {
                    return reinterpret_cast<NativeCheck*>(c)->commitCounted(token, value, writes,
                                                                            changes);
                },
                [](kirima_context* c, kirima_counted_slot token, kirima_w4 value) {
                    return reinterpret_cast<NativeCheck*>(c)->recordCounted(token, value);
                }};
            return &counted;
        }
        return id == KIRIMA_SERVICE_PROCESS && version == KIRIMA_PROCESS_VERSION ? &service
                                                                                 : nullptr;
    };
    // Without a budget a shared body stops at the first head of a loop.
    kirima_shared_activation shared{{&api, process, continuation, frame_.data(), nullptr}, 0, 0};
    auto& frame = shared.base;
    activation_ = &frame;
    auto* ctx = reinterpret_cast<kirima_context*>(this);
    prepareSiteEffect();
    const auto status = site ? site(ctx, &frame, &shadowSites_) : fn(ctx, &frame);
    activation_ = nullptr;
    steps_ = shared.steps;
    if (sawCall_ != callBlock_.has_value() || (sawCall_ && frame.continuation != returnToken_) ||
        sawWait_ != waited() || (sawWait_ && frame.continuation != expectedWait_.token) ||
        (!sawCall_ && !sawWait_ && frame.continuation != handOver_))
        wrong_ = UINT32_MAX;
    if (shadowWrites_) wrong_ = UINT32_MAX;
    if (!wrong_ && counted_.writes && (!counted_.prepared || !counted_.committed))
        wrong_ = counted_.slot.index();
    return status;
}
kirima_status NativeCheck::compareHit(std::uint32_t point, const std::uint64_t* states,
                                      bool violation) {
    if (nextHit_ < hits_.size()) {
        const auto& expected = hits_[nextHit_];
        if (point == expected.point && violation == expected.violation &&
            (states == nullptr) == expected.states.empty() &&
            (!states || std::equal(expected.states.begin(), expected.states.end(), states))) {
            ++nextHit_;
            return KIRIMA_DONE;
        }
    }
    if (!wrongHit_) wrongHit_ = point;
    return KIRIMA_ERROR;
}
std::string NativeCheck::codeMismatch(std::uint32_t body) const {
    if (!wrongHit_ && nextHit_ == hits_.size()) return {};
    const auto where = "tier-check code hit mismatch in process " + std::to_string(body) +
                       " at hit " + std::to_string(nextHit_);
    if (wrongHit_ && nextHit_ < hits_.size() && *wrongHit_ == hits_[nextHit_].point)
        return where + " expression term states differ at index " + std::to_string(*wrongHit_);
    return where + " expected " +
           (nextHit_ < hits_.size() ? std::to_string(hits_[nextHit_].point) : "end") + " got " +
           (wrongHit_ ? std::to_string(*wrongHit_) : "end");
}
bool NativeCheck::matchesFrame(std::span<const kernel::W4> frame) const {
    return std::ranges::equal(frame_, frame,
                              [](auto x, auto y) { return x.a == y.a && x.b == y.b; });
}
void NativeCheck::record(kernel::SlotBits at, const std::uint64_t* value, std::optional<Nba> nba) {
    const auto index = cursor_++;
    if (wrong_) return;
    if (index >= expected_.size() || expected_[index].slot != at.slot.index()) {
        wrong_ = at.slot.index();
        return;
    }
    const auto& e = expected_[index];
    if (shadowWrites_) {
        if (shadowWrites_ != 1 || !e.siteValid || !e.equal || nba) wrong_ = at.slot.index();
        shadowWrites_ = 0;
    }
    prepareSiteEffect();
    const auto& layout = store_.layout(at.slot);
    const unsigned width = at.width ? at.width : layout.width;
    const unsigned stride = layout.domain == kernel::Domain::Four ? 2 : 1;
    if (e.nba != nba || e.element != at.elem || e.lsb != at.lsb || e.width != width) {
        wrong_ = at.slot.index();
        return;
    }
    for (unsigned plane = 0; plane < stride; ++plane)
        if (!kernel::equalBits(values_.data() + e.valueOffset + plane, stride, 0, value + plane,
                               stride, 0, width))
            wrong_ = at.slot.index();
}
std::optional<std::uint32_t> NativeCheck::mismatch() const {
    if (wrong_) return wrong_;
    if (cursor_ < expected_.size()) return expected_[cursor_].slot;
    return {};
}
}  // namespace kirimasim::vm::detail
