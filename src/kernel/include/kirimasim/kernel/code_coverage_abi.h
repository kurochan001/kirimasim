// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/kernel/model_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KIRIMA_SERVICE_CODE_COVERAGE 23u
#define KIRIMA_CODE_COVERAGE_VERSION 1u
#define KIRIMA_CODE_COVERAGE_EXPR_VERSION 2u

typedef struct kirima_code_coverage_api_v1 {
    uint32_t table_bytes;
    kirima_status (*hit)(kirima_context*, uint32_t point);
} kirima_code_coverage_api_v1;

/* Version 2 keeps the version 1 prefix. A state uses two bits, low
 * term first: 0 false, 1 true, 2 unknown. Skipped terms are ignored. */
typedef struct kirima_code_coverage_api_v2 {
    kirima_code_coverage_api_v1 v1;
    kirima_status (*expr)(kirima_context*, uint32_t expression, const uint64_t* states);
} kirima_code_coverage_api_v2;

/* Service 23 supplies the callback to fused bodies through a borrowed
 * batch with the unmodified fusion v1 prefix. No counter storage escapes. */
typedef struct kirima_code_coverage_batch_v1 {
    kirima_fusion_batch batch;
    const kirima_code_coverage_api_v1* coverage;
    uint32_t failed;
} kirima_code_coverage_batch_v1;

#ifdef __cplusplus
}
#endif
