/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $nets("<name>"...): each net, its parts through vpiElement and vpiMember, and
   what 37.16 and 37.24 say of them, one line each. */
#include <stdio.h>
#include <string.h>

#include "sv_vpi_user.h"
#include "vpi_user.h"

static void errors(const char* where) {
    s_vpi_error_info info;
    if (vpi_chk_error(&info) != 0) vpi_printf("!%s", where);
}

static void text(vpiHandle h) {
    const char* name = h != NULL ? vpi_get_str(vpiFullName, h) : NULL;
    vpi_printf("%s", name != NULL ? name : "-");
}

static void ranges(vpiHandle h) {
    vpiHandle all = vpi_iterate(vpiRange, h), range;
    while (all != NULL && (range = vpi_scan(all)) != NULL) {
        s_vpi_value left, right;
        left.format = right.format = vpiIntVal;
        vpi_get_value(vpi_handle(vpiLeftRange, range), &left);
        vpi_get_value(vpi_handle(vpiRightRange, range), &right);
        vpi_printf("[%d:%d]", (int)left.value.integer, (int)right.value.integer);
    }
}

static void value(vpiHandle h) {
    s_vpi_value now;
    now.format = vpiBinStrVal;
    vpi_get_value(h, &now);
    if (vpi_chk_error(NULL) != 0)
        vpi_printf("-");
    else
        vpi_printf("%s", now.value.str);
}

static void show(vpiHandle h, int depth) {
    const PLI_INT32 relations[] = {vpiElement, vpiMember};
    vpiHandle type, parts, part;
    const int kind = vpi_get(vpiType, h);
    int i;
    vpi_printf("%d ", depth);
    text(h);
    vpi_printf(" %s size=%d", vpi_get_str(vpiType, h), (int)vpi_get(vpiSize, h));
    errors("size");
    if (kind == vpiInterconnectArray) vpi_printf(" packed=%d", (int)vpi_get(vpiPacked, h));
    errors("packed");
    vpi_printf(" %s", vpi_get_str(vpiNetType, h));
    vpi_printf("/%s", vpi_get_str(vpiResolvedNetType, h));
    errors("net type");
    vpi_printf(" ranges=");
    ranges(h);
    errors("ranges");
    type = vpi_handle(vpiTypespec, h);
    errors("typespec");
    vpi_printf(" type=%s", type != NULL ? vpi_get_str(vpiType, type) : "-");
    vpi_printf(" sim=");
    part = vpi_handle(vpiSimNet, h);
    errors("simulated");
    text(part);
    if (part != NULL && !vpi_compare_objects(part, vpi_handle(vpiSimNet, part)))
        vpi_printf("(is not simulated)");
    vpi_printf(" value=");
    value(h);
    vpi_printf("\n");
    for (i = 0; i < 2; ++i) {
        parts = vpi_iterate(relations[i], h);
        if (vpi_chk_error(NULL) != 0) continue;
        while (parts != NULL && (part = vpi_scan(parts)) != NULL) show(part, depth + 1);
    }
}

static PLI_INT32 nets(PLI_BYTE8* unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), argument;
    (void)unused;
    while (arguments != NULL && (argument = vpi_scan(arguments)) != NULL) {
        s_vpi_value name;
        char path[256];
        vpiHandle h;
        name.format = vpiStringVal;
        vpi_get_value(argument, &name);
        snprintf(path, sizeof path, "%s", name.value.str);
        h = vpi_handle_by_name(path, NULL);
        if (h != NULL)
            show(h, 0);
        else
            vpi_printf("0 %s is missing\n", path);
    }
    return 0;
}

/* The object that the next argument names, by its name and its indices. */
static vpiHandle target(vpiHandle* arguments, char* path, size_t size) {
    s_vpi_value name;
    vpiHandle argument;
    if (*arguments == NULL) *arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    argument = vpi_scan(*arguments);
    name.format = vpiStringVal;
    vpi_get_value(argument, &name);
    snprintf(path, size, "%s", name.value.str);
    return vpi_handle_by_name(path, NULL);
}

static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("%s is %s\n", vpi_get_str(vpiFullName, data->obj), data->value->value.str);
    return 0;
}

static PLI_INT32 watch(PLI_BYTE8* unused) {
    static s_vpi_time time = {vpiSuppressTime, 0, 0, 0};
    static s_vpi_value value = {vpiBinStrVal, {0}};
    s_cb_data data = {0};
    vpiHandle arguments = NULL;
    char path[256];
    (void)unused;
    data.reason = cbValueChange;
    data.cb_rtn = changed;
    data.obj = target(&arguments, path, sizeof path);
    data.time = &time;
    data.value = &value;
    if (vpi_register_cb(&data) == NULL) vpi_printf("refused %s\n", path);
    vpi_free_object(arguments);
    return 0;
}

static PLI_INT32 force(PLI_BYTE8* unused) {
    vpiHandle arguments = NULL, h;
    s_vpi_value value;
    char path[256];
    (void)unused;
    h = target(&arguments, path, sizeof path);
    value.format = vpiIntVal;
    vpi_get_value(vpi_scan(arguments), &value);
    vpi_free_object(arguments);
    vpi_put_value(h, &value, NULL, vpiForceFlag);
    if (vpi_chk_error(NULL) != 0) vpi_printf("refused %s\n", path);
    return 0;
}

static PLI_INT32 release(PLI_BYTE8* unused) {
    vpiHandle arguments = NULL, h;
    s_vpi_value value;
    char path[256];
    (void)unused;
    h = target(&arguments, path, sizeof path);
    vpi_free_object(arguments);
    value.format = vpiBinStrVal;
    vpi_put_value(h, &value, NULL, vpiReleaseFlag);
    if (vpi_chk_error(NULL) != 0) vpi_printf("refused %s\n", path);
    return 0;
}

/* The net that each is simulated as, and the type of that. */
static PLI_INT32 simulated(PLI_BYTE8* unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), argument;
    (void)unused;
    while (arguments != NULL && (argument = vpi_scan(arguments)) != NULL) {
        s_vpi_value name;
        vpiHandle h, net;
        name.format = vpiStringVal;
        vpi_get_value(argument, &name);
        vpi_printf("%s", name.value.str);
        h = vpi_handle_by_name(name.value.str, NULL);
        net = vpi_handle(vpiSimNet, h);
        if (vpi_chk_error(NULL) != 0) {
            vpi_printf(" refused\n");
            continue;
        }
        vpi_printf(" %s", vpi_get_str(vpiResolvedNetType, h));
        vpi_printf(" ");
        text(net);
        vpi_printf("\n");
    }
    return 0;
}

/* The drivers, the loads and the ports of each net, by type and place. */
static PLI_INT32 joined(PLI_BYTE8* unused) {
    static const PLI_INT32 relations[] = {vpiDriver, vpiLoad, vpiLocalDriver, vpiPorts,
                                          vpiPortInst};
    static const char* const names[] = {"driver", "load", "local driver", "port", "instance port"};
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), argument;
    (void)unused;
    while (arguments != NULL && (argument = vpi_scan(arguments)) != NULL) {
        s_vpi_value name;
        char path[256];
        vpiHandle h;
        int i;
        name.format = vpiStringVal;
        vpi_get_value(argument, &name);
        snprintf(path, sizeof path, "%s", name.value.str);
        h = vpi_handle_by_name(path, NULL);
        for (i = 0; i < 5; ++i) {
            vpiHandle all = vpi_iterate(relations[i], h), one;
            if (vpi_chk_error(NULL) != 0) vpi_printf("%s: refused %s\n", path, names[i]);
            while (all != NULL && (one = vpi_scan(all)) != NULL) {
                const int type = vpi_get(vpiType, one);
                vpi_printf("%s: %s %s", path, names[i], vpi_get_str(vpiType, one));
                if (type == vpiPort)
                    vpi_printf(" %s\n", vpi_get_str(vpiName, one));
                else
                    vpi_printf(" at %d\n", (int)vpi_get(vpiLineNo, one));
            }
        }
    }
    return 0;
}

/* The type of an object for an application of 1364-2005 and now (36.12). */
extern PLI_INT32 vpi_get_1364v2005(PLI_INT32 property, vpiHandle object);
static PLI_INT32 editions(PLI_BYTE8* unused) {
    vpiHandle arguments = NULL, h;
    char path[256];
    (void)unused;
    h = target(&arguments, path, sizeof path);
    vpi_free_object(arguments);
    vpi_printf("%s %d %d\n", path, (int)vpi_get_1364v2005(vpiType, h), (int)vpi_get(vpiType, h));
    return 0;
}

/* How many objects of each type of 37.24 a module has. */
static PLI_INT32 count(PLI_BYTE8* unused) {
    const PLI_INT32 types[] = {vpiInterconnectNet, vpiInterconnectArray, vpiNetArray};
    vpiHandle top = vpi_scan(vpi_iterate(vpiModule, NULL));
    int i;
    (void)unused;
    vpi_printf("count");
    for (i = 0; i < 3; ++i) {
        vpiHandle all = vpi_iterate(types[i], top);
        int number = 0;
        while (all != NULL && vpi_scan(all) != NULL) ++number;
        vpi_printf(" %d", number);
    }
    vpi_printf("\n");
    return 0;
}

static void add(const char* name, PLI_INT32 (*routine)(PLI_BYTE8*)) {
    s_vpi_systf_data data;
    memset(&data, 0, sizeof data);
    data.type = vpiSysTask;
    data.tfname = (PLI_BYTE8*)name;
    data.calltf = routine;
    vpi_register_systf(&data);
}

static void setup(void) {
    add("$nets", nets);
    add("$count", count);
    add("$sims", simulated);
    add("$joined", joined);
    add("$editions", editions);
    add("$watch", watch);
    add("$force", force);
    add("$free", release);
}

void (*vlog_startup_routines[])(void) = {setup, 0};
