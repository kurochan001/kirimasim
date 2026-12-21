// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/sir/verified.h"
#include <filesystem>
#include <span>
#include <string>

namespace kirimasim::driver {
struct RunResult;
struct CoveragePaths {
    std::filesystem::path workingDirectory;
    std::filesystem::path root;
};

/// The coverage file (ASSERTION_COVERAGE_SPEC, "Functional file layout and
/// instance identity"): the covergroup instances and the cover statements,
/// ordered by name, then source. On success record the file in the run
/// result if requested. Return an error message or an empty string.
std::string writeCoverage(const std::string& path, const CoveragePaths& paths,
                          const sir::VerifiedDesign& design, const kernel::Coverage& coverage,
                          std::span<const kernel::CoverResult> covers, RunResult& report);
}  // namespace kirimasim::driver
