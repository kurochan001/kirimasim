/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* $attributes: every object below the tops, the packages and the compilation unit that
   has attributes (IEEE 1800-2023 37.83), with the name, the value and the line of each. */
#include "sv_vpi_user.h"
#include "vpi_user.h"
#include <stdio.h>
#include <string.h>

static int wrong, empty;

static void value_of(vpiHandle attribute) {
    s_vpi_value value = {vpiObjTypeVal, {0}};
    vpi_get_value(attribute, &value);
    switch (value.format) {
        case vpiIntVal: vpi_printf("%d", (int)value.value.integer); break;
        case vpiRealVal: vpi_printf("%g", value.value.real); break;
        case vpiStringVal: vpi_printf("\"%s\"", value.value.str); break;
        case vpiScalarVal: vpi_printf("bit %d", (int)value.value.scalar); break;
        case vpiVectorVal:
            vpi_printf("%x/%x", value.value.vector->aval, value.value.vector->bval);
            break;
        default: vpi_printf("format %d", (int)value.format); break;
    }
}
static void attributes(vpiHandle object) {
    vpiHandle all = vpi_iterate(vpiAttribute, object), one;
    s_vpi_error_info error = {0};
    char label[128];
    const char* name;
    if (vpi_chk_error(&error)) {
        ++wrong;
        vpi_printf("%s: %s\n", vpi_get_str(vpiType, object), error.message);
    }
    if (!all) {
        ++empty;
        return;
    }
    snprintf(label, sizeof label, "%s", vpi_get_str(vpiType, object) + 3);
    name = vpi_get_str(vpiName, object);
    vpi_printf("%s %s:", label, name ? name : "-");
    (void)vpi_chk_error(NULL);
    while ((one = vpi_scan(all))) {
        const char* file;
        vpi_printf(" %s=", vpi_get_str(vpiName, one));
        value_of(one);
        vpi_printf(" %s%d", vpi_get(vpiDefAttribute, one) ? "definition " : "",
                   (int)vpi_get(vpiDefLineNo, one));
        file = vpi_get_str(vpiDefFile, one);
        if (!file || !strstr(file, ".sv")) ++wrong;
        if (!vpi_compare_objects(vpi_handle(vpiParent, one), object)) ++wrong;
        if (vpi_get(vpiType, one) != vpiAttribute) ++wrong;
    }
    if (vpi_chk_error(NULL)) ++wrong;
    vpi_printf("\n");
}
static void walk(vpiHandle object, int depth);
static void each(PLI_INT32 relation, vpiHandle object, int depth) {
    vpiHandle all = vpi_iterate(relation, object), one;
    (void)vpi_chk_error(NULL);
    while (all && (one = vpi_scan(all)))
        if (relation != vpiInternalScope || vpi_get(vpiType, one) == vpiGenScope) walk(one, depth);
}
static void one(PLI_INT32 relation, vpiHandle object, int depth) {
    vpiHandle found = vpi_handle(relation, object);
    (void)vpi_chk_error(NULL);
    if (found) walk(found, depth);
}
static void walk(vpiHandle object, int depth) {
    static const PLI_INT32 members[] = {vpiPort,          vpiParamAssign,
                                        vpiNet,           vpiNetArray,
                                        vpiVariables,     vpiNamedEvent,
                                        vpiSpecParam,     vpiPrimitive,
                                        vpiModPath,       vpiTchk,
                                        vpiProcess,       vpiSequenceDecl,
                                        vpiPropertyDecl,  vpiConcurrentAssertion,
                                        vpiClockingBlock, vpiTaskFunc,
                                        vpiClassDefn,     vpiModule,
                                        vpiInterface,     vpiProgram,
                                        vpiInternalScope, vpiPrimitiveArray,
                                        vpiModuleArray};
    static const PLI_INT32 parts[] = {vpiStmt, vpiElseStmt, vpiRhs, vpiCondition};
    const int type = vpi_get(vpiType, object);
    if (depth > 12) return;
    if (type == vpiConstant || type == vpiGenScope || type == vpiUdpArray ||
        type == vpiModuleArray) {
        /* The diagram has no attributes there. */
        if (vpi_iterate(vpiAttribute, object) || !vpi_chk_error(NULL)) ++wrong;
    } else
        attributes(object);
    switch (type) {
        case vpiModule:
        case vpiInterface:
        case vpiProgram:
        case vpiPackage:
        case vpiGenScope:
            for (unsigned n = 0; n < sizeof members / sizeof *members; ++n)
                each(members[n], object, depth + 1);
            break;
        case vpiGateArray:
        case vpiSwitchArray:
        case vpiUdpArray: each(vpiPrimitive, object, depth + 1); break;
        case vpiModuleArray: each(vpiModule, object, depth + 1); break;
        case vpiClassDefn:
            each(vpiConstraint, object, depth + 1);
            each(vpiVariables, object, depth + 1);
            each(vpiMethods, object, depth + 1);
            break;
        case vpiGate:
        case vpiUdp: each(vpiPrimTerm, object, depth + 1); break;
        case vpiModPath: each(vpiModPathIn, object, depth + 1); break;
        case vpiOperation: each(vpiOperand, object, depth + 1); break;
        case vpiBegin:
        case vpiNamedBegin:
        case vpiFork:
        case vpiNamedFork: each(vpiStmt, object, depth + 1); break;
        case vpiInitial:
        case vpiAlways:
        case vpiFinal:
        case vpiTask:
        case vpiFunction:
        case vpiIf:
        case vpiIfElse:
        case vpiFor:
        case vpiRepeat:
        case vpiEventControl:
        case vpiAssignment:
            for (unsigned n = 0; n < sizeof parts / sizeof *parts; ++n)
                one(parts[n], object, depth + 1);
            break;
        default: break;
    }
}
static PLI_INT32 report(PLI_BYTE8* data) {
    (void)data;
    each(vpiModule, NULL, 0);
    each(vpiPackage, NULL, 0);
    vpi_printf("%d wrong, some without attributes: %d\n", wrong, empty > 0);
    return 0;
}
static void start(void) {
    s_vpi_systf_data data = {vpiSysTask, 0, "$attributes", report, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {start, 0};
