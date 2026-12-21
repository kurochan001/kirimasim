// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "sv_vpi_user.h"

// Ask about identity only. In particular, never fetch the value of the
// expression in either of the first two arguments.
static int arguments(vpiHandle* out, int count) {
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle it = vpi_iterate(vpiArgument, call);
    if (!it) return 0;
    for (int i = 0; i < count; ++i) {
        out[i] = vpi_scan(it);
        if (!out[i]) return 0;
    }
    return !vpi_scan(it);
}

static PLI_INT32 pair(PLI_BYTE8* user) {
    (void)user;
    vpiHandle h[2];
    if (!arguments(h, 2)) return 0;
    int left = vpi_compare_objects(h[0], h[0]);
    int right = vpi_compare_objects(h[1], h[1]);
    int same = vpi_compare_objects(h[0], h[1]);
    int reverse = vpi_compare_objects(h[1], h[0]);
    vpi_printf("pair %d%d%d%d\n", left, right, same, reverse);
    return 0;
}

static PLI_INT32 number(vpiHandle handle) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(handle, &value);
    return value.value.integer;
}

static PLI_INT32 path(PLI_BYTE8* user) {
    (void)user;
    vpiHandle h[5];
    if (!arguments(h, 5)) return 0;
    PLI_INT32 indices[3] = {number(h[2]), number(h[3]), number(h[4])};
    char top[] = "top", name[] = "top.rows";
    vpiHandle module = vpi_handle_by_name(top, 0);
    vpiHandle rows = vpi_handle_by_name(name, 0);
    vpiHandle word = vpi_handle_by_multi_index(rows, 2, indices);
    vpiHandle bit = vpi_handle_by_multi_index(rows, 3, indices);
    vpiHandle step = rows;
    for (int i = 0; i < 3 && step; ++i)
        step = vpi_handle_by_index(step, indices[i]);
    if (word && bit && step && vpi_compare_objects(word, h[0]) && vpi_compare_objects(bit, h[1]) &&
        vpi_compare_objects(step, bit) && vpi_compare_objects(vpi_handle(vpiParent, bit), word) &&
        vpi_compare_objects(vpi_handle(vpiModule, bit), module))
        vpi_printf("path\n");
    return 0;
}

static PLI_INT32 expired(p_cb_data data) {
    if (data->obj && !vpi_compare_objects(data->obj, data->obj) && !vpi_chk_error(0))
        vpi_printf("expired\n");
    return 0;
}

static PLI_INT32 capture(PLI_BYTE8* user) {
    (void)user;
    vpiHandle h[3];
    if (!arguments(h, 3)) return 0;
    vpiHandle bit = vpi_handle_by_index(h[0], number(h[2]));
    if (!bit || !vpi_compare_objects(bit, h[1]) ||
        !vpi_compare_objects(vpi_handle(vpiParent, bit), h[0]))
        return 0;
    s_vpi_time when = {0};
    when.type = vpiSimTime;
    s_cb_data cb = {0};
    cb.reason = cbReadOnlySynch;
    cb.time = &when;
    cb.obj = bit;
    cb.cb_rtn = expired;
    if (vpi_register_cb(&cb)) vpi_printf("live\n");
    return 0;
}

static void start(void) {
    s_vpi_systf_data task = {0};
    task.type = vpiSysTask;
    task.tfname = "$check_pair";
    task.calltf = pair;
    vpi_register_systf(&task);
    task.tfname = "$check_path";
    task.calltf = path;
    vpi_register_systf(&task);
    task.tfname = "$check_capture";
    task.calltf = capture;
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {start, 0};
