// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* What an application hears of assertions, and how it controls them (IEEE
   1800-2023 clause 39; the matrix of
   tools/gen_vpi_assertion_callback_matrix.py). */
#include <stdio.h>
#include <string.h>
#include "sv_vpi_user.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(*(a))))

struct name {
    PLI_INT32 number;
    const char* text;
};
#define REASON(name) {cbAssertion##name, #name}
#define CONTROL(name) {vpiAssertion##name, #name}
static const struct name reasons[] = {
    REASON(Start), REASON(Success), REASON(Failure), REASON(VacuousSuccess),
    REASON(DisabledEvaluation), REASON(StepSuccess), REASON(StepFailure), REASON(Lock),
    REASON(Unlock), REASON(Disable), REASON(Enable), REASON(Reset), REASON(Kill),
    REASON(EnablePassAction), REASON(EnableFailAction), REASON(DisablePassAction),
    REASON(DisableFailAction), REASON(EnableNonvacuousAction), REASON(DisableVacuousAction)};
static const struct name systems[] = {
    REASON(SysInitialized), REASON(SysOn), REASON(SysOff), REASON(SysKill), REASON(SysLock),
    REASON(SysUnlock), REASON(SysEnd), REASON(SysReset), REASON(SysEnablePassAction),
    REASON(SysEnableFailAction), REASON(SysDisablePassAction), REASON(SysDisableFailAction),
    REASON(SysEnableNonvacuousAction), REASON(SysDisableVacuousAction)};
static const struct name controls[] = {
    CONTROL(Lock), CONTROL(Unlock), CONTROL(Disable), CONTROL(Enable), CONTROL(Reset),
    CONTROL(DisablePassAction), CONTROL(EnablePassAction), CONTROL(DisableFailAction),
    CONTROL(EnableFailAction), CONTROL(DisableVacuousAction), CONTROL(EnableNonvacuousAction),
    CONTROL(Kill), CONTROL(EnableStep), CONTROL(DisableStep), CONTROL(SysLock),
    CONTROL(SysUnlock), CONTROL(SysOn), CONTROL(SysOff), CONTROL(SysKill), CONTROL(SysEnd),
    CONTROL(SysReset), CONTROL(SysEnablePassAction), CONTROL(SysEnableFailAction),
    CONTROL(SysDisablePassAction), CONTROL(SysDisableFailAction),
    CONTROL(SysEnableNonvacuousAction), CONTROL(SysDisableVacuousAction)};

static const char* named(const struct name* table, int count, PLI_INT32 number) {
    int i;
    for (i = 0; i < count; ++i)
        if (table[i].number == number) return table[i].text;
    return "?";
}

static unsigned now(void) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    vpi_get_time(NULL, &time);
    return time.low;
}

/* What is watched: its attempts, and the states of these by the order in which
   they are seen. */
struct watched {
    char label[64];
    unsigned began[256];
    int count, all;
    PLI_INT32 seen[64];
    int states;
};
static struct watched things[64];
static int watchedThings;

static const char* state(struct watched* thing, PLI_INT32 number) {
    static char text[2][16];
    static int turn;
    int i;
    if (number == 0) return "o";
    if (number == 1) return "x";
    for (i = 0; i < thing->states && thing->seen[i] != number; ++i) {}
    if (i == thing->states && i < COUNT(thing->seen)) thing->seen[thing->states++] = number;
    turn = !turn;
    snprintf(text[turn], sizeof text[turn], "s%d", i + 1);
    return text[turn];
}

/* An attempt is told from its beginning, when that was watched. */
static const char* order(struct watched* thing, PLI_INT32 reason, unsigned start) {
    int i;
    if (reason == cbAssertionStart) {
        if (thing->count < COUNT(thing->began)) thing->began[thing->count++] = start;
        return "";
    }
    if (!thing->all) return "";
    for (i = 0; i < thing->count; ++i)
        if (thing->began[i] == start) return "";
    return " before its start";
}

static PLI_INT32 told(PLI_INT32 reason, p_vpi_time time, vpiHandle assertion,
                      p_vpi_attempt_info info, PLI_BYTE8* data) {
    struct watched* thing = (struct watched*)data;
    int i;
    vpi_printf("@%u %s %s", time->low, thing->label, named(reasons, COUNT(reasons), reason));
    if (time->type != vpiSimTime || time->high || !assertion) vpi_printf(" wrong");
    if (now() != time->low) vpi_printf(" told %u", now());
    if (info) {
        vpi_printf(" of %u%s", info->attemptStartTime.low,
                   order(thing, reason, info->attemptStartTime.low));
        if (reason == cbAssertionFailure)
            vpi_printf(" by %s", vpi_get_str(vpiDecompile, info->detail.failExpr));
        if (reason == cbAssertionStepSuccess || reason == cbAssertionStepFailure) {
            const p_vpi_assertion_step_info step = info->detail.step;
            vpi_printf(" [");
            for (i = 0; i < step->matched_expression_count; ++i)
                vpi_printf("%s%s", i ? ", " : "",
                           vpi_get_str(vpiDecompile, step->matched_exprs[i]));
            vpi_printf("] %s", state(thing, step->stateFrom));
            vpi_printf("->%s",
                       reason == cbAssertionStepFailure ? "" : state(thing, step->stateTo));
        }
    }
    vpi_printf("\n");
    return 0;
}

static PLI_INT32 system_told(p_cb_data data) {
    vpi_printf("@%u system %s\n", now(), named(systems, COUNT(systems), data->reason) + 3);
    return 0;
}

static vpiHandle handles[1024];
static int placed;

/* The text of the next argument in `text`, or 0 without one. */
static int argument(vpiHandle arguments, char* text, int size) {
    s_vpi_value value = {vpiStringVal, {0}};
    const vpiHandle next = arguments ? vpi_scan(arguments) : NULL;
    if (!next) return 0;
    vpi_get_value(next, &value);
    snprintf(text, (size_t)size, "%s", value.value.str);
    return 1;
}

static void check(const char* what) {
    s_vpi_error_info error;
    if (vpi_chk_error(&error)) vpi_printf("%s: %s\n", what, error.message);
}

static void watch_one(vpiHandle object, const char* label, int instance) {
    struct watched* thing = &things[watchedThings++];
    int i;
    snprintf(thing->label, sizeof thing->label, "%s", label);
    thing->all = now() == 0;
    for (i = 0; i < COUNT(reasons); ++i) {
        /* One callback on steps is for both reasons. */
        if (reasons[i].number == cbAssertionStepFailure || (instance && i > 2)) continue;
        handles[placed] =
            vpi_register_assertion_cb(object, reasons[i].number, told, (PLI_BYTE8*)thing);
        if (!handles[placed++]) check(reasons[i].text);
    }
}

/* $watch("name", ...): every callback on these assertions. A name after "=" is
   for the property or sequence instance that the assertion has, and "*" for
   every assertion of the design. */
static PLI_INT32 watch(PLI_BYTE8* data) {
    const vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char text[256], label[300];
    (void)data;
    while (argument(arguments, text, sizeof text)) {
        const int instance = text[0] == '=';
        vpiHandle object = NULL;
        if (strcmp(text, "*") == 0) {
            const vpiHandle all = vpi_iterate(vpiAssertion, NULL);
            while (all && (object = vpi_scan(all)))
                if (vpi_get(vpiType, object) != vpiPropertyInst &&
                    vpi_get(vpiType, object) != vpiSequenceInst)
                    watch_one(object, vpi_get_str(vpiName, object), 0);
            continue;
        }
        object = vpi_handle_by_name(text + instance, NULL);
        if (instance) {
            object = vpi_handle(vpiProperty, object);
            if (vpi_get(vpiType, object) == vpiPropertySpec)
                object = vpi_handle(vpiPropertyExpr, object);
        }
        snprintf(label, sizeof label, "%s%s", instance ? "=" : "", strchr(text, '.') + 1);
        watch_one(object, label, instance);
    }
    return 0;
}

/* $unwatch: no callback that $watch placed. */
static PLI_INT32 unwatch(PLI_BYTE8* data) {
    (void)data;
    while (placed > 0)
        if (!vpi_remove_cb(handles[--placed])) check("remove");
    return 0;
}

/* Every callback on the assertion system, from before it is initialized. */
static void watch_system(void) {
    s_cb_data data;
    int i;
    for (i = 0; i < COUNT(systems); ++i) {
        memset(&data, 0, sizeof data);
        data.reason = systems[i].number;
        data.cb_rtn = system_told;
        vpi_register_cb(&data);
    }
}

/* $control("name", "handle or nothing"[, start]) */
static PLI_INT32 control(PLI_BYTE8* data) {
    const vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char what[64], where[256];
    s_vpi_time start = {vpiSimTime, 0, 0, 0};
    vpiHandle next, object;
    int i;
    (void)data;
    argument(arguments, what, sizeof what);
    argument(arguments, where, sizeof where);
    if ((next = vpi_scan(arguments))) {
        s_vpi_value value = {vpiIntVal, {0}};
        vpi_get_value(next, &value);
        start.low = (PLI_UINT32)value.value.integer;
        vpi_free_object(arguments);
    }
    object = where[0] ? vpi_handle_by_name(where, NULL) : NULL;
    for (i = 0; i < COUNT(controls) && strcmp(controls[i].text, what) != 0; ++i) {}
    if (i == COUNT(controls)) {
        vpi_printf("no control %s\n", what);
        return 0;
    }
    if (!vpi_control(controls[i].number, object, &start, vpiAssertionClockSteps))
        vpi_printf("@%u %s refused\n", now(), what);
    check(what);
    return 0;
}

/* $relay("name"): a callback that removes itself and places the next one. */
static vpiHandle runner;
static PLI_INT32 relayed(PLI_INT32 reason, p_vpi_time time, vpiHandle assertion,
                         p_vpi_attempt_info info, PLI_BYTE8* data) {
    static int count;
    const vpiHandle self = runner;
    vpi_printf("@%u relay %d of %u\n", time->low, count, info->attemptStartTime.low);
    if (++count < 6) runner = vpi_register_assertion_cb(assertion, reason, relayed, data);
    if (!vpi_remove_cb(self)) check("remove");
    return 0;
}
static PLI_INT32 relay(PLI_BYTE8* data) {
    const vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char text[256];
    while (argument(arguments, text, sizeof text))
        runner = vpi_register_assertion_cb(vpi_handle_by_name(text, NULL), cbAssertionStart,
                                           relayed, data);
    return 0;
}

static void refused(const char* what, int placed) {
    s_vpi_error_info error;
    const int failed = vpi_chk_error(&error);
    vpi_printf("%s: %s\n", what, failed ? error.message : placed ? "placed" : "nothing");
}

/* $refuse: what an application may not ask for. */
static PLI_INT32 refuse(PLI_BYTE8* data) {
    vpiHandle top = vpi_handle_by_name("top", NULL), whole = vpi_handle_by_name("top.whole", NULL);
    vpiHandle part = vpi_handle(vpiPropertyExpr,
                                vpi_handle(vpiProperty, vpi_handle_by_name("top.part", NULL)));
    vpiHandle instance = vpi_handle(vpiPropertyExpr, vpi_handle(vpiProperty, whole));
    vpiHandle operands = vpi_iterate(vpiOperand, part), inner = NULL;
    s_vpi_time start = {vpiSimTime, 0, 5, 0};
    s_cb_data system;
    int i;
#define PLACE(what, object, reason, routine)                                                       \
    refused(what, vpi_register_assertion_cb(object, reason, routine, data) != NULL)
    vpi_scan(operands);
    PLACE("part of a property", vpi_scan(operands), cbAssertionStart, told);
    operands = vpi_iterate(vpiOperand,
                           vpi_handle(vpiPropertyExpr,
                                      vpi_handle(vpiPropertySpec,
                                                 vpi_handle_by_name("top.q", NULL))));
    vpi_scan(operands);
    inner = vpi_scan(operands);
    PLACE("part of a declaration", inner, cbAssertionStart, told);
    PLACE("kill of an instance", instance, cbAssertionKill, told);
    PLACE("system reason", whole, cbAssertionSysOn, told);
    PLACE("no reason", whole, 0, told);
    PLACE("module", top, cbAssertionStart, told);
    PLACE("no routine", whole, cbAssertionStart, NULL);
    refused("control of an instance", vpi_control(vpiAssertionDisable, instance));
    refused("control of a module", vpi_control(vpiAssertionReset, top));
    refused("other step", vpi_control(vpiAssertionEnableStep, whole, &start, 0));
    refused("system control of an assertion", vpi_control(vpiAssertionSysOff, whole));
    PLACE("good", whole, cbAssertionReset, told);
    vpi_control(vpiAssertionSysEnd, NULL);
    PLACE("after the end", whole, cbAssertionStart, told);
    memset(&system, 0, sizeof system);
    system.reason = cbAssertionSysOn;
    system.cb_rtn = system_told;
    refused("after the end", vpi_register_cb(&system) != NULL);
    for (i = 0; i < 2; ++i) vpi_control(i ? vpiAssertionReset : vpiAssertionSysOn, i ? whole : NULL);
#undef PLACE
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*call)(PLI_BYTE8*);
    } tasks[] = {{"$watch", watch}, {"$unwatch", unwatch}, {"$control", control}, {"$refuse", refuse},
                 {"$relay", relay}};
    int i;
    watch_system();
    for (i = 0; i < COUNT(tasks); ++i) {
        s_vpi_systf_data data;
        memset(&data, 0, sizeof data);
        data.type = vpiSysTask;
        data.tfname = (PLI_BYTE8*)tasks[i].name;
        data.calltf = tasks[i].call;
        vpi_register_systf(&data);
    }
}
void (*vlog_startup_routines[])(void) = {startup, 0};
