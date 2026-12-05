/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* Object types, ranges and iteration (VPI_SPEC.md, "Objects and
   iteration"). tools/gen_vpi_object_matrix.py holds the designs and the
   lines they print. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static int arguments(vpiHandle* out, int most) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    int n = 0;
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;)
        if (n < most) out[n++] = a;
    return n;
}

static int integer(vpiHandle handle) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(handle, &value);
    return value.value.integer;
}

static void text(vpiHandle argument, char* out, size_t size) {
    s_vpi_value value = {0};
    value.format = vpiStringVal;
    vpi_get_value(argument, &value);
    snprintf(out, size, "%s", value.value.str ? value.value.str : "");
}

static int level(void) {
    s_vpi_error_info info = {0};
    return vpi_chk_error(&info);
}

/* One object as a line: a range by its bounds, a scope by its type and
   full name, anything else by its type, full name and size. */
static void describe(vpiHandle object, char* out, size_t size) {
    const int type = vpi_get(vpiType, object);
    if (type == vpiRange) {
        snprintf(out, size, "range %d:%d size=%d", integer(vpi_handle(vpiLeftRange, object)),
                 integer(vpi_handle(vpiRightRange, object)), vpi_get(vpiSize, object));
        return;
    }
    const char* name = vpi_get_str(vpiFullName, object);
    switch (type) {
        case vpiModule:
        case vpiGenScope:
        case vpiNamedBegin:
        case vpiNamedFork:
        case vpiTask:
        case vpiFunction: snprintf(out, size, "%d %s", type, name ? name : "?"); return;
        default: break;
    }
    snprintf(out, size, "%d %s size=%d", type, name ? name : "?", vpi_get(vpiSize, object));
}

static int compare(const void* a, const void* b) { return strcmp(a, b); }

/* $vo_iter("parent", relation, ordered): the parent "" is NULL. The lines
   of a scope's children are sorted, so that the order of reflection rows
   does not matter; bits, ranges and elements keep theirs. */
static PLI_INT32 iterate(PLI_BYTE8* unused) {
    vpiHandle a[3];
    static char lines[64][128];
    (void)unused;
    if (arguments(a, 3) != 3) return 0;
    char parent[96];
    text(a[0], parent, sizeof parent);
    const int relation = integer(a[1]), ordered = integer(a[2]);
    vpiHandle object = parent[0] ? vpi_handle_by_name(parent, 0) : 0;
    vpiHandle it = vpi_iterate(relation, object);
    const int error = level();
    int n = 0;
    for (vpiHandle item; it && (item = vpi_scan(it)) != 0;)
        if (n < 64) describe(item, lines[n++], sizeof lines[0]);
    if (!ordered) qsort(lines, (size_t)n, sizeof lines[0], compare);
    vpi_printf("iter %s %d level=%d\n", parent[0] ? parent : "-", relation, error);
    for (int i = 0; i < n; ++i)
        vpi_printf("  %s\n", lines[i]);
    return 0;
}

/* $vo_type("name") and $vo_index("name", index): the object, or its
   element or bit, as one line. */
static PLI_INT32 type(PLI_BYTE8* unused) {
    vpiHandle a[1];
    char name[96], line[128];
    (void)unused;
    if (arguments(a, 1) != 1) return 0;
    text(a[0], name, sizeof name);
    vpiHandle object = vpi_handle_by_name(name, 0);
    if (!object) {
        vpi_printf("type %s missing\n", name);
        return 0;
    }
    describe(object, line, sizeof line);
    vpi_printf("type %s\n", line);
    return 0;
}

static PLI_INT32 index_of(PLI_BYTE8* unused) {
    vpiHandle a[2];
    char name[96], line[128];
    (void)unused;
    if (arguments(a, 2) != 2) return 0;
    text(a[0], name, sizeof name);
    vpiHandle element = vpi_handle_by_index(vpi_handle_by_name(name, 0), integer(a[1]));
    if (!element) {
        vpi_printf("index %s %d missing\n", name, integer(a[1]));
        return 0;
    }
    describe(element, line, sizeof line);
    vpi_printf("index %s\n", line);
    return 0;
}

/* $vo_arg(expression): the type and size of the argument. */
static PLI_INT32 argument(PLI_BYTE8* unused) {
    vpiHandle a[1];
    (void)unused;
    if (arguments(a, 1) != 1) return 0;
    vpi_printf("arg %d size=%d\n", vpi_get(vpiType, a[0]), vpi_get(vpiSize, a[0]));
    return 0;
}

/* $vo_format("name"): the format that vpiObjTypeVal picks. */
static PLI_INT32 format(PLI_BYTE8* unused) {
    vpiHandle a[1];
    char name[96];
    (void)unused;
    if (arguments(a, 1) != 1) return 0;
    text(a[0], name, sizeof name);
    s_vpi_value value = {0};
    value.format = vpiObjTypeVal;
    vpi_get_value(vpi_handle_by_name(name, 0), &value);
    vpi_printf("format %s %d\n", name, value.format);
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
    task("$vo_iter", iterate);
    task("$vo_type", type);
    task("$vo_index", index_of);
    task("$vo_format", format);
    task("$vo_arg", argument);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
