// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <functional>

#include "kirimasim/front/front.h"

namespace slang::ast {
class Compilation;
}

namespace kirimasim::front {

/// Invoke visit after successful elaboration, before the driver releases
/// the syntax trees, source manager and compilation. No SIR lowering.
ParseResult elaborate(std::span<const std::string> files, std::span<const ForeignRoutine> routines,
                      const std::function<void(slang::ast::Compilation&)>& visit);

}  // namespace kirimasim::front
