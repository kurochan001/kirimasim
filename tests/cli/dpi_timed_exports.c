// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// C side of run_dpi_timed_export_tests.py: context import tasks whose
// exported SystemVerilog tasks wait, so the C frames stay suspended.
#include "svdpi.h"

extern int step_sv(int gap, int* acc);
extern int await_go_sv(int* stamp);
extern int twice_sv(int gap, int* acc);

static int status_seen = -1, disabled_seen = -1;

int last_status(void) { return status_seen; }
int last_disabled(void) { return disabled_seen; }

// mode 0 follows the disable protocol (IEEE 1800-2023 35.9); mode 1 returns
// zero after a disable, mode 2 calls an export after a disable.
int drive(int n, int gap, int mode, int* acc) {
    const svScope scope = svGetScope();
    int local = *acc;  // a C local that stays live across each suspension
    for (int i = 0; i < n; ++i) {
        const int status = step_sv(gap, &local);
        status_seen = status;
        disabled_seen = svIsDisabledState();
        if (status) {
            if (mode == 2) (void)step_sv(gap, &local);
            return mode == 1 ? 0 : 1;
        }
        if (svGetScope() != scope) return 7;
    }
    *acc = local;
    return 0;
}

int drive_peer(const char* peer, int gap, int* acc) {
    const svScope self = svGetScope();
    const svScope other = svGetScopeFromName(peer);
    if (!self || !other || svSetScope(other) != self) return 5;
    int local = *acc;
    if (step_sv(gap, &local) != 0 || svGetScope() != other || svSetScope(self) != other) return 6;
    *acc = local;
    return 0;
}

int await_go(int* stamp) { return await_go_sv(stamp); }

int drive_twice(int gap, int* acc) {
    int local = *acc;
    const int status = twice_sv(gap, &local);
    if (status) return 1;
    *acc = local;
    return 0;
}
