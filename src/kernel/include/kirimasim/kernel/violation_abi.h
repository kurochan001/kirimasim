// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/abi.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Service 25: a violation of unique, unique0 or priority that a generated
 * body has found (SCHEDULER_SPEC 15.3). The body names its SIR process and the
 * statement; the host queues the report as for the VM. */
#define KIRIMA_SERVICE_VIOLATION 25u
#define KIRIMA_VIOLATION_VERSION 1u
typedef struct kirima_violation_api_v1 {
    uint32_t table_bytes;
    /* site: the place in sir::violationSites. DONE, or ERROR. */
    kirima_status (*report)(kirima_context* ctx, uint32_t process, uint32_t site);
} kirima_violation_api_v1;
#ifdef __cplusplus
}
#endif
