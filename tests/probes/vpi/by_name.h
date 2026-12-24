// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef KIRIMASIM_TESTS_VPI_BY_NAME_H
#define KIRIMASIM_TESTS_VPI_BY_NAME_H
#include "sv_vpi_user.h"
#include <stdlib.h>
#include <string.h>

/* A compilation unit of the design, counting from 1 (IEEE 1800-2023 3.12.1). */
static vpiHandle unit_at(int n) {
    vpiHandle it = vpi_iterate(vpiInstance, NULL), one, found = NULL;
    while (it && (one = vpi_scan(it)))
        if (vpi_get(vpiType, one) == vpiPackage && vpi_get(vpiUnit, one) && --n == 0) found = one;
    return found;
}
/* The object with a full name. Nothing outside a compilation unit names what
 * it declares, so the unit is asked: the one given or, without one, the first,
 * or the second for "$unit 2". */
static vpiHandle by_name(const char* full, vpiHandle unit) {
    static const char prefix[] = "$unit";
    char name[256];
    const char* rest = full + sizeof prefix - 1;
    if (strncmp(full, prefix, sizeof prefix - 1)) return vpi_handle_by_name((char*)full, NULL);
    if (vpi_handle_by_name((char*)full, NULL)) return NULL; /* It names no unit. */
    if (!unit) unit = unit_at(*rest == ' ' ? atoi(rest) : 1);
    if (*rest != ':' || !rest[2]) return unit;
    strncpy(name, rest + 2, sizeof name - 1);
    name[sizeof name - 1] = 0;
    return vpi_handle_by_name(name, unit);
}
#endif
