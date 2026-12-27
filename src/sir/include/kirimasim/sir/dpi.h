// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

namespace kirimasim::sir {
/// Both the SIR verifier and the early export adapter require C linkage names.
inline bool validDpiLinkageName(std::string_view name) {
    const auto letter = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    };
    return !name.empty() && letter(name.front()) &&
           std::ranges::all_of(name, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

/// One formal of a signature (SIR_SPEC.md, "DPI-C scalar function calls").
struct DpiFormal {
    char direction = 0;
    std::string_view type;  ///< A type code, or the members of a structure in parentheses.
    bool structure() const { return type.front() == '('; }
    /// The code of a type that is no structure.
    char code() const { return structure() ? '\0' : type.front(); }
    /// The operands of the formal, one for each value in its type.
    std::size_t operands() const {
        return type.size() - static_cast<std::size_t>(std::ranges::count_if(
                                 type, [](char c) { return c == '(' || c == ')' || c == '['; }));
    }
};

/// A value inside a formal, which has an operand of its own: the innermost
/// members of a structure in declaration order, or the whole formal.
struct DpiLeaf {
    char code = 0;
    std::uint32_t members = 0;  ///< Dimensions of the member arrays around it.
    std::uint32_t shared = 0;   ///< How many of these are around the value before it too.
};

/// The formals after the code of the result, or nothing for text of another form.
std::optional<std::vector<DpiFormal>> dpiFormals(std::string_view signature);
/// The operands of all formals, one for each of their values.
std::size_t dpiOperandCount(const std::vector<DpiFormal>& formals);
/// The values of the type of a formal, in the order of their operands.
std::vector<DpiLeaf> dpiLeaves(std::string_view type);

/// A packed element whose width the actual gives (35.5.6.1) is as one of a
/// declared width in every other respect.
constexpr bool isUnsizedPacked(char code) { return code == 'P' || code == 'Q'; }
constexpr char dpiValueCode(char code) { return code == 'P' ? 'B' : code == 'Q' ? 'L' : code; }

/// An array operand always names the frame holding the copy for this
/// invocation. The C ABI of a sized formal takes the data pointer (H.7.6).
constexpr bool isFixedDpiArray(char code) { return code == 'r' || code == 'w' || code == 'u'; }

constexpr bool isDpiArray(char code) {
    return code == 'I' || code == 'O' || code == 'M' || isFixedDpiArray(code);
}

/// Whether each value of a formal has a frame variable as its operand: that
/// of an array or a structure always, and any that C can write.
constexpr bool usesDpiFrames(const DpiFormal& formal) {
    return formal.direction != 'i' || formal.structure();
}

/// The type of one element of a variable that a formal takes. A sized array
/// always has frame dimensions. For an open formal, a scalar container frame
/// describes one run-time dimension for input or inout. A dynamic array or
/// queue cannot supply an open output (7.7). Members of a structure, and a
/// vector for a formal without another dimension than an unsized packed one,
/// may have no dimensions.
inline Type dpiArrayElement(const Design& d, const FrameVar& frame, const DpiFormal& formal) {
    const auto type = frame.type;
    if (!frame.dims.empty() || formal.structure() ||
        (isUnsizedPacked(formal.code()) && isIntegral(type)))
        return type;
    const char direction = formal.direction;
    if (direction == 'O' || isFixedDpiArray(direction) ||
        (type.kind != TypeKind::DynArray && type.kind != TypeKind::Queue) ||
        type.detail.index() >= d.types.size())
        return voidType();
    const auto& row = d.types[type.detail.index()];
    const auto kind =
        type.kind == TypeKind::DynArray ? TypeEntryKind::DynArray : TypeEntryKind::Queue;
    if (row.kind != kind || row.fixedRow || isContainer(row.value)) return voidType();
    return row.value;
}

/// The same copy rules apply to open and fixed arrays.
constexpr char dpiDirection(char code) {
    switch (code) {
        case 'I':
        case 'r': return 'i';
        case 'O':
        case 'w': return 'o';
        case 'M':
        case 'u': return 'm';
        default: return code;
    }
}
}  // namespace kirimasim::sir
