// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/introspect/design.h"

namespace slang::ast {
class Compilation;
}

namespace kirimasim::introspect {

/// `signals` also collects the declarations of all variables and nets.
Design build(slang::ast::Compilation& compilation, bool signals = false);

}  // namespace kirimasim::introspect
