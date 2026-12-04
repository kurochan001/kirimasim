// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "vpi_user.h"
#include <stdio.h>
#include <string.h>

static void examine(const char* phase, vpiHandle scope, int modify) {
    vpiHandle it = vpi_iterate(vpiParameter, scope);
    vpiHandle p;
    while (it && (p = vpi_scan(it))) {
        char name[256];
        snprintf(name, sizeof(name), "%s", vpi_get_str(vpiFullName, p));
        vpiHandle named = vpi_handle_by_name(name, NULL);
        vpiHandle parent = vpi_handle(vpiScope, p);
        char scope_name[256];
        snprintf(scope_name, sizeof(scope_name), "%s", vpi_get_str(vpiFullName, scope));
        if (!named || !parent || strcmp(name, vpi_get_str(vpiFullName, named)) ||
            strcmp(scope_name, vpi_get_str(vpiFullName, parent)) ||
            vpi_get(vpiType, p) != vpiParameter) {
            printf("bad relationship for %s\n", name);
            continue;
        }
        int kind = vpi_get(vpiConstType, p);
        int local = vpi_get(vpiLocalParam, p);
        char* leaf = strrchr(name, '.');
        s_vpi_value value = {0};
        value.format = kind == vpiRealConst             ? vpiRealVal
                       : kind == vpiStringConst         ? vpiStringVal
                       : leaf && !strcmp(leaf, ".BITS") ? vpiBinStrVal
                                                        : vpiDecStrVal;
        if (modify) {
            s_vpi_value replacement = {0};
            replacement.format = vpiIntVal;
            replacement.value.integer = 19;
            const int flags[] = {vpiNoDelay, vpiForceFlag, vpiReleaseFlag, vpiTransportDelay};
            for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
                vpi_put_value(p, &replacement, NULL, flags[i]);
                if (!vpi_chk_error(NULL)) printf("accepted write to %s\n", name);
            }
        }
        vpi_get_value(p, &value);
        if (vpi_chk_error(NULL)) {
            printf("read failed for %s\n", name);
            continue;
        }
        if (kind == vpiRealConst)
            printf("%s %s %d %.3f\n", phase, name, local, value.value.real);
        else
            printf("%s %s %d %s\n", phase, name, local, value.value.str);
    }
}

static PLI_INT32 inspect(p_cb_data cb) {
    const int runtime = cb->reason == cbStartOfSimulation;
    char names[][48] = {"top.one", "top.two", "top.one.g", "top.two.g"};
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        vpiHandle s = vpi_handle_by_name(names[i], NULL);
        if (!s)
            printf("missing scope %s\n", names[i]);
        else
            examine(runtime ? "run" : "compile", s, runtime);
    }
    return 0;
}

static void startup(void) {
    s_cb_data cb = {0};
    cb.cb_rtn = inspect;
    cb.reason = cbEndOfCompile;
    vpi_register_cb(&cb);
    cb.reason = cbStartOfSimulation;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, NULL};
