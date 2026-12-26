// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"

#include <vector>

namespace kirimasim::sir {
/// The report.defer instructions of a design: those of the processes, then
/// those of the subroutines, each in its order in the design. Generated code
/// names a violation by its place here (RUNTIME_ABI, service 25).
std::vector<const Instr*> violationSites(const Design& d);
}  // namespace kirimasim::sir
