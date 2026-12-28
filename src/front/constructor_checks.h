// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "query_checks.h"

namespace slang::ast {
class Compilation;
}

namespace kirimasim::front {

/// Check the place in a class constructor of the instance constants (8.19)
/// that the bins of an embedded covergroup read: before the covergroup is
/// constructed, and not in the body of a loop or a fork-join_none that
/// constructs it too (1800-2023 19.5).
QueryCheckResult checkCovergroupConstants(slang::ast::Compilation& compilation);

}  // namespace kirimasim::front
