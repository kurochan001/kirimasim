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
