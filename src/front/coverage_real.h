// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "coverage_ranges.h"
#include "slang/numeric/ConstantValue.h"

namespace kirimasim::front {
/// The bins of a coverpoint of a real expression (19.5.1). A sample of one is
/// its place in the order of the real numbers: a signed 64-bit integer that
/// grows with the number, 0 for both zeros, with no number between two
/// neighbours. An interval that leaves out its high end is then the range up
/// to the place before, and a real point has the bins of an integral one.
/// The front computes the place of a sample (Lowerer::coverageValue) and of
/// a bound (realPlace) alike. A NaN is outside [$:$].
slang::SVInt realPlace(double value);
/// The number at a place.
double realAt(const slang::SVInt& place);

/// A value or an interval that goes into a bin.
struct RealCoverageMember {
    CoverageRange range;
    /// As the name of a bin of an open array writes it: `2.5`, `1.0:2.0` or,
    /// without the high end, `1.0:2.0)`.
    std::string text;
};
/// A bound of a range; nothing stands for `$`.
using RealBound = std::optional<double>;

RealCoverageMember realValueMember(double value);
/// The intervals of `width` that the range [low:high] is divided into, each
/// without its high end but the last (19.5.1): one for a range no wider than
/// `width` or with a `$`, none for an empty range. Nothing for more than
/// `limit` of them.
std::optional<std::vector<RealCoverageMember>> realIntervals(RealBound low, RealBound high,
                                                             double width, std::size_t limit);

/// The bounds of [a +/- b] and [a +%- b] (11.4.13; VALUE_SEMANTICS.md 3.10),
/// in the type of a and in ascending order, or nothing if a or b has x or z
/// bits.
std::optional<std::pair<slang::ConstantValue, slang::ConstantValue>>
toleranceBounds(const slang::ConstantValue& a, const slang::ConstantValue& b, bool relative);
}  // namespace kirimasim::front
