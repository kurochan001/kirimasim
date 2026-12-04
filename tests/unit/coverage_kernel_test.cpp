// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Original tests of the kernel's covergroup counters, through its own API
// (ASSERTION_COVERAGE_SPEC, "The coverage model" and "Crosses of P5.5").
#include <cstdint>
#include <span>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/coverage.h"

namespace {
namespace k = kirimasim::kernel;

k::CoverageItem point(std::uint32_t bins) {
    k::CoverageItem item;
    item.bins = bins;
    return item;
}

k::CoverageItem crossOf(std::vector<std::uint32_t> points) {
    k::CoverageItem item;
    item.cross = k::CoverageItem::Cross{std::move(points), {}};
    return item;
}

k::CoverageSample sampleOf(std::span<const std::uint32_t> hits, bool enabled = true) {
    k::CoverageSample sample;
    sample.hits = hits;
    sample.enabled = enabled;
    return sample;
}

std::vector<std::uint64_t> counts(const k::Coverage& coverage, k::Coverage::Handle h) {
    const auto span = coverage.hits(h);
    return {span.begin(), span.end()};
}

// 19.6: a cross takes a tuple only when every point is sampled, even if the
// caller gives bins for a point whose guard was false.
TEST(CoverageKernel, CrossCountsOnlyWhenEveryPointSamples) {
    k::Coverage coverage;
    const auto type = coverage.define({point(2), point(2), crossOf({0, 1})});
    ASSERT_TRUE(type.has_value());
    const auto h = coverage.construct(*type);
    ASSERT_TRUE(h.has_value());
    const std::vector<std::uint32_t> first{0}, second{1};
    std::vector<k::CoverageSample> inputs{sampleOf(first), sampleOf(second, false),
                                          sampleOf({})};
    ASSERT_TRUE(coverage.sample(*h, inputs).valid);
    // Point 0 counts bin 0; point 1 and the cross count nothing.
    EXPECT_EQ(counts(coverage, *h), (std::vector<std::uint64_t>{1, 0, 0, 0, 0, 0, 0, 0}));
    inputs[1].enabled = true;
    ASSERT_TRUE(coverage.sample(*h, inputs).valid);
    // Tuple (0, 1) is cross bin 0 * 2 + 1.
    EXPECT_EQ(counts(coverage, *h), (std::vector<std::uint64_t>{2, 0, 0, 1, 0, 1, 0, 0}));
}

}  // namespace
