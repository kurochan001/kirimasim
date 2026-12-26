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
    LevelCheck(const kirima_level_module_v3& module, const kernel::Store& store,
               std::vector<std::vector<kernel::SlotId>> slots);
    [[nodiscard]] bool covers(sir::ProcessId p) const { return bit_[p.index()] != 0; }
    /// The values of the member's slots, taken before the VM runs it.
    [[nodiscard]] std::vector<std::uint64_t> sample(sir::ProcessId p) const;
    /// A slot whose store, value or marks differ from the VM's, or nothing.
    [[nodiscard]] std::optional<std::uint32_t>
    mismatch(sir::ProcessId p, const std::vector<std::uint64_t>& before, const NativeCheck& vm);

private:
    struct Store {
        kernel::SlotBits at;
        std::vector<std::uint64_t> value;  ///< A pair of words for every 64 bits.
        bool changed = false;
        bool operator==(const Store& other) const {
            return at.slot == other.at.slot && at.elem == other.at.elem && at.lsb == other.at.lsb &&
                   at.width == other.at.width && value == other.value;
        }
    };
    /// A store as the slot takes it, without the bits that it cannot hold.
    [[nodiscard]] Store normalized(kernel::SlotBits at, const std::uint64_t* value) const;
    /// Stores in private words, and gives the bits that changed of a slot of
    /// one element and at most 64 bits, or 1 for any other change.
    [[nodiscard]] std::uint64_t apply(std::vector<std::uint64_t>& words, const Store& store) const;
    void mark(std::vector<std::uint64_t>& ready, const Store& store, std::uint64_t changed) const;
    void written(const Store& store);
    [[nodiscard]] std::optional<std::uint32_t>
    compare(sir::ProcessId p, const std::vector<std::uint64_t>& before, const NativeCheck& vm);
    [[nodiscard]] std::optional<std::uint32_t>
    compareClocked(sir::ProcessId p, const std::vector<std::uint64_t>& before,
                   const NativeCheck& vm);
    void run(sir::ProcessId p, const std::vector<std::uint64_t>& before, std::uint32_t direct);

    const kirima_level_module_v3& module_;
    const kernel::Store& store_;
    std::vector<std::vector<kernel::SlotId>> slots_;  ///< By SIR process.
    std::vector<std::uint32_t> function_;             ///< By SIR process.
    std::vector<std::uint64_t> bit_;                  ///< By SIR process; 0 for no member.
    // The private slots, laid out as in the store, after a pair for any other.
    std::vector<std::uint64_t> words_, offsets_;
    std::vector<std::uint32_t> direct_;
    std::vector<std::uint64_t> ready_, expectedReady_;
    std::vector<Store> expected_;            ///< The VM's stores, or its nonblocking assignments.
    std::vector<kirima_level_nba_v3> nbas_;  ///< Those of a clocked function.
    std::vector<std::uint64_t> nbaWords_;
    std::vector<std::uint32_t> violations_,
        expectedViolations_;  ///< Those of the function and the VM.
    std::size_t next_ = 0;
    std::uint64_t stores_ = 0, changes_ = 0;  ///< Through the kernel, in one run.
    std::optional<std::uint32_t> wrong_;
    kirima_kernel_api api_{};
    kirima_level_batch_v3 batch_{};
};
}  // namespace kirimasim::vm::detail
