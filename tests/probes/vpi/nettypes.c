/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $nettypes("<scope>"...): the nettype declarations of each scope (37.23).
   $nets("<name>"...): the net type of each net and of its parts (37.16). */
#include <stdio.h>
#include <string.h>

#include "sv_vpi_user.h"
#include "vpi_user.h"

static const char* next(vpiHandle arguments, char* path, size_t size) {
    vpiHandle argument = arguments != NULL ? vpi_scan(arguments) : NULL;
    s_vpi_value name;
    if (argument == NULL) return NULL;
    name.format = vpiStringVal;
    vpi_get_value(argument, &name);
    snprintf(path, size, "%s", name.value.str);
    return path;
}

static void failures(const char* where) {
    s_vpi_error_info info;
    if (vpi_chk_error(&info) != 0) vpi_printf(" !%s: %s", where, info.message);
}

/* What a relation gives: its type and its name. */
static void shown(const char* label, PLI_INT32 relation, vpiHandle h) {
    vpiHandle to = vpi_handle(relation, h);
    vpi_printf(" %s=", label);
    failures(label);
    if (to == NULL) {
        vpi_printf("-");
        return;
    }
    vpi_printf("%s", vpi_get_str(vpiType, to));
    vpi_printf(":%s", vpi_get_str(vpiName, to) != NULL ? vpi_get_str(vpiName, to) : "");
}

static PLI_INT32 nettypes(PLI_BYTE8* unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char path[256];
    (void)unused;
    while (next(arguments, path, sizeof path) != NULL) {
        vpiHandle scope = vpi_handle_by_name(path, NULL), all, one;
        vpi_printf("%s\n", path);
        all = vpi_iterate(vpiNettypeDecl, scope);
        while (all != NULL && (one = vpi_scan(all)) != NULL) {
            vpi_printf("  %s", vpi_get_str(vpiName, one));
            vpi_printf(" %s", vpi_get_str(vpiType, one));
            shown("typespec", vpiTypespec, one);
            shown("with", vpiWith, one);
            shown("alias", vpiNetTypedefAlias, one);
            vpi_printf(" line=%d", (int)vpi_get(vpiLineNo, one));
            failures("line");
            vpi_printf("\n");
        }
    }
    return 0;
}

static int counted(PLI_INT32 relation, vpiHandle h) {
    vpiHandle all = vpi_iterate(relation, h);
    int number = 0;
    while (all != NULL && vpi_scan(all) != NULL) ++number;
    return number;
}

static void net(vpiHandle h) {
    vpi_printf("%s", vpi_get_str(vpiFullName, h));
    vpi_printf(" %s", vpi_get_str(vpiNetType, h));
    vpi_printf("/%s", vpi_get_str(vpiResolvedNetType, h));
    vpi_printf(" drivers=%d", counted(vpiDriver, h));
    vpi_printf(" local=%d", counted(vpiLocalDriver, h));
    failures("net");
    vpi_printf("\n");
}

static PLI_INT32 nets(PLI_BYTE8* unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char path[256];
    (void)unused;
    while (next(arguments, path, sizeof path) != NULL) net(vpi_handle_by_name(path, NULL));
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
    add("$nettypes", nettypes);
    add("$nets", nets);
}

void (*vlog_startup_routines[])(void) = {setup, 0};
