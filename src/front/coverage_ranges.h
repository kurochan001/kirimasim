// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <span>
#include <vector>

#include "slang/numeric/SVInt.h"

namespace kirimasim::front {
struct CoverageRange {
    slang::SVInt low, high;
    bool wildcard = false;
};

/// Subtract excluded sets after bin partitioning (19.5.5, 19.5.6).
/// A wildcard value pattern denotes only its matching two-state values.
void excludeCoverageValues(std::vector<std::vector<CoverageRange>>& bins,
                           std::span<const CoverageRange> excluded);
}  // namespace kirimasim::front
