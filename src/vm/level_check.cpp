// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "level_check.h"

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/process_abi.h"
#include "kirimasim/kernel/violation_abi.h"

#include <algorithm>
#include <ranges>
#include <span>
#include <utility>

namespace kirimasim::vm::detail {
LevelCheck::LevelCheck(const kirima_level_module_v3& module, const kernel::Store& store,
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
        check.written(check.normalized({kernel::SlotId{slot}, elem, lsb, width}, value));
        return 1;
    };
    api_.ending = [](kirima_context*) -> int { return 0; };
    // A function that a member calls asks for interrupts at its branches.
    api_.query_service = [](std::uint32_t id, std::uint32_t version) -> const void* {
        if (id == KIRIMA_SERVICE_VIOLATION && version == KIRIMA_VIOLATION_VERSION) {
            static constexpr kirima_violation_api_v1 violations{
                sizeof(kirima_violation_api_v1),
                [](kirima_context* c, std::uint32_t, std::uint32_t site) {
                    reinterpret_cast<LevelCheck*>(c)->violations_.push_back(site);
                    return KIRIMA_DONE;
                }};
            return &violations;
        }
        static constexpr auto service = [] {
            kirima_process_api table{};
            table.checkpoint = [](kirima_context*, std::uint32_t,
                                  std::uint32_t* taken) -> std::uint32_t {
                *taken = 0;
                return KIRIMA_PROCESS_OK;
            };
            return table;
        }();
        return id == KIRIMA_SERVICE_PROCESS && version == KIRIMA_PROCESS_VERSION ? &service
                                                                                 : nullptr;
    };
}

std::vector<std::uint64_t> LevelCheck::sample(sir::ProcessId p) const {
    std::vector<std::uint64_t> words(2);
    for (const auto slot : slots_[p.index()]) {
        const auto& layout = store_.layout(slot);
        const auto* at = store_.element(slot, 0);
        words.insert(words.end(), at, at + std::size_t{layout.elements} * layout.elemWords);
    }
    return words;
}

LevelCheck::Store LevelCheck::normalized(kernel::SlotBits at, const std::uint64_t* value) const {
    const auto& layout = store_.layout(at.slot);
    if (!at.width) at.lsb = 0;
    if (!at.width) at.width = layout.width;
    const bool four = layout.domain == kernel::Domain::Four;
    const bool two = !four || store_.approximateTwoState();
    Store store{at, {}, false};
    for (std::uint32_t bit = 0; bit < at.width; bit += 64) {
        const auto bits = kernel::mask(std::min<std::uint32_t>(64, at.width - bit));
        const auto a = four ? value[bit / 32] : value[bit / 64];
        const auto b = four ? value[bit / 32 + 1] : 0;
        store.value.push_back((two ? a & ~b : a) & bits);
        store.value.push_back(two ? 0 : b & bits);
    }
    return store;
}

std::uint64_t LevelCheck::apply(std::vector<std::uint64_t>& words, const Store& store) const {
    const auto& layout = store_.layout(store.at.slot);
    const unsigned planes = layout.domain == kernel::Domain::Four ? 2 : 1;
    auto* at = words.data() + offsets_[store.at.slot.index()] +
               std::size_t{store.at.elem} * layout.elemWords;
    const std::uint64_t old[] = {at[0], planes == 2 ? at[1] : 0};
    bool changed = false;
    for (unsigned plane = 0; plane < planes; ++plane) {
        const auto* value = store.value.data() + plane;
        if (kernel::equalBits(at + plane, planes, store.at.lsb, value, 2, 0, store.at.width))
            continue;
        changed = true;
        kernel::copyBits(at + plane, planes, store.at.lsb, value, 2, 0, store.at.width);
    }
    if (!changed || layout.elements != 1 || layout.width > 64) return changed;
    return (old[0] ^ at[0]) | (planes == 2 ? old[1] ^ at[1] : 0);
}

void LevelCheck::mark(std::vector<std::uint64_t>& ready, const Store& store,
                      std::uint64_t changed) const {
    const auto slot = store.at.slot.index();
    if (slot >= module_.slot_count) return;
    for (auto i = module_.first[slot]; i < module_.first[slot + 1]; ++i)
        if (changed & module_.marks[i].bits)
            ready[module_.marks[i].function] |= module_.marks[i].members;
}

// A store that the function leaves to the kernel.
void LevelCheck::written(const Store& store) {
    ++stores_;
    if (!offsets_[store.at.slot.index()]) {
        if (!wrong_) wrong_ = store.at.slot.index();
        return;
    }
    const auto changed = apply(words_, store);
    if (changed) ++changes_;
    if (batch_.direct[store.at.slot.index()] == KIRIMA_LEVEL_UNWATCHED) {
        mark(ready_, store, changed);
        return;
    }
    // The function keeps a store that changes nothing to itself where it can.
    while (next_ < expected_.size() && !(expected_[next_] == store) && !expected_[next_].changed)
        ++next_;
    if (next_ == expected_.size() || !(expected_[next_] == store)) {
        if (!wrong_) wrong_ = store.at.slot.index();
        return;
    }
    ++next_;
}

void LevelCheck::run(sir::ProcessId p, const std::vector<std::uint64_t>& before,
                     std::uint32_t direct) {
    const auto& slots = slots_[p.index()];
    words_ = before;
    for (const auto slot : slots)
        direct_[slot.index()] = direct;
    std::ranges::fill(ready_, 0);
    next_ = 0;
    stores_ = changes_ = 0;
    violations_.clear();
    const auto bit = bit_[p.index()];
    const auto f = function_[p.index()];
    const bool cyclic = module_.functions[f].kind == KIRIMA_LEVEL_CYCLIC;
    if (cyclic) ready_[f] = bit;
    batch_ = {{words_.data(), words_.data()},
              offsets_.data(),
              direct_.data(),
              ready_.data(),
              0,
              0,
              reinterpret_cast<kirima_context*>(this),
              &api_,
              KIRIMA_LEVEL_QUEUED,
              0,
              cyclic ? bit : 0,
              0,
              nbas_.data(),
              nbaWords_.data(),
              0,
              0};
    const bool completed = module_.functions[f].evaluate(&batch_, cyclic ? 0 : bit) == bit;
    if ((!completed || violations_ != expectedViolations_) && !wrong_)
        wrong_ = slots.front().index();
}

std::optional<std::uint32_t> LevelCheck::mismatch(sir::ProcessId p,
                                                  const std::vector<std::uint64_t>& before,
                                                  const NativeCheck& vm) {
    const auto& slots = slots_[p.index()];
    std::uint64_t place = 2;
    for (const auto slot : slots) {
        offsets_[slot.index()] = place;
        place += std::uint64_t{store_.layout(slot).elements} * store_.layout(slot).elemWords;
    }
    expectedViolations_.clear();
    vm.eachViolation([&](std::uint32_t site) { expectedViolations_.push_back(site); });
    const auto result = compare(p, before, vm);
    for (const auto slot : slots)
        offsets_[slot.index()] = direct_[slot.index()] = 0;
    return result;
}

// A clocked member stores nothing itself. Its assignments have the order,
// the places and the values of the VM's.
std::optional<std::uint32_t> LevelCheck::compareClocked(sir::ProcessId p,
                                                        const std::vector<std::uint64_t>& before,
                                                        const NativeCheck& vm) {
    const auto& body = module_.functions[function_[p.index()]];
    expected_.clear();
    wrong_.reset();
    vm.eachNba([&](kernel::SlotBits at, const std::uint64_t* value) {
        expected_.push_back(normalized(at, value));
    });
    nbas_.resize(body.nbas);
    nbaWords_.resize(body.words);
    run(p, before, KIRIMA_LEVEL_KERNEL);
    if (wrong_) return wrong_;
    for (std::uint32_t i = 0; i < batch_.nba_count; ++i) {
        const auto& n = nbas_[i];
        const std::uint64_t value[] = {n.a, n.b};
        const auto made = normalized({kernel::SlotId{n.slot}, n.elem, n.lsb, n.width},
                                     n.width > 64 ? nbaWords_.data() + n.a : value);
        if (i >= expected_.size() || !(made == expected_[i])) return n.slot;
    }
    if (batch_.nba_count < expected_.size()) return expected_[batch_.nba_count].at.slot.index();
    if (batch_.writes || stores_) return slots_[p.index()].front().index();
    return {};
}

std::optional<std::uint32_t> LevelCheck::compare(sir::ProcessId p,
                                                 const std::vector<std::uint64_t>& before,
                                                 const NativeCheck& vm) {
    const auto& slots = slots_[p.index()];
    if (module_.functions[function_[p.index()]].kind == KIRIMA_LEVEL_CLOCKED)
        return compareClocked(p, before, vm);
    // What the stores of the VM do to the sample.
    auto after = before;
    std::uint64_t changes = 0;
    expected_.clear();
    wrong_.reset();
    std::ranges::fill(expectedReady_, 0);
    vm.eachStore([&](kernel::SlotBits at, const std::uint64_t* value) {
        if (!offsets_[at.slot.index()]) {
            wrong_ = at.slot.index();
            return;
        }
        auto& store = expected_.emplace_back(normalized(at, value));
        const auto changed = apply(after, store);
        store.changed = changed != 0;
        changes += store.changed;
        mark(expectedReady_, store, changed);
    });
    if (wrong_) return wrong_;
    // A member of a loop is not woken by its own stores.
    const auto function = function_[p.index()];
    if (module_.functions[function].kind == KIRIMA_LEVEL_CYCLIC)
        expectedReady_[function] &= ~bit_[p.index()];
    // A process that the member's stores called may have stored here too.
    // The sample is then not what the member read.
    if (sample(p) != after) return {};

    const auto anyStore = [&] {
        return (expected_.empty() ? slots.front() : expected_.front().at.slot).index();
    };
    run(p, before, KIRIMA_LEVEL_UNWATCHED);
    if (wrong_) return wrong_;
    for (const auto slot : std::views::reverse(slots))
        if (const auto at = static_cast<std::ptrdiff_t>(offsets_[slot.index()]);
            !std::equal(words_.begin() + at, words_.end(), after.begin() + at))
            return slot.index();
    if (words_ != after || batch_.writes + stores_ != expected_.size() ||
        batch_.changes + changes_ != changes || ready_ != expectedReady_)
        return anyStore();

    run(p, before, KIRIMA_LEVEL_KERNEL);
    if (wrong_) return wrong_;
    for (; next_ < expected_.size(); ++next_)
        if (expected_[next_].changed) return expected_[next_].at.slot.index();
    if (batch_.writes + stores_ != expected_.size() || batch_.changes) return anyStore();
    return {};
}
}  // namespace kirimasim::vm::detail
