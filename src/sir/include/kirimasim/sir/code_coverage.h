// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <span>
#include <string>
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
}  // namespace kirimasim::sir
