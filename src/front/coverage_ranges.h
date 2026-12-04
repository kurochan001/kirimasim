// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "slang/numeric/SVInt.h"

namespace slang::ast {
class Expression;
}

namespace kirimasim::front {
/// An inclusive range of known values, a wildcard pattern (19.5.4), or a
/// value with x or z bits that a sample matches by case equality.
struct CoverageRange {
    slang::SVInt low, high;
    bool wildcard = false;
    bool exact = false;
};

/// A value bin of a coverpoint and its `iff` guard, if it has one.
struct CoverageBin {
    std::vector<CoverageRange> ranges;
    const slang::ast::Expression* guard = nullptr;
};

/// Subtract excluded sets after bin partitioning (19.5.5, 19.5.6).
/// A wildcard value pattern denotes only its matching two-state values.
/// A value with x or z is removed only by the same value.
void excludeCoverageValues(std::vector<CoverageBin>& bins, std::span<const CoverageRange> excluded);
/// Merges overlapping and adjacent ranges of known values in increasing
/// order. Wildcard patterns and exact values follow, unchanged.
std::vector<CoverageRange> mergeCoverageRanges(std::span<const CoverageRange> ranges);

/// The known values of a type of 1 to 64 bits that none of the ranges takes,
/// in increasing order, or nothing if there are more than `limit` of them.
std::optional<std::vector<slang::SVInt>> coverageComplement(std::span<const CoverageRange> ranges,
                                                            std::uint32_t width, bool isSigned,
                                                            std::size_t limit);
}  // namespace kirimasim::front
