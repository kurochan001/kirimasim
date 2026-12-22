// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <svdpi.h>

static void* pointer(svOpenArrayHandle h, int rank, const int* x) {
    switch (rank) {
        case 1: return svGetArrElemPtr1(h, x[0]);
        case 2: return svGetArrElemPtr2(h, x[0], x[1]);
        case 3: return svGetArrElemPtr3(h, x[0], x[1], x[2]);
        default: return svGetArrElemPtr(h, x[0], x[1], x[2], x[3]);
    }
}

static svLogicVecVal word(int width, int start, int salt, int position) {
    svLogicVecVal v = {0, 0};
    for (int i = 0; i < 32 && start + i < width; ++i) {
        const unsigned digit =
            (unsigned)(salt + 7 * position + (start + i) / 7 + 5 * (start + i)) % 4;
        v.aval |= (digit & 1U) << i;
        v.bval |= (digit >> 1U) << i;
    }
    return v;
}

static int audit_elements(int dynamic, int rank, int seed, int mask, int kind, int width,
                          svOpenArrayHandle input, svOpenArrayHandle output,
                          svOpenArrayHandle changing) {
    const int chunks = SV_PACKED_DATA_NELEMS(width);
    const int stride = kind == 0   ? (int)sizeof(int)
                       : kind == 1 ? chunks * (int)sizeof(svLogicVecVal)
                       : kind == 2 ? chunks * (int)sizeof(svBitVecVal)
                                   : 1;
    const svOpenArrayHandle arrays[] = {input, output, changing};
    int lo[4], extent[4], count = 1;
    for (int d = 0; d < rank; ++d) {
        lo[d] = dynamic ? 0 : seed - 5 + 3 * d;
        extent[d] = dynamic ? seed : 2 + ((seed + d) % 2);
        count *= extent[d];
    }
    for (int a = 0; a < 3; ++a) {
        svOpenArrayHandle h = arrays[a];
        if (!h || svDimensions(h) != rank || !!svGetArrayPtr(h) != (count != 0) ||
            svSizeOfArray(h) != count * stride)
            return 1;
        if (svLeft(h, 0) != width - 1 || svRight(h, 0) != 0 || svSize(h, 0) != width) return 2;
        for (int d = 0; d < rank; ++d) {
            const int high = lo[d] + extent[d] - 1, down = (mask >> d) & 1;
            if (svLeft(h, d + 1) != (down ? high : lo[d]) ||
                svRight(h, d + 1) != (down ? lo[d] : high) || svLow(h, d + 1) != lo[d] ||
                svHigh(h, d + 1) != high || svSize(h, d + 1) != extent[d] ||
                svIncrement(h, d + 1) != (down ? 1 : -1))
                return 3;
        }
        if (dynamic && (svGetArrElemPtr1(h, count) || svGetArrElemPtr1(h, -1))) return 11;
        int bad[4] = {0};
        memcpy(bad, lo, (size_t)rank * sizeof(int));
        --bad[rank - 1];
        if (pointer(h, rank, bad) || (rank != 1 && svGetArrElemPtr1(h, lo[0]))) return 4;
    }
    for (int pos = 0; pos < count; ++pos) {
        int x[4] = {0}, serial = pos;
        for (int d = rank - 1; d >= 0; --d) {
            x[d] = lo[d] + serial % extent[d];
            serial /= extent[d];
        }
        void* p[3];
        for (int a = 0; a < 3; ++a) {
            p[a] = pointer(arrays[a], rank, x);
            if (p[a] != (char*)svGetArrayPtr(arrays[a]) + pos * stride) return 5;
        }
        if (kind == 0) {
            if (*(int*)p[0] != seed + pos || *(int*)p[2] != seed - pos ||
                *(int*)p[1] != (dynamic ? -1 : 0))
                return 6;
            *(int*)p[1] = 300 - pos;
            *(int*)p[2] += 57;
        } else if (kind == 3 || kind == 4) {
            const int four = kind == 3;
            const svScalar mask_value = four ? 3 : 1;
            const svScalar i = four ? svGetLogicArrElem(input, x[0], x[1], x[2], x[3])
                                    : svGetBitArrElem(input, x[0], x[1], x[2], x[3]);
            if (i != ((seed + pos) & mask_value) ||
                *(svScalar*)p[1] != (dynamic ? sv_1
                                     : four  ? sv_x
                                             : sv_0) ||
                *(svScalar*)p[2] != ((seed + pos + 2) & mask_value))
                return 7;
            if (four)
                svPutLogicArrElem(output, (svLogic)((i + 1) & 3), x[0], x[1], x[2], x[3]);
            else
                svPutBitArrElem(output, (svBit)((i + 1) & 1), x[0], x[1], x[2], x[3]);
            *(svScalar*)p[2] = i;
        } else {
            svLogicVecVal logic[5] = {{0, 0}};
            svBitVecVal bits[5] = {0};
            if (width > 160) return 8;
            if (kind == 1)
                svGetLogicArrElemVecVal(logic, input, x[0], x[1], x[2], x[3]);
            else
                svGetBitArrElemVecVal(bits, input, x[0], x[1], x[2], x[3]);
            for (int k = 0; k < chunks; ++k) {
                const svLogicVecVal a = word(width, 32 * k, seed, pos);
                const svLogicVecVal m = word(width, 32 * k, seed + 2, pos);
                const svLogicVecVal o = word(width, 32 * k, seed + 1, pos);
                if (kind == 1) {
                    const svLogicVecVal previous = ((svLogicVecVal*)p[2])[k];
                    if (logic[k].aval != a.aval || logic[k].bval != a.bval ||
                        previous.aval != m.aval || previous.bval != m.bval)
                        return 9;
                    ((svLogicVecVal*)p[2])[k] = a;
                    logic[k] = o;
                } else {
                    if (bits[k] != a.aval || ((svBitVecVal*)p[2])[k] != m.aval) return 10;
                    ((svBitVecVal*)p[2])[k] = a.aval;
                    bits[k] = o.aval;
                }
            }
            if (kind == 1)
                svPutLogicArrElemVecVal(output, logic, x[0], x[1], x[2], x[3]);
            else
                svPutBitArrElemVecVal(output, bits, x[0], x[1], x[2], x[3]);
        }
    }
    return 0;
}

int audit_array(int rank, int seed, int mask, int kind, int width, svOpenArrayHandle input,
                svOpenArrayHandle output, svOpenArrayHandle changing) {
    return audit_elements(0, rank, seed, mask, kind, width, input, output, changing);
}

int audit_dynamic(int n, int kind, int width, svOpenArrayHandle input, svOpenArrayHandle output,
                  svOpenArrayHandle changing) {
    return audit_elements(1, 1, n, 0, kind, width, input, output, changing);
}

int numeric_arrays(svOpenArrayHandle b, svOpenArrayHandle h, svOpenArrayHandle i,
                   svOpenArrayHandle j, svOpenArrayHandle f, svOpenArrayHandle d) {
    if (svSizeOfArray(b) != 2 * (int)sizeof(char) || svSizeOfArray(h) != 2 * (int)sizeof(short) ||
        svSizeOfArray(i) != 2 * (int)sizeof(unsigned int) ||
        svSizeOfArray(j) != 2 * (int)sizeof(long long) ||
        svSizeOfArray(f) != 2 * (int)sizeof(float) || svSizeOfArray(d) != 2 * (int)sizeof(double))
        return 1;
    signed char* bp = svGetArrElemPtr1(b, svLow(b, 1));
    unsigned short* hp = svGetArrElemPtr1(h, svHigh(h, 1));
    unsigned int* ip = svGetArrElemPtr1(i, svLow(i, 1));
    long long* jp = svGetArrElemPtr1(j, svHigh(j, 1));
    float* fp = svGetArrElemPtr1(f, svLow(f, 1));
    double* dp = svGetArrElemPtr1(d, svHigh(d, 1));
    if (!bp || *bp != -17 || !hp || *hp != 65520 || !ip || *ip != 0xf0132435U || !jp ||
        *jp != -5000000007LL || !fp || *fp != -0.25f || !dp || *dp != 9.5)
        return 2;
    *bp -= 3;
    *hp += 5;
    *ip ^= 0x80000000U;
    *jp += 12;
    *fp *= -8.0f;
    *dp *= -0.5;
    return 0;
}

int replace_ends(svOpenArrayHandle h) {
    int* lo = svGetArrElemPtr1(h, svLow(h, 1));
    int* hi = svGetArrElemPtr1(h, svHigh(h, 1));
    if (!lo || !hi) return -1;
    *lo += 1;
    *hi += 4;
    return svSize(h, 1);
}

// A fully sized formal has no handle. Offsets follow increasing
// numeric indices on every axis, including negative ranges (H.7.6).
int fixed_numeric(int count, const int* input, int* output, int* changing) {
    for (int i = 0; i < count; ++i) {
        if (input[i] != 107 + i || output[i] != 0 || changing[i] != 73 - i) return 1;
        output[i] = input[i] - 51;
        changing[i] -= 23;
    }
    return 0;
}

int fixed_vectors(const svLogicVecVal* input, svLogicVecVal* output, svBitVecVal* changing) {
    const int words = SV_PACKED_DATA_NELEMS(65);
    for (int i = 0; i < 3; ++i) {
        const int base = i * words;
        if (input[base].aval != (unsigned)i + 11U || input[base].bval != 0 ||
            input[base + 1].aval != 0 || input[base + 1].bval != UINT32_MAX ||
            input[base + 2].aval != 1 || input[base + 2].bval != 1)
            return 2;
        if (output[base].aval != UINT32_MAX || output[base].bval != UINT32_MAX ||
            changing[base] != (unsigned)i || changing[base + 2] != 1)
            return 3;
        memcpy(output + base, input + base, (size_t)words * sizeof(*output));
        changing[base + 1] = (unsigned)i + 7U;
    }
    return 0;
}

int fixed_mixed(const int* input, svOpenArrayHandle control, int* output) {
    if (svDimensions(control) != 1 || svSize(control, 1) != 5) return 4;
    for (int i = 0; i < 5; ++i) {
        const int* ptr = svGetArrElemPtr1(control, svHigh(control, 1) - i);
        if (!ptr || *ptr != input[i]) return 5;
        output[i] = input[i] * (i + 1);
    }
    return 0;
}

int inspect_lengths(svOpenArrayHandle before, int n, svOpenArrayHandle after) {
    if (svSize(before, 1) != 2 || svSize(after, 1) != n || n != 3) return 1;
    if (*(int*)svGetArrElemPtr1(before, 1) != 13 || *(int*)svGetArrElemPtr1(after, 2) != 19)
        return 2;
    *(int*)svGetArrElemPtr1(before, 1) = 7;
    return 0;
}
