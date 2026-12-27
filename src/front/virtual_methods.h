// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Which method a class runs for a virtual method of a class above it (1800-2023
// 8.14, 8.20).
#pragma once

#include <string_view>

#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

namespace kirimasim::front {

/// The subroutine of a method or of a method's prototype, or null.
const slang::ast::SubroutineSymbol* methodSymbol(const slang::ast::Symbol& symbol);

/// The virtual method that a method overrides, or null. A virtual method
/// overrides the one of every class above it (8.20). Another member with its
/// name in a class between the two hides the name there (8.14), and slang then
/// records no override, but the method above stays the one that is overridden.
const slang::ast::SubroutineSymbol* overriddenMethod(const slang::ast::SubroutineSymbol& method);

/// The constructor that slang writes for a class declared with
/// `extends base(default)` and no `new`: the arguments of the base class's one
/// and an empty body (8.17). Its flags are those of a built-in method.
bool isInheritedConstructor(const slang::ast::SubroutineSymbol& method);

/// Whether a call of the method chooses the body by the object: the method is
/// declared virtual or overrides one that is.
bool isVirtualMethod(const slang::ast::SubroutineSymbol& method);

/// The method that an object of the class runs for the virtual methods with
/// this name of the classes above it: the first virtual method with the name,
/// from the class up. A member that is no method hides the name for a lookup,
/// and overrides nothing. Null when there is none; it can be pure.
const slang::ast::SubroutineSymbol* implementingMethod(const slang::ast::ClassType& type,
                                                       std::string_view name);

}  // namespace kirimasim::front
