// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "svdpi.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int vectors_sv(const svLogicVecVal*, svLogicVecVal*, svLogicVecVal*, const svBitVecVal*,
                      svBitVecVal*, svBitVecVal*, svLogic*);
extern void numbers_sv(char*, unsigned char*, short*, unsigned short*, int*, unsigned*,
                       long long*, unsigned long long*, float*, double*, svLogicVecVal*,
                       svLogicVecVal*);
extern const char* strings_sv(const char*, const char**, const char**);
extern void* handles_sv(void*, void**, void**);
extern int enum_sv(int);
extern int depth_sv(int);
int visit_depth(int depth) { return depth_sv(depth); }
extern void stop_values_sv(int*, int*);

static int marker;
static int vectors(int width, int token, int alias) {
    enum { N = 9 };
    svLogicVecVal a[N], b[N], c[N], before[N];
    svBitVecVal d[N], e[N], f[N], prior[N];
    svLogic flag = sv_0;
    const unsigned n = SV_PACKED_DATA_NELEMS((unsigned)width);
    if (width < 1 || n >= N) return 0;
    for (unsigned i = 0; i <= n; ++i) {
        const uint32_t base = (unsigned)token * 0x38519d77u + i * 0xb2b51a49u;
        a[i] = (svLogicVecVal){base, base ^ 0xa5a5a5a5u};
        before[i] = b[i] = (svLogicVecVal){~base, base ^ 0x5ab3371eu};
        c[i] = (svLogicVecVal){123u, 234u};
        d[i] = base ^ 0x938d1cc1u;
        prior[i] = e[i] = ~d[i];
        f[i] = 654u;
    }
    if (vectors_sv(a, b, alias ? b : c, d, e, alias ? e : f, &flag) != token || flag != sv_z)
        return 0;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned tail = (unsigned)width & 31u;
        const uint32_t mask = i + 1 == n && tail ? (1u << tail) - 1u : UINT32_MAX;
        const svLogicVecVal out = alias ? before[i] : a[i];
        if (b[i].aval != (out.aval & mask) || b[i].bval != (out.bval & mask) ||
            e[i] != ((alias ? prior[i] : d[i]) & mask)) return 0;
        if (!alias && (c[i].aval != (before[i].aval & mask) || c[i].bval != (before[i].bval & mask) ||
                       f[i] != (prior[i] & mask))) return 0;
    }
    return c[n].aval == 123u && c[n].bval == 234u && f[n] == 654u &&
           b[n].aval == before[n].aval && b[n].bval == before[n].bval && e[n] == prior[n];
}

int exercise_values(int width, int token) {
    if (!vectors(width, token, 0) || !vectors(width, token, 1)) return 1;
    char c = (char)-12;
    unsigned char uc = 0;
    short h = -12002;
    unsigned short uh = 0;
    int i = -2147483600;
    unsigned ui = 0;
    long long j = -50000000007LL;
    unsigned long long uj = 0;
    float small = -1.75f;
    double large = 0;
    svLogicVecVal integer = {0xa87321cfu, 0xbaadbeefu}, when[2];
    numbers_sv(&c, &uc, &h, &uh, &i, &ui, &j, &uj, &small, &large, &integer, when);
    if (c != (char)-5 || uc != (unsigned char)-12 || h != -11995 || uh != (unsigned short)-12002 ||
        i != -2147483593 || ui != (unsigned)-2147483600 || j != -50000000000LL ||
        uj != (unsigned long long)-50000000007LL || small != -1.25f || large != -1.75 ||
        when[0].aval != 0xa87321cfu || when[0].bval != 0xbaadbeefu ||
        when[1].aval != UINT32_MAX || when[1].bval != 0 ||
        integer.aval != 0 || integer.bval != UINT32_MAX) return 2;
    const char* inout = "original";
    const char* output;
    const char* first = strings_sv("one", &inout, &output);
    if (!first || !output || !inout || strcmp(first, "ret-one") ||
        strcmp(inout, "new-one") || strcmp(output, "original")) return 3;
    const char* again = strings_sv("two", &inout, &output);
    if (!again || !output || !inout || strcmp(again, "ret-two") || strcmp(first, "ret-one") ||
        strcmp(inout, "new-two") || strcmp(output, "new-one")) return 4;
    void* handle = NULL;
    void* copy = &marker;
    if (handles_sv(&marker, &handle, &copy) != &marker || handle != &marker || copy != NULL) return 5;
    if (handles_sv(NULL, &handle, &copy) != NULL || handle != NULL || copy != &marker) return 6;
    return enum_sv(19) == 7 && enum_sv(7) == 19 ? 0 : 7;
}

void bad_address(int use_null_string) {
    const char* inout = use_null_string ? NULL : "initial";
    const char* output;
    strings_sv("one", &inout, use_null_string ? &output : NULL);
}

void stop_in_export(void) {
    int a = 7, b = 19;
    stop_values_sv(&a, &b);
    if (a == 7 && b == 19) puts("C kept both values");
}
