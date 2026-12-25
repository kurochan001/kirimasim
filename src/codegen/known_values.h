// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"
#include <map>
#include <optional>

namespace kirimasim::codegen {
/// A value that is known when code is generated: an integer of at most 64 bits
/// without unknown bits, or a part of a wider constant.
struct KnownValue {
    std::uint64_t bits = 0;
    const sir::Constant* words = nullptr;  ///< The wider constant, or nothing.
    std::uint64_t lsb = 0;                 ///< The place of the part in it.
    sir::Type type;
};
/// The known temporaries of a body, by number.
using KnownValues = std::map<std::uint32_t, KnownValue>;

std::optional<KnownValue> knownOperand(const sir::Design&, const sir::Operand&, const KnownValues&);
/// The result of an instruction over known operands. Loop bounds are such
/// expressions: a parameter, a member of one, or arithmetic over both. An
/// operation that this does not follow has no known result.
std::optional<KnownValue> knownResult(const sir::Design&, const sir::Instr&, const KnownValues&);
}  // namespace kirimasim::codegen
