/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* The time callbacks of every region, writes in the read-only part, element
   value changes and simulation control (VPI_SPEC.md, "Time callbacks in every
   region, read-only writes and control"). Each line it prints starts with the
   time in ticks of the finest precision; tools/gen_vpi_time_callback_matrix.py
   holds the expected lines. */
#include <stdint.h>
#include <string.h>
#include <vpi_user.h>

/* State belongs to this original single-design plugin fixture. */
struct request {
    int reason, form, value, tag;
};
static struct request chained[16];
static int chains;

static unsigned now(void) {
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    vpi_get_time(0, &time);
    return time.low;
}

static int integer(vpiHandle argument) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(argument, &value);
    return value.value.integer;
}

/* The arguments of the calling system task, as integers or handles. */
static int arguments(vpiHandle* out, int most) {
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle it = vpi_iterate(vpiArgument, call);
    int n = 0;
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;)
        if (n < most) out[n++] = a;
    return n;
}

static PLI_INT32 fired(p_cb_data data) {
    vpi_printf("%u cb%d\n", now(), (int)(intptr_t)data->user_data);
    return 0;
}

/* Registers one time callback; a failure prints the level vpi_chk_error gives. */
static void request(int reason, int form, int value, int tag) {
    s_vpi_time time = {0};
    time.type = form ? vpiScaledRealTime : vpiSimTime;
    time.low = (PLI_UINT32)value;
    time.real = value;
    s_cb_data cb = {0};
    cb.reason = reason;
    cb.cb_rtn = fired;
    cb.time = &time;
    cb.user_data = (PLI_BYTE8*)(intptr_t)tag;
    if (!vpi_register_cb(&cb)) {
        s_vpi_error_info info = {0};
        const int level = vpi_chk_error(&info);
        vpi_printf("%u rejected%d level=%d\n", now(), tag, level);
    }
}

static PLI_INT32 mark(PLI_BYTE8* unused) {
    vpiHandle a[1];
    (void)unused;
    if (arguments(a, 1) == 1) vpi_printf("%u %s\n", now(), integer(a[0]) == 1 ? "active" : "nba");
    return 0;
}

/* $tc_at(reason, form, value, tag) */
static PLI_INT32 at(PLI_BYTE8* unused) {
    vpiHandle a[4];
    (void)unused;
    if (arguments(a, 4) == 4) request(integer(a[0]), integer(a[1]), integer(a[2]), integer(a[3]));
    return 0;
}

static PLI_INT32 relay(p_cb_data data) {
    const struct request* r = &chained[(intptr_t)data->user_data];
    vpi_printf("%u via%d\n", now(), r->tag);
    request(r->reason, r->form, r->value, r->tag);
    return 0;
}

/* $tc_chain(first reason, first time, reason, form, value, tag): the second
   callback is registered from inside the first. */
static PLI_INT32 chain(PLI_BYTE8* unused) {
    vpiHandle a[6];
    (void)unused;
    if (arguments(a, 6) != 6 || chains == 16) return 0;
    chained[chains] = (struct request){integer(a[2]), integer(a[3]), integer(a[4]), integer(a[5])};
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    time.low = (PLI_UINT32)integer(a[1]);
    s_cb_data cb = {0};
    cb.reason = integer(a[0]);
    cb.cb_rtn = relay;
    cb.time = &time;
    cb.user_data = (PLI_BYTE8*)(intptr_t)chains++;
    if (!vpi_register_cb(&cb)) vpi_printf("%u first rejected\n", now());
    return 0;
}

static PLI_INT32 readonly_write(p_cb_data data) {
    const int flag = (int)(intptr_t)data->user_data;
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    value.value.integer = 1;
    s_vpi_time delay = {0};
    delay.type = vpiSimTime;
    delay.low = 1;
    vpiHandle returned = vpi_put_value(data->obj, &value, &delay, flag);
    s_vpi_error_info info = {0};
    const int level = vpi_chk_error(&info);
    vpi_printf("%u write flag=%d null=%d level=%d\n", now(), flag, returned == 0, level);
    return 0;
}

/* $tc_write(variable, flag): writes it from a read-only callback. */
static PLI_INT32 write(PLI_BYTE8* unused) {
    vpiHandle a[2];
    (void)unused;
    if (arguments(a, 2) != 2) return 0;
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    s_cb_data cb = {0};
    cb.reason = cbReadOnlySynch;
    cb.cb_rtn = readonly_write;
    cb.obj = a[0];
    cb.time = &time;
    cb.user_data = (PLI_BYTE8*)(intptr_t)integer(a[1]);
    if (!vpi_register_cb(&cb)) vpi_printf("%u write rejected\n", now());
    return 0;
}

static PLI_INT32 element(p_cb_data data) {
    vpi_printf("%u elem%d %d\n", now(), (int)(intptr_t)data->user_data, data->value->value.integer);
    return 0;
}

/* $tc_elem("array name", index, by iteration, tag): a value-change callback
   on one element, found by index or as the index-th word of vpiMemoryWord
   iteration (the arrays of the matrix iterated count from 0). */
static PLI_INT32 watch(PLI_BYTE8* unused) {
    vpiHandle a[4];
    (void)unused;
    if (arguments(a, 4) != 4) return 0;
    s_vpi_value name = {0};
    name.format = vpiStringVal;
    vpi_get_value(a[0], &name);
    vpiHandle array = vpi_handle_by_name(name.value.str, 0);
    const int index = integer(a[1]);
    vpiHandle word = 0;
    if (array && integer(a[2])) {
        vpiHandle it = vpi_iterate(vpiMemoryWord, array);
        int at = 0;
        for (vpiHandle w; it && (w = vpi_scan(it)) != 0; ++at)
            if (at == index) word = w;
    } else if (array) {
        word = vpi_handle_by_index(array, index);
    }
    if (!word) {
        vpi_printf("%u no element\n", now());
        return 0;
    }
    s_vpi_time time = {0};
    time.type = vpiSuppressTime;
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    s_cb_data cb = {0};
    cb.reason = cbValueChange;
    cb.cb_rtn = element;
    cb.obj = word;
    cb.time = &time;
    cb.value = &value;
    cb.user_data = (PLI_BYTE8*)(intptr_t)integer(a[3]);
    if (!vpi_register_cb(&cb)) vpi_printf("%u elem rejected\n", now());
    return 0;
}

/* $tc_control(operation, level) */
static PLI_INT32 control(PLI_BYTE8* unused) {
    vpiHandle a[2];
    (void)unused;
    if (arguments(a, 2) == 2) {
        const int returned = vpi_control(integer(a[0]), integer(a[1]));
        vpi_printf("%u control=%d\n", now(), returned);
    }
    return 0;
}

/* With +tc_startup: time callbacks asked for before time 0 begins, from the
   end of compilation and from the start of simulation. */
static PLI_INT32 started(p_cb_data unused) {
    (void)unused;
    request(cbAtEndOfSimTime, 0, 0, 81);
    request(cbNBASynch, 0, 0, 82);
    request(cbAtStartOfSimTime, 0, 0, 83);
    return 0;
}

static PLI_INT32 compiled(p_cb_data unused) {
    (void)unused;
    s_vpi_vlog_info info = {0};
    int asked = 0;
    if (vpi_get_vlog_info(&info))
        for (int i = 0; i < info.argc; ++i)
            asked |= strcmp(info.argv[i], "+tc_startup") == 0;
    if (!asked) return 0;
    request(cbAtStartOfSimTime, 0, 0, 80);
    request(cbAtStartOfSimTime, 0, 10, 84);
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = started;
    vpi_register_cb(&cb);
    return 0;
}

static void task(const char* name, PLI_INT32 (*call)(PLI_BYTE8*)) {
    s_vpi_systf_data data = {0};
    data.type = vpiSysTask;
    data.tfname = (PLI_BYTE8*)name;
    data.calltf = call;
    vpi_register_systf(&data);
}

static void startup(void) {
    task("$tc_mark", mark);
    task("$tc_at", at);
    task("$tc_chain", chain);
    task("$tc_write", write);
    task("$tc_elem", watch);
    task("$tc_control", control);
    s_cb_data cb = {0};
    cb.reason = cbEndOfCompile;
    cb.cb_rtn = compiled;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
