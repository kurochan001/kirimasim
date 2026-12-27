// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace slang {
class SVInt;
namespace ast {
class Type;
}
}  // namespace slang

namespace kirimasim::front {

/// The name of a bin (IEEE 1800-2023 19.5.1 to 19.5.3): `text`, or `text[n]`
/// or `text[low:high]` with numbers, which a record of the covergroup holds
/// as runs.
struct CoverageBinName {
    std::string text;
    std::optional<std::pair<std::int64_t, std::int64_t>> numbers{};
};

/// A value of a coverpoint as the names of its bins write it: the constant
/// that an enumeration has for it, a decimal number, or the bits when some of
/// them are unknown.
std::string coverageValueText(const slang::ast::Type& type, const slang::SVInt& value);
/// The bin of `name` for the values from `low` to `high`.
CoverageBinName coverageValueName(std::string_view name, const slang::ast::Type& type,
                                  const slang::SVInt& low, const slang::SVInt& high);
/// Element `index` of an array of bins of a fixed size.
CoverageBinName coverageIndexName(std::string_view name, std::uint64_t index);

/// Successive names that differ in their numbers alone: `count` names from
/// the number `first` on, each with `size` of them, or, with a count of 0,
/// the text alone.
struct CoverageNameRun {
    std::string text;
    std::uint32_t count = 0;
    std::int64_t first = 0, size = 1;
};
std::vector<CoverageNameRun> coverageNameRuns(const std::vector<CoverageBinName>& names);

}  // namespace kirimasim::front
