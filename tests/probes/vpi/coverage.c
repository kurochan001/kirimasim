/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* Coverage through VPI (VPI_SPEC.md, "Coverage"; IEEE 1800-2023 40.5):
     $see("<name>"): what the object with this full name holds, in one line
     $statements("<name>"): every statement of an instance, a task or a method
     $machines("<name>"): the state machines of an instance, and their states
     $steer(control, type, "<name>"): vpi_control with an instance or an
       assertion, or with a file for a save and a merge; it prints the result
     $wrong("<instance>", "<assertion>", "<variable>"): what is refused
   A dash is a number that the run does not count. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static char text[3][256];
static int number[2];

static void take(void) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    int texts = 0, numbers = 0;
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;) {
        s_vpi_value value;
        const int string = vpi_get(vpiConstType, a) == vpiStringConst;
        value.format = string ? vpiStringVal : vpiIntVal;
        vpi_get_value(a, &value);
        if (string)
            snprintf(text[texts++], sizeof text[0], "%s", value.value.str);
        else
            number[numbers++] = value.value.integer;
    }
}

/* A property; one that is not known says why as an error. */
static const char* of(PLI_INT32 property, vpiHandle object) {
    static char out[8][16];
    static int next = 0;
    char* made = out[next = (next + 1) % 8];
    const PLI_INT32 n = vpi_get(property, object);
    const int failed = vpi_chk_error(0) != 0;
    snprintf(made, sizeof out[0], failed == (n == vpiUndefined) ? (failed ? "-" : "%d") : "?%d", n);
    return made;
}

static void three(vpiHandle object) {
    vpi_printf(" %s %s %s", of(vpiCoveredMax, object), of(vpiCovered, object),
               of(vpiCoveredCount, object));
}

static int assertion(PLI_INT32 type) {
    return type == vpiAssert || type == vpiAssume || type == vpiCover || type == vpiRestrict ||
           type == vpiImmediateAssert || type == vpiImmediateAssume || type == vpiImmediateCover;
}

static void six(vpiHandle object) {
    vpi_printf(" %s %s %s %s %s %s", of(vpiAssertAttemptCovered, object),
               of(vpiAssertSuccessCovered, object), of(vpiAssertVacuousSuccessCovered, object),
               of(vpiAssertFailureCovered, object), of(vpiAssertDisableCovered, object),
               of(vpiAssertKillCovered, object));
}

static PLI_INT32 see(PLI_BYTE8* unused) {
    (void)unused;
    take();
    vpiHandle object = vpi_handle_by_name(text[0], 0);
    const PLI_INT32 type = object ? vpi_get(vpiType, object) : 0;
    vpi_printf("%s", object ? "see" : "none");
    if (type == vpiModule || type == vpiInterface || type == vpiProgram || type == vpiPackage) {
        vpi_printf(" %s %s %s %s", of(vpiAssertCoverage, object), of(vpiFsmStateCoverage, object),
                   of(vpiStatementCoverage, object), of(vpiToggleCoverage, object));
    } else if (object) {
        three(object);
        if (assertion(type)) six(object);
    }
    vpi_printf("\n");
    return 0;
}

static int made;

static void tree(vpiHandle statement, int above) {
    if (!statement) return;
    const PLI_INT32 type = vpi_get(vpiType, statement);
    const int self = made++;
    const int block = type == vpiBegin || type == vpiNamedBegin || type == vpiFork ||
                      type == vpiNamedFork;
    /* slang gives no place to a block that the source does not write. */
    vpi_printf("%d %d %s %d", self, above, vpi_get_str(vpiType, statement) + 3,
               block ? 0 : vpi_get(vpiLineNo, statement));
    three(statement);
    if (assertion(type)) six(statement);
    vpi_printf("\n");
    if (type == vpiCase) {
        vpiHandle items = vpi_iterate(vpiCaseItem, statement);
        for (vpiHandle item; items && (item = vpi_scan(items)) != 0;)
            tree(vpi_handle(vpiStmt, item), self);
    } else if (block) {
        vpiHandle inside = vpi_iterate(vpiStmt, statement);
        for (vpiHandle one; inside && (one = vpi_scan(inside)) != 0;)
            tree(one, self);
    } else if (type != vpiAssignment) {
        tree(vpi_handle(vpiStmt, statement), self);
        tree(vpi_handle(vpiElseStmt, statement), self);
    }
    vpi_chk_error(0);
}

static void of_scope(vpiHandle scope) {
    static const PLI_INT32 kinds[] = {vpiProcess, vpiTaskFunc, vpiInternalScope};
    const PLI_INT32 type = vpi_get(vpiType, scope);
    if (type == vpiTask || type == vpiFunction) {
        tree(vpi_handle(vpiStmt, scope), -1);
        return;
    }
    for (int k = 0; k < 3; ++k) {
        vpiHandle it = vpi_iterate(kinds[k], scope);
        for (vpiHandle one; it && (one = vpi_scan(it)) != 0;)
            if (k == 0 || k == 1)
                tree(vpi_handle(vpiStmt, one), -1);
            else if (vpi_get(vpiType, one) == vpiGenScope)
                of_scope(one);
    }
}

static PLI_INT32 statements(PLI_BYTE8* unused) {
    (void)unused;
    take();
    made = 0;
    vpiHandle scope = vpi_handle_by_name(text[0], 0);
    if (scope) of_scope(scope);
    vpi_chk_error(0);
    vpi_printf("%d statements\n", made);
    return 0;
}

static PLI_INT32 machines(PLI_BYTE8* unused) {
    (void)unused;
    take();
    int found = 0;
    vpiHandle it = vpi_iterate(vpiFsm, vpi_handle_by_name(text[0], 0));
    for (vpiHandle machine; it && (machine = vpi_scan(it)) != 0; ++found) {
        s_vpi_value value;
        value.format = vpiBinStrVal;
        vpi_printf("%s", vpi_get_str(vpiName, machine));
        vpi_printf(" %s", vpi_get_str(vpiFullName, machine));
        vpi_printf(" %s line %d", vpi_get_str(vpiType, machine) + 3, vpi_get(vpiLineNo, machine));
        vpi_printf(" in %s", vpi_get_str(vpiFullName, vpi_handle(vpiScope, machine)));
        three(machine);
        vpiHandle expression = vpi_handle(vpiFsmStateExpression, machine);
        vpi_printf(" = %s", vpi_get_str(vpiDecompile, expression));
        vpi_printf(" %s %d", vpi_get_str(vpiType, expression) + 3, vpi_get(vpiSize, expression));
        vpi_get_value(expression, &value);
        vpi_printf(" %s", value.value.str);
        vpiHandle states = vpi_iterate(vpiFsmStates, machine);
        for (vpiHandle state; states && (state = vpi_scan(states)) != 0;) {
            value.format = vpiBinStrVal;
            vpi_printf(" | %s", vpi_get_str(vpiType, state) + 3);
            vpi_get_value(state, &value);
            vpi_printf(" %s", value.value.str);
            three(state);
        }
        vpi_printf("\n");
        if (vpi_chk_error(0)) vpi_printf("an error\n");
    }
    vpi_chk_error(0);
    vpi_printf("%d machines\n", found);
    return 0;
}

static PLI_INT32 steer(PLI_BYTE8* unused) {
    (void)unused;
    take();
    const PLI_INT32 control = vpiCoverageStart + number[0], type = vpiAssertCoverage + number[1];
    PLI_INT32 result;
    if (control == vpiCoverageSave || control == vpiCoverageMerge)
        result = vpi_control(control, type, text[0]);
    else
        result = vpi_control(control, type, vpi_handle_by_name(text[0], 0));
    vpi_printf(vpi_chk_error(0) ? "error %d\n" : "%d\n", result);
    return 0;
}

static void refused(const char* what, PLI_INT32 result) {
    s_vpi_error_info error;
    const int failed = vpi_chk_error(&error);
    vpi_printf("%s: %d %s\n", what, result, failed ? error.message : "accepted");
}

static PLI_INT32 wrong(PLI_BYTE8* unused) {
    (void)unused;
    take();
    vpiHandle instance = vpi_handle_by_name(text[0], 0), check = vpi_handle_by_name(text[1], 0),
              variable = vpi_handle_by_name(text[2], 0);
    refused("max of an instance", vpi_get(vpiCoveredMax, instance));
    refused("type of an assertion", vpi_get(vpiAssertCoverage, check));
    refused("type of a variable", vpi_get(vpiToggleCoverage, variable));
    refused("attempts of a variable", vpi_get(vpiAssertAttemptCovered, variable));
    refused("stop without a type", vpi_control(vpiCoverageStop, vpiCovered, instance));
    refused("stop of a variable", vpi_control(vpiCoverageStop, vpiToggleCoverage, variable));
    refused("statements of an assertion", vpi_control(vpiCoverageStop, vpiStatementCoverage, check));
    refused("merge of nothing", vpi_control(vpiCoverageMerge, vpiToggleCoverage, "no file"));
    refused("save without a name", vpi_control(vpiCoverageSave, vpiToggleCoverage, ""));
    refused("machines of a variable", vpi_iterate(vpiFsm, variable) != 0);
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*run)(PLI_BYTE8*);
    } tasks[] = {{"$see", see}, {"$statements", statements}, {"$machines", machines},
                 {"$steer", steer}, {"$wrong", wrong}};
    for (unsigned i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data data;
        memset(&data, 0, sizeof data);
        data.type = vpiSysTask;
        data.tfname = (PLI_BYTE8*)tasks[i].name;
        data.calltf = tasks[i].run;
        vpi_register_systf(&data);
    }
}
void (*vlog_startup_routines[])(void) = {startup, 0};
