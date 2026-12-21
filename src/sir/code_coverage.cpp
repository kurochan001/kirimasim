// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/code_coverage.h"

#include <algorithm>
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

std::optional<std::vector<bool>> expressionSkips(std::string_view shape) {
    // Read postfix backwards. The right subtree is consumed first,
    // inheriting both any enclosing skip and this operator's own rule.
    std::vector<bool> pending{false}, terms;
    for (auto it = shape.rbegin(); it != shape.rend(); ++it) {
        if (pending.empty()) return std::nullopt;
        const bool skip = pending.back();
        switch (*it) {
            case 't':
                terms.push_back(skip);
                pending.pop_back();
                break;
            case '!': break;
            case '=': pending.push_back(skip); break;
            case '&':
            case '|':
            case '>': pending.push_back(true); break;
            default: return std::nullopt;
        }
    }
    if (!pending.empty() || terms.size() < 2) return std::nullopt;
    std::reverse(terms.begin(), terms.end());
    return terms;
}

std::vector<ExpressionRow> expressionRows(std::span<const CodeTerm> terms) {
    std::vector<ExpressionRow> rows;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const auto number = std::to_string(i);
        if (terms[i].constant) {
            rows.push_back({number, "constant"});
            continue;
        }
        for (const auto* arm : {"true@", "false@", "true-masked@", "false-masked@"})
            rows.push_back({arm + number, {}});
        if (terms[i].fourState) rows.push_back({"unknown@" + number, {}});
        if (terms[i].maySkip) rows.push_back({"skipped@" + number, {}});
    }
    return rows;
}
}  // namespace kirimasim::sir
