// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// A foreign header may declare the common packed word first (IEEE 1800-2023 H.7.7).
#include <stdint.h>
#define VPI_VECVAL
typedef struct t_vpi_vecval {
    uint32_t aval, bval;
} s_vpi_vecval, *p_vpi_vecval;

#include <vpi_user.h>

_Static_assert(_Generic(((s_vpi_value*)0)->value.vector, p_vpi_vecval: 1, default: 0),
               "VPI uses the shared word declaration");
