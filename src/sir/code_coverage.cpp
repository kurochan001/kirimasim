// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/code_coverage.h"

#include <set>
#include <string_view>

namespace kirimasim::sir {
CodeScopes selectCodeScopes(const Design& design, std::span<const std::string> paths) {
    CodeScopes result;
    std::set<std::string_view> pending(paths.begin(), paths.end());
    for (const auto& instance : design.instances) {
        const bool eligible =
            instance.kind == InstanceKind::Module || instance.kind == InstanceKind::Program;
        const bool inherited = instance.parent != kNone &&
                               instance.parent.index() < result.selected.size() &&
                               result.selected[instance.parent.index()];
        const bool requested =
            eligible && (paths.empty() || pending.erase(instance.scopeName) != 0);
        if (requested && !inherited) result.roots.push_back(instance.scopeName);
        result.selected.push_back(eligible && (inherited || requested));
    }
    if (!pending.empty())
        result.error = "unknown coverage instance '" + std::string(*pending.begin()) + "'";
    return result;
}
}  // namespace kirimasim::sir
