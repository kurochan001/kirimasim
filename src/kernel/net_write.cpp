// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The net-write contract, sections 2-6: physical capabilities, temporary public
// deposits and the same force ownership used by HDL statements, bit by bit
// (VPI_SPEC.md, "Parts of nets, elements and strengths").
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <vector>

namespace kirimasim::kernel {
namespace {
/// The strength of bit `i` of a value: the one that it was given with, or
/// strong for 0, 1 and x and highz for z.
StrengthRange strengthOf(std::span<const W4> value, std::uint32_t i,
                         std::optional<StrengthRange> given) {
    if (given) return *given;
    const W4 scalar{(value[i / 64].a >> (i % 64)) & 1U, (value[i / 64].b >> (i % 64)) & 1U};
    W4 packed;
    static_cast<void>(makeStrengthValue({&packed, 1}, 1, {&scalar, 1}, 6, 6));
    return strengthRangeAt({&packed, 1}, 0).value_or(StrengthRange{});
}
}  // namespace

StrengthPublication Scheduler::writeNet(SlotBits target, std::span<const W4> value,
                                        NetWriteKind kind,
                                        std::optional<StrengthRange> strength) noexcept {
    auto& bank = ctx_.strengthDrivers();
    if (kind != NetWriteKind::Deposit && kind != NetWriteKind::Force &&
        kind != NetWriteKind::Release)
        return {StrengthError::InvalidValue};
    if (target.slot.index() < heldNets_.size() && heldNets_[target.slot.index()] &&
        target.slot.index() < store_.size() && !ctx_.strengths().registered(target.slot))
        return writeHeldNet(target, value, kind, strength);
    if (!bank.started_ || target.slot.index() >= store_.size() ||
        !ctx_.strengths().registered(target.slot))
        return {StrengthError::InvalidTarget};
    if (bank.forcing_ || ctx_.strengths().publishing_) return {StrengthError::Reentrant};
    const auto layout = store_.layout(target.slot);
    if (layout.domain != Domain::Four || target.elem >= layout.elements ||
        layout.width > bank.nodes_.size())
        return {StrengthError::InvalidTarget};
    const std::uint32_t width = target.width == 0 ? layout.width : target.width;
    if (target.lsb > layout.width || width > layout.width - target.lsb)
        return {StrengthError::InvalidTarget};
    target.width = width;
    if ((kind != NetWriteKind::Release && value.size() != (target.width - 1) / 64 + 1) ||
        (strength && width != 1))
        return {StrengthError::InvalidShape};
    const auto savedWalking = walking_;
    const auto savedDraining = draining_;
    try {
        // Every bit of the net, which may be an element of an array, is a
        // node of one component, whichever of its bits are written.
        std::vector<std::uint32_t> all(layout.width, UINT32_MAX);
        std::optional<std::uint32_t> component;
        for (std::uint32_t n = 0; n < bank.nodes_.size(); ++n) {
            const auto& at = bank.nodes_[n].spec.at;
            if (at.slot == target.slot && at.elem == target.elem) {
                if (at.lsb >= layout.width || all[at.lsb] != UINT32_MAX)
                    return {StrengthError::InvalidTarget};
                const auto owner = bank.nodes_[n].spec.component;
                if (component && *component != owner) return {StrengthError::InvalidTarget};
                component = owner;
                if (kind == NetWriteKind::Deposit &&
                    bank.components_[bank.nodes_[n].spec.component].edgeCount != 0)
                    return {StrengthError::UnsupportedHold};
                all[at.lsb] = n;
            }
        }
        if (std::ranges::find(all, UINT32_MAX) != all.end()) return {StrengthError::InvalidTarget};
        const std::vector<std::uint32_t> nodes(all.begin() + target.lsb,
                                               all.begin() + target.lsb + target.width);
        if (takeStrengthInterrupt())
            return {reason_ == EndReason::ResourceLimit ? StrengthError::ResourceLimit
                                                        : StrengthError::Interrupted};
        if (kind == NetWriteKind::Deposit) {
            std::vector<std::optional<StrengthRange>> before;
            std::vector<StrengthRange> after;
            std::vector<StrengthUpdate> updates;
            before.reserve(nodes.size());
            after.reserve(nodes.size());
            updates.reserve(nodes.size());
            for (std::uint32_t bit = 0; bit < target.width; ++bit) {
                const auto n = nodes[bit];
                before.push_back(bank.deposits_[n]);
                after.push_back(bank.forces_[n].value_or(strengthOf(value, bit, strength)));
            }
            for (std::uint32_t bit = 0; bit < target.width; ++bit)
                updates.push_back({bank.nodes_[nodes[bit]].spec.at, {&after[bit], 1}});
            for (std::uint32_t bit = 0; bit < target.width; ++bit)
                if (!bank.forces_[nodes[bit]]) bank.setDeposit(nodes[bit], after[bit]);
            beginWalk();
            const auto result = publishStrengths(updates);
            if (!result.committed)
                for (std::uint32_t bit = 0; bit < target.width; ++bit)
                    bank.setDeposit(nodes[bit], before[bit]);
            endWalk();
            // P6 M6: a deposit on a load point's net reaches its load.
            if (result.committed)
                for (const auto n : nodes)
                    publishLoadPoints(bank.nodes_[n].spec.component);
            return result;
        }
        std::vector<StrengthForceUpdate> updates;
        updates.reserve(nodes.size());
        for (std::uint32_t bit = 0; bit < target.width; ++bit) {
            std::optional<W4> scalar;
            if (kind == NetWriteKind::Force)
                scalar = W4{(value[bit / 64].a >> (bit % 64)) & 1U,
                            (value[bit / 64].b >> (bit % 64)) & 1U};
            updates.push_back({nodes[bit], scalar, scalar ? strength : std::nullopt});
        }
        markHeld(target.slot, true, false, true);
        beginWalk();
        const auto result = setStrengthForces(updates);
        if (result.committed) {
            auto& held = held_[heldOf_[target.slot.index()]];
            const auto index = static_cast<int>(Hold::Force);
            auto* const now =
                held.value[index].data() + std::size_t{target.elem} * layout.elemWords;
            for (std::uint32_t bit = 0; bit < target.width; ++bit) {
                const auto at = target.lsb + bit;
                held.owner[index][std::size_t{target.elem} * layout.width + at] =
                    kind == NetWriteKind::Force ? kVpiHolder : kNoHolder;
                if (const auto& given = updates[bit].value) {
                    copyBits(now, 2, at, &given->a, 1, 0, 1);
                    copyBits(now + 1, 2, at, &given->b, 1, 0, 1);
                }
            }
        }
        endWalk();
        return result;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    }
    walking_ = savedWalking;
    draining_ = savedDraining;
    if (savedWalking == 0 && !savedDraining) lateChanges_.clear();
    return {StrengthError::ResourceLimit};
}

// A net outside the strength network: one driver or none writes it, so
// held storage keeps the drivers' value apart from a deposit or a force,
// as for HDL force (VPI_SPEC.md, held net-write amendment; SCHEDULER_SPEC.md
// 14). The binding's capability was verified with the design.
StrengthPublication Scheduler::writeHeldNet(SlotBits target, std::span<const W4> value,
                                            NetWriteKind kind,
                                            std::optional<StrengthRange> strength) noexcept {
    const auto layout = store_.layout(target.slot);
    // A net of a user-defined nettype may hold two-state values and reals.
    if (layout.domain == Domain::Handle || target.elem >= layout.elements)
        return {StrengthError::InvalidTarget};
    const unsigned stride = layout.domain == Domain::Four ? 2 : 1;
    const std::uint32_t width = target.width == 0 ? layout.width : target.width;
    if (target.lsb > layout.width || width > layout.width - target.lsb)
        return {StrengthError::InvalidTarget};
    if ((kind != NetWriteKind::Release && value.size() != (width - 1) / 64 + 1) ||
        (strength && width != 1))
        return {StrengthError::InvalidShape};
    const auto s = target.slot.index();
    if (s < heldOf_.size() && heldOf_[s] != kNotHeld && !held_[heldOf_[s]].net)
        return {StrengthError::InvalidTarget};
    try {
        markHeld(target.slot, true, false);
        std::vector<std::uint64_t> words(std::size_t{stride} * wordsFor(width), 0);
        if (kind != NetWriteKind::Release)
            for (std::size_t w = 0; w < value.size(); ++w) {
                words[stride * w] = value[w].a;
                if (stride == 2) words[2 * w + 1] = value[w].b;
            }
        Held& h = held_[heldOf_[s]];
        const std::uint64_t first = std::uint64_t{target.elem} * layout.width + target.lsb;
        // Before the room for a strength is made, nothing is changed.
        if (strength)
            for (auto& given : h.given)
                if (given.empty()) given.resize(h.owner[0].size());
        const SlotPart part{target.slot, target.elem, 1, target.lsb, width};
        if (kind == NetWriteKind::Deposit) {
            // The deposit replaces the bits it names that no force holds,
            // until a driver's write changes the net (net-write contract 3).
            auto* const now = h.value[0].data() + std::size_t{target.elem} * layout.elemWords;
            for (std::uint32_t i = 0; i < width; ++i) {
                if (h.owner[1][first + i] != kNoHolder) continue;
                h.owner[0][first + i] = kDepositHolder;
                give(h, Hold::Assign, first + i, strength);
                for (unsigned plane = 0; plane < stride; ++plane)
                    copyBits(now + plane, stride, target.lsb + i, words.data() + plane, stride, i,
                             1);
                h.deposited = true;
            }
            showHeld(target.slot, target.elem, target.lsb, width);
        } else if (kind == NetWriteKind::Force) {
            hold(Hold::Force, kVpiHolder, part);
            give(h, Hold::Force, first, strength);
            writeHeld(Hold::Force, kVpiHolder, {target.slot, target.elem, target.lsb, width},
                      words.data());
        } else {
            release(Hold::Force, part);
        }
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return {StrengthError::ResourceLimit};
    } catch (const std::length_error&) {
        outOfMemory();
        return {StrengthError::ResourceLimit};
    }
    return {StrengthError::None, true, true};
}

void Scheduler::writeQuietly(SlotBits at, const std::uint64_t* value) {
    const SlotLayout& l = store_.layout(at.slot);
    const unsigned stride = l.domain == Domain::Four ? 2 : 1;
    const std::uint32_t width = at.width == 0 ? l.width : at.width;
    const bool approximate = stride == 2 && store_.approximateTwoState();
    Held* const h = at.slot.index() < heldOf_.size() && heldOf_[at.slot.index()] != kNotHeld
                        ? &held_[heldOf_[at.slot.index()]]
                        : nullptr;
    std::uint64_t* const shown = store_.element(at.slot, at.elem);
    for (std::uint32_t i = 0; i < width; ++i) {
        const auto to = at.lsb + i;
        std::uint64_t bit[2] = {(value[std::size_t{i / 64} * stride] >> (i % 64)) & 1U, 0};
        if (stride == 2) bit[1] = (value[std::size_t{i / 64} * stride + 1] >> (i % 64)) & 1U;
        if (approximate) {
            bit[0] &= ~bit[1];
            bit[1] = 0;
        }
        const std::uint64_t whole = std::uint64_t{at.elem} * l.width + to;
        const bool held =
            h != nullptr && (h->owner[0][whole] != kNoHolder || h->owner[1][whole] != kNoHolder);
        for (unsigned plane = 0; plane < stride; ++plane) {
            if (h != nullptr)
                copyBits(h->base.data() + std::size_t{at.elem} * l.elemWords + plane, stride, to,
                         bit + plane, stride, 0, 1);
            if (!held) copyBits(shown + plane, stride, to, bit + plane, stride, 0, 1);
        }
    }
    if (tracingRace()) observeRaceSlot(at.slot, at.elem);
}

void Scheduler::give(Held& h, Hold level, std::uint64_t bit,
                     std::optional<StrengthRange> strength) {
    auto& given = h.given[static_cast<int>(level)];
    if (!given.empty()) given[bit] = strength;
}

void Scheduler::heldStrengths(SlotBits at, std::span<StrengthRange> out) const noexcept {
    if (at.slot.index() >= heldOf_.size() || heldOf_[at.slot.index()] == kNotHeld) return;
    const Held& h = held_[heldOf_[at.slot.index()]];
    if (h.given[0].empty()) return;
    const std::uint64_t first = std::uint64_t{at.elem} * store_.layout(at.slot).width + at.lsb;
    for (std::size_t i = 0; i < out.size() && first + i < h.owner[0].size(); ++i)
        for (const int level : {1, 0}) {
            if (h.owner[level][first + i] == kNoHolder) continue;
            out[i] = h.given[level][first + i].value_or(out[i]);
            break;
        }
}
}  // namespace kirimasim::kernel
