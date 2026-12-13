// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <gtest/gtest.h>

#include "../../src/introspect/builder.h"
#include "slang/ast/Compilation.h"
#include "slang/syntax/SyntaxTree.h"
#include "slang/util/Bag.h"

namespace {
namespace inspect = kirimasim::introspect;

void elaborate(const char* path, bool cache, inspect::Design& result) {
    auto tree = slang::syntax::SyntaxTree::fromFile(path);
    ASSERT_TRUE(tree);
    slang::ast::CompilationOptions options;
    if (!cache) options.flags |= slang::ast::CompilationFlags::DisableInstanceCaching;
    slang::ast::Compilation compilation{slang::Bag{options}};
    compilation.addSyntaxTree(*tree);
    for (const auto& diagnostic : compilation.getAllDiagnostics())
        ASSERT_FALSE(diagnostic.isError());
    result = inspect::build(compilation);
}

// INTROSPECTION_SPEC 1. Names and locations must outlive the compilation.
TEST(Introspection, OwnedInstancesAgreeWithAndWithoutCaching) {
    for (const auto* path : {"plan.sv", "inspection-fixture.sv", "escaped-paths.sv",
                             "parameter-values.sv", "bound-metadata.sv", "array.sv"}) {
        SCOPED_TRACE(path);
        inspect::Design cached, uncached;
        ASSERT_NO_FATAL_FAILURE(elaborate(path, true, cached));
        ASSERT_NO_FATAL_FAILURE(elaborate(path, false, uncached));
        ASSERT_FALSE(cached.instances.empty());
        for (const bool json : {false, true}) {
            std::string first, second;
            const inspect::Query all{.depth = UINT64_MAX};
            EXPECT_TRUE(inspect::render(cached, all, json, {}, first).empty());
            EXPECT_TRUE(inspect::render(uncached, all, json, {}, second).empty());
            EXPECT_EQ(first, second);
        }
    }
}
}  // namespace
