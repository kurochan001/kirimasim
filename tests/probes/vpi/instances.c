/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $instances: what directives and configurations give each instance (IEEE
   1800-2023 37.10, 22.8, 22.9, 33.7), from the top ones down, and the default
   net type of each package. */
#include "sv_vpi_user.h"
#include "vpi_user.h"
#include <stdio.h>

static void property(PLI_INT32 number, vpiHandle object) {
    const char* text = vpi_get_str(number, object);
    vpi_printf(" %s", text ? text : "-");
}
static void show(vpiHandle one) {
    static const PLI_INT32 kinds[] = {vpiModule, vpiInterface, vpiProgram};
    vpi_printf("%s", vpi_get_str(vpiFullName, one));
    property(vpiDefNetType, one);
    property(vpiUnconnDrive, one);
    property(vpiDefDelayMode, one);
    vpi_printf(" %d %d", (int)vpi_get(vpiProtected, one), (int)vpi_get(vpiTop, one));
    property(vpiLibrary, one);
    property(vpiCell, one);
    property(vpiConfig, one);
    vpi_printf("\n");
    for (int k = 0; k < 3; ++k) {
        vpiHandle parts = vpi_iterate(kinds[k], one), part;
        while (parts && (part = vpi_scan(parts)))
            show(part);
    }
}
static PLI_INT32 instances(PLI_BYTE8* data) {
    vpiHandle all = vpi_iterate(vpiInstance, NULL), one;
    (void)data;
    while (all && (one = vpi_scan(all)))
        if (vpi_get(vpiType, one) != vpiPackage)
            show(one);
        else if (!vpi_get(vpiUnit, one)) {
            vpi_printf("%s", vpi_get_str(vpiFullName, one));
            property(vpiDefNetType, one);
            vpi_printf("\n");
        }
    return 0;
}
static void start(void) {
    s_vpi_systf_data data = {vpiSysTask, 0, "$instances", instances, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {start, 0};
