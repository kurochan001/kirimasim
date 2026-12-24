// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "by_name.h"
#include "sv_vpi_user.h"
#include <stdio.h>
#include <string.h>

/* The classes of a design (IEEE 1800-2023 37.31, 37.32, 37.34, 37.38).
 * $classes("name") finds a class by its full name among all of them, prints
 * what its definition says, and then each of its specializations. Constraints
 * are printed in the notation of the source, from their objects alone. What a
 * class holds is also asked for the way back to its class. */
static const char* keep(const char* text) {
    static char kept[32][256];
    static int next;
    char* to = kept[next++ % 32];
    snprintf(to, 256, "%s", text ? text : "NULL");
    return to;
}
static const char* text(PLI_INT32 property, vpiHandle h) {
    return h ? keep(vpi_get_str(property, h)) : "NULL";
}
static int same(vpiHandle a, vpiHandle b) { return a && b && vpi_compare_objects(a, b); }
static void value(vpiHandle h) {
    s_vpi_value v;
    v.format = vpiIntVal;
    vpi_get_value(h, &v);
    if (vpi_chk_error(NULL))
        vpi_printf("unknown");
    else
        vpi_printf("%d", (int)v.value.integer);
}
/* A class typespec with what it gives the parameters. */
static void type(vpiHandle t) {
    vpiHandle it, one;
    int n = 0;
    if (!t || vpi_get(vpiType, t) != vpiClassTypespec) {
        vpi_printf("%s", text(vpiType, t));
        return;
    }
    one = vpi_handle(vpiClassDefn, t);
    vpi_printf("%s", one ? text(vpiName, one) : text(vpiClassType, t));
    it = vpi_iterate(vpiParamAssign, t);
    while (it && (one = vpi_scan(it))) {
        vpiHandle rhs = vpi_handle(vpiRhs, one);
        PLI_INT32 what;
        vpi_printf("%s%s=", n++ ? ", " : " #(", text(vpiName, vpi_handle(vpiLhs, one)));
        what = rhs ? vpi_get(vpiType, rhs) : 0;
        /* A parameter of a definition has no value. */
        if (what == vpiParameter && vpi_get(vpiType, vpi_handle(vpiScope, rhs)) != vpiClassDefn)
            value(rhs);
        else if (rhs && what != vpiOperation && what != vpiConstant && what != vpiParameter)
            vpi_printf("%s", text(vpiType, rhs));
        else
            vpi_printf("%s", text(vpiDecompile, rhs));
        if (!same(vpi_handle(vpiClassTypespec, one), t)) vpi_printf(" !typespec");
    }
    if (n) vpi_printf(")");
}
static void item(vpiHandle h);
static void items(PLI_INT32 relation, vpiHandle h) {
    vpiHandle it = vpi_iterate(relation, h), one;
    int n = 0;
    vpi_printf("{");
    while (it && (one = vpi_scan(it))) {
        if (n++) vpi_printf("; ");
        item(one);
    }
    vpi_printf("}");
}
static void list(PLI_INT32 relation, vpiHandle h, const char* between) {
    vpiHandle it = vpi_iterate(relation, h), one;
    int n = 0;
    while (it && (one = vpi_scan(it)))
        vpi_printf("%s%s", n++ ? between : "",
                   vpi_get(vpiType, one) == vpiOperation && vpi_get(vpiOpType, one) == vpiNullOp
                       ? ""
                       : text(vpiDecompile, one));
}
static void item(vpiHandle h) {
    vpiHandle it, one;
    int n = 0;
    switch (vpi_get(vpiType, h)) {
        case vpiImplication:
            vpi_printf("%s -> ", text(vpiDecompile, vpi_handle(vpiCondition, h)));
            items(vpiConstraintExpr, h);
            break;
        case vpiConstrIf:
        case vpiConstrIfElse:
            vpi_printf("if (%s) ", text(vpiDecompile, vpi_handle(vpiCondition, h)));
            items(vpiConstraintExpr, h);
            if (vpi_get(vpiType, h) == vpiConstrIf) break;
            vpi_printf(" else ");
            items(vpiElseConst, h);
            break;
        case vpiConstrForEach:
            vpi_printf("foreach (%s[", text(vpiName, vpi_handle(vpiVariables, h)));
            list(vpiLoopVars, h, ", ");
            vpi_printf("]) ");
            items(vpiConstraintExpr, h);
            break;
        case vpiConstraintOrdering:
            vpi_printf("solve ");
            list(vpiSolveBefore, h, ", ");
            vpi_printf(" before ");
            list(vpiSolveAfter, h, ", ");
            break;
        case vpiSoftDisable:
            vpi_printf("disable soft %s", text(vpiDecompile, vpi_handle(vpiExpr, h)));
            break;
        case vpiDistribution:
            vpi_printf("%s%s dist {", vpi_get(vpiSoft, h) ? "soft " : "",
                       text(vpiDecompile, vpi_handle(vpiExpr, h)));
            it = vpi_iterate(vpiDistItem, h);
            while (it && (one = vpi_scan(it))) {
                vpiHandle what = vpi_handle(vpiValueRange, one);
                vpi_printf("%s", n++ ? ", " : "");
                if (!what)
                    vpi_printf("default");
                else if (vpi_get(vpiType, what) == vpiRange)
                    vpi_printf("[%s:%s]", text(vpiDecompile, vpi_handle(vpiLeftRange, what)),
                               text(vpiDecompile, vpi_handle(vpiRightRange, what)));
                else
                    vpi_printf("%s", text(vpiDecompile, what));
                vpi_printf(" %s ", vpi_get(vpiDistType, one) == vpiEqualDist ? ":=" : ":/");
                value(vpi_handle(vpiWeight, one));
                if (!same(vpi_handle(vpiDistribution, one), h)) vpi_printf(" !distribution");
            }
            vpi_printf("}");
            break;
        default:
            vpi_printf("%s%s", vpi_get(vpiSoft, h) ? "soft " : "", text(vpiDecompile, h));
            break;
    }
    if (strncmp(text(vpiType, h), "vpi", 3)) vpi_printf(" !type");
}
static void member(PLI_INT32 relation, vpiHandle h, vpiHandle owner, vpiHandle definition) {
    vpiHandle it, one;
    char full[256], path[256];
    int fixed = 1;
    switch (relation) {
        case vpiVariables:
        case vpiNamedEvent:
        case vpiNamedEventArray:
            fixed = !vpi_get(vpiAutomatic, h);
            vpi_printf(" %s rand %d vis %d const %d static %d", text(vpiType, h),
                       (int)vpi_get(vpiRandType, h), (int)vpi_get(vpiVisibility, h),
                       (int)vpi_get(vpiConstantVariable, h), fixed);
            if (vpi_get(vpiType, h) == vpiClassVar) {
                vpi_printf(" of ");
                type(vpi_handle(vpiClassTypespec, h));
            }
            if (vpi_get(vpiType, h) == vpiIntVar) {
                vpi_printf(" value ");
                value(h);
            }
            break;
        case vpiMethods:
            vpi_printf(" %s vis %d virtual %d outside %d (", text(vpiType, h),
                       (int)vpi_get(vpiVisibility, h), (int)vpi_get(vpiVirtual, h),
                       vpi_get(vpiAccessType, h) == vpiExternAcc);
            it = vpi_iterate(vpiIODecl, h);
            while (it && (one = vpi_scan(it)))
                vpi_printf("%s %s;", text(vpiDirection, one), text(vpiName, one));
            vpi_printf(")%s%s", vpi_get(vpiMethod, h) ? "" : " !method",
                       vpi_get(vpiAutomatic, h) ? "" : " !automatic");
            break;
        case vpiConstraint:
            vpi_printf(" static %d virtual %d outside %d ", !vpi_get(vpiAutomatic, h),
                       (int)vpi_get(vpiVirtual, h), vpi_get(vpiAccessType, h) == vpiExternAcc);
            items(vpiConstraintItem, h);
            break;
        case vpiParameter:
            vpi_printf(" local %d", (int)vpi_get(vpiLocalParam, h));
            if (vpi_get(vpiType, h) != vpiParameter) break;
            vpi_printf(" = ");
            value(h);
            break;
        case vpiVirtualInterfaceVar:
            vpi_printf(" of %s", text(vpiDefName, vpi_handle(vpiTypespec, h)));
            fixed = 0;
            break;
        case vpiTypedef:
            vpi_printf(" ");
            type(h);
            break;
        default: break;
    }
    if (vpi_chk_error(NULL)) vpi_printf(" !error");
    if (relation != vpiTypedef && !same(vpi_handle(vpiScope, h), owner)) vpi_printf(" !scope");
    if (relation != vpiTypedef && relation != vpiClassDefn &&
        !same(vpi_handle(vpiClassDefn, h), definition))
        vpi_printf(" !class");
    if (relation != vpiTypedef && !same(owner, definition) && vpi_get(vpiType, h) != vpiClassVar &&
        !same(vpi_handle(vpiClassTypespec, h), owner))
        vpi_printf(" !specialization");
    /* The full name of a specialization has its parameters. */
    snprintf(full, sizeof full, "%s", text(vpiFullName, h));
    if (!same(owner, definition) && strchr(full, '#') && strchr(full, ')'))
        memmove(strchr(full, '#'), strrchr(full, ')') + 1, strlen(strrchr(full, ')')));
    snprintf(path, sizeof path, "%s::%s", text(vpiFullName, definition), text(vpiName, h));
    if (relation != vpiTypedef && fixed && strcmp(full, path))
        vpi_printf(" !name %s", text(vpiFullName, h));
    if (same(owner, definition) && (relation == vpiMethods || relation == vpiParameter || relation == vpiConstraint ||
         relation == vpiClassDefn) &&
        !same(by_name(path, vpi_handle(vpiInstance, definition)), h))
        vpi_printf(" !by name");
    vpi_chk_error(NULL);
}
static const struct {
    PLI_INT32 relation;
    const char* name;
} relations[] = {{vpiParameter, "parameter"},
                 {vpiTypedef, "typedef"},
                 {vpiVariables, "property"},
                 {vpiNamedEvent, "event"},
                 {vpiNamedEventArray, "events"},
                 {vpiMethods, "method"},
                 {vpiConstraint, "constraint"},
                 {vpiInternalScope, "scope"},
                 {vpiVirtualInterfaceVar, "virtual interface"},
                 {vpiClassDefn, "class"}};
static void members(vpiHandle owner, vpiHandle definition) {
    unsigned i;
    for (i = 0; i < sizeof relations / sizeof *relations; ++i) {
        vpiHandle it, one;
        /* 37.12, detail 7, and 37.32: only a specialization has these, and only
         * a definition has classes. */
        if (relations[i].relation == vpiVirtualInterfaceVar && same(owner, definition)) {
            if (vpi_iterate(vpiVirtualInterfaceVar, owner)) vpi_printf("  !virtual interface\n");
            vpi_chk_error(NULL);
            continue;
        }
        if (relations[i].relation == vpiClassDefn && !same(owner, definition)) continue;
        it = vpi_iterate(relations[i].relation, owner);
        if (vpi_chk_error(NULL)) vpi_printf("  %s !error\n", relations[i].name);
        while (it && (one = vpi_scan(it))) {
            vpi_printf("  %s %s", relations[i].name, text(vpiName, one));
            member(relations[i].relation, one, owner, definition);
            vpi_printf("\n");
        }
    }
}
static void names(PLI_INT32 relation, vpiHandle h) {
    vpiHandle it = vpi_iterate(relation, h), one;
    while (it && (one = vpi_scan(it)))
        vpi_printf(" %s", text(vpiName, one));
}
static void show(const char* name) {
    vpiHandle it = vpi_iterate(vpiClassDefn, NULL), one, found = NULL, extends;
    int inScope = 0, internal = 0, n = 0;
    while (it && (one = vpi_scan(it)))
        if (!strcmp(text(vpiFullName, one), name)) found = one;
    vpi_printf("%s", name);
    if (!found) {
        vpi_printf(" missing\n");
        return;
    }
    it = vpi_iterate(vpiClassDefn, vpi_handle(vpiScope, found));
    while (it && (one = vpi_scan(it)))
        inScope += vpi_compare_objects(one, found);
    it = vpi_iterate(vpiInternalScope, vpi_handle(vpiScope, found));
    while (it && (one = vpi_scan(it)))
        internal += vpi_compare_objects(one, found);
    it = vpi_iterate(vpiConstraint, NULL);
    while (it && (one = vpi_scan(it)))
        n += same(vpi_handle(vpiClassDefn, one), found);
    vpi_printf(" virtual %d in %s%s%s%s with %d constraints", (int)vpi_get(vpiVirtual, found),
               text(vpiFullName, vpi_handle(vpiScope, found)), inScope == 1 ? "" : " !once",
               internal == 1 ? "" : " !internal", vpi_get(vpiAutomatic, found) ? "" : " !automatic",
               n);
    if ((extends = vpi_handle(vpiExtends, found))) {
        vpi_printf(" extends ");
        type(vpi_handle(vpiClassTypespec, extends));
        vpi_printf(" (");
        list(vpiArgument, extends, ", ");
        vpi_printf(")");
    }
    vpi_printf(" derived");
    names(vpiDerivedClasses, found);
    vpi_printf("\n");
    members(found, found);
    it = vpi_iterate(vpiClassTypespec, found);
    while (it && (one = vpi_scan(it))) {
        vpi_printf(" ");
        type(one);
        if (!same(vpi_handle(vpiClassDefn, one), found)) vpi_printf(" !class");
        if (vpi_get(vpiClassType, one) != vpiUserDefinedClass) vpi_printf(" !kind");
        if ((extends = vpi_handle(vpiExtends, one))) {
            vpi_printf(" extends ");
            type(extends);
        }
        vpi_printf("\n");
        members(one, found);
    }
}
static PLI_INT32 classes(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)data;
    while (it && (arg = vpi_scan(it))) {
        s_vpi_value v;
        char name[128];
        v.format = vpiStringVal;
        vpi_get_value(arg, &v);
        snprintf(name, sizeof name, "%s", v.value.str);
        show(name);
    }
    return 0;
}
static void start(void) {
    s_vpi_systf_data d;
    memset(&d, 0, sizeof d);
    d.type = vpiSysTask;
    d.tfname = "$classes";
    d.calltf = classes;
    vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = {start, 0};
