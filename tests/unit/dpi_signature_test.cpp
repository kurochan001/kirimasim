// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// The text of a DPI-C signature (SIR_SPEC.md, "DPI-C scalar function calls"):
// which texts are signatures, and the operands that each formal has.

#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/sir/dpi.h"

namespace kirimasim::sir {
namespace {

TEST(DpiSignatureText, FormalsAndTheirOperands) {
    const auto parsed = dpiFormals("viiOPm([(ic)[[L)rs");
    ASSERT_TRUE(parsed);
    const auto formals = parsed.value_or(std::vector<DpiFormal>{});
    ASSERT_EQ(formals.size(), 4u);
    const std::vector<std::string> types{"i", "P", "([(ic)[[L)", "s"};
    const std::vector<std::size_t> operands{1, 1, 3, 1};
    for (std::size_t i = 0; i < types.size(); ++i) {
        EXPECT_EQ(formals[i].direction, "iOmr"[i]);
        EXPECT_EQ(formals[i].type, types[i]);
        EXPECT_EQ(formals[i].operands(), operands[i]);
        EXPECT_EQ(formals[i].structure(), i == 2);
    }
    EXPECT_EQ(dpiOperandCount(formals), 6u);
    const auto none = dpiFormals("v");
    ASSERT_TRUE(none);
    EXPECT_TRUE(none.value_or(std::vector<DpiFormal>(1)).empty());
}

TEST(DpiSignatureText, TextsOfAnotherForm) {
    // No result, a formal without a type, a structure that has no end, no
    // member or no beginning, dimensions without a member or outside a
    // structure, and vectors of any width inside one.
    for (const std::string_view text :
         {"", "vi", "vx?", "vi(", "vi(i", "vi()", "vi)", "vi(i))", "vi([)", "vi(i[)", "vi[i",
          "vi([i", "vi(P)", "vi(i(Q))", "vi(iv)"})
        EXPECT_FALSE(dpiFormals(text)) << text;
}

TEST(DpiSignatureText, DimensionsAroundEachValue) {
    const auto leaves = dpiLeaves("(i[(c[[h([L)j)d[(s)[p)");
    const std::vector<DpiLeaf> want{{'i', 0, 0}, {'c', 1, 0}, {'h', 3, 1}, {'L', 2, 1},
                                    {'j', 1, 1}, {'d', 0, 0}, {'s', 1, 0}, {'p', 1, 0}};
    ASSERT_EQ(leaves.size(), want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
        EXPECT_EQ(leaves[i].code, want[i].code) << i;
        EXPECT_EQ(leaves[i].members, want[i].members) << want[i].code;
        EXPECT_EQ(leaves[i].shared, want[i].shared) << want[i].code;
    }
    ASSERT_EQ(dpiLeaves("Q").size(), 1u);
    EXPECT_EQ(dpiLeaves("Q").front().members, 0u);
}

}  // namespace
}  // namespace kirimasim::sir
