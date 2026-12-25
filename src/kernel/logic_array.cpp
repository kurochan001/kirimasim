// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/logic_array.h"

namespace kirimasim::kernel {

std::optional<LogicArray> logicArrayOf(std::string_view name) {
    LogicArray out;
    const auto at = name.find('$');
    if (at == std::string_view::npos) return std::nullopt;
    auto logic = name.substr(0, at);
    const auto format = name.substr(at + 1);
    out.plane = format == "plane";
    if (!out.plane && format != "array") return std::nullopt;
    out.inverted = logic.starts_with('n');
    if (out.inverted) logic.remove_prefix(1);
    out.conjunction = logic == "and";
    if (!out.conjunction && logic != "or") return std::nullopt;
    return out;
}

W4 logicArrayTerm(LogicArray array, std::span<const W4> word, std::span<const W4> terms,
                  std::uint32_t width) noexcept {
    // The literals of the word that are 1, 0 and x. One that is not taken,
    // the 0 of the array format and the z of the plane format, is none.
    std::uint64_t ones = 0, zeros = 0, unknown = 0;
    for (std::size_t i = 0; i * 64 < width; ++i) {
        const auto left = width - static_cast<std::uint32_t>(i * 64);
        const auto mask = left < 64 ? (std::uint64_t{1} << left) - 1 : ~std::uint64_t{0};
        const auto m = word[i], v = terms[i];
        const auto in1 = v.a & ~v.b, in0 = ~v.a & ~v.b;
        const auto m1 = m.a & ~m.b, m0 = ~m.a & ~m.b;
        if (array.plane) {
            ones |= ((m1 & in1) | (m0 & in0)) & mask;
            zeros |= ((m1 & in0) | (m0 & in1)) & mask;
            unknown |= (((m1 | m0) & v.b) | (m.a & m.b)) & mask;
        } else {
            // An x or z may be a 1 or a 0: it is known only where the input
            // changes nothing either way.
            ones |= m1 & in1 & mask;
            zeros |= m1 & in0 & mask;
            unknown |= ((m1 & v.b) | (m.b & ~(array.conjunction ? in1 : in0))) & mask;
        }
    }
    const auto deciding = array.conjunction ? zeros : ones;
    if (deciding == 0 && unknown != 0) return {1, 1};
    return {((deciding != 0) == array.conjunction) == array.inverted ? 1U : 0U, 0};
}

}  // namespace kirimasim::kernel
