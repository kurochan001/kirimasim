// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_real.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace kirimasim::front {
namespace {
using slang::SVInt;

/// A number as a bin's name writes it. 15 digits hold every bound that a
/// source gives in as many, and leave out what the division of a range adds:
/// two intervals are the same when their names are.
std::string realText(double value) {
    char digits[32];
    std::snprintf(digits, sizeof digits, "%.15g", value == 0 ? 0.0 : value);
    std::string text = digits;
    if (text.find_first_not_of("-0123456789") == std::string::npos) text += ".0";
    return text;
}

std::int64_t placeOf(double value) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    const auto magnitude = static_cast<std::int64_t>(bits & (~std::uint64_t{0} >> 1));
    return bits >> 63 ? -magnitude : magnitude;
}

CoverageRange places(std::int64_t low, std::int64_t high) {
    const auto of = [](std::int64_t place) {
        return SVInt(64, static_cast<std::uint64_t>(place), true);
    };
    return {of(low), of(high)};
}
}  // namespace

SVInt realPlace(double value) {
    return SVInt(64, static_cast<std::uint64_t>(placeOf(value)), true);
}

double realAt(const SVInt& place) {
    const auto n = place.as<std::int64_t>().value_or(0);
    const auto magnitude = std::bit_cast<double>(static_cast<std::uint64_t>(n < 0 ? -n : n));
    return n < 0 ? -magnitude : magnitude;
}

RealCoverageMember realValueMember(double value) {
    const auto at = placeOf(value);
    return {places(at, at), realText(value)};
}

std::optional<std::vector<RealCoverageMember>> realIntervals(RealBound low, RealBound high,
                                                             double width, std::size_t limit) {
    constexpr double infinity = std::numeric_limits<double>::infinity();
    const auto from = low.value_or(-infinity), to = high.value_or(infinity);
    std::vector<RealCoverageMember> out;
    // A range whose left bound is the greater is empty (11.4.13).
    if (!(from <= to)) return out;
    const auto text = [](const RealBound& bound) {
        return bound ? realText(*bound) : std::string("$");
    };
    std::size_t count = 1;
    if (low && high && to - from > width) {
        // A size that is a whole number of intervals but for the rounding of
        // its bounds has that number of them, as [0.75:0.80] has 5 of 0.01.
        const auto ratio = (to - from) / width, whole = std::round(ratio);
        const auto parts = std::abs(ratio - whole) <= whole * 1e-9 ? whole : std::ceil(ratio);
        if (!(parts <= static_cast<double>(limit))) return std::nullopt;
        count = static_cast<std::size_t>(parts);
    }
    auto start = from;
    for (std::size_t i = 1; i < count; ++i) {
        const auto end = from + static_cast<double>(i) * width;
        out.push_back({places(placeOf(start), placeOf(end) - 1),
                       realText(start) + ":" + realText(end) + ")"});
        start = end;
    }
    out.push_back({places(placeOf(start), placeOf(to)),
                   (count == 1 ? text(low) : realText(start)) + ":" + text(high)});
    return out;
}

std::optional<std::pair<slang::ConstantValue, slang::ConstantValue>>
toleranceBounds(const slang::ConstantValue& a, const slang::ConstantValue& b, bool relative) {
    const auto known = [](const slang::ConstantValue& v) {
        return v && !(v.isInteger() && v.integer().hasUnknown());
    };
    if (!known(a) || !known(b)) return {};
    const auto number = [](const slang::ConstantValue& v) -> double {
        return v.convertToReal().real();
    };
    if (!a.isInteger()) {
        const auto center = number(a);
        const auto part = relative ? center * number(b) / 100.0 : number(b);
        auto low = center - part, high = center + part;
        if (low > high) std::swap(low, high);
        return std::pair{slang::ConstantValue(slang::real_t(low)),
                         slang::ConstantValue(slang::real_t(high))};
    }
    // The tolerance in the type of a, truncated if it is real.
    const auto& center = a.integer();
    const auto width = center.getBitWidth();
    const bool sign = center.isSigned();
    const auto part = relative
                          ? SVInt::fromDouble(width, number(a) * number(b) / 100.0, sign, false)
                      : b.isInteger() ? b.convertToInt(width, sign, false).integer()
                                      : SVInt::fromDouble(width, number(b), sign, false);
    auto low = center - part, high = center + part;
    if (bool(low > high)) std::swap(low, high);
    return std::pair{slang::ConstantValue(std::move(low)), slang::ConstantValue(std::move(high))};
}
}  // namespace kirimasim::front
