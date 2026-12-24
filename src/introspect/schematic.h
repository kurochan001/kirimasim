// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/introspect/design.h"
#include "kirimasim/sir/design.h"

namespace kirimasim::introspect {

/// Adds the graph of every instance. `design` must come from the elaboration
/// that `sir` was lowered from, built with its signals.
void addSchematics(Design& design, const sir::Design& sir);

}  // namespace kirimasim::introspect
