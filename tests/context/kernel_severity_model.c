// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/severity_abi.h"

// This shared C module has no link dependency on the kernel.
int check_c_severity(const kirima_kernel_api* api, kirima_context* c, kirima_context* other) {
    const kirima_severity_api_v1* s =
        api->query_service(KIRIMA_SERVICE_SEVERITY, KIRIMA_SEVERITY_VERSION);
    if (!s || api->query_service(KIRIMA_SERVICE_SEVERITY, 2)) return 0;
    char filename[] = "severity.sv";
    char scope[] = "top";
    char text[] = "same";
    kirima_report_site site = {{filename, sizeof(filename) - 1}, {scope, sizeof(scope) - 1}, 5, 3};
    kirima_bytes message = {text, sizeof(text) - 1}, empty = {0, 0};
    if (s->report(0, KIRIMA_REPORT_ERROR, 0, site, message) != KIRIMA_VALUE_INVALID ||
        s->report(c, 6, 0, site, message) != KIRIMA_VALUE_INVALID ||
        s->report(c, KIRIMA_REPORT_ERROR, 1, site, message) != KIRIMA_VALUE_INVALID ||
        s->report(c, KIRIMA_REPORT_FATAL, 3, site, message) != KIRIMA_VALUE_INVALID ||
        s->report(c, KIRIMA_REPORT_INFO, 0, site, (kirima_bytes){0, 1}) != KIRIMA_VALUE_INVALID ||
        s->report(c, KIRIMA_REPORT_INFO, 0, (kirima_report_site){empty, empty, 0, 1}, empty) !=
            KIRIMA_VALUE_INVALID ||
        s->report(c, KIRIMA_REPORT_INFO, 0, (kirima_report_site){empty, empty, 1, 0}, empty) !=
            KIRIMA_VALUE_INVALID)
        return 0;
    if (s->report(c, KIRIMA_REPORT_ERROR, 0, site, message) != KIRIMA_VALUE_OK) return 0;
    ++site.line;
    if (s->report(c, KIRIMA_REPORT_WARNING, 0, site, message) != KIRIMA_VALUE_OK) return 0;
    ++site.line;
    if (s->report(c, KIRIMA_REPORT_FATAL, 2, site, message) != KIRIMA_VALUE_OK) return 0;
    ++site.line;
    if (s->report(c, KIRIMA_REPORT_INFO, 0, site, message) != KIRIMA_VALUE_OK) return 0;
    if (s->report(other, KIRIMA_REPORT_DEFAULT_ASSERT_ERROR, 0, site, message) != KIRIMA_VALUE_OK ||
        s->report(other, KIRIMA_REPORT_ERROR, 0, site, message) != KIRIMA_VALUE_OK ||
        s->report(other, KIRIMA_REPORT_RUNTIME, 0, site, empty) != KIRIMA_VALUE_OK)
        return 0;
    filename[0] = scope[0] = text[0] = 'X';
    return 1;
}
