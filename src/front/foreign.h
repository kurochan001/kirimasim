// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/front/front.h"
#include <span>
namespace slang::ast {
class Compilation;
}
namespace kirimasim::front {
std::vector<ForeignRoutine> withUnresolvedTasks(slang::ast::Compilation&,
                                                std::span<const ForeignRoutine>);
bool registerForeign(slang::ast::Compilation&, std::span<const ForeignRoutine>, std::string&);
}  // namespace kirimasim::front
