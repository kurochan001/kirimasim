// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// front: drives slang and lowers its result to SIR.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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

/// A port of a top-level instance, as `kirimasim lib-create` reads it
/// (LIB_EXPORT_SPEC.md 2). Facts only; which ports a library accepts is
/// decided in embed.
struct TopPort {
    enum class Direction : std::uint8_t { In, Out, InOut, Ref, None };
    std::string name;      ///< As declared.
    std::string spelling;  ///< As source text writes it: escaped when it must be (5.6.1).
    sir::SourceLoc loc;
    /// None for a port that is not one port symbol: an interface port, or
    /// a port with several parts.
    Direction direction = Direction::None;
    bool integral = false;
    std::uint32_t width = 0;  ///< In bits, for an integral type.
    bool fourState = false;
    bool isSigned = false;
    bool scalar = false;  ///< Of `bit` or `logic` with no packed dimension.
    /// The variable or net that holds the port's value, when one does.
    std::optional<sir::SlotId> slot;
};

/// A value parameter of a top-level instance that the wrapper of
/// `kirimasim lib-create` declares (LIB_EXPORT_SPEC.md 2, "Parameters").
struct TopParameter {
    enum class Kind : std::uint8_t { Integral, Real, ShortReal, String };
    /// Where its type comes from (IEEE 1800-2023 6.20.2): its declaration,
    /// or its final value when it has no data type and no range.
    enum class TypeFrom : std::uint8_t { Declaration, Value };
    std::string name;      ///< As declared.
    std::string spelling;  ///< As source text writes it.
    Kind kind = Kind::Integral;
    TypeFrom typeFrom = TypeFrom::Declaration;
    /// `signed` or `unsigned` when the declaration of a parameter whose type
    /// comes from its value says so.
    std::string signing;
    std::uint32_t width = 0;  ///< In bits, for an integral one.
    bool isSigned = false;
    bool fourState = false;
    /// The value that elaboration gave it: for an integral one its bits from
    /// the most significant, each 0, 1, x or z; for a string its bytes.
    std::string value;
    std::uint64_t realBits = 0;  ///< For a real one, the bits of its value.
};

/// The definition of a top-level instance, as the wrapper repeats it.
struct TopModule {
    std::string spelling;  ///< The module's name as source text writes it.
    /// Whether the definition has a time unit, its own or one that it takes
    /// from a `timescale or --timescale (3.14.2.3).
    bool timeUnit = false;
    /// The value parameters the wrapper declares, in order of declaration.
    std::vector<TopParameter> parameters;
    /// The names of the other parameters that H may set: type parameters
    /// and values of other types, which the wrapper does not declare.
    std::vector<std::string> undeclared;
};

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
    /// The ports of the top-level instances, in their order, when the design
    /// was lowered.
    std::vector<TopPort> topPorts;
    /// The names of the top instances, in the order of elaboration.
    std::vector<std::string> tops;
    /// The definitions of the top instances, in the same order.
    std::vector<TopModule> topModules;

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
    /// A DPI-C library is loaded, whose context imports can call VPI (35.5.3).
    bool dpiLibrary = false;
    /// The HDL access functions of UVM are there (--uvm-dpi), which find what
    /// the design declares by name, also the members of structures.
    bool hdlAccess = false;
    bool unresolvedTasks = false;  ///< A VPI callback observes unregistered system task calls.
    /// Preserve and mark runtime conditions for --cond-x diagnostics.
    bool condX = false;
    std::span<const std::string> codeKinds;
    std::span<const std::string> codeScopes;
    /// Mark source-default storage and declarations for --init-values.
    bool initValues = false;
    bool preservePorts = false;
    /// Omit concurrent checks and their action blocks at lowering.
    bool omitConcurrentAssertions = false;
    /// --timing-checks (CLI.md 2.2). Off: no timing check is evaluated, and
    /// the delayed signals are copies (31.9.4). On: the checks are evaluated
    /// (P6 M3).
    bool timingChecks = true;
    /// --negative-timing-checks (CLI.md 2.2). On, with the checks on:
    /// negative limits of $setuphold and $recrem delay the signals of their
    /// terminals (31.9, P6 M4). Off: they are used as 0.
    bool negativeTimingChecks = false;
    /// --vpi-delays (CLI.md 2.2): the input ports of instances and the
    /// primitives take delays that VPI can write, as in a design that calls
    /// $sdf_annotate.
    bool vpiDelays = false;
    PulseOptions pulses;
    /// --public (CLI.md 2.3): the names that C code may force, whose ports are
    /// kept apart as those of a force statement are (SCHEDULER_SPEC.md 14.4).
    std::function<bool(std::string_view)> isPublic;
};
/// Parses and elaborates with slang, then lowers the design to SIR and runs
/// the verifier. `args` are slang command-line arguments: files and options
/// such as -f, +incdir+, +define+ and --top.
CompileResult compile(std::span<const std::string> args, const CompileOptions& options = {});

}  // namespace kirimasim::front
