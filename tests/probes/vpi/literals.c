// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/* What the literal arguments of a call are: $literals and the function
   $literals_of print the type, the kind, the size, the sign and the value of
   each argument, when the call is compiled and when it runs. */
#include <stddef.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static void show(const char* when) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle iterator = vpi_iterate(vpiArgument, call);
    vpiHandle object;
    int index = 0;
    while (iterator && (object = vpi_scan(iterator))) {
        s_vpi_value value = {0};
        const PLI_INT32 kind = vpi_get(vpiConstType, object);
        const char* name = kind > 0 ? vpi_get_str(vpiConstType, object) : "none";
        vpi_printf("%s %d type %s kind %s size %d signed %d value ", when, index++,
                   vpi_get(vpiType, object) == vpiConstant ? "constant" : "other",
                   name ? name : "null", (int)vpi_get(vpiSize, object),
                   (int)vpi_get(vpiSigned, object));
        value.format = kind == vpiRealConst || kind == vpiTimeConst ? vpiRealVal
                       : kind == vpiStringConst                      ? vpiStringVal
                                                                     : vpiBinStrVal;
        vpi_get_value(object, &value);
        if (value.format == vpiRealVal)
            vpi_printf("%g\n", value.value.real);
        else
            vpi_printf("%s\n", value.value.str);
    }
}
static PLI_INT32 compiled(PLI_BYTE8* data) {
    (void)data;
    show("compile");
    return 0;
}
static PLI_INT32 called(PLI_BYTE8* data) {
    if (strcmp(data, "function") == 0) {
        s_vpi_value value = {0};
        value.format = vpiIntVal;
        value.value.integer = 1;
        vpi_put_value(vpi_handle(vpiSysTfCall, NULL), &value, NULL, vpiNoDelay);
    }
    show("call");
    return 0;
}
static void enroll(void) {
    static char task[] = "task", function[] = "function";
    s_vpi_systf_data data = {vpiSysTask, 0, "$literals", called, compiled, NULL, task};
    vpi_register_systf(&data);
    data.type = vpiSysFunc;
    data.sysfunctype = vpiIntFunc;
    data.tfname = "$literals_of";
    data.user_data = function;
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {enroll, NULL};
