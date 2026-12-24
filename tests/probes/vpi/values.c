/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* Values, delay modes and scheduled events (VPI_SPEC.md, "Values, delay
   modes and scheduled events"). tools/gen_vpi_value_matrix.py holds the
   designs and the lines they print. */
#include <stdint.h>
#include <stdio.h>
#include <vpi_user.h>

/* State belongs to this original single-design plugin fixture. */
static vpiHandle events[8];

static unsigned now(void) {
    s_vpi_time time = {0};
    time.type = vpiSimTime;
    vpi_get_time(0, &time);
    return time.low;
}

static int arguments(vpiHandle* out, int most) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    int n = 0;
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;)
        if (n < most) out[n++] = a;
    return n;
}

static int integer(vpiHandle argument) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(argument, &value);
    return value.value.integer;
}

/* The object named by a string argument, or its bit when index >= 0. */
static vpiHandle object(vpiHandle name, int index) {
    s_vpi_value text = {0};
    text.format = vpiStringVal;
    vpi_get_value(name, &text);
    vpiHandle found = vpi_handle_by_name(text.value.str, 0);
    return found && index >= 0 ? vpi_handle_by_index(found, index) : found;
}

static int level(void) {
    s_vpi_error_info info = {0};
    return vpi_chk_error(&info);
}

/* $vv_put("name", index, value, delay, flags, slot): a write of an integer;
   with vpiReturnEvent in flags the event goes to events[slot]. Prints only
   what is not a plain success. */
static PLI_INT32 put(PLI_BYTE8* unused) {
    vpiHandle a[6];
    (void)unused;
    if (arguments(a, 6) != 6) return 0;
    vpiHandle target = object(a[0], integer(a[1]));
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    value.value.integer = integer(a[2]);
    s_vpi_time delay = {0};
    delay.type = vpiSimTime;
    delay.low = (PLI_UINT32)integer(a[3]);
    const int flags = integer(a[4]);
    vpiHandle event = vpi_put_value(target, &value, &delay, flags);
    const int error = level();
    if ((flags & vpiReturnEvent) != 0) {
        events[integer(a[5]) & 7] = event;
        vpi_printf("%u event%d %s type=%d\n", now(), integer(a[5]), event ? "handle" : "null",
                   event ? vpi_get(vpiType, event) : 0);
    } else if (event)
        vpi_printf("%u event without vpiReturnEvent\n", now());
    if (error) vpi_printf("%u put level=%d\n", now(), error);
    return 0;
}

/* $vv_event(slot, operation): 0 asks vpiScheduled, 1 cancels, 2 releases
   the handle, 3 writes to it with vpiNoDelay. */
static PLI_INT32 event(PLI_BYTE8* unused) {
    vpiHandle a[2];
    (void)unused;
    if (arguments(a, 2) != 2) return 0;
    const int slot = integer(a[0]) & 7, operation = integer(a[1]);
    vpiHandle e = events[slot];
    int result = 0;
    if (operation == 0) {
        result = vpi_get(vpiScheduled, e);
    } else if (operation == 1) {
        vpi_put_value(e, 0, 0, vpiCancelEvent);
    } else if (operation == 2) {
        result = vpi_release_handle(e);
    } else {
        s_vpi_value value = {0};
        value.format = vpiIntVal;
        vpi_put_value(e, &value, 0, vpiNoDelay);
    }
    /* Every routine but vpi_chk_error clears the error: read it first. */
    const int error = level();
    vpi_printf("%u event%d op%d result=%d level=%d\n", now(), slot, operation, result, error);
    return 0;
}

/* $vv_cancel_object("name"): vpiCancelEvent on an object of the design. */
static PLI_INT32 cancel_object(PLI_BYTE8* unused) {
    vpiHandle a[1];
    (void)unused;
    if (arguments(a, 1) != 1) return 0;
    vpiHandle target = object(a[0], -1);
    vpi_put_value(target, 0, 0, vpiCancelEvent);
    const int error = level();
    vpi_printf("%u cancel-object level=%d\n", now(), error);
    return 0;
}

static void print_value(vpiHandle target, int format) {
    s_vpi_value value = {0};
    value.format = format;
    vpi_get_value(target, &value);
    const int error = level();
    if (error || value.format == vpiSuppressVal) {
        vpi_printf(" level=%d", error);
    } else if (format == vpiTimeVal) {
        vpi_printf(" type=%d high=%u low=%u", value.value.time->type, value.value.time->high,
                   value.value.time->low);
    } else if (format == vpiStrengthVal) {
        const int size = vpi_get(vpiSize, target);
        for (int i = 0; i < size; ++i)
            vpi_printf(" [%d %x %x]", value.value.strength[i].logic, value.value.strength[i].s0,
                       value.value.strength[i].s1);
    } else {
        vpi_printf(" %d", value.value.integer);
    }
}

/* $vv_get("name", format) */
static PLI_INT32 get(PLI_BYTE8* unused) {
    vpiHandle a[2];
    (void)unused;
    if (arguments(a, 2) != 2) return 0;
    s_vpi_value text = {0};
    text.format = vpiStringVal;
    vpi_get_value(a[0], &text);
    char name[64];
    snprintf(name, sizeof name, "%s", text.value.str);
    vpi_printf("%u get %s", now(), name);
    print_value(object(a[0], -1), integer(a[1]));
    vpi_printf("\n");
    return 0;
}

/* $vv_put_time("name", high, low, type) */
static PLI_INT32 put_time(PLI_BYTE8* unused) {
    vpiHandle a[4];
    (void)unused;
    if (arguments(a, 4) != 4) return 0;
    s_vpi_time time = {0};
    time.type = integer(a[3]);
    time.high = (PLI_UINT32)integer(a[1]);
    time.low = (PLI_UINT32)integer(a[2]);
    s_vpi_value value = {0};
    value.format = vpiTimeVal;
    value.value.time = &time;
    vpiHandle target = object(a[0], -1);
    vpi_put_value(target, &value, 0, vpiNoDelay);
    const int error = level();
    vpi_printf("%u put-time level=%d\n", now(), error);
    return 0;
}

/* $vv_put_strength("name") */
static PLI_INT32 put_strength(PLI_BYTE8* unused) {
    vpiHandle a[1];
    (void)unused;
    if (arguments(a, 1) != 1) return 0;
    s_vpi_strengthval strength = {vpi1, vpiStrongDrive, vpiStrongDrive};
    s_vpi_value value = {0};
    value.format = vpiStrengthVal;
    value.value.strength = &strength;
    vpiHandle target = object(a[0], -1);
    vpi_put_value(target, &value, 0, vpiNoDelay);
    const int error = level();
    vpi_printf("%u put-strength level=%d\n", now(), error);
    return 0;
}

/* $vv_put_here(object, value): a write with no delay to the handle of the
   argument itself, so a select reaches VPI as an argument. */
static PLI_INT32 put_here(PLI_BYTE8* unused) {
    vpiHandle a[2];
    (void)unused;
    if (arguments(a, 2) != 2) return 0;
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    value.value.integer = integer(a[1]);
    vpi_put_value(a[0], &value, 0, vpiNoDelay);
    const int error = level();
    vpi_printf("%u put-here type=%d level=%d\n", now(), vpi_get(vpiType, a[0]), error);
    return 0;
}

/* $vv_error: a call that has an error. */
static PLI_INT32 make_error(PLI_BYTE8* unused) {
    (void)unused;
    vpi_get(vpiSize, NULL);
    return 0;
}

/* A callback of the tag 9 ends with a call that has an error. */
static PLI_INT32 changed(p_cb_data data) {
    const s_vpi_value* v = data->value;
    const int tag = (int)(intptr_t)data->user_data;
    vpi_printf("%u watch%d", now(), tag);
    switch (v->format) {
        case vpiStrengthVal:
            vpi_printf(" [%d %x %x]", v->value.strength[0].logic, v->value.strength[0].s0,
                       v->value.strength[0].s1);
            break;
        case vpiBinStrVal:
        case vpiOctStrVal:
        case vpiDecStrVal:
        case vpiHexStrVal:
        case vpiStringVal: vpi_printf(" %s", v->value.str); break;
        case vpiScalarVal: vpi_printf(" %d", v->value.scalar); break;
        case vpiRealVal: vpi_printf(" %g", v->value.real); break;
        case vpiVectorVal:
            vpi_printf(" %x/%x", v->value.vector[0].aval, v->value.vector[0].bval);
            break;
        case vpiTimeVal: vpi_printf(" %u", v->value.time->low); break;
        case vpiIntVal: vpi_printf(" %d", v->value.integer); break;
        default: vpi_printf(" no value"); break;
    }
    vpi_printf("\n");
    if (tag == 9) make_error(NULL);
    return 0;
}

/* $vv_watch("name", format, tag) */
static PLI_INT32 watch(PLI_BYTE8* unused) {
    vpiHandle a[3];
    (void)unused;
    if (arguments(a, 3) != 3) return 0;
    s_vpi_time time = {0};
    time.type = vpiSuppressTime;
    s_vpi_value value = {0};
    value.format = integer(a[1]);
    s_cb_data cb = {0};
    cb.reason = cbValueChange;
    cb.cb_rtn = changed;
    cb.obj = object(a[0], -1);
    cb.time = &time;
    cb.value = &value;
    const int tag = integer(a[2]);
    cb.user_data = (PLI_BYTE8*)(intptr_t)tag;
    if (!vpi_register_cb(&cb)) {
        const int error = level();
        vpi_printf("%u watch%d level=%d\n", now(), tag, error);
    }
    return 0;
}

static void task(const char* name, PLI_INT32 (*call)(PLI_BYTE8*)) {
    s_vpi_systf_data data = {0};
    data.type = vpiSysTask;
    data.tfname = (PLI_BYTE8*)name;
    data.calltf = call;
    vpi_register_systf(&data);
}

static void startup(void) {
    task("$vv_put", put);
    task("$vv_event", event);
    task("$vv_cancel_object", cancel_object);
    task("$vv_get", get);
    task("$vv_put_time", put_time);
    task("$vv_put_strength", put_strength);
    task("$vv_watch", watch);
    task("$vv_error", make_error);
    task("$vv_put_here", put_here);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
