// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <stddef.h>
#include <stdio.h>
#include <svdpi.h>
#include <vpi_user.h>

_Static_assert(sizeof(svLogicVecVal) == 8 && offsetof(svLogicVecVal, bval) == 4,
               "packed four-state word layout");
_Static_assert(_Generic((svLogicVecVal*)0, p_vpi_vecval: 1, default: 0),
               "DPI and VPI share the packed word");
_Static_assert(sizeof(svBitVecVal) == 4 && sizeof(svLogic) == 1 && sizeof(svBit) == 1,
               "DPI word and scalar widths");
_Static_assert(sv_0 == 0 && sv_1 == 1 && sv_z == 2 && sv_x == 3, "scalar encoding");
_Static_assert(SV_PACKED_DATA_NELEMS(32) == 1 && SV_PACKED_DATA_NELEMS(33) == 2,
               "packed word boundaries");

static void trace(char sign) {
    FILE* file = fopen("foreign.audit", "a");
    if (file) {
        fprintf(file, "%c%d\n", sign, LIBRARY_ID);
        fclose(file);
    }
}

__attribute__((constructor)) static void opened(void) { trace('+'); }
__attribute__((destructor)) static void closed(void) { trace('-'); }

int common_answer(svLogicVecVal* word) {
    word->aval ^= UINT32_C(0x80000000);
    word->bval ^= UINT32_C(0x40000000);
    return LIBRARY_ID;
}
