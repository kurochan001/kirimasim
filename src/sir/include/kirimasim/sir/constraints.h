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
/// An element type of a random array: integral, or a class handle.
bool randomArrayElement(Type t);
/// The type of a word of an integral value, as a row of a constraint gives it:
/// 64 bits, or the bits that are left for the last one, which alone has the
/// sign. A value of at most 64 bits is its word 0. Void if there is no such word.
Type wordType(Type value, std::uint32_t word);
/// Whether a constraint can name the elements of an associative array of this
/// row: by one index, a string or an integral value of at most 64 bits.
bool constraintKey(const TypeEntry& row);

/// Whether a row lists the elements of an array: a reduction by Concat, which
/// is an item of an Inside or of another list and no value.
inline bool isElementList(const ConstraintExpr& row) {
    return row.kind == ConstraintExpr::Kind::Reduce && row.op == ConstraintOp::Concat;
}
/// How many operands of a reduction are read for each element, with its loop
/// variable: its value, and by Select its key.
inline std::size_t readForEach(const ConstraintExpr& row) {
    return row.op == ConstraintOp::Select ? 2 : 1;
}
/// Whether a reduction has a count, its last operand, instead of a path.
inline bool hasCount(const ConstraintExpr& row) {
    return row.operands.size() == (row.op == ConstraintOp::Select ? 4 : 2);
}
/// The two sets of values of a randc variable (18.4.2): those that its
/// permutation has given, and those that its domain had.
inline Type cycleSets(Type value) { return u2(value.width <= 8 ? 512 : 2U << value.width); }
/// The endpoints are numbered variable identities. Every active ordering must be acyclic (18.5.9).
bool validConstraintOrdering(std::size_t variables,
                             std::span<const std::pair<std::uint32_t, std::uint32_t>> edges);
/// Check a declaration by variable path or reference index, independent of expression-row IDs.
std::string_view constraintOrderError(const Design&, std::span<const ConstraintOrder>);
/// The errors of the expression table, the sets and the rand flags.
std::vector<VerifyError> verifyConstraints(const Design& design);
/// What is wrong with the types of the extra operands of an instruction that
/// names `set`, as the set's Argument rows use them; empty if nothing is.
std::string_view randomizeArgumentError(const Design& design, ConstraintSetId set,
                                        std::span<const Type> operands);
}  // namespace kirimasim::sir
