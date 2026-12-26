/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * $reals(...): each argument, real or shortreal, with its type, its value as a
 * number, an integer, a string and the format of the object, and a write of 7.25
 * (IEEE 1800-2023 37.17, 37.42, 38.15, 38.34). */
#include <stdio.h>
#include <sv_vpi_user.h>

static PLI_INT32 reals(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one;
    static const PLI_INT32 formats[] = {vpiRealVal, vpiIntVal, vpiStringVal, vpiObjTypeVal};
    (void)data;
    while (it && (one = vpi_scan(it))) {
        s_vpi_value given = {vpiRealVal, {0}};
        vpi_printf("%s", vpi_get_str(vpiType, one));
        for (unsigned i = 0; i < sizeof formats / sizeof *formats; ++i) {
            s_vpi_value v = {formats[i], {0}};
            vpi_get_value(one, &v);
            if (vpi_chk_error(NULL))
                vpi_printf(" error");
            else if (v.format == vpiRealVal)
                vpi_printf(" %g", v.value.real);
            else if (v.format == vpiIntVal)
                vpi_printf(" %d", (int)v.value.integer);
            else if (v.format == vpiStringVal)
                vpi_printf(" \"%s\"", v.value.str);
            else
                vpi_printf(" format %d", (int)v.format);
        }
        given.value.real = 7.25;
        vpi_put_value(one, &given, NULL, vpiNoDelay);
        vpi_printf("%s\n", vpi_chk_error(NULL) ? " refused" : " written");
    }
    return 0;
}
static void enter(void) {
    s_vpi_systf_data task = {vpiSysTask, 0, "$reals", reals, NULL, NULL, NULL};
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {enter, 0};
