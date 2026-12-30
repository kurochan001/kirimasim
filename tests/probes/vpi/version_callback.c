/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "sv_vpi_user.h"
#include <stddef.h>

#define TEXT_OF_(name) #name
#define TEXT_OF(name) TEXT_OF_(name)

PLI_INT32 version_callback(p_cb_data data) {
    (void)data;
    vpiHandle top = vpi_handle_by_name("top", NULL);
    vpi_printf("callback %s %s %d\n", TEXT_OF(vpi_get), TEXT_OF(vpi_handle_by_name),
               top && vpi_get(vpiType, top) == vpiModule);
    return 0;
}
