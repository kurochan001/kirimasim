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
    for (const auto* path :
         {"plan.sv", "inspection-fixture.sv", "escaped-paths.sv", "parameter-values.sv",
          "bound-metadata.sv", "array.sv", "positions.sv"}) {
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

            // Stream the same owned data after the compiler is gone. Check
            // both a late sink failure and a bad selection before any write.
            std::string streamed;
            std::size_t writes = 0;
            const auto collect = [&](std::string_view chunk) {
                ++writes;
                streamed += chunk;
                return true;
            };
            EXPECT_TRUE(inspect::renderTo(cached, all, json, {}, collect).empty());
            EXPECT_EQ(streamed, first);
            EXPECT_GE(writes, cached.instances.size());

            const auto failAt = writes;
            writes = 0;
            const auto refuse = [&](std::string_view) { return ++writes < failAt; };
            EXPECT_EQ(inspect::renderTo(cached, all, json, {}, refuse),
                      "cannot write inspection output");
            EXPECT_EQ(writes, failAt);

            writes = 0;
            const inspect::Query invalid{.paths = {cached.instances.front().path, "missing"}};
            EXPECT_EQ(inspect::renderTo(cached, invalid, json, {}, collect),
                      "unknown instance missing");
            EXPECT_EQ(writes, 0u);
        }
    }
}
}  // namespace
