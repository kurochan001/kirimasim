// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* Labels that live as long as the run, for the user data of callbacks. */
#ifndef KIRIMASIM_TESTS_PROBES_VPI_LABEL_H
#define KIRIMASIM_TESTS_PROBES_VPI_LABEL_H

#include "sv_vpi_user.h"
#include <string.h>

static char* label(const char* text) {
    static char all[1 << 16];
    static size_t used;
    const size_t size = strlen(text) + 1;
    char* const copy = all + used;
    if (size > sizeof all - used) {
        vpi_printf("no room for the label %s\n", text);
        return all;
    }
    used += size;
    return strcpy(copy, text);
}

#endif
