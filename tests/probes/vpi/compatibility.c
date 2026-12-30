/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "sv_vpi_user.h"
#include <stddef.h>

static PLI_INT32 mode(PLI_BYTE8* data) {
    (void)data;
    int first = vpi_get(vpiCompatibilityMode, NULL);
    vpiHandle top = vpi_handle_by_name("top", NULL);
    int module = top && vpi_get(vpiType, top) == vpiModule;
    vpiHandle net = vpi_handle_by_name("top.n", NULL);
    vpi_printf("mode %d module %d net %d again %d\n", first, module, (int)vpi_get(vpiType, net),
               (int)vpi_get(vpiCompatibilityMode, NULL));
    return 0;
}

static void start(void) {
    s_vpi_systf_data entry = {0};
    entry.type = vpiSysTask;
    entry.tfname = "$mode";
    entry.calltf = mode;
    vpi_register_systf(&entry);
}
void (*vlog_startup_routines[])(void) = {start, NULL};
