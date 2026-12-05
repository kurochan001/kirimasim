/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* A VPI library that is loaded but idle (P5.6 "Done when"): it registers
   one system task that the measured designs never call, and nothing else. */
#include <vpi_user.h>

static PLI_INT32 never(PLI_BYTE8* unused) {
    (void)unused;
    return 0;
}

static void startup(void) {
    s_vpi_systf_data data = {0};
    data.type = vpiSysTask;
    data.tfname = (PLI_BYTE8*)"$p5_idle_never_called";
    data.calltf = never;
    vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
