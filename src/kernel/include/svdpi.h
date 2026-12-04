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

typedef void* svOpenArrayHandle;
typedef void* svScope;
#ifdef __cplusplus
extern "C" {
#endif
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
