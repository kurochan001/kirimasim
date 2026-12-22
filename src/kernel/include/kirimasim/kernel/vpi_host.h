// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// The simulator provides the API. It looks up a separate startup array
// in each loaded plugin and has no startup array of its own.
#define KIRIMASIM_VPI_HOST
#include "sv_vpi_user.h"
#undef KIRIMASIM_VPI_HOST
