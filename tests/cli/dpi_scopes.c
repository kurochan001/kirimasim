// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stddef.h>
#include <string.h>
#include <svdpi.h>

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
