// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <vpi_user.h>

static PLI_INT32 read_bank(PLI_BYTE8* data) {
    (void)data;
    vpiHandle bank = vpi_handle_by_name((PLI_BYTE8*)"top.bank", 0);
    PLI_INT32 start[] = {2, 1};
    s_vpi_arrayvalue values = {0};

    values.format = vpiIntVal;
    vpi_get_value_array(bank, &values, start, 4);
    if (vpi_chk_error(0)) return 0;
    for (int i = 0; i < 4; ++i)
        vpi_printf((PLI_BYTE8*)"%d%s", values.value.integers[i], i < 3 ? " " : "\n");

    PLI_INT32 replacement = 99, target[] = {1, 0};
    values.value.integers = &replacement;
    vpi_put_value_array(bank, &values, target, 1);
    return 0;
}

static void add_task(void) {
    s_vpi_systf_data task = {vpiSysTask, 0, (PLI_BYTE8*)"$read_bank", read_bank, 0, 0, 0};
    vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = {add_task, 0};
