/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $routines(names...): what VPI says of tasks and functions (IEEE 1800-2023
   37.41): kind, access, version and name of the foreign language interface,
   pure, context, size, the variable of the result and the io declarations. */
#include "sv_vpi_user.h"
#include "vpi_user.h"
#include <stdio.h>
#include <string.h>

static const char* text(PLI_INT32 property, vpiHandle object) {
    const char* given = vpi_get_str(property, object);
    return given ? given : "-";
}
/* What a compilation unit declares has no way by name (37.10, detail 6). */
static vpiHandle find(const char* name) {
    vpiHandle units, unit, routines, one;
    if (strncmp(name, "$unit::", 7) != 0) return vpi_handle_by_name((PLI_BYTE8*)name, NULL);
    units = vpi_iterate(vpiInstance, NULL);
    while (units && (unit = vpi_scan(units))) {
        routines = vpi_get(vpiUnit, unit) ? vpi_iterate(vpiTaskFunc, unit) : NULL;
        while (routines && (one = vpi_scan(routines)))
            if (strcmp(vpi_get_str(vpiName, one), name + 7) == 0) return one;
    }
    return NULL;
}
static PLI_INT32 show(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle arguments = vpi_iterate(vpiArgument, call), one, part;
    (void)data;
    while ((one = vpi_scan(arguments))) {
        s_vpi_value value = {vpiStringVal, {0}};
        char name[128];
        vpiHandle routine, declarations;
        vpi_get_value(one, &value);
        snprintf(name, sizeof name, "%s", value.value.str);
        routine = find(name);
        if (!routine) {
            vpi_printf("%s: none\n", name);
            continue;
        }
        vpi_printf("%s: %s", name, text(vpiType, routine));
        vpi_printf(" %s", vpi_get(vpiAccessType, routine) ? text(vpiAccessType, routine) : "-");
        vpi_printf(" %s", vpi_get(vpiDPICStr, routine) ? text(vpiDPICStr, routine) : "-");
        vpi_printf(" as %s", text(vpiDPICIdentifier, routine));
        vpi_printf(" pure %d context %d", (int)vpi_get(vpiDPIPure, routine),
                   (int)vpi_get(vpiDPIContext, routine));
        if (vpi_get(vpiType, routine) == vpiFunction) {
            vpi_printf(" size %d", (int)vpi_get(vpiSize, routine));
            part = vpi_handle(vpiReturn, routine);
            vpi_printf(" result %s", part ? text(vpiType, part) : "-");
        }
        declarations = vpi_iterate(vpiIODecl, routine);
        while (declarations && (part = vpi_scan(declarations))) {
            vpi_printf(" %s:%d", text(vpiName, part), (int)vpi_get(vpiDirection, part));
            if (vpi_handle(vpiModport, part)) vpi_printf(" !modport");
        }
        vpi_printf("\n");
    }
    return 0;
}
static void start(void) {
    s_vpi_systf_data data = {vpiSysTask, 0, "$routines", show, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {start, 0};
