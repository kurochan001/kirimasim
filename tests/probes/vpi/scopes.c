// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdio.h>
#include <string.h>
#include "by_name.h"
#include "sv_vpi_user.h"

/* What the scopes of a design hold (IEEE 1800-2023 37.5 to 37.9, 37.10, 37.12,
 * 37.27, 37.29, 37.48, 37.76, 37.85). $scopes("name") walks from an instance
 * or a package, asks every relation of the table below that its kind of scope
 * has, and prints each object with its properties and the scopes below it. An
 * object is also asked for the way back: its scope, the instance and the
 * module around it, and the same object by its full name. */
static const char* keep(const char* text) {
    static char kept[24][256];
    static int next;
    char* to = kept[next++ % 24];
    snprintf(to, 256, "%s", text ? text : "NULL");
    return to;
}
static const char* text(PLI_INT32 property, vpiHandle h) {
    return h ? keep(vpi_get_str(property, h)) : "NULL";
}
/* A name without the first component, which every design has. */
static const char* local(vpiHandle h) {
    const char* full = text(vpiFullName, h);
    if (vpi_get(vpiType, h) == vpiClockingBlock && !vpi_get_str(vpiName, h)) return "no name";
    return strncmp(full, "top.", 4) ? full : full + 4;
}
enum { MOD = 1, IFACE = 2, PROG = 4, INST = 7, GEN = 8, BLOCK = 16, PACK = 32, CLOCK = 64, MODPORT = 128, UNIT = 256 };
static int kind(vpiHandle h) {
    switch (vpi_get(vpiType, h)) {
        case vpiModule: return MOD;
        case vpiInterface: return IFACE;
        case vpiProgram: return PROG;
        case vpiGenScope: return GEN;
        case vpiNamedBegin:
        case vpiNamedFork:
        case vpiTask:
        case vpiFunction: return BLOCK;
        case vpiPackage: return vpi_get(vpiUnit, h) ? PACK | UNIT : PACK;
        case vpiClockingBlock: return CLOCK;
        case vpiModport: return MODPORT;
        default: return 0;
    }
}
static const struct {
    PLI_INT32 relation;
    int from;
    const char* name;
} relations[] = {{vpiParameter, INST | GEN | BLOCK | PACK, "parameter"},
                 {vpiSpecParam, MOD, "specparam"},
                 {vpiTypedef, INST | GEN | BLOCK | PACK, "typedef"},
                 {vpiLetDecl, INST | GEN | BLOCK | PACK, "let"},
                 {vpiSequenceDecl, INST | GEN | PACK | CLOCK, "sequence"},
                 {vpiPropertyDecl, CLOCK, "property"},
                 {vpiClassDefn, UNIT, "class"},
                 {vpiIntVar, UNIT, "variable"},
                 {vpiContAssign, MOD, "assign"},
                 {vpiNamedEvent, INST | GEN | BLOCK | PACK, "event"},
                 {vpiNamedEventArray, INST | GEN | BLOCK | PACK, "event array"},
                 {vpiVirtualInterfaceVar, INST | GEN | BLOCK, "virtual interface"},
                 {vpiAliasStmt, INST | GEN, "alias"},
                 {vpiImport, INST | GEN | BLOCK | PACK, "import"},
                 {vpiClockingBlock, INST | GEN, "clocking"},
                 {vpiModport, IFACE, "modport"},
                 {vpiClockingIODecl, CLOCK, "signal"},
                 {vpiIODecl, MODPORT, "io"},
                 {vpiInstanceArray, INST | GEN, "instance array"},
                 {vpiPrimitiveArray, INST | GEN, "gates"},
                 {vpiModule, INST | GEN, "instance"},
                 {vpiInterface, INST | GEN, "instance"},
                 {vpiProgram, INST | GEN, "instance"},
                 {vpiGenScopeArray, INST | GEN, "loop"},
                 {vpiGenScope, INST | GEN, "block"},
                 {vpiNamedBegin, INST | GEN | BLOCK, "begin"},
                 {vpiTaskFunc, INST | PACK, "routine"}};
static int step(vpiHandle control) {
    vpiHandle amount = control ? vpi_handle(vpiDelay, control) : NULL;
    s_vpi_value v;
    if (!amount) return -1;
    if (vpi_get(vpiConstType, amount) == vpiOneStepConst) return 1000;
    v.format = vpiIntVal;
    vpi_get_value(amount, &v);
    return v.value.integer;
}
static void skews(vpiHandle h) {
    vpi_printf(" skews %d %d edges %d %d", step(vpi_handle(vpiInputSkew, h)),
               step(vpi_handle(vpiOutputSkew, h)), (int)vpi_get(vpiInputEdge, h),
               (int)vpi_get(vpiOutputEdge, h));
}
static void number(vpiHandle h) {
    s_vpi_value v;
    v.format = vpiIntVal;
    if (h) vpi_get_value(h, &v);
    if (h) vpi_printf("%d", (int)v.value.integer);
    else vpi_printf("none");
}
static void describe(vpiHandle h, vpiHandle scope) {
    PLI_INT32 type = vpi_get(vpiType, h);
    vpiHandle it, one;
    switch (type) {
        case vpiParameter:
        case vpiSpecParam:
        case vpiIntVar:
            vpi_printf(" = ");
            number(h);
            break;
        case vpiNamedEventArray:
            vpi_printf(" size %d:", (int)vpi_get(vpiSize, h));
            it = vpi_iterate(vpiNamedEvent, h);
            while (it && (one = vpi_scan(it)))
                vpi_printf(" %s%s%s", text(vpiName, one),
                           vpi_get(vpiArrayMember, one) ? "" : " !member",
                           vpi_compare_objects(vpi_handle(vpiParent, one), h) ? "" : " !parent");
            break;
        case vpiVirtualInterfaceVar:
            one = vpi_handle(vpiExpr, h);
            vpi_printf(" modport %d of %s, declared %s", (int)vpi_get(vpiIsModPort, h),
                       text(vpiDefName, vpi_handle(vpiTypespec, h)),
                       !one                                 ? "NULL"
                       : vpi_get(vpiType, one) == vpiRefObj ? text(vpiName, one)
                                                            : local(one));
            one = vpi_handle(vpiActual, h);
            vpi_printf(", holds %s %s", text(vpiType, one), one ? local(one) : "NULL");
            break;
        case vpiClassDefn:
            it = vpi_iterate(vpiVariables, h);
            while (it && (one = vpi_scan(it))) vpi_printf(" has %s", text(vpiFullName, one));
            break;
        case vpiContAssign: {
            /* Which of the objects with one name an expression stands for. */
            int unit;
            it = vpi_iterate(vpiOperand, vpi_handle(vpiRhs, h));
            while (it && (one = vpi_scan(it))) {
                vpi_printf(" %s = ", text(vpiFullName, one));
                number(one);
                for (unit = 1; unit_at(unit); ++unit)
                    if (vpi_compare_objects(unit_at(unit), vpi_handle(vpiInstance, one)))
                        vpi_printf(" of unit %d", unit);
            }
            break;
        }
        case vpiAliasStmt:
            vpi_printf(" %s = %s", text(vpiDecompile, vpi_handle(vpiLhs, h)),
                       text(vpiDecompile, vpi_handle(vpiRhs, h)));
            break;
        case vpiClockingBlock:
            one = vpi_handle(vpiClockingEvent, h);
            vpi_printf(" at %s", text(vpiDecompile, vpi_handle(vpiCondition, one)));
            skews(h);
            break;
        case vpiClockingIODecl:
            vpi_printf(" %s of %s", text(vpiDirection, h),
                       text(vpiDecompile, vpi_handle(vpiExpr, h)));
            skews(h);
            break;
        case vpiIODecl:
            vpi_printf(" %s of %s", text(vpiDirection, h),
                       text(vpiDecompile, vpi_handle(vpiExpr, h)));
            break;
        case vpiModule:
        case vpiInterface:
        case vpiProgram:
            vpi_printf(" %s of %s index ", text(vpiType, h), text(vpiDefName, h));
            number(vpi_handle(vpiIndex, h));
            /* The array that it is an element of, not one that it holds. */
            one = vpi_handle(vpiInstanceArray, h);
            if (vpi_get(vpiArrayMember, h)) vpi_printf(" member of %s", text(vpiName, one));
            else if (one) vpi_printf(" !array %s", text(vpiName, one));
            break;
        case vpiModuleArray:
        case vpiInterfaceArray:
        case vpiProgramArray:
        case vpiGateArray:
            vpi_printf(" %s size %d", text(vpiType, h), (int)vpi_get(vpiSize, h));
            it = vpi_iterate(vpiParamAssign, h);
            while (it && (one = vpi_scan(it))) {
                vpi_printf(" with %s = ", text(vpiName, vpi_handle(vpiLhs, one)));
                number(vpi_handle(vpiRhs, one));
            }
            if (vpi_handle(vpiDelay, h)) {
                vpi_printf(" delay ");
                number(vpi_handle(vpiDelay, h));
            }
            break;
        case vpiGenScopeArray:
            one = vpi_handle(vpiGenVar, h);
            vpi_printf(" size %d over %s, which has", (int)vpi_get(vpiSize, h), local(one));
            it = vpi_iterate(vpiGenScopeArray, one);
            while (it && (one = vpi_scan(it))) vpi_printf(" %s", text(vpiName, one));
            break;
        case vpiGenScope:
            vpi_printf(" implicit %d member %d index ", (int)vpi_get(vpiImplicitDecl, h),
                       (int)vpi_get(vpiArrayMember, h));
            number(vpi_handle(vpiIndex, h));
            break;
        default:
            /* The variables of a type have one object for it. */
            if (type < vpiLongIntTypespec || type > vpiPackedArrayTypespec) break;
            it = vpi_iterate(vpiVariables, scope);
            while (it && (one = vpi_scan(it)))
                if (vpi_compare_objects(vpi_handle(vpiTypespec, one), h))
                    vpi_printf(" of %s", text(vpiName, one));
            break;
    }
    /* 37.3.7: nothing here lives in a call. */
    if (type == vpiVirtualInterfaceVar && vpi_get(vpiAllocScheme, h) != vpiOtherScheme)
        vpi_printf(" !alloc scheme");
    if (vpi_chk_error(NULL)) vpi_printf(" !error");
    if (strncmp(text(vpiType, h), "vpi", 3)) vpi_printf(" !type %d", (int)type);
    /* The way back. */
    one = vpi_handle(vpiScope, h);
    if (!vpi_compare_objects(one, scope)) vpi_printf(" !scope %s", one ? local(one) : "NULL");
    if (kind(scope) == GEN && !vpi_compare_objects(vpi_handle(vpiGenScope, h), scope))
        vpi_printf(" !gen scope");
    if (kind(scope) == CLOCK && !vpi_compare_objects(vpi_handle(vpiClockingBlock, h), scope))
        vpi_printf(" !clocking block");
    if (kind(scope) == MODPORT && !vpi_compare_objects(vpi_handle(vpiModport, h), scope))
        vpi_printf(" !modport");
    one = kind(scope) & (INST | PACK) ? scope : vpi_handle(vpiInstance, scope);
    if (!vpi_compare_objects(vpi_handle(vpiInstance, h), one)) vpi_printf(" !instance");
    one = vpi_get(vpiType, scope) == vpiModule ? scope : vpi_handle(vpiModule, scope);
    if (one ? !vpi_compare_objects(vpi_handle(vpiModule, h), one) : !!vpi_handle(vpiModule, h))
        vpi_printf(" !module");
    vpi_chk_error(NULL);
    if (type != vpiAliasStmt && type != vpiClockingIODecl && type != vpiIODecl &&
        type != vpiTypedef && type != vpiContAssign && strcmp(local(h), "no name") &&
        !(type >= vpiLongIntTypespec && type <= vpiPackedArrayTypespec)) {
        char full[256];
        snprintf(full, sizeof full, "%s", text(vpiFullName, h));
        one = by_name(full, vpi_handle(vpiInstance, h));
        if (!one || !vpi_compare_objects(one, h)) vpi_printf(" !name %s", full);
    }
    vpi_chk_error(NULL);
    vpi_printf("\n");
}
static void walk(vpiHandle scope, int depth) {
    unsigned i;
    for (i = 0; i < sizeof relations / sizeof *relations; ++i) {
        vpiHandle it, one;
        if (!(relations[i].from & kind(scope))) continue;
        it = vpi_iterate(relations[i].relation, scope);
        if (vpi_chk_error(NULL)) vpi_printf("%*s%s !error\n", depth, "", relations[i].name);
        while (it && (one = vpi_scan(it))) {
            vpi_printf("%*s%s", depth, "", relations[i].name);
            if (relations[i].relation == vpiImport) {
                vpi_printf(" %s %s in %s\n", text(vpiType, one), text(vpiName, one),
                           text(vpiFullName, vpi_handle(vpiInstance, one)));
                continue;
            }
            if (relations[i].relation != vpiAliasStmt && relations[i].relation != vpiContAssign)
                vpi_printf(" %s", text(vpiName, one));
            describe(one, scope);
            if (kind(one)) walk(one, depth + 1);
        }
    }
    if (kind(scope) & INST) {
        vpiHandle clock = vpi_handle(vpiDefaultClocking, scope),
                  guard = vpi_handle(vpiDefaultDisableIff, scope), global = NULL;
        if (vpi_get(vpiType, scope) != vpiProgram) global = vpi_handle(vpiGlobalClocking, scope);
        if (clock || guard || global)
            vpi_printf("%*sdefaults %s, %s, %s\n", depth, "", clock ? local(clock) : "NULL",
                       global ? local(global) : "NULL", guard ? text(vpiDecompile, guard) : "NULL");
        if (vpi_chk_error(NULL)) vpi_printf("%*sdefaults !error\n", depth, "");
    }
}
static PLI_INT32 scopes(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)data;
    while (it && (arg = vpi_scan(it))) {
        s_vpi_value v;
        char name[128];
        vpiHandle at;
        v.format = vpiStringVal;
        vpi_get_value(arg, &v);
        snprintf(name, sizeof name, "%s", v.value.str);
        at = by_name(name, NULL);
        vpi_printf("%s %s\n", name, text(vpiType, at));
        if (at) walk(at, 1);
    }
    return 0;
}
static void start(void) {
    s_vpi_systf_data d;
    memset(&d, 0, sizeof d);
    d.type = vpiSysTask;
    d.tfname = "$scopes";
    d.calltf = scopes;
    vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = {start, 0};
