// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_names.h"

#include <limits>

#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/SVInt.h"

namespace kirimasim::front {
namespace {

/// Whether the numbers of a run, and the one after them, are of 64 bits.
bool fits(std::int64_t first, std::int64_t size, std::int64_t count) {
    constexpr auto most = std::numeric_limits<std::int64_t>::max();
    return size <= (most - 1) / count && first <= most - size * count;
}

/// A known value as a signed number of 64 bits, if it is one.
std::optional<std::int64_t> number(const slang::SVInt& value) {
    if (value.hasUnknown() || (!value.isSigned() && value.getActiveBits() > 63)) return {};
    return value.as<std::int64_t>();
}

}  // namespace

std::string coverageValueText(const slang::ast::Type& type, const slang::SVInt& value) {
    if (const auto* enumeration = type.getCanonicalType().as_if<slang::ast::EnumType>())
        for (const auto& member : enumeration->values())
            if (exactlyEqual(member.getValue().integer(), value)) return std::string(member.name);
    if (value.hasUnknown()) return value.toString(slang::LiteralBase::Binary, true);
    return value.toString(slang::LiteralBase::Decimal, false);
}

CoverageBinName coverageValueName(std::string_view name, const slang::ast::Type& type,
                                  const slang::SVInt& low, const slang::SVInt& high) {
    std::string text(name);
    const auto first = number(low), last = number(high);
    if (first && last && !type.isEnum()) {
        // The width between them may take 64 bits itself.
        const auto width = static_cast<std::uint64_t>(*last) - static_cast<std::uint64_t>(*first);
        if (width < std::uint64_t{1} << 62 && fits(*first, static_cast<std::int64_t>(width) + 1, 1))
            return {std::move(text), std::pair{*first, *last}};
    }
    text += "[" + coverageValueText(type, low);
    if (!exactlyEqual(low, high)) text += ":" + coverageValueText(type, high);
    return {text + "]"};
}

CoverageBinName coverageIndexName(std::string_view name, std::uint64_t index) {
    const auto n = static_cast<std::int64_t>(index);
    return {std::string(name), std::pair{n, n}};
}

std::vector<CoverageNameRun> coverageNameRuns(const std::vector<CoverageBinName>& names) {
    std::vector<CoverageNameRun> runs;
    for (const auto& [text, numbers] : names) {
        if (!numbers) {
            runs.push_back({text});
            continue;
        }
        const auto [low, high] = *numbers;
        const auto size = high - low + 1;
        if (!runs.empty()) {
            auto& run = runs.back();
            if (run.count && run.text == text && run.size == size &&
                fits(run.first, size, std::int64_t{run.count} + 1) &&
                low == run.first + size * run.count) {
                ++run.count;
                continue;
            }
        }
        runs.push_back({text, 1, low, size});
    }
    return runs;
}

}  // namespace kirimasim::front
