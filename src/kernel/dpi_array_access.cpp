// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_array.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

using kirimasim::kernel::DpiOpenArray;

void* DpiOpenArray::data() noexcept {
    try {
        return std::visit([](auto& buffer) -> void* { return buffer.data(); }, storage_);
    } catch (const std::bad_variant_access&) {
        return nullptr;
    }
}

namespace {
DpiOpenArray* array(svOpenArrayHandle h) noexcept { return static_cast<DpiOpenArray*>(h); }
const kirimasim::kernel::DpiRange* bounds(svOpenArrayHandle h, int dim) noexcept {
    return h ? array(h)->range(dim) : nullptr;
}
template <typename... Index> void* at(svOpenArrayHandle h, Index... index) noexcept {
    return h ? array(h)->element(std::array<int, sizeof...(Index)>{index...}) : nullptr;
}
void* variadic(svOpenArrayHandle h, int first, std::va_list& rest) noexcept {
    return h ? array(h)->element(first, rest) : nullptr;
}
void copyVector(svOpenArrayHandle h, char code, void* dest, const void* source) noexcept {
    if (h && array(h)->code() == code && dest && source)
        std::memmove(dest, source, array(h)->elementBytes());
}
svScalar getScalar(svOpenArrayHandle h, char code, const void* ptr) noexcept {
    return h && array(h)->code() == code && ptr ? *static_cast<const svScalar*>(ptr) : sv_0;
}
void putScalar(svOpenArrayHandle h, char code, void* ptr, svScalar value) noexcept {
    if (h && array(h)->code() == code && ptr) *static_cast<svScalar*>(ptr) = value;
}

// H.11.5 and H.14.2 share normalized indexing. A legacy reference
// can point into a byte buffer. Access each plane by representation
// so neither alignment nor the C struct spelling affects a selection.
static_assert(sizeof(svBitVec32) == 4 && sizeof(svLogicVec32) == 8);
static_assert(sizeof(svLogicVecVal) == 8 && offsetof(svLogicVecVal, bval) == 4 &&
              offsetof(svLogicVec32, d) == 4);

std::uint32_t readWord(const void* buffer, std::size_t index) noexcept {
    std::uint32_t word;
    std::memcpy(&word, static_cast<const std::byte*>(buffer) + index * sizeof(word), sizeof(word));
    return word;
}
void writeWord(void* buffer, std::size_t index, std::uint32_t value) noexcept {
    std::memcpy(static_cast<std::byte*>(buffer) + index * sizeof(value), &value, sizeof(value));
}

// width is in [1,32]. A selection uses at most two successive words
// of each plane. At a word boundary never touch the next word.
struct Selection {
    std::size_t word;
    unsigned offset;
    std::uint64_t mask;
    bool crosses;

    Selection(std::size_t start, unsigned width) noexcept
        : word(start / 32), offset(start % 32), mask((std::uint64_t{1} << width) - 1),
          crosses(offset + width > 32) {}

    std::uint32_t get(const void* buffer, unsigned stride, unsigned plane) const noexcept {
        const auto at = word * stride + plane;
        std::uint64_t pair = readWord(buffer, at);
        if (crosses) pair |= std::uint64_t{readWord(buffer, at + stride)} << 32;
        return static_cast<std::uint32_t>((pair >> offset) & mask);
    }
    void put(void* buffer, unsigned stride, unsigned plane, std::uint32_t value) const noexcept {
        const auto at = word * stride + plane;
        const auto bits = (value & mask) << offset;
        const auto field = mask << offset;
        const auto update = [&](std::size_t pos, unsigned shift) {
            const auto keep = ~static_cast<std::uint32_t>(field >> shift);
            writeWord(buffer, pos,
                      (keep ? readWord(buffer, pos) & keep : 0U) |
                          static_cast<std::uint32_t>(bits >> shift));
        };
        update(at, 0);
        if (crosses) update(at + stride, 32);
    }
};

bool validPart(int index, int width) noexcept { return index >= 0 && width >= 1 && width <= 32; }
void getPart(void* result, const void* source, int index, int width, unsigned stride) noexcept {
    if (!source || !result || !validPart(index, width)) return;
    const Selection part(static_cast<unsigned>(index), static_cast<unsigned>(width));
    // H.11.5. A get is a write to the low bits of the caller's word.
    const Selection low(0, static_cast<unsigned>(width));
    for (unsigned plane = 0; plane < stride; ++plane)
        low.put(result, stride, plane, part.get(source, stride, plane));
}
void putPart(void* dest, const void* value, int index, int width, unsigned stride) noexcept {
    if (!dest || !validPart(index, width)) return;
    const Selection part(static_cast<unsigned>(index), static_cast<unsigned>(width));
    for (unsigned plane = 0; plane < stride; ++plane)
        part.put(dest, stride, plane, readWord(value, plane));
}
svScalar getSelect(const void* source, int index, unsigned stride) noexcept {
    if (!source || index < 0) return sv_0;
    const Selection bit(static_cast<unsigned>(index), 1);
    unsigned code = bit.get(source, stride, 0);
    if (stride == 2) code |= bit.get(source, stride, 1) << 1;
    return static_cast<svScalar>(code);
}
void putSelect(void* dest, int index, svScalar code, unsigned stride) noexcept {
    if (!dest || index < 0) return;
    const Selection bit(static_cast<unsigned>(index), 1);
    for (unsigned plane = 0; plane < stride; ++plane)
        bit.put(dest, stride, plane, code >> plane);
}
int packedBytes(int width, unsigned stride) noexcept {
    if (width <= 0) return 0;
    return static_cast<int>(SV_CANONICAL_SIZE(static_cast<unsigned>(width)) * stride * 4);
}
void copyPacked(void* dest, const void* source, int width, unsigned stride) noexcept {
    if (!source || !dest || width <= 0) return;
    const auto bytes = static_cast<std::size_t>(packedBytes(width, stride));
    std::memmove(dest, source, bytes);
    const auto top = static_cast<unsigned>(width) % 32;
    if (top == 0) return;
    const auto mask = (std::uint32_t{1} << top) - 1;
    for (std::size_t i = bytes / 4 - stride; i < bytes / 4; ++i)
        writeWord(dest, i, readWord(dest, i) & mask);
}
}  // namespace

extern "C" svBit svGetBitselBit(const svBitVecVal* source, int index) {
    return getSelect(source, index, 1);
}

extern "C" void svPutBitselBit(svBitVecVal* dest, int index, svBit value) {
    putSelect(dest, index, value, 1);
}

extern "C" void svGetPartselBit(svBitVecVal* result, const svBitVecVal* source, int index,
                                int width) {
    getPart(result, source, index, width, 1);
}

extern "C" void svPutPartselBit(svBitVecVal* dest, svBitVecVal value, int index, int width) {
    putPart(dest, &value, index, width, 1);
}

extern "C" svBit svGetSelectBit(const svBitPackedArrRef source, int index) {
    return getSelect(source, index, 1);
}

extern "C" void svPutSelectBit(svBitPackedArrRef dest, int index, svBit value) {
    putSelect(dest, index, value, 1);
}

extern "C" void svGetPartSelectBit(svBitVec32* result, const svBitPackedArrRef source, int index,
                                   int width) {
    getPart(result, source, index, width, 1);
}

extern "C" void svPutPartSelectBit(svBitPackedArrRef dest, svBitVec32 value, int index, int width) {
    putPart(dest, &value, index, width, 1);
}

extern "C" int svSizeOfBitPackedArr(int width) { return packedBytes(width, 1); }

extern "C" void svGetBitVec32(svBitVec32* dest, const svBitPackedArrRef source, int width) {
    copyPacked(dest, source, width, 1);
}

extern "C" void svPutBitVec32(svBitPackedArrRef dest, const svBitVec32* source, int width) {
    copyPacked(dest, source, width, 1);
}

extern "C" void svGetBitArrElemVec32(svBitVec32* result, const svOpenArrayHandle h, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* element = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'B', result, element);
}

extern "C" void svGetBitArrElem1Vec32(svBitVec32* result, const svOpenArrayHandle h, int i) {
    copyVector(h, 'B', result, at(h, i));
}

extern "C" void svGetBitArrElem2Vec32(svBitVec32* result, const svOpenArrayHandle h, int i, int j) {
    copyVector(h, 'B', result, at(h, i, j));
}

extern "C" void svGetBitArrElem3Vec32(svBitVec32* result, const svOpenArrayHandle h, int i, int j,
                                      int k) {
    copyVector(h, 'B', result, at(h, i, j, k));
}

extern "C" void svPutBitArrElemVec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                     ...) {
    std::va_list indices;
    va_start(indices, i);
    void* element = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'B', element, source);
}

extern "C" void svPutBitArrElem1Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i) {
    copyVector(h, 'B', at(h, i), source);
}

extern "C" void svPutBitArrElem2Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                      int j) {
    copyVector(h, 'B', at(h, i, j), source);
}

extern "C" void svPutBitArrElem3Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                      int j, int k) {
    copyVector(h, 'B', at(h, i, j, k), source);
}

extern "C" svLogic svGetBitselLogic(const svLogicVecVal* source, int index) {
    return getSelect(source, index, 2);
}

extern "C" void svPutBitselLogic(svLogicVecVal* dest, int index, svLogic value) {
    putSelect(dest, index, value, 2);
}

extern "C" void svGetPartselLogic(svLogicVecVal* result, const svLogicVecVal* source, int index,
                                  int width) {
    getPart(result, source, index, width, 2);
}

extern "C" void svPutPartselLogic(svLogicVecVal* dest, svLogicVecVal value, int index, int width) {
    putPart(dest, &value, index, width, 2);
}

extern "C" svLogic svGetSelectLogic(const svLogicPackedArrRef source, int index) {
    return getSelect(source, index, 2);
}

extern "C" void svPutSelectLogic(svLogicPackedArrRef dest, int index, svLogic value) {
    putSelect(dest, index, value, 2);
}

extern "C" void svGetPartSelectLogic(svLogicVec32* result, const svLogicPackedArrRef source,
                                     int index, int width) {
    getPart(result, source, index, width, 2);
}

extern "C" void svPutPartSelectLogic(svLogicPackedArrRef dest, svLogicVec32 value, int index,
                                     int width) {
    putPart(dest, &value, index, width, 2);
}

extern "C" int svSizeOfLogicPackedArr(int width) { return packedBytes(width, 2); }

extern "C" void svGetLogicVec32(svLogicVec32* dest, const svLogicPackedArrRef source, int width) {
    copyPacked(dest, source, width, 2);
}

extern "C" void svPutLogicVec32(svLogicPackedArrRef dest, const svLogicVec32* source, int width) {
    copyPacked(dest, source, width, 2);
}

extern "C" void svGetLogicArrElemVec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                       ...) {
    std::va_list indices;
    va_start(indices, i);
    void* element = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'L', result, element);
}

extern "C" void svGetLogicArrElem1Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i) {
    copyVector(h, 'L', result, at(h, i));
}

extern "C" void svGetLogicArrElem2Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                        int j) {
    copyVector(h, 'L', result, at(h, i, j));
}

extern "C" void svGetLogicArrElem3Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                        int j, int k) {
    copyVector(h, 'L', result, at(h, i, j, k));
}

extern "C" void svPutLogicArrElemVec32(const svOpenArrayHandle h, const svLogicVec32* source, int i,
                                       ...) {
    std::va_list indices;
    va_start(indices, i);
    void* element = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'L', element, source);
}

extern "C" void svPutLogicArrElem1Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                        int i) {
    copyVector(h, 'L', at(h, i), source);
}

extern "C" void svPutLogicArrElem2Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                        int i, int j) {
    copyVector(h, 'L', at(h, i, j), source);
}

extern "C" void svPutLogicArrElem3Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                        int i, int j, int k) {
    copyVector(h, 'L', at(h, i, j, k), source);
}

extern "C" svBitVec32 svGetBits(const svBitPackedArrRef source, int index, int width) {
    svBitVec32 value = 0;
    getPart(&value, source, index, width, 1);
    return value;
}

extern "C" svBitVec32 svGet32Bits(const svBitPackedArrRef source, int index) {
    return svGetBits(source, index, 32);
}

extern "C" uint64_t svGet64Bits(const svBitPackedArrRef source, int index) {
    if (!source || index < 0) return 0;
    const auto start = static_cast<std::size_t>(index);
    const auto lo = Selection(start, 32).get(source, 1, 0);
    const auto hi = Selection(start + 32, 32).get(source, 1, 0);
    return (std::uint64_t{hi} << 32) | lo;
}

extern "C" int svLeft(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? r->left : 0;
}

extern "C" int svRight(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? r->right : 0;
}

extern "C" int svLow(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? std::min(r->left, r->right) : 0;
}

extern "C" int svHigh(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? std::max(r->left, r->right) : 0;
}

extern "C" int svIncrement(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? (r->left >= r->right ? 1 : -1) : 0;
}

extern "C" int svSize(const svOpenArrayHandle h, int dimension) {
    const auto* r = bounds(h, dimension);
    return r ? static_cast<int>(std::int64_t{std::max(r->left, r->right)} -
                                std::min(r->left, r->right) + 1)
             : 0;
}

extern "C" int svDimensions(const svOpenArrayHandle h) { return h ? array(h)->rank() : 0; }

extern "C" int svSizeOfArray(const svOpenArrayHandle h) { return h ? array(h)->byteSize() : 0; }

extern "C" void* svGetArrayPtr(const svOpenArrayHandle h) { return h ? array(h)->data() : nullptr; }

extern "C" void* svGetArrElemPtr(const svOpenArrayHandle h, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    return ptr;
}

extern "C" void* svGetArrElemPtr1(const svOpenArrayHandle h, int i) { return at(h, i); }

extern "C" void* svGetArrElemPtr2(const svOpenArrayHandle h, int i, int j) { return at(h, i, j); }

extern "C" void* svGetArrElemPtr3(const svOpenArrayHandle h, int i, int j, int k) {
    return at(h, i, j, k);
}

extern "C" svBit svGetBitArrElem(const svOpenArrayHandle h, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    return getScalar(h, 'b', ptr);
}

extern "C" svBit svGetBitArrElem1(const svOpenArrayHandle h, int i) {
    return getScalar(h, 'b', at(h, i));
}

extern "C" svBit svGetBitArrElem2(const svOpenArrayHandle h, int i, int j) {
    return getScalar(h, 'b', at(h, i, j));
}

extern "C" svBit svGetBitArrElem3(const svOpenArrayHandle h, int i, int j, int k) {
    return getScalar(h, 'b', at(h, i, j, k));
}

extern "C" void svPutBitArrElem(const svOpenArrayHandle h, svBit value, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    putScalar(h, 'b', ptr, value);
}

extern "C" void svPutBitArrElem1(const svOpenArrayHandle h, svBit value, int i) {
    putScalar(h, 'b', at(h, i), value);
}

extern "C" void svPutBitArrElem2(const svOpenArrayHandle h, svBit value, int i, int j) {
    putScalar(h, 'b', at(h, i, j), value);
}

extern "C" void svPutBitArrElem3(const svOpenArrayHandle h, svBit value, int i, int j, int k) {
    putScalar(h, 'b', at(h, i, j, k), value);
}

extern "C" void svGetBitArrElemVecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'B', dest, ptr);
}

extern "C" void svGetBitArrElem1VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i) {
    copyVector(h, 'B', dest, at(h, i));
}

extern "C" void svGetBitArrElem2VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, int j) {
    copyVector(h, 'B', dest, at(h, i, j));
}

extern "C" void svGetBitArrElem3VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, int j,
                                       int k) {
    copyVector(h, 'B', dest, at(h, i, j, k));
}

extern "C" void svPutBitArrElemVecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i,
                                      ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'B', ptr, source);
}

extern "C" void svPutBitArrElem1VecVal(const svOpenArrayHandle h, const svBitVecVal* source,
                                       int i) {
    copyVector(h, 'B', at(h, i), source);
}

extern "C" void svPutBitArrElem2VecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i,
                                       int j) {
    copyVector(h, 'B', at(h, i, j), source);
}

extern "C" void svPutBitArrElem3VecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i,
                                       int j, int k) {
    copyVector(h, 'B', at(h, i, j, k), source);
}

extern "C" svLogic svGetLogicArrElem(const svOpenArrayHandle h, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    return getScalar(h, 'l', ptr);
}

extern "C" svLogic svGetLogicArrElem1(const svOpenArrayHandle h, int i) {
    return getScalar(h, 'l', at(h, i));
}

extern "C" svLogic svGetLogicArrElem2(const svOpenArrayHandle h, int i, int j) {
    return getScalar(h, 'l', at(h, i, j));
}

extern "C" svLogic svGetLogicArrElem3(const svOpenArrayHandle h, int i, int j, int k) {
    return getScalar(h, 'l', at(h, i, j, k));
}

extern "C" void svPutLogicArrElem(const svOpenArrayHandle h, svLogic value, int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    putScalar(h, 'l', ptr, value);
}

extern "C" void svPutLogicArrElem1(const svOpenArrayHandle h, svLogic value, int i) {
    putScalar(h, 'l', at(h, i), value);
}

extern "C" void svPutLogicArrElem2(const svOpenArrayHandle h, svLogic value, int i, int j) {
    putScalar(h, 'l', at(h, i, j), value);
}

extern "C" void svPutLogicArrElem3(const svOpenArrayHandle h, svLogic value, int i, int j, int k) {
    putScalar(h, 'l', at(h, i, j, k), value);
}

extern "C" void svGetLogicArrElemVecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                        ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'L', dest, ptr);
}

extern "C" void svGetLogicArrElem1VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i) {
    copyVector(h, 'L', dest, at(h, i));
}

extern "C" void svGetLogicArrElem2VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                         int j) {
    copyVector(h, 'L', dest, at(h, i, j));
}

extern "C" void svGetLogicArrElem3VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                         int j, int k) {
    copyVector(h, 'L', dest, at(h, i, j, k));
}

extern "C" void svPutLogicArrElemVecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                        int i, ...) {
    std::va_list indices;
    va_start(indices, i);
    void* ptr = variadic(h, i, indices);
    va_end(indices);
    copyVector(h, 'L', ptr, source);
}

extern "C" void svPutLogicArrElem1VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                         int i) {
    copyVector(h, 'L', at(h, i), source);
}

extern "C" void svPutLogicArrElem2VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                         int i, int j) {
    copyVector(h, 'L', at(h, i, j), source);
}

extern "C" void svPutLogicArrElem3VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                         int i, int j, int k) {
    copyVector(h, 'L', at(h, i, j, k), source);
}
