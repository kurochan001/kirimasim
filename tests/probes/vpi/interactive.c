/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* A run that $stop suspends, as an application sees it (38.36.3): the calls
   of cbEnterInteractive and cbExitInteractive, and a stop or an end that
   the application asks for with vpi_control in one of them (38.4). The
   system task $ask_stop asks for a stop itself. */
#include <stdio.h>
#include <string.h>

#include "vpi_user.h"

static int plus(const char* name) {
    s_vpi_vlog_info info;
    int i;
    vpi_get_vlog_info(&info);
    for (i = 1; i < info.argc; ++i)
        if (strcmp(info.argv[i], name) == 0) return 1;
    return 0;
}

static PLI_INT32 heard(p_cb_data data) {
    s_vpi_time now;
    now.type = vpiSimTime;
    vpi_get_time(NULL, &now);
    vpi_printf("%s at %d%s\n", data->reason == cbEnterInteractive ? "enter" : "exit", (int)now.low,
               data->obj == NULL ? "" : " with an object");
    vpi_flush();
    if (data->reason == cbEnterInteractive && plus("+stop_in_enter")) vpi_control(vpiStop, 0);
    if (data->reason == cbEnterInteractive && plus("+finish_in_enter")) vpi_control(vpiFinish, 0);
    if (data->reason == cbExitInteractive && plus("+finish_in_exit")) vpi_control(vpiFinish, 0);
    return 0;
}

static PLI_INT32 askStop(PLI_BYTE8* data) {
    (void)data;
    vpi_printf("asked %d\n", (int)vpi_control(vpiStop, 0));
    return 0;
}

static void start(void) {
    s_vpi_systf_data task;
    s_cb_data watch;
    memset(&task, 0, sizeof task);
    task.type = vpiSysTask;
    task.tfname = "$ask_stop";
    task.calltf = askStop;
    vpi_register_systf(&task);
    memset(&watch, 0, sizeof watch);
    watch.cb_rtn = heard;
    watch.reason = cbEnterInteractive;
    vpi_free_object(vpi_register_cb(&watch));
    watch.reason = cbExitInteractive;
    vpi_free_object(vpi_register_cb(&watch));
}

void (*vlog_startup_routines[])(void) = {start, 0};
