// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "slang/text/SourceLocation.h"

namespace slang::syntax {
class SyntaxNode;
}

namespace kirimasim::front {

/// A comment `tool state_vector …` (IEEE 1800-2023 40.4.1 to 40.4.3).
struct StateVectorPragma {
    /// The signals, the most significant first; more than one is a concatenation.
    std::vector<std::string_view> signals;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> range;  ///< Of a part-select.
    std::string_view name;         ///< Of a part-select or a concatenation.
    std::string_view enumeration;  ///< Empty: the declaration of the signal gives it.
    slang::SourceLocation location;
    bool malformed = false;
};

/// The comments that describe the state machines of one definition.
struct FsmPragmas {
    /// The signals of a declaration with `tool enum`: the current state, the next one.
    struct Signals {
        std::string_view enumeration, first, second;
    };
    std::vector<StateVectorPragma> vectors;
    std::vector<Signals> declarations;
    std::map<std::string_view, std::vector<std::string_view>> states;  ///< Parameters.
};

/// The pragmas in the text of a definition, without those of the definitions
/// that are in it.
FsmPragmas findFsmPragmas(const slang::syntax::SyntaxNode& definition);

}  // namespace kirimasim::front
