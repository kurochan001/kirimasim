// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Read the postfix trees, term values and expected classifications from
// tools/gen_expression_coverage_matrix.py. Compare every arm directly.
#include "kirimasim/kernel/coverage.h"
#include "kirimasim/valsem/expression_coverage.h"
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace v = kirimasim::valsem;
template <typename T> std::vector<T> decode(std::string_view text, std::string_view alphabet) {
    std::vector<T> result;
    for (const char c : text) {
        const auto index = alphabet.find(c);
        if (index == std::string_view::npos) return {};
        result.push_back(static_cast<T>(index));
    }
    return result;
}

// Give every term all six counters here. The service tests also
// exercise compact tables for constants and two-state operands.
bool checkCounters(std::string_view shape, std::span<const v::Logic> terms,
                   const std::optional<std::vector<v::ExpressionArm>>& reference) {
    using kirimasim::kernel::Coverage;
    Coverage coverage;
    coverage.resetCode(6 * terms.size());
    const std::vector<Coverage::ExpressionTerm> flags(terms.size(), {false, true, true});
    if (!coverage.bindExpression(shape, flags, 0)) return !reference;
    if (!reference) return false;
    std::vector<std::uint64_t> words((terms.size() + 31) / 32);
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const std::uint64_t state = (*reference)[i] == v::ExpressionArm::Skipped ? 3
                                    : !v::isKnown(terms[i]) ? 2
                                                            : terms[i] == v::Logic::One;
        words[i / 32] |= state << (2 * (i % 32));
    }
    if (!coverage.hitExpression(0, words)) return false;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        for (std::size_t arm = 0; arm < 6; ++arm) {
            const bool selected = static_cast<v::ExpressionArm>(arm) == (*reference)[i];
            if (coverage.codeCounts()[6 * i + arm] != static_cast<unsigned>(selected)) return false;
        }
    }
    return true;
}
}  // namespace

int main() try {
    std::size_t count = 0;
    std::string shape, values, expected;
    while (std::cin >> shape >> values >> expected) {
        const auto tree = decode<v::ExpressionOp>(shape, "t!&|>=");
        const auto terms = decode<v::Logic>(values, "01zx");
        const auto arms = decode<v::ExpressionArm>(expected, "TFtfxs");
        const auto result = v::expressionCoverage(tree, terms);
        if (expected == "-" ? result.has_value() : !result || *result != arms) {
            std::cerr << "expression coverage mismatch: " << shape << " " << values << " expected "
                      << expected << "\n";
            return 1;
        }
        if (!checkCounters(shape, terms, result)) {
            std::cerr << "kernel counters differ for " << shape << " " << values << "\n";
            return 1;
        }
        ++count;
    }
    std::cout << count << "\n";
    return std::cin.eof() && count != 0 ? 0 : 1;
} catch (...) {
    return 1;
}
