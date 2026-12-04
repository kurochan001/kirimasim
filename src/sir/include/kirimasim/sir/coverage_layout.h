// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <span>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// An untyped constructor begins with an item label. A typed constructor
/// has two leading constants, with a third flags constant for merged types.
struct CoverageConstructorLayout {
    explicit CoverageConstructorLayout(std::span<const Operand> operands)
        : name(operands.size() > 1 && operands[1].kind != Operand::Kind::Text ? 2 : 1),
          typed(operands.size() > name + 1 && operands[name + 1].kind == Operand::Kind::Const),
          merged(typed && operands.size() > name + 3 &&
                 operands[name + 3].kind == Operand::Kind::Const),
          firstItem(name + (typed ? 3 : 1) + (merged ? 1 : 0)), itemSize(merged ? 10 : 9) {}
    std::size_t name;
    bool typed;
    bool merged;
    std::size_t firstItem;
    std::size_t itemSize;
};

}  // namespace kirimasim::sir
