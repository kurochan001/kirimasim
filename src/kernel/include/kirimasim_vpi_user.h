// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// What kirimasim adds to VPI (VPI_SPEC.md, "What kirimasim adds to VPI"). None
// of it is in IEEE 1800. A version that does not know a reason refuses it:
// vpi_register_assertion_cb gives NULL.
#ifndef KIRIMASIM_VPI_EXTENSIONS_H
#define KIRIMASIM_VPI_EXTENSIONS_H
#include "sv_vpi_user.h"

/* A reason for vpi_register_assertion_cb: a match of the antecedent of an
   implication or a followed-by has ended. `cb_time` is the clock event at which
   it ended, for |=> too. An attempt is told of each event with such a match.
   An empty match is no end point (16.12.7) and is not told. */
#define cbKirimasimAssertionAntecedent 100001

/* What `info` of such a callback points at the first member of. */
typedef struct t_kirimasim_antecedent_info {
    s_vpi_attempt_info attempt; /* attemptStartTime; no detail */
    PLI_INT32 implication;      /* from 0, in the order they are written */
} s_kirimasim_antecedent_info, *p_kirimasim_antecedent_info;
#endif
