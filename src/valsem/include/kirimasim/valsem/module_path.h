// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "kirimasim/valsem/logic.h"

namespace kirimasim::valsem {
/// Path conditions use only the LSB; X and Z enable (state-dependent contract §2).
bool modulePathEnabled(Logic lsb);
/// Independent scalar module-path reference, approved specify contract §2.
/// Invalid arity returns no value. Equal endpoints return zero.
std::optional<std::uint64_t> modulePathDelay(std::span<const std::uint64_t> values, Logic from,
                                             Logic to);
/// Independent reference of Table 28-9 (28.16): the delay of a gate's or a
/// net's declared delay (O13) for a transition of its value, from its one,
/// two or three values (rise, fall, turn-off). Invalid arity returns no
/// value. Equal endpoints (a change of strength alone) return zero.
std::optional<std::uint64_t> netDelay(std::span<const std::uint64_t> values, Logic from, Logic to);
}  // namespace kirimasim::valsem
