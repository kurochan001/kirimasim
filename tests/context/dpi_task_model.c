// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "svdpi.h"
#include <fenv.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>

extern pthread_t dpi_host_thread(void);
extern uint64_t dpi_test_export(const char*, const char*, uint64_t*, unsigned);

int dpi_task_model(int seed, int cancel) {
    const pthread_t first = dpi_host_thread();
    const char* file = NULL;
    int line = 0;
    const svScope declaring = svGetScope(), selected = svGetScopeFromName("top.worker");
    if (!declaring || !selected || !svGetCallerInfo(&file, &line) || line != 23 ||
        strcmp(file, "handoff.sv") || svSetScope(selected) != declaring ||
        fesetround(FE_DOWNWARD) != 0)
        return 1;
    uint64_t words[] = {(uint64_t)seed, (uint64_t)seed + 1};
    uint64_t reply = dpi_test_export("step", "Tiimi", words, 2);
    if (cancel) {
        if (!svIsDisabledState() || reply != 1 || dpi_test_export("step", "Tiimi", words, 2) != 1 ||
            dpi_test_export("value", "i", NULL, 0) != 0 || svGetScope() != selected)
            return 2;
        return 0;
    }
    if (svIsDisabledState() || reply != 0 || words[1] != (uint64_t)seed + 17 ||
        svGetScope() != selected || fegetround() != FE_DOWNWARD ||
        pthread_equal(first, dpi_host_thread()))
        return 3;
    words[0] += words[1];
    if (dpi_test_export("value", "iiiii", words, 2) != words[0] + 1 || svGetScope() != selected ||
        !pthread_equal(first, dpi_host_thread()) || fegetround() != FE_DOWNWARD)
        return 4;
    return 0;
}
