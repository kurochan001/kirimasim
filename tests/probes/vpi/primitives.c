/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $primitives(names...): the definitions of the user-defined primitives (IEEE
   1800-2023 37.36), the definition of each instance named, and what becomes of
   a write to it (38.34). */
#include "sv_vpi_user.h"
#include "vpi_user.h"
#include <stdio.h>

static const char* text(PLI_INT32 property, vpiHandle object) {
    const char* given = vpi_get_str(property, object);
    return given ? given : "-";
}
/* 38.15: two characters for each symbol, four symbols in an element. */
static void characters(vpiHandle entry) {
    s_vpi_value value = {vpiVectorVal, {0}};
    int count = (int)vpi_get(vpiSize, entry);
    vpi_get_value(entry, &value);
    if (value.format != vpiVectorVal) return;
    vpi_printf(" [%d]", count);
    for (int n = 0; n < (count - 1) / 4 * 4 + 4; ++n) {
        const s_vpi_vecval* at = &value.value.vector[n / 4];
        unsigned half = ((n % 4 < 2 ? at->aval : at->bval) >> (n % 2 ? 0 : 16)) & 0xffff;
        if (half) vpi_printf(" %c%c", (int)(half >> 8), half & 255 ? (int)(half & 255) : '_');
    }
}
static void show(vpiHandle definition) {
    static const PLI_INT32 other[] = {vpiBinStrVal,   vpiOctStrVal, vpiDecStrVal, vpiHexStrVal,
                                      vpiScalarVal,   vpiIntVal,    vpiRealVal,   vpiTimeVal,
                                      vpiStrengthVal, vpiObjTypeVal};
    vpiHandle parts, part, first = vpi_handle(vpiInitial, definition);
    vpi_printf("%s", text(vpiDefName, definition));
    vpi_printf(" %s %d %d:", text(vpiPrimType, definition), (int)vpi_get(vpiSize, definition),
               (int)vpi_get(vpiProtected, definition));
    parts = vpi_iterate(vpiIODecl, definition);
    while (parts && (part = vpi_scan(parts)))
        vpi_printf(" %s/%d/%d", text(vpiName, part), (int)vpi_get(vpiDirection, part),
                   vpi_compare_objects(vpi_handle(vpiUdpDefn, part), definition));
    if (first) {
        vpiHandle set = vpi_handle(vpiStmt, first);
        vpi_printf(" initial %s =", text(vpiName, vpi_handle(vpiLhs, set)));
        vpi_printf(" %s", text(vpiDecompile, vpi_handle(vpiRhs, set)));
        vpi_printf(" %d", vpi_compare_objects(vpi_handle(vpiUdpDefn, first), definition));
    }
    vpi_printf("\n");
    parts = vpi_iterate(vpiTableEntry, definition);
    while (parts && (part = vpi_scan(parts))) {
        s_vpi_value value = {vpiStringVal, {0}};
        int refused = 0;
        vpi_get_value(part, &value);
        vpi_printf("  %s", value.value.str);
        characters(part);
        for (unsigned n = 0; n < sizeof other / sizeof *other; ++n) {
            s_vpi_value none = {other[n], {0}};
            vpi_get_value(part, &none);
            refused += none.format == vpiSuppressVal && vpi_chk_error(NULL);
        }
        vpi_printf(" %d %d\n", refused,
                   vpi_compare_objects(vpi_handle(vpiUdpDefn, part), definition));
    }
}
static PLI_INT32 primitives(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle all = vpi_iterate(vpiUdpDefn, NULL), arguments = vpi_iterate(vpiArgument, call), one;
    (void)data;
    while (all && (one = vpi_scan(all)))
        show(one);
    while (arguments && (one = vpi_scan(arguments))) {
        s_vpi_value name = {vpiStringVal, {0}}, value = {vpiScalarVal, {0}};
        s_vpi_error_info error = {0};
        vpiHandle instance;
        int wrong;
        vpi_get_value(one, &name);
        vpi_printf("%s", name.value.str);
        instance = vpi_handle_by_name(name.value.str, NULL);
        vpi_printf(": %s", text(vpiDefName, instance));
        one = vpi_handle(vpiUdpDefn, instance);
        vpi_printf(" %s", one ? text(vpiDefName, one) : "-");
        value.value.scalar = vpi1;
        vpi_put_value(instance, &value, NULL, vpiNoDelay);
        wrong = vpi_chk_error(&error);
        vpi_printf(" write %s\n", wrong ? error.message : "done");
    }
    return 0;
}
static void start(void) {
    s_vpi_systf_data data = {vpiSysTask, 0, "$primitives", primitives, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {start, 0};
