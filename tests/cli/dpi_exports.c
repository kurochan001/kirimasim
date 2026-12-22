// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "svdpi.h"
#include "vpi_user.h"

extern int score_sv(int x);
extern int inner_sv(int x);
extern void stop_sv(void);
extern int text_sv(const char*, void*);
extern svBit bit_sv(svBit);
extern svLogic logic_sv(svLogic);
extern char byte_sv(char);
extern unsigned char ubyte_sv(unsigned char);
extern short short_sv(short);
extern unsigned short ushort_sv(unsigned short);
extern int int_sv(int);
extern unsigned uint_sv(unsigned);
extern long long long_sv(long long);
extern unsigned long long ulong_sv(unsigned long long);
extern float single_sv(float);
extern double real_sv(double);

static int marker;
void* test_marker(void) { return &marker; }

int exercise_scalars(void) {
    for (unsigned i = 0; i < 4; ++i)
        if (logic_sv((svLogic)i) != i || bit_sv((svBit)(i & 1u)) != (i & 1u))
            return 0;
    return byte_sv((char)-7) == (char)-7 && ubyte_sv(249) == 249 &&
           short_sv(-30000) == -30000 && ushort_sv(61001) == 61001 &&
           int_sv(INT_MIN + 19) == INT_MIN + 19 && uint_sv(0xf0123456u) == 0xf0123456u &&
           long_sv(-5000000007LL) == -5000000007LL &&
           ulong_sv(0xf123456789abcdefULL) == 0xf123456789abcdefULL &&
           single_sv(-1.25f) == -1.25f && real_sv(17.5) == 17.5 &&
           text_sv("first string", &marker) == 1 && text_sv("second string", NULL) == 2;
}

int nested_callback(int x) { return inner_sv(x); }

int visit_scopes(const char* peer, int x) {
    const svScope original = svGetScope();
    const svScope other = svGetScopeFromName(peer);
    if (!original || !other || original == other)
        return -1;
    int first = score_sv(x);
    if (svGetScope() != original || svSetScope(other) != original)
        return -2;
    int second = score_sv(x + 1);
    if (svGetScope() != other || svSetScope(original) != other)
        return -3;
    return 1000 * first + second;
}

int forbidden_export(void) { return inner_sv(2); }
int absent_export(void) {
    svSetScope(svGetScopeFromName("top"));
    return inner_sv(2);
}

void stop_from_c(void) { stop_sv(); }

// The same shared object may register a VPI function while its DPI imports
// refer to design-specific SV exports. Startup itself never calls an export.
static PLI_INT32 read_flag(PLI_BYTE8* data) {
    (void)data;
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    value.value.integer = 42;
    vpi_put_value(vpi_handle(vpiSysTfCall, 0), &value, 0, vpiNoDelay);
    return 0;
}

static void register_flag(void) {
    s_vpi_systf_data fn = {0};
    fn.type = vpiSysFunc;
    fn.sysfunctype = vpiIntFunc;
    fn.tfname = "$bridge_flag";
    fn.calltf = read_flag;
    vpi_register_systf(&fn);
    puts("bridge ready");
}
void (*vlog_startup_routines[])(void) = {register_flag, 0};
