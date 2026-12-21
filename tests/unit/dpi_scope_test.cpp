// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "svdpi.h"
#include <barrier>
#include <gtest/gtest.h>
#include <thread>

namespace {
namespace k = kirimasim::kernel;

TEST(DpiScopes, TimeFollowsAnExplicitLiveScopeOrTheGlobalPrecision) {
    k::Context a, b;
    a.vpi().configure({}, "first", -15);
    b.vpi().configure({}, "second", -12);
    const auto reflect = [](k::Context& ctx, const char* name, int kind, int unit, int precision) {
        k::VpiObjectInfo info;
        info.name = name;
        info.kind = kind;
        info.unit = unit;
        info.precision = precision;
        ctx.vpi().object(info);
        return ctx.dpiScopes().lookup(name);
    };
    auto top = reflect(a, "top", vpiModule, -6, -9);
    auto part = reflect(a, "top.g", vpiGenScope, -3, -12);
    auto other = reflect(b, "top", vpiModule, -9, -10);
    auto missing = a.dpiScopes().declare("no.scale");
    ASSERT_NE(top, nullptr);
    ASSERT_NE(part, nullptr);
    ASSERT_NE(other, nullptr);
    svTimeVal time{sv_sim_time, 67, 23, 4.5};
    std::int32_t scale = 91;
    EXPECT_EQ(svGetTimeUnit(nullptr, &scale), -1);
    EXPECT_EQ(svGetTime(nullptr, &time), -1);
    k::DpiScopes::Entry entry(a, top, "a.sv", 12);
    for (const auto bad : {other, missing}) {
        EXPECT_EQ(svGetTime(bad, &time), -1);
        EXPECT_EQ(svGetTimePrecision(bad, &scale), -1);
        EXPECT_EQ(svGetTimeUnit(bad, &scale), -1);
    }
    time.type = vpiSuppressTime;
    EXPECT_EQ(svGetTime(top, &time), -1);
    EXPECT_EQ(svGetTime(top, nullptr), -1);
    EXPECT_EQ(svGetTimePrecision(top, nullptr), -1);
    EXPECT_EQ(svGetTimeUnit(top, nullptr), -1);
    EXPECT_EQ(time.high, 67U);
    EXPECT_EQ(time.low, 23U);
    EXPECT_EQ(time.real, 4.5);
    EXPECT_EQ(scale, 91);
    const auto check = [&](svScope scope, int unit, int precision) {
        EXPECT_EQ(svGetTimeUnit(scope, &scale), 0);
        EXPECT_EQ(scale, unit);
        EXPECT_EQ(svGetTimePrecision(scope, &scale), 0);
        EXPECT_EQ(scale, precision);
    };
    check(nullptr, -15, -15);
    check(part, -3, -12);
    {
        k::DpiScopes::Entry inner(b, other, "b.sv", 32);
        check(other, -9, -10);
        check(nullptr, -12, -12);
        EXPECT_EQ(svGetTimeUnit(top, &scale), -1);
    }
    check(top, -6, -9);
    EXPECT_EQ(svGetScope(), top);
}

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
