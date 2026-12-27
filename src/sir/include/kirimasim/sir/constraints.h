// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The tables of constrained randomization (SIR_SPEC.md 5.11).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"

namespace kirimasim::sir {
/// Whether a type may be a random variable of the first slice.
bool randomFieldType(Type t);
/// An element type of a random array: integral of at most 64 bits, or a class handle.
bool randomArrayElement(Type t);
/// Whether a constraint can name the elements of an associative array of this
/// row: by one index, a string or an integral value of at most 64 bits.
bool constraintKey(const TypeEntry& row);

/// Whether a row lists the elements of an array: a reduction by Concat, which
/// is an item of an Inside or of another list and no value.
inline bool isElementList(const ConstraintExpr& row) {
    return row.kind == ConstraintExpr::Kind::Reduce && row.op == ConstraintOp::Concat;
}
/// The endpoints are numbered variable identities. Every active ordering must be acyclic (18.5.9).
bool validConstraintOrdering(std::size_t variables,
                             std::span<const std::pair<std::uint32_t, std::uint32_t>> edges);
/// Check a declaration by variable path or reference index, independent of expression-row IDs.
std::string_view constraintOrderError(const Design&, std::span<const ConstraintOrder>);
/// The errors of the expression table, the sets and the rand flags.
std::vector<VerifyError> verifyConstraints(const Design& design);
/// The types the extra operands of an instruction naming `set` must have,
/// as its Argument rows use them (void where none does); ok is false when
/// rows disagree or name an operand past `count`.
std::vector<Type> randomizeArguments(const Design& design, ConstraintSetId set, std::size_t count,
                                     bool& ok);
}  // namespace kirimasim::sir
