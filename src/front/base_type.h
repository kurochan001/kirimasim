// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "slang/ast/types/AllTypes.h"
namespace kirimasim::front {
/// The type that a type has its bits from: an enumeration has the bounds of its
/// base type, and is a scalar or a vector as that is (IEEE 1800-2023 6.19.4,
/// 37.17 detail 20). Every other type is its own.
inline const slang::ast::Type& baseType(const slang::ast::Type& type) {
    const auto& shape = type.getCanonicalType();
    return shape.isEnum() ? shape.as<slang::ast::EnumType>().baseType.getCanonicalType() : shape;
}
}  // namespace kirimasim::front
