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

typedef void* svScope;
#ifdef __cplusplus
extern "C" {
#endif
const char* svDpiVersion(void);
svScope svGetScope(void);
svScope svSetScope(svScope);
const char* svGetNameFromScope(svScope);
svScope svGetScopeFromName(const char* name);
int svPutUserData(svScope, void* userKey, void* userData);
void* svGetUserData(svScope, void* userKey);
int svGetCallerInfo(const char** fileName, int* lineNumber);
#ifdef __cplusplus
}
#endif
#endif
