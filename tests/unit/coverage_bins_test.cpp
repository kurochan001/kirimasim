// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The rules of the bins of a coverpoint (IEEE 1800-2023 19.5) over both types
// of integers that use them: those of slang, which the front end has, and
// BinValue, which a construction has. On small types each rule is compared
// with a count of all values.

#include "kirimasim/sir/coverage_bins.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "coverage_ranges.h"
#include "kirimasim/sir/bin_value.h"

namespace kirimasim::sir {
namespace {
using slang::SVInt;

SVInt slangOf(const BinValue& v) {
    using N = BinInteger<SVInt>;
    auto out = N::filled(v.width, v.isSigned, BinBit::Zero);
    for (std::uint32_t i = 0; i < v.width; ++i)
        N::setBit(out, i, BinInteger<BinValue>::bit(v, i));
    return out;
}
std::string bitsOf(const auto& v) {
    using N = BinInteger<std::remove_cvref_t<decltype(v)>>;
    std::string out;
    for (std::uint32_t i = N::width(v); i-- > 0;)
        out += "01xz"[static_cast<int>(N::bit(v, i))];
    return out + (N::isSigned(v) ? "s" : "u");
}

BinValue randomValue(std::mt19937_64& rng, std::uint32_t width, bool isSigned, bool unknown) {
    std::vector<std::uint64_t> a, b;
    // Often all ones or zeros in a word, where carries and signs matter.
    const auto word = [&] {
        const auto kind = rng() % 4;
        return kind == 0 ? 0 : kind == 1 ? ~std::uint64_t{0} : rng();
    };
    for (std::uint32_t i = 0; i < width; i += 64) {
        a.push_back(word());
        b.push_back(unknown ? word() & word() : 0);
    }
    return BinValue::of(width, isSigned, a, b);
}

TEST(CoverageBins, ValuesOfAConstructionBehaveAsThoseOfTheFrontEnd) {
    using R = BinInteger<BinValue>;
    using F = BinInteger<SVInt>;
    // NOLINTNEXTLINE(bugprone-random-generator-seed): the same cases every time
    std::mt19937_64 rng(1);
    for (const std::uint32_t width : {1U, 7U, 63U, 64U, 65U, 128U, 200U})
        for (int round = 0; round < 60; ++round) {
            const bool isSigned = (rng() & 1) != 0, unknown = round % 3 == 0;
            const auto x = randomValue(rng, width, isSigned, unknown);
            const auto y = randomValue(rng, width, isSigned, unknown);
            const auto sx = slangOf(x), sy = slangOf(y);
            SCOPED_TRACE(bitsOf(x) + " " + bitsOf(y));
            EXPECT_EQ(bitsOf(x), bitsOf(sx));
            EXPECT_EQ(R::hasUnknown(x), F::hasUnknown(sx));
            EXPECT_EQ(R::same(x, y), F::same(sx, sy));
            EXPECT_TRUE(R::same(x, x));
            EXPECT_EQ(R::text(x), F::text(sx));
            for (const std::uint32_t to : {1U, 8U, 64U, 66U, 130U, 202U})
                for (const bool sign : {false, true})
                    EXPECT_EQ(bitsOf(R::resized(x, to, sign)), bitsOf(F::resized(sx, to, sign)))
                        << to << sign;
            if (R::hasUnknown(x) || R::hasUnknown(y)) continue;
            EXPECT_EQ(R::less(x, y), F::less(sx, sy));
            EXPECT_EQ(R::word(x), F::word(sx));
            EXPECT_EQ(bitsOf(R::next(x)), bitsOf(F::next(sx)));
            EXPECT_EQ(bitsOf(R::previous(x)), bitsOf(F::previous(sx)));
        }
    for (const auto bit : {BinBit::Zero, BinBit::One, BinBit::X, BinBit::Z})
        EXPECT_EQ(bitsOf(R::filled(70, true, bit)), bitsOf(F::filled(70, true, bit)));
    EXPECT_EQ(bitsOf(R::make(5, false, 0xff)), bitsOf(F::make(5, false, 0xff)));
}

template <class I> struct Small {
    using N = BinInteger<I>;
    using Range = BinRange<I>;
    static constexpr std::uint32_t kWidth = 4;

    static I number(int n, bool isSigned, std::uint32_t width = kWidth) {
        return N::make(width, isSigned, static_cast<std::uint64_t>(static_cast<std::int64_t>(n)));
    }
    static I pattern(const std::string& bits, bool isSigned) {
        auto v = N::filled(static_cast<std::uint32_t>(bits.size()), isSigned, BinBit::Zero);
        for (std::uint32_t i = 0; i < bits.size(); ++i) {
            const char c = bits[bits.size() - 1 - i];
            N::setBit(v, i,
                      c == '1'   ? BinBit::One
                      : c == 'x' ? BinBit::X
                      : c == 'z' ? BinBit::Z
                                 : BinBit::Zero);
        }
        return v;
    }
    static int low(bool isSigned) { return isSigned ? -8 : 0; }
    static int high(bool isSigned) { return isSigned ? 7 : 15; }
    /// The values of the type that the ranges hold, counted one by one.
    static std::set<int> values(std::span<const Range> ranges, bool isSigned) {
        std::set<int> out;
        for (int n = low(isSigned); n <= high(isSigned); ++n) {
            const auto v = number(n, isSigned);
            for (const auto& r : ranges) {
                bool in = !r.exact;
                if (r.wildcard)
                    for (std::uint32_t i = 0; i < kWidth; ++i)
                        in = in &&
                             (N::bit(r.low, i) >= BinBit::X || N::bit(r.low, i) == N::bit(v, i));
                else if (in)
                    in = !N::less(v, r.low) && !N::less(r.high, v);
                if (in) out.insert(n);
            }
        }
        return out;
    }
    static std::vector<Range> randomRanges(std::mt19937_64& rng, bool isSigned) {
        std::vector<Range> out;
        for (auto n = rng() % 4; n-- > 0;) {
            if (rng() % 3 == 0) {
                std::string bits;
                for (std::uint32_t i = 0; i < kWidth; ++i)
                    bits += "01x"[rng() % 3];
                const auto v = pattern(bits, isSigned);
                out.push_back({v, v, N::hasUnknown(v)});
                continue;
            }
            int a = low(isSigned) + static_cast<int>(rng() % 16),
                b = low(isSigned) + static_cast<int>(rng() % 16);
            if (a > b) std::swap(a, b);
            out.push_back({number(a, isSigned), number(b, isSigned)});
        }
        return out;
    }
};
// Not typed tests of gtest: it frees the names of the types itself, and the
// headers of slang give this file another allocator.

template <class I> void setsOfRangesAreThoseOfTheirValues() {
    using S = Small<I>;
    using Range = BinRange<I>;
    // NOLINTNEXTLINE(bugprone-random-generator-seed): the same cases every time
    std::mt19937_64 rng(2);
    struct Bin {
        std::vector<Range> ranges;
    };
    for (int round = 0; round < 400; ++round) {
        const bool isSigned = (round & 1) != 0;
        const auto x = S::randomRanges(rng, isSigned), y = S::randomRanges(rng, isSigned);
        const auto a = S::values(x, isSigned), b = S::values(y, isSigned);
        std::set<int> both, without;
        std::ranges::set_intersection(a, b, std::inserter(both, both.end()));
        std::ranges::set_difference(a, b, std::inserter(without, without.end()));
        EXPECT_EQ(binRangesMeet<I>(x, y), !both.empty());
        EXPECT_EQ(S::values(mergeBinRanges<I>(x), isSigned), a);
        std::vector<Bin> bins{{x}};
        excludeBinValues<I>(bins, y);
        if (without.empty() && !y.empty()) {
            EXPECT_TRUE(bins.empty());
        } else if (!bins.empty()) {
            EXPECT_EQ(S::values(bins[0].ranges, isSigned), without);
        }
        const auto distinct = distinctBinValues<I>(x, 16);
        ASSERT_TRUE(distinct);
        std::vector<std::string> given, expected;
        for (const auto& v : *distinct)
            given.push_back(BinInteger<I>::text(v));
        for (const int n : a)
            expected.push_back(std::to_string(n));
        EXPECT_EQ(given, expected);
        const auto others = otherBinValues<I>(x, 4, isSigned, 16);
        ASSERT_TRUE(others);
        EXPECT_EQ(others->size(), 16 - a.size());
        for (const auto& v : *others)
            EXPECT_FALSE(a.contains(std::stoi(BinInteger<I>::text(v))));
    }
    const std::vector<Range> all{{S::number(0, false), S::number(15, false)}};
    EXPECT_FALSE(distinctBinValues<I>(all, 15));
    EXPECT_FALSE(otherBinValues<I>(std::span<const Range>{}, 4, false, 15));
}
TEST(CoverageBins, SetsOfRangesAreThoseOfTheirValues) {
    setsOfRangesAreThoseOfTheirValues<SVInt>();
    setsOfRangesAreThoseOfTheirValues<BinValue>();
}

// 19.5.7: a value takes part when the point's type holds it, and == between
// the value and the cast one is true.
template <class I> void aPointTakesTheValuesThatItsTypeHolds() {
    using S = Small<I>;
    using N = BinInteger<I>;
    for (const bool pointSigned : {false, true})
        for (const bool own : {false, true})
            for (int n = own ? -32 : 0; n < (own ? 32 : 64); ++n) {
                const auto b = S::number(n, own, 6);
                const auto got = resolveBinValue<I>(b, 4, pointSigned, true);
                // An unsigned value is compared with the bits of the cast.
                bool holds = pointSigned ? (own ? n >= -8 && n <= 7 : n <= 15) : n >= 0 && n <= 15;
                EXPECT_EQ(got.has_value(), holds) << pointSigned << own << n;
                if (got) {
                    EXPECT_EQ(N::text(*got),
                              std::to_string(pointSigned && !own && n > 7 ? n - 16 : n));
                }
                for (int m = n; m < (own ? 32 : 64); m += 5) {
                    bool narrowed = false;
                    const auto range =
                        resolveBinRange<I>(b, S::number(m, own, 6), 4, pointSigned, narrowed);
                    const int least = std::max(n, S::low(pointSigned)),
                              most = std::min(m, S::high(pointSigned));
                    ASSERT_EQ(range.has_value(), least <= most) << n << " " << m;
                    EXPECT_EQ(narrowed, least != n || most != m);
                    if (!range) continue;
                    EXPECT_EQ(N::text(range->low), std::to_string(least));
                    EXPECT_EQ(N::text(range->high), std::to_string(most));
                }
            }
    bool narrowed = true;
    EXPECT_FALSE(resolveBinRange<I>(S::number(5, false), S::number(2, false), 4, false, narrowed));
    EXPECT_FALSE(narrowed);  // An empty range loses nothing (11.4.13).
    EXPECT_FALSE(
        resolveBinRange<I>(S::pattern("00x1", false), S::number(2, false), 4, false, narrowed));
    EXPECT_TRUE(narrowed);
    EXPECT_FALSE(resolveBinValue<I>(S::pattern("00x1", false), 4, false, false));
    EXPECT_TRUE(resolveBinValue<I>(S::pattern("00x1", false), 4, false, true));
}
TEST(CoverageBins, APointTakesTheValuesThatItsTypeHolds) {
    aPointTakesTheValuesThatItsTypeHolds<SVInt>();
    aPointTakesTheValuesThatItsTypeHolds<BinValue>();
}

template <class I> std::vector<std::string> described(const std::vector<LaidOutBin<I>>& bins) {
    using N = BinInteger<I>;
    std::vector<std::string> out;
    for (const auto& bin : bins) {
        auto text = bin.name.text;
        if (bin.name.numbers) {
            text += "[" + std::to_string(bin.name.numbers->first);
            if (bin.name.numbers->first != bin.name.numbers->second)
                text += ":" + std::to_string(bin.name.numbers->second);
            text += "]";
        }
        text += " =";
        for (const auto& r : bin.ranges)
            text += " " + N::text(r.low) + (N::same(r.low, r.high) ? "" : ":" + N::text(r.high));
        out.push_back(text);
    }
    return out;
}

template <class I> void declarationsBecomeBins() {
    using S = Small<I>;
    using Declared = DeclaredBins<I>;
    using Layout = BinLayout<I>;
    using Role = typename Declared::Role;
    using Form = typename Declared::Form;
    using Strings = std::vector<std::string>;
    using None = std::vector<LaidOutBin<I>>;
    const auto n = [&](int v) { return S::number(v, false); };
    const auto one = [&](int v) { return BinRange<I>{n(v), n(v)}; };
    BinType<I> type{4, false, true};
    const std::vector<BinRange<I>> list{one(3), {n(5), n(7)}, one(3)};
    std::vector<Declared> declared{
        {"a", Role::Counted, Form::One, 0, list},
        {"each", Role::Counted, Form::Each, 0, list},
        {"two", Role::Counted, Form::Shared, 2, list},
        {"many", Role::Counted, Form::Shared, 9, {one(1), one(2)}},
        {"none", Role::Counted, Form::Each, 0, {}},
        {"i", Role::Ignored, Form::One, 0, {one(6)}},
        {"bad", Role::Illegal, Form::One, 0, {one(15)}},
        {"nothing", Role::Illegal, Form::One, 0, {}},
    };
    auto laid = layOutBins<I>(type, declared, false);
    ASSERT_EQ(laid.error, Layout::Error::None);
    EXPECT_EQ(described(laid.bins),
              (Strings{"a = 3 5:7 3", "each[3] = 3", "each[5] = 5", "each[6] = 6", "each[7] = 7",
                       "two[0] = 3 5", "two[1] = 6 7 3", "many[0] = 1", "many[1] = 2"}));
    EXPECT_EQ(described(laid.illegal), (Strings{"bad = 15"}));
    EXPECT_EQ(laid.illegal[0].declaration, 6U);
    excludeBinValues<I>(laid.bins, laid.excluded);
    EXPECT_EQ(described(laid.bins),
              (Strings{"a = 3 5 7 3", "each[3] = 3", "each[5] = 5", "each[7] = 7", "two[0] = 3 5",
                       "two[1] = 7 3", "many[0] = 1", "many[1] = 2"}));
    EXPECT_EQ(described(layOutDefaultBins<I>(type, "d", 0, laid.declared).value_or(None{})),
              (Strings{"d[0] = 0", "d[4] = 4", "d[8] = 8", "d[9] = 9", "d[10] = 10", "d[11] = 11",
                       "d[12] = 12", "d[13] = 13", "d[14] = 14"}));
    EXPECT_EQ(described(layOutDefaultBins<I>(type, "d", 2, laid.declared).value_or(None{})),
              (Strings{"d[0] = 0 4 8:9", "d[1] = 10:14"}));

    // The names of an enumeration, and of a value with x or z bits.
    type.enumeration = true;
    type.constants = {{n(3), "RED"}};
    const auto unknown = S::pattern("0x1z", false);
    declared = {
        {"e", Role::Counted, Form::Each, 0, {one(3), one(4), {unknown, unknown, false, true}}}};
    laid = layOutBins<I>(type, declared, false);
    EXPECT_EQ(described(laid.bins), (Strings{"e[RED] = 3", "e[4] = 4", "e[4'b0x1z] = 4'b0x1z"}));
    EXPECT_EQ(laid.declared.size(), 2U);  // Default bins hold known values only.

    // A with clause before the values are shared out, and after (19.7.1).
    declared = {{"w", Role::Counted, Form::Shared, 2, {{n(0), n(5)}}}};
    declared[0].with = {{n(0), n(1), n(2), n(3), n(4), n(5)},
                        {true, false, true, false, true, false}};
    EXPECT_EQ(described(layOutBins<I>(type, declared, false).bins),
              (Strings{"w[0] = 0", "w[1] = 2 4"}));
    EXPECT_EQ(described(layOutBins<I>(type, declared, true).bins),
              (Strings{"w[0] = 0 2", "w[1] = 4"}));

    declared = {{"a", Role::Counted, Form::One, 0, list},
                {"z", Role::Counted, Form::Shared, 0, list}};
    laid = layOutBins<I>(type, declared, false);
    EXPECT_EQ(laid.error, Layout::Error::NoBins);
    EXPECT_EQ(laid.at, 1U);
    BinType<I> wide{32, false, true};
    declared = {{"b",
                 Role::Counted,
                 Form::Each,
                 0,
                 {{S::number(0, false, 32), S::number(65536, false, 32)}}}};
    EXPECT_EQ(layOutBins<I>(wide, declared, false).error, Layout::Error::TooMany);
    declared[0].ranges[0].low = S::number(1, false, 32);
    EXPECT_EQ(layOutBins<I>(wide, declared, false).bins.size(), kLargestBinArray);
    EXPECT_FALSE(layOutDefaultBins<I>(wide, "d", 0, {}));
}
TEST(CoverageBins, DeclarationsBecomeBins) {
    declarationsBecomeBins<SVInt>();
    declarationsBecomeBins<BinValue>();
}

// 19.5.2, 19.5.5 to 19.5.7: the bins of transitions as `name = set*repetition
// => ...`, with the sets in brackets.
template <class I> std::vector<std::string> described(const TransitionLayout<I>& laid) {
    using N = BinInteger<I>;
    std::vector<std::string> out;
    for (const auto& bin : laid.bins) {
        auto text = bin.name.text + " =";
        for (const auto& steps : bin.alternatives) {
            text += " (";
            for (const auto& step : steps) {
                if (!text.ends_with('(')) text += " => ";
                for (const auto& r : laid.sets[step.set])
                    text += "{" + N::text(r.low) +
                            (N::same(r.low, r.high) ? "" : ":" + N::text(r.high)) + "}";
                if (step.kind != 0 || step.max != 1)
                    text += std::string{"*>="[step.kind]} + std::to_string(step.min) + ":" +
                            std::to_string(step.max);
            }
            text += ")";
        }
        out.push_back(text);
    }
    return out;
}

template <class I> void declarationsBecomeTransitions() {
    using S = Small<I>;
    using Declared = DeclaredTransitions<I>;
    using Layout = TransitionLayout<I>;
    using Role = typename DeclaredBins<I>::Role;
    using Strings = std::vector<std::string>;
    const auto n = [&](int v) { return S::number(v, false); };
    const auto one = [&](int v) { return BinRange<I>{n(v), n(v)}; };
    const BinRange<I> some{n(1), n(3)};
    const BinType<I> type{4, false, false};
    std::vector<Declared> declared{
        {"a", Role::Counted, false, {{{{one(1)}}, {{one(2), one(4)}, 1, 2, 3}}, {{{one(2)}, 2}}}},
        {"b", Role::Counted, true, {{{{some, one(2)}}, {{one(7)}, 0, 1, 2}}}},
        // An item without values takes its alternative away.
        {"c", Role::Counted, false, {{{{}}, {{one(1)}}}, {{{one(5)}}, {{one(1)}}}}},
        {"none", Role::Counted, true, {{{{one(1)}}, {{}}}}},
    };
    auto laid = layOutTransitions<I>(type, declared);
    ASSERT_EQ(laid.error, Layout::Error::None);
    EXPECT_EQ(described(laid),
              (Strings{"a = ({1} => {2}{4}>2:3) ({2}=1:1)", "b[1=>7] = ({1} => {7})",
                       "b[1=>7=>7] = ({1} => {7} => {7})", "b[2=>7] = ({2} => {7})",
                       "b[2=>7=>7] = ({2} => {7} => {7})", "b[3=>7] = ({3} => {7})",
                       "b[3=>7=>7] = ({3} => {7} => {7})", "c = ({5} => {1})"}));
    EXPECT_EQ(laid.declared, (std::vector<std::uint32_t>{0, 1, 2}));
    EXPECT_EQ(laid.sets.size(), 6U);  // 1; 2 and 4; 2; 3; 7; 5.
    EXPECT_EQ(laid.setOwners, (std::vector<std::uint32_t>{0, 0, 0, 1, 1, 2}));

    // What holds an excluded transition goes, but nothing of the excluded ones.
    declared.push_back({"i", Role::Ignored, false, {{{{one(7)}}, {{one(7)}}}}});
    declared.push_back({"bad", Role::Illegal, true, {{{{one(2)}}, {{some, one(7)}}}}});
    EXPECT_EQ(described(layOutTransitions<I>(type, declared)),
              (Strings{"a = ({1} => {2}{4}>2:3) ({2}=1:1)", "b[1=>7] = ({1} => {7})",
                       "b[3=>7] = ({3} => {7})", "c = ({5} => {1})", "i = ({7} => {7})",
                       "bad = ({2} => {1:3}{7})"}));

    // 16 values three times in a row are 4,096 bins, five times too many.
    declared = {{"d", Role::Counted, true, {{{{{n(0), n(15)}}, 0, 3, 3}}}}};
    EXPECT_EQ(layOutTransitions<I>(type, declared).bins.size(), 4096U);
    declared.push_back({"e", Role::Counted, true, {{{{{n(0), n(15)}}, 0, 5, 5}}}});
    laid = layOutTransitions<I>(type, declared);
    EXPECT_EQ(laid.error, Layout::Error::TooMany);
    EXPECT_EQ(laid.at, 1U);
    // Patterns of a wide point have too many values to look at each.
    const auto pattern = S::pattern(std::string(31, '0') + "x", false);
    const BinType<I> wide{32, false, false};
    const auto five = S::number(5, false, 32);
    declared = {{"w", Role::Counted, false, {{{{{pattern, pattern, true}}}, {{{five, five}}}}}},
                {"i", Role::Ignored, false, {{{{{five, five}}}, {{{five, five}}}}}}};
    laid = layOutTransitions<I>(wide, declared);
    EXPECT_EQ(laid.error, Layout::Error::States);
    EXPECT_EQ(laid.at, 0U);
}
TEST(CoverageBins, DeclarationsBecomeTransitions) {
    declarationsBecomeTransitions<SVInt>();
    declarationsBecomeTransitions<BinValue>();
}
}  // namespace
}  // namespace kirimasim::sir
