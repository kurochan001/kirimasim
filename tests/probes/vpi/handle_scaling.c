/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

   Whether the cost of a VPI routine stays the same over a run, whatever the
   number of handles made before it (tests/cli/run_vpi_scaling_tests.py).
   A chain of cbAfterDelay callbacks runs +STEPS=<n> steps, one tick apart,
   each registering the next and releasing its handle. +MODE=<m> adds the
   routines of one row of the matrix to every step; with +MODE=9 the design
   calls $scaling_argument every tick. The steps run in 16
   batches; the plug-in prints the median cost per step of batches 1 to 3
   and of batches 13 to 15:

     SCALING <mode> <early> <late> <unit>

   The cost is the instructions that the process has run where the system
   counts them for any process (macOS), as other programs do not change it,
   and elsewhere the time.
*/
#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef __APPLE__
#include <libproc.h>
#include <unistd.h>
#endif
#include "vpi_user.h"

#define BATCHES 16
static long steps = 16000, count, mode;
static vpiHandle real_var, vector_var, memory;
static uint64_t marks[BATCHES + 1];

#ifdef __APPLE__
static const char unit[] = "instructions";
static uint64_t now(void) {
    struct rusage_info_v4 usage = {0};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t*)&usage) != 0) return 0;
    return usage.ri_instructions;
}
#else
static const char unit[] = "ns";
static uint64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
#endif

static PLI_INT32 nothing(p_cb_data data) { (void)data; return 0; }

/* A value-change callback that removes itself when told of a change. */
static vpiHandle self;
static PLI_INT32 once(p_cb_data data) {
    (void)data;
    vpi_remove_cb(self);
    vpi_free_object(self);
    self = NULL;
    return 0;
}

static vpiHandle later(PLI_INT32 reason, PLI_INT32 (*routine)(p_cb_data), PLI_UINT32 delay) {
    s_vpi_time time = {vpiSimTime, 0, delay, 0.0};
    s_cb_data cb = {reason, routine, NULL, &time, NULL, 0, NULL};
    return vpi_register_cb(&cb);
}

static void put_int(vpiHandle object, int value, PLI_INT32 flags, PLI_UINT32 delay) {
    s_vpi_value v = {vpiIntVal, {0}};
    s_vpi_time time = {vpiSimTime, 0, delay, 0.0};
    v.value.integer = value;
    vpiHandle event = vpi_put_value(object, &v, &time, flags);
    if (event) vpi_free_object(event);
}

static int compare(const void* a, const void* b) {
    const uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b;
    return x < y ? -1 : x > y;
}

static uint64_t median(int first) {
    uint64_t d[3];
    for (int i = 0; i < 3; ++i) d[i] = marks[first + i + 1] - marks[first + i];
    qsort(d, 3, sizeof d[0], compare);
    return d[1] / (uint64_t)(steps / BATCHES);
}

static void step(void) {
    s_vpi_value value = {vpiIntVal, {0}};
    switch (mode) {
        case 1: vpi_free_object(later(cbReadOnlySynch, nothing, 0)); break;
        case 2: {
            s_vpi_value r = {vpiRealVal, {0}};
            r.value.real = (double)count;
            vpi_put_value(real_var, &r, NULL, vpiNoDelay);
            break;
        }
        case 3: {
            /* A value-change callback, told of one change and removed. */
            s_vpi_time time = {vpiSuppressTime, 0, 0, 0.0};
            s_vpi_value format = {vpiSuppressVal, {0}};
            s_cb_data cb = {cbValueChange, nothing, vector_var, &time, &format, 0, NULL};
            vpiHandle handle = vpi_register_cb(&cb);
            put_int(vector_var, (int)(count & 0xff), vpiNoDelay, 0);
            vpi_remove_cb(handle);
            vpi_free_object(handle);
            break;
        }
        case 4: {
            vpiHandle found = vpi_handle_by_name("top.v", NULL);
            vpi_get_value(found, &value);
            vpi_free_object(found);
            /* A name the design does not have. */
            if (vpi_handle_by_name("top.absent", NULL)) vpi_printf("absent found\n");
            break;
        }
        case 5: {
            /* An element not asked for before, while there are some. */
            vpiHandle element = vpi_handle_by_index(memory, (PLI_INT32)(count % 65536));
            vpi_get_value(element, &value);
            vpi_free_object(element);
            break;
        }
        case 6: {
            vpiHandle top = vpi_handle_by_name("top", NULL);
            vpiHandle it = vpi_iterate(vpiReg, top);
            if (it)
                while (vpi_scan(it)) {}
            vpi_free_object(top);
            break;
        }
        case 7: put_int(vector_var, (int)(count & 0xff), vpiInertialDelay | vpiReturnEvent, 1); break;
        case 10: put_int(vector_var, (int)(count & 0xff), vpiTransportDelay, 0); break;
        case 8: {
            s_vpi_time time = {vpiSuppressTime, 0, 0, 0.0};
            s_vpi_value format = {vpiSuppressVal, {0}};
            s_cb_data cb = {cbValueChange, once, vector_var, &time, &format, 0, NULL};
            self = vpi_register_cb(&cb);
            put_int(vector_var, (int)(count & 0xff), vpiNoDelay, 0);
            break;
        }
        default: break;
    }
}

static PLI_INT32 tick(p_cb_data data) {
    (void)data;
    if (count % (steps / BATCHES) == 0) marks[count / (steps / BATCHES)] = now();
    if (count == steps) {
        vpi_printf("SCALING %ld %llu %llu %s\n", mode, (unsigned long long)median(1),
                   (unsigned long long)median(BATCHES - 3), unit);
        vpi_control(vpiFinish, 0);
        return 0;
    }
    ++count;
    vpi_free_object(later(cbAfterDelay, tick, 1));
    step();
    return 0;
}

static PLI_INT32 start(p_cb_data data) {
    s_vpi_vlog_info info;
    (void)data;
    if (vpi_get_vlog_info(&info))
        for (int i = 0; i < info.argc; ++i) {
            sscanf(info.argv[i], "+STEPS=%ld", &steps);
            sscanf(info.argv[i], "+MODE=%ld", &mode);
        }
    steps -= steps % BATCHES;
    real_var = vpi_handle_by_name("top.r", NULL);
    vector_var = vpi_handle_by_name("top.v", NULL);
    memory = vpi_handle_by_name("top.mem", NULL);
    vpi_free_object(later(cbAfterDelay, tick, 1));
    return 0;
}

/* $scaling_argument(mem[1]), which the design calls every tick with +MODE=9:
   reads its argument through vpi_iterate(vpiArgument). */
static PLI_INT32 argument(PLI_BYTE8* data) {
    s_vpi_value value = {vpiIntVal, {0}};
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle args = vpi_iterate(vpiArgument, call);
    vpiHandle arg;
    (void)data;
    while (args && (arg = vpi_scan(args)) != NULL) {
        vpi_get_value(arg, &value);
        if (vpi_get(vpiSize, arg) != 8) vpi_printf("argument size %d\n", (int)vpi_get(vpiSize, arg));
        vpi_free_object(arg);
    }
    vpi_free_object(call);
    return 0;
}

static void startup(void) {
    s_cb_data cb = {cbStartOfSimulation, start, NULL, NULL, NULL, 0, NULL};
    s_vpi_systf_data task = {0};
    vpi_free_object(vpi_register_cb(&cb));
    task.type = vpiSysTask;
    task.tfname = (PLI_BYTE8*)"$scaling_argument";
    task.calltf = argument;
    vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
