/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Prints relations and texts of clause 37 of IEEE 1800-2023 that lead from what a
 * declaration or a statement names. Each task takes the full names of objects:
 * $types      the typespec of each variable of a scope, and of each specialization of a class,
 *             with what it is made of (37.25, 37.32)
 * $constants  the constants of the enumeration that a variable has, and the way back (37.25)
 * $rights     the right side of each assignment of a task (37.29)
 * $texts      the text of an object (37.59). */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
static char line[2000];
static void put(const char* text) {
    strncat(line, text ? text : "-", sizeof line - strlen(line) - 1);
}
static void flush(void) {
    vpi_printf("%s\n", line);
    line[0] = 0;
}
/* A type with its name, and in brackets the one that it is another name of, that of its
 * elements, and those of its members. */
static void type(vpiHandle t) {
    vpiHandle inner, members;
    if (!t) {
        put(" none");
        return;
    }
    put(" ");
    put(vpi_get_str(vpiType, t));
    put(" ");
    put(vpi_get_str(vpiName, t));
    if ((inner = vpi_handle(vpiTypedefAlias, t))) {
        put(" [names");
        type(inner);
        put("]");
    }
    if ((inner = vpi_handle(vpiIndexTypespec, t))) {
        put(" [by");
        type(inner);
        put("]");
    }
    if ((inner = vpi_handle(vpiElemTypespec, t))) {
        put(" [of");
        type(inner);
        put("]");
    }
    if (vpi_get(vpiType, t) != vpiStructTypespec) return;
    members = vpi_iterate(vpiTypespecMember, t);
    while (members && (inner = vpi_scan(members))) {
        put(" [has");
        type(vpi_handle(vpiTypespec, inner));
        put("]");
    }
}
static void variables(vpiHandle scope, const char* where) {
    vpiHandle all = vpi_iterate(vpiVariables, scope), one;
    while (all && (one = vpi_scan(all))) {
        put(where);
        put(" ");
        put(vpi_get_str(vpiName, one));
        put(":");
        type(vpi_handle(vpiTypespec, one));
        flush();
    }
}
static void types(vpiHandle scope, const char* name) {
    vpiHandle all, one;
    char where[200];
    variables(scope, name);
    all = vpi_get(vpiType, scope) == vpiClassDefn ? vpi_iterate(vpiClassTypespec, scope) : NULL;
    while (all && (one = vpi_scan(all))) {
        snprintf(where, sizeof where, "%s", vpi_get_str(vpiName, one));
        variables(one, where);
    }
}
static void constants(vpiHandle variable, const char* name) {
    vpiHandle list = vpi_handle(vpiTypespec, variable), all, one, back;
    while (vpi_get(vpiType, list) != vpiEnumTypespec)
        list = vpi_handle(vpiElemTypespec, list);
    put(name);
    put(":");
    type(list);
    flush();
    all = vpi_iterate(vpiEnumConst, list);
    while (all && (one = vpi_scan(all))) {
        put("  ");
        put(vpi_get_str(vpiName, one));
        back = vpi_handle(vpiEnumTypespec, one);
        type(back);
        put(vpi_compare_objects(back, list) ? " same" : " other");
        put(vpi_compare_objects(back, vpi_handle(vpiTypespec, one)) ? " same" : " other");
        flush();
    }
}
static void rights(vpiHandle task, const char* name) {
    vpiHandle body = vpi_handle(vpiStmt, task), all, one, right, actual;
    (void)name;
    all = vpi_iterate(vpiStmt, body);
    while (all && (one = vpi_scan(all))) {
        right = vpi_handle(vpiRhs, one);
        put(vpi_get_str(vpiName, vpi_handle(vpiLhs, one)));
        put(" = ");
        put(vpi_get_str(vpiType, right));
        if (vpi_get(vpiType, right) == vpiRefObj) {
            put(" ");
            put(vpi_get_str(vpiName, right));
            right = actual = vpi_handle(vpiActual, right);
            put(" of ");
            put(actual ? vpi_get_str(vpiType, actual) : NULL);
        }
        if (right && vpi_get(vpiType, right) != vpiConstant) {
            put(" ");
            put(vpi_get_str(vpiFullName, right));
        }
        flush();
    }
}
static void texts(vpiHandle object, const char* name) {
    put(name);
    put(": ");
    put(vpi_get_str(vpiType, object));
    put(" ");
    put(vpi_get_str(vpiDecompile, object));
    flush();
}
static PLI_INT32 each(PLI_BYTE8* data) {
    static void (*const asks[])(vpiHandle, const char*) = {types, constants, rights, texts};
    vpiHandle names = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one, object;
    char name[200];
    while (names && (one = vpi_scan(names))) {
        s_vpi_value v = {vpiStringVal, {0}};
        /* What a compilation unit declares is found by no name. */
        if (vpi_get(vpiType, one) != vpiConstant) {
            snprintf(name, sizeof name, "%s", vpi_get_str(vpiFullName, one));
            asks[*data - '0'](one, name);
            continue;
        }
        vpi_get_value(one, &v);
        snprintf(name, sizeof name, "%s", v.value.str);
        if ((object = vpi_handle_by_name(name, NULL)))
            asks[*data - '0'](object, name);
        else
            vpi_printf("%s: none\n", name);
    }
    return 0;
}
static void enter(void) {
    static const char* const names[] = {"$types", "$constants", "$rights", "$texts"};
    static char which[][2] = {"0", "1", "2", "3"};
    for (int i = 0; i < 4; ++i) {
        s_vpi_systf_data one = {vpiSysTask, 0, (PLI_BYTE8*)names[i], each, NULL, NULL, which[i]};
        vpi_register_systf(&one);
    }
}
void (*vlog_startup_routines[])(void) = {enter, 0};
