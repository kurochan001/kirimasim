/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * $callbacks: the callbacks that an object leads to (IEEE 1800-2023 37.80), with
 * none, one and two registered, and after each is removed. $scopes: the callbacks
 * of a change of the interactive scope (38.4, 38.36.3). */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static int calls;
static PLI_INT32 nothing(p_cb_data data) {
    (void)data;
    return 0;
}
static PLI_INT32 changed(p_cb_data data) {
    ++calls;
    vpi_printf("  %s", data->user_data);
    vpi_printf(" reason %d", data->reason == cbInteractiveScopeChange);
    vpi_printf(" %s", vpi_get_str(vpiType, data->obj));
    vpi_printf(" %s\n", vpi_get_str(vpiFullName, data->obj));
    return 0;
}
static vpiHandle add(PLI_INT32 reason, vpiHandle object, PLI_UINT32 after,
                     PLI_INT32 (*routine)(p_cb_data), const char* name) {
    s_vpi_time time = {vpiSimTime, 0, after, 0.0};
    s_vpi_value value = {vpiIntVal, {0}};
    s_cb_data data = {reason, routine, object, &time, &value, 0, NULL};
    data.user_data = (PLI_BYTE8*)name;
    if (reason == cbStmt) data.value = NULL;
    return vpi_register_cb(&data);
}
static int count(vpiHandle object, vpiHandle wanted) {
    vpiHandle it = vpi_iterate(vpiCallback, object), one;
    int found = 0;
    while (it && (one = vpi_scan(it)))
        found += !wanted || vpi_compare_objects(one, wanted);
    return found;
}
/* What the last call says, which the next one forgets. */
static const char* error(void) {
    static char text[120];
    s_vpi_error_info info;
    text[0] = 0;
    if (vpi_chk_error(&info)) snprintf(text, sizeof text, " ERROR %s", info.message);
    return text;
}
/* The first of a relation, which is not freed: the test ends soon. */
static vpiHandle first(PLI_INT32 relation, vpiHandle object) {
    vpiHandle it = vpi_iterate(relation, object);
    return it ? vpi_scan(it) : NULL;
}
static vpiHandle queued(PLI_UINT32 at) {
    vpiHandle it = vpi_iterate(vpiTimeQueue, NULL), one, found = NULL;
    while (it && (one = vpi_scan(it))) {
        s_vpi_time time = {vpiSimTime, 0, 0, 0.0};
        vpi_get_time(one, &time);
        if (time.low == at) found = one;
    }
    return found;
}
static void object(const char* name, vpiHandle h, PLI_INT32 reason, PLI_UINT32 after) {
    vpiHandle with = reason == cbAfterDelay ? NULL : h, a, b;
    const int unrelated = count(NULL, NULL);
    vpi_printf("%s:", name);
    if (!h) {
        vpi_printf(" no object\n");
        return;
    }
    vpi_printf(" %d/%d", vpi_handle(vpiCallback, h) != NULL, count(h, NULL));
    a = add(reason, with, after, nothing, "a");
    vpi_printf(" %d/%d", vpi_compare_objects(vpi_handle(vpiCallback, h), a), count(h, NULL));
    b = add(reason, with, after, nothing, "b");
    vpi_printf(" %d/%d", vpi_compare_objects(vpi_handle(vpiCallback, h), a), count(h, NULL));
    vpi_printf(" unrelated %d", count(NULL, NULL) - unrelated);
    vpi_remove_cb(a);
    vpi_printf(" %d/%d", vpi_compare_objects(vpi_handle(vpiCallback, h), b), count(h, NULL));
    vpi_remove_cb(b);
    vpi_printf(" %d/%d", vpi_handle(vpiCallback, h) != NULL, count(h, NULL));
    vpi_printf("%s\n", error());
}
static PLI_INT32 callbacks(PLI_BYTE8* data) {
    vpiHandle top = vpi_handle_by_name("top", NULL);
    vpiHandle always = first(vpiProcess, top), body, assign;
    vpiHandle failure = add(cbError, NULL, 0, nothing, "error");
    vpiHandle end = add(cbEndOfSimulation, NULL, 0, nothing, "end");
    /* One of another object, which no other has. */
    vpiHandle other = add(cbValueChange, vpi_handle_by_name("top.c", NULL), 0, nothing, "other");
    (void)data;
    vpi_printf("unrelated: %d %d of %d\n", count(NULL, failure), count(NULL, end),
               count(NULL, NULL));
    vpi_remove_cb(failure);
    vpi_printf("removed: %d %d of %d\n", count(NULL, failure), count(NULL, end), count(NULL, NULL));
    object("variable", vpi_handle_by_name("top.v", NULL), cbValueChange, 0);
    object("select", vpi_handle_by_name("top.v[1]", NULL), cbValueChange, 0);
    object("net", vpi_handle_by_name("top.y", NULL), cbValueChange, 0);
    object("terminal", first(vpiPrimTerm, first(vpiPrimitive, top)), cbValueChange, 0);
    /* The time is 1. */
    object("queue", queued(50), cbAfterDelay, 49);
    object("later", queued(70), cbAfterDelay, 69);
    /* always @(v) begin e = v + 1; end */
    body = vpi_handle(vpiStmt, vpi_handle(vpiStmt, always));
    object("block", body, cbStmt, 0);
    assign = first(vpiStmt, body);
    object("statement", assign, cbStmt, 0);
    object("expression", vpi_handle(vpiRhs, assign), cbValueChange, 0);
    vpi_printf("module: %d/%d", vpi_handle(vpiCallback, top) != NULL, count(top, NULL));
    vpi_printf("%s\n", error());
    vpi_printf("other: %d\n", count(vpi_handle_by_name("top.c", NULL), other));
    return 0;
}
static PLI_INT32 scopes(PLI_BYTE8* data) {
    static const char* const names[] = {"top",          "top.one",   "top.one.t",     "top.one.f",
                                        "top.named",    "top.gen",   "top.gen.named", "top.fork_",
                                        "top.bus",      "top.edges", "pack::",        "top.made",
                                        "top.made::go", "top.v",     "top.row"};
    vpiHandle a = add(cbInteractiveScopeChange, NULL, 0, changed, "first");
    vpiHandle b = add(cbInteractiveScopeChange, NULL, 0, changed, "second");
    (void)data;
    vpi_printf("registered %d %d\n", a != NULL, b != NULL);
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) {
        const int before = calls;
        const int done =
            vpi_control(vpiSetInteractiveScope, vpi_handle_by_name((PLI_BYTE8*)names[i], NULL));
        const char* failure = error();
        vpi_printf("%s: %d with %d calls%s\n", names[i], done, calls - before, failure);
        if (i == 0) vpi_remove_cb(a);
    }
    return 0;
}
static void enter(void) {
    s_vpi_systf_data one = {vpiSysTask, 0, "$callbacks", callbacks, NULL, NULL, NULL};
    s_vpi_systf_data two = {vpiSysTask, 0, "$scopes", scopes, NULL, NULL, NULL};
    vpi_register_systf(&one);
    vpi_register_systf(&two);
}
void (*vlog_startup_routines[])(void) = {enter, 0};
