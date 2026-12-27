// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The table of the rows of constraint expressions, and values of more than 64
// bits in them (SIR_SPEC.md 5.11).

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "kirimasim/sir/design.h"

namespace kirimasim::front {

using CO = sir::ConstraintOp;
using Row = sir::ConstraintExprId;
using RowKind = sir::ConstraintExpr::Kind;

/// Makes the rows of the design's table. A row has 64 bits at most. A value of
/// more is its words, a row for each (RANDOMIZE_SPEC.md, "Random values of more
/// than 64 bits"): the Row of such a value names the list of them, which stays
/// here, and an operation on it becomes operations on the words. Rows of the
/// table never name a list.
class ConstraintRows {
public:
    explicit ConstraintRows(sir::Design& design) : design_(design) {}

    sir::Type type(Row r) const;
    /// The rows of the table that a value is, the lowest word first.
    std::vector<Row> words(Row r) const;
    /// Adds the row of a value, or one for each of its words. One of more than
    /// 64 bits is a leaf, or a reduction by a bitwise operator.
    Row add(sir::ConstraintExpr row);
    /// Adds the row as it is, for an input of a function, of any type.
    Row addWhole(sir::ConstraintExpr row);
    /// Values of more than 64 bits have every operation but Mul, Div, Mod and Dist.
    Row operation(CO op, sir::Type type, std::vector<Row> operands, std::uint32_t index = 0);

private:
    struct Words {
        sir::Type type;
        std::vector<Row> rows;
    };
    static constexpr std::uint32_t kWide = std::uint32_t{1} << 31;

    const Words* wide(Row r) const;
    Row simple(CO op, sir::Type type, std::vector<Row> operands, std::uint32_t index = 0);
    Row constant(std::uint32_t width, std::uint64_t value);
    std::optional<std::uint64_t> known(Row r) const;
    Row retyped(Row r, sir::Type type);
    Row joined(sir::Type type, std::vector<Row> rows);
    Row bits(std::span<const Row> parts, std::uint64_t lsb, std::uint32_t width);
    Row valueOf(sir::Type type, std::span<const Row> parts, std::uint64_t lsb = 0);
    void fill(std::vector<Row>& parts, std::uint64_t width, std::optional<Row> sign);
    Row sum(sir::Type type, Row left, Row right, bool subtract);
    Row compared(CO op, Row left, Row right);
    Row shiftedBy(CO op, sir::Type type, Row value, std::uint64_t amount);
    Row shifted(CO op, sir::Type type, Row value, Row amount);

    sir::Design& design_;
    std::vector<Words> wide_;
};

}  // namespace kirimasim::front
