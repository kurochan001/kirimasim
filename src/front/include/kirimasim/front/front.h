// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// front: drives slang and lowers its result to SIR.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verified.h"

namespace kirimasim::front {

struct InputError {
    std::string message, file;
    std::size_t line = 0, column = 0;
    bool unsupported = false;
};

/// Result of parsing and elaborating a set of source files.
struct ParseResult {
    /// True when slang reported no errors.
    bool success = false;
    std::size_t numFiles = 0;
    std::size_t numSyntaxTrees = 0;
    std::size_t numErrors = 0;
    std::size_t numWarnings = 0;
    std::optional<InputError> firstError;
    /// Human-readable diagnostics (file:line:column, message, source line).
    std::string diagnostics;
};

/// Parses and elaborates the given files with slang and collects its
/// diagnostics. Problems that slang reports before parsing (for example, a
/// file that cannot be opened) are written to the process's standard error
/// by slang itself and make the result unsuccessful.
ParseResult parseAndElaborate(std::span<const std::string> files);

/// Result of compiling a design to SIR.
struct CompileResult {
    /// True when the design was elaborated, lowered and verified.
    bool success = false;
    /// True when lowering stopped at a construct that is not supported yet.
    bool unsupported = false;
    std::size_t numErrors = 0;
    std::size_t numWarnings = 0;
    std::optional<InputError> firstError;
    /// slang's diagnostics and the lowering errors, in the same text form.
    std::string diagnostics;
    /// Violations found by the checks of sir::verifyDesign (an internal
    /// error), if any.
    std::string verifyErrors;
    /// Set exactly when success is true: the Design, past sir::verifyDesign
    /// (docs/notes/verified-design.md).
    std::optional<sir::VerifiedDesign> verified;

    /// The verified Design; a logic error when success is false.
    [[nodiscard]] const sir::Design& design() const;
};

/// Optional instrumentation while lowering the design.
struct ForeignRoutine {
    std::string name;
    sir::Type result;
};

/// Pulse control at module path outputs (P6 M2, CLI.md 2.2, 30.7).
struct PulseOptions {
    std::uint8_t reject = 100;  ///< --pulse-reject: percent of each delay.
    std::uint8_t error = 100;   ///< --pulse-error: percent of each delay.
    /// --pulse-style and --show-cancelled, when given: they override the
    /// declarations of every module path output.
    std::optional<bool> onDetect;
    std::optional<bool> showCancelled;
};
struct CompileOptions {
    std::span<const ForeignRoutine> foreignRoutines;
    bool foreignEnabled = false;
    /// Preserve and mark runtime conditions for --cond-x diagnostics.
    bool condX = false;
    /// Mark source-default storage and declarations for --init-values.
    bool initValues = false;
    bool preservePorts = false;
    /// --timing-checks (CLI.md 2.2). Off: no timing check is evaluated, and
    /// the delayed signals are copies (31.9.4). On: the checks are evaluated
    /// (P6 M3).
    bool timingChecks = true;
    /// --negative-timing-checks (CLI.md 2.2). On, with the checks on:
    /// negative limits of $setuphold and $recrem delay the signals of their
    /// terminals (31.9, P6 M4). Off: they are used as 0.
    bool negativeTimingChecks = false;
    PulseOptions pulses;
};
/// Parses and elaborates with slang, then lowers the design to SIR and runs
/// the verifier. `args` are slang command-line arguments: files and options
/// such as -f, +incdir+, +define+ and --top.
CompileResult compile(std::span<const std::string> args, const CompileOptions& options = {});

}  // namespace kirimasim::front
