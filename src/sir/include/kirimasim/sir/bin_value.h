// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "kirimasim/sir/coverage_bins.h"

namespace kirimasim::sir {
/// A four-state integer of any width: a value that a construction gives the
/// bounds of a bin. Each 64 bits are a word of `a` and one of `b`, as those
/// of a constant (Constant::aWords).
struct BinValue {
    std::uint32_t width = 0;
    bool isSigned = false;
    std::vector<std::uint64_t> a, b;

    /// The words of a value, whose bits above the width are ignored.
    static BinValue of(std::uint32_t width, bool isSigned, std::vector<std::uint64_t> a,
                       std::vector<std::uint64_t> b);
};

template <> struct BinInteger<BinValue> {
    using I = BinValue;
    static std::uint32_t width(const I& v) { return v.width; }
    static bool isSigned(const I& v) { return v.isSigned; }
    static bool hasUnknown(const I& v);
    static BinBit bit(const I& v, std::uint32_t i);
    static void setBit(I& v, std::uint32_t i, BinBit bit);
    static I make(std::uint32_t width, bool isSigned, std::uint64_t n);
    static I filled(std::uint32_t width, bool isSigned, BinBit bit);
    static I resized(const I& v, std::uint32_t width, bool sign);
    static I withSign(I v, bool isSigned) {
        v.isSigned = isSigned;
        return v;
    }
    static bool same(const I& x, const I& y) { return x.a == y.a && x.b == y.b; }
    static bool less(const I& x, const I& y);
    static I next(I v);
    static I previous(I v);
    static std::uint64_t word(const I& v) { return v.a.front(); }
    static std::string text(const I& v);
};
}  // namespace kirimasim::sir
