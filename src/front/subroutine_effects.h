// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "query_checks.h"
#include "slang/text/SourceLocation.h"

namespace slang::ast {
class Compilation;
class Expression;
class SubroutineSymbol;
}  // namespace slang::ast

namespace kirimasim::front {

/// What a subroutine does besides computing its result, in the terms of the
/// clauses that forbid it to the functions some contexts call: 6.6.7, 16.6,
/// 17.8, 18.5.11 and 19.5 (docs/notes/side-effect-free-functions-proposal.md).
enum class Effect : std::uint8_t {
    Argument,        ///< an output, inout or ref formal that is not const
    Write,           ///< writes storage that it does not own
    WriteThis,       ///< writes a property of its own object
    State,           ///< keeps the value of a static local from one call to the next
    SystemTask,      ///< output, files, the random generators, run control
    Process,         ///< triggers an event, forks, or uses a process, mailbox or semaphore
    Import,          ///< calls an imported function that is not pure (35.5.2)
    ConstraintMode,  ///< sets rand_mode or constraint_mode (18.5.11)
    ReadOutside,     ///< reads a variable outside itself that is not const (19.5)
    ReadThis,        ///< reads a property of its own object that is not const (19.5)
    SystemFunction,  ///< calls a system function that is not a constant one (19.5, 11.2.1)
    ChangesInput,    ///< writes one of its own input arguments (6.6.7)
    Unseen,          ///< may do more than the scan sees: an override of a virtual method it
                     ///< calls, or the initial values of the properties of a new object
};
inline constexpr std::size_t effectCount = 13;

/// The first place of an effect: where it is, and in which subroutine.
struct EffectSite {
    slang::SourceLocation at;
    std::string subroutine;
    std::string what;
};

struct EffectSummary {
    std::array<std::optional<EffectSite>, effectCount> sites;

    const std::optional<EffectSite>& operator[](Effect effect) const {
        return sites[static_cast<std::size_t>(effect)];
    }
    /// Keeps the first site of each effect.
    void add(Effect effect, const EffectSite& site) {
        auto& slot = sites[static_cast<std::size_t>(effect)];
        if (!slot) slot = site;
    }
};

/// The one place that decides what a subroutine does besides computing its
/// result. A summary covers the subroutines it calls; it is kept once no
/// subroutine of a cycle that it went through is still being summarised.
class SubroutineEffects {
public:
    const EffectSummary& of(const slang::ast::SubroutineSymbol& subroutine);

    /// Whether evaluating an expression may write a variable: what a with
    /// clause may do to the array of its method (VALUE_SEMANTICS.md 7.9).
    /// Everything but reading counts.
    bool mayWrite(const slang::ast::Expression& expression);

    /// Used by the scan of a body; `pending` gathers the subroutines of a
    /// cycle that the summary saw unfinished.
    EffectSummary summarise(const slang::ast::SubroutineSymbol& subroutine,
                            std::set<const slang::ast::SubroutineSymbol*>& pending);

private:
    std::map<const slang::ast::SubroutineSymbol*, EffectSummary> done_;
    std::set<const slang::ast::SubroutineSymbol*> active_;
};

/// The first effect in `summary` that a context forbids, among those its
/// clause names; `coverage` adds the reads and system functions of 19.5 and
/// `resolution` the input arguments of 6.6.7.
const EffectSite* forbiddenEffect(const EffectSummary& summary, bool coverage, bool resolution);

/// The callers of 6.6.7, 16.6, 17.8 and 18.5.11.
QueryCheckResult checkSubroutineEffects(slang::ast::Compilation& compilation);

}  // namespace kirimasim::front
