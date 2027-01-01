/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Prints reference objects (IEEE 1800-2023 37.15). The first five tasks and
 * $watch take the full names of instances or variables:
 * $ports      the ports of an instance with what each has inside and outside, and whether its
 *             declaration gives the same object
 * $names      the left side of each assignment of an instance's processes, with what it is a
 *             part of and what it stands for
 * $uses       what uses each port of an instance, the port itself, and the ports below
 * $met        the drivers, the loads and the ports of a variable
 * $arrays     the array of interfaces that each port of an instance takes, with its elements,
 *             whether its full name leads to it, and the first port that takes the same one
 * $port_names the full name of each port and whether both relations give its instance
 * $owners     the owner of each argument, its matching declaration and the ports below it
 * $indexed    whether the actual of a ref formal is the element found by its indices
 * $bindings   the references in a call, their actuals and their declarations
 * $argument   its argument, before and after it writes 9 to it
 * $watch      the element 1 of the port `a` of an instance, a value written to the port `r`, and
 *             a callback on the changes of that port */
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
static int is_reference(vpiHandle h) { return h && vpi_get(vpiType, h) == vpiRefObj; }
static void object(vpiHandle h) {
    if (!h) {
        put("none");
        return;
    }
    put(vpi_get_str(vpiType, h));
    put(" ");
    put(vpi_get_str(vpiName, h));
    if (is_reference(h)) {
        put(" (");
        put(vpi_get_str(vpiFullName, h));
        put(") -> ");
        object(vpi_handle(vpiActual, h));
    }
}
/* The size and the value, when what the reference stands for has them. */
static void worth(vpiHandle low) {
    PLI_INT32 type = vpi_get(vpiType, vpi_handle(vpiActual, low));
    s_vpi_value value = {type == vpiStringVar ? vpiStringVal : vpiDecStrVal, {0}};
    if (type != vpiNamedEvent && type != vpiNamedEventArray && type != vpiStructVar &&
        type != vpiRegArray) {
        vpi_get_value(low, &value);
        vpi_printf(", size %d value %s", (int)vpi_get(vpiSize, low), value.value.str);
    }
    vpi_printf("\n");
}
static void port_names(vpiHandle scope) {
    vpiHandle all = vpi_iterate(vpiPort, scope), port;
    while (all && (port = vpi_scan(all))) {
        put(vpi_get_str(vpiFullName, port));
        vpi_printf("%s parent %d instance %d\n", line,
                   (int)vpi_compare_objects(vpi_handle(vpiParent, port), scope),
                   (int)vpi_compare_objects(vpi_handle(vpiInstance, port), scope));
        line[0] = 0;
    }
}
static void ports(vpiHandle scope) {
    vpiHandle all = vpi_iterate(vpiPort, scope), port, declarations, one;
    while (all && (port = vpi_scan(all))) {
        vpiHandle low = vpi_handle(vpiLowConn, port);
        int same = 0;
        put("low ");
        object(low);
        flush();
        put("high ");
        object(vpi_handle(vpiHighConn, port));
        flush();
        declarations = vpi_iterate(vpiIODecl, scope);
        while (declarations && (one = vpi_scan(declarations)))
            same += vpi_compare_objects(vpi_handle(vpiExpr, one), low) != 0;
        put("port ");
        put(vpi_get_str(vpiName, vpi_handle(vpiPort, low)));
        put(", ");
        put(vpi_get_str(vpiType, vpi_handle(vpiTypespec, low)));
        vpi_printf("%s, declared %d, generic %d, direction %d", line, same,
                   (int)vpi_get(vpiGeneric, low), vpi_get(vpiDirection, port) == vpiRef);
        line[0] = 0;
        worth(low);
    }
}
static void statement(vpiHandle one) {
    vpiHandle parts, inner;
    if (!one) return;
    switch (vpi_get(vpiType, one)) {
        case vpiBegin:
            parts = vpi_iterate(vpiStmt, one);
            while (parts && (inner = vpi_scan(parts)))
                statement(inner);
            return;
        case vpiAssignment:
            inner = vpi_handle(vpiLhs, one);
            object(inner);
            put(" of ");
            object(vpi_handle(vpiParent, inner));
            flush();
            return;
        default: return;
    }
}
static void names(vpiHandle scope) {
    vpiHandle all = vpi_iterate(vpiProcess, scope), one;
    while (all && (one = vpi_scan(all)))
        statement(vpi_handle(vpiStmt, one));
}
/* How many of each kind an iteration has, in the order in which they come. */
static void kinds(const char* what, PLI_INT32 relation, vpiHandle from) {
    vpiHandle all = vpi_iterate(relation, from), one;
    s_vpi_error_info error;
    put(" ");
    put(what);
    if (!all && vpi_chk_error(&error)) put(" refused");
    while (all && (one = vpi_scan(all))) {
        put(" ");
        put(vpi_get_str(vpiType, one));
        if (vpi_get(vpiType, one) == vpiPort) {
            put(":");
            put(vpi_get_str(vpiName, one));
        }
    }
}
static void uses(vpiHandle scope) {
    vpiHandle all = vpi_iterate(vpiPort, scope), port;
    while (all && (port = vpi_scan(all))) {
        vpiHandle low = vpi_handle(vpiLowConn, port);
        put(vpi_get_str(vpiName, low));
        kinds("use", vpiUse, low);
        kinds("ports", vpiPorts, low);
        kinds("below", vpiPortInst, low);
        flush();
    }
}
static void met(vpiHandle variable) {
    put(vpi_get_str(vpiName, variable));
    kinds("drivers", vpiDriver, variable);
    kinds("loads", vpiLoad, variable);
    kinds("ports", vpiPorts, variable);
    flush();
}
static vpiHandle first(void) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL), all = vpi_iterate(vpiArgument, call);
    vpiHandle one = vpi_scan(all);
    vpi_release_handle(all);
    return one;
}
static PLI_INT32 each(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL), all = vpi_iterate(vpiArgument, call), one;
    s_vpi_value value = {vpiStringVal, {0}};
    while (all && (one = vpi_scan(all))) {
        char name[200];
        vpi_get_value(one, &value);
        snprintf(name, sizeof name, "%s", value.value.str);
        ((void (*)(vpiHandle))(void*)data)(vpi_handle_by_name(name, NULL));
    }
    return 0;
}
static PLI_INT32 argument(PLI_BYTE8* data) {
    vpiHandle one = first();
    s_vpi_value value = {vpiIntVal, {0}};
    (void)data;
    object(one);
    vpi_get_value(one, &value);
    vpi_printf("argument %s size %d value %d", line, (int)vpi_get(vpiSize, one),
               (int)value.value.integer);
    line[0] = 0;
    value.value.integer = 9;
    vpi_put_value(one, &value, NULL, vpiNoDelay);
    vpi_get_value(vpi_handle(vpiActual, one), &value);
    vpi_printf(" then %d\n", (int)value.value.integer);
    return 0;
}
static void full_name(vpiHandle h) {
    put(" ");
    put(h ? vpi_get_str(vpiFullName, h) : NULL);
}
static PLI_INT32 owners(PLI_BYTE8* data) {
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)data;
    while (args && (arg = vpi_scan(args))) {
        vpiHandle scope = vpi_handle(vpiScope, arg), parent = vpi_handle(vpiParent, arg);
        vpiHandle all, port;
        put(vpi_get_str(vpiName, arg));
        full_name(scope);
        full_name(vpi_handle(vpiInstance, arg));
        full_name(vpi_handle(vpiModule, arg));
        all = vpi_iterate(vpiIODecl, scope);
        while (all && (port = vpi_scan(all))) {
            vpiHandle declared = vpi_handle(vpiExpr, port);
            if (vpi_compare_objects(declared, parent ? parent : arg)) full_name(declared);
        }
        kinds("ports", vpiPorts, arg);
        all = vpi_iterate(vpiPortInst, arg);
        while (all && (port = vpi_scan(all)))
            full_name(vpi_handle(vpiInstance, port));
        flush();
    }
    return 0;
}
static PLI_INT32 directions(PLI_BYTE8* data) {
    const char* names[] = {"top.plain", "top.view", "top.byref", "top.send"};
    (void)data;
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
        vpiHandle scope = vpi_handle_by_name((PLI_BYTE8*)names[i], NULL);
        vpiHandle all = scope ? vpi_iterate(vpiIODecl, scope) : NULL, decl;
        while (all && (decl = vpi_scan(all))) {
            vpiHandle expr = vpi_handle(vpiExpr, decl);
            int direction = vpi_get(vpiDirection, decl);
            int virt = vpi_get(vpiType, expr) == vpiVirtualInterfaceVar;
            vpi_printf("%s %s %d %d\n", names[i], vpi_get_str(vpiName, decl), virt, direction);
        }
    }
    return 0;
}
static PLI_INT32 indexed(PLI_BYTE8* data) {
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), one;
    vpiHandle arg = vpi_scan(args), actual = vpi_handle(vpiActual, arg), expected;
    s_vpi_value value = {vpiStringVal, {0}};
    (void)data;
    vpi_get_value(vpi_scan(args), &value);
    expected = vpi_handle_by_name(value.value.str, NULL);
    while ((one = vpi_scan(args))) {
        value.format = vpiIntVal;
        vpi_get_value(one, &value);
        expected = vpi_handle_by_index(expected, value.value.integer);
    }
    put(vpi_get_str(vpiType, arg));
    full_name(actual);
    vpi_printf("%s same %d\n", line, actual && expected && vpi_compare_objects(actual, expected));
    line[0] = 0;
    if (actual) {
        value.format = vpiIntVal;
        vpi_get_value(actual, &value);
        ++value.value.integer;
        vpi_put_value(actual, &value, NULL, vpiNoDelay);
    }
    return 0;
}
static PLI_INT32 bindings(PLI_BYTE8* data) {
    vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), arg;
    (void)data;
    while (args && (arg = vpi_scan(args))) {
        s_vpi_value value = {vpiIntVal, {0}};
        put(vpi_get_str(vpiType, arg));
        full_name(arg);
        if (is_reference(arg)) {
            vpiHandle routine = vpi_handle(vpiTaskFunc, arg);
            vpiHandle actual = vpi_handle(vpiActual, arg);
            put(vpi_get(vpiGeneric, arg) == vpiUndefined ? " ->" : " generic");
            full_name(actual);
            put(" ");
            put(vpi_get_str(vpiType, vpi_handle(vpiTypespec, arg)));
            if (routine) {
                vpiHandle all = vpi_iterate(vpiIODecl, routine), decl;
                full_name(routine);
                while (all && (decl = vpi_scan(all))) {
                    vpiHandle ref = vpi_handle(vpiExpr, decl);
                    if (!vpi_compare_objects(decl, vpi_handle(vpiIODecl, arg))) continue;
                    put(" declared");
                    full_name(vpi_handle(vpiActual, ref));
                }
            } else {
                full_name(vpi_handle(vpiParent, arg));
            }
        }
        vpi_get_value(arg, &value);
        vpi_printf("%s value %d\n", line, (int)value.value.integer);
        line[0] = 0;
    }
    return 0;
}
static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("changed to %d\n", (int)data->value->value.integer);
    return 0;
}
static void watch(vpiHandle scope) {
    vpiHandle all = vpi_iterate(vpiPort, scope), port;
    while (all && (port = vpi_scan(all))) {
        static s_vpi_value value = {vpiIntVal, {0}};
        static s_vpi_time when = {vpiSuppressTime, 0, 0, 0};
        vpiHandle low = vpi_handle(vpiLowConn, port);
        if (!strcmp(vpi_get_str(vpiName, low), "a")) {
            vpiHandle one = vpi_handle_by_index(low, 1);
            put("element ");
            object(one);
            vpi_get_value(one, &value);
            vpi_printf("%s value %d\n", line, (int)value.value.integer);
            line[0] = 0;
        } else {
            s_cb_data data = {cbValueChange, changed, low, &when, &value, 0, NULL};
            s_vpi_value next = {vpiIntVal, {.integer = 5}};
            vpi_register_cb(&data);
            vpi_put_value(low, &next, NULL, vpiNoDelay);
        }
    }
}
static void arrays(vpiHandle scope) {
    static vpiHandle taken[100];
    static char names[100][80];
    static int count;
    vpiHandle all = vpi_iterate(vpiPort, scope), port, elements, one;
    while (all && (port = vpi_scan(all))) {
        vpiHandle array = vpi_handle(vpiActual, vpi_handle(vpiLowConn, port));
        vpiHandle outside = vpi_handle(vpiHighConn, port);
        s_vpi_value left = {vpiIntVal, {0}}, right = {vpiIntVal, {0}};
        vpiHandle found = vpi_handle_by_name(vpi_get_str(vpiFullName, array), NULL);
        int first = 0;
        if (is_reference(outside)) outside = vpi_handle(vpiActual, outside);
        if (!vpi_compare_objects(array, outside)) put("another outside, ");
        snprintf(names[count], sizeof names[0], "%s.", vpi_get_str(vpiFullName, scope));
        strncat(names[count], vpi_get_str(vpiName, port), 30);
        taken[count] = array;
        while (first < count && !vpi_compare_objects(taken[first], array))
            ++first;
        vpi_get_value(vpi_handle(vpiLeftRange, array), &left);
        vpi_get_value(vpi_handle(vpiRightRange, array), &right);
        put(names[count++]);
        put(" of ");
        put(vpi_get_str(vpiDefName, vpi_handle(vpiLowConn, port)));
        put(" ");
        put(vpi_get_str(vpiType, array));
        put(" ");
        put(vpi_get_str(vpiName, array));
        put(" (");
        put(vpi_get_str(vpiFullName, array));
        put(") in ");
        put(vpi_get_str(vpiFullName, vpi_handle(vpiInstance, array)));
        vpi_printf("%s size %d [%d:%d] named %d as %s:", line, (int)vpi_get(vpiSize, array),
                   (int)left.value.integer, (int)right.value.integer,
                   (int)vpi_compare_objects(found, array), names[first]);
        line[0] = 0;
        elements = vpi_iterate(vpiInstance, array);
        while (elements && (one = vpi_scan(elements))) {
            put(" ");
            put(vpi_get_str(vpiFullName, one));
            if (!vpi_compare_objects(vpi_handle_by_name(vpi_get_str(vpiFullName, one), NULL), one))
                put("?");
        }
        flush();
    }
}
static void task(const char* name, PLI_INT32 (*calltf)(PLI_BYTE8*), void* data) {
    s_vpi_systf_data d = {vpiSysTask, 0, (PLI_BYTE8*)name, calltf, NULL, NULL, (PLI_BYTE8*)data};
    vpi_register_systf(&d);
}
static void start(void) {
    task("$ports", each, (void*)ports);
    task("$port_names", each, (void*)port_names);
    task("$names", each, (void*)names);
    task("$uses", each, (void*)uses);
    task("$met", each, (void*)met);
    task("$arrays", each, (void*)arrays);
    task("$watch", each, (void*)watch);
    task("$argument", argument, NULL);
    task("$owners", owners, NULL);
    task("$bindings", bindings, NULL);
    task("$indexed", indexed, NULL);
    task("$directions", directions, NULL);
}
void (*vlog_startup_routines[])(void) = {start, 0};
