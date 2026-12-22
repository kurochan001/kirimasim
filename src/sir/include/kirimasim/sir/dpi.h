// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"

#include <algorithm>
#include <string_view>

namespace kirimasim::sir {
/// Both the SIR verifier and the early export adapter require C linkage names.
inline bool validDpiLinkageName(std::string_view name) {
    const auto letter = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    };
    return !name.empty() && letter(name.front()) &&
           std::ranges::all_of(name, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

/// An array operand always names the frame holding the copy for this
/// invocation. The C ABI of a sized formal takes the data pointer (H.7.6).
constexpr bool isFixedDpiArray(char code) { return code == 'r' || code == 'w' || code == 'u'; }

constexpr bool isDpiArray(char code) {
    return code == 'I' || code == 'O' || code == 'M' || isFixedDpiArray(code);
}

/// A sized array always has frame dimensions. For an open formal,
/// a scalar container frame describes one run-time dimension for input
/// or inout. A dynamic array or queue cannot supply an open output (7.7).
inline Type dpiArrayElement(const Design& d, const FrameVar& frame, char direction) {
    if (!frame.dims.empty()) return frame.type;
    const auto type = frame.type;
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
