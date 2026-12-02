// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The tables of constrained randomization (SIR_SPEC.md 5.11).
#pragma once

#include <cstddef>
#include <vector>

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"

namespace kirimasim::sir {
/// Whether a type may be a random variable of the first slice.
bool randomFieldType(Type t);
/// An element type of a random array: integral of at most 64 bits, or a class handle.
bool randomArrayElement(Type t);
/// The errors of the expression table, the sets and the rand flags.
std::vector<VerifyError> verifyConstraints(const Design& design);
/// The types the extra operands of an instruction naming `set` must have,
/// as its Argument rows use them (void where none does); ok is false when
/// rows disagree or name an operand past `count`.
std::vector<Type> randomizeArguments(const Design& design, ConstraintSetId set, std::size_t count,
                                     bool& ok);
}  // namespace kirimasim::sir
