/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* The exit test of embedding M1 (proposal 4, step 3): a C host loads two
 * libraries made from two designs with dlopen and RTLD_LOCAL, each holding
 * its own copy of kirimasim, drives two instances of one and one of the
 * other through their entries with the inputs of tb.sv, and prints the
 * outputs as tb.sv does. It then runs two instances on two threads at once
 * (rule 11) and compares them with the same calls on one thread.
 *
 * usage: exit_host <libcounter> <libmix> */
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Both headers in one file: they name the same states. */
#include "counter.h"
#include "mix.h"

typedef int (*abi_fn)(void);
typedef void* (*create_fn)(const char*);
typedef void (*end_fn)(void*);
typedef int (*counter_eval_fn)(void*, long long, svLogic, svLogic, const svLogicVecVal*,
                               svLogicVecVal*, svLogic*, svBitVecVal*, svBitVecVal*);
typedef int (*mix_eval_fn)(void*, long long, svLogic, const svLogicVecVal*, const svLogicVecVal*,
                           svLogicVecVal*, svLogicVecVal*, svBitVecVal*, svBitVecVal*);

struct library {
    void* handle;
    abi_fn abi;
    create_fn create;
    void* eval;
    end_fn finish, destroy;
};

static int entry(void* handle, const char* name, const char* suffix, void* to) {
    char symbol[64];
    snprintf(symbol, sizeof symbol, "km_%s_%s", name, suffix);
    void* found = dlsym(handle, symbol);
    if (!found) {
        fprintf(stderr, "no %s\n", symbol);
        return 0;
    }
    /* POSIX: a function's address passes through void*. */
    memcpy(to, &found, sizeof found);
    return 1;
}

static int load(struct library* l, const char* path, const char* name) {
    l->handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!l->handle) {
        fprintf(stderr, "%s\n", dlerror());
        return 0;
    }
    return entry(l->handle, name, "abi", &l->abi) && entry(l->handle, name, "create", &l->create) &&
           entry(l->handle, name, "eval", &l->eval) && entry(l->handle, name, "finish", &l->finish) &&
           entry(l->handle, name, "destroy", &l->destroy);
}

static uint32_t next(uint32_t* x) {
    *x = *x * 1103515245u + 12345u;
    return *x;
}

/* The bits of a value as %b prints them. */
static void bits(char* out, const svLogicVecVal* v, int width) {
    for (int i = width - 1; i >= 0; --i) {
        const int a = (v[i / 32].aval >> (i % 32)) & 1, b = (v[i / 32].bval >> (i % 32)) & 1;
        *out++ = b ? (a ? 'x' : 'z') : (a ? '1' : '0');
    }
    *out = 0;
}

static char scalar(svLogic v) { return "01zx"[v & 3]; }

struct counter_io {
    svLogicVecVal count;
    svLogic odd;
};

static int counter_call(const struct library* l, void* m, long long t, int clk, int rst,
                        uint32_t step, struct counter_io* io) {
    svLogicVecVal s = {step & 0xffu, 0};
    svBitVecVal now = 0, after = 0;
    counter_eval_fn eval;
    memcpy(&eval, &l->eval, sizeof eval);
    return eval(m, t, (svLogic)clk, (svLogic)rst, &s, &io->count, &io->odd, &now, &after);
}

/* The calls of one thread: an instance driven with its own inputs, and a
 * digest of everything it returned. */
struct stream {
    const struct library* lib;
    uint32_t seed;
    uint64_t digest;
    int state;
};

static void* run_stream(void* raw) {
    struct stream* s = raw;
    void* m = s->lib->create("tb.thread");
    if (!m) {
        s->state = -1;
        return NULL;
    }
    uint32_t x = s->seed;
    uint64_t h = 14695981039346656037u;
    struct counter_io io = {{0, 0}, 0};
    for (int k = 0; k < 2000; ++k) {
        s->state = counter_call(s->lib, m, 10LL * k, k % 2, k < 2, next(&x), &io);
        const uint32_t words[3] = {io.count.aval, io.count.bval, (uint32_t)io.odd};
        for (int i = 0; i < 3; ++i) {
            h ^= words[i];
            h *= 1099511628211u;
        }
    }
    s->lib->finish(m);
    s->lib->destroy(m);
    s->digest = h;
    return NULL;
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    struct library counter, mix;
    if (!load(&counter, argv[1], "counter") || !load(&mix, argv[2], "mix")) return 1;
    if (counter.abi() != 1 || mix.abi() != 1) return 1;

    void* c1 = counter.create("tb.c1");
    void* c2 = counter.create("tb.c2");
    void* m1 = mix.create("tb.m1");
    if (!c1 || !c2 || !m1) return 1;
    mix_eval_fn mix_eval;
    memcpy(&mix_eval, &mix.eval, sizeof mix_eval);
    uint32_t x = 1;
    struct counter_io io1 = {{0, 0}, 0}, io2 = {{0, 0}, 0};
    svLogicVecVal sum[3] = {{0, 0}, {0, 0}, {0, 0}}, q[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    for (int k = 0; k < 40; ++k) {
        const long long t = 10LL * k;
        const int clk = k % 2, rst = k < 2;
        const uint32_t s1 = next(&x), s2 = next(&x);
        const uint32_t w0 = next(&x), w1 = next(&x), w2 = next(&x);
        svLogicVecVal a[3] = {{w0, 0}, {w1, 0}, {w2 & 1u, 0}};
        svLogicVecVal b = {next(&x), 0};
        if (k % 7 == 3) {
            a[0].aval |= 1u << 5;
            a[0].bval |= 1u << 5;
        }
        if (k % 11 == 5) {
            b.aval &= 0x0fffffffu;
            b.bval |= 0xf0000000u;
        }
        int states[3];
        states[0] = counter_call(&counter, c1, t, clk, rst, s1, &io1);
        states[1] = counter_call(&counter, c2, t, clk, rst, s2, &io2);
        svBitVecVal now = 0, after = 0;
        states[2] = mix_eval(m1, t, (svLogic)clk, a, &b, sum, q, &now, &after);
        for (int i = 0; i < 3; ++i)
            if (states[i] != KM_RUNNING) {
                printf("state %d at k=%d\n", states[i], k);
                return 1;
            }
        char q1[9], q2[9], s[66], r[129];
        bits(q1, &io1.count, 8);
        bits(q2, &io2.count, 8);
        bits(s, sum, 65);
        bits(r, q, 128);
        printf("k=%d q1=%s o1=%c q2=%s o2=%c sum=%s q=%s\n", k, q1, scalar(io1.odd), q2,
               scalar(io2.odd), s, r);
    }
    counter.finish(c1);
    counter.finish(c2);
    mix.finish(m1);
    /* Rule 10: a call after the end returns the state ended. */
    printf("ended %d\n", counter_call(&counter, c1, 400, 0, 0, 0, &io1));
    counter.destroy(c1);
    counter.destroy(c2);
    mix.destroy(m1);

    /* Rule 11: two instances on two threads at once, then on one. */
    struct stream apart[2] = {{&counter, 7, 0, 0}, {&counter, 9, 0, 0}};
    struct stream alone[2] = {{&counter, 7, 0, 0}, {&counter, 9, 0, 0}};
    pthread_t threads[2];
    for (int i = 0; i < 2; ++i)
        if (pthread_create(&threads[i], NULL, run_stream, &apart[i]) != 0) return 1;
    for (int i = 0; i < 2; ++i)
        pthread_join(threads[i], NULL);
    for (int i = 0; i < 2; ++i)
        run_stream(&alone[i]);
    int same = 1;
    for (int i = 0; i < 2; ++i)
        same = same && apart[i].state == KM_RUNNING && apart[i].digest == alone[i].digest;
    printf("threads %s\n", same ? "same" : "differ");
    fflush(stdout);
    /* The libraries stay loaded: the C runtime may hold exit handlers of
     * theirs on some platforms. */
    return 0;
}
