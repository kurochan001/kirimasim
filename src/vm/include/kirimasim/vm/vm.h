// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// vm: tier 1, which runs SIR processes on the shared kernel.
//
// This version interprets SIR directly. It runs the SIR that front makes
// today; front reports the constructs not supported yet before anything
// runs (CLI.md 5). Compiling SIR to bytecode comes later.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/run_policy.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/vm/dpi.h"

namespace kirimasim::solver_adapter {
class Solver;
}
#include "kirimasim/sir/verified.h"

namespace kirimasim::vm {

/// How a run ended.
struct RunResult {
    kernel::EndReason reason = kernel::EndReason::Quiescent;
    /// For EndReason::Internal: what went wrong.
    std::string error;
};

/// Limits of the VM (CLI.md 2.2).
/// How deep the calls of one process may nest by default (CLI.md 2.7).
inline constexpr std::uint64_t kDefaultCallDepth = 10000;

using kernel::CondXMode;
using kernel::InitValuesMode;

struct IslandMember {
    sir::ProcessId process;
    std::uint32_t island, level;
    std::vector<sir::Trigger> triggers;
    kirima_resume_fn native = nullptr;
    kirima_resume_fn nativeKnown = nullptr;
    std::uint32_t component = UINT32_MAX;
};

struct KnownIsland {
    std::uint32_t island;
    std::vector<sir::SlotRange> inputs;
};

/// A process body whose blocks generated code and the VM run in turns
/// (CODEGEN_SPEC, entries).
struct SharedBody {
    /// By token, whether that entry runs generated code: 0 is the body's
    /// entry, and 1 + b the block b.
    std::vector<bool> tokens;
    /// By block: 0 on the VM, 1 in generated code, 2 the head of a loop there.
    std::vector<std::uint8_t> blocks;
};

struct ProcessTierCounts {
    std::uint64_t vmEntries = 0, vmInstructions = 0, nativeCalls = 0, fusedEvals = 0;
    std::uint64_t checkVmEntries = 0, checkVmInstructions = 0, checkNativeCalls = 0;
};

struct RunOptions {
    bool vpiCompileOnly = false;
    /// Process-ordered execution view, derived by the driver from verified SIR.
    std::vector<IslandMember> islands;
    std::vector<KnownIsland> knownIslands;
    const kirima_site_module_v1* variableModule = nullptr;
    const kirima_fusion_body* combFusion = nullptr;
    const kirima_fusion_body* knownCombFusion = nullptr;
    const kirima_clock_domain_v2* clockDomain = nullptr;
    const kirima_level_module_v3* levels = nullptr;
    /// Ordinary always @* processes keep their wait-first registration and
    /// re-arm individually. Entries are indexed by the verified process row.
    std::vector<kirima_resume_fn> combinationalBodies;
    /// Verified initial and fork-child callers, indexed by SIR process. Descriptors outlive the
    /// run.
    std::vector<const kirima_model_body*> waitingCallers;
    /// Indexed by SIR process; empty for a body that the VM does not share.
    std::vector<SharedBody> sharedBodies;
    std::vector<sir::SlotId> countedLoopSlots;     ///< By SIR process, or kNone.
    std::vector<sir::ProcessId> checkpointBodies;  ///< Replay their branches during tier checking.
    bool tierCheck = false;
    /// Maximum execution threads for one simulation, including its caller.
    std::uint32_t simThreads = 1;
    bool approximateTwoState = false;
    /// --max-steps: instructions one process may run without waiting; 0 is
    /// no limit. Going over ends the run with zero_time_limit
    /// (SCHEDULER_SPEC.md 16.2).
    std::uint64_t maxSteps = 0;
    /// --max-call-depth: how deep the calls of one process may nest, the
    /// calls of tasks that wait, which the frame chains, and the others,
    /// which run on the C++ stack, together. The call that would go deeper
    /// is not made, and the run ends with resource_limit (SCHEDULER_SPEC.md
    /// 16.2). The driver sizes the stack of the simulation by it
    /// (RUNTIME_ABI.md 5).
    std::uint64_t maxCallDepth = kDefaultCallDepth;
    /// The run-time plusargs, in order, without their leading + (CLI.md 2.4).
    std::vector<std::string> plusargs;
    /// For the waveform (WAVEFORM.md 3, 5): when the run started, which
    /// the driver reads ("YYYY-MM-DD hh:mm:ss UTC"; RUNTIME_ABI.md 9.3.8),
    /// "kirimasim <version>", and --wave, --wave-scope and --wave-glitches.
    std::string date;
    std::string version;
    std::string waveFile;
    std::vector<std::string> waveScopes;
    bool waveGlitches = false;
    /// An embedded model's: its wrapper's hierarchical name, which names its
    /// dump file and the scopes around its top (WAVEFORM.md 8). Empty in a
    /// direct run.
    std::string dumpInstance;
    /// --seed: the default seed of $urandom, $urandom_range and randcase
    /// (SYSTEM_TASKS.md 13.2).
    std::uint64_t seed = 0;
    /// The constraint solver of a build that has one (RANDOMIZE_SPEC.md, the
    /// two-stage boundary): randomize() beyond UNSPECIFIED_BEHAVIOR.md K7's
    /// bound asks it whether partial choices can be completed. Null otherwise.
    solver_adapter::Solver* solver = nullptr;
    DpiImports* dpi = nullptr;
    /// --randomize-fail=error: a randomize() whose constraints cannot be met
    /// ends the process as a run-time error of the design, instead of the
    /// warning kirima-randomize-failed (CLI.md 2.3; UNSPECIFIED_BEHAVIOR.md K5).
    bool randomizeFailError = false;
    /// --bounds-check=warn: report invalid array indices and packed
    /// selections once per source position without changing their values.
    bool boundsCheck = false;
    /// --cond-x: observe marked if/?: conditions and case expressions.
    /// Warnings are once per source position, with an evaluation count;
    /// Error ends the process as a run-time error of the design.
    CondXMode condX = CondXMode::Off;
    /// --init-values: defaults of newly created four-state source variables.
    InitValuesMode initValues = InitValuesMode::X;
    /// --report-pulses: note every pending update removed by inertial delay.
    bool reportPulses = false;
    /// --timing-violations=fail: print timing violations as errors (CLI.md
    /// 2.2); the driver decides the exit code.
    bool timingViolationsFail = false;
    /// Optional zero-initialized row per SIR process, owned by the caller for
    /// the lifetime of the simulation. Forked instances add to their source row.
    std::span<ProcessTierCounts> tierCounts;
};

/// An independently clocked model for a C++ testbench. The verified design
/// and any generated modules in options outlive the model. Use it from one
/// thread at a time. Each instance owns its context and its pending events.
class Model {
public:
    static std::unique_ptr<Model> create(const sir::VerifiedDesign& design, RunResult& result,
                                         const RunOptions& options = {},
                                         std::unique_ptr<kernel::Context> context = {});
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    /// Resolve a public HDL name once. Alias views keep the same backing store.
    [[nodiscard]] std::optional<sir::SlotId> bind(std::string_view name) const;
    /// Whole packed integral element in kernel order (interleaved A/B for four states).
    /// Drive an externally supplied input, then settle with advanceTo(time()).
    bool drive(sir::SlotId id, std::span<const std::uint64_t> words, std::uint32_t element = 0);
    bool read(sir::SlotId id, std::span<std::uint64_t> words, std::uint32_t element = 0) const;
    /// The words of one element of an integral slot for drive and read; 0
    /// for a slot that is not integral.
    [[nodiscard]] std::size_t words(sir::SlotId id) const;
    [[nodiscard]] std::uint64_t time() const;
    /// Inclusive. False if the model ended or the requested time is in the past.
    bool advanceTo(std::uint64_t ticks);
    /// A model embedded in another simulator (SCHEDULER_SPEC.md, "Approved
    /// embedded time slot"): enter(t) opens the time slot at the host's time
    /// t, closing an earlier one, and settle() runs it until nothing is left.
    /// `firstNba`, if set, is called before the first NBA region of that
    /// settle. A model that is entered is not advanced with advanceTo; its
    /// open slot is closed by the next enter or by finish. False if the model
    /// ended or t is in the past. When the design ends in enter or settle, its
    /// held Postponed region and final procedures wait for finish, which the
    /// host's end calls (LIB_EXPORT_SPEC.md 4, rule 10).
    bool enter(std::uint64_t ticks);
    bool settle(kernel::SafePointHook firstNba = {});
    /// Whether the model has an event at a later time than its present,
    /// which an embedded model must not have (LIB_EXPORT_SPEC.md 2).
    [[nodiscard]] bool laterEvents() const;
    /// Stop at the current timestamp and run final procedures exactly once,
    /// also after the design ended in enter or settle.
    RunResult finish();
    [[nodiscard]] const RunResult& result() const;

private:
    struct Impl;
    explicit Model(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

/// Runs the design to its end on the given context. Only a Design that has
/// passed sir::verifyDesign can be run (docs/notes/verified-design.md).
RunResult run(const sir::VerifiedDesign& design, kernel::Context& context,
              const RunOptions& options = {});

}  // namespace kirimasim::vm
