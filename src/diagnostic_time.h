// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace kirimasim::time {
struct UnitName {
    std::string_view name;
    int exponent;
};
inline constexpr std::array<UnitName, 6> kUnits{{
    {"s", 0},
    {"ms", -3},
    {"us", -6},
    {"ns", -9},
    {"ps", -12},
    {"fs", -15},
}};

inline std::string diagnosticTime(std::uint64_t ticks, int precision) {
    std::string text = std::to_string(ticks);
    for (const auto& unit : kUnits) {
        if (precision < unit.exponent) continue;
        if (ticks != 0) text.append(static_cast<std::size_t>(precision - unit.exponent), '0');
        text.append(unit.name);
        return text;
    }
    text.push_back('?');
    return text;
}

}  // namespace kirimasim::time
