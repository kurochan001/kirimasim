// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/* Original host acceptance cases. No simulator implementation is included. */
#include <stdlib.h>
#include <string.h>
#include <sv_vpi_user.h>

static vpiHandle argument(void) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle result = it ? vpi_scan(it) : NULL;
    if (it) vpi_free_object(it);
    return result;
}
static int integer(vpiHandle handle) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(handle, &value);
    return value.value.integer;
}
static void put(vpiHandle handle, int number) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    value.value.integer = number;
    vpi_put_value(handle, &value, NULL, vpiNoDelay);
}
static PLI_INT32 compile_call(PLI_BYTE8* unused) {
    (void)unused;
    vpi_printf("compile\n");
    return 0;
}
static PLI_INT32 echo(PLI_BYTE8* unused) {
    (void)unused;
    vpi_printf("echo %d\n", integer(argument()));
    return 0;
}
static PLI_INT32 real_function(PLI_BYTE8* unused) {
    s_vpi_value value = {0};
    (void)unused;
    value.format = vpiRealVal;
    value.value.real = 2.25;
    vpi_put_value(vpi_handle(vpiSysTfCall, NULL), &value, NULL, vpiNoDelay);
    return 0;
}
static PLI_INT32 scope_call(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle scope = vpi_handle(vpiScope, call);
    vpi_printf("scope %s\n",
               scope && vpi_get(vpiLineNo, call) > 0 && vpi_get_str(vpiFile, call) ? "ok" : "BAD");
    return 0;
}
/* The full names of the scope and the instance of a call and of its arguments. */
static PLI_INT32 names_call(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL), it = vpi_iterate(vpiArgument, call), arg;
    vpi_printf("%s", vpi_get_str(vpiFullName, vpi_handle(vpiScope, call)));
    vpi_printf(" of %s:", vpi_get_str(vpiFullName, vpi_handle(vpiInstance, call)));
    while (it && (arg = vpi_scan(it))) {
        s_vpi_value value = {0};
        value.format = vpiIntVal;
        vpi_get_value(arg, &value);
        vpi_printf(" %s", vpi_get_str(vpiFullName, arg));
        if (vpi_get(vpiType, arg) == vpiRefObj) {
            vpiHandle actual = vpi_handle(vpiActual, arg);
            vpi_printf("->%s", actual ? vpi_get_str(vpiFullName, actual) : "-");
        }
        vpi_printf("=%d", (int)value.value.integer);
    }
    vpi_printf("\n");
    return 0;
}
/* Every argument of a call: its type and name, and its value in its own format,
   as text and as a number, or that there is none. */
static void one_value(vpiHandle arg, PLI_INT32 format) {
    s_vpi_value value = {0};
    value.format = format;
    vpi_get_value(arg, &value);
    if (vpi_chk_error(NULL)) {
        vpi_printf(value.format == vpiSuppressVal ? " -" : " ?");
    } else if (value.format == vpiStringVal) {
        vpi_printf(" '%s'", value.value.str);
    } else if (value.format == vpiIntVal) {
        vpi_printf(" %d", (int)value.value.integer);
    } else {
        vpi_printf(" f%d", (int)value.format);
    }
}
static PLI_INT32 args_call(PLI_BYTE8* unused) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)unused;
    while (it && (arg = vpi_scan(it))) {
        const char* name;
        vpi_printf("%s", vpi_get_str(vpiType, arg));
        name = vpi_get_str(vpiFullName, arg);
        if (name && *name) vpi_printf(" %s", name);
        if (vpi_get(vpiOpType, arg) == vpiNullOp) vpi_printf(" empty");
        if (vpi_get(vpiConstType, arg) == vpiNullConst) vpi_printf(" null");
        vpi_chk_error(NULL);
        one_value(arg, vpiObjTypeVal);
        one_value(arg, vpiStringVal);
        one_value(arg, vpiIntVal);
        vpi_printf("\n");
    }
    return 0;
}
/* A callback on the argument for each format: what it gets when the value changes. */
static PLI_INT32 class_changed(p_cb_data data) {
    vpi_printf("%s value %s\n", data->user_data, data->value ? "given" : "NULL");
    return 0;
}
static PLI_INT32 class_call(PLI_BYTE8* unused) {
    static const struct {
        PLI_INT32 format;
        const char* name;
    } formats[] = {{vpiObjTypeVal, "own"}, {vpiSuppressVal, "none"}, {vpiIntVal, "int"}};
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle object = vpi_scan(it);
    size_t i;
    (void)unused;
    vpi_release_handle(it);
    for (i = 0; i <= sizeof formats / sizeof *formats; ++i) {
        s_vpi_value value = {0};
        s_cb_data data = {0};
        const int last = i == sizeof formats / sizeof *formats;
        value.format = last ? 0 : formats[i].format;
        data.reason = cbValueChange;
        data.cb_rtn = class_changed;
        data.obj = object;
        data.value = last ? NULL : &value;
        data.user_data = (PLI_BYTE8*)(last ? "unasked" : formats[i].name);
        if (!vpi_register_cb(&data)) vpi_printf("%s refused\n", data.user_data);
    }
    return 0;
}
static PLI_INT32 errors(PLI_BYTE8* unused) {
    (void)unused;
    vpiHandle arg = argument();
    put(arg, 9);
    int readonly_error = vpi_chk_error(NULL) == vpiError;
    s_vpi_value value = {0};
    value.format = 999;
    vpi_get_value(arg, &value);
    int format_error = value.format == vpiSuppressVal && vpi_chk_error(NULL) == vpiError;
    vpi_printf("errors %s\n", readonly_error && format_error && integer(arg) == 3 ? "ok" : "BAD");
    return 0;
}
static PLI_INT32 after(p_cb_data cb) {
    vpi_printf("later %d\n", integer(cb->obj));
    return 0;
}
static PLI_INT32 expired(p_cb_data cb) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(cb->obj, &value);
    vpi_printf("expired %s\n",
               value.format == vpiSuppressVal && vpi_chk_error(NULL) == vpiError ? "ok" : "BAD");
    return 0;
}
static PLI_INT32 timer(PLI_BYTE8* mode) {
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    time.low = 1;
    s_cb_data cb = {0};
    cb.reason = cbAfterDelay;
    cb.obj = argument();
    cb.time = &time;
    cb.cb_rtn = *mode == 'e' ? expired : after;
    vpi_register_cb(&cb);
    cb.cb_rtn = NULL;
    time.low = 999;
    return 0;
}
static PLI_INT32 end(p_cb_data cb) {
    (void)cb;
    vpi_printf("end\n");
    return 0;
}
static PLI_INT32 lifecycle(PLI_BYTE8* unused) {
    (void)unused;
    s_cb_data cb = {0};
    cb.reason = cbEndOfSimulation;
    cb.cb_rtn = end;
    vpi_register_cb(&cb);
    return 0;
}
static PLI_INT32 finish_call(PLI_BYTE8* unused) {
    (void)unused;
    vpi_control(vpiFinish, 0);
    return 0;
}
static PLI_INT32 sync_callback(p_cb_data cb) {
    if (cb->reason == cbReadWriteSynch) {
        vpi_printf("rw %d\n", integer(cb->obj));
        put(cb->obj, 7);
    } else
        vpi_printf("ro %d\n", integer(cb->obj));
    return 0;
}
static PLI_INT32 sync_call(PLI_BYTE8* unused) {
    (void)unused;
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    s_cb_data cb = {0};
    cb.obj = argument();
    cb.time = &time;
    cb.cb_rtn = sync_callback;
    cb.reason = cbReadWriteSynch;
    vpi_register_cb(&cb);
    cb.reason = cbReadOnlySynch;
    vpi_register_cb(&cb);
    return 0;
}
static void startup(void) {
    struct Entry {
        const char* name;
        PLI_INT32 (*call)(PLI_BYTE8*);
        PLI_BYTE8* data;
    };
    const struct Entry entries[] = {
        {"$edge_echo", echo, NULL},          {"$edge_compile", echo, NULL},
        {"$edge_real", real_function, NULL}, {"$edge_scope", scope_call, NULL},
        {"$edge_errors", errors, NULL},      {"$edge_later", timer, "later"},
        {"$edge_expire", timer, "expire"},   {"$edge_lifecycle", lifecycle, NULL},
        {"$edge_finish", finish_call, NULL}, {"$edge_sync", sync_call, NULL},
        {"$edge_names", names_call, NULL},   {"$edge_args", args_call, NULL},
        {"$edge_class", class_call, NULL}};
    for (unsigned i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
        s_vpi_systf_data data = {0};
        data.type = i == 2 ? vpiSysFunc : vpiSysTask;
        data.sysfunctype = vpiRealFunc;
        data.tfname = (PLI_BYTE8*)entries[i].name;
        data.calltf = entries[i].call;
        data.user_data = entries[i].data;
        if (i == 1) data.compiletf = compile_call;
        vpi_register_systf(&data);
    }
}
void (*vlog_startup_routines[])(void) = {startup, NULL};
