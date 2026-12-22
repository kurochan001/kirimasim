// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Scalar and packed DPI-C values (IEEE 1800-2023 H.7).
#ifndef INCLUDED_SVDPI
#define INCLUDED_SVDPI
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
// Widen a 32-bit width before rounding, then keep its promoted type.
// Neither decltype nor the unselected arm evaluates the width.
#define KIRIMASIM_DPI_WORDS(w) (((uint64_t)(w) + 31U) / 32U)
#if defined(__cplusplus) && __cplusplus >= 201103L
#define SV_PACKED_DATA_NELEMS(w) (static_cast<decltype(+(w))>(KIRIMASIM_DPI_WORDS(w)))
#else
#define SV_PACKED_DATA_NELEMS(w) ((0 ? (w) : 0) + (int)KIRIMASIM_DPI_WORDS(w))
#endif
// H.10.1.2 and Annex I. Keep all shifts unsigned, including at width 32.
#define SV_MASK(n) ((uint32_t)((UINT64_C(1) << (n)) - 1U))
#define SV_GET_UNSIGNED_BITS(value, n) ((uint32_t)(value) & SV_MASK(n))
// The header uses bit n to fill bits n and above. Isolate bits 0..n,
// invert bit n and subtract its weight to give it a negative weight.
#define SV_GET_SIGNED_BITS(value, n)                                                               \
    ((uint32_t)((((uint64_t)(value) & SV_MASK((n) + 1U)) ^ (UINT64_C(1) << (n))) -                 \
                (UINT64_C(1) << (n))))

// 3.1a packed utilities (H.14.2). The two words have the same
// layout as the aval and bval planes of svLogicVecVal.
typedef svBitVecVal svBitVec32;
typedef struct {
    uint32_t c, d;
} svLogicVec32;
typedef void* svBitPackedArrRef;
typedef void* svLogicPackedArrRef;
#define SV_CANONICAL_SIZE(width) SV_PACKED_DATA_NELEMS(width)

typedef void* svOpenArrayHandle;
typedef void* svScope;
#ifndef VPI_TIME
#define VPI_TIME
typedef struct t_vpi_time {
    int32_t type;
    uint32_t high, low;
    double real;
} s_vpi_time, *p_vpi_time;
#define vpiSimTime 2
#define vpiScaledRealTime 1
#define vpiSuppressTime 3
#endif
typedef s_vpi_time svTimeVal;
#define sv_sim_time vpiSimTime
#define sv_scaled_real_time vpiScaledRealTime
#ifdef __cplusplus
extern "C" {
#endif
#ifndef DPI_EXTERN
#define DPI_EXTERN
#endif
#define DPI_DLLISPEC
#define DPI_DLLESPEC
// Annex I.3. Leave unrelated caller names alone outside the prototype guard.
#if !defined(DPI_PROTOTYPES) && !defined(XXTERN) && !defined(EETERN)
#define DPI_PROTOTYPES
#define XXTERN DPI_EXTERN DPI_DLLISPEC
#define EETERN DPI_EXTERN DPI_DLLESPEC
#endif
#if defined(DPI_PROTOTYPES)
#define KIRIMASIM_DPI XXTERN
#else
#define KIRIMASIM_DPI DPI_EXTERN DPI_DLLISPEC
#endif

// Normalized bit indices start at zero. Part widths are 1 to 32.
KIRIMASIM_DPI svBit svGetBitselBit(const svBitVecVal* source, int index);
KIRIMASIM_DPI void svPutBitselBit(svBitVecVal* dest, int index, svBit value);
KIRIMASIM_DPI void svGetPartselBit(svBitVecVal* result, const svBitVecVal* source, int index,
                                   int width);
KIRIMASIM_DPI void svPutPartselBit(svBitVecVal* dest, svBitVecVal value, int index, int width);
KIRIMASIM_DPI svBit svGetSelectBit(const svBitPackedArrRef source, int index);
KIRIMASIM_DPI void svPutSelectBit(svBitPackedArrRef dest, int index, svBit value);
KIRIMASIM_DPI void svGetPartSelectBit(svBitVec32* result, const svBitPackedArrRef source, int index,
                                      int width);
KIRIMASIM_DPI void svPutPartSelectBit(svBitPackedArrRef dest, svBitVec32 value, int index,
                                      int width);
KIRIMASIM_DPI int svSizeOfBitPackedArr(int width);
KIRIMASIM_DPI void svGetBitVec32(svBitVec32* dest, const svBitPackedArrRef source, int width);
KIRIMASIM_DPI void svPutBitVec32(svBitPackedArrRef dest, const svBitVec32* source, int width);
KIRIMASIM_DPI void svGetBitArrElemVec32(svBitVec32* result, const svOpenArrayHandle h, int i, ...);
KIRIMASIM_DPI void svGetBitArrElem1Vec32(svBitVec32* result, const svOpenArrayHandle h, int i);
KIRIMASIM_DPI void svGetBitArrElem2Vec32(svBitVec32* result, const svOpenArrayHandle h, int i,
                                         int j);
KIRIMASIM_DPI void svGetBitArrElem3Vec32(svBitVec32* result, const svOpenArrayHandle h, int i,
                                         int j, int k);
KIRIMASIM_DPI void svPutBitArrElemVec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                        ...);
KIRIMASIM_DPI void svPutBitArrElem1Vec32(const svOpenArrayHandle h, const svBitVec32* source,
                                         int i);
KIRIMASIM_DPI void svPutBitArrElem2Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                         int j);
KIRIMASIM_DPI void svPutBitArrElem3Vec32(const svOpenArrayHandle h, const svBitVec32* source, int i,
                                         int j, int k);
KIRIMASIM_DPI svLogic svGetBitselLogic(const svLogicVecVal* source, int index);
KIRIMASIM_DPI void svPutBitselLogic(svLogicVecVal* dest, int index, svLogic value);
KIRIMASIM_DPI void svGetPartselLogic(svLogicVecVal* result, const svLogicVecVal* source, int index,
                                     int width);
KIRIMASIM_DPI void svPutPartselLogic(svLogicVecVal* dest, svLogicVecVal value, int index,
                                     int width);
KIRIMASIM_DPI svLogic svGetSelectLogic(const svLogicPackedArrRef source, int index);
KIRIMASIM_DPI void svPutSelectLogic(svLogicPackedArrRef dest, int index, svLogic value);
KIRIMASIM_DPI void svGetPartSelectLogic(svLogicVec32* result, const svLogicPackedArrRef source,
                                        int index, int width);
KIRIMASIM_DPI void svPutPartSelectLogic(svLogicPackedArrRef dest, svLogicVec32 value, int index,
                                        int width);
KIRIMASIM_DPI int svSizeOfLogicPackedArr(int width);
KIRIMASIM_DPI void svGetLogicVec32(svLogicVec32* dest, const svLogicPackedArrRef source, int width);
KIRIMASIM_DPI void svPutLogicVec32(svLogicPackedArrRef dest, const svLogicVec32* source, int width);
KIRIMASIM_DPI void svGetLogicArrElemVec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                          ...);
KIRIMASIM_DPI void svGetLogicArrElem1Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i);
KIRIMASIM_DPI void svGetLogicArrElem2Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                           int j);
KIRIMASIM_DPI void svGetLogicArrElem3Vec32(svLogicVec32* result, const svOpenArrayHandle h, int i,
                                           int j, int k);
KIRIMASIM_DPI void svPutLogicArrElemVec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                          int i, ...);
KIRIMASIM_DPI void svPutLogicArrElem1Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                           int i);
KIRIMASIM_DPI void svPutLogicArrElem2Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                           int i, int j);
KIRIMASIM_DPI void svPutLogicArrElem3Vec32(const svOpenArrayHandle h, const svLogicVec32* source,
                                           int i, int j, int k);
KIRIMASIM_DPI svBitVec32 svGetBits(const svBitPackedArrRef source, int index, int width);
KIRIMASIM_DPI svBitVec32 svGet32Bits(const svBitPackedArrRef source, int index);
KIRIMASIM_DPI uint64_t svGet64Bits(const svBitPackedArrRef source, int index);
KIRIMASIM_DPI int svLeft(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svRight(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svLow(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svHigh(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svIncrement(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svSize(const svOpenArrayHandle h, int dimension);
KIRIMASIM_DPI int svDimensions(const svOpenArrayHandle h);
KIRIMASIM_DPI int svSizeOfArray(const svOpenArrayHandle h);
KIRIMASIM_DPI void* svGetArrayPtr(const svOpenArrayHandle h);
KIRIMASIM_DPI void* svGetArrElemPtr(const svOpenArrayHandle h, int i, ...);
KIRIMASIM_DPI void* svGetArrElemPtr1(const svOpenArrayHandle h, int i);
KIRIMASIM_DPI void* svGetArrElemPtr2(const svOpenArrayHandle h, int i, int j);
KIRIMASIM_DPI void* svGetArrElemPtr3(const svOpenArrayHandle h, int i, int j, int k);
KIRIMASIM_DPI svBit svGetBitArrElem(const svOpenArrayHandle h, int i, ...);
KIRIMASIM_DPI svBit svGetBitArrElem1(const svOpenArrayHandle h, int i);
KIRIMASIM_DPI svBit svGetBitArrElem2(const svOpenArrayHandle h, int i, int j);
KIRIMASIM_DPI svBit svGetBitArrElem3(const svOpenArrayHandle h, int i, int j, int k);
KIRIMASIM_DPI void svPutBitArrElem(const svOpenArrayHandle h, svBit value, int i, ...);
KIRIMASIM_DPI void svPutBitArrElem1(const svOpenArrayHandle h, svBit value, int i);
KIRIMASIM_DPI void svPutBitArrElem2(const svOpenArrayHandle h, svBit value, int i, int j);
KIRIMASIM_DPI void svPutBitArrElem3(const svOpenArrayHandle h, svBit value, int i, int j, int k);
KIRIMASIM_DPI void svGetBitArrElemVecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i, ...);
KIRIMASIM_DPI void svGetBitArrElem1VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i);
KIRIMASIM_DPI void svGetBitArrElem2VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i,
                                          int j);
KIRIMASIM_DPI void svGetBitArrElem3VecVal(svBitVecVal* dest, const svOpenArrayHandle h, int i,
                                          int j, int k);
KIRIMASIM_DPI void svPutBitArrElemVecVal(const svOpenArrayHandle h, const svBitVecVal* source,
                                         int i, ...);
KIRIMASIM_DPI void svPutBitArrElem1VecVal(const svOpenArrayHandle h, const svBitVecVal* source,
                                          int i);
KIRIMASIM_DPI void svPutBitArrElem2VecVal(const svOpenArrayHandle h, const svBitVecVal* source,
                                          int i, int j);
KIRIMASIM_DPI void svPutBitArrElem3VecVal(const svOpenArrayHandle h, const svBitVecVal* source,
                                          int i, int j, int k);
KIRIMASIM_DPI svLogic svGetLogicArrElem(const svOpenArrayHandle h, int i, ...);
KIRIMASIM_DPI svLogic svGetLogicArrElem1(const svOpenArrayHandle h, int i);
KIRIMASIM_DPI svLogic svGetLogicArrElem2(const svOpenArrayHandle h, int i, int j);
KIRIMASIM_DPI svLogic svGetLogicArrElem3(const svOpenArrayHandle h, int i, int j, int k);
KIRIMASIM_DPI void svPutLogicArrElem(const svOpenArrayHandle h, svLogic value, int i, ...);
KIRIMASIM_DPI void svPutLogicArrElem1(const svOpenArrayHandle h, svLogic value, int i);
KIRIMASIM_DPI void svPutLogicArrElem2(const svOpenArrayHandle h, svLogic value, int i, int j);
KIRIMASIM_DPI void svPutLogicArrElem3(const svOpenArrayHandle h, svLogic value, int i, int j,
                                      int k);
KIRIMASIM_DPI void svGetLogicArrElemVecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                           ...);
KIRIMASIM_DPI void svGetLogicArrElem1VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i);
KIRIMASIM_DPI void svGetLogicArrElem2VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                            int j);
KIRIMASIM_DPI void svGetLogicArrElem3VecVal(svLogicVecVal* dest, const svOpenArrayHandle h, int i,
                                            int j, int k);
KIRIMASIM_DPI void svPutLogicArrElemVecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                           int i, ...);
KIRIMASIM_DPI void svPutLogicArrElem1VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                            int i);
KIRIMASIM_DPI void svPutLogicArrElem2VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                            int i, int j);
KIRIMASIM_DPI void svPutLogicArrElem3VecVal(const svOpenArrayHandle h, const svLogicVecVal* source,
                                            int i, int j, int k);
KIRIMASIM_DPI const char* svDpiVersion(void);
KIRIMASIM_DPI int svGetTime(svScope scope, svTimeVal* time);
KIRIMASIM_DPI int svGetTimeUnit(svScope scope, int32_t* unit);
KIRIMASIM_DPI int svGetTimePrecision(svScope scope, int32_t* precision);
KIRIMASIM_DPI svScope svGetScope(void);
KIRIMASIM_DPI svScope svSetScope(svScope);
KIRIMASIM_DPI const char* svGetNameFromScope(svScope);
KIRIMASIM_DPI svScope svGetScopeFromName(const char* name);
KIRIMASIM_DPI int svPutUserData(svScope, void* userKey, void* userData);
KIRIMASIM_DPI void* svGetUserData(svScope, void* userKey);
KIRIMASIM_DPI int svIsDisabledState(void);
KIRIMASIM_DPI void svAckDisabledState(void);
KIRIMASIM_DPI int svGetCallerInfo(const char** fileName, int* lineNumber);
#undef KIRIMASIM_DPI
#if defined(DPI_PROTOTYPES)
#undef XXTERN
#undef EETERN
#undef DPI_PROTOTYPES
#endif
#undef DPI_EXTERN
#ifdef __cplusplus
}
#endif
#endif
