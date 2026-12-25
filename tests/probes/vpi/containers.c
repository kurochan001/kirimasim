// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* The application of tools/gen_vpi_container_matrix.py: it goes through dynamic
 * arrays, queues and associative arrays, writes their elements, and hears of
 * their changes. */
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
static int failed(void) {
    s_vpi_error_info error;
    if (!vpi_chk_error(&error)) return 0;
    vpi_printf("error %s\n", error.message);
    return 1;
}
static int number(vpiHandle h) {
    s_vpi_value v = {0};
    v.format = vpiIntVal;
    vpi_get_value(h, &v);
    return v.value.integer;
}
static const char* name_of(vpiHandle h) {
    static char name[512];
    const char* full = vpi_get_str(vpiFullName, h);
    s_vpi_error_info error;
    if (!full) {
        vpi_chk_error(&error);
        full = vpi_get_str(vpiDecompile, h);
    }
    snprintf(name, sizeof name, "%s", full ? full : "none");
    return name;
}
/* What declares an object: the typespec is that of an array, of a structure
 * with members of their own, or of a value. */
static int declared(vpiHandle h) {
    vpiHandle type = vpi_handle(vpiTypespec, h);
    int kind = type ? vpi_get(vpiType, type) : 0;
    if ((kind == vpiStructTypespec || kind == vpiUnionTypespec) && vpi_get(vpiPacked, type))
        return vpiLogicTypespec;
    return kind;
}
static const char* value_of(vpiHandle h) {
    s_vpi_value v = {0};
    int kind = declared(h);
    v.format = kind == vpiStringTypespec                                  ? vpiStringVal
               : kind == vpiRealTypespec || kind == vpiShortRealTypespec ? vpiRealVal
                                                                          : vpiBinStrVal;
    vpi_get_value(h, &v);
    if (v.format == vpiRealVal)
        snprintf(text, sizeof text, "%.3f", v.value.real);
    else
        snprintf(text, sizeof text, "%s", v.format != vpiSuppressVal && v.value.str ? v.value.str : "none");
    return text;
}
/* The same object by its name, and by the indices from the array that it is an
 * element of, unless one is a string or no PLI_INT32. */
static void found_again(vpiHandle h) {
    char name[512];
    vpiHandle it, index, way[8], at = vpi_handle(vpiParent, h);
    int n = 0, i, texts = 0;
    snprintf(name, sizeof name, "%s", name_of(h));
    if (!strncmp(name, "top.", 4) && !vpi_get(vpiAutomatic, h) &&
        !vpi_compare_objects(h, vpi_handle_by_name(name, NULL)))
        vpi_printf("error another object has the name %s\n", name);
    failed();
    if (vpi_get(vpiType, h) != vpiVarSelect) return;
    it = vpi_iterate(vpiIndex, h);
    while (it && (index = vpi_scan(it)))
        if (n < 8) way[n++] = index;
    for (i = 0; i < n; ++i)
        texts += vpi_get(vpiConstType, way[i]) == vpiStringConst || vpi_get(vpiSize, way[i]) > 32;
    for (i = n; !texts && at && i-- > 0;)
        at = vpi_handle_by_index(at, number(way[i]));
    if (!texts && !vpi_compare_objects(h, at))
        vpi_printf("error another element has the indices of %s\n", name);
    failed();
}
static void walk(vpiHandle h, const char* label) {
    int kind = declared(h), packed = 0;
    vpiHandle it = NULL, one, type = vpi_handle(vpiTypespec, h);
    if (kind == vpiArrayTypespec)
        it = vpi_iterate(vpiVarSelect, h);
    else if (kind == vpiStructTypespec || kind == vpiUnionTypespec)
        it = vpi_iterate(vpiMember, h);
    else {
        vpi_printf("%s %s %s\n", label, name_of(h), value_of(h));
        packed = type && (vpi_get(vpiType, type) == vpiStructTypespec ||
                          vpi_get(vpiType, type) == vpiUnionTypespec);
        if (packed) it = vpi_iterate(vpiMember, h);
    }
    failed();
    while (it && (one = vpi_scan(it))) {
        found_again(one);
        walk(one, label);
    }
}
/* $walk(object or its name, ...): every element and member, with its value. */
static PLI_INT32 walks(PLI_BYTE8* unused) {
    int i, n;
    vpiHandle all[16];
    (void)unused;
    arguments();
    n = count;
    for (i = 0; i < n; ++i)
        all[i] = args[i];
    for (i = 0; i < n; ++i) {
        vpiHandle h = all[i];
        if (vpi_get(vpiType, h) == vpiConstant) {
            s_vpi_value v = {0};
            v.format = vpiStringVal;
            vpi_get_value(h, &v);
            h = vpi_handle_by_name(v.value.str, NULL);
            if (!h) vpi_printf("no object %s\n", v.value.str);
        }
        if (h) walk(h, "vpi");
    }
    failed();
    return 0;
}
static char* spelled(vpiHandle h) {
    static char out[4096];
    s_vpi_value v = {0};
    v.format = vpiStringVal;
    vpi_get_value(h, &v);
    snprintf(out, sizeof out, "%s", v.format == vpiStringVal && v.value.str ? v.value.str : "");
    return out;
}
static int text_constant(vpiHandle h) {
    return vpi_get(vpiType, h) == vpiConstant && vpi_get(vpiConstType, h) == vpiStringConst;
}
/* A variable of the running frame. */
static vpiHandle automatic(const char* name) {
    vpiHandle it = vpi_iterate(vpiAutomatics, vpi_handle(vpiFrame, NULL)), one, found = NULL;
    while (it && (one = vpi_scan(it)))
        if (!strcmp(vpi_get_str(vpiName, one), name)) found = one;
    return found;
}
/* The object that the first arguments name: itself, or a name, or "frame" and
 * the name of an automatic variable, and then numbers for vpi_handle_by_index. */
static vpiHandle target(int* next) {
    vpiHandle h = args[0];
    *next = 1;
    if (text_constant(h)) {
        char name[4096];
        snprintf(name, sizeof name, "%s", spelled(h));
        h = !strncmp(name, "frame ", 6) ? automatic(name + 6) : by_name(name, NULL);
        while (h && *next < count && !text_constant(args[*next]))
            h = vpi_handle_by_index(h, number(args[(*next)++]));
        if (!failed() && !h) vpi_printf("no object %s\n", name);
    }
    return h;
}
/* $is(argument, "name"): an argument is the object of that name. */
static PLI_INT32 is(PLI_BYTE8* unused) {
    vpiHandle h;
    (void)unused;
    arguments();
    h = vpi_handle_by_name(spelled(args[1]), NULL);
    vpi_printf("vpi %s %s %d %d\n", name_of(args[0]), value_of(args[0]),
               h && vpi_compare_objects(args[0], h), h && vpi_get(vpiType, h) != 0);
    failed();
    return 0;
}
/* $put(object, "value", mode[, delay]): writes a value. */
static PLI_INT32 put(PLI_BYTE8* unused) {
    int next, mode, kind;
    char given[4096];
    s_vpi_value v = {0};
    s_vpi_time delay = {vpiSimTime, 0, 0, 0};
    vpiHandle h;
    (void)unused;
    arguments();
    if (!(h = target(&next))) return 0;
    snprintf(given, sizeof given, "%s", spelled(args[next]));
    mode = number(args[next + 1]);
    if (next + 2 < count) delay.low = number(args[next + 2]);
    kind = declared(h);
    v.format = kind == vpiStringTypespec                                  ? vpiStringVal
               : kind == vpiRealTypespec || kind == vpiShortRealTypespec ? vpiRealVal
                                                                          : vpiBinStrVal;
    if (v.format == vpiRealVal)
        v.value.real = atof(given);
    else
        v.value.str = given;
    vpi_put_value(h, &v, next + 2 < count ? &delay : NULL, mode);
    failed();
    return 0;
}
static PLI_INT32 changed(p_cb_data cb) {
    int size = cb->reason == cbSizeChange;
    vpi_printf("%s %u %s", size ? "size" : "change", (unsigned)cb->time->low, cb->user_data);
    if (size)
        vpi_printf(" %d", vpi_get(vpiSize, cb->obj));
    else if (cb->value && cb->value->format == vpiBinStrVal)
        vpi_printf(" %s", cb->value->value.str);
    vpi_printf("\n");
    failed();
    return 0;
}
/* $keep(array) keeps a handle of its first element, and $kept reads it. */
static vpiHandle held;
static PLI_INT32 keep(PLI_BYTE8* unused) {
    (void)unused;
    arguments();
    held = vpi_handle_by_index(args[0], 0);
    failed();
    return 0;
}
static PLI_INT32 kept(PLI_BYTE8* unused) {
    int value = number(held);
    (void)unused;
    if (!failed()) vpi_printf("kept %d\n", value);
    return 0;
}
/* $watch(object, "label", reason): a callback on each change. */
static PLI_INT32 watch(PLI_BYTE8* unused) {
    int next;
    static s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_vpi_value value = {0};
    s_cb_data cb = {0};
    vpiHandle h;
    (void)unused;
    arguments();
    if (!(h = target(&next))) return 0;
    cb.user_data = strdup(spelled(args[next]));
    cb.reason = number(args[next + 1]);
    cb.cb_rtn = changed;
    cb.obj = h;
    cb.time = &time;
    value.format = vpiBinStrVal;
    if (cb.reason == cbValueChange) cb.value = &value;
    vpi_register_cb(&cb);
    failed();
    return 0;
}
/* The indices of an object, and those of an index that is a select. */
static void indices(vpiHandle h) {
    vpiHandle it = vpi_iterate(vpiIndex, h), one;
    while (it && (one = vpi_scan(it))) {
        int kind = vpi_get(vpiType, one);
        if (text_constant(one))
            vpi_printf(" \"%s\"", spelled(one));
        else
            vpi_printf(" %d", number(one));
        if (kind == vpiVarSelect || kind == vpiBitSelect) {
            vpi_printf(" (");
            indices(one);
            vpi_printf(" )");
        }
    }
}
/* $facts(object): its type, size, first bounds and indices. */
static PLI_INT32 facts(PLI_BYTE8* unused) {
    int next;
    vpiHandle h, it, one;
    (void)unused;
    arguments();
    if (!(h = target(&next))) return 0;
    vpi_printf("%s", name_of(h));
    vpi_printf(" %s", vpi_get_str(vpiType, h));
    vpi_printf(" size %d constant %d", vpi_get(vpiSize, h), vpi_get(vpiConstantSelect, h));
    it = vpi_iterate(vpiRange, h);
    vpi_printf(" ranges");
    while (it && (one = vpi_scan(it))) {
        vpiHandle left = vpi_handle(vpiLeftRange, one), right = vpi_handle(vpiRightRange, one);
        if (vpi_get(vpiSize, one) == 0)
            vpi_printf(left || right ? " wrong" : " empty");
        else {
            vpi_printf(" %d:", number(left));
            vpi_printf("%d", number(right));
        }
    }
    vpi_printf(" indices");
    indices(h);
    one = vpi_handle(vpiParent, h);
    vpi_printf(" in %s\n", one ? name_of(one) : "nothing");
    failed();
    return 0;
}
static void task(const char* name, PLI_INT32 (*call)(PLI_BYTE8*)) {
    s_vpi_systf_data data = {vpiSysTask, 0, (PLI_BYTE8*)name, call, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
static void start(void) {
    task("$walk", walks);
    task("$is", is);
    task("$put", put);
    task("$watch", watch);
    task("$facts", facts);
    task("$keep", keep);
    task("$kept", kept);
}
void (*vlog_startup_routines[])(void) = {start, 0};
