// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The bodies that modules give to the tasks and functions of an interface
// (1800-2023 25.7).
#pragma once

#include <span>
#include <vector>

#include "slang/ast/HierarchicalReference.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

namespace kirimasim::front {

/// Whether the interface only declares the method, as `extern` or by the
/// `export` of a modport: slang makes a symbol without a body for it.
bool isExternMethod(const slang::ast::SubroutineSymbol& method);

/// Whether a call runs every definition at once, as the branches of a
/// fork-join: the interface declares the task `extern forkjoin` (25.7.4).
bool isBroadcast(const slang::ast::SubroutineSymbol& method);

/// The subroutines that a call of the method runs, in the order of the
/// instances that define them: the method itself unless it is extern. More
/// than one only for a broadcast, and none when no module defines it.
std::vector<const slang::ast::SubroutineSymbol*>
definitionsOf(const slang::ast::SubroutineSymbol& method);

/// The body of a method that is no broadcast: its one definition, or the
/// method itself when it has its own body or none at all.
const slang::ast::SubroutineSymbol& definitionOf(const slang::ast::SubroutineSymbol& method);
const slang::ast::SubroutineSymbol&
definitionOf(const slang::ast::SubroutineSymbol&& method) = delete;

/// The definition that a name leads to when it goes through the interface
/// port of a module that defines the method through that port (25.7.4), or
/// null: then the name stands for every definition.
const slang::ast::SubroutineSymbol*
definitionThrough(const slang::ast::SubroutineSymbol& method,
                  std::span<const slang::ast::HierarchicalReference::Element> path);

/// The definition that the name in a call written in `place` leads to that
/// way, or null.
const slang::ast::SubroutineSymbol* definitionNamed(const slang::ast::CallExpression& call,
                                                    const slang::ast::Symbol& place);

}  // namespace kirimasim::front
