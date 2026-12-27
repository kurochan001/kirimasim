// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/dpi.h"

namespace kirimasim::sir {
namespace {
constexpr std::string_view kValueCodes = "blcChHiIjJfdspBL";

/// The type at the start of the text, or empty text if there is none. A
/// structure has at least one member, and only members have dimensions.
std::string_view firstType(std::string_view text) {
    std::size_t depth = 0;
    bool member = false;  // Whether a member can end here: after a type.
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '(') {
            ++depth;
            member = false;
            continue;
        }
        if (c == '[') {
            // Of the member that follows.
            if (depth == 0) return {};
            member = false;
            continue;
        }
        if (c == ')') {
            if (depth == 0 || !member) return {};
            --depth;
        } else if (!kValueCodes.contains(c) && (depth != 0 || !isUnsizedPacked(c))) {
            return {};
        }
        member = true;
        if (depth == 0) return text.substr(0, i + 1);
    }
    return {};
}
}  // namespace

std::optional<std::vector<DpiFormal>> dpiFormals(std::string_view signature) {
    if (signature.empty()) return std::nullopt;
    std::vector<DpiFormal> formals;
    for (auto rest = signature.substr(1); !rest.empty();) {
        const DpiFormal formal{rest.front(), firstType(rest.substr(1))};
        if (formal.type.empty()) return std::nullopt;
        formals.push_back(formal);
        rest.remove_prefix(1 + formal.type.size());
    }
    return formals;
}

std::size_t dpiOperandCount(const std::vector<DpiFormal>& formals) {
    std::size_t count = 0;
    for (const auto& formal : formals)
        count += formal.operands();
    return count;
}

std::vector<DpiLeaf> dpiLeaves(std::string_view type) {
    std::vector<DpiLeaf> leaves;
    // The dimensions around the members of each open structure, those of the
    // next member, and those that the value before is still inside.
    std::vector<std::uint32_t> around{0};
    std::uint32_t own = 0, shared = 0;
    for (const char c : type) {
        if (c == '[') {
            ++own;
        } else if (c == '(') {
            around.push_back(around.back() + own);
            own = 0;
        } else if (c == ')') {
            around.pop_back();
            shared = std::min(shared, around.back());
        } else {
            leaves.push_back({c, around.back() + own, shared});
            shared = around.back();
            own = 0;
        }
    }
    return leaves;
}
}  // namespace kirimasim::sir
