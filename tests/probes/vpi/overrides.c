// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// IEEE 1800-2023 36.3.2: replace tasks and functions, but not timing checks.
#include "vpi_user.h"

static PLI_INT32 invoke(PLI_BYTE8* name) {
    vpi_printf("called %s\n", name);
    vpiHandle site = vpi_handle(vpiSysTfCall, 0);
    if (vpi_get(vpiType, site) == vpiSysFuncCall) {
        s_vpi_value value = {.format = vpiIntVal};
        value.value.integer = 29;
        vpi_put_value(site, &value, 0, vpiNoDelay);
    }
    return 0;
}

#ifndef CHECK_NAME
static PLI_INT32 width(PLI_BYTE8* name) {
    (void)name;
    return 13;
}
#endif

static void startup(void) {
#ifdef CHECK_NAME
    s_vpi_systf_data accepted = {.type = vpiSysTask,
                                 .tfname = "$accepted_task",
                                 .calltf = invoke,
                                 .user_data = "$accepted_task"};
    vpi_register_systf(&accepted);
    s_vpi_systf_data invalid = {.type = vpiSysTask, .tfname = CHECK_NAME, .calltf = invoke};
    vpi_register_systf(&invalid);
#else
    PLI_BYTE8* tasks[] = {"$write", "$display", "$finish", "$stop"};
    PLI_BYTE8* functions[] = {"$random", "$size", "$signed", "$unsigned"};
    for (int i = 0; i < 4; ++i) {
        s_vpi_systf_data task = {.type = vpiSysTask, .tfname = tasks[i],
                                 .calltf = invoke, .user_data = tasks[i]};
        s_vpi_systf_data func = {.type = vpiSysFunc, .tfname = functions[i],
                                 .sysfunctype = vpiSizedFunc, .sizetf = width,
                                 .calltf = invoke, .user_data = functions[i]};
        vpi_register_systf(&task);
        vpi_register_systf(&func);
    }
#endif
}

void (*vlog_startup_routines[])(void) = {startup, 0};
