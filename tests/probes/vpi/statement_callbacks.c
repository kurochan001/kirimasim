// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* What an application hears of the statements that are about to execute, or
   that have executed (IEEE 1800-2023 38.36.1; the matrix of
   tools/gen_vpi_statement_callback_matrix.py).

   The parameter top.PLACE has what to place at the start of the simulation, and
   $place("...") places while it runs: "<object>:<way>;..." places a callback on
   the object of that name, or by the way "each" one on each statement that it
   finds below the object. "<object>/process" is its first process, and
   "<object>/first" the statement of that. "@<line>" is the statement of a line,
   and "*" no object. $remove takes the last callback away. The ways "force",
   "release", "assign", "deassign", "event" and "disable" are the reasons after
   a statement; after "real " the value is asked for as a real number. The other
   ways say what the callback does. */
#include "sv_vpi_user.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct placed {
    char way[16];
    PLI_INT32 reason;
    vpiHandle handle;
    int told;
};
static struct placed all[4096];
static int count, wrong;

static unsigned now(void) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    vpi_get_time(NULL, &time);
    return time.low;
}

static vpiHandle variable(const char* name) { return vpi_handle_by_name((PLI_BYTE8*)name, NULL); }

static int value(const char* name) {
    s_vpi_value v = {vpiIntVal, {0}};
    vpi_get_value(variable(name), &v);
    return v.value.integer;
}

static struct placed* place(vpiHandle object, const char* way);

static PLI_INT32 statement(p_cb_data data) {
    struct placed* on = (struct placed*)data->user_data;
    const int real = strcmp(on->way, "real") == 0;
    ++on->told;
    if (data->reason != on->reason || data->cb_rtn != statement || data->index) ++wrong;
    if (strcmp(on->way, "no time") == 0
            ? data->time != NULL
            : !data->time || data->time->type != (real ? vpiScaledRealTime : vpiSimTime) ||
                  (real ? data->time->real != (double)now() : data->time->low != now()))
        ++wrong;
    vpi_printf("@%u %s%s:%d", now(), on->way[0] == '+' ? on->way : "",
               vpi_get_str(vpiType, data->obj), vpi_get(vpiLineNo, data->obj));
    if (!data->value)
        vpi_printf(" n=%d\n", value("top.n"));
    else if (data->value->format == vpiRealVal)
        vpi_printf(" = %g\n", data->value->value.real);
    else
        vpi_printf(" = %s\n",
                   data->value->format == vpiBinStrVal ? data->value->value.str : "no value");
    if (strcmp(on->way, "once") == 0) vpi_remove_cb(on->handle);
    if (strcmp(on->way, "twice") == 0 && on->told == 1) place(data->obj, "+");
    if (strcmp(on->way, "write") == 0) {
        s_vpi_value v = {vpiIntVal, {0}};
        v.value.integer = value("top.n") + 100;
        vpi_put_value(variable("top.n"), &v, NULL, vpiNoDelay);
    }
    if (strcmp(on->way, "finish") == 0) vpi_control(vpiFinish, 0);
    return 0;
}

static struct placed* place(vpiHandle object, const char* way) {
    static const struct {
        const char* way;
        PLI_INT32 reason;
    } after[] = {{"force", cbForce},       {"release", cbRelease},   {"assign", cbAssign},
                 {"deassign", cbDeassign}, {"event", cbValueChange}, {"disable", cbDisable}};
    static s_vpi_time time;
    s_vpi_value format = {vpiBinStrVal, {0}};
    s_cb_data data;
    size_t i;
    struct placed* made = &all[count++];
    snprintf(made->way, sizeof made->way, "%s", way);
    memset(&data, 0, sizeof data);
    time.type = strcmp(way, "real") == 0      ? vpiScaledRealTime
                : strcmp(way, "no time") == 0 ? vpiSuppressTime
                                              : vpiSimTime;
    if (strncmp(way, "real ", 5) == 0) {
        format.format = vpiRealVal;
        way += 5;
    }
    data.reason = cbStmt;
    for (i = 0; i < sizeof after / sizeof *after; ++i)
        if (strcmp(way, after[i].way) == 0) data.reason = after[i].reason;
    made->reason = data.reason;
    data.value = &format;
    data.cb_rtn = statement;
    data.obj = object;
    data.time = &time;
    data.index = 7;
    data.user_data = (PLI_BYTE8*)made;
    made->handle = vpi_register_cb(&data);
    if (!made->handle) {
        s_vpi_error_info error;
        vpi_printf("refused%s\n", vpi_chk_error(&error) ? "" : " without an error");
        --count;
    } else if (vpi_get(vpiType, made->handle) != vpiCallback)
        ++wrong;
    return made;
}

/* Every statement below an object, by the arrows of 37.60 and after. The way
   "@<line>" keeps the one of that line. */
static vpiHandle atLine;
static void each(vpiHandle object, const char* way) {
    static const PLI_INT32 one[] = {vpiStmt, vpiElseStmt};
    static const PLI_INT32 many[] = {vpiStmt, vpiForInitStmt, vpiForIncStmt};
    const PLI_INT32 type = vpi_get(vpiType, object);
    size_t i;
    if (type == vpiModule || type == vpiProgram || type == vpiInterface || type == vpiGenScope) {
        static const PLI_INT32 parts[] = {vpiProcess, vpiTaskFunc, vpiInternalScope};
        for (i = 0; i < 3; ++i) {
            vpiHandle part, list = vpi_iterate(parts[i], object);
            while (list && (part = vpi_scan(list)))
                if (i != 2 || vpi_get(vpiType, part) == vpiGenScope) each(part, way);
        }
        return;
    }
    if (type != vpiInitial && type != vpiAlways && type != vpiFinal && type != vpiTask &&
        type != vpiFunction && type != vpiCaseItem) {
        if (way[0] != '@')
            place(object, way);
        else if (vpi_get(vpiLineNo, object) == atoi(way + 1))
            atLine = object;
    }
    if (type == vpiBegin || type == vpiNamedBegin || type == vpiFork || type == vpiNamedFork ||
        type == vpiFor) {
        for (i = 0; i < 3; ++i) {
            vpiHandle part, list = vpi_iterate(many[i], object);
            while (list && (part = vpi_scan(list)))
                each(part, way);
        }
        if (type != vpiFor) return;
    }
    if (type == vpiCase) {
        vpiHandle part, list = vpi_iterate(vpiCaseItem, object);
        while (list && (part = vpi_scan(list)))
            each(part, way);
        return;
    }
    for (i = 0; i < 2; ++i) {
        const vpiHandle part = vpi_handle(one[i], object);
        if (part && (i == 0 || type == vpiIfElse || type == vpiImmediateAssert ||
                     type == vpiImmediateAssume || type == vpiExpectStmt))
            each(part, way);
    }
}

static void places(const char* text) {
    char work[512], *next = work;
    snprintf(work, sizeof work, "%s", text);
    while (next && *next) {
        char *one = next, *way, *part;
        vpiHandle object;
        next = strchr(one, ';');
        if (next) *next++ = 0;
        way = strrchr(one, ':');
        part = strchr(one, '/');
        *way++ = 0;
        if (part) *part++ = 0;
        if (one[0] == '@') {
            atLine = NULL;
            each(variable("top"), one);
            object = atLine;
        } else
            object = strcmp(one, "*") == 0 ? NULL : variable(one);
        if (part) object = vpi_scan(vpi_iterate(vpiProcess, object));
        if (part && strcmp(part, "first") == 0) object = vpi_handle(vpiStmt, object);
        if (strcmp(way, "each") == 0)
            each(object, way);
        else
            place(object, way);
    }
}

static PLI_INT32 call(PLI_BYTE8* remove) {
    s_vpi_value v = {vpiStringVal, {0}};
    if (remove) {
        if (!vpi_remove_cb(all[--count].handle)) ++wrong;
        return 0;
    }
    vpi_get_value(vpi_scan(vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL))), &v);
    places(v.value.str);
    return 0;
}

static PLI_INT32 begin(p_cb_data data) {
    s_vpi_value v = {vpiStringVal, {0}};
    (void)data;
    vpi_get_value(variable("top.PLACE"), &v);
    places(v.value.str);
    return 0;
}

static PLI_INT32 end(p_cb_data data) {
    (void)data;
    if (wrong) vpi_printf("%d wrong fields\n", wrong);
    return 0;
}

static void start(void) {
    s_vpi_systf_data task;
    s_cb_data data;
    memset(&task, 0, sizeof task);
    task.type = vpiSysTask;
    task.calltf = call;
    task.tfname = (PLI_BYTE8*)"$place";
    vpi_register_systf(&task);
    task.tfname = (PLI_BYTE8*)"$remove";
    task.user_data = (PLI_BYTE8*)"remove";
    vpi_register_systf(&task);
    memset(&data, 0, sizeof data);
    data.reason = cbStartOfSimulation;
    data.cb_rtn = begin;
    vpi_register_cb(&data);
    data.reason = cbEndOfSimulation;
    data.cb_rtn = end;
    vpi_register_cb(&data);
}

void (*vlog_startup_routines[])(void) = {start, NULL};
