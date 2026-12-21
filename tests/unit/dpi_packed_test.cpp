// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A caller can supply the declaration prefix before including the C API.
#define DPI_PROTOTYPES
#define XXTERN DPI_EXTERN using dpi_prefix = int;
#define EETERN DPI_EXTERN
#include "svdpi.h"
#if defined(XXTERN) || defined(EETERN) || defined(DPI_PROTOTYPES) || defined(DPI_EXTERN)
#error "temporary DPI declaration macros survived inclusion"
#endif
static_assert(sizeof(dpi_prefix) == sizeof(int));

#include "kirimasim/kernel/dpi_array.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {
using kirimasim::kernel::DpiOpenArray;
using kirimasim::kernel::DpiRange;

// The reference is a string of independently addressed bits. Do not
// shift a pair of words as the packed accessors do (H.11.5, H.14.2).
constexpr unsigned width = 160;
using Plane = std::array<std::uint32_t, width / 32>;
unsigned bit(const Plane& plane, unsigned i) { return (plane[i / 32] >> (i % 32)) & 1U; }
std::uint64_t part(const Plane& data, unsigned index, unsigned n) {
    std::uint64_t result = 0;
    for (unsigned i = 0; i < n; ++i)
        result |= std::uint64_t{bit(data, index + i)} << i;
    return result;
}
Plane changed(Plane data, unsigned index, unsigned n, std::uint32_t value) {
    for (unsigned i = 0; i < n; ++i) {
        const unsigned pos = index + i;
        auto& word = data[pos / 32];
        const auto mask = std::uint32_t{1} << (pos % 32);
        if ((value >> i) & 1U)
            word |= mask;
        else
            word &= ~mask;
    }
    return data;
}
TEST(DpiPacked, EveryStartAndWidthPreservesBothPlanesAndNeighbours) {
    Plane a{0xab13cb04, 0x80647f39, 0x1abba033, 0x3302fa1c, 0xb249d10d};
    Plane b{0x24d7e6bb, 0x3b567239, 0x970bd328, 0x3a1285ff, 0x0c1b0207};
    std::array<svLogicVecVal, width / 32> logic{};
    for (unsigned word = 0; word < a.size(); ++word)
        logic[word] = {a[word], b[word]};
    for (unsigned pos = 0; pos < width; ++pos) {
        SCOPED_TRACE(pos);
        const int index = static_cast<int>(pos);
        const auto code = bit(a, pos) + 2 * bit(b, pos);
        EXPECT_EQ(svGetSelectBit(a.data(), index), bit(a, pos));
        EXPECT_EQ(svGetBitselBit(a.data(), index), bit(a, pos));
        EXPECT_EQ(svGetSelectLogic(logic.data(), index), code);
        EXPECT_EQ(svGetBitselLogic(logic.data(), index), code);
        if (pos + 32 <= width) {
            EXPECT_EQ(svGet32Bits(a.data(), index), part(a, pos, 32));
        }
        if (pos + 64 <= width) {
            EXPECT_EQ(svGet64Bits(a.data(), index), part(a, pos, 64));
        }
        for (unsigned n = 1; n <= 32 && pos + n <= width; ++n) {
            SCOPED_TRACE(n);
            const int count = static_cast<int>(n);
            const auto x = part(a, pos, n);
            const auto y = part(b, pos, n);
            EXPECT_EQ(svGetBits(a.data(), index, count), x);
            for (bool legacy : {false, true}) {
                auto words = a;
                auto pairs = logic;
                svBitVec32 bits = 0;
                const svLogicVecVal patch{0x92bc3d5f, 0xa259d732};
                if (legacy) {
                    svLogicVec32 v{};
                    svGetPartSelectBit(&bits, words.data(), index, count);
                    svGetPartSelectLogic(&v, pairs.data(), index, count);
                    EXPECT_EQ(v.c, x);
                    EXPECT_EQ(v.d, y);
                    svPutPartSelectBit(words.data(), patch.aval, index, count);
                    svPutPartSelectLogic(pairs.data(), {patch.aval, patch.bval}, index, count);
                } else {
                    svLogicVecVal v{};
                    svGetPartselBit(&bits, words.data(), index, count);
                    svGetPartselLogic(&v, pairs.data(), index, count);
                    EXPECT_EQ(v.aval, x);
                    EXPECT_EQ(v.bval, y);
                    svPutPartselBit(words.data(), patch.aval, index, count);
                    svPutPartselLogic(pairs.data(), patch, index, count);
                }
                EXPECT_EQ(bits, x);
                const auto wantA = changed(a, pos, n, patch.aval);
                const auto wantB = changed(b, pos, n, patch.bval);
                EXPECT_EQ(words, wantA);
                for (unsigned i = 0; i < words.size(); ++i) {
                    EXPECT_EQ(pairs[i].aval, wantA[i]);
                    EXPECT_EQ(pairs[i].bval, wantB[i]);
                }
            }
        }
    }
}

TEST(DpiPacked, ReadReplacesOnlyTheLowDestinationBits) {
    Plane a{0x01ab42ef, 0xfed80aa0, 0x33334444, 0x60022577, 0xb1190281};
    Plane b{0xa96f5213, 0x004433ee, 0xc7b5b2fe, 0x406000d0, 0xca003792};
    std::array<svLogicVecVal, width / 32> logic{};
    for (unsigned word = 0; word < a.size(); ++word)
        logic[word] = {a[word], b[word]};
    for (unsigned pos = 0; pos < width; ++pos) {
        SCOPED_TRACE(pos);
        const int index = static_cast<int>(pos);
        for (unsigned n = 1; n <= 32 && pos + n <= width; ++n) {
            SCOPED_TRACE(n);
            const int count = static_cast<int>(n);
            for (const auto fill : {UINT32_MAX, 0xa5bce790U, 0x5104827fU}) {
                svBitVecVal bits = fill;
                svBitVec32 oldBits = fill;
                svLogicVecVal v{fill, ~fill};
                svLogicVec32 old{fill, ~fill};
                svGetPartselBit(&bits, a.data(), index, count);
                svGetPartSelectBit(&oldBits, a.data(), index, count);
                svGetPartselLogic(&v, logic.data(), index, count);
                svGetPartSelectLogic(&old, logic.data(), index, count);
                const auto low =
                    changed({fill}, 0, n, static_cast<std::uint32_t>(part(a, pos, n)))[0];
                const auto high =
                    changed({~fill}, 0, n, static_cast<std::uint32_t>(part(b, pos, n)))[0];
                ASSERT_EQ(bits, low);
                ASSERT_EQ(oldBits, low);
                ASSERT_EQ(v.aval, low);
                ASSERT_EQ(v.bval, high);
                ASSERT_EQ(old.c, low);
                ASSERT_EQ(old.d, high);
            }
        }
    }
}

TEST(DpiPacked, OpaqueUnalignedStorageAndWholeCopies) {
    for (int n = 1; n <= 257; ++n) {
        SCOPED_TRACE(n);
        const int count = (n + 31) / 32;
        ASSERT_EQ(SV_CANONICAL_SIZE(n), static_cast<unsigned>(count));
        ASSERT_EQ(svSizeOfBitPackedArr(n), 4 * count);
        ASSERT_EQ(svSizeOfLogicPackedArr(n), 8 * count);
        std::vector<svLogicVec32> words(count, {UINT32_MAX, UINT32_MAX});
        std::vector<svBitVec32> bits(count, UINT32_MAX);
        std::vector<unsigned char> buffer(8 * count + 2, 123);
        void* data = buffer.data() + 1;
        svPutBitVec32(data, bits.data(), n);
        for (int i = 0; i < n; ++i) {
            EXPECT_EQ(svGetSelectBit(data, i), 1);
            svPutSelectBit(data, i, static_cast<svBit>(i % 2));
        }
        svGetBitVec32(bits.data(), data, n);
        for (int i = 0; i < count * 32; ++i)
            EXPECT_EQ((bits[i / 32] >> (i % 32)) & 1U, static_cast<unsigned>(i < n ? i % 2 : 0));
        EXPECT_EQ(buffer[4 * count + 1], 123);
        svPutLogicVec32(data, words.data(), n);
        for (int i = 0; i < n; ++i) {
            EXPECT_EQ(svGetSelectLogic(data, i), sv_x);
            svPutSelectLogic(data, i, static_cast<svLogic>(i % 4));
        }
        svGetLogicVec32(words.data(), data, n);
        for (int i = 0; i < count * 32; ++i) {
            auto v = words[i / 32];
            const auto code = ((v.c >> (i % 32)) & 1U) + 2 * ((v.d >> (i % 32)) & 1U);
            EXPECT_EQ(code, static_cast<unsigned>(i < n ? i % 4 : 0));
        }
        EXPECT_EQ(buffer.front(), 123);
        EXPECT_EQ(buffer.back(), 123);
    }
}

TEST(DpiPacked, WordMacrosUseTheHeaderBitNumber) {
    for (unsigned n = 0; n <= 32; ++n) {
        SCOPED_TRACE(n);
        std::uint32_t mask = 0;
        for (unsigned bitNumber = 0; bitNumber < n; ++bitNumber)
            mask |= std::uint32_t{1} << bitNumber;
        EXPECT_EQ(SV_MASK(n), mask);
        for (const std::uint32_t value : {0U, 1U, 0x55555555U, 0xaaaaaaaaU, UINT32_MAX}) {
            const auto low = value & mask;
            const auto fill = n < 32 && ((value >> n) & 1U);
            EXPECT_EQ(SV_GET_UNSIGNED_BITS(value, n), low);
            EXPECT_EQ(SV_GET_SIGNED_BITS(value, n), fill ? low | ~mask : low);
        }
    }
}

TEST(DpiPacked, InvalidRangesLeaveDestinationsAlone) {
    svBitVec32 bits = 71;
    svLogicVecVal v{22, 46};
    for (const int n : {-1, 0, 33, 64}) {
        svGetPartselBit(&bits, &bits, 0, n);
        svPutPartselLogic(&v, {1, 1}, 1, n);
        EXPECT_EQ(svGetBits(&bits, 0, n), 0U);
    }
    svGetPartselLogic(&v, nullptr, 1, 5);
    svPutBitselBit(&bits, -1, 0);
    svPutBitselLogic(&v, -1, 1);
    svPutPartSelectBit(&bits, 0, -1, 1);
    EXPECT_EQ(svGet64Bits(nullptr, 2), 0U);
    EXPECT_EQ(svGetSelectLogic(nullptr, 3), 0U);
    EXPECT_EQ(svSizeOfLogicPackedArr(-3), 0);
    EXPECT_EQ(svSizeOfBitPackedArr(0), 0);
    EXPECT_EQ(v.aval, 22U);
    EXPECT_EQ(v.bval, 46U);
    EXPECT_EQ(bits, 71U);
}

TEST(DpiPacked, LegacyOpenArraysShareTheCanonicalElement) {
    for (std::size_t rank = 1; rank <= 4; ++rank) {
        const std::vector<DpiRange> ranges(rank, {1, -1});
        DpiOpenArray bits('B', 65, ranges), logic('L', 65, ranges);
        const std::array<svBitVec32, 3> a{1, 0xc72da500, 1};
        const std::array<svLogicVec32, 3> b{{{1, 3}, {0xc72da500, 5}, {1, 0}}};
        std::array<svBitVec32, 3> x{};
        std::array<svLogicVec32, 3> y{};
        switch (rank) {
            case 1:
                svPutBitArrElem1Vec32(&bits, a.data(), 1);
                svPutLogicArrElem1Vec32(&logic, b.data(), 1);
                svGetBitArrElemVec32(x.data(), &bits, 1);
                svGetLogicArrElemVec32(y.data(), &logic, 1);
                break;
            case 2:
                svPutBitArrElem2Vec32(&bits, a.data(), 1, -1);
                svPutLogicArrElem2Vec32(&logic, b.data(), 1, -1);
                svGetBitArrElemVec32(x.data(), &bits, 1, -1);
                svGetLogicArrElemVec32(y.data(), &logic, 1, -1);
                break;
            case 3:
                svPutBitArrElem3Vec32(&bits, a.data(), 1, -1, 0);
                svPutLogicArrElem3Vec32(&logic, b.data(), 1, -1, 0);
                svGetBitArrElemVec32(x.data(), &bits, 1, -1, 0);
                svGetLogicArrElemVec32(y.data(), &logic, 1, -1, 0);
                break;
            case 4:
                svPutBitArrElemVec32(&bits, a.data(), 1, -1, 0, 1);
                svPutLogicArrElemVec32(&logic, b.data(), 1, -1, 0, 1);
                svGetBitArrElemVec32(x.data(), &bits, 1, -1, 0, 1);
                svGetLogicArrElemVec32(y.data(), &logic, 1, -1, 0, 1);
                break;
            default: FAIL();
        }
        EXPECT_EQ(x, a);
        EXPECT_EQ(std::memcmp(y.data(), b.data(), sizeof(b)), 0);
        x = {};
        y = {};
        svPutBitArrElemVec32(&bits, a.data(), -1, 0, 1, 0);
        svPutLogicArrElemVec32(&logic, b.data(), -1, 0, 1, 0);
        switch (rank) {
            case 1:
                svGetBitArrElem1Vec32(x.data(), &bits, -1);
                svGetLogicArrElem1Vec32(y.data(), &logic, -1);
                break;
            case 2:
                svGetBitArrElem2Vec32(x.data(), &bits, -1, 0);
                svGetLogicArrElem2Vec32(y.data(), &logic, -1, 0);
                break;
            case 3:
                svGetBitArrElem3Vec32(x.data(), &bits, -1, 0, 1);
                svGetLogicArrElem3Vec32(y.data(), &logic, -1, 0, 1);
                break;
            case 4:
                svGetBitArrElemVec32(x.data(), &bits, -1, 0, 1, 0);
                svGetLogicArrElemVec32(y.data(), &logic, -1, 0, 1, 0);
                break;
            default: FAIL();
        }
        EXPECT_EQ(x, a);
        EXPECT_EQ(std::memcmp(y.data(), b.data(), sizeof(b)), 0);
        const auto* cell = static_cast<const svLogicVecVal*>(svGetArrElemPtr(&logic, -1, 0, 1, 0));
        ASSERT_NE(cell, nullptr);
        EXPECT_EQ(cell[1].aval, b[1].c);
        EXPECT_EQ(cell[1].bval, b[1].d);
    }
}
}  // namespace
