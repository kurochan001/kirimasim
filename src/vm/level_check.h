// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/sir/design.h"
#include "native_check.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace kirimasim::vm::detail {
/// Compares a level function (CODEGEN_SPEC, P15 M1), one member at a time,
/// with the stores of that member in the VM. The function runs twice on
/// private copies of the member's slots: storing in the slots itself, for the
/// values and the marks, and storing through the kernel, for the order.
class LevelCheck {
public:
    /// `slots` gives the kernel slots that a SIR process names.
    LevelCheck(const kirima_level_module_v1& module, const kernel::Store& store,
               std::vector<std::vector<kernel::SlotId>> slots);
    [[nodiscard]] bool covers(sir::ProcessId p) const { return bit_[p.index()] != 0; }
    /// The values of the member's slots, taken before the VM runs it.
    [[nodiscard]] std::vector<std::uint64_t> sample(sir::ProcessId p) const;
    /// A slot whose store, value or marks differ from the VM's, or nothing.
    [[nodiscard]] std::optional<std::uint32_t>
    mismatch(sir::ProcessId p, const std::vector<std::uint64_t>& before, const NativeCheck& vm);

private:
    struct Store {
        std::uint32_t slot, lsb, width;
        std::uint64_t a, b;
    };
    void record(const Store& store);
    void run(sir::ProcessId p, const std::vector<std::uint64_t>& before, std::uint32_t direct);

    const kirima_level_module_v1& module_;
    const kernel::Store& store_;
    std::vector<std::vector<kernel::SlotId>> slots_;  ///< By SIR process.
    std::vector<std::uint32_t> function_;             ///< By SIR process.
    std::vector<std::uint64_t> bit_;                  ///< By SIR process; 0 for no member.
    // The private slots: two words each, after a pair for any other slot.
    std::vector<std::uint64_t> words_, offsets_;
    std::vector<std::uint32_t> direct_;
    std::vector<std::uint64_t> ready_, expectedReady_;
    std::vector<Store> expected_;  ///< The VM's stores that changed a value.
    std::size_t next_ = 0;
    std::optional<std::uint32_t> wrong_;
    kirima_kernel_api api_{};
    kirima_level_batch_v1 batch_{};
};
}  // namespace kirimasim::vm::detail
