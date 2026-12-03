// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <inttypes.h>
#include <stdint.h>
#include <time.h>
#include <vpi_user.h>

static int expected, mode, seen, errors;
static uint64_t start_ns, end_ns;
static vpiHandle watched;

static uint64_t monotonic_ns(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static PLI_INT32 receive(p_cb_data cb);
static void arm_timer(void) {
    s_vpi_time time = {.type = vpiSimTime, .low = 1};
    s_cb_data cb = {.reason = cbAfterDelay, .cb_rtn = receive, .time = &time};
    if (!vpi_register_cb(&cb))
        ++errors;
}

static PLI_INT32 receive(p_cb_data cb) {
    if (++seen == 1)
        start_ns = monotonic_ns();
    if (seen == expected)
        end_ns = monotonic_ns();
    if (mode == 0 && seen < expected)
        arm_timer();
    (void)cb;
    return 0;
}

static int integer(vpiHandle obj) {
    s_vpi_value v = {.format = vpiIntVal};
    vpi_get_value(obj, &v);
    return v.value.integer;
}

static PLI_INT32 begin(PLI_BYTE8 *unused) {
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    expected = integer(vpi_scan(args));
    mode = integer(vpi_scan(args));
    while (vpi_scan(args)) {}
    if (mode == 0) {
        arm_timer();
    } else {
        watched = vpi_handle_by_name("top.clk", 0);
        s_cb_data change = {.reason = cbValueChange, .cb_rtn = receive, .obj = watched};
        if (!watched || !vpi_register_cb(&change))
            ++errors;
    }
    (void)unused;
    return 0;
}

static PLI_INT32 finish(PLI_BYTE8 *unused) {
    vpi_printf("callback-result mode=%d expected=%d seen=%d errors=%d interval_ns=%" PRIu64 "\n",
               mode, expected, seen, errors + (seen != expected), end_ns - start_ns);
    (void)unused;
    return 0;
}

static void startup(void) {
    s_vpi_systf_data registration = {.type = vpiSysTask, .tfname = "$p5_cb_begin", .calltf = begin};
    vpi_register_systf(&registration);
    registration.tfname = "$p5_cb_finish";
    registration.calltf = finish;
    vpi_register_systf(&registration);
}
void (*vlog_startup_routines[])(void) = {startup, 0};
