// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The application can supply a declaration qualifier (Annex I).
#define DPI_EXTERN extern int dpi_qualified_declaration;
#include "svdpi.h"
#ifndef INCLUDED_SVDPI
#error "missing public inclusion guard"
#endif
#include "svdpi.h"
_Static_assert(SV_PACKED_DATA_NELEMS(0) == 0 && SV_CANONICAL_SIZE(0U) == 0, "empty");
_Static_assert(SV_PACKED_DATA_NELEMS(1) == 1 && SV_CANONICAL_SIZE(31U) == 1, "partial");
_Static_assert(SV_PACKED_DATA_NELEMS(32) == 1 && SV_CANONICAL_SIZE(33U) == 2, "carry");
_Static_assert(SV_PACKED_DATA_NELEMS(INT32_MAX) == 67108864, "maximum signed width");
_Static_assert(SV_CANONICAL_SIZE(UINT32_MAX) == 134217728U, "maximum unsigned width");
#ifdef DPI_EXTERN
#error "DPI_EXTERN survived inclusion"
#endif
_Static_assert(sizeof(dpi_qualified_declaration) == sizeof(int), "application qualifier");
_Static_assert(SV_MASK(32) == UINT32_MAX && SV_MASK(0) == 0, "mask limits");
_Static_assert(SV_GET_UNSIGNED_BITS(0xabcdeU, 8) == 0xdeU, "low byte");
_Static_assert(SV_GET_SIGNED_BITS(0x105U, 8) == 0xffffff05U, "fill from bit eight");
#include <string.h>

// Copy the input into the output, replacing its top bit. Transfer a
// different, possibly straddling, field to an initialized destination.
enum { width = 97, count = SV_CANONICAL_SIZE(width) };

void move_bits(int from, int to, int n, const svBitVecVal* x, svBitVecVal* y, svBitVecVal* z) {
    svBitVecVal field = 0;
    memcpy(y, x, count * sizeof(*x));
    svPutBitselBit(y, width - 1, svGetBitselBit(x, from));
    svGetPartselBit(&field, x, from, n);
    svPutPartselBit(z, field, to, n);
}

void move_logic(int from, int to, int n, const svLogicVecVal* x, svLogicVecVal* y,
                svLogicVecVal* z) {
    svLogicVecVal field = {0, 0};
    memcpy(y, x, count * sizeof(*x));
    svPutBitselLogic(y, width - 1, svGetBitselLogic(x, from));
    svGetPartselLogic(&field, x, from, n);
    svPutPartselLogic(z, field, to, n);
}

void old_bits(int from, int to, int n, const svBitPackedArrRef x, svBitPackedArrRef y,
              svBitPackedArrRef z) {
    svBitVec32 words[count], field = 0;
    svGetBitVec32(words, x, width);
    svPutBitVec32(y, words, width);
    svPutSelectBit(y, width - 1, svGetSelectBit(x, from));
    svGetPartSelectBit(&field, x, from, n);
    svPutPartSelectBit(z, field, to, n);
}

void old_logic(int from, int to, int n, const svLogicPackedArrRef x, svLogicPackedArrRef y,
               svLogicPackedArrRef z) {
    svLogicVec32 words[count], field = {0, 0};
    svGetLogicVec32(words, x, width);
    svPutLogicVec32(y, words, width);
    svPutSelectLogic(y, width - 1, svGetSelectLogic(x, from));
    svGetPartSelectLogic(&field, x, from, n);
    svPutPartSelectLogic(z, field, to, n);
}

void move_row(const svOpenArrayHandle h) {
    svLogicVecVal words[count];
    svGetLogicArrElem1VecVal(words, h, -1);
    svPutLogicArrElem1VecVal(h, words, 1);
}

void old_row(const svOpenArrayHandle h) {
    svLogicVec32 words[count];
    svGetLogicArrElem1Vec32(words, h, -1);
    svPutLogicArrElem1Vec32(h, words, 1);
}
