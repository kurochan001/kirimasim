// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Scalar and packed DPI-C values (IEEE 1800-2023 H.7).
#ifndef KIRIMASIM_SVDPI_H
#define KIRIMASIM_SVDPI_H
#include <stdint.h>
typedef uint8_t svScalar;
typedef svScalar svLogic, svBit;
#define sv_0 0
#define sv_1 1
#define sv_z 2
#define sv_x 3
#ifndef VPI_VECVAL
#define VPI_VECVAL
typedef struct t_vpi_vecval {
    uint32_t aval, bval;
} s_vpi_vecval, *p_vpi_vecval;
#endif
typedef s_vpi_vecval svLogicVecVal;
typedef uint32_t svBitVecVal;
#define SV_PACKED_DATA_NELEMS(w) (1 + (((w) - 1) / 32))

// 3.1a packed utilities (H.14.2). The two words have the same
// layout as the aval and bval planes of svLogicVecVal.
typedef svBitVecVal svBitVec32;
typedef struct {
    uint32_t c, d;
} svLogicVec32;
typedef void* svBitPackedArrRef;
typedef void* svLogicPackedArrRef;
#define SV_CANONICAL_SIZE(width) (((width) + 31U) / 32U)

typedef void* svOpenArrayHandle;
typedef void* svScope;
#ifdef __cplusplus
extern "C" {
#endif
// Normalized bit indices start at zero. Part widths are 1 to 32.
svBit svGetBitselBit(const svBitVecVal* source, int index);
void svPutBitselBit(svBitVecVal* dest, int index, svBit value);
void svGetPartselBit(svBitVecVal* result, const svBitVecVal* source, int index, int width);
void svPutPartselBit(svBitVecVal* dest, svBitVecVal value, int index, int width);
svBit svGetSelectBit(const svBitPackedArrRef source, int index);
void svPutSelectBit(svBitPackedArrRef dest, int index, svBit value);
void svGetPartSelectBit(svBitVec32* result, const svBitPackedArrRef source, int index, int width);
void svPutPartSelectBit(svBitPackedArrRef dest, svBitVec32 value, int index, int width);
int svSizeOfBitPackedArr(int width);
void svGetBitVec32(svBitVec32* dest, const svBitPackedArrRef source, int width);
void svPutBitVec32(svBitPackedArrRef dest, const svBitVec32* source, int width);
void svGetBitArrElemVec32(svBitVec32* result, const svOpenArrayHandle h, int i, ...);
void svGetBitArrElem1Vec32(svBitVec32* result, const svOpenArrayHandle h, int i);
void svGetBitArrElem2Vec32(svBitVec32* result, const svOpenArrayHandle h, int i, int j);
void svGetBitArrElem3Vec32(svBitVec32* result, const svOpenArrayHandle h, int i, int j, int k);
void svPutBitArrElemVec32(const svOpenArrayHandle h, const svBitVec32* source, int i, ...);
void svPutBitArrElem1Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i);
void svPutBitArrElem2Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i, int j);
void svPutBitArrElem3Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i, int j,
                           int k);
svLogic svGetBitselLogic(const svLogicVecVal* source, int index);
void svPutBitselLogic(svLogicVecVal* dest, int index, svLogic value);
void svGetPartselLogic(svLogicVecVal* result, const svLogicVecVal* source, int index, int width);
void svPutPartselLogic(svLogicVecVal* dest, svLogicVecVal value, int index, int width);
svLogic svGetSelectLogic(const svLogicPackedArrRef source, int index);
void svPutSelectLogic(svLogicPackedArrRef dest, int index, svLogic value);
void svGetPartSelectLogic(svLogicVec32* result, const svLogicPackedArrRef source, int index,
                          int width);
void svPutPartSelectLogic(svLogicPackedArrRef dest, svLogicVec32 value, int index, int width);
int svSizeOfLogicPackedArr(int width);
void svGetLogicVec32(svLogicVec32* dest, const svLogicPackedArrRef source, int width);
void svPutLogicVec32(svLogicPackedArrRef dest, const svLogicVec32* source, int width);
void svGetLogicArrElemVec32(svLogicVec32* result, const svOpenArrayHandle h, int i, ...);
void svGetLogicArrElem1Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i);
void svGetLogicArrElem2Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i, int j);
void svGetLogicArrElem3Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i, int j, int k);
void svPutLogicArrElemVec32(const svOpenArrayHandle h, const svLogicVec32* source, int i, ...);
void svPutLogicArrElem1Vec32(const svOpenArrayHandle h, const svLogicVec32* source, int i);
void svPutLogicArrElem2Vec32(const svOpenArrayHandle h, const svLogicVec32* source, int i, int j);
void svPutLogicArrElem3Vec32(const svOpenArrayHandle h, const svLogicVec32* source, int i, int j,
                             int k);
svBitVec32 svGetBits(const svBitPackedArrRef source, int index, int width);
svBitVec32 svGet32Bits(const svBitPackedArrRef source, int index);
uint64_t svGet64Bits(const svBitPackedArrRef source, int index);
int svLeft(const svOpenArrayHandle h, int dimension);
int svRight(const svOpenArrayHandle h, int dimension);
int svLow(const svOpenArrayHandle h, int dimension);
int svHigh(const svOpenArrayHandle h, int dimension);
int svIncrement(const svOpenArrayHandle h, int dimension);
int svSize(const svOpenArrayHandle h, int dimension);
int svDimensions(const svOpenArrayHandle h);
int svSizeOfArray(const svOpenArrayHandle h);
void* svGetArrayPtr(const svOpenArrayHandle h);
void* svGetArrElemPtr(const svOpenArrayHandle h, int i, ...);
void* svGetArrElemPtr1(const svOpenArrayHandle h, int i);
void* svGetArrElemPtr2(const svOpenArrayHandle h, int i, int j);
void* svGetArrElemPtr3(const svOpenArrayHandle h, int i, int j, int k);
svBit svGetBitArrElem(const svOpenArrayHandle h, int i, ...);
svBit svGetBitArrElem1(const svOpenArrayHandle h, int i);
svBit svGetBitArrElem2(const svOpenArrayHandle h, int i, int j);
svBit svGetBitArrElem3(const svOpenArrayHandle h, int i, int j, int k);
void svPutBitArrElem(const svOpenArrayHandle h, svBit value, int i, ...);
void svPutBitArrElem1(const svOpenArrayHandle h, svBit value, int i);
void svPutBitArrElem2(const svOpenArrayHandle h, svBit value, int i, int j);
void svPutBitArrElem3(const svOpenArrayHandle h, svBit value, int i, int j, int k);
void svGetBitArrElemVecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, ...);
void svGetBitArrElem1VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i);
void svGetBitArrElem2VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, int j);
void svGetBitArrElem3VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, int j, int k);
void svPutBitArrElemVecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i, ...);
void svPutBitArrElem1VecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i);
void svPutBitArrElem2VecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i, int j);
void svPutBitArrElem3VecVal(const svOpenArrayHandle h, const svBitVecVal* source, int i, int j,
                            int k);
svLogic svGetLogicArrElem(const svOpenArrayHandle h, int i, ...);
svLogic svGetLogicArrElem1(const svOpenArrayHandle h, int i);
svLogic svGetLogicArrElem2(const svOpenArrayHandle h, int i, int j);
svLogic svGetLogicArrElem3(const svOpenArrayHandle h, int i, int j, int k);
void svPutLogicArrElem(const svOpenArrayHandle h, svLogic value, int i, ...);
void svPutLogicArrElem1(const svOpenArrayHandle h, svLogic value, int i);
void svPutLogicArrElem2(const svOpenArrayHandle h, svLogic value, int i, int j);
void svPutLogicArrElem3(const svOpenArrayHandle h, svLogic value, int i, int j, int k);
void svGetLogicArrElemVecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i, ...);
void svGetLogicArrElem1VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i);
void svGetLogicArrElem2VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i, int j);
void svGetLogicArrElem3VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i, int j, int k);
void svPutLogicArrElemVecVal(const svOpenArrayHandle h, const svLogicVecVal* source, int i, ...);
void svPutLogicArrElem1VecVal(const svOpenArrayHandle h, const svLogicVecVal* source, int i);
void svPutLogicArrElem2VecVal(const svOpenArrayHandle h, const svLogicVecVal* source, int i, int j);
void svPutLogicArrElem3VecVal(const svOpenArrayHandle h, const svLogicVecVal* source, int i, int j,
                              int k);
const char* svDpiVersion(void);
svScope svGetScope(void);
svScope svSetScope(svScope);
const char* svGetNameFromScope(svScope);
svScope svGetScopeFromName(const char* name);
int svPutUserData(svScope, void* userKey, void* userData);
void* svGetUserData(svScope, void* userKey);
int svIsDisabledState(void);
void svAckDisabledState(void);
int svGetCallerInfo(const char** fileName, int* lineNumber);
#ifdef __cplusplus
}
#endif
#endif
