// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// IEEE 1800-2023 37.42, 37.80, 38.8, 38.12, 38.14, 38.33.
#include <string.h>
#include <vpi_user.h>

static vpiHandle routine;
static vpiHandle clock_function;
static char tag[] = "ticket";
static int slots[2];
static int compiled;

static PLI_INT32 compile(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    if (data == tag && compiled < 2 && !vpi_get_userdata(call) &&
        vpi_put_userdata(call, &slots[compiled]))
        ++compiled;
    return 0;
}

static PLI_INT32 changed(p_cb_data data) {
    if (data->user_data == tag && data->value && data->value->format == vpiIntVal)
        vpi_printf("change %d\n", data->value->value.integer);
    return 0;
}

static vpiHandle watch(vpiHandle signal) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    s_cb_data cb = {cbValueChange, changed, signal, &time, &value, 0, tag};
    return vpi_register_cb(&cb);
}

static int check_callbacks(void) {
    vpiHandle signal = vpi_handle_by_name("top.signal", NULL);
    if (!signal) return 0;
    vpiHandle old = watch(signal);
    vpiHandle live = watch(signal);
    if (!old || !live || !vpi_remove_cb(old) || vpi_get(vpiType, live) != vpiCallback) return 0;
    vpiHandle it = vpi_iterate(vpiCallback, signal);
    if (!it || vpi_scan(it) != live || vpi_scan(it) || vpi_iterate(vpiCallback, NULL)) return 0;
    s_cb_data info = {0};
    vpi_get_cb_info(live, &info);
    if (info.reason != cbValueChange || info.cb_rtn != changed || info.user_data != tag ||
        !vpi_compare_objects(info.obj, signal) || !info.time || !info.value)
        return 0;
    info.time->type = vpiSuppressTime;
    info.value->format = vpiHexStrVal;
    vpi_get_cb_info(live, &info);
    if (info.time->type != vpiSimTime || info.value->format != vpiIntVal) return 0;
    vpi_get_cb_info(routine, &info);
    if (vpi_chk_error(NULL) != vpiError) return 0;
    if (vpi_put_userdata(live, tag) || vpi_chk_error(NULL) != vpiError) return 0;
    return vpi_get(vpiType, live) == vpiCallback;
}

static PLI_INT32 invoke(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    int* count = vpi_get_userdata(call);
    if (compiled != 2 || data != tag || !count || !vpi_get(vpiUserDefn, call) ||
        vpi_handle(vpiUserSystf, call) != routine || vpi_get(vpiType, routine) != vpiUserSystf)
        return 0;
    s_vpi_systf_data info = {0};
    vpi_get_systf_info(call, &info);
    if (info.compiletf != compile || info.calltf != invoke || info.type != vpiSysTask ||
        info.user_data != tag || !info.tfname || strcmp(info.tfname, "$ticket"))
        return 0;
    vpiHandle it = vpi_iterate(vpiUserSystf, NULL);
    if (!it || vpi_scan(it) != routine || vpi_scan(it) != clock_function || vpi_scan(it)) return 0;
    it = vpi_iterate(vpiSysTfCall, routine);
    if (!it) return 0;
    vpiHandle first = vpi_scan(it);
    vpiHandle second = vpi_scan(it);
    if (!first || !second || first == second || vpi_scan(it) ||
        vpi_get_userdata(first) == vpi_get_userdata(second))
        return 0;
    if (!slots[0] && !slots[1] && !check_callbacks()) return 0;
    vpi_printf("ticket %d\n", ++*count);
    if (*count == 2 && vpi_put_userdata(call, NULL) && !vpi_get_userdata(call))
        vpi_printf("clear\n");
    return 0;
}

static PLI_INT32 stamp(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    s_vpi_systf_data info = {0};
    vpi_get_systf_info(clock_function, &info);
    if (data != tag || info.type != vpiSysFunc || info.sysfunctype != vpiTimeFunc ||
        info.calltf != stamp || info.compiletf || vpi_get(vpiFuncType, call) != vpiTimeFunc ||
        vpi_get(vpiSize, call) != 64 || vpi_handle(vpiUserSystf, call) != clock_function)
        return 0;
    vpiHandle it = vpi_iterate(vpiArgument, call);
    s_vpi_value mode = {0};
    mode.format = vpiIntVal;
    vpi_get_value(vpi_scan(it), &mode);
    vpi_scan(it);
    s_vpi_time when = {vpiSimTime, 0x80000002U, 20, 0.0};
    s_vpi_vecval bits[2] = {{2, 3}, {0x80000000U, 0}};
    s_vpi_value result = {0};
    if (mode.value.integer) {
        result.format = vpiVectorVal;
        result.value.vector = bits;
    } else {
        result.format = vpiTimeVal;
        result.value.time = &when;
    }
    vpi_put_value(call, &result, NULL, vpiNoDelay);
    return 0;
}

static void start(void) {
    s_vpi_systf_data d = {0};
    d.type = vpiSysTask;
    d.tfname = "$ticket";
    d.compiletf = compile;
    d.calltf = invoke;
    d.user_data = tag;
    routine = vpi_register_systf(&d);
    d.type = vpiSysFunc;
    d.sysfunctype = vpiTimeFunc;
    d.tfname = "$stamp";
    d.compiletf = NULL;
    d.calltf = stamp;
    clock_function = vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = {start, NULL};
