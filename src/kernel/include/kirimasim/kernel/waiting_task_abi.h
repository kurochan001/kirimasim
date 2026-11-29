// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/w4.h"

#ifdef __cplusplus
extern "C" {
#endif
#define KIRIMA_SERVICE_WAITING_TASK 22u
#define KIRIMA_WAITING_TASK_VERSION 1u
typedef struct kirima_waiting_task_api_v1 {
    uint32_t table_bytes;
    kirima_status (*call)(kirima_context* ctx, uint32_t process, uint32_t call_block,
                          const kirima_w4* inputs, uint32_t count);
} kirima_waiting_task_api_v1;
#ifdef __cplusplus
}
#endif
