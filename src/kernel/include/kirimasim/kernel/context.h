// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The execution context: the single owner of all simulation state.
//
// Context owns state; VPI has one guarded entry pointer (RUNTIME_ABI 9.6).
// Several Contexts can exist in one process.
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <cstdio>
#include <memory_resource>
#include <string>
#include <utility>

#include "kirimasim/kernel/activation.h"
#include "kirimasim/kernel/counters.h"
#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/dpi_scopes.h"
#include "kirimasim/kernel/dump.h"
#include "kirimasim/kernel/dump_ports.h"
#include "kirimasim/kernel/files.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/job_queues.h"
#include "kirimasim/kernel/managed_event.h"
#include "kirimasim/kernel/model_references.h"
#include "kirimasim/kernel/model_resources.h"
#include "kirimasim/kernel/severity.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/kernel/stack.h"
#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/strength_drivers.h"
#include "kirimasim/kernel/strength_store.h"
#include "kirimasim/kernel/strings.h"
#include "kirimasim/kernel/vpi.h"

namespace kirimasim::kernel {

class Context {
public:
    /// A Context that writes to standard output and standard error, and
    /// whose STDIN reads standard input.
    // kirimasim: banned-ok the default destinations (RUNTIME_ABI.md 9.3.10)
    Context() : Context(OutputDestinations{stdout, stderr}, stdin) {}
    /// A Context that writes where it is told (RUNTIME_ABI.md 9.3.10), and
    /// whose STDIN reads in (nothing for nullptr; SYSTEM_TASKS.md 6.3).
    /// The optional heap allocation source must outlive the Context.
    explicit Context(OutputDestinations to, std::FILE* in = nullptr,
                     std::pmr::memory_resource* heapMemory = std::pmr::new_delete_resource())
        : output_(to), files_(output_, in), strengths_(store_, heapMemory),
          strengthDrivers_(heapMemory), strings_(heapMemory), heap_(heapMemory),
          managedEvents_(heapMemory), activations_(heapMemory, &heap_),
          references_(activations_, heapMemory), modelResources_(heapMemory),
          dump_(output_, store_, &files_),
          portDumps_(output_, store_, strengths_, strengthDrivers_, dump_, files_), vpi_(*this),
          scheduler_(*this, store_, counters_) {
        heap_.setModelRoots(ModelResources::appendHeapRoots, &modelResources_,
                            ModelResources::heapRootsEmpty);
        managedEvents_.setBackend(scheduler_.managedEventBackend());
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    Counters& counters() { return counters_; }
    [[nodiscard]] const Counters& counters() const { return counters_; }
    Vpi& vpi() { return vpi_; }
    DpiScopes& dpiScopes() { return dpiScopes_; }
    Coverage& coverage() { return coverage_; }
    const Coverage& coverage() const { return coverage_; }
    /// What reads the files of $load_coverage_db; null where there are none.
    CoverageFiles* coverageFiles() const { return coverageFiles_; }
    void setCoverageFiles(CoverageFiles* files) { coverageFiles_ = files; }
    Scheduler& scheduler() { return scheduler_; }
    [[nodiscard]] const Scheduler& scheduler() const { return scheduler_; }
    Output& output() { return output_; }
    void setReportPrecision(int precision) { reportPrecision_ = precision; }
    /// When a tier collects at the scheduler's safe points (RUNTIME_ABI.md 6,
    /// "Collection at safe points"; CLI.md 2.2, --collect): when the heap or
    /// the strings are under pressure (the default), or at every safe point
    /// whose roots or stores changed.
    enum class Collection : std::uint8_t { Pressure, EverySafePoint };
    void setCollection(Collection mode) noexcept { collection_ = mode; }
    [[nodiscard]] Collection collection() const noexcept { return collection_; }
    const SeverityReports& reports() const { return reports_; }
    void collectErrorPlaces() { reports_.places.emplace(); }
    void report(kirima_report_kind kind, unsigned fatalLevel, ReportSite site,
                std::string_view message, bool knownErrorOrigin = true);
    /// While an application asks for a value, evaluating it is no part of the
    /// run (VPI_SPEC.md, "Values of expressions"): an error that would end the
    /// run ends the request, and is kept here for its reason. Gives what it
    /// replaces.
    std::string* setRequestError(std::string* kept) noexcept {
        return std::exchange(requestError_, kept);
    }
    [[nodiscard]] bool requested() const noexcept { return requestError_ != nullptr; }
    Files& files() { return files_; }
    Dump& dump() { return dump_; }
    PortDumps& portDumps() { return portDumps_; }
    Store& store() { return store_; }
    StrengthStorage& strengths() { return strengths_; }
    [[nodiscard]] const StrengthStorage& strengths() const { return strengths_; }
    StrengthDrivers& strengthDrivers() { return strengthDrivers_; }
    [[nodiscard]] const StrengthDrivers& strengthDrivers() const { return strengthDrivers_; }
    Heap& heap() { return heap_; }
    [[nodiscard]] const Heap& heap() const { return heap_; }
    ManagedEvents& managedEvents() { return managedEvents_; }
    [[nodiscard]] const ManagedEvents& managedEvents() const { return managedEvents_; }
    ModelReferences& references() { return references_; }
    ActivationStore& activations() { return activations_; }
    [[nodiscard]] const ActivationStore& activations() const { return activations_; }
    Strings& strings() { return strings_; }
    [[nodiscard]] const Strings& strings() const { return strings_; }
    [[nodiscard]] const Store& store() const { return store_; }
    /// The seed of $random with no argument: one for the whole simulation,
    /// starting at 0 (SYSTEM_TASKS.md 12.3).
    std::int32_t& randomSeed() { return randomSeed_; }
    /// The queues of $q_initialize and its like (SYSTEM_TASKS.md 17).
    JobQueues& jobQueues() { return jobQueues_; }
    /// The stack of the thread running the design, which the tier reads
    /// when the run starts; each call of the design checks what is left
    /// (RUNTIME_ABI.md 5).
    ModelResources& modelResources() noexcept { return modelResources_; }
    // Installed only while a generated caller is on this Context's stack.
    struct WaitingTaskDispatch {
        void* frame = nullptr;
        kirima_status (*call)(void*, uint32_t, uint32_t, const kirima_w4*,
                              uint32_t) noexcept = nullptr;
    };
    WaitingTaskDispatch waitingTask;
    /// Queues the report of a violation that generated code has found.
    struct ViolationDispatch {
        void* frame = nullptr;
        kirima_status (*call)(void*, uint32_t process, uint32_t site) noexcept = nullptr;
    };
    ViolationDispatch violation;
    StackRange& stack() { return stack_; }

private:
    friend class Scheduler;
    SeverityReports reports_;
    int reportPrecision_ = -9;
    std::string* requestError_ = nullptr;
    Collection collection_ = Collection::Pressure;
    Counters counters_;
    Output output_;
    Files files_;  ///< After output_, which it writes to.
    Store store_;
    StrengthStorage strengths_;
    StrengthDrivers strengthDrivers_;
    Strings strings_;
    Heap heap_;
    ManagedEvents managedEvents_;
    ActivationStore activations_;
    ModelReferences references_;
    ModelResources modelResources_;
    Dump dump_;  ///< After output_ and store_, which it reads and writes.
    PortDumps portDumps_;
    Vpi vpi_;
    DpiScopes dpiScopes_;
    Scheduler scheduler_;
    std::int32_t randomSeed_ = 0;
    JobQueues jobQueues_;
    StackRange stack_;
    Coverage coverage_;
    CoverageFiles* coverageFiles_ = nullptr;
};

/// The C handle of a context (abi.h), and back.
inline kirima_context* toC(Context& c) { return reinterpret_cast<kirima_context*>(&c); }
inline Context& fromC(kirima_context* c) { return *reinterpret_cast<Context*>(c); }

}  // namespace kirimasim::kernel
