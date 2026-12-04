// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stddef.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static void list(PLI_INT32 relation, vpiHandle scope, const char* label) {
    vpiHandle members = vpi_iterate(relation, scope);
    if (!members) return;
    vpiHandle partial = vpi_iterate(relation, scope);
    if (!partial || !vpi_scan(partial) || !vpi_release_handle(partial)) {
        vpi_printf("iterator release failed\n");
        return;
    }
    for (vpiHandle item; (item = vpi_scan(members));) {
        vpi_printf("%s %s\n", label, vpi_get_str(vpiFullName, item));
        if (relation == vpiVariables) {
            vpiHandle enclosing = vpi_handle(vpiInstance, item);
            if (!enclosing) {
                vpi_printf("missing containing module\n");
                continue;
            }
            vpi_printf("owner %s\n", vpi_get_str(vpiFullName, enclosing));
        }
        if (relation == vpiInstance || relation == vpiGenScope) {
            list(vpiVariables, item, "variable");
            list(vpiLogicNet, item, "net");
            list(vpiInstance, item, "module");
            list(vpiGenScope, item, "generate");
        }
    }
}
static PLI_INT32 inspect(p_cb_data data) {
    (void)data;
    list(vpiInstance, NULL, "module");
    char name[] = "top.flag";
    vpiHandle a = vpi_handle_by_name(name, NULL);
    vpiHandle b = vpi_handle_by_name(name, NULL);
    if (!a || !b || vpi_get(vpiType, a) != vpiLogicVar || !vpi_release_handle(a) ||
        vpi_get(vpiType, b) != vpiLogicVar || !vpi_free_object(b))
        vpi_printf("static object release failed\n");
    return 0;
}
static void startup(void) {
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = inspect;
    vpi_register_cb(&cb);
}
void (*vlog_startup_routines[])(void) = {startup, NULL};
