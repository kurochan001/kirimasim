// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "coverage_names.h"
#include "slang/numeric/SVInt.h"

namespace slang::ast {
class Expression;
class Symbol;
}  // namespace slang::ast

namespace kirimasim::front {
/// An inclusive range of known values, a wildcard pattern (19.5.4), or a
/// value with x or z bits that a sample matches by case equality.
struct CoverageRange {
    slang::SVInt low, high;
    bool wildcard = false;
    bool exact = false;
};

/// Whether two range lists spell the same values in the same way.
bool sameCoverageRanges(std::span<const CoverageRange> x, std::span<const CoverageRange> y);

/// A value bin of a coverpoint and its `iff` guard, if it has one.
struct CoverageBin {
    std::vector<CoverageRange> ranges;
    const slang::ast::Expression* guard = nullptr;
    /// The bins declaration, which binsof can name (19.6.1); none for
    /// automatic bins.
    const slang::ast::Symbol* symbol = nullptr;
    CoverageBinName name{};
};

/// Subtract excluded sets after bin partitioning (19.5.5, 19.5.6).
/// A wildcard value pattern denotes only its matching two-state values.
/// A value with x or z is removed only by the same value.
void excludeCoverageValues(std::vector<CoverageBin>& bins, std::span<const CoverageRange> excluded);
/// Merges overlapping and adjacent ranges of known values in increasing
/// order. Wildcard patterns and exact values follow, unchanged.
std::vector<CoverageRange> mergeCoverageRanges(std::span<const CoverageRange> ranges);

/// The lowest or highest value of an integral type of `width` bits, which a
/// `$` bound of a coverage range stands for (11.4.13, 19.5.1).
slang::SVInt coverageTypeLimit(std::uint32_t width, bool isSigned, bool highest);
/// The value a bins element b gives a point of `width` bits (19.5.7): b cast
/// to the point's type, or nothing when it takes no part, with a warning:
/// when b is negative and the point unsigned, when the cast changes b under
/// == (both signed compare as signed, otherwise both zero-extended), or when
/// b has x or z bits and the point is two-state. A value with x or z that the
/// cast keeps is matched by case equality (19.5.4; UNSPECIFIED_BEHAVIOR L12).
std::optional<slang::SVInt> resolveCoverageValue(const slang::SVInt& b, std::uint32_t width,
                                                 bool isSigned, bool fourState);
/// The part of the range [low, high], each bound read with its own type,
/// that the point's type holds (19.5.7): nothing when a bound has x or z or
/// no value of the range is held, and nothing for a range whose left bound
/// is the greater, which is empty (11.4.13). `narrowed` is set when values
/// of the range are left out.
std::optional<CoverageRange> resolveCoverageRange(const slang::SVInt& low, const slang::SVInt& high,
                                                  std::uint32_t width, bool isSigned,
                                                  bool& narrowed);

/// Whether some value lies in both lists of ranges of one type: a known value
/// in a range or a wildcard pattern of each, or a value with x or z that both
/// hold as an exact value (19.5.4).
bool coverageRangesIntersect(std::span<const CoverageRange> x, std::span<const CoverageRange> y);
/// The distinct values of the ranges of a type of 1 to 64 bits, known values
/// in increasing order and then the exact values with x or z, or nothing if
/// there are more than `limit` of them.
std::optional<std::vector<slang::SVInt>> coverageMembers(std::span<const CoverageRange> ranges,
                                                         std::size_t limit);

/// One item of a transition (19.5.2): the values it takes, and its
/// repetition: kind 0 consecutive (`[*min:max]`), 1 goto (`[->min:max]`),
/// 2 nonconsecutive (`[=min:max]`).
struct CoverageTransitionItem {
    std::span<const CoverageRange> values;
    std::uint32_t kind = 0, min = 1, max = 1;
};
/// Whether every sequence of samples of a point of 1 to 64 bits that the
/// items of `alternative` match holds, as consecutive samples, a match of
/// one of `excluded`, whose items are consecutive (19.5.5, 19.5.6): such an
/// alternative cannot be matched without matching an excluded transition.
/// Nothing when the check would visit more than `limit` states, or when a
/// wildcard value takes part on a point of more than 16 bits.
std::optional<bool>
coverageTransitionExcluded(std::span<const CoverageTransitionItem> alternative,
                           std::span<const std::vector<CoverageTransitionItem>> excluded,
                           std::uint32_t width, bool isSigned, bool fourState, std::size_t limit);

/// The known values of a type of 1 to 64 bits that none of the ranges takes,
/// in increasing order, or nothing if there are more than `limit` of them.
std::optional<std::vector<slang::SVInt>> coverageComplement(std::span<const CoverageRange> ranges,
                                                            std::uint32_t width, bool isSigned,
                                                            std::size_t limit);
}  // namespace kirimasim::front
