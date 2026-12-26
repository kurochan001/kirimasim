/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * $calls(...): the calls of the object model (IEEE 1800-2023 37.42) that are its
 * arguments, the right sides of the assignments of the block "table" and its
 * statements, each with vpiFuncType, vpiUserDefn and its registration. The calls
 * of the functions $int, $real, $time_, $sized, $signed and of the task $task are
 * registered here. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static int isCall(PLI_INT32 type) {
    return type == vpiFuncCall || type == vpiSysFuncCall || type == vpiMethodFuncCall ||
           type == vpiTaskCall || type == vpiSysTaskCall || type == vpiMethodTaskCall;
}
static void property(PLI_INT32 which, const char* name, vpiHandle h) {
    const PLI_INT32 value = vpi_get(which, h);
    if (vpi_chk_error(NULL))
        vpi_printf(" -");
    else if (which == vpiFuncType)
        vpi_printf(" %s", vpi_get_str(vpiFuncType, h));
    else
        vpi_printf(" %s%d", name, (int)value);
}
static void call(vpiHandle h) {
    s_vpi_systf_data info;
    vpiHandle routine;
    if (!h || !isCall(vpi_get(vpiType, h))) return;
    vpi_printf("%d %s", (int)vpi_get(vpiLineNo, h), vpi_get_str(vpiType, h));
    property(vpiFuncType, "", h);
    property(vpiUserDefn, "user ", h);
    routine = vpi_handle(vpiUserSystf, h);
    vpi_chk_error(NULL);
    if (routine) {
        memset(&info, 0, sizeof info);
        vpi_get_systf_info(routine, &info);
        vpi_printf(" %s", info.tfname);
        memset(&info, 0, sizeof info);
        vpi_get_systf_info(h, &info);
        vpi_printf(" %s", info.tfname ? info.tfname : "(none)");
    }
    vpi_printf("\n");
}
static PLI_INT32 calls(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one;
    (void)data;
    vpi_printf("arguments\n");
    while (it && (one = vpi_scan(it)))
        call(one);
    vpi_printf("statements\n");
    it = vpi_iterate(vpiStmt, vpi_handle_by_name("top.table_", NULL));
    while (it && (one = vpi_scan(it)))
        call(vpi_get(vpiType, one) == vpiAssignment ? vpi_handle(vpiRhs, one) : one);
    return 0;
}
static PLI_INT32 nothing(PLI_BYTE8* data) {
    (void)data;
    return 0;
}
static PLI_INT32 twelve(PLI_BYTE8* data) {
    (void)data;
    return 12;
}
static void enter(void) {
    static const struct {
        PLI_INT32 type, function;
        const char* name;
        PLI_INT32 (*size)(PLI_BYTE8*);
    } rows[] = {{vpiSysFunc, vpiIntFunc, "$int", NULL},
                {vpiSysFunc, vpiRealFunc, "$real", NULL},
                {vpiSysFunc, vpiTimeFunc, "$time_", NULL},
                {vpiSysFunc, vpiSizedFunc, "$sized", twelve},
                {vpiSysFunc, vpiSizedSignedFunc, "$signed_", twelve},
                {vpiSysTask, 0, "$task", NULL}};
    s_vpi_systf_data main_ = {vpiSysTask, 0, "$calls", calls, NULL, NULL, NULL};
    vpi_register_systf(&main_);
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; ++i) {
        s_vpi_systf_data data = {rows[i].type, rows[i].function, NULL, nothing,
                                 NULL,         rows[i].size,     NULL};
        data.tfname = (PLI_BYTE8*)rows[i].name;
        vpi_register_systf(&data);
    }
}
void (*vlog_startup_routines[])(void) = {enter, 0};
