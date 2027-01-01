/* Copyright (c) 2027 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "sv_vpi_user.h"
#include <stddef.h>

static PLI_INT32 examine(PLI_BYTE8* data) {
    (void)data;
    vpiHandle top = vpi_handle_by_name("top", NULL);
    vpiHandle bank = vpi_handle_by_name("top.bank", NULL);
    vpiHandle arrays = vpi_iterate(vpiRegArray, top);
    int count = 0;
    while (arrays && vpi_scan(arrays))
        ++count;
    int mode = vpi_get(vpiCompatibilityMode, NULL);
    int type = vpi_get(vpiType, bank);
    const char* name = vpi_get_str(vpiType, bank);
    vpi_printf("%s %d %d %s %d\n", CLIENT, mode, type, name ? name : "-", count);
    return 0;
}

static void install(void) {
    s_vpi_systf_data entry = {0};
    entry.type = vpiSysTask;
    entry.tfname = CLIENT;
    entry.calltf = examine;
    vpi_printf("start %s %d\n", CLIENT, (int)vpi_get(vpiCompatibilityMode, NULL));
    vpi_register_systf(&entry);
}

void (*vlog_startup_routines[])(void) = {install, NULL};
