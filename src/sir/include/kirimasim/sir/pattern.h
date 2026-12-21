// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"
#include <cstdint>
#include <string>
#include <vector>

namespace kirimasim::sir {
struct PatternShape {
    std::uint64_t leaves = 0;
    std::uint64_t nodes = 0;
    bool heap = false;
};
/// Presentation of one verified layout, independent of where its values live.
/// A union exposes its first member. Container length is read at execution.
struct PatternProjection {
    bool operand, packed, members;
    std::uint64_t fixedChildren;
};
PatternProjection projectPattern(const PatternLayout&);
/// Type of one value or the integral cell of a fixed array member (5.9).
Type patternCellType(const Design& design, PatternId layout);
struct PatternValidation {
    std::vector<PatternShape> shapes;
    std::vector<VerifyError> errors;
};
/// Checks all metadata iteratively, including cycles and size arithmetic.
PatternValidation validatePatterns(const Design& design);
/// Requires validated metadata. Expands only as far as the supplied operand
/// count, including zero-leaf repeated shapes without an enormous loop.
bool patternArguments(const Design& design, PatternId layout,
                      const std::vector<PatternShape>& shapes, const std::vector<Type>& actual);
std::string patternLayoutText(const Design& design, const PatternLayout& layout);
}  // namespace kirimasim::sir
