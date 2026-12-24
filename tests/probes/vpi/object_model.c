// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/* Writes the objects under a scope as a tree (VPI_SPEC.md, "The object
   model"): one line for each process, statement, assignment and primitive, by
   the arrows and properties of the diagrams of IEEE 1800-2023 37, with its
   line in the source. The arrows are this application's own reading of the
   diagrams. $walk("path") starts from an instance. */
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

enum { EXPR = 0, STMT = 1, MANY = 2, NUMBER = 4, NAME = 8, TEXT = 16 };
struct row {
    PLI_INT32 type, key;
    int how;
    const char *label;
};
static const struct row rows[] = {
    {vpiAlways, vpiAlwaysType, NAME, "type"},
    {vpiInitial, vpiStmt, STMT, ""},
    {vpiAlways, vpiStmt, STMT, ""},
    {vpiFinal, vpiStmt, STMT, ""},
    {vpiTask, vpiStmt, STMT, ""},
    {vpiFunction, vpiStmt, STMT, ""},
    {vpiBegin, vpiStmt, STMT | MANY, ""},
    {vpiNamedBegin, vpiStmt, STMT | MANY, ""},
    {vpiFork, vpiJoinType, NAME, "type"},
    {vpiNamedFork, vpiJoinType, NAME, "type"},
    {vpiFork, vpiStmt, STMT | MANY, ""},
    {vpiNamedFork, vpiStmt, STMT | MANY, ""},
    {vpiAssignment, vpiOpType, NAME, "op"},
    {vpiAssignment, vpiBlocking, NUMBER, "blocking"},
    {vpiAssignment, vpiLhs, EXPR, "lhs"},
    {vpiAssignment, vpiRhs, EXPR, "rhs"},
    {vpiAssignment, vpiDelayControl, STMT, "delay:"},
    {vpiAssignment, vpiEventControl, STMT, "event:"},
    {vpiAssignment, vpiRepeatControl, STMT, "repeat:"},
    {vpiAssignStmt, vpiLhs, EXPR, "lhs"},
    {vpiAssignStmt, vpiRhs, EXPR, "rhs"},
    {vpiDeassign, vpiLhs, EXPR, "lhs"},
    {vpiForce, vpiLhs, EXPR, "lhs"},
    {vpiForce, vpiRhs, EXPR, "rhs"},
    {vpiRelease, vpiLhs, EXPR, "lhs"},
    {vpiIf, vpiQualifier, NUMBER, "qualifier"},
    {vpiIf, vpiCondition, EXPR, "if"},
    {vpiIf, vpiStmt, STMT, ""},
    {vpiIfElse, vpiQualifier, NUMBER, "qualifier"},
    {vpiIfElse, vpiCondition, EXPR, "if"},
    {vpiIfElse, vpiStmt, STMT, ""},
    {vpiIfElse, vpiElseStmt, STMT, "else:"},
    {vpiCase, vpiCaseType, NAME, "type"},
    {vpiCase, vpiQualifier, NUMBER, "qualifier"},
    {vpiCase, vpiCondition, EXPR, "of"},
    {vpiCase, vpiCaseItem, STMT | MANY, ""},
    {vpiCaseItem, vpiExpr, EXPR | MANY, "when"},
    {vpiCaseItem, vpiStmt, STMT, ""},
    {vpiFor, vpiLocalVarDecls, NUMBER, "local"},
    {vpiFor, vpiForInitStmt, STMT | MANY, "init:"},
    {vpiFor, vpiCondition, EXPR, "while"},
    {vpiFor, vpiForIncStmt, STMT | MANY, "step:"},
    {vpiFor, vpiStmt, STMT, ""},
    {vpiForeachStmt, vpiVariables, EXPR, "in"},
    {vpiForeachStmt, vpiLoopVars, EXPR | MANY, "over"},
    {vpiForeachStmt, vpiStmt, STMT, ""},
    {vpiWhile, vpiCondition, EXPR, "while"},
    {vpiWhile, vpiStmt, STMT, ""},
    {vpiDoWhile, vpiCondition, EXPR, "while"},
    {vpiDoWhile, vpiStmt, STMT, ""},
    {vpiRepeat, vpiCondition, EXPR, "times"},
    {vpiRepeat, vpiStmt, STMT, ""},
    {vpiForever, vpiStmt, STMT, ""},
    {vpiWait, vpiCondition, EXPR, "for"},
    {vpiWait, vpiStmt, STMT, ""},
    {vpiOrderedWait, vpiCondition, EXPR | MANY, "for"},
    {vpiOrderedWait, vpiStmt, STMT, ""},
    {vpiOrderedWait, vpiElseStmt, STMT, "else:"},
    {vpiDelayControl, vpiDelay, EXPR, "by"},
    {vpiDelayControl, vpiStmt, STMT, ""},
    {vpiEventControl, vpiCondition, EXPR, "at"},
    {vpiEventControl, vpiStmt, STMT, ""},
    {vpiRepeatControl, vpiExpr, EXPR, "times"},
    {vpiRepeatControl, vpiEventControl, STMT, ""},
    {vpiEventStmt, vpiBlocking, NUMBER, "blocking"},
    {vpiEventStmt, vpiNamedEvent, EXPR, "event"},
    {vpiDisable, vpiExpr, EXPR, "scope"},
    {vpiReturnStmt, vpiCondition, EXPR, "value"},
    {vpiImmediateAssert, vpiExpr, EXPR, "of"},
    {vpiImmediateAssert, vpiStmt, STMT, ""},
    {vpiImmediateAssert, vpiElseStmt, STMT, "else:"},
    {vpiImmediateAssume, vpiExpr, EXPR, "of"},
    {vpiImmediateCover, vpiExpr, EXPR, "of"},
    {vpiImmediateCover, vpiStmt, STMT, ""},
    {vpiTaskCall, vpiTask, EXPR, "task"},
    {vpiTaskCall, vpiArgument, EXPR | MANY, "with"},
    {vpiSysTaskCall, vpiArgument, EXPR | MANY, "with"},
    {vpiFuncCall, vpiFunction, EXPR, "function"},
    {vpiFuncCall, vpiArgument, EXPR | MANY, "with"},
    {vpiSysFuncCall, vpiArgument, EXPR | MANY, "with"},
    {vpiMethodFuncCall, vpiPrefix, EXPR, "prefix"},
    {vpiMethodTaskCall, vpiPrefix, EXPR, "prefix"},
    {vpiOperation, vpiOpType, NAME, ""},
    {vpiOperation, vpiOperand, EXPR | MANY, ""},
    {vpiBitSelect, vpiParent, EXPR, "of"},
    {vpiBitSelect, vpiIndex, EXPR | MANY, "at"},
    {vpiBitSelect, vpiConstantSelect, NUMBER, "constant"},
    {vpiVarSelect, vpiParent, EXPR, "of"},
    {vpiVarSelect, vpiIndex, EXPR | MANY, "at"},
    {vpiVarSelect, vpiConstantSelect, NUMBER, "constant"},
    {vpiPartSelect, vpiParent, EXPR, "of"},
    {vpiPartSelect, vpiLeftRange, EXPR, "left"},
    {vpiPartSelect, vpiRightRange, EXPR, "right"},
    {vpiPartSelect, vpiConstantSelect, NUMBER, "constant"},
    {vpiIndexedPartSelect, vpiParent, EXPR, "of"},
    {vpiIndexedPartSelect, vpiBaseExpr, EXPR, "base"},
    {vpiIndexedPartSelect, vpiWidthExpr, EXPR, "width"},
    {vpiIndexedPartSelect, vpiIndexedPartSelectType, NAME, "type"},
    {vpiIndexedPartSelect, vpiConstantSelect, NUMBER, "constant"},
    {vpiTaggedPattern, vpiPattern, EXPR, "of"},
    {vpiStructPattern, vpiPattern, EXPR | MANY, "of"},
    {vpiContAssign, vpiStrength0, NAME, "strength0"},
    {vpiContAssign, vpiStrength1, NAME, "strength1"},
    {vpiContAssign, vpiNetDeclAssign, NUMBER, "declared"},
    {vpiContAssign, vpiDelay, EXPR, "delay"},
    {vpiContAssign, vpiLhs, EXPR, "lhs"},
    {vpiContAssign, vpiRhs, EXPR, "rhs"},
    {vpiGate, vpiPrimType, NAME, "type"},
    {vpiSwitch, vpiPrimType, NAME, "type"},
    {vpiUdp, vpiPrimType, NAME, "type"},
    {vpiUdp, vpiDefName, TEXT, "definition"},
    {vpiGate, vpiSize, NUMBER, "inputs"},
    {vpiSwitch, vpiSize, NUMBER, "inputs"},
    {vpiUdp, vpiSize, NUMBER, "inputs"},
    {vpiGate, vpiDelay, EXPR, "delay"},
    {vpiSwitch, vpiDelay, EXPR, "delay"},
    {vpiUdp, vpiDelay, EXPR, "delay"},
    {vpiGate, vpiIndex, EXPR | MANY, "index"},
    {vpiGate, vpiPrimTerm, EXPR | MANY, "terms"},
    {vpiSwitch, vpiPrimTerm, EXPR | MANY, "terms"},
    {vpiUdp, vpiPrimTerm, EXPR | MANY, "terms"},
    {vpiPrimTerm, vpiTermIndex, NUMBER, "index"},
    {vpiPrimTerm, vpiDirection, NAME, "direction"},
    {vpiPrimTerm, vpiExpr, EXPR, "to"},
    {vpiGateArray, vpiSize, NUMBER, "size"},
    {vpiGateArray, vpiRange, EXPR | MANY, "range"},
    {vpiGateArray, vpiGate, STMT | MANY, ""},
    {vpiModuleArray, vpiSize, NUMBER, "size"},
    {vpiModuleArray, vpiRange, EXPR | MANY, "range"},
    {vpiModuleArray, vpiModule, EXPR | MANY, "members"},
    {vpiRange, vpiSize, NUMBER, "size"},
    {vpiRange, vpiLeftRange, EXPR, "left"},
    {vpiRange, vpiRightRange, EXPR, "right"},
};

static vpiHandle process, instance;

/* A text without the prefix of the names of the annexes. */
static const char *bare(PLI_BYTE8 *text) {
    if (!text) return "?";
    return strncmp((const char *)text, "vpi", 3) == 0 ? (const char *)text + 3
                                                      : (const char *)text;
}
/* Whether the last call failed; the error is then done with. */
static int quiet(void) {
    s_vpi_error_info unused;
    return vpi_chk_error(&unused) != 0;
}
static int selection(PLI_INT32 type) {
    return type == vpiBitSelect || type == vpiVarSelect || type == vpiPartSelect ||
           type == vpiIndexedPartSelect;
}
static void show(vpiHandle, int depth, vpiHandle scope, const char *label);
static void inner(vpiHandle, int depth, vpiHandle scope);

static void expression(vpiHandle object) {
    const PLI_INT32 type = vpi_get(vpiType, object);
    const char *name = NULL;
    int complete = 0;
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; ++i)
        complete |= rows[i].type == type;
    /* A subroutine and an instance are named, not opened. */
    if (type == vpiTask || type == vpiFunction || type == vpiNamedBegin || type == vpiNamedFork ||
        type == vpiModule)
        complete = 0;
    if (complete) vpi_printf("(");
    vpi_printf("%s", bare(vpi_get_str(vpiType, object)));
    if (type == vpiConstant)
        name = (const char *)vpi_get_str(vpiDecompile, object);
    else if (type != vpiOperation && type != vpiPrimTerm && type != vpiRange)
        name = (const char *)vpi_get_str(type == vpiModule ? vpiFullName : vpiName, object);
    if (name) vpi_printf(":%s", name);
    if (type == vpiOperation) vpi_printf(" `%s`", vpi_get_str(vpiDecompile, object));
    if (selection(type)) {
        s_vpi_value value;
        value.format = vpiHexStrVal;
        value.value.str = NULL;
        vpi_get_value(object, &value);
        vpi_printf("=%s", value.value.str ? (const char *)value.value.str : "none");
    }
    quiet();
    if (!complete) return;
    inner(object, -1, NULL);
    vpi_printf(")");
}

/* The parts of an object: those on its line first, then the statements below
   it, when depth is not negative. */
static void inner(vpiHandle object, int depth, vpiHandle scope) {
    const PLI_INT32 type = vpi_get(vpiType, object);
    for (int pass = 0; pass < (depth < 0 ? 1 : 2); ++pass) {
        for (unsigned i = 0; i < sizeof rows / sizeof *rows; ++i) {
            const struct row *row = &rows[i];
            if (row->type != type || !!(row->how & STMT) != pass) continue;
            if (row->how & (NUMBER | NAME | TEXT)) {
                vpi_printf(" %s%s", row->label, *row->label ? "=" : "");
                if (row->how & NUMBER)
                    vpi_printf("%d", (int)vpi_get(row->key, object));
                else
                    vpi_printf("%s", bare(vpi_get_str(row->key, object)));
                quiet();
                continue;
            }
            vpiHandle items = row->how & MANY ? vpi_iterate(row->key, object) : NULL;
            vpiHandle part = row->how & MANY ? (items ? vpi_scan(items) : NULL)
                                             : vpi_handle(row->key, object);
            s_vpi_error_info problem;
            if (vpi_chk_error(&problem)) vpi_printf(" !%s", problem.message);
            if (!part) continue;
            if (!pass) vpi_printf(" %s%s", row->label, *row->label ? "=" : "");
            for (int first = 1; part; first = 0) {
                if (pass)
                    show(part, depth, scope, row->label);
                else {
                    if (!first) vpi_printf(",");
                    expression(part);
                }
                part = items ? vpi_scan(items) : NULL;
            }
        }
        if (!pass && depth >= 0) vpi_printf("\n");
    }
}

static int is(vpiHandle got, vpiHandle wanted) {
    quiet();
    return got && wanted ? vpi_compare_objects(got, wanted) : got == wanted;
}

/* One statement, process or structural object on its own line. */
static void show(vpiHandle object, int depth, vpiHandle scope, const char *label) {
    const PLI_INT32 type = vpi_get(vpiType, object);
    const char *name = (const char *)vpi_get_str(vpiName, object);
    vpi_printf("%d ", (int)vpi_get(vpiLineNo, object));
    for (int i = 0; i < depth; ++i)
        vpi_printf(".");
    vpi_printf("%s%s", label, bare(vpi_get_str(vpiType, object)));
    if (name && *name && type != vpiConstant) {
        /* The type's name was in the same buffer (38.12). */
        name = (const char *)vpi_get_str(vpiName, object);
        vpi_printf(":%s", name);
    }
    quiet();
    if (type == vpiInitial || type == vpiAlways || type == vpiFinal)
        process = object;
    else if (type != vpiCaseItem && type != vpiRepeatControl && type != vpiTask && type != vpiFunction &&
             type != vpiContAssign && type != vpiGate && type != vpiSwitch && type != vpiUdp &&
             type != vpiGateArray && type != vpiModuleArray &&
             !is(vpi_handle(vpiProcess, object), process))
        vpi_printf(" !process");
    if (!is(vpi_handle(vpiScope, object), scope)) vpi_printf(" !scope");
    if (type != vpiTask && type != vpiFunction && !is(vpi_handle(vpiModule, object), instance))
        vpi_printf(" !module");
    vpiHandle inside = scope;
    if (type == vpiNamedBegin || type == vpiNamedFork || type == vpiForeachStmt ||
        type == vpiTask || type == vpiFunction || (type == vpiFor && vpi_get(vpiLocalVarDecls, object)))
        inside = object;
    if (type == vpiBegin || type == vpiFork) {
        vpiHandle variables = vpi_iterate(vpiVariables, object);
        if (variables) {
            inside = object;
            vpi_release_handle(variables);
        }
    }
    quiet();
    inner(object, depth + 1, inside);
}

static void walk(vpiHandle scope) {
    static const PLI_INT32 members[] = {vpiProcess,     vpiTaskFunc,      vpiContAssign,
                                        vpiPrimitive,   vpiPrimitiveArray, vpiModuleArray};
    for (unsigned i = 0; i < sizeof members / sizeof *members; ++i) {
        vpiHandle items = vpi_iterate(members[i], scope), item;
        while (items && (item = vpi_scan(items))) {
            process = NULL;
            show(item, 0, scope, "");
        }
    }
    vpiHandle blocks = vpi_iterate(vpiGenScope, scope), block;
    while (blocks && (block = vpi_scan(blocks))) {
        vpi_printf("%s\n", vpi_get_str(vpiName, block));
        walk(block);
    }
}

static PLI_INT32 start(PLI_BYTE8 *unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    s_vpi_value path;
    (void)unused;
    path.format = vpiStringVal;
    vpi_get_value(vpi_scan(arguments), &path);
    vpi_release_handle(arguments);
    instance = vpi_handle_by_name(path.value.str, NULL);
    walk(instance);
    return 0;
}

/* The rules of VPI_SPEC.md, "The object model", that the tree does not show. */
static vpiHandle named(const char *name) {
    vpiHandle found = vpi_handle_by_name((PLI_BYTE8 *)name, NULL);
    quiet();
    return found;
}
static void outcome(const char *what) {
    s_vpi_error_info problem;
    const int failed = vpi_chk_error(&problem) != 0;
    char text[200];
    snprintf(text, sizeof text, "%s", failed ? (const char *)problem.message : "no error");
    vpi_printf("%s: %s\n", what, text);
}
static const char *value(vpiHandle object) {
    s_vpi_value got;
    got.format = vpiHexStrVal;
    got.value.str = NULL;
    vpi_get_value(object, &got);
    return quiet() || !got.value.str ? "none" : (const char *)got.value.str;
}
static void put(vpiHandle object, int number) {
    s_vpi_value given;
    given.format = vpiIntVal;
    given.value.integer = number;
    vpi_put_value(object, &given, NULL, vpiNoDelay);
}
static void delays(const char *what, vpiHandle object, int count) {
    s_vpi_time times[3];
    s_vpi_delay delay;
    memset(&delay, 0, sizeof delay);
    delay.da = times;
    delay.no_of_delays = count;
    delay.time_type = vpiSimTime;
    vpi_get_delays(object, &delay);
    const int failed = quiet();
    vpi_printf("%s:", what);
    if (failed)
        vpi_printf(" none");
    else
        for (int i = 0; i < count; ++i)
            vpi_printf(" %d", (int)times[i].low);
    vpi_printf("\n");
}
/* The nth statement of the first initial procedure of top.u. */
static vpiHandle statement(int n) {
    vpiHandle procedures = vpi_iterate(vpiInitial, named("top.u"));
    vpiHandle items = vpi_iterate(vpiStmt, vpi_handle(vpiStmt, vpi_scan(procedures)));
    vpiHandle item = vpi_scan(items);
    while (n-- && item)
        item = vpi_scan(items);
    return item;
}
static PLI_INT32 rules(PLI_BYTE8 *unused) {
    (void)unused;
    vpiHandle item, items, left, right;
    items = vpi_iterate(vpiInstance, NULL);
    while ((item = vpi_scan(items)))
        vpi_printf("instance %s\n", vpi_get_str(vpiName, item));
    items = vpi_iterate(vpiTaskFunc, named("top.u"));
    while ((item = vpi_scan(items)))
        vpi_printf("subroutine %s\n", vpi_get_str(vpiName, item));

    items = vpi_iterate(vpiTaskFunc, named("pack"));
    while ((item = vpi_scan(items)))
        vpi_printf("subroutine of the package %s\n", vpi_get_str(vpiName, item));
    vpi_printf("argument by name: %d\n", named("top.u.used.x") != NULL);
    items = vpi_iterate(vpiTaskFunc, named("top.u"));
    item = vpi_handle(vpiCondition, vpi_handle(vpiStmt, vpi_scan(items)));
    items = vpi_iterate(vpiOperand, item);
    vpi_printf("argument outside a call: %s\n", value(vpi_scan(items)));

    left = vpi_handle(vpiLhs, statement(0));
    right = vpi_handle(vpiRhs, statement(0));
    vpi_printf("target is the variable: %d\n", vpi_compare_objects(left, named("top.u.v")));
    vpi_printf("target is itself again: %d\n",
               vpi_compare_objects(left, vpi_handle(vpiLhs, statement(0))));
    vpi_printf("two places: %d\n", vpi_compare_objects(right, vpi_handle(vpiRhs, statement(1))));
    vpi_printf("one place: %d\n", vpi_compare_objects(right, vpi_handle(vpiRhs, statement(0))));
    vpi_printf("operation: %s\n", value(right));
    vpi_iterate(vpiCaseItem, right);
    outcome("no such relation");
    vpi_handle(vpiElseStmt, statement(6));
    outcome("no else");

    /* Selects follow their indices. */
    left = vpi_handle(vpiLhs, statement(2));
    vpi_printf("element: %s constant %d\n", value(left), (int)vpi_get(vpiConstantSelect, left));
    put(named("top.u.n"), 2);
    vpi_printf("after the index changed: %s\n", value(left));
    put(left, 0x5a);
    outcome("write");
    vpi_printf("the array: %s\n", value(named("top.u.mem[2]")));
    put(named("top.u.n"), 9);
    vpi_printf("outside: %s\n", value(left));
    left = vpi_handle(vpiLhs, statement(3));
    put(left, 1);
    vpi_printf("bit: %s constant %d\n", value(left), (int)vpi_get(vpiConstantSelect, left));
    vpi_printf("the vector: %s\n", value(named("top.u.v")));
    left = vpi_handle(vpiLhs, statement(4));
    vpi_printf("dynamic: constant %d\n", (int)vpi_get(vpiConstantSelect, left));
    left = vpi_handle(vpiLhs, statement(5));
    vpi_printf("part: %s constant %d\n", value(left), (int)vpi_get(vpiConstantSelect, left));

    /* Names in blocks without a name. */
    vpi_printf("single: %d\n", named("top.u.single") != NULL);
    vpi_printf("twice: %d\n", named("top.u.twice") != NULL);
    items = vpi_iterate(vpiVariables, statement(7));
    item = vpi_scan(items);
    vpi_printf("first %s", vpi_get_str(vpiFullName, item));
    vpi_printf(" = %s\n", value(item));
    items = vpi_iterate(vpiVariables, statement(8));
    item = vpi_scan(items);
    vpi_printf("second %s", vpi_get_str(vpiFullName, item));
    vpi_printf(" = %s\n", value(item));

    items = vpi_iterate(vpiContAssign, named("top.u"));
    item = vpi_scan(items);
    delays("one delay", item, 2);
    vpi_iterate(vpiBit, item);
    item = vpi_scan(items);
    delays("three delays", item, 3);
    items = vpi_iterate(vpiGate, named("top.u"));
    delays("gate", vpi_scan(items), 2);
    s_vpi_time time;
    s_vpi_delay delay;
    memset(&time, 0, sizeof time);
    memset(&delay, 0, sizeof delay);
    delay.da = &time;
    delay.no_of_delays = 1;
    delay.time_type = vpiSimTime;
    vpi_put_delays(item, &delay);
    outcome("put delays");
    return 0;
}

static void enroll(void) {
    s_vpi_systf_data task;
    memset(&task, 0, sizeof task);
    task.type = vpiSysTask;
    task.tfname = (PLI_BYTE8 *)"$walk";
    task.calltf = start;
    vpi_register_systf(&task);
    task.tfname = (PLI_BYTE8 *)"$rules";
    task.calltf = rules;
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {enroll, 0};
