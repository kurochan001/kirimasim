// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "svdpi.h"
#include "vpi_user.h"
#include <math.h>

static int query(svScope target, int unit, int precision, uint64_t ticks, double elapsed) {
    int32_t u = 0, p = 0;
    svTimeVal time = {0};
    s_vpi_time* record = &time;
    if (svGetTimeUnit(target, &u) != 0 || u != unit) return 1;
    if (svGetTimePrecision(target, &p) != 0 || p != precision) return 2;
    record->type = sv_sim_time;
    if (svGetTime(target, &time) != 0 || time.type != vpiSimTime) return 3;
    if ((((uint64_t)time.high << 32) | time.low) != ticks) return 4;
    time.type = sv_scaled_real_time;
    if (svGetTime(target, &time) != 0 || time.type != vpiScaledRealTime) return 5;
    if (!(fabs(time.real - elapsed) <= 1e-12 * (1 + fabs(elapsed)))) return 6;
    return 0;
}

int query_time(const char* name, int global, int unit, int precision, unsigned long long ticks,
               double elapsed) {
    svScope caller = svGetScope();
    svScope target = svGetScopeFromName(name);
    if (!caller || !target) return 10;
    int rc = query(target, unit, precision, ticks, elapsed);
    if (rc) return rc;
    if (svSetScope(target) != caller) return 11;
    rc = query(0, global, global, ticks, (double)ticks);
    if (svSetScope(caller) != target) return 12;
    if (rc) return 20 + rc;
    return 0;
}
