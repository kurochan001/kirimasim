// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <string>

#include "kirimasim/front/front.h"

namespace slang::ast {
class Compilation;
}

namespace kirimasim::front {

struct QueryCheckResult {
    std::size_t numErrors = 0;
    std::optional<InputError> firstError;
    std::string diagnostics;
};

/// Check the order of package references (checkPackageReferences), bound query
/// expressions, foreign linkage, the imports of modports and the constructors
/// of classes with covergroups before accepting the design.
QueryCheckResult checkElaboratedDeclarations(slang::ast::Compilation& compilation);

}  // namespace kirimasim::front
