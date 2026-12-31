// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <string>
#include <string_view>

namespace kirimasim::targets {

// The target table of one design as JSON, or the reason why there is none.
struct Table {
    std::string json;
    std::string error;
};

enum class Measure { Statements, Toggles, Expressions, Fsm };

struct Options {
    bool withProperties = false;
    bool skipConditional = false;  // Leave ?: arms out of statement tables.
    bool topOnly = false;          // Validate children, emit only the top's statements.
    bool withChildren = false;     // Also emit clocked statements by relative instance path.
};

// Reads the text of one self-contained design whose only top is `top`, clocked by the rising
// edge of its input `clock`. A design outside the checked subset gives an error and no table.
Table generate(std::string_view top, std::string_view clock, std::string_view text,
               Measure measure = Measure::Statements, Options options = {});

}  // namespace kirimasim::targets
