// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/kernel/c_vector.h"
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace kirimasim::kernel {
namespace {
// Point at the low bytes of an SV word in the host's native byte order.
// The C object has exactly this many bytes even for signed integers or reals.
std::byte* scalarBytes(std::uint64_t& word, std::size_t size) {
    static_assert(std::endian::native == std::endian::little ||
                  std::endian::native == std::endian::big);
    auto bytes = std::as_writable_bytes(std::span{&word, 1});
    return std::endian::native == std::endian::little ? bytes.data()
                                                      : bytes.data() + bytes.size() - size;
}
}  // namespace

std::size_t dpiObjectBytes(char code, std::uint32_t width) noexcept {
    switch (code) {
        case 'b':
        case 'l': return sizeof(svScalar);
        case 'c':
        case 'C': return sizeof(char);
        case 'h':
        case 'H': return sizeof(short);
        case 'i':
        case 'I': return sizeof(int);
        case 'j':
        case 'J': return sizeof(long long);
        case 'f': return sizeof(float);
        case 'd': return sizeof(double);
        case 's': return sizeof(const char*);
        case 'p': return sizeof(void*);
        case 'B': return sizeof(svBitVecVal) * SV_PACKED_DATA_NELEMS(std::size_t{width});
        case 'L': return sizeof(svLogicVecVal) * SV_PACKED_DATA_NELEMS(std::size_t{width});
        default: return 0;
    }
}

std::size_t dpiObjectAlignment(char code) noexcept {
    switch (code) {
        case 'b':
        case 'l': return alignof(svScalar);
        case 'c':
        case 'C': return alignof(char);
        case 'h':
        case 'H': return alignof(short);
        case 'i':
        case 'I': return alignof(int);
        case 'j':
        case 'J': return alignof(long long);
        case 'f': return alignof(float);
        case 'd': return alignof(double);
        case 's': return alignof(const char*);
        case 'p': return alignof(void*);
        case 'B': return alignof(svBitVecVal);
        case 'L': return alignof(svLogicVecVal);
        default: return 0;
    }
}

void writeDpiObject(char code, std::uint32_t width, std::span<const W4> words,
                    std::byte* object) noexcept {
    const auto bytes = dpiObjectBytes(code, width);
    if (code == 'B') {
        toCVector<svBitVecVal>(
            words, width, {reinterpret_cast<svBitVecVal*>(object), bytes / sizeof(svBitVecVal)});
    } else if (code == 'L') {
        toCVector<svLogicVecVal>(
            words, width,
            {reinterpret_cast<svLogicVecVal*>(object), bytes / sizeof(svLogicVecVal)});
    } else {
        auto bits = code == 'l' ? (words[0].a & 1) | ((words[0].b & 1) << 1) : words[0].a;
        std::memcpy(object, scalarBytes(bits, bytes), bytes);
    }
}

void readDpiObject(char code, std::uint32_t width, const std::byte* object,
                   std::span<W4> words) noexcept {
    const auto bytes = dpiObjectBytes(code, width);
    if (code == 'B') {
        fromCVector<svBitVecVal>(
            {reinterpret_cast<const svBitVecVal*>(object), bytes / sizeof(svBitVecVal)}, width,
            words);
    } else if (code == 'L') {
        fromCVector<svLogicVecVal>(
            {reinterpret_cast<const svLogicVecVal*>(object), bytes / sizeof(svLogicVecVal)}, width,
            words);
    } else {
        std::uint64_t bits = 0;
        std::memcpy(scalarBytes(bits, bytes), object, bytes);
        if (code == 'l')
            words[0] = {bits & 1, (bits >> 1) & 1};
        else
            words[0] = {code == 'b' ? bits & 1 : bits, 0};
    }
}

DpiOpenArray::DpiOpenArray(char element, std::uint32_t width, std::vector<DpiRange> ranges)
    : code_(element), ranges_(std::move(ranges)), stride_(dpiObjectBytes(element, width)) {
    if (!width || width > std::numeric_limits<int>::max())
        throw std::length_error("invalid DPI array shape");
    packed_.left = static_cast<int>(width - 1);
    allocate();
}
DpiOpenArray::DpiOpenArray(std::size_t elementBytes, std::vector<DpiRange> ranges)
    : ranges_(std::move(ranges)), stride_(elementBytes) {
    allocate();
}
void DpiOpenArray::allocate() {
    if (!stride_) throw std::invalid_argument("invalid DPI array element");
    if (ranges_.size() > std::numeric_limits<int>::max())
        throw std::length_error("invalid DPI array shape");
    std::size_t bytes = stride_;
    for (const auto r : ranges_) {
        if (r.dynamic && (r.left != 0 || r.right < -1 || ranges_.size() != 1))
            throw std::length_error("invalid dynamic DPI array shape");
        const auto n = r.size();
        if (n > std::numeric_limits<int>::max() ||
            (n && bytes > std::numeric_limits<std::size_t>::max() / n))
            throw std::length_error("DPI array size overflow");
        bytes *= n;
    }
    storage_.resize(bytes);
}
const DpiRange* DpiOpenArray::range(int dimension) const noexcept {
    if (dimension == 0) return code_ ? &packed_ : nullptr;
    return dimension > 0 && dimension <= rank() ? &ranges_[dimension - 1] : nullptr;
}
int DpiOpenArray::byteSize() const noexcept {
    return storage_.size() <= std::numeric_limits<int>::max() ? static_cast<int>(storage_.size())
                                                              : 0;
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
    if (ranges_.empty()) return nullptr;  // Such a call names one dimension at least.
    return locate([&](std::size_t d) { return d == 0 ? first : va_arg(rest, int); });
}
}  // namespace kirimasim::kernel
