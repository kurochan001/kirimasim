// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The rows of constraint expressions (SIR_SPEC.md 5.11), for the files that
// lower constraints.

#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "constraint_words.h"
#include "kirimasim/sir/design.h"
#include "lower_expr_helpers.h"
#include "slang/ast/expressions/ConversionExpression.h"

namespace kirimasim::front {

inline Row addRow(ConstraintRows& d, sir::ConstraintExpr row) { return d.add(std::move(row)); }

inline sir::Type rowType(const ConstraintRows& d, Row r) { return d.type(r); }

inline Row operation(ConstraintRows& d, CO op, sir::Type type, std::vector<Row> operands,
                     std::uint32_t index = 0) {
    return d.operation(op, type, std::move(operands), index);
}

inline Row underGuards(ConstraintRows& d, Row predicate, std::span<const Row> guards) {
    for (auto it = guards.rbegin(); it != guards.rend(); ++it)
        predicate = operation(d, CO::Implies, sir::u2(1), {*it, predicate});
    return predicate;
}

/// A row of another integral type: SystemVerilog's extension by the
/// operand's own signedness, or truncation (11.6, 11.8). Rows never convert
/// implicitly, so every change of width or type is a row of its own.
inline Row convertRow(ConstraintRows& d, Row r, sir::Type to) {
    const auto from = rowType(d, r);
    // Rows hold two-state values (18.3), so four-state types are kept only
    // to match the fields they name: a change of that alone is no row.
    if (from.width == to.width && sir::isSigned(from) == sir::isSigned(to)) return r;
    if (from.width < to.width)
        return operation(d, sir::isSigned(from) ? CO::SignExtend : CO::ZeroExtend, to, {r});
    return operation(d, CO::Extract, to, {r}, 0);  // The low bits: truncation or a new type.
}

/// A row that takes the type of the expression around it, as propagate does
/// outside constraints: it takes the sign of that type before it is extended,
/// so that it is sign-extended only when that type is signed (11.8.2).
inline Row propagateRow(ConstraintRows& d, Row r, sir::Type to) {
    const auto from = rowType(d, r);
    return convertRow(
        d, convertRow(d, r, integral(sir::isFourState(from), sir::isSigned(to), from.width)), to);
}

/// The row of a conversion that slang has put around an operand or that the
/// source writes.
inline Row conversionRow(ConstraintRows& d, Row r, const ast::Expression& e, sir::Type to) {
    return e.as<ast::ConversionExpression>().conversionKind == ast::ConversionKind::Propagated
               ? propagateRow(d, r, to)
               : convertRow(d, r, to);
}

}  // namespace kirimasim::front
