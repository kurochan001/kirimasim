// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "svdpi.h"
#include <pthread.h>
#include <string.h>
extern pthread_t dpi_resume_thread_id(void);
extern int dpi_resume_tick(int seed, int* value);

int dpi_resume_dispatch(int seed, int* result) {
    const pthread_t original = dpi_resume_thread_id();
    const svScope scope = svGetScope();
    const char* file = NULL;
    int line = 0, a = -1, b = -1;
    if (!scope || strcmp(svGetNameFromScope(scope), "top") != 0 || !svGetCallerInfo(&file, &line) ||
        !file || line != 14)
        return 8;
    if (dpi_resume_tick(seed, &a) || a != 8 || pthread_equal(original, dpi_resume_thread_id()) ||
        svGetScope() != scope)
        return 9;
    if (dpi_resume_tick(a, &b) || b != 10 || !pthread_equal(original, dpi_resume_thread_id()) ||
        svGetScope() != scope || !svGetCallerInfo(&file, &line) || line != 14)
        return 10;
    *result = a * 100 + b;
    return 0;
}
