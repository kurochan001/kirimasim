// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Original tests of the kernel's covergroup counters, through its own API
// (ASSERTION_COVERAGE_SPEC, "The coverage model", "Crosses of P5.5" and
// "Options of P5.5").
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/code_coverage_abi.h"
#include "kirimasim/kernel/context.h"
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

// The values of calls that a test has asserted to have one, read without
// dereferencing an optional (clang-tidy does not see through ASSERT_TRUE). A
// missing value reads as one that no expectation accepts.
k::Coverage::Type typeOf(const std::optional<k::Coverage::Type>& type) {
    return type.value_or(UINT32_MAX);
}

k::Coverage::Handle handleOf(const std::optional<k::Coverage::Handle>& h) { return h.value_or(0); }

k::CoverageScore scoreOf(const std::optional<k::CoverageScore>& score) {
    return score.value_or(
        k::CoverageScore{UINT64_MAX, UINT64_MAX, std::numeric_limits<double>::quiet_NaN()});
}

std::string textOf(const std::string* text) { return text ? *text : "(none)"; }

// The number of bins of an item of an instance.
std::uint64_t binsOf(const k::Coverage& coverage, k::Coverage::Handle h, std::size_t item) {
    const auto view = coverage.describe(h);
    if (!view || item >= view->items.size()) return UINT64_MAX;
    return view->items[item].bins;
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
    const auto h = coverage.construct(typeOf(type));
    ASSERT_TRUE(h.has_value());
    const std::vector<std::uint32_t> first{0}, second{1};
    std::vector<k::CoverageSample> inputs{sampleOf(first), sampleOf(second, false), sampleOf({})};
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    // Point 0 counts bin 0; point 1 and the cross count nothing.
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{1, 0, 0, 0, 0, 0, 0, 0}));
    inputs[1].enabled = true;
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    // Tuple (0, 1) is cross bin 0 * 2 + 1.
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{2, 0, 0, 1, 0, 1, 0, 0}));
}

// 19.5: a value lies in a bin if it lies in one of its ranges, however many
// there are and in whatever order they are written. Every value of a small
// type is looked up in ordered ranges and compared with a look at each range
// as written.
TEST(CoverageKernel, OrderedRangesHoldTheSameValues) {
    using Kind = k::CoverageRange::Kind;
    std::uint64_t state = 0x9E3779B97F4A7C15ULL;
    const auto next = [&](std::uint64_t below) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state % below;
    };
    for (const unsigned width : {1U, 5U, 64U}) {
        for (const bool isSigned : {false, true}) {
            // The small values and, of a wide type, those next to its limits.
            std::vector<std::uint64_t> values;
            for (std::uint64_t v = 0; v < (width == 1 ? 2U : 32U); ++v) {
                values.push_back(v);
                if (width == 64) values.push_back(~v);
                if (width == 64) values.push_back((std::uint64_t{1} << 63) - 16 + v);
            }
            const auto inside = [&](const k::CoverageRange& r, k::W4 v) {
                if (r.kind == Kind::Exact) return v.a == r.low.a && v.b == r.low.b;
                if (v.b != 0) return false;
                if (r.kind == Kind::Wildcard) return ((v.a ^ r.low.a) & ~r.low.b) == 0;
                const auto extended = [&](std::uint64_t x) {
                    return static_cast<std::int64_t>(x << (64 - width)) >> (64 - width);
                };
                return isSigned ? extended(r.low.a) <= extended(v.a) &&
                                      extended(v.a) <= extended(r.high.a)
                                : r.low.a <= v.a && v.a <= r.high.a;
            };
            for (int round = 0; round < 300; ++round) {
                std::vector<k::CoverageRange> written(next(9));
                for (auto& r : written) {
                    r.low = {values[next(values.size())], 0};
                    r.high = next(3) == 0 ? r.low : k::W4{values[next(values.size())], 0};
                    const auto kind = next(8);
                    if (kind == 0) r.kind = Kind::Wildcard;
                    if (kind == 1) r.kind = Kind::Exact;
                    if (kind <= 1) r.low.b = next(2);
                }
                auto ordered = written;
                k::orderCoverageRanges(ordered, width, isSigned);
                EXPECT_LE(ordered.size(), written.size());
                for (const auto v : values) {
                    for (const std::uint64_t unknown : {0U, 1U}) {
                        const k::W4 value{v, unknown};
                        const bool expected = std::ranges::any_of(
                            written, [&](const auto& r) { return inside(r, value); });
                        ASSERT_EQ(k::coverageMatches(ordered, value, width, isSigned), expected)
                            << "width " << width << " signed " << isSigned << " round " << round
                            << " value " << v << " unknown " << unknown;
                    }
                }
            }
        }
    }
    // Neighbours are joined, also when they come in any order.
    std::vector<k::CoverageRange> single;
    for (const std::uint64_t v : {7U, 3U, 5U, 4U, 6U, 12U})
        single.push_back({Kind::Range, {v, 0}, {v, 0}});
    k::orderCoverageRanges(single, 8, false);
    ASSERT_EQ(single.size(), 2U);
    EXPECT_EQ(single[0], (k::CoverageRange{Kind::Range, {3, 0}, {7, 0}}));
    EXPECT_EQ(single[1], (k::CoverageRange{Kind::Range, {12, 0}, {12, 0}}));
}

// Kernel-matched value bins (a covergroup with constructor arguments):
// counted bins take the first counters in order, a false guard keeps the
// count, and an illegal bin that matches makes the sample an error.
TEST(CoverageKernel, ValueBinsMatchTheSampledValue) {
    k::CoverageItem item;
    item.bins = 2;
    item.width = 8;
    item.guards = 1;
    const auto range = [](std::uint64_t lo, std::uint64_t hi) {
        k::CoverageRange r;
        r.low = {lo, 0};
        r.high = {hi, 0};
        return std::vector<k::CoverageRange>{r};
    };
    item.sets = {range(0, 3), range(4, 7), range(9, 9)};
    item.values = {{k::CoverageValueBin::Role::Counted, {}, UINT32_MAX, 0},
                   {k::CoverageValueBin::Role::Counted, {}, 0, 1},
                   {k::CoverageValueBin::Role::Illegal, "bad", UINT32_MAX, 2}};
    k::Coverage coverage;
    const auto type = coverage.define({item});
    ASSERT_TRUE(type.has_value());
    const auto h = coverage.construct(typeOf(type));
    ASSERT_TRUE(h.has_value());
    const auto sample = [&](std::uint64_t value, bool guard) {
        const std::vector<std::uint8_t> guards{static_cast<std::uint8_t>(guard)};
        k::CoverageSample input;
        input.value = {value, 0};
        input.width = 8;
        input.guards = guards;
        const std::vector<k::CoverageSample> inputs{input};
        return coverage.sample(handleOf(h), inputs);
    };
    EXPECT_TRUE(sample(2, true).valid);
    EXPECT_TRUE(sample(5, false).valid);
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{1, 0}));
    EXPECT_TRUE(sample(5, true).valid);
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{1, 1}));
    const auto bad = sample(9, true);
    ASSERT_NE(bad.illegal, nullptr);
    EXPECT_EQ(*bad.illegal, "bad");
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{1, 1}));
    // A sample may not also give the bins that the kernel matches.
    const std::vector<std::uint32_t> given{0};
    k::CoverageSample both;
    both.hits = given;
    both.value = {1, 0};
    both.width = 8;
    const std::vector<std::uint8_t> guards{1};
    both.guards = guards;
    const std::vector<k::CoverageSample> inputs{both};
    EXPECT_FALSE(coverage.sample(handleOf(h), inputs).valid);
}

// The kernel orders the ranges of a definition itself, those of its default
// bins too.
TEST(CoverageKernel, SetsMayBeWrittenInAnyOrder) {
    k::CoverageItem item;
    item.bins = 1;
    item.width = 8;
    std::vector<k::CoverageRange> falling;
    for (const std::uint64_t v : {200U, 100U, 50U, 7U})
        falling.push_back({k::CoverageRange::Kind::Range, {v, 0}, {v, 0}});
    item.sets = {falling};
    item.values = {{k::CoverageValueBin::Role::Counted, {}, UINT32_MAX, 0}};
    item.defaults = {{k::CoverageDefault::Kind::Bin, "rest", UINT32_MAX, {falling}}};
    k::Coverage coverage;
    const auto h = coverage.construct(typeOf(coverage.define({item})));
    ASSERT_TRUE(h.has_value());
    for (const std::uint64_t v : {200U, 100U, 50U, 7U, 201U, 8U}) {
        k::CoverageSample input;
        input.value = {v, 0};
        input.width = 8;
        const std::vector<k::CoverageSample> inputs{input};
        ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    }
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{4, 2}));
}

// A definition whose kernel-matched value bins are not all the item's value
// bins, or name a set it lacks, is rejected.
TEST(CoverageKernel, ValueBinsMustBeAllTheValueBinsOfTheItem) {
    k::CoverageItem item;
    item.bins = 2;
    item.width = 8;
    k::CoverageRange r;
    item.sets = {{r}};
    item.values = {{k::CoverageValueBin::Role::Counted, {}, UINT32_MAX, 0}};
    k::Coverage coverage;
    EXPECT_FALSE(coverage.define({item}).has_value());
    item.values.push_back({k::CoverageValueBin::Role::Counted, {}, UINT32_MAX, 1});
    EXPECT_FALSE(coverage.define({item}).has_value());
    item.values.back().set = 0;
    EXPECT_TRUE(coverage.define({item}).has_value());
}

// 19.7: an instance starts with the options of its definition and keeps its
// own; at_least and weight written later change its scores.
TEST(CoverageKernel, InstanceOptionsStartFromTheDefinitionAndChangeTheScores) {
    auto item = point(2);
    item.threshold = 2;
    item.weight = 3;
    k::Coverage coverage;
    const auto type = coverage.define({item, point(1)}, {}, "top.cg",
                                      k::Coverage::Declaration{0, 4, false, false});
    ASSERT_TRUE(type.has_value());
    const auto h = coverage.construct(typeOf(type));
    const auto second = coverage.construct(typeOf(type));
    ASSERT_TRUE(h.has_value() && second.has_value());
    EXPECT_EQ(coverage.option(handleOf(h), UINT32_MAX, k::CoverageOption::Weight), 4);
    EXPECT_EQ(coverage.option(handleOf(h), 0, k::CoverageOption::AtLeast), 2);
    EXPECT_EQ(coverage.option(handleOf(h), 0, k::CoverageOption::Weight), 3);
    EXPECT_EQ(coverage.option(handleOf(h), 1, k::CoverageOption::Goal), 100);
    EXPECT_FALSE(coverage.option(handleOf(h), 2, k::CoverageOption::Goal).has_value());
    // A unique name until one is given.
    EXPECT_EQ(textOf(coverage.textOption(handleOf(h), UINT32_MAX, k::CoverageOption::Name)),
              "top.cg_0");
    EXPECT_EQ(textOf(coverage.textOption(handleOf(second), UINT32_MAX, k::CoverageOption::Name)),
              "top.cg_1");
    EXPECT_TRUE(coverage.setTextOption(handleOf(h), UINT32_MAX, k::CoverageOption::Name, "mine"));
    EXPECT_EQ(textOf(coverage.textOption(handleOf(h), UINT32_MAX, k::CoverageOption::Name)),
              "mine");
    EXPECT_FALSE(coverage.setTextOption(handleOf(h), 0, k::CoverageOption::Name, "point"));
    EXPECT_TRUE(coverage.setTextOption(handleOf(h), 0, k::CoverageOption::Comment, "c"));
    EXPECT_EQ(textOf(coverage.textOption(handleOf(h), 0, k::CoverageOption::Comment)), "c");
    const std::vector<std::uint32_t> one{0}, none;
    const std::vector<k::CoverageSample> inputs{sampleOf(one), sampleOf(none)};
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    EXPECT_EQ(scoreOf(coverage.itemScore(handleOf(h), 0)).covered, 0U);
    EXPECT_TRUE(coverage.setOption(handleOf(h), 0, k::CoverageOption::AtLeast, 1));
    EXPECT_EQ(scoreOf(coverage.itemScore(handleOf(h), 0)).covered, 1U);
    // The item weights: 3 for 50% and 1 for 0%.
    EXPECT_DOUBLE_EQ(scoreOf(coverage.instanceScore(handleOf(h))).percentage, 37.5);
    EXPECT_TRUE(coverage.setOption(handleOf(h), 1, k::CoverageOption::Weight, 0));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.instanceScore(handleOf(h))).percentage, 50.0);
    // A negative weight and an at_least below 1 are refused.
    EXPECT_FALSE(coverage.setOption(handleOf(h), 0, k::CoverageOption::Weight, -1));
    EXPECT_FALSE(coverage.setOption(handleOf(h), 0, k::CoverageOption::AtLeast, 0));
    EXPECT_EQ(coverage.option(handleOf(h), 0, k::CoverageOption::AtLeast), 1);
    // Type coverage weights each instance by its own option.weight (19.11.3).
    EXPECT_TRUE(coverage.setOption(handleOf(second), UINT32_MAX, k::CoverageOption::Weight, 0));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, UINT32_MAX)).percentage, 50.0);
}

// 19.11.1: a merged bin is covered when its hits reach the largest at_least
// of the instances; type options written later change the merge.
TEST(CoverageKernel, MergedCoverageTakesTheLargestAtLeastAndTypeOptions) {
    k::Coverage coverage;
    const auto type =
        coverage.define({point(2)}, {}, "top.cg", k::Coverage::Declaration{0, 1, false, false});
    ASSERT_TRUE(type.has_value());
    const auto a = coverage.construct(typeOf(type));
    const auto b = coverage.construct(typeOf(type));
    ASSERT_TRUE(a.has_value() && b.has_value());
    const std::vector<std::uint32_t> first{0};
    const std::vector<k::CoverageSample> inputs{sampleOf(first)};
    ASSERT_TRUE(coverage.sample(handleOf(a), inputs).valid);
    ASSERT_TRUE(coverage.sample(handleOf(b), inputs).valid);
    // Not merged: the average of 50% and 50%.
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, UINT32_MAX)).percentage, 50.0);
    EXPECT_EQ(coverage.typeOption(0, UINT32_MAX, k::CoverageTypeOption::MergeInstances, 0), 0);
    EXPECT_TRUE(coverage.setTypeOption(0, UINT32_MAX, k::CoverageTypeOption::MergeInstances, 1));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, UINT32_MAX)).percentage, 50.0);
    EXPECT_TRUE(coverage.setOption(handleOf(b), 0, k::CoverageOption::AtLeast, 3));
    // Two hits in all, below the largest at_least.
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 0)).percentage, 0.0);
    EXPECT_TRUE(coverage.setOption(handleOf(b), 0, k::CoverageOption::AtLeast, 2));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 0)).percentage, 50.0);
    // The largest at_least, whichever instance has it.
    EXPECT_TRUE(coverage.setOption(handleOf(a), 0, k::CoverageOption::AtLeast, 3));
    EXPECT_TRUE(coverage.setOption(handleOf(b), 0, k::CoverageOption::AtLeast, 1));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 0)).percentage, 0.0);
    EXPECT_TRUE(coverage.setOption(handleOf(a), 0, k::CoverageOption::AtLeast, 2));
    // The instance query follows the merge unless get_inst_coverage is set.
    EXPECT_DOUBLE_EQ(scoreOf(coverage.instanceQuery(handleOf(a), 0)).percentage, 50.0);
    EXPECT_EQ(coverage.typeOption(0, 0, k::CoverageTypeOption::Weight, 1), 1);
    EXPECT_TRUE(coverage.setTypeOption(0, 0, k::CoverageTypeOption::Weight, 0));
    EXPECT_FALSE(coverage.setTypeOption(0, 0, k::CoverageTypeOption::Weight, -1));
    EXPECT_EQ(coverage.typeOption(0, 0, k::CoverageTypeOption::Weight, 1), 0);
    EXPECT_EQ(coverage.typeTextOption(0, UINT32_MAX, k::CoverageTypeOption::Comment, "d"), "d");
    coverage.setTypeTextOption(0, UINT32_MAX, k::CoverageTypeOption::Comment, "w");
    EXPECT_EQ(coverage.typeTextOption(0, UINT32_MAX, k::CoverageTypeOption::Comment, "d"), "w");
}

k::CoverageItem named(std::uint32_t bins, std::vector<k::CoverageNames> names) {
    auto item = point(bins);
    item.names = std::move(names);
    return item;
}

// 19.5.1 to 19.5.3, 19.6: a run of names gives each counter its own, a cross
// those of its own bins that keep a tuple and then of its automatic ones.
TEST(CoverageKernel, CountersHaveNames) {
    k::Coverage coverage;
    auto two = named(3, {{"low", 0, 0, 1}, {"v", 2, -1, 1}});
    auto ranges = named(2, {{"auto", 2, INT64_MIN, INT64_MAX / 2}});
    auto cross = crossOf({0, 1});
    using Role = k::CoverageCrossBin::Role;
    using Ranges = k::CoverageCrossBin::Ranges;
    const std::vector<Ranges> corner{Ranges{{0, 0}}, Ranges{{0, 0}}};
    const std::vector<Ranges> side{Ranges{{1, 1}}, Ranges{{0, 1}}};
    // The first bin has no tuple left, so the second is counter 0.
    cross.cross = k::CoverageCross{{0, 1},
                                   {{Role::Counted, "", UINT32_MAX, {corner}},
                                    {Role::Ignored, "", UINT32_MAX, {corner}},
                                    {Role::Counted, "", UINT32_MAX, {side}}}};
    cross.names = {{"none", 0, 0, 1}, {"mine", 0, 0, 1}};
    const auto type = coverage.define({two, ranges, cross, point(1)});
    ASSERT_TRUE(type.has_value());
    const auto h = handleOf(coverage.construct(typeOf(type)));
    EXPECT_EQ(coverage.binName(h, 0, 0), "low");
    EXPECT_EQ(coverage.binName(h, 0, 1), "v[-1]");
    EXPECT_EQ(coverage.binName(h, 0, 2), "v[0]");
    EXPECT_EQ(coverage.binName(h, 1, 0), "auto[-9223372036854775808:-4611686018427387906]");
    EXPECT_EQ(coverage.binName(h, 1, 1), "auto[-4611686018427387905:-3]");
    ASSERT_EQ(binsOf(coverage, h, 2), 4U);
    EXPECT_EQ(coverage.binName(h, 2, 0), "mine");
    EXPECT_EQ(coverage.binName(h, 2, 1), "<low,auto[-4611686018427387905:-3]>");
    EXPECT_EQ(coverage.binName(h, 2, 3), "<v[0],auto[-4611686018427387905:-3]>");
    // A record of before the names has none, and there is no instance 9.
    EXPECT_EQ(coverage.binName(h, 3, 0), "");
    EXPECT_EQ(coverage.binName(9, 0, 0), "");
}

// 19.11.3: instances whose bins differ merge by the names of their bins, if
// their items are the same and every counter has a name.
TEST(CoverageKernel, MergesInstancesByTheNamesOfTheirBins) {
    k::Coverage coverage;
    const k::Coverage::Declaration merged{0, 1, true, false};
    const auto define = [&](std::vector<k::CoverageItem> items) {
        return coverage.define(std::move(items), {}, "top.cg", merged);
    };
    const auto a = define({named(2, {{"v", 2, 0, 1}})});
    const auto b = define({named(3, {{"v", 3, 1, 1}})});
    ASSERT_TRUE(a.has_value() && b.has_value());
    // No names, another item, one more, and a cross for the point.
    EXPECT_FALSE(define({point(3)}).has_value());
    auto other = named(1, {{"v", 1, 0, 1}});
    other.label = "other";
    EXPECT_FALSE(define({other}).has_value());
    EXPECT_FALSE(define({named(2, {{"v", 2, 0, 1}}), named(1, {{"v", 1, 0, 1}})}).has_value());
    const auto first = handleOf(coverage.construct(typeOf(a)));
    const auto second = handleOf(coverage.construct(typeOf(b)));
    const std::vector<std::uint32_t> low{0}, high{1};
    // v[1] of either; v[0], v[2] and v[3] have no hit.
    ASSERT_TRUE(coverage.sample(first, std::vector{sampleOf(high)}).valid);
    ASSERT_TRUE(coverage.sample(second, std::vector{sampleOf(low)}).valid);
    EXPECT_EQ(scoreOf(coverage.typeScore(0, 0)).covered, 1U);
    EXPECT_EQ(scoreOf(coverage.typeScore(0, 0)).total, 4U);
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, UINT32_MAX)).percentage, 25.0);
    // Their hits are summed before they are compared with at_least.
    EXPECT_TRUE(coverage.setOption(second, 0, k::CoverageOption::AtLeast, 2));
    EXPECT_EQ(scoreOf(coverage.typeScore(0, 0)).covered, 1U);
    EXPECT_TRUE(coverage.setOption(second, 0, k::CoverageOption::AtLeast, 3));
    EXPECT_EQ(scoreOf(coverage.typeScore(0, 0)).covered, 0U);
}

// The same for a declaration that a statement merges after the constructions.
TEST(CoverageKernel, AWrittenMergeNeedsNamesToo) {
    for (const bool withNames : {true, false}) {
        k::Coverage coverage;
        for (const std::uint32_t bins : {1U, 2U}) {
            auto item = point(bins);
            if (withNames) item = named(bins, {{"v", bins, 0, 1}});
            const auto type =
                coverage.define({item}, {}, "top.cg", k::Coverage::Declaration{0, 1, false, false});
            ASSERT_TRUE(type.has_value());
            ASSERT_TRUE(coverage.construct(typeOf(type)).has_value());
        }
        EXPECT_TRUE(
            coverage.setTypeOption(0, UINT32_MAX, k::CoverageTypeOption::MergeInstances, 1));
        const auto score = coverage.typeScore(0, 0);
        EXPECT_EQ(score.has_value(), withNames);
        if (withNames) {
            EXPECT_EQ(scoreOf(score).total, 2U);
        }
    }
}

// 19.11, 19.11.3: unmerged type coverage weighs each instance by its own
// option.weight; an item or group without a bin to count has 0% coverage,
// or 100% when its type weight is 0.
TEST(CoverageKernel, TypeScoresFollowTheWeights) {
    k::Coverage coverage;
    const auto type = coverage.define({point(2), point(0)}, {}, "top.cg",
                                      k::Coverage::Declaration{0, 1, false, false});
    const auto empty = coverage.define({point(0)}, {}, "top.empty",
                                       k::Coverage::Declaration{1, 1, false, false, 0});
    ASSERT_TRUE(type.has_value() && empty.has_value());
    const auto a = coverage.construct(typeOf(type));
    const auto b = coverage.construct(typeOf(type));
    ASSERT_TRUE(a.has_value() && b.has_value() && coverage.construct(typeOf(empty)).has_value());
    const std::vector<std::uint32_t> one{0}, both{0, 1};
    ASSERT_TRUE(coverage.sample(handleOf(a), std::vector{sampleOf(one), sampleOf({})}).valid);
    ASSERT_TRUE(coverage.sample(handleOf(b), std::vector{sampleOf(both), sampleOf({})}).valid);
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 0)).percentage, 75.0);
    EXPECT_TRUE(coverage.setOption(handleOf(a), 0, k::CoverageOption::Weight, 3));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 0)).percentage, 62.5);
    const auto none = coverage.typeScore(0, 1);
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(scoreOf(none).total, 0U);
    EXPECT_DOUBLE_EQ(scoreOf(none).percentage, 0.0);
    EXPECT_TRUE(coverage.setTypeOption(0, 1, k::CoverageTypeOption::Weight, 0));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(0, 1)).percentage, 100.0);
    // The group of the second declaration has a type weight of 0.
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(1, UINT32_MAX)).percentage, 100.0);
    EXPECT_TRUE(coverage.setTypeOption(1, UINT32_MAX, k::CoverageTypeOption::Weight, 2));
    EXPECT_DOUBLE_EQ(scoreOf(coverage.typeScore(1, UINT32_MAX)).percentage, 0.0);
}

// 19.9, 19.11: $get_coverage weighs the type coverage of each declaration
// with an instance by its group type weight; a zero denominator leaves a
// declaration out, and with nothing left, or every weight 0, it is 100.
TEST(CoverageKernel, OverallCoverageWeighsTheConstructedDeclarations) {
    k::Coverage coverage;
    EXPECT_DOUBLE_EQ(coverage.overall(), 100.0);
    const auto a = typeOf(
        coverage.define({point(2)}, {}, "top.a", k::Coverage::Declaration{0, 1, false, false}));
    const auto b = typeOf(
        coverage.define({point(2)}, {}, "top.b", k::Coverage::Declaration{1, 1, false, false, 3}));
    ASSERT_NE(typeOf(coverage.define({point(2)}, {}, "top.never",
                                     k::Coverage::Declaration{2, 1, false, false})),
              UINT32_MAX);
    // Declared but not constructed: no part.
    EXPECT_DOUBLE_EQ(coverage.overall(), 100.0);
    const auto ha = handleOf(coverage.construct(a));
    EXPECT_DOUBLE_EQ(coverage.overall(), 0.0);
    const std::vector<std::uint32_t> low{0}, high{1};
    ASSERT_TRUE(coverage.sample(ha, std::vector{sampleOf(low)}).valid);
    EXPECT_DOUBLE_EQ(coverage.overall(), 50.0);
    const auto hb = handleOf(coverage.construct(b));
    // (1 * 50 + 3 * 0) / 4.
    EXPECT_DOUBLE_EQ(coverage.overall(), 12.5);
    ASSERT_TRUE(coverage.sample(hb, std::vector{sampleOf(low)}).valid);
    ASSERT_TRUE(coverage.sample(hb, std::vector{sampleOf(high)}).valid);
    EXPECT_DOUBLE_EQ(coverage.overall(), 87.5);
    // A type weight written later counts.
    EXPECT_TRUE(coverage.setTypeOption(1, UINT32_MAX, k::CoverageTypeOption::Weight, 1));
    EXPECT_DOUBLE_EQ(coverage.overall(), 75.0);
    // A declaration whose items all weigh 0 has a zero denominator.
    EXPECT_TRUE(coverage.setOption(hb, 0, k::CoverageOption::Weight, 0));
    EXPECT_DOUBLE_EQ(coverage.overall(), 50.0);
    EXPECT_TRUE(coverage.setTypeOption(0, UINT32_MAX, k::CoverageTypeOption::Weight, 0));
    EXPECT_DOUBLE_EQ(coverage.overall(), 100.0);
}

// $set_coverage_db_name: the last name given, and an empty one for none.
TEST(CoverageKernel, TheDatabaseNameIsTheLastGiven) {
    k::Coverage coverage;
    EXPECT_EQ(coverage.database(), "");
    coverage.setDatabase("first.json");
    coverage.setDatabase("second.json");
    EXPECT_EQ(coverage.database(), "second.json");
    coverage.setDatabase("");
    EXPECT_EQ(coverage.database(), "");
}

// 19.8: a point stopped by its own stop() is not sampled, nor a cross of
// it; start() samples it again.
TEST(CoverageKernel, StoppedItemsAreNotSampled) {
    k::Coverage coverage;
    const auto type = coverage.define({point(2), point(2), crossOf({0, 1})});
    ASSERT_TRUE(type.has_value());
    const auto h = coverage.construct(typeOf(type));
    ASSERT_TRUE(h.has_value());
    const std::vector<std::uint32_t> first{0}, second{1};
    const std::vector<k::CoverageSample> inputs{sampleOf(first), sampleOf(second), sampleOf({})};
    EXPECT_TRUE(coverage.enableItem(handleOf(h), 1, false));
    EXPECT_FALSE(coverage.enableItem(handleOf(h), 3, false));
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{1, 0, 0, 0, 0, 0, 0, 0}));
    EXPECT_TRUE(coverage.enableItem(handleOf(h), 1, true));
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{2, 0, 0, 1, 0, 1, 0, 0}));
    EXPECT_TRUE(coverage.enableItem(handleOf(h), 2, false));
    ASSERT_TRUE(coverage.sample(handleOf(h), inputs).valid);
    EXPECT_EQ(counts(coverage, handleOf(h)), (std::vector<std::uint64_t>{3, 0, 0, 2, 0, 1, 0, 0}));
}

// cross_retain_auto_bins false: a cross with a bin of its own has no
// automatic bins (19.7).
TEST(CoverageKernel, CrossWithoutAutomaticBins) {
    k::CoverageCrossBin bin;
    bin.boxes = {{{{0, 0}}, {{0, 1}}}};
    k::CoverageItem::Cross shape{{0, 1}, {}};
    shape.bins = {bin};
    k::CoverageItem cross;
    cross.cross = shape;
    k::Coverage coverage;
    const auto kept = coverage.define({point(2), point(2), cross});
    ASSERT_TRUE(kept.has_value());
    shape.retainAutomatic = false;
    cross.cross = shape;
    const auto dropped = coverage.define({point(2), point(2), cross});
    ASSERT_TRUE(dropped.has_value());
    const auto a = coverage.construct(typeOf(kept));
    const auto b = coverage.construct(typeOf(dropped));
    ASSERT_TRUE(a.has_value() && b.has_value());
    // The bin of its own and the two tuples (1, 0) and (1, 1).
    EXPECT_EQ(binsOf(coverage, handleOf(a), 2), 3U);
    EXPECT_EQ(binsOf(coverage, handleOf(b), 2), 1U);
}

// RUNTIME_ABI 4.2. The service holds no simulation state.
TEST(CoverageKernel, CodeHitsBelongToTheMeasuredPointInOneContext) {
    const auto* api = kirima_get_kernel_api();
    ASSERT_NE(api->query_service, nullptr);
    EXPECT_NE(api->query_service(23, 2), nullptr);
    EXPECT_EQ(api->query_service(23, 3), nullptr);
    const auto* service =
        static_cast<const kirima_code_coverage_api_v1*>(api->query_service(23, 1));
    ASSERT_NE(service, nullptr);
    ASSERT_GE(service->table_bytes, sizeof(*service));
    ASSERT_NE(service->hit, nullptr);
    k::Context first, second;
    first.coverage().resetCode(2);
    first.coverage().markUnmeasured(0);
    second.coverage().resetCode(2);
    EXPECT_EQ(service->hit(nullptr, 1), KIRIMA_ERROR);
    EXPECT_EQ(service->hit(k::toC(first), 0), KIRIMA_ERROR);
    EXPECT_EQ(service->hit(k::toC(first), 2), KIRIMA_ERROR);
    EXPECT_EQ(service->hit(k::toC(first), UINT32_MAX), KIRIMA_ERROR);
    EXPECT_EQ(service->hit(k::toC(first), 1), KIRIMA_DONE);
    EXPECT_EQ(service->hit(k::toC(second), 0), KIRIMA_DONE);
    EXPECT_EQ(first.coverage().codeCounts()[0], 0u);
    EXPECT_EQ(first.coverage().codeCounts()[1], 1u);
    EXPECT_EQ(second.coverage().codeCounts()[0], 1u);
    EXPECT_EQ(second.coverage().codeCounts()[1], 0u);
}

TEST(CoverageKernel, ExpressionServiceIgnoresSkippedStatesAndValidatesBeforeCounting) {
    const auto* api = kirima_get_kernel_api();
    const auto* service =
        static_cast<const kirima_code_coverage_api_v2*>(api->query_service(23, 2));
    ASSERT_NE(service, nullptr);
    ASSERT_GE(service->v1.table_bytes, sizeof(*service));
    ASSERT_NE(service->expr, nullptr);
    k::Context context;
    auto* ctx = k::toC(context);
    auto& coverage = context.coverage();
    // a && (b || c). The two-state a has four rows. The constant b
    // has one unmeasured row. The four-state c has all six rows.
    const k::Coverage::ExpressionTerm terms[] = {
        {false, false, false}, {true, false, true}, {false, true, true}};
    coverage.resetCode(12);
    coverage.markUnmeasured(5);
    ASSERT_FALSE(coverage.bindExpression("ttt|&", terms, 2));
    ASSERT_FALSE(coverage.bindExpression("ttt?&", terms, 1));
    ASSERT_TRUE(coverage.bindExpression("ttt|&", terms, 1));
    ASSERT_EQ(coverage.expressionWords(0), 1u);
    ASSERT_EQ(coverage.expressionWords(1), 0u);
    ASSERT_EQ(service->v1.hit(ctx, 0), KIRIMA_DONE);
    const auto probe = [&](std::uint64_t states) { return service->expr(ctx, 0, &states); };
    EXPECT_EQ(probe(0b11'11'00), KIRIMA_DONE);
    EXPECT_EQ(probe(0b01'00'01), KIRIMA_DONE);
    EXPECT_EQ(probe(0b11'01'01), KIRIMA_DONE);
    EXPECT_EQ(probe(0b10'00'01), KIRIMA_DONE);
    EXPECT_EQ(probe(0b00'00'01), KIRIMA_DONE);
    const std::uint64_t zero = 0;
    EXPECT_EQ(service->expr(nullptr, 0, &zero), KIRIMA_ERROR);
    EXPECT_EQ(service->expr(ctx, UINT32_MAX, &zero), KIRIMA_ERROR);
    EXPECT_EQ(service->expr(ctx, 0, nullptr), KIRIMA_ERROR);
    EXPECT_EQ(probe(0b01'00'10), KIRIMA_ERROR);  // Unknown in a two-state term.
    EXPECT_EQ(probe(0b01'11'01), KIRIMA_ERROR);  // Reserved state in an evaluated term.
    EXPECT_EQ(probe(0b11'00'01), KIRIMA_ERROR);
    EXPECT_FALSE(coverage.hitExpression(0, {}));
    const std::uint64_t expected[] = {1, 2, 1, 2, 0, 0, 1, 1, 0, 0, 1, 2};
    EXPECT_TRUE(std::ranges::equal(coverage.codeCounts(), expected));
    coverage.resetCode(12);
    EXPECT_EQ(probe(0), KIRIMA_ERROR);
}

TEST(CoverageKernel, RejectsIncompleteExpressionServicesBeforeExecution) {
    auto api = *kirima_get_kernel_api();
    const kirima_service_requirement required{23, 2};
    kirima_module_table module{};
    module.descriptor_version = KIRIMA_MODULE_DESCRIPTOR;
    module.table_bytes = sizeof(module);
    module.abi_major = KIRIMA_ABI_MAJOR;
    module.identity.layout_revision = KIRIMA_MODEL_LAYOUT_64_V1;
    module.service_count = 1;
    module.services = &required;
    auto validate = [&] {
        return kirima_validate_module(&api, &module, &module.identity, nullptr, 0);
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_OK);
    api.query_service = [](uint32_t, uint32_t) -> const void* {
        return kirima_get_kernel_api()->query_service(23, 1);
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_SERVICE);
    api.query_service = [](uint32_t, uint32_t) -> const void* {
        static constexpr kirima_code_coverage_api_v2 noExpr{
            {sizeof(kirima_code_coverage_api_v2),
             [](kirima_context*, uint32_t) { return KIRIMA_DONE; }},
            nullptr};
        return &noExpr;
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_SERVICE);
}

TEST(CoverageKernel, RejectsIncompleteCodeCoverageServicesBeforeExecution) {
    auto api = *kirima_get_kernel_api();
    const kirima_service_requirement required{23, 1};
    kirima_module_table module{};
    module.descriptor_version = KIRIMA_MODULE_DESCRIPTOR;
    module.table_bytes = sizeof(module);
    module.abi_major = KIRIMA_ABI_MAJOR;
    module.identity.layout_revision = KIRIMA_MODEL_LAYOUT_64_V1;
    module.service_count = 1;
    module.services = &required;
    auto validate = [&] {
        return kirima_validate_module(&api, &module, &module.identity, nullptr, 0);
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_OK);
    api.query_service = [](uint32_t, uint32_t) -> const void* {
        static constexpr kirima_code_coverage_api_v1 shortTable{
            sizeof(uint32_t), [](kirima_context*, uint32_t) { return KIRIMA_DONE; }};
        return &shortTable;
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_SERVICE);
    api.query_service = [](uint32_t, uint32_t) -> const void* {
        static constexpr kirima_code_coverage_api_v1 noHit{sizeof(kirima_code_coverage_api_v1),
                                                           nullptr};
        return &noHit;
    };
    EXPECT_EQ(validate(), KIRIMA_MODULE_SERVICE);
}

}  // namespace
