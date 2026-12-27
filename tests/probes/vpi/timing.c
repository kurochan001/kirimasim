/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* Module paths, timing checks and their terms (VPI_SPEC.md, "Module paths,
   timing checks and their delays"). At the start of simulation it walks
   every scope and prints its paths and checks; tools/gen_vpi_timing_matrix.py
   holds the designs and the lines they print. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

/* Whether the last call was refused with an error. */
static int refused(void) {
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    return vpi_chk_error(&info) != 0;
}

/* An expression that an object has: its type and its full name, if it has one. */
static void expr(PLI_INT32 relation, vpiHandle of, char* out, size_t size) {
    vpiHandle e = vpi_handle(relation, of);
    if (!e) {
        snprintf(out, size, "%s", refused() ? "refused" : "none");
        return;
    }
    const PLI_INT32 type = vpi_get(vpiType, e);
    const char* name = vpi_get_str(vpiFullName, e);
    snprintf(out, size, "%d%s%s", (int)type, name ? " " : "", name ? name : "");
}

static void path_term(const char* role, vpiHandle term, vpiHandle path) {
    char named[256];
    expr(vpiExpr, term, named, sizeof named);
    printf("  %s dir=%d edge=%d expr=%s%s\n", role, (int)vpi_get(vpiDirection, term),
           (int)vpi_get(vpiEdge, term), named,
           vpi_handle(vpiModPath, term) == path ? "" : " lost");
}

static void path_terms(vpiHandle path, PLI_INT32 relation, const char* role) {
    vpiHandle it = vpi_iterate(relation, path);
    for (vpiHandle t; it && (t = vpi_scan(it)) != 0;) path_term(role, t, path);
    if (!it && refused()) printf("  %s refused\n", role);
}

static void show_path(vpiHandle path) {
    char module[256], delay[256], condition[256];
    snprintf(module, sizeof module, "%s", vpi_get_str(vpiFullName, vpi_handle(vpiModule, path)));
    printf("path line=%d type=%d polarity=%d data-polarity=%d ifnone=%d module=%s\n",
           (int)vpi_get(vpiLineNo, path), (int)vpi_get(vpiPathType, path),
           (int)vpi_get(vpiPolarity, path), (int)vpi_get(vpiDataPolarity, path),
           (int)vpi_get(vpiModPathHasIfNone, path), module);
    path_terms(path, vpiModPathIn, "in");
    path_terms(path, vpiModPathOut, "out");
    path_terms(path, vpiModDataPathIn, "data");
    int name = vpi_get_str(vpiName, path) == 0 && refused();
    expr(vpiCondition, path, condition, sizeof condition);
    expr(vpiDelay, path, delay, sizeof delay);
    printf("  condition=%s delay=%s\n", condition, delay);
    vpi_get(vpiSize, path);
    int size = refused();
    s_vpi_value value;
    memset(&value, 0, sizeof value);
    value.format = vpiIntVal;
    vpi_get_value(path, &value);
    int failed = refused();
    printf("  refuses name=%d size=%d value=%d\n", name, size, failed);
}

static void check_term(const char* role, vpiHandle term, vpiHandle check) {
    char named[256];
    char condition[256];
    expr(vpiExpr, term, named, sizeof named);
    expr(vpiCondition, term, condition, sizeof condition);
    printf("  %s edge=%d expr=%s condition=%s back=%d\n", role, (int)vpi_get(vpiEdge, term), named,
           condition, vpi_handle(vpiTchk, term) == check);
}

static void show_check(vpiHandle check) {
    char module[256], notifier[256];
    snprintf(module, sizeof module, "%s", vpi_get_str(vpiFullName, vpi_handle(vpiInstance, check)));
    vpiHandle n = vpi_handle(vpiTchkNotifier, check);
    snprintf(notifier, sizeof notifier, "%s", n ? vpi_get_str(vpiFullName, n) : "none");
    printf("check line=%d type=%d notifier=%s module=%s\n", (int)vpi_get(vpiLineNo, check),
           (int)vpi_get(vpiTchkType, check), notifier, module);
    vpiHandle reference = vpi_handle(vpiTchkRefTerm, check);
    check_term("ref", reference, check);
    vpiHandle data = vpi_handle(vpiTchkDataTerm, check);
    if (data)
        check_term("data", data, check);
    else
        printf("  data %s\n", refused() ? "refused" : "none");
    char delay[256];
    expr(vpiDelay, check, delay, sizeof delay);
    printf("  delay=%s arguments", delay);
    vpiHandle it = vpi_iterate(vpiExpr, check);
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;) printf(" %d", (int)vpi_get(vpiType, a));
    printf("\n");
    int name = vpi_get_str(vpiFullName, check) == 0 && refused();
    vpi_get(vpiDirection, reference);
    int direction = refused();
    printf("  refuses name=%d direction=%d\n", name, direction);
}

/* 37.17: a variable gives one path term and one timing check term, or none. */
static void variable(vpiHandle var) {
    static const PLI_INT32 relations[] = {vpiPathTerm, vpiTchkTerm};
    printf("variable %s", vpi_get_str(vpiFullName, var));
    for (int i = 0; i < 2; ++i) {
        vpiHandle term = vpi_handle(relations[i], var);
        if (refused()) {
            printf(" refused");
        } else if (!term) {
            printf(" none");
        } else {
            vpiHandle named = vpi_handle(vpiExpr, term);
            printf(" type=%d same=%d", (int)vpi_get(vpiType, term), vpi_compare_objects(named, var));
        }
    }
    printf("\n");
}

static void walk(vpiHandle scope) {
    PLI_INT32 type = vpi_get(vpiType, scope);
    if (type == vpiModule) {
        printf("module %s\n", vpi_get_str(vpiFullName, scope));
        vpiHandle paths = vpi_iterate(vpiModPath, scope);
        vpiHandle checks = vpi_iterate(vpiTchk, scope);
        if (!paths && !checks) printf("paths none checks none\n");
        for (vpiHandle p; paths && (p = vpi_scan(paths)) != 0;) show_path(p);
        for (vpiHandle c; checks && (c = vpi_scan(checks)) != 0;) show_check(c);
        vpiHandle vars = vpi_iterate(vpiVariables, scope);
        for (vpiHandle v; vars && (v = vpi_scan(vars)) != 0;) variable(v);
    } else if (type == vpiGenScope) {
        vpiHandle paths = vpi_iterate(vpiModPath, scope);
        const char* given = paths ? "given" : refused() ? "refused" : "none";
        printf("scope %s paths %s\n", vpi_get_str(vpiFullName, scope), given);
    }
    vpiHandle it = vpi_iterate(vpiInternalScope, scope);
    for (vpiHandle s; it && (s = vpi_scan(it)) != 0;) walk(s);
}

static PLI_INT32 start(p_cb_data data) {
    (void)data;
    vpiHandle it = vpi_iterate(vpiModule, 0);
    for (vpiHandle top; it && (top = vpi_scan(it)) != 0;) walk(top);
    fflush(stdout);
    return 0;
}

static void startup(void) {
    s_cb_data cb;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = start;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
