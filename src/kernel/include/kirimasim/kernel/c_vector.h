// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <type_traits>

#include "kirimasim/kernel/bits.h"
#include "svdpi.h"

namespace kirimasim::kernel {
/// IEEE 1800-2023 H.7.7. VPI and DPI use the same 32-bit logic words.
/// Both spans hold their full-width vector, least significant word first.
template <typename Word>
void toCVector(std::span<const W4> input, std::uint32_t width, std::span<Word> output) {
    static_assert(std::is_same_v<Word, svBitVecVal> || std::is_same_v<Word, svLogicVecVal>);
    for (std::size_t i = 0; i < output.size(); ++i) {
        const unsigned shift = 32U * (i % 2);
        const auto keep = static_cast<std::uint32_t>(mask(std::min(width, 32U)));
        const auto a = static_cast<std::uint32_t>(input[i / 2].a >> shift) & keep;
        if constexpr (std::is_same_v<Word, svBitVecVal>)
            output[i] = a;
        else
            output[i] = {a, static_cast<std::uint32_t>(input[i / 2].b >> shift) & keep};
        width -= std::min(width, 32U);
    }
}

template <typename Word>
void fromCVector(std::span<const Word> input, std::uint32_t width, std::span<W4> output) {
    static_assert(std::is_same_v<Word, svBitVecVal> || std::is_same_v<Word, svLogicVecVal>);
    std::ranges::fill(output, W4{});
    for (std::size_t i = 0; i < input.size(); ++i) {
        const unsigned shift = 32U * (i % 2);
        const auto keep = mask(std::min(width, 32U));
        if constexpr (std::is_same_v<Word, svBitVecVal>) {
            output[i / 2].a |= (input[i] & keep) << shift;
        } else {
            output[i / 2].a |= (input[i].aval & keep) << shift;
            output[i / 2].b |= (input[i].bval & keep) << shift;
        }
        width -= std::min(width, 32U);
    }
}
}  // namespace kirimasim::kernel
