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
        // Code of checkers is not covered (ASSERTION_COVERAGE_SPEC, "Checkers").
        const bool eligible = inHierarchy(instance.kind) && instance.kind != InstanceKind::Checker;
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
namespace {
// Build base-10^9 limbs, taking 32 bits at a time so that the product
// and carry fit in uint64_t even when the register has hundreds of bits.
std::string decimalState(const std::vector<std::uint64_t>& words) {
    constexpr auto base = UINT64_C(1000000000);
    std::vector<std::uint32_t> digits{0};
    for (auto word = words.rbegin(); word != words.rend(); ++word) {
        for (const auto shift : {32, 0}) {
            auto carry = (*word >> shift) & UINT32_MAX;
            for (auto& digit : digits) {
                const auto v = (std::uint64_t{digit} << 32) + carry;
                digit = static_cast<std::uint32_t>(v % base);
                carry = v / base;
            }
            while (carry) {
                digits.push_back(static_cast<std::uint32_t>(carry % base));
                carry /= base;
            }
        }
    }
    auto text = std::to_string(digits.back());
    for (auto i = digits.size() - 1; i; --i) {
        const auto part = std::to_string(digits[i - 1]);
        text.append(9 - part.size(), '0');
        text += part;
    }
    return text;
}
}  // namespace

std::vector<CodeFsmPart> fsmParts(const Design& design, const CodeFsm& binding) {
    if (!binding.parts.empty()) return binding.parts;
    return {{binding.slot, 0, design.slot(binding.slot).type.width}};
}

std::vector<std::string> fsmRows(const Design& design, const CodeFsm& binding) {
    std::vector<std::string> rows, names;
    for (const auto id : binding.states) {
        names.push_back(decimalState(design.constant(id).aWords));
        rows.push_back("state@" + names.back());
    }
    if (binding.other) rows.emplace_back("state@other");
    if (binding.unknown) rows.emplace_back("state@unknown");
    for (const auto& arc : binding.arcs)
        rows.push_back("arc@" + names[arc.from] + "-" + names[arc.to]);
    rows.emplace_back("arc@other");
    return rows;
}
}  // namespace kirimasim::sir
