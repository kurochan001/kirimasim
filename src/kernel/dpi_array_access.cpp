// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_array.h"
#include <algorithm>
#include <array>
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
}  // namespace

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
