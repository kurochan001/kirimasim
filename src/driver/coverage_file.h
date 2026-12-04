// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/sir/verified.h"
#include <span>
#include <string>

namespace kirimasim::driver {
/// The coverage file (ASSERTION_COVERAGE_SPEC, "Functional file layout and
/// instance identity"): the covergroup instances and the cover statements,
/// ordered by name, then source; an error message, or empty.
std::string writeCoverage(const std::string& path, const sir::VerifiedDesign& design,
                          const kernel::Coverage& coverage,
                          std::span<const kernel::CoverResult> covers);
}  // namespace kirimasim::driver
