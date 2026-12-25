// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {
/// Normalize an optional list of exact paths by walking the instance table.
/// A package or compilation unit is never a selectable instance.
struct CodeScopes {
    std::vector<std::string> roots;
    std::vector<bool> selected;
    std::string error;
};
CodeScopes selectCodeScopes(const Design& design, std::span<const std::string> paths);

/// For a well-formed postfix expression, which terms occur on the
/// right of a short-circuit operator? The order is that of the terms.
std::optional<std::vector<bool>> expressionSkips(std::string_view shape);

struct ExpressionRow {
    std::string arm;
    std::string reason;
};
/// The row order of ASSERTION_COVERAGE_SPEC, "Expression points".
std::vector<ExpressionRow> expressionRows(std::span<const CodeTerm> terms);
/// The bits that hold the state, the most significant first.
std::vector<CodeFsmPart> fsmParts(const Design& design, const CodeFsm& binding);
/// Arm texts in file order for a binding with checked state and arc indices.
std::vector<std::string> fsmRows(const Design& design, const CodeFsm& binding);
/// The arms of an assertion's points, in their order.
inline constexpr std::array<std::string_view, 6> kAssertionArms{"attempt", "success",  "vacuous",
                                                                "failure", "disabled", "killed"};
}  // namespace kirimasim::sir
