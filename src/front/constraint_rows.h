// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The rows of constraint expressions (SIR_SPEC.md 5.11), for the files that
// lower constraints.

#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "kirimasim/sir/design.h"
#include "lower_expr_helpers.h"
#include "slang/ast/expressions/ConversionExpression.h"

namespace kirimasim::front {

using CO = sir::ConstraintOp;
using Row = sir::ConstraintExprId;
using RowKind = sir::ConstraintExpr::Kind;

inline Row addRow(sir::Design& d, sir::ConstraintExpr row) {
    const Row id{static_cast<std::uint32_t>(d.constraintExprs.size())};
    d.constraintExprs.push_back(std::move(row));
    return id;
}

inline sir::Type rowType(const sir::Design& d, Row r) { return d.constraintExprs[r.index()].type; }

inline Row operation(sir::Design& d, CO op, sir::Type type, std::vector<Row> operands,
                     std::uint32_t index = 0) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Operation;
    row.type = type;
    row.op = op;
    row.operands = std::move(operands);
    row.index = index;
    return addRow(d, std::move(row));
}

inline Row underGuards(sir::Design& d, Row predicate, std::span<const Row> guards) {
    for (auto it = guards.rbegin(); it != guards.rend(); ++it)
        predicate = operation(d, CO::Implies, sir::u2(1), {*it, predicate});
    return predicate;
}

/// A row of another integral type: SystemVerilog's extension by the
/// operand's own signedness, or truncation (11.6, 11.8). Rows never convert
/// implicitly, so every change of width or type is a row of its own.
inline Row convertRow(sir::Design& d, Row r, sir::Type to) {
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
inline Row propagateRow(sir::Design& d, Row r, sir::Type to) {
    const auto from = rowType(d, r);
    return convertRow(
        d, convertRow(d, r, integral(sir::isFourState(from), sir::isSigned(to), from.width)), to);
}

/// The row of a conversion that slang has put around an operand or that the
/// source writes.
inline Row conversionRow(sir::Design& d, Row r, const ast::Expression& e, sir::Type to) {
    return e.as<ast::ConversionExpression>().conversionKind == ast::ConversionKind::Propagated
               ? propagateRow(d, r, to)
               : convertRow(d, r, to);
}

}  // namespace kirimasim::front
