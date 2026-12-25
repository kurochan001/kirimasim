// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* The values of expressions (IEEE 1800-2023 37.3.5, 37.59, 38.15, 38.36.1; the
   matrix of tools/gen_vpi_expression_matrix.py).

   An expression is found by its place: a continuous assignment, by what it
   drives, with a number after "+" when the scope has others to the same; the
   first statement of a named block; or the connection of a port. Its name is
   the full name of that net, block or port, and that of a part of it has the
   numbers of the operands on the way. $ask prints every one with its
   value, and $ask_late does so at the end of the time step. When the parameter
   top.WATCH is set, a callback on each change is asked for at the start. */
#define _POSIX_C_SOURCE 200809L /* strdup */
#include "sv_vpi_user.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int watching;

static unsigned now(void) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    vpi_get_time(NULL, &time);
    return time.low;
}

/* The value of an object, in the format that suits its type. */
static const char* shown(vpiHandle object, p_vpi_value given) {
    static char text[256];
    s_vpi_value value = {vpiObjTypeVal, {0}};
    if (given)
        value = *given;
    else {
        vpi_get_value(object, &value);
        if (vpi_chk_error(NULL)) return NULL;
        if (value.format != vpiRealVal && value.format != vpiStringVal) {
            value.format = vpiBinStrVal;
            vpi_get_value(object, &value);
        }
    }
    if (value.format == vpiRealVal)
        snprintf(text, sizeof text, "%f", value.value.real);
    else if (value.format == vpiStringVal || value.format == vpiBinStrVal)
        snprintf(text, sizeof text, "%s", value.value.str);
    else
        return NULL;
    return text;
}

static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("change %u %s %s\n", now(), data->user_data, shown(NULL, data->value));
    return 0;
}

static void watch(vpiHandle object, const char* name) {
    s_vpi_value value = {vpiObjTypeVal, {0}};
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data data = {cbValueChange, changed, object, &time, &value, 0, NULL};
    if (vpi_get(vpiType, object) == vpiConstant) return;
    vpi_get_value(object, &value);
    if (vpi_chk_error(NULL)) return;
    if (value.format != vpiRealVal) value.format = vpiBinStrVal;
    data.user_data = strdup(name);
    if (!vpi_register_cb(&data)) vpi_printf("refused %s\n", name);
}

static void tree(vpiHandle object, const char* name) {
    const PLI_INT32 type = vpi_get(vpiType, object);
    char inner[256];
    vpiHandle it, one;
    int n = 0;
    if (type != vpiRange) {
        const char* value = watching ? NULL : shown(object, NULL);
        if (watching)
            watch(object, name);
        else
            vpi_printf("vpi %s %s\n", name, value ? value : "none");
    }
    if (type == vpiMethodFuncCall && (one = vpi_handle(vpiPrefix, object))) {
        snprintf(inner, sizeof inner, "%s.prefix", name);
        tree(one, inner);
    }
    it = type == vpiOperation ? vpi_iterate(vpiOperand, object)
         : type == vpiFuncCall || type == vpiSysFuncCall || type == vpiMethodFuncCall ||
                 type == vpiLetExpr
             ? vpi_iterate(vpiArgument, object)
             : NULL;
    vpi_chk_error(NULL);
    while (it && (one = vpi_scan(it))) {
        snprintf(inner, sizeof inner, "%s.%d", name, n++);
        tree(one, inner);
    }
}

static const char* named(vpiHandle object) {
    static char name[256];
    snprintf(name, sizeof name, "%s", vpi_get_str(vpiFullName, object));
    return name;
}

/* The bits of an assignment say what the whole does (37.47). */
static void bits(vpiHandle whole, const char* name) {
    char text[256] = "", inner[256];
    vpiHandle it = vpi_iterate(vpiBit, whole), one;
    const int size = vpi_get(vpiSize, whole);
    vpi_chk_error(NULL);
    while (it && (one = vpi_scan(it))) {
        const int offset = vpi_get(vpiOffset, one);
        snprintf(inner, sizeof inner, "%s:%d", name, offset);
        if (watching) {
            watch(one, inner);
            continue;
        }
        const char* value = shown(one, NULL);
        if (value) text[size - 1 - offset] = *value;
    }
    if (*text) vpi_printf("vpi %s:bits %s\n", name, text);
}

/* The expression that a statement starts with. */
static vpiHandle first(vpiHandle statement) {
    static const PLI_INT32 ways[] = {vpiRhs, vpiCondition, vpiArgument};
    vpiHandle found = NULL, it;
    size_t i;
    for (i = 0; !found && i < sizeof ways / sizeof *ways; ++i) {
        if (ways[i] == vpiArgument)
            found = (it = vpi_iterate(vpiArgument, statement)) ? vpi_scan(it) : NULL;
        else
            found = vpi_handle(ways[i], statement);
        vpi_chk_error(NULL);
    }
    return found;
}

static void scope(vpiHandle at) {
    static const PLI_INT32 inner[] = {vpiInternalScope, vpiClassDefn};
    vpiHandle it, one, expression;
    char last[256] = "";
    int others = 0;
    size_t i;
    const PLI_INT32 type = vpi_get(vpiType, at);
    if (type == vpiNamedBegin) {
        it = vpi_iterate(vpiStmt, at);
        one = it ? vpi_scan(it) : NULL;
        if (one && (expression = first(one))) tree(expression, named(at));
    }
    it = vpi_iterate(vpiContAssign, at);
    while (it && (one = vpi_scan(it))) {
        char name[300];
        const char* left = vpi_get_str(vpiDecompile, vpi_handle(vpiLhs, one));
        others = strcmp(last, left) ? 0 : others + 1;
        snprintf(last, sizeof last, "%s", left);
        snprintf(name, sizeof name, others ? "%s.%s+%d" : "%s.%s", named(at), last, others);
        tree(one, name);
        bits(one, name);
    }
    it = vpi_iterate(vpiPort, at);
    while (it && (one = vpi_scan(it))) {
        vpiHandle port = one;
        if ((expression = vpi_handle(vpiHighConn, one))) {
            char name[256];
            /* The next string of vpi_get_str takes the place of the last (38.11),
               and C leaves the order of arguments open. */
            const char* instance = named(at);
            snprintf(name, sizeof name, "%s.%s", instance, vpi_get_str(vpiName, port));
            tree(expression, name);
        }
    }
    for (i = 0; i < sizeof inner / sizeof *inner; ++i) {
        it = vpi_iterate(inner[i], at);
        while (it && (one = vpi_scan(it)))
            scope(one);
    }
    vpi_chk_error(NULL);
}

static void ask(void) {
    vpiHandle it = vpi_iterate(vpiInstance, NULL), one;
    while (it && (one = vpi_scan(it)))
        scope(one);
}

static int parameter(const char* name) {
    s_vpi_value value = {vpiIntVal, {0}};
    vpiHandle object = vpi_handle_by_name((PLI_BYTE8*)name, NULL);
    vpi_chk_error(NULL);
    if (object) vpi_get_value(object, &value);
    return object ? value.value.integer : 0;
}

static PLI_INT32 call(PLI_BYTE8* data) {
    (void)data;
    ask();
    return 0;
}

static PLI_INT32 late(p_cb_data data) {
    (void)data;
    ask();
    return 0;
}

static PLI_INT32 schedule(PLI_BYTE8* data) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data at = {cbReadOnlySynch, late, NULL, &time, NULL, 0, NULL};
    (void)data;
    vpi_register_cb(&at);
    return 0;
}

static PLI_INT32 start(p_cb_data data) {
    (void)data;
    if (!parameter("top.WATCH")) return 0;
    watching = 1;
    ask();
    watching = 0;
    return 0;
}

/* What the values do besides following the design. */
static vpiHandle at(const char* name) { return vpi_handle_by_name((PLI_BYTE8*)name, NULL); }

/* The right side of the first statement of a named block. */
static vpiHandle right(const char* block) {
    return vpi_handle(vpiRhs, vpi_scan(vpi_iterate(vpiStmt, at(block))));
}

/* The outcome of the last request, which the next one forgets. */
static const char* outcome(void) {
    static char text[256];
    s_vpi_error_info error;
    snprintf(text, sizeof text, "%s", vpi_chk_error(&error) ? error.message : "no error");
    return text;
}

static PLI_INT32 told(p_cb_data data) {
    vpi_printf("%s at %u: %s\n", data->user_data, now(),
               data->value->format == vpiBinStrVal ? data->value->value.str : "no value");
    return 0;
}

static vpiHandle listen(vpiHandle object, const char* name) {
    s_vpi_value value = {vpiBinStrVal, {0}};
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data data = {cbValueChange, told, object, &time, &value, 0, NULL};
    data.user_data = (PLI_BYTE8*)name;
    vpiHandle callback = vpi_register_cb(&data);
    const char* error = outcome();
    if (!callback) vpi_printf("%s: %s\n", name, error);
    return callback;
}

static void formats(const char* block) {
    static const struct {
        PLI_INT32 format;
        const char* name;
    } all[] = {{vpiBinStrVal, "binary"}, {vpiOctStrVal, "octal"},    {vpiDecStrVal, "decimal"},
               {vpiHexStrVal, "hex"},    {vpiStringVal, "string"},   {vpiScalarVal, "scalar"},
               {vpiIntVal, "integer"},   {vpiRealVal, "real"},       {vpiTimeVal, "time"},
               {vpiVectorVal, "vector"}, {vpiObjTypeVal, "own type"}};
    size_t i;
    for (i = 0; i < sizeof all / sizeof *all; ++i) {
        s_vpi_value value = {all[i].format, {0}};
        const char* error;
        vpi_get_value(right(block), &value);
        error = outcome();
        vpi_printf("%s as %s: ", block, all[i].name);
        if (value.format == vpiSuppressVal)
            vpi_printf("%s\n", error);
        else if (value.format == vpiIntVal)
            vpi_printf("%d\n", value.value.integer);
        else if (value.format == vpiScalarVal)
            vpi_printf("scalar %d\n", value.value.scalar);
        else if (value.format == vpiRealVal)
            vpi_printf("%g\n", value.value.real);
        else if (value.format == vpiTimeVal)
            vpi_printf("%u %u\n", value.value.time->high, value.value.time->low);
        else if (value.format == vpiVectorVal)
            vpi_printf("%x %x\n", value.value.vector->aval, value.value.vector->bval);
        else if (all[i].format == vpiStringVal && *value.value.str < ' ')
            vpi_printf("character %d\n", *value.value.str);
        else
            vpi_printf("'%s'\n", value.value.str);
    }
}

static void uses(const char* name) {
    vpiHandle it = vpi_iterate(vpiUse, at(name)), one;
    if (!it) vpi_printf("no use of %s: %s\n", name, outcome());
    while (it && (one = vpi_scan(it)))
        vpi_printf("use of %s: %s line %d\n", name, vpi_get_str(vpiType, one),
                   (int)vpi_get(vpiLineNo, one));
}

static PLI_INT32 rules(PLI_BYTE8* data) {
    static const char* const used[] = {"top.a",     "top.a[0]", "top.a[7]",   "top.m",
                                       "top.LIMIT", "top.n",    "top.pass.i", "top.unused"};
    s_vpi_value value = {vpiIntVal, {0}};
    vpiHandle object, it;
    size_t i;
    (void)data;
    formats("top.sum");
    formats("top.text");
    formats("top.bit_of");
    /* A request evaluates once, with what the evaluation does. */
    for (i = 0; i < 2; ++i) {
        vpi_get_value(right("top.effect"), &value);
        vpi_printf("effect: %d", value.value.integer);
        vpi_get_value(at("top.calls"), &value);
        vpi_printf(" after %d calls\n", value.value.integer);
    }
    listen(right("top.effect"), "effect");
    object = right("top.indexed");
    vpi_get_value(object, &value);
    vpi_printf("indexed: %d (%s)\n", value.value.integer, outcome());
    vpi_put_value(object, &value, NULL, vpiNoDelay);
    vpi_printf("write: %s\n", outcome());
    listen(object, "indexed");
    vpi_get_value(at("top.calls"), &value);
    vpi_printf("%d calls in all\n", value.value.integer);
    /* What has no value, and what cannot be written or heard. */
    vpi_get_value(right("top.job.frame"), &value);
    vpi_printf("frame: %s\n", outcome());
    value.format = vpiIntVal;
    vpi_get_value(vpi_handle(vpiWith, right("top.called")), &value);
    vpi_printf("with: %s\n", outcome());
    value.format = vpiIntVal;
    vpi_get_value(right("top.random"), &value);
    vpi_printf("random: %s\n", outcome());
    value.format = vpiIntVal;
    vpi_get_value(right("top.nothing"), &value);
    vpi_printf("null handle: %s\n", outcome());
    value.format = vpiIntVal;
    it = vpi_iterate(vpiClassDefn, at("top"));
    object = vpi_scan(vpi_iterate(vpiMethods, vpi_scan(it)));
    vpi_get_value(vpi_handle(vpiRhs, vpi_handle(vpiStmt, object)), &value);
    vpi_printf("class definition: %s\n", outcome());
    value.format = vpiIntVal;
    vpi_put_value(right("top.sum"), &value, NULL, vpiNoDelay);
    vpi_printf("write: %s\n", outcome());
    listen(right("top.text"), "text");
    listen(right("top.sized"), "sized");
    /* A select that moves is an expression, and one that can be written. */
    object = right("top.moving");
    const char* name = vpi_get_str(vpiName, object);
    /* The full name takes the place of the name (38.11), so it is printed twice. */
    const char* full = vpi_get_str(vpiFullName, object);
    vpi_printf("%s of %s\n", name, full);
    vpi_get_value(object, &value);
    vpi_printf("moving: %d (%s)\n", value.value.integer, outcome());
    value.value.integer = 77;
    vpi_put_value(object, &value, NULL, vpiNoDelay);
    vpi_get_value(at("top.m[2]"), &value);
    vpi_printf("written: %d (%s)\n", value.value.integer, outcome());
    listen(object, "moving");
    vpi_remove_cb(listen(right("top.sum"), "removed"));
    listen(right("top.sum"), "sum");
    /* The terminals of a gate, and the delays of nets and of assignments. */
    it = vpi_iterate(vpiPrimTerm, at("top.gate"));
    while ((object = vpi_scan(it)))
        listen(object, vpi_get(vpiDirection, object) == vpiInput ? "input" : "output");
    vpi_get_value(vpi_handle(vpiDelay, at("top.late")), &value);
    vpi_printf("delay of the net: %d (%s)\n", value.value.integer, outcome());
    object = vpi_handle(vpiDelay, at("top.n"));
    vpi_printf("delay of another: %d (%s)\n", object != NULL, outcome());
    it = vpi_iterate(vpiContAssign, at("top"));
    object = vpi_scan(it);
    vpi_get_value(vpi_handle(vpiDelay, vpi_scan(vpi_iterate(vpiBit, object))), &value);
    vpi_printf("delay of a bit: %d (%s)\n", value.value.integer, outcome());
    for (i = 0; i < sizeof used / sizeof *used; ++i)
        uses(used[i]);
    /* Calls (37.42): the object of a method is no argument, and an output has
       no assignment. */
    it = vpi_iterate(vpiStmt, at("top.called"));
    while ((object = vpi_scan(it))) {
        static const struct {
            PLI_INT32 way;
            const char* name;
        } parts[] = {{vpiPrefix, "of"}, {vpiWith, "with"}, {vpiArgument, "given"}};
        if (vpi_get(vpiType, object) == vpiAssignment) object = vpi_handle(vpiRhs, object);
        vpi_printf("%s", vpi_get_str(vpiType, object));
        vpi_printf(" %s", vpi_get_str(vpiDecompile, object));
        for (i = 0; i < sizeof parts / sizeof *parts; ++i) {
            vpiHandle inner = parts[i].way == vpiArgument ? vpi_iterate(vpiArgument, object) : NULL;
            vpiHandle part = parts[i].way != vpiArgument ? vpi_handle(parts[i].way, object)
                             : inner                     ? vpi_scan(inner)
                                                         : NULL;
            for (; part; part = inner ? vpi_scan(inner) : NULL) {
                const char* text = vpi_get_str(vpiDecompile, part);
                vpi_printf(", %s %s", parts[i].name, text ? text : vpi_get_str(vpiName, part));
            }
        }
        vpi_chk_error(NULL);
        vpi_printf(", function %d\n", vpi_handle(vpiFunction, object) != NULL);
        vpi_chk_error(NULL);
    }
    /* The assignments to a net whose strengths meet, and to a forced one. */
    it = vpi_iterate(vpiContAssign, at("top.other"));
    while ((object = vpi_scan(it))) {
        value.format = vpiIntVal;
        vpi_get_value(object, &value);
        const char* error = outcome();
        vpi_printf("assignment in line %d: ", (int)vpi_get(vpiLineNo, object));
        vpi_printf(value.format == vpiIntVal ? "%d\n" : "%.0d%s\n", value.value.integer, error);
    }
    return 0;
}

static void setup(void) {
    s_vpi_systf_data task = {vpiSysTask, 0, "$ask", call, NULL, NULL, NULL};
    s_cb_data begin = {cbStartOfSimulation, start, NULL, NULL, NULL, 0, NULL};
    vpi_register_systf(&task);
    task.tfname = "$ask_late";
    task.calltf = schedule;
    vpi_register_systf(&task);
    task.tfname = "$rules";
    task.calltf = rules;
    vpi_register_systf(&task);
    vpi_register_cb(&begin);
}

void (*vlog_startup_routines[])(void) = {setup, NULL};
