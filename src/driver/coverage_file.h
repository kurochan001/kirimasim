// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/sir/verified.h"
#include <string>

namespace kirimasim::driver {
std::string writeCoverage(const std::string& path, const sir::VerifiedDesign& design,
                          const kernel::Coverage& coverage);
}  // namespace kirimasim::driver
