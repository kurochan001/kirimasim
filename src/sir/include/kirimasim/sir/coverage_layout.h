// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <span>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// A typed constructor inserts declaration and group-weight constants between
/// its name and item records. Original format-1 records begin with an item name.
struct CoverageConstructorLayout {
    explicit CoverageConstructorLayout(std::span<const Operand> operands)
        : name(operands.size() > 1 && operands[1].kind != Operand::Kind::Text ? 2 : 1),
          typed(operands.size() > name + 1 && operands[name + 1].kind == Operand::Kind::Const),
          firstItem(name + (typed ? 3 : 1)) {}
    std::size_t name;
    bool typed;
    std::size_t firstItem;
};

}  // namespace kirimasim::sir
