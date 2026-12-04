// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "svdpi.h"

// The original unsupported-import fixtures keep their SV declarations.
void early(void) { puts("early"); }
int c_get(void) { return 13; }
void inner(void) { puts("inner"); }
int add_one(int x) { return x + 1; }
void poke(void) { puts("poke"); }
int from_c(void) { return -7; }
int twice(int x) { return 2 * x; }
void each(void) { puts("each"); }
void unit_level(void) { puts("unit_level"); }
void get(int* x) { *x = 41; }

int wait_cycles(int n) {
    printf("cycles %d\n", n);
    return 0;
}
int ctx(void) {
    const char* scope = svGetNameFromScope(svGetScope());
    printf("context %s\n", scope ? scope : "<missing>");
    return 0;
}

void fill(const svOpenArrayHandle values) {
    if (svDimensions(values) != 1 || svLeft(values, 1) != 0 || svRight(values, 1) != 3)
        return;
    for (int i = 0; i < 4; ++i) {
        int* cell = svGetArrElemPtr1(values, i);
        if (!cell)
            return;
        *cell = 17 + i;
    }
    for (int i = 0; i < 4; ++i) {
        const int* cell = svGetArrElemPtr1(values, i);
        if (!cell || *cell != 17 + i)
            return;
    }
    puts("filled 4");
}

int return_status(int status) { return status; }

int exercise_task(int token, const char* scope, int line_no, int width, const svLogicVecVal* data,
                  svLogicVecVal* copy, int* count, int* value, const svOpenArrayHandle items) {
    const char* path = NULL;
    int line = 0;
    const char* name = svGetNameFromScope(svGetScope());
    if (!name || strcmp(name, scope) || !svGetCallerInfo(&path, &line) || !path || line != line_no ||
        svDimensions(items) != 1 || *value != -token)
        return 1;
    for (int i = 0; i < SV_PACKED_DATA_NELEMS(width); ++i) {
        if (copy[i].aval || copy[i].bval)
            return 1;
        copy[i] = data[i];
    }
    *count = svSize(items, 1);
    *value = token + 17;
    for (int i = svLow(items, 1); i <= svHigh(items, 1); ++i) {
        int* item = svGetArrElemPtr1(items, i);
        if (!item || *item != token + i)
            return 1;
        *item = token - i;
    }
    return 0;
}

// Identity, input, copy-out and inout are checked separately for every type.
#define SCALAR_PROBE(name, type)                                                                   \
    type probe_##name(type x, type* out, type* inout) {                                            \
        type before = *inout;                                                                      \
        *inout = x;                                                                                \
        *out = before;                                                                             \
        return x;                                                                                  \
    }

SCALAR_PROBE(byte, char)
SCALAR_PROBE(ubyte, unsigned char)
SCALAR_PROBE(short, short)
SCALAR_PROBE(ushort, unsigned short)
SCALAR_PROBE(int, int)
SCALAR_PROBE(uint, unsigned int)
SCALAR_PROBE(long, long long)
SCALAR_PROBE(ulong, unsigned long long)
SCALAR_PROBE(single, float)
SCALAR_PROBE(real, double)
SCALAR_PROBE(bit, svBit)
SCALAR_PROBE(logic, svLogic)
SCALAR_PROBE(string, const char*)
SCALAR_PROBE(handle, void*)

static int tokens[2];
void* token(unsigned int index) { return index < 2 ? &tokens[index] : NULL; }
const char* mutable_string(int index) {
    static char storage[16];
    snprintf(storage, sizeof(storage), "text-%d", index);
    return storage;
}
const char* bad_string(void) { return NULL; }

// Both integer and floating-point register banks overflow onto the stack.
double mixed(int i0, double f0, int i1, double f1, int i2, double f2, int i3, double f3, int i4,
             double f4, int i5, double f5, int i6, double f6, int i7, double f7, int i8, double f8,
             int i9, double f9, const char* s, short small, int* out, double* accumulator) {
    *out = i0 - i1 + 2 * i2 - 3 * i3 + 4 * i4 - 5 * i5 + 6 * i6 - 7 * i7 + 8 * i8 - 9 * i9 + small +
           (int)strlen(s);
    *accumulator += f0 - f1 + 2 * f2 - 3 * f3 + 4 * f4 - 5 * f5 + 6 * f6 - 7 * f7 + 8 * f8 - 9 * f9;
    return *out + *accumulator;
}

// Check the canonical word order and incoming padding against independent SV literals.
// The C output deliberately sets padding in each last word (VALUE_SEMANTICS section 1).
static unsigned state_code(unsigned bit, unsigned seed, int four) {
    return (bit * 5u + bit / 7u + seed * 3u + (bit >> 5u)) & (four ? 3u : 1u);
}
static svLogicVecVal pattern_word(unsigned width, unsigned index, unsigned seed, int four,
                                  int dirty_padding) {
    svLogicVecVal word = {0, 0};
    for (unsigned b = 0; b < 32; ++b) {
        unsigned bit = index * 32u + b;
        unsigned state = bit < width ? state_code(bit, seed, four) : (dirty_padding ? 3u : 0u);
        word.aval |= (state & 1u) << b;
        word.bval |= (state >> 1u) << b;
    }
    return word;
}
int verify_bits(unsigned width, unsigned seed, const svBitVecVal* input, svBitVecVal* out,
                svBitVecVal* inout) {
    int ok = 1;
    for (unsigned k = 0; k < SV_PACKED_DATA_NELEMS(width); ++k) {
        ok &= input[k] == pattern_word(width, k, seed, 0, 0).aval;
        ok &= inout[k] == pattern_word(width, k, seed + 1u, 0, 0).aval;
        out[k] = pattern_word(width, k, seed + 2u, 0, 1).aval;
        inout[k] = pattern_word(width, k, seed + 3u, 0, 1).aval;
    }
    return ok;
}
int verify_logic(unsigned width, unsigned seed, const svLogicVecVal* input, svLogicVecVal* out,
                 svLogicVecVal* inout) {
    int ok = 1;
    for (unsigned k = 0; k < SV_PACKED_DATA_NELEMS(width); ++k) {
        svLogicVecVal x = pattern_word(width, k, seed, 1, 0);
        svLogicVecVal m = pattern_word(width, k, seed + 1u, 1, 0);
        ok &= (input[k].aval == x.aval && input[k].bval == x.bval);
        ok &= (inout[k].aval == m.aval && inout[k].bval == m.bval);
        out[k] = pattern_word(width, k, seed + 2u, 1, 1);
        inout[k] = pattern_word(width, k, seed + 3u, 1, 1);
    }
    return ok;
}
