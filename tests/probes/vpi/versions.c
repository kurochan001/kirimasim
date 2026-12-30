/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "vpi_user.h"
#include <stddef.h>

#define TEXT_OF_(name) #name
#define TEXT_OF(name) TEXT_OF_(name)

extern PLI_INT32 version_callback(p_cb_data);

static void install(void) {
    s_cb_data cb = {cbStartOfSimulation, version_callback, NULL, NULL, NULL, 0, NULL};
    vpi_printf("start %s %s\n", TEXT_OF(vpi_get), TEXT_OF(vpi_register_cb));
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {install, NULL};
