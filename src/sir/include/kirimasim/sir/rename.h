// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <string>
#include <string_view>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// The path of the design's top: its one row of the instance table for a
/// module or a program with no parent. Empty when it has none or several.
[[nodiscard]] std::string topPath(const Design& design);

/// `name` with `root` in place of `top`, when it is in the subtree of `top`:
/// `top` itself, or `top` followed by a `.` and more; otherwise `name`.
[[nodiscard]] std::string renamed(std::string_view name, std::string_view top,
                                  std::string_view root);

/// Gives the design's hierarchical names the root `root` in place of the
/// top's path (LIB_EXPORT_SPEC.md 4, rule 8; SIR_SPEC.md 5.14), so that they
/// read as in a design that has the top at `root`. A name is in the top's
/// subtree when it is the top's path or begins with it and a `.`. Renamed:
/// the names of slots, of the name table, of instances, processes,
/// subroutines and gates, the paths of the dump table, the DPI-C scopes of
/// subroutines of instances, the names and scopes of foreign objects of the
/// subtree, and the `name` operands. Left as they are: packages and $unit
/// and what is declared in them, the names of types and classes, and every
/// text of the user. An error, or empty; the design is changed only when
/// there is no error.
[[nodiscard]] std::string renameRoot(Design& design, std::string_view root);

}  // namespace kirimasim::sir
