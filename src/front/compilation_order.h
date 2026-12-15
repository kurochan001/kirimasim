// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "query_checks.h"
#include "slang/text/SourceLocation.h"

namespace slang {
class SourceManager;
}

namespace slang::ast {
class Compilation;
}

namespace kirimasim::front {

/// The order of compilation (IEEE 1800-2023 3.12, 3.12.1): the files in the
/// order of the command line, then the places within each file. Included
/// text takes the place of its `include directive and macro text the place
/// where slang reports it (diagnosticPlace). A file of a library unit has no
/// place in the order.
class CompilationOrder {
public:
    explicit CompilationOrder(const slang::ast::Compilation& compilation);

    /// The place of `at` in the order, which compares as a sequence; empty
    /// when it has none.
    std::optional<std::vector<std::uint64_t>> key(slang::SourceLocation at) const;

    /// Whether `first` comes before `second`; empty when either has no place.
    std::optional<bool> before(slang::SourceLocation first, slang::SourceLocation second) const;

private:
    const slang::SourceManager& sourceManager_;
    /// The place of each file that a syntax tree, not a library unit, was
    /// made from: slang's sort key of its buffer.
    std::map<std::uint32_t, std::uint64_t> files_;
};

/// A package is compiled before the scopes that import it and the
/// references to its items (IEEE 1800-2023 26.3, 3.12): report each import,
/// export and `package::name` that comes before its package.
QueryCheckResult checkPackageReferences(const slang::ast::Compilation& compilation);

}  // namespace kirimasim::front
