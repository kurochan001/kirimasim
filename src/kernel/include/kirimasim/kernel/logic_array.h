// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// One output term of the PLA modeling tasks, $async$and$array and its like
// (IEEE 1800-2023 20.16; SYSTEM_TASKS.md 18).
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

struct LogicArray {
    bool conjunction = true;  ///< and, nand; otherwise or, nor.
    bool inverted = false;    ///< nand, nor.
    bool plane = false;       ///< The plane format of the personality.
};
/// The array of a name such as "and$array", the end of a task's name.
std::optional<LogicArray> logicArrayOf(std::string_view name);

/// The output term of a word of the personality for the input terms, both of
/// `width` bits in groups of 64 from the least significant.
W4 logicArrayTerm(LogicArray array, std::span<const W4> word, std::span<const W4> terms,
                  std::uint32_t width) noexcept;

}  // namespace kirimasim::kernel
