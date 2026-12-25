// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* The application of tools/gen_vpi_write_matrix.py. Its tasks take an object
 * as an argument, or its full name and then indices for vpi_handle_by_index. */
#define _POSIX_C_SOURCE 200809L /* strdup */
#include "by_name.h"
#include <stdio.h>

static vpiHandle args[16];
static int count;
static char text[4096];

static void arguments(void) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one;
    count = 0;
    while (it && (one = vpi_scan(it)))
        if (count < 16) args[count++] = one;
}
static int number(vpiHandle h) {
    s_vpi_value v = {0};
    v.format = vpiIntVal;
    vpi_get_value(h, &v);
    return v.value.integer;
}
static char* spelled(vpiHandle h, int format) {
    s_vpi_value v = {0};
    v.format = format;
    vpi_get_value(h, &v);
    snprintf(text, sizeof text, "%s", v.format == format && v.value.str ? v.value.str : "none");
    return text;
}
static int constant(vpiHandle h, int string) {
    return vpi_get(vpiType, h) == vpiConstant &&
           (vpi_get(vpiConstType, h) == vpiStringConst) == string;
}
/* What the first arguments name, the constants after a name being indices if
 * the task has them, and the place of the argument after them. */
static vpiHandle target(int* next, int indices) {
    vpiHandle h = args[0];
    *next = 1;
    if (constant(args[0], 1)) {
        h = by_name(spelled(args[0], vpiStringVal), NULL);
        while (indices && h && *next < count && constant(args[*next], 0))
            h = vpi_handle_by_index(h, number(args[(*next)++]));
        if (!h) vpi_printf("no object %s\n", spelled(args[0], vpiStringVal));
    }
    return h;
}
static int failed(void) {
    s_vpi_error_info error;
    if (!vpi_chk_error(&error)) return 0;
    vpi_printf("error %s\n", error.message);
    return 1;
}
/* $put(object, "bits", mode[, delay]): writes a value, and for a release
 * prints the one that comes back. */
static PLI_INT32 put(PLI_BYTE8* unused) {
    int next, mode;
    char given[4096];
    s_vpi_value v = {0};
    s_vpi_time delay = {vpiSimTime, 0, 0, 0};
    vpiHandle h, type;
    (void)unused;
    arguments();
    h = target(&next, 1);
    snprintf(given, sizeof given, "%s", spelled(args[next], vpiStringVal));
    mode = number(args[next + 1]);
    if (next + 2 < count) delay.low = number(args[next + 2]);
    if (!h) return 0;
    type = vpi_handle(vpiTypespec, h);
    v.format = type && vpi_get(vpiType, type) == vpiStringTypespec ? vpiStringVal : vpiBinStrVal;
    v.value.str = given;
    vpi_put_value(h, &v, next + 2 < count ? &delay : NULL, mode);
    if (!failed() && mode == vpiReleaseFlag) vpi_printf("vpi released %s\n", v.value.str);
    return 0;
}
/* $strength(object, logic, s0, s1, mode): writes one. */
static PLI_INT32 strength(PLI_BYTE8* unused) {
    int next;
    s_vpi_value v = {0};
    s_vpi_strengthval s;
    vpiHandle h;
    (void)unused;
    arguments();
    if (!(h = target(&next, 0))) return 0;
    s.logic = number(args[next]);
    s.s0 = number(args[next + 1]);
    s.s1 = number(args[next + 2]);
    v.format = vpiStrengthVal;
    v.value.strength = &s;
    vpi_put_value(h, &v, NULL, number(args[next + 3]));
    failed();
    return 0;
}
/* $scalar(object, value, mode): writes one in the format vpiScalarVal. */
static PLI_INT32 scalar(PLI_BYTE8* unused) {
    s_vpi_value v = {0};
    (void)unused;
    arguments();
    v.format = vpiScalarVal;
    v.value.scalar = number(args[1]);
    vpi_put_value(args[0], &v, NULL, number(args[2]));
    failed();
    return 0;
}
static void shown(const s_vpi_strengthval* s) {
    vpi_printf(" %d:%02x:%02x", s->logic, s->s0, s->s1);
}
/* $strengths("label", object): each bit of what an object has. */
static PLI_INT32 strengths(PLI_BYTE8* unused) {
    s_vpi_value v = {0};
    int i, n;
    (void)unused;
    arguments();
    vpi_printf("%s", spelled(args[0], vpiStringVal));
    v.format = vpiStrengthVal;
    vpi_get_value(args[1], &v);
    n = v.format == vpiStrengthVal ? vpi_get(vpiSize, args[1]) : 0;
    for (i = n - 1; i >= 0; --i)
        shown(v.value.strength + i);
    v.format = vpiScalarVal;
    vpi_get_value(args[1], &v);
    vpi_printf(" scalar %d\n", v.value.scalar);
    failed();
    return 0;
}
static PLI_INT32 changed(p_cb_data cb) {
    vpi_printf("change %u %s", (unsigned)cb->time->low, cb->user_data);
    if (vpi_get(vpiType, cb->obj) == vpiArrayVar || vpi_get(vpiType, cb->obj) == vpiNetArray)
        vpi_printf("[%d]", cb->index);
    if (cb->value->format == vpiStrengthVal)
        shown(cb->value->value.strength);
    else
        vpi_printf(" %s", cb->value->value.str);
    vpi_printf("\n");
    return 0;
}
/* $watch(object, "label", format): a callback on each change. */
static PLI_INT32 watch(PLI_BYTE8* unused) {
    int next;
    static s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_vpi_value value = {0};
    s_cb_data cb = {0};
    vpiHandle h;
    (void)unused;
    arguments();
    if (!(h = target(&next, 1))) return 0;
    cb.reason = cbValueChange;
    cb.cb_rtn = changed;
    cb.obj = h;
    cb.time = &time;
    cb.value = &value;
    cb.user_data = strdup(spelled(args[next], vpiStringVal));
    value.format = number(args[next + 1]);
    vpi_register_cb(&cb);
    failed();
    return 0;
}
/* $fill(array, first index, values..., flags): 38.35, in one dimension. */
static PLI_INT32 fill(PLI_BYTE8* unused) {
    s_vpi_arrayvalue all = {0};
    PLI_INT32 first, values[8];
    int next, i, n;
    vpiHandle h;
    (void)unused;
    arguments();
    if (!(h = target(&next, 0))) return 0;
    first = number(args[next++]);
    for (n = 0; next + n < count - 1; ++n)
        values[n] = number(args[next + n]);
    all.format = vpiIntVal;
    all.flags = number(args[count - 1]);
    all.value.integers = values;
    i = all.flags & vpiOneValue ? (int)vpi_get(vpiSize, h) : n;
    vpi_put_value_array(h, &all, &first, i);
    failed();
    return 0;
}
static PLI_INT32 readonly(p_cb_data cb) {
    s_vpi_value v = {0};
    v.format = vpiIntVal;
    vpi_put_value(cb->obj, &v, NULL, vpiForceFlag);
    failed();
    return 0;
}
/* $late(object): a force where nothing is written any more. */
static PLI_INT32 late(PLI_BYTE8* unused) {
    static s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data cb = {0};
    (void)unused;
    arguments();
    cb.reason = cbReadOnlySynch;
    cb.cb_rtn = readonly;
    cb.obj = args[0];
    cb.time = &time;
    vpi_register_cb(&cb);
    failed();
    return 0;
}
/* $driver(net, "bits"): a write to the continuous assignment of a net. */
static PLI_INT32 driver(PLI_BYTE8* unused) {
    vpiHandle it;
    s_vpi_value v = {0};
    (void)unused;
    arguments();
    it = vpi_iterate(vpiDriver, args[0]);
    v.format = vpiIntVal;
    v.value.integer = 1;
    vpi_put_value(it ? vpi_scan(it) : NULL, &v, NULL, vpiNoDelay);
    failed();
    return 0;
}
/* $port(net): a write to the first port that the net is connected to. */
static PLI_INT32 port(PLI_BYTE8* unused) {
    vpiHandle it;
    s_vpi_value v = {0};
    (void)unused;
    arguments();
    it = vpi_iterate(vpiPortInst, args[0]);
    v.format = vpiIntVal;
    v.value.integer = 1;
    vpi_put_value(it ? vpi_scan(it) : NULL, &v, NULL, vpiNoDelay);
    failed();
    return 0;
}
static void type(const char* who, vpiHandle h) {
    vpi_printf("%s type %d size %d scalar %d vector %d signed %d value %d %s\n", who,
               vpi_get(vpiType, h), vpi_get(vpiSize, h), vpi_get(vpiScalar, h),
               vpi_get(vpiVector, h), vpi_get(vpiSigned, h), number(h), spelled(h, vpiDecStrVal));
}
/* $type(object, "name"): what the argument and the object with the name are. */
static PLI_INT32 types(PLI_BYTE8* unused) {
    (void)unused;
    arguments();
    type("vpi", args[0]);
    type("sv", by_name(spelled(args[1], vpiStringVal), NULL));
    failed();
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*call)(PLI_BYTE8*);
    } tasks[] = {{"$put", put},       {"$strength", strength},
                 {"$scalar", scalar}, {"$strengths", strengths},
                 {"$watch", watch},   {"$fill", fill},
                 {"$late", late},     {"$type", types},
                 {"$driver", driver}, {"$port", port}};
    unsigned i;
    for (i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data task = {0};
        task.type = vpiSysTask;
        task.tfname = (char*)tasks[i].name;
        task.calltf = tasks[i].call;
        vpi_register_systf(&task);
    }
}
void (*vlog_startup_routines[])(void) = {startup, 0};
