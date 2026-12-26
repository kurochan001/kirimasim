// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "slang/ast/Symbol.h"
#include "slang/text/SourceLocation.h"
#include <string>
namespace kirimasim::front {
/// The library that a module, a program, an interface or a configuration was
/// compiled into (IEEE 1800-2023 33.3).
inline std::string libraryOf(const slang::ast::Symbol& cell) {
    const auto* library = cell.getSourceLibrary();
    return library != nullptr ? library->name : std::string("work");
}
/// Library and name, as %l and VPI give them (33.7).
inline std::string libraryCell(const slang::ast::Symbol& cell) {
    return libraryOf(cell) + "." + std::string(cell.name);
}
}  // namespace kirimasim::front
