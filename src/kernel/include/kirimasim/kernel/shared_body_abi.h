// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/model_abi.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Service 26: a body whose blocks the generated code and the host's VM run in
 * turns (RUNTIME_ABI 4.3). The host gives each activation of such a body the
 * record below. The body hands over by returning KIRIMA_DONE with one plus the
 * block to go on at as its continuation. */
#define KIRIMA_SERVICE_SHARED_BODY 26u
#define KIRIMA_SHARED_BODY_VERSION 1u
typedef struct kirima_shared_activation {
    kirima_model_activation base;
    /* From the host: at the head of a loop the body hands over once it has run
     * so many SIR instructions. */
    uint64_t budget;
    /* From the body: the SIR instructions that it ran. The host clears it. */
    uint64_t steps;
} kirima_shared_activation;
typedef struct kirima_shared_body_api_v1 {
    uint32_t table_bytes, activation_bytes;
} kirima_shared_body_api_v1;
#ifdef __cplusplus
}
#endif
