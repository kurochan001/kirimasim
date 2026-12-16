// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Original VPI call-boundary checks, IEEE 1800-2023 36.8, 37.3, 38 and Annex K.
#include "vpi_user.h"
#include "sv_vpi_user.h"
#include <string.h>

_Static_assert(_Generic(((s_vpi_value*)0)->value.misc, PLI_BYTE8*: 1, default: 0),
               "Annex K: value.misc is a byte pointer");

static vpiHandle argument(void) {
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    vpiHandle first = vpi_scan(args);
    vpi_free_object(args);
    return first;
}

static PLI_INT32 status(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    s_vpi_error_info a = {0}, b = {0};
    (void)vpi_get(-1, obj);
    int first = vpi_chk_error(&a);
    int second = vpi_chk_error(0);
    int third = vpi_chk_error(&b);
    int same = first == vpiError && second == first && third == first && a.message &&
               b.message && strcmp(a.message, b.message) == 0;
    (void)vpi_get(vpiSize, obj);
    int cleared = vpi_chk_error(0) == 0;
    (void)vpi_get(-1, obj);
    vpi_printf("%s", "");
    cleared &= vpi_chk_error(0) == 0;
    vpi_printf("status %d %d\n", same, cleared);
    return 0;
}

static PLI_INT32 select_bit(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    vpiHandle bit = vpi_handle_by_index(obj, 0);
    int nested = bit && vpi_handle_by_index(bit, 0);
    vpi_printf("select %d %d\n", bit != 0, nested);
    return 0;
}

static PLI_INT32 put(PLI_BYTE8* kind) {
    vpiHandle obj = argument();
    if (kind[0] == 'b') obj = vpi_handle_by_index(obj, 0);
    if (!obj) {
        vpi_printf("no target\n");
        return 0;
    }
    int mode = kind[1] == 'i' ? vpiInertialDelay : kind[1] == 't' ? vpiTransportDelay :
               kind[1] == 'p' ? vpiPureTransportDelay : vpiNoDelay;
    s_vpi_time when = {.type = vpiSimTime, .low = 1};
    s_vpi_value value = {.format = vpiIntVal};
    value.value.integer = 1;
    vpiHandle ev = vpi_put_value(obj, &value, &when, mode | vpiReturnEvent);
    int error = vpi_chk_error(0);
    vpi_printf("write %d %d\n", ev != 0, error);
    return 0;
}

static PLI_INT32 real_input(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    int vector = vpi_get(vpiVector, obj);
    s_vpi_value val = {.format = vpiStringVal};
    vpi_get_value(obj, &val);
    vpi_printf("real %d %s\n", vector, val.format == vpiStringVal ? val.value.str : "missing");
    val.format = vpiStringVal;
    val.value.str = "1.25";
    vpi_put_value(obj, &val, 0, vpiNoDelay);
    int error = vpi_chk_error(0);
    vpi_printf("write error %d\n", error);
    return 0;
}

static PLI_INT32 real_result(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    s_vpi_value val = {.format = vpiStringVal};
    val.value.str = "abc";
    vpi_put_value(call, &val, 0, vpiNoDelay);
    int error = vpi_chk_error(0);
    vpi_printf("result error %d\n", error);
    val.format = vpiRealVal;
    val.value.real = 3.25;
    vpi_put_value(call, &val, 0, vpiNoDelay);
    return 0;
}

static PLI_INT32 fired(p_cb_data data) {
    vpi_printf("fired %d\n", data->reason);
    return 0;
}

static PLI_INT32 watch(PLI_BYTE8* unused) {
    (void)unused;
    s_vpi_value reason = {.format = vpiIntVal};
    vpi_get_value(argument(), &reason);
    s_vpi_time time = {.type = vpiSimTime, .low = 1};
    s_vpi_value ignored = {.format = -77};
    s_cb_data data = {.reason = reason.value.integer, .cb_rtn = fired, .time = &time,
                      .value = &ignored};
    if (data.reason == cbValueChange) data.obj = vpi_handle_by_name("top.flag", 0);
    vpiHandle cb = vpi_register_cb(&data);
    int error = vpi_chk_error(0);
    vpi_printf("register %d %d\n", cb != 0, error);
    return 0;
}

static PLI_INT32 sized(PLI_BYTE8* unused) {
    (void)unused;
    s_vpi_value val = {.format = vpiIntVal};
    val.value.integer = -1;
    vpi_put_value(vpi_handle(vpiSysTfCall, 0), &val, 0, vpiNoDelay);
    return 0;
}

static void install(PLI_BYTE8* name, PLI_INT32 (*entry)(PLI_BYTE8*), int kind, PLI_BYTE8* user) {
    s_vpi_systf_data tf = {.type = kind ? vpiSysFunc : vpiSysTask, .tfname = name,
                           .sysfunctype = kind, .calltf = entry, .user_data = user};
    vpi_register_systf(&tf);
}

// Path delays act on the transfer out of a variable port (O12).
static int path_status(void) {
    s_vpi_error_info info = {0};
    int status = vpi_chk_error(&info);
    if (!status) return 0;
    if (status != vpiError || !info.message) return -1;
    if (strstr(info.message, "no transfer from the variable output")) return 1;
    if (strstr(info.message, "no driver in its module")) return 2;
    return -1;
}

static PLI_INT32 check_path(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle roots = vpi_iterate(vpiModule, 0);
    vpiHandle scope = vpi_scan(roots);
    vpiHandle children = vpi_iterate(vpiModule, scope);
    if (children) scope = vpi_scan(children);
    vpiHandle paths = vpi_iterate(vpiModPath, scope);
    if (!paths) return 0;
    vpiHandle path = vpi_scan(paths);
    s_vpi_time time = {.type = vpiSimTime};
    s_vpi_delay delay = {.da = &time, .no_of_delays = 1, .time_type = vpiSimTime};
    vpi_get_delays(path, &delay);
    int read_status = path_status();
    time.low = 9;
    vpi_put_delays(path, &delay);
    int write_status = path_status();
    vpi_printf("path %d %d\n", read_status, write_status);
    return 0;
}

static int read_int(vpiHandle handle) {
    s_vpi_value value = {.format = vpiIntVal};
    vpi_get_value(handle, &value);
    return value.format == vpiIntVal ? value.value.integer : -1;
}

// Looking up a type in compiletf and calltf must not run the expression.
static PLI_INT32 kinds(PLI_BYTE8* unused) {
    (void)unused;
    const int expected[] = {vpiParameter, vpiSysFuncCall, vpiFuncCall, vpiOperation,
                            vpiConstant, vpiBitSelect};
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i) {
        vpiHandle arg = vpi_scan(args);
        if (!arg || vpi_get(vpiType, arg) != expected[i]) vpi_printf("kind mismatch %u\n", i);
        if (i == 4 && vpi_get(vpiConstType, arg) != vpiStringConst)
            vpi_printf("missing string kind\n");
    }
    vpi_free_object(args);
    return 0;
}

static PLI_INT32 twice(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    int first = read_int(obj);
    int second = read_int(obj);
    vpi_printf("reads %d %d\n", first, second);
    return 0;
}

static PLI_INT32 live(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    vpiHandle target = vpi_scan(args);
    vpiHandle expr = vpi_scan(args);
    vpiHandle literal = vpi_scan(args);
    vpi_free_object(args);
    int before = read_int(target);
    int change = read_int(expr);
    int after = read_int(target);
    s_vpi_value value = {.format = vpiObjTypeVal};
    vpi_get_value(literal, &value);
    vpi_printf("live %d %d %d %s\n", before, change, after,
               value.format == vpiStringVal ? value.value.str : "bad format");
    return 0;
}

static PLI_INT32 container_types(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    for (int i = 0; i < 3; ++i) {
        vpiHandle obj = vpi_scan(args);
        int type = vpi_get(vpiType, obj);
        s_vpi_value value = {.format = vpiIntVal};
        vpi_get_value(obj, &value);
        if (vpi_chk_error(0) != vpiError || type != (i ? vpiArrayVar : vpiStringVar))
            vpi_printf("container mismatch %d\n", i);
    }
    vpi_free_object(args);
    return 0;
}

static PLI_INT32 real_reads(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    for (int i = 0; i < 2; ++i) {
        s_vpi_value value = {.format = vpiRealVal};
        vpi_get_value(obj, &value);
        if (value.format != vpiRealVal || value.value.real != 0.5 + i)
            vpi_printf("real mismatch %d\n", i);
    }
    return 0;
}

static PLI_INT32 wide_value(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle obj = argument();
    for (int i = 0; i < 2; ++i) {
        s_vpi_value value = {.format = vpiVectorVal};
        vpi_get_value(obj, &value);
        if (value.format != vpiVectorVal || vpi_get(vpiSize, obj) != 96)
            vpi_printf("bad width\n");
        else
            vpi_printf("wide %u %u\n", value.value.vector[2].aval, value.value.vector[0].aval);
    }
    return 0;
}

static void startup(void) {
    s_vpi_systf_data meta = {.type = vpiSysTask, .tfname = "$kinds",
                             .compiletf = kinds, .calltf = kinds};
    vpi_register_systf(&meta);
    install("$twice", twice, 0, 0);
    install("$container_types", container_types, 0, 0);
    install("$real_reads", real_reads, 0, 0);
    install("$live", live, 0, 0);
    install("$wide_value", wide_value, 0, 0);
    install("$check_path", check_path, 0, 0);
    install("$check_status", status, 0, 0);
    install("$check_select", select_bit, 0, 0);
    install("$check_real", real_input, 0, 0);
    install("$check_result", real_result, vpiRealFunc, 0);
    install("$check_watch", watch, 0, 0);
    install("$write_now", put, 0, "wn");
    install("$write_i", put, 0, "wi");
    install("$write_t", put, 0, "wt");
    install("$write_p", put, 0, "wp");
    install("$bit_i", put, 0, "bi");
    install("$bit_t", put, 0, "bt");
    install("$bit_p", put, 0, "bp");
    install("$size_unsigned", sized, vpiSizedFunc, 0);
    install("$size_signed", sized, vpiSizedSignedFunc, 0);
}
void (*vlog_startup_routines[])(void) = {startup, 0};
