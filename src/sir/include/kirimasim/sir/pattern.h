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
/// The tag of a tagged union of these members: its bits in a packed one, and
/// the operand in front of an unpacked one's members, which has at least one.
std::uint32_t patternTagWidth(const PatternLayout& layout);
Type patternTagType(const PatternLayout& layout);
/// Whether a container of such elements, records or containers of them, has
/// one column for each leaf of the record (4.2), and how many it has.
bool patternOfColumns(const Design& design, PatternId element);
std::size_t patternColumns(const Design& design, PatternId element);
/// Type of one value or the integral cell of a fixed array member (5.9).
Type patternCellType(const Design& design, PatternId layout);
/// The parts of a key with this layout (SIR_SPEC.md 5.8): its single values,
/// those of a structure's members and of an array's elements in their order.
/// Empty for a layout that no key has.
std::vector<Type> patternKeyParts(const Design& design, PatternId layout);
/// The single values of the member that an overlay shows, in their order from
/// its bit 0, and how many bits each takes (4.5).
std::vector<Type> patternOverlaidParts(const Design& design, const PatternLayout& overlay);
std::uint32_t overlaidWidth(Type part);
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
