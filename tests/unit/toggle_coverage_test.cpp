// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <array>
#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/valsem/logic.h"

namespace {
namespace k = kirimasim::kernel;
namespace v = kirimasim::valsem;

TEST(FsmCoverage, StateAndArcCountsSaturateAndResetPerContext) {
    k::Context first, second;
    auto& store = first.store();
    auto& c = first.coverage();
    const auto slot = store.add(k::Domain::Two, 1, 1, k::Init::Zero);
    c.resetCode(4);
    c.bindFsm(store, {{slot, 0, 1}}, 0, {{0}, {1}}, {{0, 1}}, false, false);
    for (const auto& count : c.codeCounts())
        const_cast<std::uint64_t&>(count) = UINT64_MAX - 1;
    for (int i = 0; i < 6; ++i) {
        *store.element(slot, 0) = i % 2;
        c.sampleFsms(store);
    }
    for (const auto count : c.codeCounts())
        EXPECT_EQ(count, UINT64_MAX);
    EXPECT_FALSE(second.coverage().hasFsms());
    c.resetCode(0);
    EXPECT_FALSE(c.hasFsms());
}

TEST(ToggleCoverage, AllOrderedLogicPairsUseTheLastSample) {
    using enum v::Logic;
    constexpr std::array bits{Zero, One, X, Z};
    k::Context context;
    auto& store = context.store();
    auto& coverage = context.coverage();
    const auto slot = store.add(k::Domain::Four, 1, 1, k::Init::X);
    const auto sample = [&](v::Logic value) {
        auto* p = store.element(slot, 0);
        p[0] = value == One || value == X;
        p[1] = value == X || value == Z;
        coverage.sampleToggles(store);
    };
    for (const auto from : bits) {
        for (const auto to : bits) {
            coverage.resetCode(2);
            coverage.bindToggle(store, slot, 0);
            sample(from);
            EXPECT_EQ(coverage.codeCounts()[0], 0U);
            EXPECT_EQ(coverage.codeCounts()[1], 0U);
            sample(to);
            const auto change = v::toggle(from, to);
            EXPECT_EQ(change == v::Toggle::Rise, from == Zero && to == One);
            EXPECT_EQ(change == v::Toggle::Fall, from == One && to == Zero);
            EXPECT_EQ(coverage.codeCounts()[0], static_cast<unsigned>(change == v::Toggle::Rise));
            EXPECT_EQ(coverage.codeCounts()[1], static_cast<unsigned>(change == v::Toggle::Fall));
        }
    }
    coverage.resetCode(2);
    coverage.bindToggle(store, slot, 0);
    for (auto value : {Zero, One, One, X, Zero, Z, One, Zero, One})
        sample(value);
    EXPECT_EQ(coverage.codeCounts()[0], 2U);
    EXPECT_EQ(coverage.codeCounts()[1], 1U);
}

TEST(ToggleCoverage, WidthsSharingAndIndependentContexts) {
    for (const auto width : {1U, 63U, 64U, 65U, 129U}) {
        for (const auto domain : {k::Domain::Two, k::Domain::Four}) {
            k::Context first, second;
            for (auto* ctx : {&first, &second}) {
                auto& c = ctx->coverage();
                auto& store = ctx->store();
                const auto slot = store.add(domain, width, 1, k::Init::Zero);
                c.resetCode(std::size_t{4} * width);
                c.bindToggle(store, slot, 0);
                c.bindToggle(store, slot, 2 * width);
                c.sampleToggles(store);
                if (ctx == &second) continue;
                const std::size_t stride = domain == k::Domain::Four ? 2U : 1U;
                for (const auto a : {UINT64_MAX, std::uint64_t{0}}) {
                    for (std::uint32_t i = 0; i < k::wordsFor(width); ++i)
                        store.element(slot, 0)[stride * i] = a;
                    c.sampleToggles(store);
                }
            }
            for (const auto count : first.coverage().codeCounts())
                EXPECT_EQ(count, 1U);
            for (const auto count : second.coverage().codeCounts())
                EXPECT_EQ(count, 0U);
            first.coverage().resetCode(0);
            EXPECT_FALSE(first.coverage().hasToggles());
        }
    }
}

TEST(ToggleCoverage, OneBitDoesNotIncrementItsNeighbours) {
    k::Context context;
    auto& c = context.coverage();
    auto& store = context.store();
    const auto slot = store.add(k::Domain::Four, 129, 1, k::Init::Zero);
    c.resetCode(258);
    c.bindToggle(store, slot, 0);
    c.sampleToggles(store);
    for (const std::size_t bit : {0U, 63U, 64U, 127U, 128U}) {
        auto& word = store.element(slot, 0)[2 * (bit / 64)];
        word |= UINT64_C(1) << (bit % 64);
        c.sampleToggles(store);
    }
    for (std::size_t bit = 0; bit < 129; ++bit) {
        const bool rose = bit == 0 || bit == 63 || bit == 64 || bit == 127 || bit == 128;
        EXPECT_EQ(c.codeCounts()[2 * bit], static_cast<unsigned>(rose));
        EXPECT_EQ(c.codeCounts()[2 * bit + 1], 0U);
    }
}
TEST(ToggleCoverage, BothDirectionsSaturate) {
    k::Context context;
    auto& c = context.coverage();
    auto& store = context.store();
    const auto slot = store.add(k::Domain::Two, 1, 1, k::Init::Zero);
    c.resetCode(2);
    c.bindToggle(store, slot, 0);
    // Seed the mutable counters through their read-only view so the test
    // need not perform 2^64 transitions or expose a production setter.
    for (const auto& count : c.codeCounts())
        const_cast<std::uint64_t&>(count) = UINT64_MAX - 1;
    for (unsigned value : {0U, 1U, 0U, 1U, 0U}) {
        *store.element(slot, 0) = value;
        c.sampleToggles(store);
    }
    EXPECT_EQ(c.codeCounts()[0], UINT64_MAX);
    EXPECT_EQ(c.codeCounts()[1], UINT64_MAX);
}
}  // namespace
