/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * $methods("interface", ...): what each interface declares of the tasks and
 * functions that modules define (IEEE 1800-2023 37.8), and which routine each
 * call of the design names (37.42). */
#include <stdio.h>
#include <string.h>

#include "sv_vpi_user.h"

static const char* text(PLI_INT32 property, vpiHandle object) {
    const char* found = vpi_get_str(property, object);
    return found ? found : "none";
}

static void routines(vpiHandle declaration, PLI_INT32 type, const char* what) {
    vpiHandle first = vpi_handle(type, declaration), all = vpi_iterate(type, declaration), one;
    int position = 0;
    while (all && (one = vpi_scan(all))) {
        vpiHandle arguments = vpi_iterate(vpiIODecl, one), argument;
        vpi_printf("  %s %s", what, text(vpiFullName, one));
        while (arguments && (argument = vpi_scan(arguments)))
            vpi_printf(" (%s)", text(vpiName, argument));
        vpi_printf(", first %d, instance %s\n",
                   position++ == 0 ? (int)vpi_compare_objects(first, one) : (int)(first == NULL),
                   text(vpiFullName, vpi_handle(vpiInstance, one)));
    }
    if (position == 0 && first) vpi_printf("  one %s but not many\n", what);
}

static void calls(vpiHandle around) {
    vpiHandle processes = vpi_iterate(vpiProcess, around), process, statements, call;
    while (processes && (process = vpi_scan(processes))) {
        vpiHandle body = vpi_handle(vpiStmt, process);
        statements = vpi_iterate(vpiStmt, body);
        while (statements && (call = vpi_scan(statements))) {
            const PLI_INT32 type = vpi_get(vpiType, call);
            if (type != vpiTaskCall && type != vpiFuncCall) continue;
            vpiHandle routine = vpi_handle(type == vpiTaskCall ? vpiTask : vpiFunction, call);
            vpi_printf("%s of ", text(vpiType, call));
            vpi_printf("%s\n", routine ? text(vpiFullName, routine) : "no one routine");
        }
    }
}

static PLI_INT32 methods(PLI_BYTE8* unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), argument;
    (void)unused;
    while (arguments && (argument = vpi_scan(arguments))) {
        s_vpi_value value = {.format = vpiStringVal};
        char name[128];
        vpiHandle interface, declarations, declaration;
        vpi_get_value(argument, &value);
        snprintf(name, sizeof name, "%s", value.value.str);
        interface = vpi_handle_by_name(name, NULL);
        declarations = vpi_iterate(vpiInterfaceTfDecl, interface);
        vpi_printf("%s: %s\n", name, declarations ? "declares" : "declares none");
        while (declarations && (declaration = vpi_scan(declarations))) {
            vpi_printf(" %s", text(vpiType, declaration));
            vpi_printf(" %s, line %d, instance %d, parent %d\n", text(vpiAccessType, declaration),
                       (int)vpi_get(vpiLineNo, declaration),
                       (int)vpi_compare_objects(vpi_handle(vpiInstance, declaration), interface),
                       (int)vpi_compare_objects(vpi_handle(vpiScope, declaration), interface));
            routines(declaration, vpiTask, "task");
            routines(declaration, vpiFunction, "function");
        }
    }
    calls(vpi_handle(vpiScope, vpi_handle(vpiSysTfCall, NULL)));
    return 0;
}

static void start(void) {
    s_vpi_systf_data task = {.type = vpiSysTask, .tfname = "$methods", .calltf = methods};
    vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = {start, NULL};
