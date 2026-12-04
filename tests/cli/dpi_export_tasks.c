// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "svdpi.h"

extern int apply_sv(int, int*, svLogicVecVal*);
extern int leaf_sv(int*);
extern int identity_sv(int);

int enter_leaf(int* value) { return leaf_sv(value); }

int call_from_function(void) {
    int value = 0;
    return leaf_sv(&value);
}

int call_from_ordinary(void) {
    int value = 0;
    return leaf_sv(&value);
}

int visit_tasks(int token, int width, const char* peer, int* value, int* checks) {
    const svScope original = svGetScope();
    const svScope other = svGetScopeFromName(peer);
    if (!original || !other || width < 1 || width > 255) return 1;
    *checks = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const svScope scope = i ? other : original;
        if (svSetScope(scope) != original) return 1;
        svLogicVecVal words[8] = {{0, 0}};
        const int status = apply_sv(token, value, words);
        if (status != 0 || svGetScope() != scope) return 1;
        const unsigned n = (unsigned)SV_PACKED_DATA_NELEMS(width);
        for (unsigned j = 0; j < n; ++j) {
            const unsigned mask = j + 1 == n && width % 32 ? (1u << (width % 32)) - 1u : ~0u;
            const unsigned known = j == 0 ? 1u : 0u;
            if (words[j].bval != (mask & ~known) ||
                words[j].aval != ((mask & ~known) | ((unsigned)token & known)))
                return 1;
        }
        *checks += identity_sv(token);
        if (svSetScope(original) != scope) return 1;
    }
    return 0;
}
