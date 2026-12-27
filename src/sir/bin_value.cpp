// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/bin_value.h"

#include <algorithm>
#include <utility>

namespace kirimasim::sir {
namespace {
std::size_t wordsOf(std::uint32_t width) { return (std::size_t{width} + 63) / 64; }

/// Clears the bits above the width.
void trim(BinValue& v) {
    if (const auto used = v.width % 64; used != 0) {
        const auto mask = (std::uint64_t{1} << used) - 1;
        v.a.back() &= mask;
        v.b.back() &= mask;
    }
}
bool negative(const BinValue& v) {
    return v.isSigned && BinInteger<BinValue>::bit(v, v.width - 1) == BinBit::One;
}
}  // namespace

BinValue BinValue::of(std::uint32_t width, bool isSigned, std::vector<std::uint64_t> a,
                      std::vector<std::uint64_t> b) {
    BinValue v{width, isSigned, std::move(a), std::move(b)};
    v.a.resize(wordsOf(width));
    v.b.resize(wordsOf(width));
    trim(v);
    return v;
}

using N = BinInteger<BinValue>;

bool N::hasUnknown(const I& v) {
    return std::ranges::any_of(v.b, [](std::uint64_t w) { return w != 0; });
}
BinBit N::bit(const I& v, std::uint32_t i) {
    const auto a = (v.a[i / 64] >> (i % 64)) & 1U, b = (v.b[i / 64] >> (i % 64)) & 1U;
    if (b != 0) return a != 0 ? BinBit::X : BinBit::Z;
    return a != 0 ? BinBit::One : BinBit::Zero;
}
void N::setBit(I& v, std::uint32_t i, BinBit bit) {
    const auto one = std::uint64_t{1} << (i % 64);
    auto &a = v.a[i / 64], &b = v.b[i / 64];
    a = bit == BinBit::One || bit == BinBit::X ? a | one : a & ~one;
    b = bit >= BinBit::X ? b | one : b & ~one;
}
BinValue N::make(std::uint32_t width, bool isSigned, std::uint64_t n) {
    return I::of(width, isSigned, {n}, {});
}
BinValue N::filled(std::uint32_t width, bool isSigned, BinBit bit) {
    const auto all = [&](bool one) {
        return std::vector<std::uint64_t>(wordsOf(width), one ? ~std::uint64_t{0} : 0);
    };
    return I::of(width, isSigned, all(bit == BinBit::One || bit == BinBit::X),
                 all(bit >= BinBit::X));
}
BinValue N::resized(const I& v, std::uint32_t width, bool sign) {
    auto out = I::of(width, v.isSigned, v.a, v.b);
    if (sign && width > v.width) {
        const auto top = bit(v, v.width - 1);
        for (auto i = v.width; i < width; ++i)
            setBit(out, i, top);
    }
    return out;
}
bool N::less(const I& x, const I& y) {
    if (negative(x) != negative(y)) return negative(x);
    return std::ranges::lexicographical_compare(x.a.rbegin(), x.a.rend(), y.a.rbegin(), y.a.rend());
}
BinValue N::next(I v) {
    for (auto& w : v.a)
        if (++w != 0) break;
    trim(v);
    return v;
}
BinValue N::previous(I v) {
    for (auto& w : v.a)
        if (w-- != 0) break;
    trim(v);
    return v;
}
std::string N::text(const I& v) {
    std::string out;
    if (hasUnknown(v)) {
        for (auto i = v.width; i-- > 0;)
            out += "01xz"[static_cast<std::size_t>(bit(v, i))];
        // Of leading zeros one is left before an unknown bit, which would
        // stand for the bits above it otherwise (5.7.1).
        const auto first = out.find_first_not_of('0');
        out.erase(0, first == 0 || out[first] == '1' ? first : first - 1);
        return std::to_string(v.width) + (v.isSigned ? "'sb" : "'b") + out;
    }
    auto rest = v.a;
    const bool minus = negative(v);
    if (minus) {
        // -v is ~v + 1, whose size an unsigned number of the width holds.
        auto magnitude = v;
        for (auto& w : magnitude.a)
            w = ~w;
        trim(magnitude);
        rest = next(std::move(magnitude)).a;
    }
    // Digits by dividing by ten, 32 bits at a time.
    do {
        std::uint64_t remainder = 0;
        for (auto w = rest.size(); w-- > 0;) {
            const auto high = (remainder << 32) | (rest[w] >> 32);
            remainder = high % 10;
            const auto low = (remainder << 32) | (rest[w] & 0xffffffffU);
            remainder = low % 10;
            rest[w] = ((high / 10) << 32) | (low / 10);
        }
        out += static_cast<char>('0' + remainder);
    } while (std::ranges::any_of(rest, [](std::uint64_t w) { return w != 0; }));
    if (minus) out += '-';
    std::ranges::reverse(out);
    return out;
}
}  // namespace kirimasim::sir
