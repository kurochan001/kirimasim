// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

namespace kirimasim::sir {
/// An array operand always names the frame holding the copy for this
/// invocation. The C ABI of a sized formal takes the data pointer (H.7.6).
constexpr bool isFixedDpiArray(char code) { return code == 'r' || code == 'w' || code == 'u'; }

constexpr bool isDpiArray(char code) {
    return code == 'I' || code == 'O' || code == 'M' || isFixedDpiArray(code);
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
