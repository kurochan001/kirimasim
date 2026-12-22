// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/kernel/c_vector.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace kirimasim::kernel {
namespace {
// Point at the low bytes of an SV word in the host's native byte order.
// The C element has exactly this many bytes even for signed integers or reals.
std::byte* scalarBytes(std::uint64_t& word, std::size_t size) {
    static_assert(std::endian::native == std::endian::little ||
                  std::endian::native == std::endian::big);
    auto bytes = std::as_writable_bytes(std::span{&word, 1});
    return std::endian::native == std::endian::little ? bytes.data()
                                                      : bytes.data() + bytes.size() - size;
}
}  // namespace
DpiOpenArray::DpiOpenArray(char element, std::uint32_t width, std::vector<DpiRange> ranges)
    : code_(element), packed_{0, 0}, ranges_(std::move(ranges)) {
    if (!width || width > std::numeric_limits<int>::max() || ranges_.empty() ||
        ranges_.size() > std::numeric_limits<int>::max())
        throw std::length_error("invalid DPI array shape");
    packed_.left = static_cast<int>(width - 1);
    std::size_t count = 1;
    for (const auto r : ranges_) {
        if (r.dynamic && (r.left != 0 || r.right < -1 || ranges_.size() != 1))
            throw std::length_error("invalid dynamic DPI array shape");
        const auto n = r.size();
        if (n > std::numeric_limits<int>::max() ||
            (n && count > std::numeric_limits<std::size_t>::max() / n))
            throw std::length_error("DPI array size overflow");
        count *= n;
    }
    const auto allocate = [&]<class T>(std::size_t words = 1) {
        stride_ = sizeof(T) * words;
        if (count > std::numeric_limits<std::size_t>::max() / stride_)
            throw std::length_error("DPI array storage overflow");
        bytes_ = count * stride_;
        storage_.emplace<std::vector<T>>(count * words);
    };
    switch (code_) {
        case 'b':
        case 'l':
        case 'c':
        case 'C': allocate.operator()<std::uint8_t>(); break;
        case 'h':
        case 'H': allocate.operator()<std::uint16_t>(); break;
        case 'i':
        case 'I': allocate.operator()<std::uint32_t>(); break;
        case 'j':
        case 'J': allocate.operator()<std::uint64_t>(); break;
        case 'f': allocate.operator()<float>(); break;
        case 'd': allocate.operator()<double>(); break;
        case 'B': allocate.operator()<svBitVecVal>(SV_PACKED_DATA_NELEMS(width)); break;
        case 'L': allocate.operator()<svLogicVecVal>(SV_PACKED_DATA_NELEMS(width)); break;
        default: throw std::invalid_argument("invalid DPI array element");
    }
}
const DpiRange* DpiOpenArray::range(int dimension) const noexcept {
    if (dimension == 0) return &packed_;
    return dimension > 0 && dimension <= rank() ? &ranges_[dimension - 1] : nullptr;
}
int DpiOpenArray::byteSize() const noexcept {
    return bytes_ <= std::numeric_limits<int>::max() ? static_cast<int>(bytes_) : 0;
}
template <class Next> void* DpiOpenArray::locate(Next next) noexcept {
    std::size_t offset = 0;
    for (std::size_t d = 0; d < ranges_.size(); ++d) {
        const auto r = ranges_[d];
        const int low = r.low(), i = next(d);
        if (i < low || i > r.high()) return nullptr;
        offset = offset * r.size() + static_cast<std::size_t>(std::int64_t{i} - low);
    }
    return static_cast<std::byte*>(data()) + stride_ * offset;
}
void* DpiOpenArray::element(std::span<const int> indices) noexcept {
    if (indices.size() != ranges_.size()) return nullptr;
    return locate([&](std::size_t d) { return indices[d]; });
}
void* DpiOpenArray::element(int first, std::va_list& rest) noexcept {
    return locate([&](std::size_t d) { return d == 0 ? first : va_arg(rest, int); });
}
std::byte* DpiOpenArray::fromSVIndex(std::size_t index) {
    if (index >= bytes_ / stride_) throw std::out_of_range("DPI array element");
    std::size_t offset = 0, scale = 1;
    for (auto it = ranges_.rbegin(); it != ranges_.rend(); ++it) {
        const auto n = it->size(), digit = index % n;
        offset += scale * (it->left <= it->right ? digit : n - 1 - digit);
        scale *= n;
        index /= n;
    }
    return static_cast<std::byte*>(data()) + stride_ * offset;
}
void DpiOpenArray::setFromSV(std::size_t svIndex, std::span<const W4> words) {
    auto* dest = fromSVIndex(svIndex);
    const auto width = static_cast<std::uint32_t>(packed_.left + 1);
    if (code_ == 'B') {
        toCVector<svBitVecVal>(
            words, width, {reinterpret_cast<svBitVecVal*>(dest), stride_ / sizeof(svBitVecVal)});
    } else if (code_ == 'L') {
        toCVector<svLogicVecVal>(
            words, width,
            {reinterpret_cast<svLogicVecVal*>(dest), stride_ / sizeof(svLogicVecVal)});
    } else {
        auto bits = code_ == 'l' ? (words[0].a & 1) | ((words[0].b & 1) << 1) : words[0].a;
        std::memcpy(dest, scalarBytes(bits, stride_), stride_);
    }
}
void DpiOpenArray::getForSV(std::size_t svIndex, std::span<W4> words) {
    const auto* source = fromSVIndex(svIndex);
    const auto width = static_cast<std::uint32_t>(packed_.left + 1);
    if (code_ == 'B') {
        fromCVector<svBitVecVal>(
            {reinterpret_cast<const svBitVecVal*>(source), stride_ / sizeof(svBitVecVal)}, width,
            words);
    } else if (code_ == 'L') {
        fromCVector<svLogicVecVal>(
            {reinterpret_cast<const svLogicVecVal*>(source), stride_ / sizeof(svLogicVecVal)},
            width, words);
    } else {
        std::uint64_t bits = 0;
        std::memcpy(scalarBytes(bits, stride_), source, stride_);
        if (code_ == 'l')
            words[0] = {bits & 1, (bits >> 1) & 1};
        else
            words[0] = {code_ == 'b' ? bits & 1 : bits, 0};
    }
}
}  // namespace kirimasim::kernel
