// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Four-state 64-bit words and their fast bitwise operations.
//
// C models and generated C++20 share the word type across the kernel ABI.

#pragma once

#include <stdint.h>

/// 64 four-state bits. Each bit position is encoded by the pair (a, b),
/// with the same meaning as aval/bval in VPI s_vpi_vecval and DPI
/// svLogicVecVal:
///
///   value | a | b
///   ------+---+---
///     0   | 0 | 0
///     1   | 1 | 0
///     Z   | 0 | 1
///     X   | 1 | 1
typedef struct kirima_w4 {
    uint64_t a;
    uint64_t b;
} kirima_w4;

#ifdef __cplusplus
#include <cstdint>

namespace kirimasim::kernel {

using W4 = ::kirima_w4;

/// Bitwise AND of two four-state words.
///
/// When neither input has an X or Z bit, only the two-state AND is computed.
/// Otherwise, per bit: the result is 0 if either input is a known 0, 1 if
/// both inputs are known 1, and X in every other case.
///
/// The reference definition lives in valsem; tests/unit compares the two.
inline W4 and4(W4 x, W4 y) {
    if ((x.b | y.b) == 0) return {x.a & y.a, 0};               // no X/Z: two-state only
    const std::uint64_t zero = (~x.a & ~x.b) | (~y.a & ~y.b);  // either side is a known 0
    const std::uint64_t one = (x.a & ~x.b) & (y.a & ~y.b);     // both sides are known 1
    return {~zero, ~zero & ~one};                              // everything else is X
}

}  // namespace kirimasim::kernel
#endif
