// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "svdpi.h"
#include <barrier>
#include <gtest/gtest.h>
#include <thread>

namespace {
namespace k = kirimasim::kernel;

TEST(DpiScopes, NestedEntriesRestoreSelectionLocationAndIndependentUserKeys) {
    k::Context a, b;
    auto top = a.dpiScopes().declare("top");
    auto child = a.dpiScopes().declare("top.child");
    auto peer = b.dpiScopes().declare("top");
    int key = 0, value = 7;
    ASSERT_EQ(svGetScope(), nullptr);
    {
        k::DpiScopes::Entry outer(a, top, "outer.sv", 12);
        ASSERT_EQ(svPutUserData(top, &key, &value), 0);
        EXPECT_EQ(svSetScope(child), top);
        {
            k::DpiScopes::Entry inner(b, peer, "inner.sv", 23);
            EXPECT_EQ(svGetScope(), peer);
            EXPECT_EQ(svGetScopeFromName("top"), peer);
            EXPECT_EQ(svGetNameFromScope(top), nullptr);
            EXPECT_EQ(svSetScope(child), nullptr);
            EXPECT_EQ(svGetScope(), peer);
            EXPECT_EQ(svGetUserData(peer, &key), nullptr);
            EXPECT_EQ(svPutUserData(top, &key, &value), -1);
            const char* file = nullptr;
            int line = 0;
            ASSERT_EQ(svGetCallerInfo(&file, &line), 1);
            EXPECT_STREQ(file, "inner.sv");
            EXPECT_EQ(line, 23);
        }
        EXPECT_EQ(svGetScope(), child);
        const char* file = nullptr;
        int line = 0;
        ASSERT_EQ(svGetCallerInfo(&file, &line), 1);
        EXPECT_STREQ(file, "outer.sv");
        EXPECT_EQ(line, 12);
        EXPECT_EQ(svGetUserData(top, &key), &value);
        k::DpiScopes::Entry unknown(a, top, nullptr, 0);
        EXPECT_EQ(svGetCallerInfo(&file, &line), 0);
        EXPECT_STREQ(file, "outer.sv");
        EXPECT_EQ(line, 12);
    }
    EXPECT_EQ(svGetScope(), nullptr);
    EXPECT_FALSE(a.vpi().enabled());
    EXPECT_FALSE(b.vpi().enabled());
}

TEST(DpiScopes, ConcurrentContextsKeepIdenticallyNamedScopesAndKeysIndependent) {
    k::Context first, second;
    auto left = first.dpiScopes().declare("top");
    auto right = second.dpiScopes().declare("top");
    int key = 0, val1 = 1, val2 = 2;
    std::barrier meet(2);
    const auto work = [&](k::Context& c, svScope own, svScope other, int* value) {
        k::DpiScopes::Entry active(c, own, "design.sv", 5);
        EXPECT_EQ(svPutUserData(own, &key, value), 0);
        meet.arrive_and_wait();
        EXPECT_EQ(svGetScope(), own);
        EXPECT_EQ(svGetScopeFromName("top"), own);
        EXPECT_EQ(svGetUserData(own, &key), value);
        EXPECT_EQ(svGetUserData(other, &key), nullptr);
    };
    std::thread worker([&] { work(first, left, right, &val1); });
    work(second, right, left, &val2);
    worker.join();
    EXPECT_EQ(svGetScope(), nullptr);
}
}  // namespace
