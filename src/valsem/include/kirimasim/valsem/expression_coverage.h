// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/valsem/logic.h"
#include <optional>
#include <span>
#include <vector>

namespace kirimasim::valsem {
enum class ExpressionOp : std::uint8_t { Term, Not, And, Or, Implies, Equivalent };
enum class ExpressionArm : std::uint8_t { True, False, TrueMasked, FalseMasked, Unknown, Skipped };

/// VALUE_SEMANTICS, "Expression coverage". The shape is a postfix tree.
/// Each term has a truth value, ignored if short-circuiting skips it.
/// A malformed tree or the wrong number of values gives no result.
std::optional<std::vector<ExpressionArm>> expressionCoverage(std::span<const ExpressionOp> shape,
                                                             std::span<const Logic> values);
}  // namespace kirimasim::valsem
