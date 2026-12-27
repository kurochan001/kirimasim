// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "kirimasim/sir/coverage_bins.h"
#include "slang/numeric/SVInt.h"

namespace slang::ast {
class Expression;
class Symbol;
}  // namespace slang::ast

namespace kirimasim::sir {
/// The integers of slang, for the rules of bins.
template <> struct BinInteger<slang::SVInt> {
    using I = slang::SVInt;
    static std::uint32_t width(const I& v) { return v.getBitWidth(); }
    static bool isSigned(const I& v) { return v.isSigned(); }
    static bool hasUnknown(const I& v) { return v.hasUnknown(); }
    static BinBit bit(const I& v, std::uint32_t i) {
        const auto b = v[static_cast<std::int32_t>(i)];
        if (b.isUnknown()) return b.value == slang::logic_t::z.value ? BinBit::Z : BinBit::X;
        return bool(b) ? BinBit::One : BinBit::Zero;
    }
    static void setBit(I& v, std::uint32_t i, BinBit bit) {
        const auto at = static_cast<std::int32_t>(i);
        const auto b = bit == BinBit::X   ? slang::logic_t::x
                       : bit == BinBit::Z ? slang::logic_t::z
                                          : slang::logic_t(bit == BinBit::One);
        v.set(at, at, I(b));
    }
    static I make(std::uint32_t width, bool isSigned, std::uint64_t n) {
        return I(width, n, isSigned);
    }
    static I filled(std::uint32_t width, bool isSigned, BinBit bit) {
        if (bit == BinBit::X) return I::createFillX(width, isSigned);
        if (bit == BinBit::Z) return I::createFillZ(width, isSigned);
        I v(width, 0, isSigned);
        if (bit == BinBit::One) v.setAllOnes();
        return v;
    }
    static I resized(const I& v, std::uint32_t width, bool sign) {
        if (v.getBitWidth() > width) return v.trunc(width);
        if (v.getBitWidth() < width) return v.extend(width, sign);
        return v;
    }
    static I withSign(I v, bool isSigned) {
        v.setSigned(isSigned);
        return v;
    }
    static bool same(const I& x, const I& y) { return exactlyEqual(x, y); }
    static bool less(const I& x, const I& y) { return bool(x < y); }
    static I next(I v) { return std::move(++v); }
    static I previous(I v) { return std::move(--v); }
    static std::uint64_t word(const I& v) { return *v.getRawPtr(); }
    static std::string text(const I& v) {
        return v.hasUnknown() ? v.toString(slang::LiteralBase::Binary, true)
                              : v.toString(slang::LiteralBase::Decimal, false);
    }
};
}  // namespace kirimasim::sir

namespace kirimasim::front {
using CoverageRange = sir::BinRange<slang::SVInt>;
using CoverageBinName = sir::BinName;
using CoverageBinType = sir::BinType<slang::SVInt>;

/// A value bin of a coverpoint and its `iff` guard, if it has one.
struct CoverageBin {
    std::vector<CoverageRange> ranges;
    const slang::ast::Expression* guard = nullptr;
    /// The bins declaration, which binsof can name (19.6.1); none for
    /// automatic bins.
    const slang::ast::Symbol* symbol = nullptr;
    CoverageBinName name{};
};
}  // namespace kirimasim::front
