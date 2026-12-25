// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* The matches of antecedents, which an extension of kirimasim tells (the
   matrix of tools/gen_vpi_antecedent_matrix.py). */
#include <stdio.h>
#include <string.h>
#include "kirimasim_vpi_user.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(*(a))))

static const struct {
    PLI_INT32 number;
    const char* text;
} reasons[] = {{cbKirimasimAssertionAntecedent, "Antecedent"},
               {cbAssertionSuccess, "Success"},
               {cbAssertionVacuousSuccess, "VacuousSuccess"},
               {cbAssertionFailure, "Failure"},
               {cbAssertionDisabledEvaluation, "DisabledEvaluation"},
               {cbAssertionKill, "Kill"}};

static char labels[256][64];
static vpiHandle handles[1536];
static int watched, placed;

static unsigned now(void) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    vpi_get_time(NULL, &time);
    return time.low;
}

static PLI_INT32 told(PLI_INT32 reason, p_vpi_time time, vpiHandle assertion,
                      p_vpi_attempt_info info, PLI_BYTE8* data) {
    int i;
    for (i = 0; reasons[i].number != reason; ++i) {}
    vpi_printf("@%u %s %s", time->low, data, reasons[i].text);
    if (time->type != vpiSimTime || time->high || !assertion) vpi_printf(" wrong");
    if (now() != time->low) vpi_printf(" told %u", now());
    if (info) vpi_printf(" of %u", info->attemptStartTime.low);
    if (i == 0) {
        const p_kirimasim_antecedent_info match = (p_kirimasim_antecedent_info)info;
        vpi_printf(" in %d", match->implication);
        if (match->attempt.detail.failExpr) vpi_printf(" wrong");
    }
    vpi_printf("\n");
    return 0;
}

static void watch(vpiHandle object, const char* label, int count) {
    int i;
    snprintf(labels[watched], sizeof labels[watched], "%s", label);
    for (i = 0; i < count; ++i)
        if (!(handles[placed++] = vpi_register_assertion_cb(object, reasons[i].number, told,
                                                            (PLI_BYTE8*)labels[watched])))
            vpi_printf("%s: no %s\n", label, reasons[i].text);
    ++watched;
}

/* $antecedents(results): the matches of every assertion of the design, and,
   when `results` is not 0, how its attempts end. */
static PLI_INT32 antecedents(PLI_BYTE8* data) {
    const vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    s_vpi_value results = {vpiIntVal, {0}};
    vpiHandle all, object;
    (void)data;
    vpi_get_value(vpi_scan(arguments), &results);
    vpi_free_object(arguments);
    all = vpi_iterate(vpiAssertion, NULL);
    while (all && (object = vpi_scan(all)))
        if (vpi_get(vpiType, object) != vpiPropertyInst &&
            vpi_get(vpiType, object) != vpiSequenceInst)
            watch(object, vpi_get_str(vpiName, object),
                  results.value.integer ? COUNT(reasons) : 1);
    return 0;
}

/* $forget: no callback any more. */
static PLI_INT32 forget(PLI_BYTE8* data) {
    (void)data;
    while (placed > 0) vpi_remove_cb(handles[--placed]);
    return 0;
}

/* $refuse("name"): the instance that is the whole property of an assertion
   does not take the reason. */
static PLI_INT32 refuse(PLI_BYTE8* data) {
    const vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    s_vpi_value name = {vpiStringVal, {0}};
    s_vpi_error_info error;
    vpiHandle object;
    (void)data;
    vpi_get_value(vpi_scan(arguments), &name);
    object = vpi_handle(vpiProperty, vpi_handle_by_name(name.value.str, NULL));
    vpi_free_object(arguments);
    if (vpi_get(vpiType, object) == vpiPropertySpec) object = vpi_handle(vpiPropertyExpr, object);
    if (vpi_get(vpiType, object) != vpiPropertyInst) vpi_printf("no instance\n");
    if (vpi_register_assertion_cb(object, cbKirimasimAssertionAntecedent, told, NULL))
        vpi_printf("placed\n");
    vpi_printf("%s\n", vpi_chk_error(&error) ? error.message : "no error");
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*call)(PLI_BYTE8*);
    } tasks[] = {{"$antecedents", antecedents}, {"$forget", forget}, {"$refuse", refuse}};
    int i;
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
