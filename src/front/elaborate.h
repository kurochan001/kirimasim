// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <functional>
#include <map>

#include "kirimasim/front/front.h"

namespace slang::ast {
class Compilation;
}

namespace kirimasim::front {

/// Invoke visit after successful elaboration, before the driver releases
/// the syntax trees, source manager and compilation. No SIR lowering.
ParseResult elaborate(std::span<const std::string> files, std::span<const ForeignRoutine> routines,
                      const std::function<void(slang::ast::Compilation&)>& visit);

// A plugin can register system routines and require SV exports at load time.
// Discover only C signatures before registration. Use a fresh compilation of
// the same syntax trees for all diagnostics and lowering after registration.
using DpiExports = std::map<std::string, std::string>;
DpiExports discoverDpiExports(slang::ast::Compilation& compilation);
using ForeignStartup = std::function<bool(const DpiExports&, CompileOptions&)>;
/// `visit` sees the elaborated design before it is lowered.
CompileResult compileWithStartup(std::span<const std::string> args, CompileOptions options,
                                 const ForeignStartup& startup,
                                 const std::function<void(slang::ast::Compilation&)>& visit = {});

}  // namespace kirimasim::front
