// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "by_name.h"
#include "sv_vpi_user.h"
#include <stdio.h>
#include <string.h>

/* The assertions of a design (IEEE 1800-2023 37.49 to 37.57, 37.73).
 * $assertions("scope", ...) prints for each scope what it declares and the
 * assertions in it, and for a task the expect statement that is its body. A sequence or a property
 * is printed from its objects alone as `operator(operand, ...)`, with ! after a strong one and what
 * a match does between brackets. $total(n) compares the assertions of the whole design. */
static const char* keep(const char* text) {
    static char kept[32][256];
    static int next;
    char* to = kept[next++ % 32];
    snprintf(to, 256, "%s", text ? text : "NULL");
    return to;
}
static const char* text(PLI_INT32 property, vpiHandle h) {
    return h ? keep(vpi_get_str(property, h)) : "none";
}
static int same(vpiHandle a, vpiHandle b) { return a && b && vpi_compare_objects(a, b); }
static const char* operation(PLI_INT32 op) {
#define NAME(name)                                                                                 \
    case vpi##name##Op: return #name
    switch (op) {
        NAME(Not);
        NAME(OverlapImply);
        NAME(NonOverlapImply);
        NAME(OverlapFollowedBy);
        NAME(NonOverlapFollowedBy);
        NAME(AcceptOn);
        NAME(RejectOn);
        NAME(SyncAcceptOn);
        NAME(SyncRejectOn);
        NAME(Nexttime);
        NAME(Always);
        NAME(Eventually);
        NAME(Until);
        NAME(UntilWith);
        NAME(Implies);
        NAME(UnaryCycleDelay);
        NAME(CycleDelay);
        NAME(Intersect);
        NAME(FirstMatch);
        NAME(Throughout);
        NAME(Within);
        NAME(Repeat);
        NAME(ConsecutiveRepeat);
        NAME(GotoRepeat);
        NAME(Iff);
        NAME(If);
        NAME(IfElse);
        NAME(CompAnd);
        NAME(CompOr);
        default: return "?";
    }
}
static void print(vpiHandle h);
static void list(PLI_INT32 relation, vpiHandle h, const char* between) {
    vpiHandle it = vpi_iterate(relation, h), one;
    int n = 0;
    while (it && (one = vpi_scan(it))) {
        if (n++) vpi_printf("%s", between);
        print(one);
    }
}
static void clock(vpiHandle h) {
    vpiHandle event = vpi_handle(vpiClockingEvent, h);
    vpi_printf("@(");
    print(event);
    vpi_printf(")");
}
/* The declaration being printed. */
static vpiHandle printed;
/* The object that the operand h names, reached another way; else h. */
static vpiHandle found(vpiHandle h, PLI_INT32 type) {
    vpiHandle it, one, formal = NULL;
    if (type == vpiSeqFormalDecl || type == vpiPropFormalDecl) {
        it = vpi_iterate(type, printed);
        while (it && (one = vpi_scan(it)))
            if (!strcmp(text(vpiName, one), text(vpiName, h))) formal = one;
        return formal;
    }
    return vpi_get_str(vpiFullName, h)
               ? by_name(text(vpiFullName, h), vpi_handle(vpiInstance, h))
               : h;
}
static void print(vpiHandle h) {
    vpiHandle it, one, whole;
    int n = 0;
    const PLI_INT32 type = h ? vpi_get(vpiType, h) : 0;
    switch (type) {
        case 0: vpi_printf("none"); return;
        case vpiOperation:
            /* Only what a sequence or a property is made of has no text. */
            if (strcmp(text(vpiDecompile, h), "NULL")) {
                vpi_printf("%s", text(vpiDecompile, h));
                break;
            }
            vpi_chk_error(NULL);
            vpi_printf("%s(", operation(vpi_get(vpiOpType, h)));
            list(vpiOperand, h, ", ");
            vpi_printf(")");
            break;
        case vpiSequenceInst:
        case vpiPropertyInst:
            one = vpi_handle(type == vpiSequenceInst ? vpiSequenceDecl : vpiPropertyDecl, h);
            vpi_printf("%s(", text(vpiName, one));
            list(vpiArgument, h, ", ");
            vpi_printf(")");
            if (type == vpiPropertyInst && (one = vpi_handle(vpiDisableCondition, h)))
                vpi_printf(" disable %s", text(vpiDecompile, one));
            if (vpi_get_str(vpiName, h)) vpi_printf(" !name");
            break;
        case vpiLetExpr:
            vpi_printf("%s(", text(vpiName, vpi_handle(vpiLetDecl, h)));
            list(vpiArgument, h, ", ");
            vpi_printf(")");
            break;
        case vpiSeqFormalDecl:
        case vpiPropFormalDecl: vpi_printf(":%s", text(vpiName, h)); break;
        case vpiPropertySpec:
            vpi_printf("spec[");
            clock(h);
            if ((one = vpi_handle(vpiDisableCondition, h)))
                vpi_printf(" disable %s", text(vpiDecompile, one));
            vpi_printf(" ");
            print(vpi_handle(vpiPropertyExpr, h));
            vpi_printf("]");
            break;
        case vpiClockedProp:
            vpi_printf("clocked[");
            clock(h);
            vpi_printf(" ");
            print(vpi_handle(vpiPropertyExpr, h));
            vpi_printf("]");
            break;
        case vpiMulticlockSequenceExpr:
            vpi_printf("multiclock[");
            it = vpi_iterate(vpiClockedSeq, h);
            while (it && (one = vpi_scan(it))) {
                if (n++) vpi_printf("; ");
                clock(one);
                vpi_printf(" ");
                print(vpi_handle(vpiExpr, one));
            }
            vpi_printf("]");
            break;
        case vpiCaseProperty:
            vpi_printf("case[%s", text(vpiDecompile, vpi_handle(vpiCondition, h)));
            it = vpi_iterate(vpiCasePropertyItem, h);
            while (it && (one = vpi_scan(it))) {
                vpi_printf("; ");
                list(vpiExpr, one, ", ");
                vpi_printf(": ");
                print(vpi_handle(vpiPropertyExpr, one));
            }
            vpi_printf("]");
            break;
        case vpiAssignment:
            print(vpi_handle(vpiLhs, h));
            vpi_printf(" = ");
            print(vpi_handle(vpiRhs, h));
            break;
        case vpiFuncCall: vpi_printf("%s()", text(vpiName, vpi_handle(vpiFunction, h))); break;
        case vpiConstant:
            if (vpi_get(vpiConstType, h) == vpiUnboundedConst) {
                vpi_printf("$");
                break;
            }
            vpi_printf("%s", text(vpiDecompile, h));
            break;
        case vpiParameter:
        case vpiClockingBlock: vpi_printf("%s", text(vpiName, h)); break;
        default: vpi_printf("%s", text(vpiDecompile, h)); break;
    }
    if (type != vpiPropertyInst && vpi_get(vpiOpStrong, h) == 1) vpi_printf("!");
    vpi_chk_error(NULL);
    it = vpi_iterate(vpiMatchItem, h);
    if (it) {
        vpi_printf("{");
        while ((one = vpi_scan(it))) {
            if (n++) vpi_printf("; ");
            print(one);
        }
        vpi_printf("}");
        /* What only this place has does not make it another object. */
        whole = found(h, type);
        if (!same(whole, h)) vpi_printf(" !same");
    }
}
static const char* direction(vpiHandle h) {
    switch (vpi_get(vpiDirection, h)) {
        case vpiInput: return "input ";
        case vpiOutput: return "output ";
        case vpiInout: return "inout ";
        default: return "";
    }
}
/* A sequence, a property or a let. */
static void declaration(vpiHandle h, vpiHandle scope) {
    vpiHandle it, one, more;
    const PLI_INT32 type = vpi_get(vpiType, h);
    printed = h;
    vpi_printf(" %s %s(", text(vpiType, h), text(vpiName, h));
    it = vpi_iterate(type == vpiPropertyDecl ? vpiPropFormalDecl : vpiSeqFormalDecl, h);
    while (it && (one = vpi_scan(it))) {
        vpi_printf("%s", direction(one));
        if ((more = vpi_handle(vpiTypespec, one))) vpi_printf("%s ", text(vpiType, more));
        vpi_printf("%s", text(vpiName, one));
        if ((more = vpi_handle(vpiExpr, one))) {
            vpi_printf(" = ");
            print(more);
        }
        vpi_printf("; ");
    }
    vpi_printf(")");
    if (type != vpiLetDecl && (it = vpi_iterate(vpiVariables, h)))
        while ((one = vpi_scan(it)))
            vpi_printf(" %s %s", text(vpiType, one), text(vpiName, one));
    vpi_printf(" = ");
    if (type == vpiLetDecl)
        list(vpiExpr, h, ", ");
    else
        print(vpi_handle(type == vpiPropertyDecl ? vpiPropertySpec : vpiExpr, h));
    if (!same(vpi_handle(vpiScope, h), scope)) vpi_printf(" !scope");
    vpi_printf("\n");
}
static void statement(vpiHandle h) {
    vpiHandle one;
    const PLI_INT32 type = vpi_get(vpiType, h);
    if (type == vpiPropertyInst || type == vpiSequenceInst) {
        vpi_printf(" use ");
        print(h);
        vpi_printf("\n");
        return;
    }
    vpi_printf(" %s %s in %s at %d:%d-%d:%d", text(vpiType, h), text(vpiName, h),
               text(vpiFullName, vpi_handle(vpiScope, h)), vpi_get(vpiStartLine, h),
               vpi_get(vpiColumn, h), vpi_get(vpiEndLine, h), vpi_get(vpiEndColumn, h));
    vpi_printf(" then %s else %s", text(vpiType, vpi_handle(vpiStmt, h)),
               type == vpiCover || type == vpiRestrict || type == vpiImmediateCover
                   ? "none"
                   : text(vpiType, vpi_handle(vpiElseStmt, h)));
    if (type == vpiImmediateAssert || type == vpiImmediateAssume || type == vpiImmediateCover) {
        vpi_printf(" deferred %d final %d ", vpi_get(vpiIsDeferred, h), vpi_get(vpiIsFinal, h));
        print(vpi_handle(vpiExpr, h));
    } else {
        vpi_printf(" ");
        clock(h);
        if (vpi_get(vpiIsClockInferred, h)) vpi_printf(" inferred");
        if ((one = vpi_handle(vpiClockingBlock, h))) vpi_printf(" of %s", text(vpiName, one));
        if (type == vpiCover && vpi_get(vpiIsCoverSequence, h)) vpi_printf(" sequence");
        vpi_printf(" ");
        print(vpi_handle(vpiProperty, h));
    }
    if (vpi_get_str(vpiName, h) && !same(vpi_handle_by_name(vpi_get_str(vpiFullName, h), NULL), h))
        vpi_printf(" !name");
    vpi_chk_error(NULL);
    vpi_printf("\n");
}
static PLI_INT32 assertions(PLI_BYTE8* data) {
    static const PLI_INT32 declared[] = {vpiSequenceDecl, vpiPropertyDecl, vpiLetDecl};
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)data;
    while (args && (arg = vpi_scan(args))) {
        vpiHandle scope, it, one;
        s_vpi_value v;
        int n = 0;
        unsigned i;
        v.format = vpiStringVal;
        vpi_get_value(arg, &v);
        scope = by_name(v.value.str, NULL);
        vpi_printf("%s\n", text(vpiFullName, scope));
        if (vpi_get(vpiType, scope) == vpiTask) {
            one = vpi_handle(vpiStmt, scope);
            vpi_printf(" %s then %s else %s ", text(vpiType, one),
                       text(vpiType, vpi_handle(vpiStmt, one)),
                       text(vpiType, vpi_handle(vpiElseStmt, one)));
            print(vpi_handle(vpiPropertySpec, one));
            vpi_printf("\n");
        }
        for (i = 0; i < sizeof declared / sizeof *declared; ++i) {
            it = vpi_iterate(declared[i], scope);
            while (it && (one = vpi_scan(it)))
                declaration(one, scope);
        }
        it = vpi_iterate(vpiAssertion, scope);
        while (it && (one = vpi_scan(it)))
            statement(one);
        it = vpi_iterate(vpiConcurrentAssertion, scope);
        for (; it && (one = vpi_scan(it)); ++n)
            if (!same(vpi_handle(vpiScope, one), scope)) vpi_printf(" !scope\n");
        vpi_chk_error(NULL);
        vpi_printf(" concurrent %d\n", n);
    }
    return 0;
}
static PLI_INT32 total(PLI_BYTE8* data) {
    vpiHandle it = vpi_iterate(vpiAssertion, NULL);
    int n = 0;
    (void)data;
    while (it && vpi_scan(it))
        ++n;
    vpi_printf("total %d\n", n);
    return 0;
}
static void startup(void) {
    s_vpi_systf_data task;
    memset(&task, 0, sizeof task);
    task.type = vpiSysTask;
    task.tfname = "$assertions";
    task.calltf = assertions;
    vpi_register_systf(&task);
    task.tfname = "$total";
    task.calltf = total;
    vpi_register_systf(&task);
}
void (*vlog_startup_routines[])(void) = {startup, NULL};
