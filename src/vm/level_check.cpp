// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "level_check.h"

#include "kirimasim/kernel/bits.h"

#include <algorithm>
#include <span>

namespace kirimasim::vm::detail {
LevelCheck::LevelCheck(const kirima_level_module_v1& module, const kernel::Store& store,
                       std::vector<std::vector<kernel::SlotId>> slots)
    : module_(module), store_(store), slots_(std::move(slots)), function_(slots_.size()),
      bit_(slots_.size()), offsets_(store.size()), direct_(store.size()),
      ready_(module.function_count), expectedReady_(module.function_count) {
    const std::span functions(module.functions, module.function_count);
    for (std::uint32_t f = 0; f < functions.size(); ++f)
        for (std::uint32_t i = 0; i < functions[f].member_count; ++i) {
            function_[functions[f].members[i]] = f;
            bit_[functions[f].members[i]] = UINT64_C(1) << i;
        }
    // The function sees no other entry of the kernel, and never the run.
    api_.write = [](kirima_context* c, std::uint32_t slot, std::uint32_t elem, std::uint32_t lsb,
                    std::uint32_t width, const std::uint64_t* value) -> int {
        auto& check = *reinterpret_cast<LevelCheck*>(c);
        if (elem && !check.wrong_) check.wrong_ = slot;
        check.record({slot, lsb, width, value[0], value[1]});
        return 1;
    };
    api_.ending = [](kirima_context*) -> int { return 0; };
}

std::vector<std::uint64_t> LevelCheck::sample(sir::ProcessId p) const {
    std::vector<std::uint64_t> words(2);
    for (const auto slot : slots_[p.index()]) {
        const auto* at = store_.element(slot, 0);
        words.push_back(at[0]);
        words.push_back(store_.layout(slot).domain == kernel::Domain::Four ? at[1] : 0);
    }
    return words;
}

void LevelCheck::record(const Store& store) {
    const auto differs = [&] {
        if (next_ == expected_.size()) return true;
        const auto& e = expected_[next_];
        return e.slot != store.slot || e.lsb != store.lsb || e.width != store.width ||
               e.a != store.a || e.b != store.b;
    };
    if (differs()) {
        if (!wrong_) wrong_ = store.slot;
        return;
    }
    ++next_;
    const auto bits = kernel::mask(store.width) << store.lsb;
    auto* at = words_.data() + offsets_[store.slot];
    at[0] = (at[0] & ~bits) | (store.a << store.lsb);
    at[1] = (at[1] & ~bits) | (store.b << store.lsb);
}

void LevelCheck::run(sir::ProcessId p, const std::vector<std::uint64_t>& before,
                     std::uint32_t direct) {
    const auto& slots = slots_[p.index()];
    words_ = before;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        offsets_[slots[i].index()] = 2 * (i + 1);
        direct_[slots[i].index()] = direct;
    }
    std::ranges::fill(ready_, 0);
    batch_ = {{words_.data(), words_.data()},
              offsets_.data(),
              direct_.data(),
              ready_.data(),
              0,
              0,
              reinterpret_cast<kirima_context*>(this),
              &api_,
              KIRIMA_LEVEL_QUEUED};
    const auto bit = bit_[p.index()];
    if (module_.functions[function_[p.index()]].evaluate(&batch_, bit) != bit && !wrong_)
        wrong_ = slots.front().index();
    for (const auto slot : slots)
        offsets_[slot.index()] = direct_[slot.index()] = 0;
}

std::optional<std::uint32_t> LevelCheck::mismatch(sir::ProcessId p,
                                                  const std::vector<std::uint64_t>& before,
                                                  const NativeCheck& vm) {
    const auto& slots = slots_[p.index()];
    // What the stores of the VM do to the sample.
    auto after = before;
    std::uint64_t writes = 0;
    expected_.clear();
    wrong_.reset();
    next_ = 0;
    std::ranges::fill(expectedReady_, 0);
    vm.eachStore([&](kernel::SlotBits at, const std::uint64_t* value) {
        ++writes;
        const auto known = std::ranges::find(slots, at.slot);
        const auto& layout = store_.layout(at.slot);
        if (known == slots.end() || at.elem) {
            wrong_ = at.slot.index();
            return;
        }
        const bool four = layout.domain == kernel::Domain::Four;
        const auto width = at.width ? at.width : layout.width;
        const auto lsb = at.width ? at.lsb : 0;
        const bool two = !four || store_.approximateTwoState();
        const auto low = kernel::mask(width);
        const auto a = (four && two ? value[0] & ~value[1] : value[0]) & low;
        const auto b = two ? 0 : value[1] & low;
        auto* words = after.data() + 2 * (known - slots.begin() + 1);
        const auto changed = ((words[0] ^ (a << lsb)) | (words[1] ^ (b << lsb))) & (low << lsb);
        if (!changed) return;
        words[0] = (words[0] & ~(low << lsb)) | (a << lsb);
        words[1] = (words[1] & ~(low << lsb)) | (b << lsb);
        expected_.push_back({at.slot.index(), lsb, width, a, b});
        const auto slot = at.slot.index();
        if (slot >= module_.slot_count) return;
        for (auto i = module_.first[slot]; i < module_.first[slot + 1]; ++i)
            if (changed & module_.marks[i].bits)
                expectedReady_[module_.marks[i].function] |= module_.marks[i].members;
    });
    if (wrong_) return wrong_;
    // A process that the member's stores called may have stored here too.
    // The sample is then not what the member read.
    if (sample(p) != after) return {};

    const auto written = [&] {
        return expected_.empty() ? slots.front().index() : expected_.front().slot;
    };
    run(p, before, KIRIMA_LEVEL_UNWATCHED);
    if (wrong_) return wrong_;
    for (std::size_t i = 0; i < words_.size(); ++i)
        if (words_[i] != after[i]) return i < 2 ? written() : slots[i / 2 - 1].index();
    if (batch_.writes != writes || batch_.changes != expected_.size() || ready_ != expectedReady_)
        return written();

    run(p, before, KIRIMA_LEVEL_KERNEL);
    if (wrong_) return wrong_;
    if (next_ != expected_.size()) return expected_[next_].slot;
    if (batch_.writes + next_ != writes || batch_.changes) return written();
    return {};
}
}  // namespace kirimasim::vm::detail
