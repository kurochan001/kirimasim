// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stddef.h>
#include <string.h>
#include <svdpi.h>
#include <vpi_user.h>

static int primary_key, secondary_key, values[9];

int scope_probe(const char* expected, const char* peer, const char* path, int line, int round) {
    svScope own = svGetScope();
    svScope other = svGetScopeFromName(peer);
    const char* actual_path = NULL;
    int actual_line = 0;
    if (!own || !other || own == other || svGetScopeFromName(expected) != own ||
        strcmp(svGetNameFromScope(own), expected) || strcmp(svDpiVersion(), "1800-2005"))
        return 1;
    if (!svGetCallerInfo(&actual_path, &actual_line) || actual_line != line) return 2;
    const char* leaf = strrchr(actual_path, '/');
    const char* expected_leaf = strrchr(path, '/');
    if (strcmp(leaf ? leaf + 1 : actual_path, expected_leaf ? expected_leaf + 1 : path)) return 3;
    if (svGetScopeFromName("no_such_scope") || svGetNameFromScope(NULL)) return 4;
    if (svGetUserData(own, &primary_key) != (round ? &values[round - 1] : NULL)) return 5;
    if (svPutUserData(own, &primary_key, &values[round]) ||
        svGetUserData(own, &primary_key) != &values[round])
        return 6;
    if (svGetUserData(own, &secondary_key) || svPutUserData(own, &secondary_key, NULL) != -1 ||
        svPutUserData(NULL, &secondary_key, &values[round]) != -1)
        return 7;
    if (svSetScope(other) != own || svGetScope() != other ||
        strcmp(svGetNameFromScope(svGetScope()), peer))
        return 8;
    if (svGetUserData(own, &primary_key) != &values[round]) return 9;
    // Leave the peer selected. The next import must start in its own declaration.
    return 0;
}

int check_arguments(void) {
    s_vpi_vlog_info info = {0};
    const char* file = NULL;
    int line = 0;
    if (svGetScope() || svGetCallerInfo(&file, &line)) return 1;
    if (!vpi_get_vlog_info(&info) || !info.argv || info.argc < 6 || !info.product ||
        !info.version || strcmp(info.argv[0], "kirimasim") || strcmp(info.product, "kirimasim") ||
        !strstr(info.version, info.product))
        return 2;
    const char* tail[] = {"--run-args", "-mixed", "+token=17", "--version", "value with spaces"};
    for (int i = 0; i != 5; ++i)
        if (strcmp(info.argv[info.argc - 5 + i], tail[i])) return 3;
    return 0;
}

static int changes;

static PLI_INT32 count_change(p_cb_data cb) {
    int* count = (int*)cb->user_data;
    ++*count;
    return 0;
}

int check_signal(const char* path, int previous, int next) {
    vpiHandle object = vpi_handle_by_name((char*)path, NULL);
    if (!svGetScope() || !object || vpi_get(vpiSize, object) != 12) return 1;
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(object, &value);
    if (value.value.integer != previous) return 2;
    changes = 0;
    s_cb_data cb = {0};
    cb.reason = cbValueChange;
    cb.obj = object;
    cb.cb_rtn = count_change;
    cb.user_data = (char*)&changes;
    vpiHandle token = vpi_register_cb(&cb);
    if (!token) return 3;
    value.value.integer = next;
    vpi_put_value(object, &value, NULL, vpiForceFlag);
    vpi_get_value(object, &value);
    int ok = value.value.integer == next && changes == 1;
    if (!vpi_remove_cb(token)) return 4;
    vpi_put_value(object, &value, NULL, vpiReleaseFlag);
    return ok && !vpi_chk_error(NULL) ? 0 : 5;
}

const char* uvm_dpi_get_tool_name_c(void) { return "external provider"; }
