/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Prints the variables of type chandle that VPI finds (IEEE 1800-2023 37.17,
 * 6.14): $chandles("name", variable, ...) each by its name or as the argument that it
 * is, with its type, its typespec, whether its scope lists it, and what asking for a
 * value gives. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static const char* text(PLI_INT32 property, vpiHandle h) {
    const char* s = h ? vpi_get_str(property, h) : NULL;
    return s ? s : "-";
}
static int listed(vpiHandle h) {
    vpiHandle scope = vpi_handle(vpiScope, h);
    vpiHandle it = scope ? vpi_iterate(vpiVariables, scope) : NULL, one;
    int found = 0;
    while (it && (one = vpi_scan(it)))
        found += vpi_compare_objects(one, h);
    return found;
}
static void show(vpiHandle h, int depth) {
    vpiHandle type = vpi_handle(vpiTypespec, h), it, one;
    char value[80];
    s_vpi_value v = {vpiObjTypeVal, {0}};
    s_vpi_error_info error;
    const int kind = (int)vpi_get(vpiType, h);
    vpi_printf("%*s%s", 2 * depth, "", text(vpiType, h));
    vpi_printf(" %s", text(vpiFullName, h));
    vpi_printf(" typespec %s", text(vpiType, type));
    vpi_printf(" listed %d", listed(h));
    if (kind == vpiChandleVar)
        vpi_printf(" scalar %d vector %d", (int)vpi_get(vpiScalar, h), (int)vpi_get(vpiVector, h));
    if (vpi_chk_error(&error)) vpi_printf(" ERROR %s", error.message);
    if (kind == vpiChandleVar) {
        vpi_get_value(h, &v);
        if (vpi_chk_error(&error))
            snprintf(value, sizeof value, "%s", error.message);
        else
            snprintf(value, sizeof value, "a value of format %d", (int)v.format);
        vpi_printf(" (%s)", value);
    }
    vpi_printf("\n");
    if (kind == vpiArrayVar) {
        it = vpi_iterate(vpi_get(vpiArrayType, h) == vpiStaticArray ? vpiReg : vpiVarSelect, h);
        while (it && (one = vpi_scan(it)))
            show(one, depth + 1);
    }
}
static PLI_INT32 chandles(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one, h;
    (void)data;
    while (it && (one = vpi_scan(it))) {
        char name[80];
        s_vpi_value v = {vpiStringVal, {0}};
        if (vpi_get(vpiType, one) != vpiConstant) {
            show(one, 0);
            continue;
        }
        vpi_get_value(one, &v);
        snprintf(name, sizeof name, "%s", v.value.str);
        h = vpi_handle_by_name(name, NULL);
        if (h)
            show(h, 0);
        else
            vpi_printf("%s: none\n", name);
    }
    return 0;
}
static void enter(void) {
    s_vpi_systf_data task = {vpiSysTask, 0, "$chandles", chandles, NULL, NULL, NULL};
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {enter, 0};
