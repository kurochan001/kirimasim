// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Read the postfix trees, term values and expected classifications from
// tools/gen_expression_coverage_matrix.py. Compare every arm directly.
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
        ++count;
    }
    std::cout << count << "\n";
    return std::cin.eof() && count != 0 ? 0 : 1;
} catch (...) {
    return 1;
}
