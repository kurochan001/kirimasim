/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "sv_vpi_user.h"
#include <stddef.h>
#include <string.h>

static void inspect(const char* label, vpiHandle scope) {
    vpiHandle it = scope ? vpi_iterate(vpiInterfaceDecl, scope) : NULL;
    if (it && (vpi_get(vpiIteratorType, it) != vpiInterfaceDecl ||
               !vpi_compare_objects(scope, vpi_handle(vpiUse, it))))
        vpi_printf("iterator mismatch\n");
    int count = 0, refs = 0, vars = 0, names = 0;
    vpiHandle first = NULL, item;
    while (it && (item = vpi_scan(it))) {
        int type = vpi_get(vpiType, item);
        const char* name = vpi_get_str(vpiType, item);
        if (!first) first = item;
        ++count;
        refs += type == vpiRefObj && name && !strcmp(name, "vpiRefObj");
        vars += type == vpiVirtualInterfaceVar && name && !strcmp(name, "vpiVirtualInterfaceVar");
        if (vpi_get_str(vpiName, item)) ++names;
    }
    if (first) {
        it = vpi_iterate(vpiInterfaceDecl, scope);
        if (!it || !vpi_compare_objects(first, vpi_scan(it))) vpi_printf("changed\n");
        if (it) vpi_free_object(it);
    }
    vpi_printf("%s %d %d %d %d %d\n", label, scope != NULL, count, refs, vars, names);
}

static PLI_INT32 fields(PLI_BYTE8* data) {
    (void)data;
    vpiHandle top = vpi_handle_by_name("top", NULL);
    vpiHandle classes = vpi_iterate(vpiClassDefn, top);
    vpiHandle cls = classes ? vpi_scan(classes) : NULL;
    vpiHandle object = vpi_handle_by_name("top.reader", NULL);
    inspect("class", cls);
    inspect("type", object ? vpi_handle(vpiTypespec, object) : NULL);
    inspect("module", top);
    if (classes) vpi_free_object(classes);
    return 0;
}

#ifndef FIELD_TASK
#define FIELD_TASK "$fields"
#endif
static void start(void) {
    s_vpi_systf_data task = {0};
    task.type = vpiSysTask;
    task.tfname = FIELD_TASK;
    task.calltf = fields;
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {start, NULL};
