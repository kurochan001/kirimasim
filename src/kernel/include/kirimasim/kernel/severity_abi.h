// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once
#include "kirimasim/kernel/io_abi.h"

#ifdef __cplusplus
extern "C" {
#endif
#define KIRIMA_SERVICE_SEVERITY 21u
#define KIRIMA_SEVERITY_VERSION 1u

enum kirima_report_kind {
    KIRIMA_REPORT_INFO = 0,
    KIRIMA_REPORT_WARNING = 1,
    KIRIMA_REPORT_ERROR = 2,
    KIRIMA_REPORT_FATAL = 3,
    KIRIMA_REPORT_DEFAULT_ASSERT_ERROR = 4,
    KIRIMA_REPORT_RUNTIME = 5
};
typedef struct kirima_report_site {
    kirima_bytes file, scope;
    uint32_t line, column;
} kirima_report_site;
typedef struct kirima_severity_api_v1 {
    uint32_t (*report)(kirima_context*, uint32_t kind, uint32_t fatal_level,
                       kirima_report_site site, kirima_bytes message);
} kirima_severity_api_v1;
#ifdef __cplusplus
}
#endif
