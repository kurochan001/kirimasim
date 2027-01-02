// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The scheduler: time slots with the 17 regions of IEEE 1800-2023 4.4, the
// reference algorithm of 4.5, waits and wake-ups, NBAs, named events, and
// the reasons a simulation ends (SCHEDULER_SPEC.md 1 to 9, 13 and 16).
//
// Every execution tier registers its processes in the same form: a resume
// function and a frame (RUNTIME_ABI.md 4.3). The kernel cannot tell an
// interpreted process from a compiled one.
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <memory_resource>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/activation.h"
#include "kirimasim/kernel/counters.h"
#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/id.h"
#include "kirimasim/kernel/managed_event.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/nba.h"
#include "kirimasim/kernel/property_engine.h"
#include "kirimasim/kernel/severity.h"
#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/strength_drivers.h"
#include "kirimasim/kernel/strength_store.h"
#include "kirimasim/kernel/timing_check.h"
#include "kirimasim/kernel/urandom.h"

namespace kirimasim::kernel {

class Context;

/// Why a simulation ended (SCHEDULER_SPEC.md 16.2, CLI.md 5).
enum class EndReason : std::uint8_t {
    Finish,
    Quiescent,
    Stop,
    Fatal,
    TimeLimit,
    ZeroTimeLimit,
    Interrupted,
    Error,
    Internal,
    ResourceLimit,
    WallTimeLimit,  // Append reasons so that existing request_end numbers stay.
};

/// The name used in messages and in --stats=json: finish, quiescent, ...
const char* endReasonName(EndReason r);

/// CLI.md 2.2: $stop ends normally, continues, or ends with a failing code.
enum class StopAction : std::uint8_t { Finish, Ignore, Error, Suspend };

/// Who says how a run goes on that $stop has suspended (--stop=suspend).
class StopDialogue {
public:
    virtual ~StopDialogue() = default;
    /// Returns when the run is to go on (true) or to end (false).
    virtual bool resumes() = 0;
};

/// The 17 regions of a time slot, in order (SCHEDULER_SPEC.md 2.1).
enum class Region : std::uint8_t {
    Preponed,
    PreActive,
    Active,
    Inactive,
    PreNba,
    Nba,
    PostNba,
    PreObserved,
    Observed,
    PostObserved,
    Reactive,
    ReInactive,
    PreReNba,
    ReNba,
    PostReNba,
    PrePostponed,
    Postponed,
};
inline constexpr int kNumRegions = 17;

/// Borrowed bytes are consumed synchronously at the observation point.
enum class RaceKind : std::uint8_t { Wake, Slot, Callback, Output, ErrorOutput, End };
struct RaceSite {
    std::uint32_t file = 0, line = 0, column = 0;
};
struct RaceEvent {
    RaceKind kind;
    std::uint64_t time;
    std::uint32_t body, subject, element;
    RaceSite site;
    std::span<const std::byte> bytes;
};
struct RaceHook {
    void (*event)(void*, const RaceEvent&) noexcept = nullptr;
    void* frame = nullptr;
};

/// The region's name in counters: active, re_inactive, pre_postponed, ...
const char* regionName(Region r);

/// The set of regions a thread runs in (SCHEDULER_SPEC.md 9.5).
enum class Group : std::uint8_t { Active, Reactive };

/// The tier's root publication/collection callback. It runs only after
/// an outer region has drained, outside process and guard callbacks.
struct SafePointHook {
    void (*fn)(void*) noexcept = nullptr;
    void* frame = nullptr;
};
/// The ModulePath kinds are the outcomes of a pulse at a module path output
/// (P6 M2, UNSPECIFIED_BEHAVIOR.md O15); their ids are origins.
enum class PulseKind : std::uint8_t {
    Drive,
    StrengthDrive,
    StrengthEdge,
    ModulePathRejected,
    ModulePathCancelled,
    ModulePathFiltered,
    ModulePathShown,
};
/// A successful inertial cancellation, reported synchronously after mutation.
/// IDs belong to the corresponding delayed-driver, origin or edge table.
/// The observer must not throw, reenter or mutate this scheduler or its Context.
struct PulseHook {
    void (*fn)(void*, PulseKind, std::uint32_t, std::uint64_t) noexcept = nullptr;
    void* frame = nullptr;
};
/// Select the value representation before any member of a dirty batch runs.
struct IslandStateHook {
    bool (*known)(void*, std::uint32_t) noexcept = nullptr;
    void* frame = nullptr;
};
using PendingValueVisitor = bool (*)(void*, SlotId, std::span<const std::uint64_t>) noexcept;

/// Edge of an event-control item (VALUE_SEMANTICS.md 4.3).
enum class Edge : std::uint8_t { Any, Pos, Neg, Both };

/// What a resume function reports when it returns (RUNTIME_ABI.md 4.3).
enum class Status : std::uint8_t {
    Waiting,  ///< It registered a wait and will be resumed later.
    Done,     ///< It ran to its end.
    Killed,   ///< It ended by kill or disable.
    Error,    ///< It failed; the message was given with Scheduler::fail.
    Stop,     ///< It saw the request to end and stopped.
};

struct ProcessTag;
using ProcessId = Id<ProcessTag>;
struct ProgramTag;
using ProgramId = Id<ProgramTag>;

/// The handle an element of an event slot holds for event e: its number
/// plus 1, 0 being null (SIR_SPEC.md 3.2.1); and the event of a handle that
/// is not 0. Every reader and writer of event slots goes through these.
constexpr std::uint64_t eventHandle(EventId e) { return std::uint64_t{e.index()} + 1; }
constexpr EventId eventOfHandle(std::uint64_t h) {
    return EventId{static_cast<std::uint32_t>(h - 1)};
}

/// Runs a process from where it waited until its next wait or its end. All
/// three callback types are the C forms of abi.h, so every tier registers
/// the same way (RUNTIME_ABI.md 1, 4.3); toC() and fromC() in context.h
/// convert the context.
using ResumeFn = kirima_resume_fn;
/// The iff condition of an event-control item, read when the item's event
/// occurs (9.4.2.3). Nonzero is true.
using GuardFn = kirima_guard_fn;
/// Evaluates a monitored expression into `out` (laid out like a slot
/// element of the monitor's domain and width).
using EvalFn = kirima_eval_fn;
/// The call of a deferred assertion, run or dropped (SCHEDULER_SPEC.md
/// 15.2).
using DeferredFn = kirima_deferred_fn;

/// A part of a slot: elements [firstElem, firstElem + numElems) (numElems
/// 0: all) and bits [lsb, lsb + width) of each (width 0: all).
struct SlotPart {
    SlotId slot{0};
    std::uint32_t firstElem = 0;
    std::uint32_t numElems = 0;
    std::uint32_t lsb = 0;
    std::uint32_t width = 0;
};

/// The files a descriptor named when it was read. Each file is kept with
/// the serial of its opening, so that one closed since, or opened again
/// under the same number, is left out (SYSTEM_TASKS.md 6.2).
struct FileTargets {
    bool out = false;  ///< Standard output: bit 0 of an mcd, or STDOUT.
    bool err = false;  ///< Standard error: STDERR.
    std::vector<std::pair<std::uint32_t, std::uint64_t>> files;  ///< (row, serial)
    /// Some of the descriptor named no open file: x or z bits, an fd that
    /// is not open, or a bit of an mcd whose file is not open.
    bool notOpen = false;
};

/// One item of an event control on a fixed slot part: a subscription
/// (SCHEDULER_SPEC.md 9.5). The edge is judged on the part's lowest bit.
struct WaitItem {
    SlotPart part;
    Edge edge = Edge::Any;
    GuardFn guard = nullptr;
    void* guardFrame = nullptr;
    /// With Edge::Any: x and z of the part read as 0, and only a change of
    /// what is read counts.
    bool twoState = false;
};

/// Range of immutable, unguarded slot triggers owned by one scheduler.
struct PreparedWait {
    std::uint32_t first = UINT32_MAX;
    std::uint32_t count = 0;
};

/// A verified static evaluator writes one slot element in the target's domain.
struct ClockingExpression {
    bool (*read)(void*, std::uint32_t, std::span<std::uint64_t>) noexcept;
    void* user;
    std::uint32_t id;
    std::uint32_t count;
};

/// A clocking input (the approved one-step contract and the P5.4 clocking
/// amendment). Without a skew the source is sampled before each time slot
/// (#1step); a skew of 0 samples it when the event is published, and one
/// of d ticks gives its value at the end of the latest time step at or
/// before d ticks before the event. Publication precedes delivery of the
/// named event.
struct ClockingInput {
    SlotBits source;
    SlotBits target;
    std::optional<std::uint64_t> skew;
    std::optional<ClockingExpression> expression = {};
};
/// A clocking output: the variable that synchronous drives update in the
/// Re-NBA region of the maturing event's time step plus the skew in ticks.
struct ClockingOutput {
    SlotBits target;
    std::uint64_t skew = 0;
};
/// An integral covergroup input bound at construction. A cell belongs to
/// the embedded group receiver retained by the model.
struct CoverageRead {
    std::variant<W4, SlotId, ObjectCell> storage;
    std::uint32_t width = 1;
    bool isSigned = false;
};
struct ClockedCoverageItem {
    CoverageRead guard, subject;
    /// A value bin or an illegal bin, with its `iff` guard if it has one.
    struct Bin {
        std::string name;  ///< Only for an illegal bin.
        std::vector<CoverageRange> ranges;
        std::optional<CoverageRead> guard;
    };
    std::vector<Bin> bins, illegal;
    /// The guards of the bins the kernel matches (CoverageItem::guards).
    std::vector<CoverageRead> guards;
    ReportSite site{};
};
/// Module-scope property predicates read Preponed snapshots. The optional
/// disable predicate (index predicates) instead reads current storage.
struct PropertyBinding {
    /// A clock: each posedge of a whole one-bit slot, or, when `event` is
    /// given, each trigger of that event (kNone for one that never occurs).
    struct Clock {
        SlotId slot{0};
        std::optional<EventId> event{};
    };
    /// Attempts begin at the ticks of the first one, the leading clock
    /// (16.16.1). The program names the others by their place (16.13).
    std::vector<Clock> clocks;
    /// The functions that read the next tick of the global clock (16.9.4). A
    /// step of the property waits for it, and reads what the first slot of
    /// each pair had at its own clock event in the second one.
    struct Future {
        EventId tick;  ///< kNone for one that never occurs.
        std::vector<std::pair<SlotId, SlotId>> kept;
    };
    std::optional<Future> future;
    std::vector<SlotId> disableInputs, sampledInputs;
    std::uint32_t predicates = 0;
    /// The property or, with `matches`, the sequence of `cover sequence`.
    std::vector<PropertyNode> program;
    bool matches = false, disable = false, passAction = false, failAction = false;
    /// Attempts begin with the instances a procedure queues, not at each
    /// clock event (16.14.6).
    bool queued = false;
    /// Attempts begin with the processes that wait in an `expect` (16.17).
    bool expect = false;
    /// An event triggered in Observed at each match: the end points of a
    /// sequence for procedures (9.4.2.4, 16.13.6).
    std::optional<EventId> matchEvent{};
    std::uint32_t site = UINT32_MAX;  ///< Its assertion site, or none.
    std::string name;                 ///< For diagnostics and the coverage file.
    /// A cover statement (16.14.3), with the source table index, line and
    /// column of the statement for the coverage file.
    bool cover = false;
    std::array<std::uint32_t, 3> source{};
    void* frame = nullptr;
    bool (*test)(void*, std::uint32_t) = nullptr;
    /// With the valuation the attempt began with, or none.
    void (*action)(void*, bool, std::span<const std::uint64_t>) = nullptr;
    /// With local variables (16.10): the 64-bit chunks of each, and the
    /// predicates and assignment items under a valuation of them.
    std::vector<std::uint32_t> localChunks;
    PropertyEngine::TestIn testIn = nullptr;
    PropertyEngine::Apply apply = nullptr;
    /// A subroutine call of a match item, run in the Reactive region with
    /// the valuation of its end point (16.11).
    void (*call)(void*, std::uint32_t, std::span<const std::uint64_t>) = nullptr;
};
/// The active free variables of one checker instance and its assume set
/// (17.7.2; ASSERTION_COVERAGE_SPEC, "Checkers").
struct FreeSetBinding {
    /// A singular element of an integral slot.
    struct Variable {
        SlotId slot{0};
        std::uint32_t elem = 0;
    };
    std::vector<Variable> variables;
    /// The assumptions of the set, as addProperty numbers them.
    std::vector<std::uint32_t> assumptions;
    /// The generator of the instance (SYSTEM_TASKS.md 13.2).
    Rng* random = nullptr;
};
/// A site of the assertion control tasks (20.11; ASSERTION_COVERAGE_SPEC,
/// "Assertion control"), as SIR gives it.
struct AssertionSite {
    std::uint32_t type = 0;            ///< 1, 2, 4, 8, 16, 32, 64 or 128 (Table 20-6).
    std::uint32_t directive = 0;       ///< 1, 2 or 4 (Table 20-7); 0 for a violation report
                                       ///< or an expect.
    std::uint32_t scope = UINT32_MAX;  ///< A row of the dump table, or none.
};
/// A row of the dump table as the selection of sites by levels reads it.
struct AssertionScope {
    std::uint32_t parent = UINT32_MAX;
    bool module = false;  ///< A module instance: one more level (WAVEFORM.md 4).
};
/// An item of the list of an assertion control task.
struct AssertionTarget {
    bool site = false;  ///< A site, or else a row of the dump table.
    std::uint32_t id = 0;
};
/// The state of a site, as $assert.site returns it (SIR_SPEC.md 5.12).
inline constexpr std::uint8_t kSiteOn = 1, kSitePass = 2, kSiteVacuousPass = 4, kSiteFail = 8,
                              kSiteLocked = 16, kSiteEnded = 32, kSiteDefault = 15;
/// A control of assertions: those of $assertcontrol (Table 20-5), and the two
/// that only VPI has (39.5).
enum class AssertionControl : std::uint8_t {
    None,
    Lock,
    Unlock,
    On,
    Off,
    Kill,
    PassOn,
    PassOff,
    FailOn,
    FailOff,
    NonvacuousOn,
    VacuousOff,
    Reset,  ///< Back to the first state, without the attempts in progress.
    End,    ///< Off, and no control has an effect any more.
};
/// What happens to an assertion or, without a site, to all of them, as VPI
/// tells it (39.4; VPI_SPEC.md, "Callbacks and controls of assertions").
struct AssertionEvent {
    enum class Kind : std::uint8_t {
        Start,
        Success,
        VacuousSuccess,
        Disabled,
        Failure,
        StepSuccess,
        StepFailure,
        Kill,
        Control,
    };
    Kind kind = Kind::Control;
    AssertionControl control{};
    std::uint32_t site = UINT32_MAX;
    std::uint64_t time = 0, start = 0;  ///< Of the event, and of the attempt.
    /// The predicates that matched; after a failure, at last the one that did not.
    std::vector<std::uint32_t> predicates{};
    std::uint32_t from = 0, to = 0;  ///< The states of a step.
};
using AssertionWatcher = void (*)(void*, const AssertionEvent&);
/// What VPI wants to know of a site, and whether its events have points.
inline constexpr std::uint8_t kWatchEvents = 1, kWatchFailures = 2, kWatchSteps = 4,
                              kWatchCoverage = 8;
struct PropertyCounts {
    std::uint64_t attempts = 0, successes = 0, vacuous = 0, failures = 0, disabled = 0;
    /// Attempts still open when the property was removed at teardown.
    std::uint64_t pendingAtRemoval = 0;
    /// The most distinct residuals of its live attempts after one event.
    std::uint64_t residualsPeak = 0;
};
/// The counts of a concurrent cover statement (16.14.3; ASSERTION_COVERAGE_SPEC,
/// "Results of P5.5"): `sequence` for `cover sequence`, whose successes are
/// its matches.
struct CoverResult {
    std::string_view name;
    std::array<std::uint32_t, 3> source{};
    bool sequence = false;
    PropertyCounts counts;
};
/// A frame-free condition evaluated at a matching signal change.
struct ClockingCondition {
    std::uint32_t id;
    ModulePathEvaluator evaluator;
};
struct ClockingTrigger {
    WaitItem clock;
    std::optional<ClockingCondition> condition = {};
};
struct SampleTrigger {
    SampleTrigger() = default;
    SampleTrigger(WaitItem item, std::vector<std::uint32_t> guards = {})
        : clock(item), conditions(std::move(guards)) {}
    explicit SampleTrigger(EventId event) : clock(event) {}

    /// A static signal change or publication of a clocking block (14.10).
    std::variant<WaitItem, EventId> clock;
    /// Static conditions read when the event occurs, with no waiting activation.
    std::vector<std::uint32_t> conditions = {};
};
struct SampleHistory : SampleTrigger {
    SampleHistory() = default;
    SampleHistory(WaitItem item, SlotId prev) : SampleTrigger(item), previous(prev) {}
    SlotId previous;
    /// The samples of the clock events before `previous`, newest first; each
    /// qualifying edge shifts them by one (`$past(e, n)`, 16.9.3).
    std::vector<SlotId> earlier = {};
    ModulePathEvaluator evaluator = {};
    std::vector<SampleTrigger> alternatives = {};

    template <class Predicate> bool anyTrigger(Predicate test) const {
        if (test(*this)) return true;
        for (const auto& term : alternatives)
            if (test(term)) return true;
        return false;
    }
    template <class Action> void eachSource(Action apply) const {
        apply(clock);
        for (const auto& term : alternatives)
            apply(term.clock);
    }
    template <class Predicate> bool anySlot(Predicate test) const {
        return anyTrigger([&](const SampleTrigger& term) {
            const auto* item = std::get_if<WaitItem>(&term.clock);
            return item && test(item->part.slot);
        });
    }
    bool watches(SlotId id) const {
        return anySlot([&](SlotId slot) { return slot == id; });
    }
    bool holds(SlotId id) const {
        return id == previous || std::ranges::find(earlier, id) != earlier.end();
    }
};
enum class ClockingError : std::uint8_t { None, Invalid, ResourceLimit };

/// A named-event item in the same event control as slots or watches.
struct NamedWaitItem {
    EventId event{0};
    GuardFn guard = nullptr;
    void* guardFrame = nullptr;
    bool flushPoint = true;
};
struct NamedValueWaitItem {
    EventValue value;
    GuardFn guard = nullptr;
    void* guardFrame = nullptr;
    bool flushPoint = true;
};

/// Automatic storage owned and observed by one expression monitor.
struct ActivationReadSpec {
    /// Capture executed reads only from these owned lexical extents.
    /// Supplying a binding pins its entire scope, not just that field.
    std::vector<ActivationBinding> bindings;
    /// Static implicit sensitivity; never replaced by executed reads.
    std::vector<ActivationPart> parts;
    bool capture = false;
    [[nodiscard]] bool enabled() const { return capture || !bindings.empty() || !parts.empty(); }
};

/// A verified static container variable, with whole-value sensitivity.
struct ImplicitContainerBinding {
    SlotId slot{0};
    HeapTypeId type;
};

/// An expression watch or typed implicit observer (SCHEDULER_SPEC.md 9.5).
struct MonitorSpec {
    std::vector<SlotPart> slots;
    std::vector<EventId> events;
    std::vector<EventValue> eventValues;
    bool captureEvents = false;
    EvalFn eval = nullptr;
    void* frame = nullptr;
    Domain domain = Domain::Four;  ///< Two, Four or Real.
    std::uint32_t width = 1;
    Edge edge = Edge::Any;   ///< For an event control.
    bool untilTrue = false;  ///< `wait (expr)`: wake when the value is true.
    /// An event control item's iff, read when the item's event occurs
    /// (9.4.2.3); null for none.
    GuardFn guard = nullptr;
    void* guardFrame = nullptr;
    bool heap = false;  ///< Capture the expression's typed heap reads on each evaluation.
    HeapResult<bool> (*heapReadFilter)(const void*, HeapRoot) noexcept = nullptr;
    const void* heapReadFrame = nullptr;
    ActivationReadSpec activation;
    bool stringValue = false;  ///< The expression's Handle words are typed strings.
    /// Static whole-variable sensitivity. No eval callback or executed reads.
    std::optional<ImplicitContainerBinding> implicitContainer;
};

/// Ordered event items sharing one independent countdown. These descriptors
/// create no language process and never suspend their issuing process.
using NbaEventItem = std::variant<WaitItem, NamedValueWaitItem, MonitorSpec>;

/// Typed heap reads of a display monitor are captured only while its body
/// actually runs in Postponed, without an extra expression evaluation.
struct DisplayReadSpec {
    bool heap = false;
    HeapResult<bool> (*filter)(const void*, HeapRoot) noexcept = nullptr;
    const void* frame = nullptr;
    bool strength = false;
};

/// The levels of a procedural continuous assignment; force is above
/// assign (SCHEDULER_SPEC.md 14).
enum class Hold : std::uint8_t { Assign, Force };

/// Limits of a run (CLI.md 2.2, 2.6, 2.7). 0 means no limit for the counts.
struct Limits {
    std::uint64_t maxTime = UINT64_MAX;
    std::uint64_t maxZeroDelay = 0;   ///< Moves into Active or Reactive per time slot.
    std::uint64_t maxSlotEvents = 0;  ///< Events run per time slot, in any region.
    std::uint64_t maxSccIter = 0;
    std::uint64_t maxProcs = 1000000;  ///< Unfinished children made at run time (CLI.md 2.7).
};

/// The scheduler of one Context.
/// One owned-by-copy bit of a delayed driver's complete output state.
/// The target is a scalar two-state bit, separate from the primary value.
struct DelayedSideUpdate {
    SlotBits at;
    bool value = false;
};

/// One field of a value that a driver writes whole after its delay: the
/// place, and where its words begin in the value.
struct DelayedField {
    SlotBits at;
    std::uint32_t offset = 0;
    bool operator==(const DelayedField& o) const noexcept {
        return at.slot == o.at.slot && at.elem == o.at.elem && at.lsb == o.at.lsb &&
               at.width == o.at.width && offset == o.offset;
    }
};

class Scheduler {
public:
    Scheduler(Context& ctx, Store& store, Counters& counters);
    ~Scheduler();

    std::optional<std::uint32_t> addProperty(PropertyBinding);
    void removeProperty(std::uint32_t);
    /// After its assumptions. False for a set that is not well formed.
    [[nodiscard]] bool addFreeSet(FreeSetBinding);
    [[nodiscard]] std::uint64_t pendingPropertyAttempts() const;
    /// The cover statements bound so far, ordered by name, then source.
    [[nodiscard]] std::vector<CoverResult> coverResults() const;
    ClockingError addClockingBlock(WaitItem clock, EventId event,
                                   std::span<const ClockingInput> inputs,
                                   std::span<const ClockingOutput> outputs = {},
                                   std::optional<ClockingCondition> condition = {}) noexcept;
    /// One publication per matching change, including when several terms
    /// of the same event match. The scheduler owns the registered terms.
    ClockingError addClockingBlock(std::span<const ClockingTrigger> triggers, EventId event,
                                   std::span<const ClockingInput> inputs,
                                   std::span<const ClockingOutput> outputs = {}) noexcept;
    /// A synchronous drive of output `output` of block `block` (in the order
    /// of registration): `value` gives `width` bits for the output's bits
    /// from `position` on, and `cycles` is its cycle count (SCHEDULER_SPEC,
    /// "Approved clocking blocks (2026-12-05)"). Bits past the output are
    /// dropped. Returns Invalid for an unknown block or output.
    ClockingError driveClocking(std::uint32_t block, std::uint32_t output, std::uint32_t position,
                                std::uint32_t width, std::span<const W4> value,
                                std::uint64_t cycles) noexcept;

    void detachSampleConditions(void* owner) noexcept;
    ClockingError addSampledInput(SlotBits source, SlotId current,
                                  std::span<const std::uint64_t> initial,
                                  std::optional<SampleHistory> history, bool wholeArray = false,
                                  bool snapshotContainer = false) noexcept;

    /// Internal VPI work is not a user process or fork child.
    void vpiSchedule(Region, std::uint32_t id, std::uint64_t generation, std::uint64_t delay);
    /// Query the live scheduler queues, including the current time only
    /// while work before read-only synchronization remains (37.81).
    struct QueuedTime {
        std::uint64_t ticks;
        std::uint32_t callback;
    };
    [[nodiscard]] std::vector<QueuedTime> queuedTimes() const;
    /// A scheduled VPI event was canceled: the next advance removes the
    /// events that are no longer live before it chooses the next time.
    void vpiCanceled() noexcept { vpiStale_ = true; }
    void observeVpiContainers();
    void forceFromVpi(SlotBits, const std::uint64_t* value, bool release);
    bool vpiCallbackPoint(Region, bool cleanup = false);
    [[nodiscard]] Region executingRegion() const noexcept { return executingRegion_; }
    struct IslandStateCounts {
        std::uint64_t two = 0, four = 0;
    };
    void recordIslandStates() {
        islandStates_.resize(registeredIslands_.size());
        reportIslandStates_ = true;
    }
    std::span<const IslandStateCounts> islandStates() const noexcept { return islandStates_; }
    /// SCHEDULER_SPEC 11. The exploration RNG belongs only to this run.
    void setRaceHook(RaceHook hook) noexcept { raceHook_ = hook; }
    [[nodiscard]] bool tracingRace() const noexcept { return raceHook_.event != nullptr; }
    void nameRaceProcess(ProcessId p, std::uint32_t body) {
        processes_[p.index()].sourceBody = body;
    }
    void setRaceWaitSite(ProcessId p, RaceSite site) { processes_[p.index()].raceWaitSite = site; }
    void watchRaceSlot(SlotId id, std::uint32_t source);
    void raceEvent(RaceKind kind, std::uint32_t subject, std::uint32_t element,
                   std::span<const std::byte> bytes = {}, RaceSite site = {}) const noexcept;
    void setRaceOrder(std::uint64_t seed, bool reorderNba) noexcept {
        raceOrder_ = Rng{seed};
        raceNba_ = reorderNba;
    }
    void setLimits(const Limits& l) { limits_ = l; }
    SafePointHook setSafePointHook(SafePointHook hook) noexcept;
    [[nodiscard]] bool usingKnownIsland(std::uint32_t id) const noexcept {
        return runningKnownIsland_ == id;
    }
    IslandStateHook setIslandStateHook(IslandStateHook hook) noexcept;
    PulseHook setPulseHook(PulseHook hook) noexcept;
    /// Typed interpretation belongs to the tier. The visitor sees only
    /// owned values: NBA snapshots, pending drivers and held storage.
    bool visitPendingValues(PendingValueVisitor visitor, void* frame) const noexcept;
    /// The same for the handles that updates of properties hold: the field, one
    /// of a string or an object, and its value.
    bool visitPendingHandles(bool (*visitor)(void*, ObjectFieldId, W4) noexcept,
                             void* frame) const noexcept;
    /// Tiers call after publishing a heap mutation, before the next SIR
    /// instruction. Native callbacks also drain at their return/wait boundary.
    /// During a monitor/guard walk, notices wait in the shared change queue.
    void flushHeapChanges() noexcept;
    /// Observable automatic writes flush notices at the same instruction
    /// boundary as heap writes. No callback runs inside the store's hook.
    ActivationError writeActivation(const ActivationBinding& binding, std::uint32_t element,
                                    std::span<const W4> value, std::uint32_t lsb = 0,
                                    std::uint32_t width = 0) noexcept;
    [[nodiscard]] bool heapMonitorLimited() const noexcept { return heapMonitorLimited_; }
    [[nodiscard]] ProcessId failedHeapMonitorProcess() const noexcept {
        return heapMonitorProcess_;
    }
    /// Starts the optional wall-clock budget, excluding front-end work.
    void setWallTimeLimit(std::uint64_t seconds, std::chrono::steady_clock::time_point start) {
        wallTimeLimit_ = seconds;
        wallStarted_ = start;
    }
    /// `dialogue` is asked at each $stop of StopAction::Suspend.
    void setStopAction(StopAction action, StopDialogue* dialogue = nullptr) {
        stopAction_ = action;
        stopDialogue_ = dialogue;
    }
    /// A $stop(2) that continued still requests statistics at the eventual end.
    [[nodiscard]] bool ignoredStopStatistics() const { return ignoredStopStatistics_; }
    /// The flag that the driver's SIGINT handler sets (CLAUDE.md,
    /// RUNTIME_ABI.md 4.4); nothing when no handler is installed.
    void setInterruptFlag(const volatile std::sig_atomic_t* flag) { interruptFlag_ = flag; }
    /// Takes SIGINT or an expired wall-clock budget at a safe point
    /// (SCHEDULER_SPEC.md 16.2). Taken once so final procedures can complete.
    bool takeInterrupt() {
        if (interruptTaken_) return false;
        if (interruptFlag_ != nullptr && *interruptFlag_ != 0) {
            interruptTaken_ = true;
            requestEnd(EndReason::Interrupted, 1);
            return true;
        }
        if (wallTimeLimit_ != 0 && !runningFinal_) return takeWallTimeLimit();
        return false;
    }

    /// Registers a process; it does not run until start() is called. It
    /// may get the place of a released process (SCHEDULER_SPEC.md 10.8).
    ProcessId addProcess(ResumeFn fn, void* frame, Group group);
    /// A static island is one schedulable process. Its members retain separate
    /// wait generations, source frames and NBA origins. Level is the verified
    /// dependency level; edge-triggered peers retain wait-registration order.
    ProcessId addIslandMember(ResumeFn fn, void* frame, std::uint32_t island, std::uint32_t level,
                              bool clocked, bool continuous, std::uint32_t component = UINT32_MAX);
    void nameIterationSlot(SlotId slot, std::string name);
    /// An acyclic generated body with one scalar output. Reads include
    /// trigger slots and use physical rather than logical storage IDs.
    struct IndependentMember {
        ProcessId process;
        SlotId output;
        std::vector<SlotId> reads;
        ResumeFn native;
        ResumeFn known;
        bool nba;
        // Cost estimate for worker sizing only. Never affects logical counts.
        std::uint32_t instructions = 1;
    };
    void bindParallel(std::uint32_t threads, std::vector<IndependentMember> members,
                      bool (*ready)(void*), void* host) noexcept;
    /// The simulation thread consumes an already evaluated body at its
    /// ordinary resume point. False leaves the original path untouched.
    bool commitParallel(ProcessId id, ResumeFn body);
    [[nodiscard]] bool parallelPending() const noexcept { return parallelPending_; }
    /// Physical activity for diagnostics, outside the logical event counters.
    struct ParallelActivity {
        std::uint64_t dispatches = 0, workerEvaluations = 0, committed = 0, discarded = 0;
        std::uint64_t fusedCommitted = 0;
        std::uint64_t searches = 0, skippedBatches = 0, certifiedPairs = 0;
        std::uint64_t workerStarts = 0, largestGroup = 0;
    };
    [[nodiscard]] const ParallelActivity& parallelActivity() const { return parallelActivity_; }
    struct CombMember {
        ProcessId process;
        SlotId output;
        ResumeFn evaluate;
        std::uint32_t row;
        std::size_t writeSites;
        bool observed = false;
    };
    /// A verified acyclic group with one scalar output per member. Existing
    /// wait registration and the ordinary queue remain the fallback.
    void bindCombGroup(std::vector<CombMember> members, bool (*ready)(void*), void* host,
                       const kirima_fusion_body* fusion, const kirima_fusion_body* known);
    /// Complete islands whose clocked members issue only immediate integral NBAs.
    void bindClockedRuns(std::span<const std::uint32_t> islands);
    struct ClockMember {
        ProcessId process;
        std::uint32_t row;
        SlotId input, output;
        std::uint32_t width;
        std::uint64_t observationGeneration = 0;
    };
    /// A prefix issues one NBA per member. The rest form one fan-out chain.
    void bindClockDomain(std::vector<ClockMember> members, std::uint32_t clocked,
                         std::uint32_t producer, const kirima_clock_domain_v2* entry, bool check,
                         bool (*ready)(void*), void* host);
    struct FusionCounts {
        std::uint64_t calls = 0, members = 0, writes = 0, heapPushes = 0, heapPops = 0;
        std::uint64_t nbaRuns = 0;
        std::uint64_t schedulingFallbacks = 0, observerFallbacks = 0;
        bool clockDomain = false;
        std::uint64_t edgeSlots = 0, singleEntrySlots = 0, edgeEvals = 0, singleEntryEvals = 0;
        std::uint64_t unsupportedFallbacks = 0, capacityFallbacks = 0;
    };
    // Called only by the VM's reference write observer in tier-check.
    void checkFusionHit(std::uint32_t point, std::span<const std::uint64_t> states = {});
    void checkFusionWrite(SlotBits target, const std::uint64_t* value);
    void enableFusionReport() { reportFusion_ = true; }
    /// The level functions of a generated module (service 24), whose table
    /// outlives the run. `rows` gives the process of each SIR process, or
    /// kNone. Tables that disagree with an island's processes and waits leave
    /// that island on the ordinary path.
    void bindLevels(const kirima_level_module_v3& module, std::vector<ProcessId> rows,
                    bool (*ready)(void*), void* host, bool run);
    /// Whether every island's tables agree with its processes and waits.
    [[nodiscard]] bool levelsAgree();
    /// Counts the evaluations of each process inside a fused or level
    /// function, for --report-tier. Called once all processes are registered.
    void enableFusedEvals() { fusedEvals_.assign(processes_.size(), 0); }
    [[nodiscard]] std::uint64_t fusedEvals(ProcessId p) const {
        return p.index() < fusedEvals_.size() ? fusedEvals_[p.index()] : 0;
    }
    struct FusionRegion {
        std::uint32_t island;
        std::uint64_t mask;  ///< Zero for a clocked region with no combinational ranks.
        FusionCounts counts;
    };
    [[nodiscard]] std::span<const FusionRegion> fusionRegions() const { return fusionRegions_; }
    [[nodiscard]] std::uint32_t fusionRegion() const {
        return fusionRegions_.empty() ? UINT32_MAX : fusionRegions_.front().island;
    }
    [[nodiscard]] FusionCounts fusionCounts() const {
        return fusionRegions_.empty() ? FusionCounts{} : fusionRegions_.front().counts;
    }
    /// Registers synthetic net resolution. Startup is Active; subsequent
    /// input changes wake it in the changing evaluation set (24.3.2).
    /// On allocation failure, returns kNone and requests ResourceLimit.
    ProcessId addNetResolver(ResumeFn fn, void* frame) noexcept;
    /// Program execution and lifetime (24.3, 24.3.1, 24.7). Register every
    /// initial before run(); programs with no initials do not cause finish.
    ProgramId addProgram();
    ProcessId addProgramInitial(ResumeFn fn, void* frame, ProgramId program);
    /// A fork child inherits its caller's group and program-initial origin.
    /// At the live-child limit, returns kNone and requests ResourceLimit
    /// before registering the rejected child (CLI.md 2.7).
    ProcessId addChildProcess(ResumeFn fn, void* frame, ProcessId parent);
    /// $exit ends the originating program; without such an origin, no-op.
    void exitProgram(ProcessId caller);
    /// Whether program completion canceled this execution. Natural process
    /// completion alone does not cancel its already confirmed report calls.
    [[nodiscard]] bool programStopped(ProcessId p) const {
        return processes_[p.index()].programStopped;
    }
    /// Processes ended by program completion, for tier frame bookkeeping.
    bool takeEndedProgramProcess(ProcessId& process);
    [[nodiscard]] bool hasEndedProcessNotifications() const {
        return !endedProgramProcesses_.empty() || !endedFileMonitors_.empty();
    }
    [[nodiscard]] Group processGroup(ProcessId p) const { return processes_[p.index()].group; }
    /// Stable across waits; a released row cannot identify a new incarnation.
    [[nodiscard]] std::optional<std::uint64_t> processSerial(ProcessId p) const noexcept;
    [[nodiscard]] bool releasable(ProcessId p) const noexcept;
    [[nodiscard]] bool hasProgram(ProgramId p) const noexcept {
        return p.index() < programs_.size();
    }
    /// Gives back the record of a process that has ended and holds no
    /// report (SCHEDULER_SPEC.md 10.8). Not while the process is running:
    /// the kernel marks it ended after it returns. A caller must preserve its
    /// frame while hasCallbackOrigins is true; release then has no effect.
    void releaseProcess(ProcessId p);
    /// Whether a process holds reports not yet confirmed (SCHEDULER_SPEC.md 15).
    [[nodiscard]] bool hasPending(ProcessId p) const {
        return !processes_[p.index()].pending.empty();
    }
    [[nodiscard]] bool hasCallbackOrigins(ProcessId p) const {
        return processes_[p.index()].nbaOrigins != 0;
    }
    [[nodiscard]] std::uint64_t callbackReleaseEpoch() const { return callbackReleaseEpoch_; }
    /// Schedules a process to run in the current time slot, in Active or
    /// Reactive by its group.
    void start(ProcessId p);
    /// Creates a named event object.
    EventId addEvent();
    /// Object allocator/resetter for the Context's managed-event registry.
    /// Its runtime users must pin objects until subscriptions/updates detach.
    ManagedEventBackend managedEventBackend() noexcept;
    /// Ends a process that is not running now (kill, disable, disable
    /// fork): it is never resumed again. Ending a finished process does
    /// nothing.
    void kill(ProcessId p);
    /// process::suspend and resume (SCHEDULER_SPEC.md 10.6). A suspended
    /// process keeps its wait: the events it waits for do not count, and
    /// anything else that would let it go on, such as the end of a delay,
    /// does so when it is resumed. Both do nothing where the standard says so.
    void suspend(ProcessId p);
    void resume(ProcessId p);
    [[nodiscard]] bool suspended(ProcessId p) const { return processes_[p.index()].suspended; }
    /// Whether a process has finished or been killed.
    [[nodiscard]] bool finished(ProcessId p) const { return processes_[p.index()].done; }
    /// A process that its tier ran outside the scheduler, as static-init
    /// before time 0 starts (SCHEDULER_SPEC.md 6.1), has run to its end: as
    /// when a resumption returns Status::Done. What it put on its pending
    /// queue is settled as for any process (15.3).
    void ended(ProcessId p);
    /// The entries the wait lists hold, live ones and those that waits left
    /// when another of their items woke them: slot subscriptions, monitor
    /// references from slots and named events, and named-event waiters
    /// (SCHEDULER_SPEC.md 9.5). For tests.
    [[nodiscard]] std::size_t waitListEntries() const;

    // Waits. A running process calls one of these and then returns
    // Status::Waiting. A later wait replaces nothing: a process has one
    // wait at a time.
    void waitDelay(ProcessId p, std::uint64_t ticks);
    void waitEvent(ProcessId p, std::span<const WaitItem> items);
    PreparedWait prepareWait(std::span<const WaitItem> items);
    /// A top-level process reuses this guard-free sensitivity list. Dynamic
    /// registrations on the same slot still interleave in actual wait order.
    void bindPreparedWait(ProcessId p, PreparedWait wait);
    void waitPrepared(ProcessId p, PreparedWait wait);
    /// One wait combines ordinary value events with internal range changes.
    /// Any match cancels all alternatives through the same process generation.
    StrengthError waitEventStrength(ProcessId p, std::span<const WaitItem> items,
                                    std::span<const SlotPart> strengths) noexcept;
    void waitMonitor(ProcessId p, const MonitorSpec& m);
    /// An event control whose items are subscriptions and monitor records:
    /// the first item whose event occurs wakes the process and ends the
    /// others (SCHEDULER_SPEC.md 9.5).
    void waitAny(ProcessId p, std::span<const WaitItem> items,
                 std::span<const MonitorSpec> monitors, std::span<const NamedWaitItem> named = {});
    /// `flushPoint`: whether the trigger that ends the wait is a flush point
    /// of the process's pending reports (SCHEDULER_SPEC.md 15.3, 15.4): true
    /// for an event control on a named event, false for a wait for children
    /// to end (join, join_any, wait fork).
    void waitNamed(ProcessId p, EventId e, bool flushPoint = true);
    /// Typed named-event values are resolved once before registration. No
    /// wait changes on null/invalid input or staging allocation failure.
    ManagedEventError waitAnyValues(ProcessId p, std::span<const WaitItem> items,
                                    std::span<const MonitorSpec> monitors,
                                    std::span<const NamedValueWaitItem> named) noexcept;
    ManagedEventError waitNamedValue(ProcessId p, EventValue value,
                                     bool flushPoint = true) noexcept;
    /// wait_order (15.5.4; SCHEDULER_SPEC.md 9.4): waits until the events
    /// trigger in the order given. Each trigger moves the position when it
    /// happens. `failed(frame)` is called when one triggers too early, just
    /// before the process is woken; a success only wakes it. With `complete`
    /// set on return, the list was satisfied at once and nothing waits.
    ManagedEventError waitOrderValues(ProcessId p, std::span<const EventValue> events,
                                      void (*failed)(void*), void* frame, bool& complete) noexcept;

    /// Writes the bits `at` names from `value`, laid out like a slot element
    /// from bit 0, and wakes the processes whose subscriptions and monitors
    /// see a change. Returns whether the value changed.
    bool write(SlotBits at, const std::uint64_t* value);
    /// Writes a variable without waking or telling anybody (38.35,
    /// vpiPropagateOff): the next write that changes it is compared with this.
    void writeQuietly(SlotBits at, const std::uint64_t* value);
    void bindCountedSlot(ProcessId process, SlotId slot);
    [[nodiscard]] bool canPrepareCountedSlot(ProcessId process, SlotId slot) const;
    std::uint64_t prepareCountedSlot(ProcessId process, SlotId slot, W4& initial);
    bool commitCountedSlot(std::uint64_t serial, W4 value, std::uint64_t writes,
                           std::uint64_t changes);
    /// Registers complete initial intervals without writing or resolving the
    /// slot. Their projection must match every current four-state bit.
    /// Held slots are not connected to this publisher yet.
    StrengthError enableStrengths(SlotId slot, std::span<const StrengthRange> initial) noexcept;
    /// One committed component snapshot: copy/validate all inputs, publish
    /// all intervals and values, then announce changes. No overlapping parts.
    /// Range-only changes have internal notices but no ordinary value notices.
    /// A resource failure reports whether the whole snapshot had committed;
    /// never retry it after commitment. No partial snapshot is published.
    StrengthPublication publishStrengths(std::span<const StrengthUpdate> updates) noexcept;
    /// Writes from VPI to a net, some of its bits or an element of an array of
    /// nets share physical publication and force ownership. The bit of a scalar
    /// may have a strength of its own; the others are strong.
    StrengthPublication writeNet(SlotBits target, std::span<const W4> value, NetWriteKind kind,
                                 std::optional<StrengthRange> strength = std::nullopt) noexcept;
    /// Lays the strengths given with such writes over those of the values, for
    /// the bits of a net outside the strength network that still have them.
    void heldStrengths(SlotBits at, std::span<StrengthRange> out) const noexcept;

    /// Copies a static node/origin/passive-edge bank once. No writes,
    /// resolution, notifications or processes on registration. Implicit roots
    /// must be explicit origins: node kinds are wire/tri, wand/triand, wor/trior
    /// or uwire, not tri0/tri1/supply0/supply1. Force remains separate.
    StrengthError configureStrengthDrivers(std::span<const StrengthNodeSpec> nodes,
                                           std::span<const StrengthOriginSpec> origins,
                                           std::span<const StrengthEdgeSpec> edges = {}) noexcept;
    /// Queue initial resolution in Active before starting device evaluations.
    /// With `queue` false the caller does the two steps below.
    StrengthError startStrengthDrivers(bool queue = true) noexcept;
    /// Resolves every component at once, before anything waits (step 2 of
    /// SCHEDULER_SPEC.md 6.1).
    void settleStrengthStart() noexcept;
    /// Queues the first solve of every component, where step 4 ends.
    StrengthError queueStrengthStart() noexcept;
    /// Apply a nonempty batch of final node force values or releases, then
    /// synchronously solve all affected components and publish one snapshot.
    /// Local roots are suppressed under force, remote roots still transit,
    /// and forced readouts are exactly the strong force interval. Underlying
    /// drivers and their delayed state keep updating. No statement ownership
    /// or overlap decisions are made here; legacy held slots stay separate.
    /// Invalid IDs, duplicate nodes, nonscalar values and pre-start calls
    /// fail before mutation. Calls during publication or this operation are
    /// rejected as reentrant. Identical batches succeed without publication.
    /// An uncommitted failure restores force state; a committed failure never
    /// rolls it back. Interrupts return Interrupted, allocation exhaustion
    /// returns ResourceLimit. Pending component solves keep their queued bits.
    StrengthPublication setStrengthForces(std::span<const StrengthForceUpdate> updates) noexcept;
    /// Stable origin ID is its ordinal in the copied origin table. No borrowed
    /// values, process ownership or synthetic fork children. Changes queue the
    /// owning component once in their Active or Reactive evaluation set.
    StrengthError driveStrength(std::uint32_t origin, StrengthRange value) noexcept;
    /// Bind scalar module paths before starting the physical driver bank.
    /// Copies and validates all rows atomically; clocks start at epoch zero.
    /// A bound origin is updated through driveStrength at functional arrival;
    /// it cannot also use driveStrengthDelayed (distributed delay precedes it).
    StrengthError configureModulePaths(std::span<const ModulePathSpec> paths,
                                       ModulePathEvaluator evaluator = {}) noexcept;
    /// Disarm a tier evaluator before its owner is destroyed. Pending owned
    /// publications retain their values and need no evaluator to complete.
    void detachModulePathEvaluator(void* owner) noexcept;
    /// P6 M7 (VPI_SPEC.md): the module path row that configureModulePaths
    /// was given at `order`, or null.
    const ModulePathSpec* modulePathAt(std::uint32_t order) const noexcept;
    /// P6 M7: the reject and error limits in ticks of transition
    /// `transition` of that row; no value without the row, or for a
    /// percentage of a delay of 2^64 ticks or more.
    std::optional<std::pair<std::uint64_t, std::uint64_t>>
    modulePathLimitTicks(std::uint32_t order, unsigned transition) const noexcept;
    /// P6 M6: the limits of every transition of that row as the run keeps
    /// them, percentages as percentages; no value without the row.
    std::optional<ModulePathTransitionLimits> modulePathLimits(std::uint32_t order) const noexcept;
    /// P6 M7 (VPI_SPEC.md, 38.32): give the rows given at `orders` the
    /// transition delays `delays` and the limits `limits`, or with none the
    /// limits each transition had, as ticks. Changes nothing when it fails:
    /// InvalidValue for an absent delay, an error limit below its reject
    /// limit, or a percentage above 100.
    StrengthError writeModulePathDelays(std::span<const std::uint32_t> orders,
                                        const ModulePathDelays& delays,
                                        const ModulePathTransitionLimits* limits) noexcept;
    /// How often the delays or the limits of a module path row, a gate and a
    /// timing check have been written: 0 while they are those of the source.
    std::uint64_t modulePathWrites(std::uint32_t order) const noexcept;
    std::uint64_t gateWrites(std::uint32_t gate) const noexcept;
    std::uint64_t timingCheckWrites(std::uint32_t check) const noexcept;
    /// Bind net delays (O13) before starting the physical driver bank. Copies
    /// and validates all rows atomically; an origin takes at most one net
    /// delay and no module path. A bound origin is updated through
    /// driveStrength, which delays it as a continuous assignment's delayed
    /// update is (10.3.3); it cannot also use driveStrengthDelayed.
    StrengthError configureNetDelays(std::span<const NetDelaySpec> delays) noexcept;
    /// P6 M6 step 3: the gates whose delays tables hold, before the run
    /// begins. Returns false when a row is malformed or memory runs out.
    bool configureGateDelays(std::span<const GateDelaySpec> gates) noexcept;
    std::uint32_t gateCount() const noexcept { return static_cast<std::uint32_t>(gates_.size()); }
    /// Whether a gate's delayed writes take the delays of its table: it was
    /// written with a delay, or its table has been written. Before, they
    /// take effect at once.
    bool gateDelayed(std::uint32_t gate) const noexcept;
    /// A gate's rise, fall and turn-off delays as its table holds them, none
    /// for one past the largest time; nothing for a gate that is not there.
    std::optional<std::array<std::optional<std::uint64_t>, 3>>
    gateDelays(std::uint32_t gate) const noexcept;
    /// Write a gate's delays (none: past the largest time): the changes of
    /// its inputs after the write take them, and a change already scheduled
    /// keeps its time (the M6 proposal's basis).
    StrengthError
    writeGateDelays(std::uint32_t gate,
                    const std::array<std::optional<std::uint64_t>, 3>& delays) noexcept;
    /// P6 M6 step 4: the load points, after configureModulePaths and before
    /// the run begins. Returns false when a row is malformed or memory runs
    /// out.
    bool configureLoadPoints(std::span<const LoadPointSpec> points) noexcept;
    std::uint32_t loadPointCount() const noexcept {
        return static_cast<std::uint32_t>(loadPoints_.size());
    }
    /// The order of a load point's module path row; nothing for a load
    /// point that is not there.
    std::optional<std::uint32_t> loadPointPath(std::uint32_t point) const noexcept;
    /// Whether a load point's publications take its delays: it has been
    /// written.
    bool loadPointDelayed(std::uint32_t point) const noexcept;
    /// The load points just inside a load point, of the same source: those
    /// whose nearest enclosing load point it is. An item written to a load
    /// point is written to them too (32.4.4; SDF annotation does so).
    std::span<const std::uint32_t> loadPointsInside(std::uint32_t point) const noexcept;
    /// Those inside the given load points at any depth, without the given
    /// ones: what else a write to these is a write to.
    std::vector<std::uint32_t> loadPointsBelow(std::span<const std::uint32_t> points) const;
    /// The one place that writes a load point (32.4.4, 32.5): its row takes
    /// the transition delays and limits, as writeModulePathDelays writes
    /// them; from then on its publications take them, and a change already
    /// scheduled keeps its time. Changes nothing when it fails.
    StrengthError writeLoadPoint(std::uint32_t point, const ModulePathDelays& delays,
                                 const ModulePathTransitionLimits& limits) noexcept;
    /// Bind the timing checks before the run begins (P6 M3). The evaluator
    /// reads the checks' conditions, the hook sees each violation. With
    /// negative timing checks (P6 M6 step 2b), `lines` are the delay lines
    /// that the checks' `referenceLine` and `dataLine` name, and
    /// `negativeHook` sees each warning of O14's solve. Returns false when a
    /// row is malformed or memory runs out.
    bool configureTimingChecks(std::span<const TimingCheckSpec> checks,
                               ModulePathEvaluator evaluator, TimingViolationHook hook,
                               std::span<const DelayLineSpec> lines = {},
                               NegativeTimingHook negativeHook = {}) noexcept;
    /// P6 M6 step 2b: O14's solve for every group of checks, before the run
    /// begins, in the order of each group's first check: the delays and
    /// masks of the lines are set without events. Stops at the first group
    /// that fails.
    NegativeTimingFailure startNegativeTiming() noexcept;
    /// Disarm the evaluator and the hooks before their owner is destroyed.
    void detachTimingChecks(void* owner) noexcept;
    bool timingChecksConfigured() const noexcept { return !timingChecks_.empty(); }
    /// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays"):
    /// the first `count` limits of a check become `limits`, which the run
    /// takes as written: none below 0, but the start offset of `$nochange`
    /// and, with negative timing checks, the limits of a `$setuphold` or
    /// `$recrem` in a group. An event that a check evaluates after the write
    /// compares with them; a window that a timer closes keeps the time and
    /// the limit it opened with. For a check in a group, `solve` solves O14
    /// again for the group (P6 M6 step 2b); limits whose solve passes the
    /// largest time are refused with ResourceLimit. A refused write changes
    /// nothing.
    /// Whether a check can have this limit: none is below 0 but those above.
    bool takesTimingLimit(std::uint32_t check, unsigned which, std::int64_t limit) const noexcept;
    StrengthError writeTimingCheckLimits(std::uint32_t check, std::array<std::int64_t, 2> limits,
                                         unsigned count, bool solve = true) noexcept;
    /// P6 M6 step 2b: O14's solve again for the group of a check, after
    /// writes that did not solve. A change of a delay takes effect for the
    /// changes of the original after it; those already scheduled keep their
    /// times. Nothing changes when it fails.
    NegativeTimingFailure solveTimingCheckGroup(std::uint32_t check) noexcept;
    /// Whether O14's solve gives a check its limits in force (P6 M6 step 2b).
    bool timingCheckSolved(std::uint32_t check) const noexcept;
    /// P6 M6: the limits of a check as writeTimingCheckLimits takes them,
    /// before O14's solve; none for a check that is not there.
    std::optional<std::array<std::int64_t, 2>>
    timingCheckLimits(std::uint32_t check) const noexcept;
    std::uint64_t timingViolations() const noexcept { return timingViolations_; }
    /// Scalar full-range inertial state. Same pending range retains its due
    /// time; a different result cancels it; committed reversion schedules none.
    /// A new result uses its projected destination delay, including same-value
    /// strength changes. Retain the scheduling evaluation set: explicit zero
    /// commits in Inactive/Re-Inactive; positive delays in Active/Reactive.
    /// An identical pending range keeps its original deadline and set.
    StrengthError driveStrengthDelayed(std::uint32_t origin, StrengthRange value,
                                       std::uint64_t rise, std::uint64_t fall,
                                       std::uint64_t off) noexcept;

    /// Stable edge ID is its copied table ordinal. Conduction changes queue
    /// its component in the updating evaluation set. Transport through a
    /// committed edge is immediate.
    StrengthError setStrengthEdge(std::uint32_t edge, StrengthConduction value) noexcept;
    /// Delay on/off conduction, not data; uncertainty uses min(on, off).
    /// Own the complete three-way state with the same inertial rules as roots.
    StrengthError setStrengthEdgeDelayed(std::uint32_t edge, StrengthConduction value,
                                         std::uint64_t on, std::uint64_t off) noexcept;

    // Procedural continuous assignments (SCHEDULER_SPEC.md 14, SIR_SPEC.md
    // 5.6). A marked slot keeps, bit by bit, who holds it at each level and
    // the value that level gives, and the value its ordinary writes give.
    // Its value is that of force where a force holds it, else that of
    // assign where an assign holds it, else that of the ordinary writes.

    /// Marks slot s (integral) as one that assign or force may hold
    /// (SCHEDULER_SPEC.md 14.4): a net, or a variable, which a continuous
    /// assignment may drive (`driven`: all of it; noteDriven gives parts).
    /// Writes to unmarked slots never look at holds.
    // strength opts into the verified registered-net force bridge.
    [[nodiscard]] bool hasHoldStorage(SlotId slot) const noexcept {
        return slot.index() < heldOf_.size() && heldOf_[slot.index()] != kNotHeld;
    }
    std::uint64_t* variableSiteCounter() {
        return begun_ && subscriptions_.size() >= store_.size() ? counters_.address(cWrites_)
                                                                : nullptr;
    }
    bool eligibleVariableSite(SlotId s) const;
    void markHeld(SlotId s, bool net, bool driven, bool strength = false);
    /// A continuous assignment drives `part` of a variable, so a release of
    /// it brings that assignment back; the other elements and bits keep
    /// their value (10.6.2, SCHEDULER_SPEC.md 14.3). Told before the slot is
    /// marked: a force from VPI marks its target when it comes.
    void noteDriven(const SlotPart& part);
    /// A whole net outside the strength network that VPI may write through
    /// held storage (VPI_SPEC.md, held net-write amendment). writeNet
    /// refuses any other unregistered slot.
    void noteHeldNet(SlotId s);
    /// Process `owner` holds the bits of `part` at `level` from now on,
    /// taking them from any other holder at that level. The value changes
    /// when the owner writes it.
    void hold(Hold level, ProcessId owner, const SlotPart& part);
    /// Writes the bits of the part (laid out as in write()) that `owner`
    /// holds at `level`.
    void writeHeld(Hold level, ProcessId owner, SlotBits at, const std::uint64_t* value);
    /// Ends the holds at `level` on `part` (10.6.1, 10.6.2). A net takes its
    /// drivers' value now. A variable that an assign still holds, or that
    /// a continuous assignment drives, takes that value when it is
    /// evaluated again: in the Active region. Any other variable keeps its
    /// value until the next write.
    void release(Hold level, const SlotPart& part);
    /// Whether `owner` holds any bit at `level`: of `part` when given.
    [[nodiscard]] bool holdsAny(Hold level, ProcessId owner, const SlotPart* part = nullptr) const;
    /// Drops the wait of a process that is not running, without ending it:
    /// it runs again only when started, or when it waits again and is
    /// woken.
    void cancelWait(ProcessId p);

    /// A driver whose writes are delayed (SCHEDULER_SPEC.md 12): a
    /// continuous assignment, or the output of a gate or a UDP. It has at
    /// most one update pending.
    [[nodiscard]] bool hasDelayedDriver(std::uint32_t id) const noexcept {
        return id < drivers_.size();
    }
    std::uint32_t addDelayedDriver();
    /// Replace a pending transition of this driver with an immediate UDP write.
    void cancelDelayedDrive(std::uint32_t driver);
    /// drive.delay (SIR_SPEC.md 5.4): the bits `at` names, laid out as in
    /// write(), take `value` after the
    /// delay for the change from their value now (10.3.3, 28.16): to 1
    /// `rise`, to 0 `fall`, to z `off`, to x the least of the three, for a
    /// target of one bit; for a wider one, `fall` from a value that is not 0
    /// to 0, `off` to all z, else `rise`. A pending update of another value
    /// is dropped first; none is scheduled when the value is the one there
    /// now. Retain the scheduling evaluation set: updates after 0 ticks go to
    /// Inactive/Re-Inactive, and positive delays to Active/Reactive. An identical
    /// pending value keeps its original deadline and evaluation set.
    /// Optional side fields are copied into the same pending state. Equality
    /// includes every field, preserves an identical pending deadline, and
    /// commits all fields before any callbacks (approved 2026-10-25).
    void driveDelayed(std::uint32_t driver, SlotBits at, const std::uint64_t* value,
                      std::uint64_t rise, std::uint64_t fall, std::uint64_t off,
                      std::span<const DelayedSideUpdate> sides = {});
    /// drive.whole.delay (SIR_SPEC.md 5.4): the value of a net of a
    /// user-defined nettype, or of its driver, whose fields lie in `words`
    /// as in write(). One delay holds for any change (10.3.3). A pending
    /// update of another value is dropped, one of the same value keeps its
    /// time, and all fields are written before anything is told.
    void driveWholeDelayed(std::uint32_t driver, std::span<const DelayedField> fields,
                           std::span<const std::uint64_t> words, std::uint64_t delay);

    /// Schedules a nonblocking update, `delay` ticks from now, in the NBA
    /// region of the scheduling process's group (SCHEDULER_SPEC.md 13).
    void scheduleNba(ProcessId p, SlotBits at, const std::uint64_t* value, std::uint64_t delay);
    /// The writes until endWrites are those of one assignment: nothing that
    /// waits is looked at between them (SCHEDULER_SPEC.md 9.5).
    void beginWrites() { beginWalk(); }
    void endWrites() { endWalk(); }
    /// The same for the nonblocking updates that p schedules between the
    /// begin and the end, all with the one delay.
    void scheduleNbaWrites(ProcessId p, bool end, std::uint64_t delay);
    /// Schedules an NBA to a character of the string in element `elem` of
    /// a string slot, as scheduleNba does: when it applies it writes `byte`
    /// at `index` of the string held then, as putc (putChar) would; an
    /// unknown index (no value) writes nothing (SCHEDULER_SPEC.md 13).
    void scheduleNbaStringChar(ProcessId p, SlotId slot, std::uint32_t elem,
                               std::optional<std::int64_t> index, std::uint8_t byte,
                               std::uint64_t delay);
    /// Stage an ordered payload without suspending or retaining a process.
    /// Each value is copied before publication; empty payloads are allowed.
    /// The owner of event callbacks separately retains their origin/frame.
    /// Invalid selections are represented by omitted leaves, not invalid ranges.
    NbaCapture captureNba(ProcessId origin, std::span<const NbaWrite> writes) noexcept;
    /// Publish an older captured statement into the pending NBA/Re-NBA suffix.
    /// Group and issue order come from capture, independent of the caller.
    NbaError readyNba(NbaTicket ticket, std::uint64_t delay = 0) noexcept;
    /// Discard an unready capture. Ready/executing payloads are committed.
    NbaError discardNba(NbaTicket ticket) noexcept;
    [[nodiscard]] NbaStorageStats nbaStorageStats() const noexcept;
    /// Bind a captured payload to an independent persistent concrete control.
    /// All descriptors/counts/pins are staged before publication. onRelease is
    /// transferred only on acceptance, and runs after the last callback returns.
    /// Accepted initialization may already cancel the control or end execution;
    /// runtime callback failures use reason(), and still return an accepted ticket.
    /// Cancellation cleanup rejects new registrations until cancellation ends.
    NbaEventRegistration registerNbaEvent(ProcessId origin, NbaTicket payload, NbaRepeat repeat,
                                          std::span<const NbaEventItem> items,
                                          SafePointHook onRelease = {}) noexcept;
    NbaError discardNbaEvent(NbaEventTicket ticket) noexcept;
    void cancelNbaEvents() noexcept;
    [[nodiscard]] NbaEventStats nbaEventStats() const noexcept;
    /// `-> e`: wakes the processes waiting for e now.
    void trigger(EventId e);
    /// `->> e`: triggers e in the NBA region, `delay` ticks from now.
    void triggerNb(ProcessId p, EventId e, std::uint64_t delay);
    /// Whether e was triggered in the current time slot (15.5.3).
    [[nodiscard]] bool triggered(EventId e) const;
    [[nodiscard]] ManagedEventResult<EventId> resolveEventValue(EventValue value) const noexcept;
    /// The processes that wait for a named event, in the order in which it
    /// would wake them (IEEE 1800-2023 37.27).
    [[nodiscard]] std::vector<ProcessId> waitingFor(EventId e) const;
    ManagedEventError triggerValue(EventValue value) noexcept;
    ManagedEventError triggerNbValue(ProcessId p, EventValue value, std::uint64_t delay) noexcept;
    /// An unrepresentable normalized delay overflows only for a nonnull target.
    ManagedEventError triggerNbValue(ProcessId p, EventValue value,
                                     std::optional<std::uint64_t> delay) noexcept;
    ManagedEventResult<bool> triggeredValue(EventValue value) noexcept;
    /// Cancel managed pending operations/subscriptions. A callback currently
    /// executing retains its local pin until it returns.
    void cancelManagedEventOperations() noexcept;

    /// Puts a report (a whole line of the messages) on the pending queue of the
    /// running process p (SCHEDULER_SPEC.md 15.3). The queue is dropped
    /// when the process resumes from an event control or wait (a flush
    /// point), and confirmed when the time slot reaches the Observed
    /// region.
    void deferReport(ProcessId p, std::string line, std::uint32_t site = UINT32_MAX);
    /// report.call (SIR_SPEC.md 5.7): puts the call of a deferred
    /// assertion on the same queue. An Observed one (`final` false) is
    /// confirmed with the reports and runs in the Reactive region; a final
    /// one is confirmed in the Postponed region and runs there. `fn` gets
    /// `frame` and `token`, and run 0 when the call is dropped.
    void deferCall(ProcessId p, bool final, DeferredFn fn, void* frame, std::uint32_t token,
                   std::uint32_t assertion = kNone, std::uint32_t site = UINT32_MAX);

    /// $assert.queue (SIR_SPEC.md 5.12): puts an instance of a procedural
    /// concurrent assertion on the same queue, unless its site is off. It
    /// matures when the reports are confirmed, and its attempt begins at the
    /// next clock event or at that of this time slot (16.14.6). `captured`
    /// is a valuation of the property's locals, or empty.
    /// How the attempt of an `expect` ended (16.17): None when a disable ended
    /// it, or its action is off (20.11).
    enum class ExpectEnd : std::uint8_t { Pass, Fail, None };
    /// Process p waits for one attempt of the property, which begins at its
    /// next clock event. `ended` tells the frame how it ended before p resumes
    /// (16.17). An attempt ends with the wait of its process.
    void expectProperty(ProcessId p, std::uint32_t property, std::vector<std::uint64_t> captured,
                        void (*ended)(void* frame, ExpectEnd), void* frame);
    void queueProperty(ProcessId p, std::uint32_t property, std::vector<std::uint64_t> captured,
                       std::uint32_t assertion = kNone);

    /// VPI's view of the assertions (39.4, 39.5). The watcher is told what
    /// happens to the sites that it watches, and of every control of all.
    void watchAssertions(AssertionWatcher watcher, void* context) noexcept {
        assertionWatcher_ = watcher;
        assertionWatcherContext_ = context;
    }
    void watchAssertion(std::uint32_t site, std::uint8_t what);
    /// The six points of code coverage at which the events of a site count.
    void countAssertion(std::uint32_t site, std::uint32_t first);
    /// One control of these sites; `all` when it is one of the assertion
    /// system and not of the assertions named (Table 20-8).
    [[nodiscard]] bool controlAssertions(AssertionControl control,
                                         std::span<const std::uint32_t> sites, bool all);
    /// The sites of these types of Table 20-6.
    std::vector<std::uint32_t> assertionSitesOf(std::uint32_t types) const;
    /// Ends the attempts of a site that began at this time (39.5.2).
    [[nodiscard]] bool killAttempts(std::uint32_t site, std::uint64_t start);
    /// Whether the steps of the attempts that begin at this time are told.
    void tellSteps(std::uint32_t site, std::uint64_t start, bool on);
    /// $assert.result (SIR_SPEC.md 5.12): an immediate assertion that VPI
    /// may watch evaluated its condition. That of a deferred one waits on
    /// the queue of its reports.
    void assertionResult(ProcessId p, std::uint32_t site, bool pass, bool deferred, bool final,
                         std::uint32_t assertion);

    /// The assertion sites and the rows of the dump table (20.11;
    /// ASSERTION_COVERAGE_SPEC, "Assertion control"), given before the run.
    void setAssertionSites(std::vector<AssertionSite> sites, std::vector<AssertionScope> scopes);
    /// The state of a site (kSiteOn and the others); a site outside the
    /// table is in its default state.
    std::uint8_t assertionSite(std::uint32_t site) const noexcept {
        return site < siteStates_.size() ? siteStates_[site] : kSiteDefault;
    }
    /// One call of $assertcontrol with valid values: control_type 1 to 11,
    /// the assertion and directive types, the levels, and the list (empty:
    /// the whole design). Kill also ends the attempts and drops the queued
    /// reports of the sites it reaches. Returns false as the report calls do.
    [[nodiscard]] bool assertControl(AssertionControl control, std::uint32_t types,
                                     std::uint32_t directives, std::uint32_t levels,
                                     std::span<const AssertionTarget> targets);
    /// A disable of p's outermost scope drops only its unconfirmed deferred
    /// assertion calls, including final ones (SCHEDULER_SPEC.md 15.3, 15.4).
    /// Unique and priority reports are kept; confirmed calls stay scheduled.
    /// Returns false on allocation or callback failure, or a callback's stop
    /// request. A scratch allocation failure leaves the pending queue intact.
    [[nodiscard]] bool flushDeferredAssertions(ProcessId p) noexcept;
    /// Cancel only still-pending reports of a static assertion identity.
    [[nodiscard]] bool cancelDeferredAssertions(std::uint32_t assertion) noexcept;

    // $strobe and $monitor (SYSTEM_TASKS.md 4, SIR_SPEC.md 7.1): processes
    // that run only in the Postponed region, where they display. The
    // monitor runs first, then the strobes in the order they were asked
    // for. Each run starts the process afresh and must not wait.

    /// strobe @P: p runs once in the Postponed region of this time slot
    /// (21.2.2).
    void strobe(ProcessId p);
    /// strobe @P, d: the same, printing to `to` (SYSTEM_TASKS.md 6.2).
    void strobe(ProcessId p, FileTargets to);
    /// monitor @P: p becomes the one monitor (21.2.3). It runs in the
    /// Postponed region of this time slot, and of every later time slot in
    /// which a bit of `parts` changes, while monitoring is on.
    bool addCoverageClock(Coverage::Handle, CoverageRead clock, bool positive,
                          std::vector<ClockedCoverageItem>);
    void removeCoverageClock(Coverage::Handle);
    void setMonitor(ProcessId p, std::span<const SlotPart> parts);
    void setMonitor(ProcessId p, std::span<const SlotPart> parts, DisplayReadSpec reads);
    /// monitor @P, d: adds a file monitor printing to `to`, which runs as
    /// the monitor does; any number run at once, $monitoroff stops none,
    /// and one ends when none of `to` is open any more (SYSTEM_TASKS.md 6.2).
    void addFileMonitor(ProcessId p, std::span<const SlotPart> parts, FileTargets to);
    void addFileMonitor(ProcessId p, std::span<const SlotPart> parts, FileTargets to,
                        DisplayReadSpec reads);
    /// Detach only registrations belonging to this callback process.
    void detachDisplayMonitor(ProcessId p) noexcept {
        if (monitor_.process == p || !fileMonitors_.empty()) removeDisplayMonitor(p);
    }
    /// A file monitor that ended because none of its files was open any
    /// more (SYSTEM_TASKS.md 6.2), for the tier to release its frame. False
    /// when no such monitor is waiting. The process is already ended.
    bool takeEndedFileMonitor(ProcessId& ended);
    /// $monitoron and $monitoroff: monitoring on (the default) or off.
    /// Turning it on runs the monitor in this time slot's Postponed region.
    void setMonitoring(bool on);
    /// Records a checked selected interval only while a display monitor runs.
    bool trackDisplayStrength(SlotBits) noexcept;
    /// While a strobe or a monitor with a descriptor runs: the files it
    /// prints to; otherwise null, for standard output.
    void writeDisplay(std::string text, bool newline, const FileTargets* explicitFile = nullptr);
    [[nodiscard]] const FileTargets* printingTo() const { return printingTo_; }

    /// Runs the simulation until it ends, and returns the reason.
    EndReason run();
    /// Process every region through this inclusive host timestamp. The caller can
    /// drive inputs and settle the same time again. Future events and observers
    /// remain live until run() or an explicit end.
    bool runThrough(std::uint64_t until);
    /// An embedded model's call at the host's time (SCHEDULER_SPEC.md,
    /// "Approved embedded time slot"): closes the open slot if `at` is
    /// later, runs the model's own slots before `at`, and opens the slot at
    /// `at` unless it is open. False if the run ended or `at` is in the past.
    bool enterEmbedded(std::uint64_t at);
    /// Settles the open slot; `firstNba`, if set, is called before the first
    /// move of the NBA region into Active in this settle.
    bool settleEmbedded(SafePointHook firstNba);
    /// Closes the open slot of an embedded model, if any.
    void closeEmbedded();
    [[nodiscard]] bool embeddedOpen() const noexcept { return embeddedOpen_; }
    /// Whether an event waits at a later time than the present.
    [[nodiscard]] bool futureEvents() const { return !futureEmpty(); }
    /// Release pending callbacks and captured values before their host is destroyed.
    void abandon() noexcept;
    /// After run(): runs the final procedures once each, in the order
    /// given, as calls from one process with no time passing; nothing they
    /// schedule runs, and $finish in one of them skips the rest
    /// (SCHEDULER_SPEC.md 6.2, 16.2). The end reason stays the one run()
    /// gave, unless a final procedure fails. Not run after an internal
    /// error.
    void runFinal(std::span<const ProcessId> finals);

    /// Asks the simulation to end. `level` is the argument of $finish or
    /// $stop (0, 1 or 2); it decides what the termination line prints.
    void requestEnd(EndReason r, int level);
    /// Ends the simulation with an internal error.
    void fail(std::string message);
    /// Ends the simulation with a run-time error of the design: the reason
    /// error, code 2, and final still runs (SCHEDULER_SPEC.md 16.2, CLI.md
    /// 5). The tier that found it has written its line.
    void runtimeError(std::string_view message = "design run-time error", ReportSite site = {});
    /// Ends the simulation at a limit on resources (CLI.md 2.7): the
    /// reason resource_limit, code 6, and final still runs (SCHEDULER_SPEC.md
    /// 16.2). The tier that reached it has written its line.
    void resourceLimit() { requestEnd(EndReason::ResourceLimit, 1); }
    /// Ends the simulation because memory could not be had, or a count of
    /// things outgrew what holds it: the reason resource_limit with a line
    /// that says so (CLI.md 2.7, SCHEDULER_SPEC.md 16.2). A limit that was
    /// reached before keeps its own line.
    /// It only sets a flag: nothing is allocated here.
    void outOfMemory() {
        memoryRanOut_ = true;
        requestEnd(EndReason::ResourceLimit, 1);
    }
    [[nodiscard]] bool memoryRanOut() const noexcept { return memoryRanOut_; }
    /// Whether the Postponed region of the time slot is running, where
    /// nothing may be written or scheduled (SCHEDULER_SPEC.md 2.2).
    [[nodiscard]] bool inPostponed() const { return postponed_; }
    /// The time slot of the current time has begun: a VPI start-of-time-slot
    /// callback for it can no longer run (VPI_SPEC.md, "Time callbacks in
    /// every region").
    [[nodiscard]] bool slotBegun() const noexcept { return slotBegun_; }
    /// Whether something scheduled since the last call had a delay that took
    /// the time past 64 bits, and was dropped (SCHEDULER_SPEC.md 8): the
    /// tier reports it as a run-time error at its instruction.
    [[nodiscard]] bool takeOverflow() {
        if (!overflow_) return false;
        overflow_ = false;
        return true;
    }
    /// Which zero-time limit stopped the run, for the line the driver
    /// prints before the end-reason line (CLI.md 2.6). Empty otherwise.
    void setEndNote(std::string note) {
        if (endNote_.empty()) endNote_ = std::move(note);
    }
    [[nodiscard]] const std::string& endNote() const { return endNote_; }

    [[nodiscard]] bool ending() const { return ending_; }
    /// RUNTIME_ABI 6's event-only exception excludes termination/final.
    /// The caller must still publish complete typed roots and operation pins.
    [[nodiscard]] bool permitsEventCollection() const noexcept {
        return !ending_ && !runningFinal_;
    }
    [[nodiscard]] bool permitsTransientCollection() const noexcept {
        return !ending_ && !runningFinal_ && walking_ == 0 && !draining_;
    }
    bool visitMonitorStrings(bool (*visitor)(void*, std::uint64_t) noexcept,
                             void* frame) const noexcept;
    [[nodiscard]] EndReason reason() const { return ending_ ? reason_ : EndReason::Quiescent; }
    [[nodiscard]] int level() const { return level_; }
    [[nodiscard]] std::uint64_t time() const { return time_; }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    friend class StrengthStorage;
    void strengthChanged(std::uint32_t process, std::uint64_t generation) noexcept;
    bool takeWallTimeLimit();
    bool goesOnAfterStop();
    void deliverStrengthDrive(std::uint32_t origin, std::uint64_t generation) noexcept;
    void deliverStrengthEdge(std::uint32_t edge, std::uint64_t generation) noexcept;
    bool takeStrengthInterrupt() noexcept;
    bool solvePassiveStrengthComponent(std::uint32_t component) noexcept;
    bool solvePassiveStrengthIsland(std::uint32_t island) noexcept;
    /// P6 M5: route one root's range from `source` through the conducting
    /// edges of the island's current world into `states`, entering only
    /// the nodes `open_` marks when `charge` is set.
    bool routeStrengthRoot(std::uint32_t island, std::uint32_t source, StrengthRange range,
                           bool charge, std::uint32_t* states) noexcept;
    bool computeStrengthComponent(std::uint32_t component) noexcept;
    /// P6 M5: after a committed publication, trireg nodes take their new
    /// held values and start or cancel their decays.
    void commitStrengthCharges(std::uint32_t component) noexcept;
    void deliverStrengthDecay(std::uint32_t node, std::uint64_t generation) noexcept;
    void resolveStrengthComponent(std::uint32_t component) noexcept;
    StrengthError queueStrengthComponent(std::uint32_t component, Group group) noexcept;
    /// Show: a released held variable shows its value (id: the slot, gen:
    /// the element). Drive: a delayed driver's update (id: the driver).
    /// Postponed: a strobe's run (id: the process). Deferred: a deferred
    /// assertion's call (id: its row in deferredCalls_).
    enum class Kind : std::uint8_t {
        Resume,
        Island,
        Nba,
        NbaBatch,  ///< Consecutive updates of clocked level functions (id: Levels::runs_).
        NbaDelayed,
        NbaCaptured,
        TriggerNb,
        TriggerValue,
        Show,
        Drive,
        StrengthDrive,
        StrengthResolve,
        StrengthEdge,
        StrengthDecay,
        ClockingPublish,
        ClockingDrive,
        PropertyEvaluate,
        PropertyCall,
        FreeSolve,
        Postponed,
        Deferred,
        Vpi,
        TimingTimer,
        Writes  ///< The nonblocking writes of one assignment begin or end (id 1).
    };
    template <typename State, typename Value>
    StrengthError setStrengthState(State& state, Value value, std::uint32_t component,
                                   PulseKind kind, std::uint32_t id) noexcept;
    template <typename State, typename Value>
    StrengthError delayStrengthState(State& state, Value value, std::uint64_t delay, Kind kind,
                                     std::uint32_t id) noexcept;
    template <typename State, typename Value>
    void updateStrengthState(State& state, Value value, PulseKind kind, std::uint32_t id) noexcept;
    template <typename State>
    void commitStrengthState(State& state, std::uint32_t component, std::uint64_t generation,
                             PulseKind kind, std::uint32_t id) noexcept;
    /// An entry of a process's pending queue: a unique or priority
    /// violation's line, or a deferred assertion's call.
    struct PendingReport {
        std::string line;
        DeferredFn fn = nullptr;
        void* frame = nullptr;
        std::uint32_t token = 0;
        bool final = false;
        std::uint32_t assertion = kNone;
        std::uint32_t site = UINT32_MAX;  ///< For Kill (20.11).
        /// An instance of this queued property, with its captured values.
        std::uint32_t property = UINT32_MAX;
        std::vector<std::uint64_t> captured{};
        /// Only the result of a deferred assertion, for VPI (39.5.3).
        std::optional<bool> result{};
        bool cancellable() const {
            return fn != nullptr || property != UINT32_MAX || result.has_value();
        }
    };
    struct Event {
        Event() = default;
        Event(Kind eventKind, Region region, std::uint32_t index, std::uint64_t generation = 0)
            : kind(eventKind), origin(region), id(index), gen(generation) {}
        Kind kind = Kind::Resume;
        Region origin = Region::Active;  ///< The region it was scheduled in.
        std::uint16_t following = 0;     ///< Consecutive immediate NBA records in issue order.
        std::uint32_t id = 0;            ///< Process, NBA record or event object.
        /// Resume wait number, ordinary NBA issue or captured-payload generation.
        std::uint64_t gen = 0;
    };
    struct Future {
        std::uint64_t time = 0;
        std::uint64_t seq = 0;
        Region region = Region::Active;
        Event event;
    };
    struct EventBinding {
        EventValue value;
        EventId event = kNone;
        ManagedEventPin pin;
    };
    struct EventCapture {
        explicit EventCapture(std::pmr::memory_resource* memory) : reads(memory) {}
        std::pmr::vector<EventBinding> reads;
        ManagedEventError error = ManagedEventError::None;
    };
    struct Process {
        explicit Process(std::pmr::memory_resource* memory) noexcept
            : eventPins(memory), strengthWaits(memory) {}
        ResumeFn fn = nullptr;
        void* frame = nullptr;
        Group group = Group::Active;
        std::uint32_t island = UINT32_MAX;
        std::uint32_t islandLevel = 0;
        std::uint32_t component = UINT32_MAX;
        std::uint32_t sourceBody = UINT32_MAX;
        RaceSite raceWaitSite;
        bool awaitingRaceWake = false;
        bool clocked = false, continuous = false;
        bool netResolver = false;
        ProgramId program = kNone;  ///< Dynamic initial origin, not lexical scope.
        bool programInitial = false;
        bool programStopped = false;
        std::uint64_t gen = 0;                ///< Number of the current wait.
        std::vector<std::uint32_t> monitors;  ///< Monitor records of the current wait.
        std::pmr::vector<ManagedEventPin> eventPins;
        std::pmr::vector<StrengthWatchToken> strengthWaits;
        [[nodiscard]] bool hasWaitResources() const {
            return !monitors.empty() || !eventPins.empty() || !strengthWaits.empty();
        }
        bool done = false;
        bool suspended = false;  ///< By process::suspend (SCHEDULER_SPEC.md 10.6).
        bool due = false;        ///< Suspended, and goes on when it is resumed.
        bool resuming = false;
        bool runtimeCreated = false;  ///< Counts until done, independent of record retention.
        bool flushOnResume = false;   ///< Woken by an event: a flush point.
        std::vector<PendingReport> pending;  ///< Pending reports (SCHEDULER_SPEC.md 15.3).
        std::uint32_t observed = 0;          ///< Those confirmed in the Observed region.
        std::uint32_t nbaOrigins = 0;  ///< Pending controls/current callbacks, not live children.
        std::uint64_t serial = 0;      ///< Creation order, for 15.4 (10.8).
    };
    struct Program {
        std::uint32_t initials = 0;
        bool ended = false;
    };
    std::vector<Program> programs_;
    std::uint32_t activePrograms_ = 0;
    struct EndedProcess {
        ProcessId id;
        std::uint64_t serial;
    };
    bool takeEnded(std::vector<EndedProcess>& notices, ProcessId& out);
    std::vector<EndedProcess> endedProgramProcesses_;
    Status resumeProcess(ProcessId p);
    void markProcessDone(ProcessId p);
    void initialEnded(ProcessId p);
    void completeProgram(ProgramId program);

    struct Subscription {
        ProcessId process{0};
        std::uint32_t prepared = UINT32_MAX;
        std::uint64_t gen = 0;
        std::uint64_t order = 0;  ///< Its place among all waits; they ascend in a list.
    };
    struct BoundArm {
        ProcessId process;
        std::uint32_t index;
        std::uint64_t anyBits;
    };
    struct BoundWait {
        PreparedWait wait;
        std::uint64_t generation = 0, order = 0;
    };
    std::vector<BoundWait> boundWaits_;
    /// The wait_order of a process, kept for its next one.
    struct OrderedWait {
        struct Entry {
            OrderedWait* wait = nullptr;
            EventId event{0};
        };
        std::vector<EventId> events;
        std::vector<Entry> entries;  ///< One per distinct event: the guards' frames.
        std::size_t next = 0;        ///< The position in events.
        void (*failed)(void*) = nullptr;
        void* frame = nullptr;
    };
    static std::int32_t orderedTrigger(kirima_context* c, void* entry);
    std::vector<std::unique_ptr<OrderedWait>> orderedWaits_;  ///< By process, made on use.
    std::vector<SlotId> countedSlotBindings_;
    struct CountedSlot {
        ProcessId process = kNone;
        SlotId slot = kNone;
        W4 initial{};
        std::uint64_t serial = 0;
    } countedSlot_;
    std::uint64_t nextCountedSlotSerial_ = 1;
    std::vector<BoundArm> rearmed_;
    std::uint64_t waitOrder_ = 0;
    struct SlotSubscriptions {
        std::vector<Subscription> entries;
        // Dynamic metadata occupies the same index as its entry. Slots with
        // only prepared waits never allocate this buffer.
        std::vector<WaitItem> dynamic;
        std::uint32_t sweepAt = 0;
        std::vector<BoundArm> bound;
        std::uint64_t orderedThrough = 0;
        // A structural observer change invalidates a previously proved consumer set.
        // Saturation permanently retires that proof.
        std::uint64_t observationGeneration = 0;
        void changeObservers() {
            if (observationGeneration != UINT64_MAX) ++observationGeneration;
        }
        /// A wait that is not bound has come to this slot at least once.
        bool shared = false;
        bool empty() const { return entries.empty() && bound.empty(); }
        void retain(std::size_t dest, std::size_t source) {
            if (dest == source) return;
            entries[dest] = entries[source];
            if (entries[dest].prepared == UINT32_MAX) dynamic[dest] = dynamic[source];
        }
    };
    struct Monitor {
        explicit Monitor(std::pmr::memory_resource* memory)
            : eventBindings(memory), heapReads(memory), activationLeases(memory),
              activationParts(memory), activationReads(memory), containerValue(memory) {}
        ProcessId process{0};
        std::uint32_t control = kNone;  ///< Independent NBA owner, or an ordinary process wait.
        std::uint64_t gen = 0;          ///< Process wait number, or independent control serial.
        std::uint64_t serial = 0;       ///< Changes when the record is reused.
        MonitorSpec spec;
        std::pmr::vector<EventBinding> eventBindings;
        std::vector<std::uint64_t> last;
        std::pmr::vector<HeapRoot> heapReads;
        std::pmr::vector<ActivationLease> activationLeases;
        std::pmr::vector<ActivationRegion> activationParts, activationReads;
        std::pmr::vector<W4> containerValue;
        bool hooked = false;
    };
    /// A reference to a monitor record from a slot or an event; stale when
    /// the record's serial has changed.
    struct MonitorRef {
        std::uint32_t id = 0;
        std::uint64_t serial = 0;
    };
    struct ActivationCapture {
        MonitorRef monitor;
        const std::pmr::vector<ActivationRegion>* reads = nullptr;
        ActivationCapture* previous = nullptr;
    };
    struct HeapCapture {
        MonitorRef monitor;
        const std::pmr::vector<HeapRoot>* reads = nullptr;
        HeapCapture* previous = nullptr;
    };
    struct Waiter {
        ProcessId process{0};
        std::uint64_t gen = 0;
        bool flushPoint = true;
        GuardFn guard = nullptr;
        void* guardFrame = nullptr;
    };
    struct NamedEvent {
        std::vector<Waiter> waiters;
        std::vector<MonitorRef> monitors;
        std::uint32_t waiterLimit = 0;  ///< Sizes that start a sweep (pushSwept).
        std::uint32_t monitorLimit = 0;
        std::uint64_t triggeredAt = UINT64_MAX;
        bool wasTriggered = false;
        bool managed = false;
    };
    /// An NBA's sampled destination and issuing process (SCHEDULER_SPEC.md 5).
    struct NbaRecord {
        SlotId slot{0};
        std::uint32_t elem = 0;
        std::uint32_t lsb = 0;
        std::uint32_t width = 0;
        // Narrow updates own their one or two sampled words inline. For
        // wider updates the first word indexes the stable time-slot arena.
        std::array<std::uint64_t, 2> sampled{};
        std::span<const std::uint64_t> payload(std::span<const std::uint64_t> arena) const {
            if (words <= sampled.size()) return {sampled.data(), words};
            return arena.subspan(sampled[0], words);
        }
        std::uint32_t words = 0;
        ProcessId origin = kNone;
        std::uint32_t raceBody = UINT32_MAX;
        /// A character of a string: no value words; the index (none when
        /// unknown) and the byte, applied to the string held then.
        bool stringChar = false;
        std::optional<std::int64_t> charIndex;
        std::uint8_t charByte = 0;
    };
    struct DelayedSlotNba : NbaRecord {
        std::vector<std::uint64_t> value;
    };
    /// Writes a string-character NBA into the string held now
    /// (SCHEDULER_SPEC.md 13).
    void writeStringChar(SlotId slot, std::uint32_t elem, std::optional<std::int64_t> index,
                         std::uint8_t byte);

    /// A slot that assign or force may hold. `base` and `value` are laid
    /// out like the slot's storage; `owner` has one entry per bit, element
    /// by element: the holding process, or kNoHolder.
    struct Held {
        bool strength = false;
        bool net = false;
        /// By bit, like `owner`: a continuous assignment drives it. Empty if
        /// none does.
        std::vector<bool> driven;
        /// A net's level Assign holds VPI deposits, which a driver's write
        /// that changes the net ends (VPI_SPEC.md, held net-write amendment).
        bool deposited = false;
        std::vector<std::uint64_t> base;
        std::vector<std::uint64_t> value[2];
        std::vector<ProcessId> owner[2];
        /// By bit, the strength that VPI gave with the value of a level, once
        /// it has given one.
        std::vector<std::optional<StrengthRange>> given[2];
    };
    /// A delayed driver: where it writes and its pending update, if any;
    /// gen numbers the update, so a dropped one is stale when it comes. It
    /// is 64 bits, as Event::gen is: a 32-bit one would come round to a
    /// dropped update's number in a long run (#36).
    struct DelayedDriver {
        SlotId slot{0};
        std::uint32_t elem = 0;
        std::uint32_t lsb = 0;
        std::uint32_t width = 0;
        bool pending = false;
        std::uint64_t gen = 0;
        std::vector<std::uint64_t> value;
        std::vector<DelayedSideUpdate> sides;
        std::vector<DelayedField> fields;  ///< Of a whole value; `value` holds their words.
    };
    static_assert(sizeof(DelayedDriver::gen) == sizeof(Event::gen));
    std::vector<DelayedDriver> drivers_;
    static constexpr std::uint32_t kNotHeld = UINT32_MAX;
    static constexpr ProcessId kNoHolder = kNone;
    /// The holder of a bit that VPI forces.
    static constexpr ProcessId kVpiHolder{UINT32_MAX - 1};
    /// The holder of a deposited bit of a net.
    static constexpr ProcessId kDepositHolder{UINT32_MAX - 2};
    StrengthPublication writeHeldNet(SlotBits target, std::span<const W4> value, NetWriteKind kind,
                                     std::optional<StrengthRange> strength) noexcept;
    static void give(Held& h, Hold level, std::uint64_t bit, std::optional<StrengthRange> strength);

    static constexpr std::uint64_t kWheel = 256;

    Context& ctx_;
    Store& store_;
    Counters& counters_;
    Limits limits_;
    SafePointHook safePoint_;
    void safePoint() noexcept;
    PulseHook pulseHook_;
    IslandStateHook islandState_;
    std::uint32_t runningKnownIsland_ = UINT32_MAX;
    void pulseRemoved(PulseKind kind, std::uint32_t id) noexcept;

    struct PathSpan {
        std::uint32_t first = 0, count = 0;
    };
    struct ModulePathState {
        ModulePathSpec spec;
        std::uint64_t time = 0;
        bool eligible = false;
        std::uint32_t conditionIndex = kNoModulePathCondition;
        std::uint32_t order = 0;  ///< Its place among the specs as given.
        /// The delay line of its source bit's net, if a timing check has
        /// one (O14): the path waits for a longer delayed signal (31.9.1).
        std::uint32_t line = kNoDelayLine;
    };
    /// A transition that a module-path origin has scheduled (P6 M2, O15).
    struct PathTransition {
        std::uint64_t time = 0;
        StrengthRange value;
    };
    struct ModulePathCondition {
        std::uint32_t id = 0;
        bool evaluated = false, enabled = false;
    };
    std::pmr::vector<ModulePathState> modulePaths_;
    std::pmr::vector<ModulePathCondition> modulePathConditions_;
    ModulePathEvaluator modulePathEvaluator_;
    std::pmr::vector<PathSpan> modulePathOrigins_, modulePathSources_;
    std::pmr::vector<std::uint32_t> modulePathSourceOrder_;
    /// Per origin: the time of the first scheduled transition, which waits
    /// in the origin's strength state, and the ones after it. Only limits
    /// below the delay leave more than one.
    std::pmr::vector<std::uint64_t> modulePathHeadTimes_;
    std::pmr::vector<std::pmr::vector<PathTransition>> modulePathLater_;
    std::pmr::vector<PathTransition> modulePathScratch_;
    std::pmr::vector<PulseKind> modulePathOutcomes_;
    bool modulePathsConfigured_ = false;
    /// The place in modulePaths_ of each row, by its order as given.
    std::pmr::vector<std::uint32_t> modulePathPlace_;
    /// P6 M7: the limits of the rows that a VPI write gave limits for each
    /// transition, by place; made on the first write.
    std::pmr::vector<ModulePathTransitionLimits> modulePathTransitionLimits_;
    std::pmr::vector<std::uint64_t> modulePathWrites_;  ///< As many, or none.
    struct PulseLimits {
        ModulePathPulseLimits rejectKind;
        std::uint64_t reject;
        ModulePathPulseLimits errorKind;
        std::uint64_t error;
    };
    /// The limits of one transition of a row, as pulseBelow takes them.
    PulseLimits pulseLimitsOf(const ModulePathState& path, unsigned transition) const noexcept;
    void captureModulePathSources(SlotId slot, std::uint32_t elem, std::uint32_t lsb,
                                  std::uint32_t width, const std::uint64_t* old,
                                  const std::uint64_t* now) noexcept;
    StrengthError driveModulePath(std::uint32_t origin, StrengthRange value) noexcept;
    /// After a module-path origin commits, schedule its next transition.
    void nextModulePathTransition(std::uint32_t origin) noexcept;
    /// Per origin, the index of its net delay in netDelays_, or UINT32_MAX.
    std::pmr::vector<std::uint32_t> netDelayOrigins_;
    std::pmr::vector<NetDelaySpec> netDelays_;
    StrengthError driveNetDelay(std::uint32_t origin, StrengthRange value) noexcept;

    std::vector<Process> processes_;
    /// Released places to reuse, and the number of records kept (10.8).
    std::vector<ProcessId> freeProcesses_;
    std::uint64_t kept_ = 0;
    std::uint64_t liveRuntime_ = 0;  ///< Unfinished runtime children, not retained records.
    std::uint64_t nextSerial_ = 0;
    /// A released place whose wait number reached this is not reused, so
    /// that the next process has room to count its waits (10.8).
    static constexpr std::uint64_t kReuseGenLimit = std::uint64_t{1} << 63;
    std::deque<Event> regions_[kNumRegions];
    std::optional<Rng> raceOrder_;
    bool raceNba_ = false;
    std::optional<std::uint64_t> raceKey(const Event&) const noexcept;
    void chooseRaceEvent(std::deque<Event>&);
    std::uint32_t occupiedRegions_ = 0;
    std::vector<std::vector<Future>> wheel_ = std::vector<std::vector<Future>>(kWheel);
    std::uint64_t wheelCount_ = 0;
    bool vpiStale_ = false;
    bool vpiContainers_ = false;
    std::vector<Future> heap_;  ///< 4-ary min-heap by (time, region, seq).
    std::vector<Future> due_;   ///< Scratch: the events due at one advance.
    std::uint64_t seq_ = 0;

    std::vector<SlotSubscriptions> subscriptions_;  ///< By slot.
    static constexpr std::uint32_t kAnySlot = UINT32_MAX - 1, kRiseSlot = UINT32_MAX - 2,
                                   kFallSlot = UINT32_MAX - 3, kBothSlot = UINT32_MAX - 4;
    struct PreparedArm {
        WaitItem item;
        std::uint32_t match;
        // All ones matches every change. Other nonzero masks select bits of any element.
        std::uint64_t anyBits;
    };
    std::vector<PreparedArm> preparedArms_;
    void deliverSubscriptions(SlotId s, const SlotLayout& layout, std::uint32_t elem,
                              std::uint32_t lsb, std::uint32_t width, const std::uint64_t* old,
                              const std::uint64_t* now);
    [[gnu::noinline]] void deliverShared(SlotId, const SlotLayout&, std::uint32_t elem,
                                         std::uint32_t lsb, std::uint32_t width,
                                         const std::uint64_t* old, const std::uint64_t* now);
    void deliverBound(const BoundArm&, std::uint64_t changed, SlotId, const SlotLayout&,
                      std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                      const std::uint64_t* old, const std::uint64_t* now);
    void sweepSubscriptions(SlotSubscriptions& list);
    void orderBoundArms(SlotSubscriptions&);
    void shareSlot(SlotSubscriptions&);
    void appendPreparedArm(SlotSubscriptions&, ProcessId, std::uint32_t match, std::uint64_t gen);
    bool preparedMatches(std::uint32_t match, SlotId s, const SlotLayout&, std::uint32_t elem,
                         std::uint32_t lsb, std::uint32_t width, const std::uint64_t* old,
                         const std::uint64_t* now);
    void appendSlotWait(ProcessId p, std::uint64_t gen, const WaitItem& item);
    struct ClockingState {
        struct Input {
            ClockingInput at;
            std::pmr::vector<std::uint64_t> sample;
            /// For a skew of d ticks: the value after static initialization,
            /// and the value at the end of each time step where it changed,
            /// back to d ticks before the current time.
            std::pmr::vector<std::uint64_t> initial;
            std::pmr::vector<std::pair<std::uint64_t, std::pmr::vector<std::uint64_t>>> history;
        };
        // Keep the single-event path allocation-free for the clock itself.
        ClockingTrigger first;
        std::pmr::vector<ClockingTrigger> alternatives;
        EventId event;
        std::pmr::vector<Input> inputs;
        std::pmr::vector<ClockingOutput> outputs;
        template <class Predicate> bool anyTrigger(Predicate test) const {
            if (test(first)) return true;
            for (const auto& trigger : alternatives)
                if (test(trigger)) return true;
            return false;
        }
        std::uint64_t occurred = 0;  ///< Clocking events so far, published or not.
        std::uint64_t count = 0;     ///< Those published.
        std::uint64_t last = 0;      ///< The time of the latest one, if count > 0.
    };
    std::pmr::vector<ClockingState> clocking_;
    /// One drive's bits: its order of execution, position and value words.
    struct ClockingBits {
        ClockingBits(std::uint64_t executed, std::uint32_t at, std::uint32_t bits,
                     std::pmr::vector<std::uint64_t> words) noexcept
            : order(executed), position(at), width(bits), value(std::move(words)) {}
        ClockingBits(const ClockingBits&) = delete;
        ClockingBits& operator=(const ClockingBits&) = delete;
        ClockingBits(ClockingBits&&) noexcept = default;
        ClockingBits& operator=(ClockingBits&& other) noexcept {
            order = other.order;
            position = other.position;
            width = other.width;
            // Every record uses this Scheduler's one heap resource.
            value.swap(other.value);
            return *this;
        }
        ~ClockingBits() = default;
        std::uint64_t order = 0;
        std::uint32_t position = 0;
        std::uint32_t width = 0;
        std::pmr::vector<std::uint64_t> value;
    };
    /// A drive waiting for its maturing event.
    struct ClockingPending {
        std::uint32_t block = 0;
        std::uint32_t output = 0;
        std::uint64_t matures = 0;
        ClockingBits bits;
    };
    /// The drives of one output due in one Re-NBA region, applied as one
    /// update in the order they executed.
    struct ClockingUpdate {
        explicit ClockingUpdate(std::pmr::memory_resource* memory) : drives(memory) {}
        ClockingUpdate(const ClockingUpdate&) = delete;
        ClockingUpdate& operator=(const ClockingUpdate&) = delete;
        ClockingUpdate(ClockingUpdate&&) noexcept = default;
        ClockingUpdate& operator=(ClockingUpdate&& other) noexcept {
            block = other.block;
            output = other.output;
            time = other.time;
            open = other.open;
            // Every record uses this Scheduler's one heap resource.
            drives.swap(other.drives);
            return *this;
        }
        ~ClockingUpdate() = default;
        std::uint32_t block = 0;
        std::uint32_t output = 0;
        std::uint64_t time = 0;
        bool open = false;
        std::pmr::vector<ClockingBits> drives;
    };
    std::pmr::vector<ClockingPending> clockingPending_;
    std::pmr::vector<ClockingUpdate> clockingUpdates_;
    std::uint64_t clockingOrder_ = 0;
    std::uint64_t clockingLastSlot_ = 0;
    bool clockingSlotSeen_ = false;
    void matureClocking(std::uint32_t block, std::uint32_t output, ClockingBits bits);
    void applyClocking(std::uint32_t update) noexcept;
    struct SampleState {
        SlotBits source;
        SlotId current;
        std::optional<SampleHistory> history;
        std::pmr::vector<std::uint64_t> scratch;
        bool ticked = false;
    };
    std::pmr::vector<SampleState> sampled_;
    std::pmr::vector<std::pmr::vector<std::size_t>> samplesByClock_, samplesByEvent_;
    template <class Match> void markHistories(std::span<const std::size_t> rows, Match matches);
    std::uint64_t sampledTime_ = 0;
    void sampleInputs();
    bool clockingSealed_ = false;
    bool clockingSampled_ = false;
    std::uint64_t clockingSampleTime_ = 0;
    bool hasClocking(SlotId slot) const noexcept;
    bool readClockingInput(ClockingState::Input&);
    void sampleClocking() noexcept;
    void publishClocking(std::uint32_t id) noexcept;
    /// Per-slot threshold for sweeping stale monitor entries (pushSwept).
    std::vector<std::uint32_t> slotMonitorLimit_;
    std::vector<Monitor> monitors_;
    std::uint32_t freeMonitors_ = kNone;
    std::vector<std::vector<MonitorRef>> slotMonitors_;  ///< By slot.
    std::uint64_t monitorSerial_ = 0;
    std::vector<NamedEvent> events_;
    struct PendingEventValue {
        ManagedEventPin pin;
        EventId event = kNone;
        std::uint64_t serial = 0;
        std::uint32_t next = kNone;
        bool pending = false;
    };
    std::pmr::vector<PendingEventValue> pendingEventValues_;
    std::uint32_t freeEventValue_ = kNone;
    EventCapture* eventCapture_ = nullptr;
    bool usedEventValues_ = false;
    ManagedEventResult<EventBinding> bindEventValue(EventValue value) noexcept;
    bool observesEvent(MonitorRef ref, EventId event) const;
    void attachEventMonitor(EventId event, MonitorRef ref);
    bool publishEventReads(std::uint32_t id, EventCapture& capture);
    void releaseEventValue(std::uint32_t id) noexcept;
    void deliverEventValue(const Event& event);
    std::vector<NbaRecord> slotNbas_;   ///< Updates without a delay, this slot.
    std::vector<std::uint64_t> arena_;  ///< Their values.
    /// The updates of slotNbas_ still waiting; at 0 the table and the arena
    /// are freed (SCHEDULER_SPEC.md 5).
    std::size_t waitingSlotNbas_ = 0;
    /// Adds an update to slotNbas_ and counts it (waiting, nba.slot_peak).
    void addSlotNba(NbaRecord n, Region r, std::uint64_t issue);
    std::vector<DelayedSlotNba> delayedNbas_;  ///< Updates with a delay.
    std::vector<std::uint32_t> freeDelayedNbas_;
    enum class NbaState : std::uint8_t { Free, Waiting, Ready, Executing };
    struct NbaField {
        SlotBits target;
        std::size_t offset = 0;
        std::uint32_t words = 0;
        std::optional<NbaStringChar> character;  ///< A string character: no words.
        std::uint32_t property = kNone;
        std::uint32_t event = kNone;
    };
    struct CapturedProperty {
        ObjectPin owner;
        ObjectRef target;
        std::pmr::vector<W4> value;
        bool handle = false;  ///< value names a string or an object.
    };
    struct CapturedNba {
        explicit CapturedNba(std::pmr::memory_resource* memory)
            : fields(memory), value(memory), properties(memory), events(memory) {}
        NbaState state = NbaState::Free;
        ProcessId origin = kNone;
        Group group = Group::Active;
        std::uint64_t issue = 0;
        std::uint64_t due = 0;
        std::uint64_t serial = 0;
        std::uint32_t next = kNone;
        std::uint32_t control = kNone;
        std::pmr::vector<NbaField> fields;
        std::pmr::vector<std::uint64_t> value;
        std::pmr::vector<CapturedProperty> properties;
        std::pmr::vector<EventBinding> events;
    };
    std::pmr::vector<CapturedNba> capturedNbas_;
    std::uint32_t freeCapturedNba_ = kNone;
    std::uint64_t nextNbaIssue_ = 1;
    [[nodiscard]] bool liveNba(NbaTicket ticket, NbaState state) const noexcept;
    void releaseCapturedNba(std::uint32_t index) noexcept;
    void cancelCapturedNbas() noexcept;
    void deliverCapturedNba(NbaTicket ticket);
    void enqueueNba(Region region, Event event, std::uint64_t issue);
    bool hasNbaRuns_ = false;
    void expandNbaRuns();
    enum class NbaEventState : std::uint8_t { Free, Active, Retiring, Releasing };
    struct NbaBoundItem {
        bool named = false;
        bool monitored = false;
        WaitItem slot;
        EventBinding binding;
        MonitorRef monitor;
        GuardFn guard = nullptr;
        void* frame = nullptr;
    };
    struct NbaEventRecord {
        explicit NbaEventRecord(std::pmr::memory_resource* memory)
            : remaining(memory), items(memory), slots(memory), events(memory), monitors(memory) {}
        NbaEventState state = NbaEventState::Free;
        std::uint64_t serial = 0, issue = 0;
        std::uint32_t next = kNone, callbacks = 0;
        ProcessId origin = kNone;
        NbaTicket payload;
        SafePointHook release;
        bool managed = false, ready = false;
        std::pmr::vector<std::uint64_t> remaining;
        std::pmr::vector<NbaBoundItem> items;
        std::pmr::vector<std::uint32_t> slots, events;
        std::pmr::vector<MonitorRef> monitors;
    };
    std::pmr::vector<NbaEventRecord> nbaEvents_;
    std::pmr::vector<std::pmr::vector<NbaEventTicket>> nbaEventSlots_, nbaEventNames_;
    std::uint32_t freeNbaEvent_ = kNone;
    std::uint64_t liveNbaEvents_ = 0, callbackReleaseEpoch_ = 0;
    bool cancelingNbaEvents_ = false;
    [[nodiscard]] bool liveNbaEvent(NbaEventTicket ticket) const noexcept;
    void finishNbaEvent(NbaEventTicket ticket, bool ready) noexcept;
    void releaseNbaEvent(NbaEventTicket ticket) noexcept;
    void endNbaEventCallback(NbaEventTicket ticket) noexcept;
    void notifyNbaSlot(SlotId slot, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                       const std::uint64_t* old, const std::uint64_t* now) noexcept;
    void notifyNbaNamed(EventId event) noexcept;
    enum class NbaSource : std::uint8_t { Slot, Named, Monitors };
    struct NbaMonitorNotice {
        explicit NbaMonitorNotice(std::pmr::memory_resource* memory) : monitors(memory) {}
        std::pmr::vector<MonitorRef> monitors;
        std::uint64_t serial = 0;
        std::uint32_t next = kNone;
        bool pending = false;
    };
    std::pmr::vector<NbaMonitorNotice> nbaNotices_;
    std::pmr::vector<MonitorRef> nbaHeapPending_;
    std::uint32_t freeNbaNotice_ = kNone;
    void queueNbaMonitorNotice(std::pmr::vector<MonitorRef>& monitors);
    void deliverNbaMonitorNotice(MonitorRef notice);
    void releaseNbaMonitorNotice(std::uint32_t index) noexcept;
    void cancelNbaMonitorNotices() noexcept;
    void matchNbaEvents(std::pmr::vector<NbaEventTicket>& candidates, NbaSource kind,
                        std::uint32_t source, std::uint32_t elem, std::uint32_t lsb,
                        std::uint32_t width, const std::uint64_t* old, const std::uint64_t* now,
                        std::span<const MonitorRef> monitors = {});
    void initializeNbaMonitors(NbaEventTicket ticket);
    void notifyNbaMonitors(std::span<const MonitorRef> monitors);
    [[nodiscard]] bool nbaMonitorDepends(MonitorRef monitor, NbaSource kind, std::uint32_t source,
                                         std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                                         std::span<const MonitorRef> monitors) const;
    void cancelManagedNbaEvents() noexcept;
    bool clockConditionMatches(const ModulePathEvaluator& evaluator, std::uint32_t id);
    static bool slotEventMatches(const WaitItem& item, SlotId slot, const SlotLayout& layout,
                                 std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                                 const std::uint64_t* old, const std::uint64_t* now);
    std::vector<std::uint64_t> old_;  ///< Scratch: an element before a write.
    std::vector<std::uint64_t> now_;  ///< Scratch: the element after it.
    /// A change of a watched slot, or a trigger, made while the kernel walks
    /// its lists of waiters and monitor records: by an eval or guard
    /// function, which may write the variables of the functions it calls
    /// and trigger events. It is announced when the outermost walk ends, so
    /// that no list changes under a walk (RUNTIME_ABI.md 5).
    struct LateChange {
        bool canceled = false;
        bool trigger = false;
        bool heap = false;
        bool nba = false;
        MonitorRef monitor;
        EventId event{0};
        ManagedEventPin eventPin;
        SlotId slot{0};
        std::uint32_t elem = 0;
        std::uint32_t lsb = 0;
        std::uint32_t width = 0;
        std::vector<std::uint64_t> old;
        std::vector<std::uint64_t> now;
    };
    void prepareSampleChange(std::pmr::vector<LateChange>& changes, SlotId target,
                             std::span<const std::uint64_t> value);
    void publishSampleChanges(std::pmr::vector<LateChange>& changes, std::size_t writes);

    std::pmr::vector<LateChange> lateChanges_;
    std::uint32_t walking_ = 0;          ///< Walks in progress.
    bool draining_ = false;              ///< lateChanges_ is being announced.
    std::vector<std::uint32_t> heldOf_;  ///< By slot: its row in held_; empty if none is marked.
    std::vector<Held> held_;
    /// The parts of variables that continuous assignments drive
    /// (noteDriven), by slot once markHeld has looked.
    std::vector<SlotPart> driven_;
    bool drivenSorted_ = true;
    std::vector<bool> heldNets_;          ///< By slot: noteHeldNet; empty if none.
    std::vector<std::uint64_t> shown_;    ///< Scratch: a held part's value.
    std::vector<std::uint64_t> scratch_;  ///< Scratch: a monitor's new value.
    // A process that shows parts when they change: the $monitor, or a
    // file monitor, with the files it prints to.
    struct DisplayMonitor {
        explicit DisplayMonitor(std::pmr::memory_resource* memory) : heapReads(memory) {}
        DisplayMonitor(const DisplayMonitor&) = delete;
        DisplayMonitor& operator=(const DisplayMonitor&) = delete;
        DisplayMonitor(DisplayMonitor&&) noexcept = default;
        DisplayMonitor& operator=(DisplayMonitor&& other) noexcept {
            process = other.process;
            parts = std::move(other.parts);
            due = other.due;
            to = std::move(other.to);
            reads = other.reads;
            // Every record uses this Scheduler's one heap resource.
            heapReads.swap(other.heapReads);
            serial = other.serial;
            strengthReads = std::move(other.strengthReads);
            strengthWatches = std::move(other.strengthWatches);
            return *this;
        }
        std::vector<SlotBits> strengthReads;
        std::vector<StrengthWatchToken> strengthWatches;
        ProcessId process = kNoHolder;
        std::vector<SlotPart> parts;
        bool due = false;  ///< To run at the end of this time slot.
        FileTargets to;
        DisplayReadSpec reads;
        std::pmr::vector<HeapRoot> heapReads;
        std::uint64_t serial = 0;
    };
    // The $monitor and the file monitors in the order made; by slot, how
    // many of their parts are in it; whether monitoring is on.
    DisplayMonitor monitor_;
    std::vector<DisplayMonitor> fileMonitors_;
    /// The file monitors that ended in the Postponed region, whose frames
    /// the tier has not released yet (SYSTEM_TASKS.md 6.2).
    std::vector<EndedProcess> endedFileMonitors_;
    std::vector<std::uint32_t> monitorSlot_;
    struct CoverageClock {
        CoverageRead clock;
        bool positive = true;
        unsigned level = 0;
        std::vector<ClockedCoverageItem> items;
        std::vector<SlotId> observedSlots;
        std::vector<std::vector<std::uint32_t>> hits;
        std::vector<std::vector<std::uint8_t>> guardBits;
        std::vector<CoverageSample> samples;
    };
    std::map<Coverage::Handle, CoverageClock> coverageClocks_;
    /// Why every attempt of a property ends, as VPI tells it.
    enum class AttemptEnd : std::uint8_t { None, Disabled, Killed, Discarded };
    struct Property {
        PropertyBinding binding;
        PropertyCounts counts;
        std::vector<SlotId> observed;
        std::vector<unsigned> levels;  ///< Of the clocks that are slots.
        std::optional<PropertyEngine> engine;
        /// The instants that Observed has yet to evaluate: the clocks that
        /// tick at each. Only a clock that ticks again begins another one.
        std::vector<std::uint64_t> instants;
        std::uint64_t leading = 0;  ///< Those of the last one that began attempts.
        /// The action controls of the attempts from each number on: an
        /// attempt keeps those its site had when it started (20.11).
        std::vector<std::pair<std::uint64_t, std::uint8_t>> actions;
        /// With VPI: when the attempts from each number on began.
        std::vector<std::pair<std::uint64_t, std::uint64_t>> begun;
        /// What happened since the last tick of the global clock, which VPI
        /// is told at the next one (39.4.2.1).
        std::vector<AssertionEvent> told;
        /// The instances that matured and wait for the clock (16.14.6): how
        /// many have no captured values, and the values of the others.
        std::size_t matured = 0;
        std::vector<std::vector<std::uint64_t>> maturedWith;
        /// The time of the last event of the leading clock, how many it had,
        /// and how many of them were evaluated.
        std::uint64_t evaluatedAt = UINT64_MAX;
        std::uint64_t ticks = 0, evaluated = 0;
        /// One instant: the clocks that tick, and the attempts that begin.
        struct Step {
            std::uint64_t ticks = 0;
            std::size_t plain = 0;
            std::vector<std::vector<std::uint64_t>> captured;
            std::uint8_t site = 0;  ///< The state of its site.
            bool late = false;      ///< Only for the instances that matured late.
            // Of a step that waits for the next tick of the global clock.
            bool disabled = false;  ///< The disable condition held (16.12).
            /// Only the end of every attempt.
            AttemptEnd ends = AttemptEnd::None;
            std::optional<std::uint64_t> only{};  ///< Of those that began then.
            std::uint64_t time = 0;
            std::vector<std::uint64_t> kept;
        };
        std::deque<Step> steps;  ///< Those that wait, the oldest first.
        /// The assume sets it is in (17.7.2), and the predicates it tests.
        std::vector<std::uint32_t> freeSets, guards;
        /// A process in an `expect` (16.17).
        struct Expect {
            ProcessId process;
            std::uint64_t gen;    ///< Of its wait.
            std::uint64_t after;  ///< It begins at the clock event after this many.
            std::vector<std::uint64_t> captured;
            void (*ended)(void*, ExpectEnd);
            void* frame;
            std::optional<std::uint64_t> attempt{};
        };
        std::vector<Expect> expects;
    };
    std::vector<PropertyEngine::Resolved> propertyResolved_;
    std::vector<PropertyEngine::Call> propertyCalls_;
    std::vector<PropertyEngine::Step> propertySteps_;
    struct PendingPropertyCall {
        std::uint32_t property = 0, item = 0;
        std::vector<std::uint64_t> valuation;
        std::optional<bool> pass;  ///< An action, not the call of an item.
    };
    std::vector<PendingPropertyCall> pendingPropertyCalls_;
    std::vector<std::uint32_t> freePropertyCalls_;
    std::vector<Property> properties_;
    std::vector<std::vector<std::uint32_t>> propertiesByInput_, propertiesByEvent_;
    std::vector<std::uint32_t> abortable_;  ///< The properties with asynchronous aborts.
    /// Free variables of checkers (17.7.2).
    struct FreeSet {
        FreeSetBinding binding;
        /// The first of the sets that are solved with it, as an assumption of
        /// one is in the other: those of a checker and of the checkers in it.
        std::uint32_t group = 0;
        bool due = false;        ///< A clock event of the set occurred.
        bool scheduled = false;  ///< Of the first set: the group will be solved.
    };
    std::vector<FreeSet> freeSets_;
    std::vector<std::uint32_t> unclockedFreeSets_;  ///< Those without assumptions.
    void freeSetDue(std::uint32_t set);
    void solveFreeSets(std::uint32_t group);
    class FreeTrial;
    void readSample(SampleState& row);
    bool hasPropertyInput(SlotId slot) const {
        return slot.index() < propertiesByInput_.size() &&
               !propertiesByInput_[slot.index()].empty();
    }
    void publishPropertyCounts();

    // Timing checks (timing_check.cpp).
    struct TimingRole {
        std::uint64_t last = 0, prev = 0;  ///< The latest event, and the one before its slot.
        bool hasLast = false, hasPrev = false;
        bool unreported = false;  ///< A timecheck event at `unreportedAt` that did not violate.
        std::uint64_t unreportedAt = 0;
    };
    struct TimingCheckState {
        TimingCheckSpec spec;
        TimingRole reference, data;
        bool stamped = false;  ///< `$width` and `$period`: the edge at `stamp`.
        std::uint64_t stamp = 0;
        bool active = false;  ///< Skew checks: a window opened at `window`.
        bool timer = false;   ///< The window's timer is scheduled.
        bool windowData = false;
        std::uint64_t window = 0;
        std::uint64_t generation = 0;
        bool open = false;  ///< `$nochange`: the level since `leading`.
        std::uint64_t leading = 0;
        /// `$nochange`: the level ended at `trailing`; the window lasts until
        /// `trailing` plus the end offset in force when a data event comes.
        bool closing = false;
        std::uint64_t trailing = 0;
        /// A skew window that a timer closes: the limit it opened with.
        std::int64_t windowLimit = 0;
        /// P6 M6 step 2b: the limits as written, the terminals' original
        /// slots, and the check's group (an index of timingGroups_).
        std::int64_t written[2] = {0, 0};
        std::uint64_t writes = 0;
        SlotId referenceOriginal{0}, dataOriginal{0};
        std::uint32_t group = UINT32_MAX;
    };
    /// A delay line (P6 M6 step 2b), with the delays of its bits in force
    /// and the bits that go through its queue.
    struct TimingLine {
        DelayLineSpec spec;
        std::uint32_t width = 0;
        std::vector<std::uint64_t> delays;
        std::vector<std::uint64_t> mask;
    };
    struct TimingEvent {
        std::uint32_t check = 0;
        bool reference = true;
        std::uint8_t transition = 0;
    };
    std::pmr::vector<TimingCheckState> timingChecks_;
    std::pmr::vector<PathSpan> timingSources_;
    std::pmr::vector<std::uint32_t> timingSourceOrder_;  ///< check * 2 + (data ? 1 : 0)
    std::pmr::vector<TimingEvent> timingPending_;
    ModulePathEvaluator timingEvaluator_;
    TimingViolationHook timingHook_;
    std::pmr::vector<TimingLine> timingLines_;
    /// P6 M6 step 3: each gate's table, and whether it has been written.
    struct GateState {
        GateDelaySpec spec;
        std::uint64_t writes = 0;
    };
    std::pmr::vector<GateState> gates_;
    /// P6 M6 steps 4 and 5: each load point, its drivers (a span of
    /// loadPointDrivers_; spec.drivers is empty), what it last published,
    /// whether it has been written itself, the load points just inside it
    /// (spans of loadPointChildOrder_), for each strength origin whether it
    /// is a load point's that publishes at once, and the load points of
    /// each strength component (spans of componentLoadOrder_).
    struct LoadPointState {
        LoadPointSpec spec;
        PathSpan drivers;
        std::optional<StrengthRange> published;
    };
    std::pmr::vector<LoadPointState> loadPoints_;
    std::pmr::vector<std::uint32_t> loadPointDrivers_;
    std::pmr::vector<PathSpan> componentLoadPoints_;
    std::pmr::vector<std::uint32_t> componentLoadOrder_;
    /// Publish the load points of a strength component just resolved,
    /// forced or deposited (Scheduler::configureLoadPoints).
    void publishLoadPoints(std::uint32_t component) noexcept;
    void publishLoadPoint(std::uint32_t point) noexcept;
    /// Publish the load points inside that of a strength node, which show a
    /// force on it.
    void publishLoadPointsInside(std::uint32_t point) noexcept;
    /// The load point that publishes on each strength node, and whether a
    /// force has been on one with load points inside.
    std::pmr::vector<std::uint32_t> loadPointOfNode_;
    bool loadPointForced_ = false;
    std::pmr::vector<PathSpan> loadPointChildren_;
    std::pmr::vector<std::uint32_t> loadPointChildOrder_;
    std::pmr::vector<std::uint8_t> loadPointPassing_;
    std::pmr::vector<PathSpan> timingGroups_;           ///< Spans of timingGroupOrder_.
    std::pmr::vector<std::uint32_t> timingGroupOrder_;  ///< The checks of each group, in order.
    NegativeTimingHook negativeTimingHook_;
    NegativeTimingFailure solveTimingGroup(std::uint32_t group) noexcept;
    void applyTimingLine(TimingLine& line, const std::vector<std::uint64_t>& delays);
    /// Names in each module path the delay line of its source bit's net.
    void linkModulePathLines() noexcept;
    /// The delay of a path's source bit on its delay line, 0 with none.
    std::uint64_t modulePathLineDelay(const ModulePathState& path) const noexcept;
    std::uint64_t timingViolations_ = 0;
    std::uint64_t timingTimers_ = 0;       ///< Scheduled timers not yet run or dropped.
    std::uint64_t timingStaleTimers_ = 0;  ///< Of those, the timers of closed windows.
    void closeTimingWindow(TimingCheckState& c) noexcept;
    void scheduleTimingTimer(std::uint32_t check, std::uint64_t delay);
    void dropStaleTimingTimers();
    bool onlyTimingTimers() const noexcept;
    static bool timingLatestBefore(const TimingRole& role, std::uint64_t now,
                                   std::uint64_t& at) noexcept;
    static void timingStamp(TimingRole& role, std::uint64_t now) noexcept;
    void captureTimingChecks(SlotId slot, std::uint32_t elem, std::uint32_t lsb,
                             std::uint32_t width, const std::uint64_t* old,
                             const std::uint64_t* now) noexcept;
    void runTimingChecks() noexcept;
    void timingTimer(std::uint32_t check, std::uint64_t generation) noexcept;
    void timingEvent(std::uint32_t check, bool reference, std::uint8_t transition, bool enabled,
                     bool checkEnabled);
    void timingViolation(std::uint32_t check, const TimingViolation& violation) noexcept;
    void publishTimingCounts();
    unsigned propertyClockLevel(SlotId) const;
    void propertyInputChanged(SlotId);
    void evaluateProperty(std::uint32_t, bool late);
    void matureProperty(std::uint32_t, std::vector<std::uint64_t>);
    /// A clock event of a property, evaluated in Observed (16.5.2).
    void tickProperty(std::uint32_t id, std::uint32_t clock);
    void keepStep(Property& state, Property::Step step);
    void takeKeptSteps(std::uint32_t id);
    void takeStep(std::uint32_t id, const Property::Step& step);
    /// The step of a property at a time step in which none of its clocks
    /// ticks and the condition of an asynchronous abort holds (16.12.14).
    void abortProperty(std::uint32_t id);
    void endAttempts(Property& property, AttemptEnd how);
    void killAttempt(Property& property, std::uint64_t start, std::uint64_t time);
    static std::uint64_t pendingAttempts(const Property& property);
    /// How many events of a clocking block with this event are not published.
    std::uint64_t unpublished(EventId event) const;
    /// Resumes the processes whose attempts a disable has ended.
    void endDisabledExpects(std::uint32_t);
    void endExpect(Property::Expect&, ExpectEnd);
    void schedulePropertyCall(PendingPropertyCall);
    void propertyCall(std::uint32_t);
    std::vector<std::vector<Coverage::Handle>> coverageSlotClocks_;
    std::map<std::uint64_t, std::vector<Coverage::Handle>> coverageCellClocks_;
    bool hasCoverageClock(SlotId s) const {
        return s.index() < coverageSlotClocks_.size() && !coverageSlotClocks_[s.index()].empty();
    }
    W4 readCoverage(const CoverageRead& binding);
    void sampleCoverageClocks(std::span<const Coverage::Handle> clocks);
    bool monitorOn_ = true;
    // The files of the strobes with a descriptor of this time slot (a
    // Postponed event's gen is 1 + its row; 0 for standard output), and
    // those of the run in progress.
    std::vector<FileTargets> strobeTargets_;
    const FileTargets* printingTo_ = nullptr;

    bool ending_ = false;
    EndReason reason_ = EndReason::Quiescent;
    int level_ = 1;
    std::uint64_t time_ = 0;
    RaceHook raceHook_;
    std::uint32_t raceBody_ = UINT32_MAX;
    std::vector<std::uint32_t> raceSlots_;
    void observeRaceSlot(SlotId slot, std::uint32_t elem) const noexcept;
    Group evaluationGroup_ = Group::Active;
    std::uint64_t movesThisSlot_ = 0;
    std::uint64_t eventsThisSlot_ = 0;
    Region executingRegion_ = Region::Active;
    const volatile std::sig_atomic_t* interruptFlag_ = nullptr;
    bool interruptTaken_ = false;
    std::uint64_t wallTimeLimit_ = 0;
    std::chrono::steady_clock::time_point wallStarted_{};
    bool runningFinal_ = false;
    StopAction stopAction_ = StopAction::Finish;
    StopDialogue* stopDialogue_ = nullptr;
    bool suspended_ = false;  ///< $stop waits for the dialogue.
    bool ignoredStopStatistics_ = false;
    std::string error_;
    bool postponed_ = false;      ///< The Postponed region is running (2.2).
    bool preActiveDone_ = false;  ///< The Pre-Active region of the time slot has run.
    bool slotBegun_ = false;      ///< runSlot has begun at the current time.
    bool embeddedOpen_ = false;   ///< An embedded model's slot is open.
    SafePointHook firstNba_;      ///< Armed during an embedded settle.
    bool overflow_ = false;       ///< A delay went past the largest time (8).
    std::string endNote_;
    bool memoryRanOut_ = false;            ///< outOfMemory() ended the run.
    std::vector<ProcessId> pendingOrder_;  ///< Processes that got a pending report.
    /// Processes with a report to confirm in the Observed region.
    std::uint32_t pendingProcesses_ = 0;
    std::vector<PendingReport> deferredCalls_;  ///< Confirmed calls, until they run.
    std::vector<std::uint32_t> freeDeferred_;

    bool begun_ = false;
    CounterId cTimeSlots_{0}, cTimeAdvances_{0}, cActiveLoops_{0}, cReactiveLoops_{0};
    CounterId cEvents_[kNumRegions] = {};
    CounterId cWakeups_{0}, cCreated_{0}, cFinished_{0}, cKeptPeak_{0}, cNbaSlotPeak_{0},
        cWrites_{0}, cChanges_{0}, cNbaScheduled_{0};
    CounterId cSubscriptions_{0}, cMonitorEvals_{0}, cEndTime_{0}, cEndReason_{0};

    void begin();
    /// Resumes a process. `flushPoint`: whether resuming empties its queue of
    /// pending reports (SCHEDULER_SPEC.md 15.4).
    ProcessId addProcessRecord(ResumeFn fn, void* frame, Group group, bool count);
    struct DirtyMember {
        std::uint32_t level, process;
        std::uint64_t order, generation, iteration;
        bool operator<(const DirtyMember& other) const noexcept {
            if (level != other.level) return level > other.level;
            if (iteration != other.iteration) return iteration > other.iteration;
            return order > other.order;
        }
    };
    /// Clocked members of one level function that run together (class Levels).
    struct ClockedRow {
        std::uint64_t order;
        std::uint32_t level, pass, row;
    };
    struct IslandBatch {
        std::vector<DirtyMember> dirty;
        std::vector<ClockedRow> rows;  ///< In order; those from nextRow on are still to run.
        std::size_t nextRow = 0;
        bool marked = false;  ///< Members wait as bits or in rows (class Levels).
        // A strictly ordered batch can consume a prefix without sifting.
        std::size_t first = 0;
        bool ordered = false;
        std::uint32_t island = UINT32_MAX;
        unsigned phase = 0;
    };
    class IslandPool;
    std::unique_ptr<IslandPool> parallel_;
    class Levels;
    /// Every structural change of the observers of a slot comes here.
    void observersChanged(SlotSubscriptions& list);
    ParallelActivity parallelActivity_;
    bool parallelPending_ = false;
    struct ClockDomain {
        const kirima_clock_domain_v2* entry = nullptr;
        std::vector<ClockMember> members;
        std::vector<kirima_clock_value_v2> inputs;
        std::vector<kirima_clock_record_v2> records;
        std::uint32_t producer = 0, island = 0, next = 0, count = 0;
        bool check = false, single = false;
        bool (*ready)(void*) = nullptr;
        void* host = nullptr;
        std::optional<std::uint64_t> time;
    };
    std::optional<ClockDomain> clockDomain_;
    void beginClockEdge(ClockDomain&, const IslandBatch& pending, FusionCounts& counts);
    void executeClockMember(ClockDomain&, ProcessId p);
    struct CombStep {
        CombMember member;
        std::uint64_t consumers = 0;
        std::vector<kirima_fusion_edge> partial;
        std::uint64_t observationGeneration;
        [[nodiscard]] std::uint64_t woken(std::uint64_t changed) const {
            auto result = consumers;
            for (const auto& [bits, members] : partial)
                if (changed & bits) result |= members;
            return result;
        }
    };
    std::vector<CombStep> combSteps_;
    std::vector<std::uint64_t> combOffsets_;
    std::vector<kirima_fusion_step> combEdges_;
    const kirima_fusion_body* combFusion_ = nullptr;
    const kirima_fusion_body* knownCombFusion_ = nullptr;
    std::size_t combTraceCapacity_ = 0;
    bool reportFusion_ = false;
    std::vector<FusionRegion> fusionRegions_;
    std::vector<std::uint32_t> fusionIndex_;
    void indexRegions();
    FusionRegion* fusionFor(std::uint32_t island);
    // Valid only while a single eligible clocked Active entry executes.
    FusionCounts* issuingRun_ = nullptr;
    std::size_t firstIssueSlot_ = 0;
    std::uint32_t countedRun_ = UINT32_MAX;
    bool (*combHostReady_)(void*) = nullptr;
    void* combHost_ = nullptr;
    const CombStep* writingComb_ = nullptr;
    std::uint64_t readyComb_ = 0;
    void evaluateCombGroup(std::uint32_t batch, FusionRegion& region);
    void evaluateFusedComb(const kirima_fusion_body&, std::uint64_t ready, FusionCounts& counts);
    struct FusionCheck {
        bool active = false;
        std::array<std::vector<std::uint64_t>, 2> domains;
        std::vector<kirima_fusion_write> records;
        struct Hit {
            std::uint32_t rank, point;
            std::vector<std::uint64_t> states;
        };
        std::vector<Hit> hits;
        std::size_t nextHit = 0;
        std::uint64_t remaining = 0, count = 0, consumed = 0;
        std::uint64_t writes = 0, changes = 0, subscriptions = 0, wakeups = 0;
        std::uint64_t waitOrder = 0;
        SlotId output = kNone;
        std::uint32_t row = 0, rank = 0;
    };
    FusionCheck fusionCheck_;
    void startFusionCheck(const kirima_fusion_body& body, std::uint64_t ready,
                          FusionCounts& counts);
    void checkFusionMember(ProcessId process);
    void failFusionCheck(SlotId slot);
    void failFusionHit(std::optional<std::uint32_t> expected);
    void rearmComb(ProcessId process);
    bool reportIslandStates_ = false;
    std::vector<IslandStateCounts> islandStates_;
    std::vector<bool> registeredIslands_;
    std::vector<IslandBatch> islandBatches_;
    std::vector<std::uint32_t> freeBatches_;
    std::uint32_t runningBatch_ = UINT32_MAX;
    std::uint64_t islandOrder_ = 0;
    /// The slots that changed in the last two rounds that the limit allows.
    struct IterationHistory {
        std::uint64_t time = UINT64_MAX;
        std::vector<SlotId> previous, last;
        bool changedTwice = false;  ///< One slot changed twice within either round.
    };
    std::vector<IterationHistory> iterationHistory_;
    std::vector<std::string> iterationNames_;
    std::uint32_t activeComponent_ = UINT32_MAX, activeMember_ = UINT32_MAX;
    std::uint64_t activeRound_ = 0;
    bool enterIteration(std::uint32_t component, const DirtyMember& member);
    void recordIterationChange(SlotId slot);
    CounterId cIslands_{0}, cIslandMembers_{0}, cIslandEvals_{0}, cIslandKnown_{0},
        cMemberEvals_{0};
    void wakeIslandMember(ProcessId p, bool event);
    /// The batch that takes the next wake-up of an island: the last one, or a new one.
    std::uint32_t batchOf(std::uint32_t island, unsigned phase);
    std::uint32_t islandBatch(std::uint32_t island);
    /// An update of the time slot has been applied. After the last one their tables are empty.
    void nbasApplied(std::size_t count);
    void evaluateIsland(std::uint32_t batch);
    void executeMember(ProcessId process);
    void wake(ProcessId p, bool flushPoint);
    /// What a suspended process waited for is over: it goes on when resumed.
    void endSuspendedWait(ProcessId p, bool flushPoint);
    /// Puts pendingOrder_ in creation order (15.4, 10.8).
    void sortPending();
    static constexpr std::uint32_t regionBit(Region r) {
        return std::uint32_t{1} << static_cast<unsigned>(r);
    }
    void enqueueRegion(Region r, const Event& event) {
        regions_[static_cast<int>(r)].push_back(event);
        occupiedRegions_ |= regionBit(r);
    }
    void schedule(Region r, Event e, std::uint64_t delay);
    void pushFuture(const Future& f);
    void pushHeap(const Future& f);
    [[nodiscard]] bool futureEmpty() const { return wheelCount_ == 0 && heap_.empty(); }
    bool advance(const std::uint64_t* horizon);
    void dispatchThrough(const std::uint64_t* horizon);
    /// Deep checks (docs/notes/deep-checks.md): false, after fail(), when an
    /// invariant does not hold.
    bool checkFutureEvents();
    bool checkValueForm(SlotId s, std::uint32_t elem, const std::uint64_t* now) noexcept;
    bool checkProcesses();
    bool checkSubscriptions();
    bool checkNbaHeapActivations();
    /// Scratch marks of the deep checks, kept to reuse their storage.
    std::vector<std::uint8_t> deepReleased_, deepAhead_;
    void runSlot();
    void openSlot();
    void settleSlot();
    void closeSlot();
    void runIfOccupied(Region r);
    void runRegion(Region r);
    bool anyEvents(Region first, Region last) const;
    [[nodiscard]] std::optional<Region> firstOccupied(Region first, Region last) const;
    bool moveFirst(Region first, Region last, Region to);
    void execute(const Event& e);
    void runPostponed(ProcessId p, const FileTargets* to = nullptr);
    void runDisplayMonitor(std::uint64_t serial, ProcessId p, const FileTargets* to,
                           DisplayReadSpec reads);
    void clearDisplayReads(DisplayMonitor& monitor) noexcept;
    void runHeapDisplayMonitor(std::uint64_t, ProcessId, const FileTargets*, DisplayReadSpec);
    static void displayStrengthChanged(void*, SlotBits, std::span<const StrengthRange>,
                                       std::span<const StrengthRange>) noexcept;
    std::vector<SlotBits>* displayStrengthReads_ = nullptr;
    void retainHeapHook();
    void releaseHeapHook() noexcept;
    void countMonitorParts(const DisplayMonitor& m, bool add);
    void markDue(DisplayMonitor& m, SlotId s, std::uint32_t elem, std::uint32_t lsb,
                 std::uint32_t width, const std::uint64_t* old, const std::uint64_t* now);
    /// Announces a change of bits [lsb, lsb + width) of element elem of s
    /// from `old` to `now` (whole elements) to its waiters and monitors.
    void notify(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                const std::uint64_t* old, const std::uint64_t* now);
    /// A walk of the lists of waiters or monitor records begins or ends;
    /// the end of the outermost one announces the late changes.
    void beginWalk() { ++walking_; }
    void endWalk() {
        if (--walking_ == 0 && !draining_ && !lateChanges_.empty()) drainLateChanges();
    }
    void drainLateChanges();
    bool writeObserved(SlotBits at, const std::uint64_t* value, bool watched, bool pathSource);
    /// write() without looking at holds.
    bool writeRaw(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                  const std::uint64_t* value);
    /// Gives bits [lsb, lsb + width) of element elem of a held slot the
    /// value of their highest hold, or of the ordinary writes. Returns
    /// whether the value changed.
    bool showHeld(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width);
    void evaluateMonitor(std::uint32_t id);
    /// Starts an event control on an expression anew from the present value.
    void restartMonitor(std::uint32_t id);
    bool evalMonitorValue(std::uint32_t id, std::span<std::uint64_t> out);
    bool evalMonitorBody(std::uint32_t id, std::span<std::uint64_t> out);
    static void changedHeap(void* frame, HeapRoot root) noexcept;
    static void changedActivation(void* frame, const ActivationAccess& access) noexcept;
    bool prepareActivationReads(std::uint32_t id);
    void heapLimit(ProcessId p = kNoHolder) noexcept;
    std::vector<MonitorRef> heapMonitors_;
    std::uint32_t heapMonitorLimit_ = 0;
    std::size_t heapMonitorCount_ = 0;
    HeapHook previousHeapHook_;
    ActivationHook previousActivationHook_;
    ActivationCapture* activationCapture_ = nullptr;
    HeapCapture* heapCapture_ = nullptr;
    bool heapMonitorLimited_ = false;
    ProcessId heapMonitorProcess_ = kNoHolder;
    [[nodiscard]] bool live(MonitorRef r) const {
        return r.id < monitors_.size() && monitors_[r.id].serial == r.serial &&
               (monitors_[r.id].control == kNone ||
                liveNbaEvent({monitors_[r.id].control, monitors_[r.id].gen}));
    }
    std::uint32_t allocateMonitor();
    void activateMonitor(std::uint32_t id);
    void releaseMonitor(std::uint32_t id, bool eager) noexcept;
    bool initializeMonitor(std::uint32_t id);
    bool updateMonitor(std::uint32_t id);
    bool observeContainer(std::uint32_t id, bool initialize);
    void notifyContainerBinding(SlotId slot);
    [[nodiscard]] bool monitorDependsOnSlot(MonitorRef monitor, SlotId slot, std::uint32_t elem,
                                            std::uint32_t lsb, std::uint32_t width) const;
    /// Adds a monitor record to p's current wait.
    MonitorRef addMonitor(ProcessId p, const MonitorSpec& m);
    void waitPreparedGeneral(ProcessId p, PreparedWait wait);
    void registerWait(ProcessId p, std::span<const WaitItem> items,
                      std::span<const MonitorSpec> monitors, std::span<const NamedWaitItem> named,
                      std::uint64_t* registered);
    void removeDisplayMonitor(ProcessId p) noexcept;
    /// Frees the monitor records of p's current wait.
    void freeMonitor(ProcessId p);
    void ensureSlotTables();
    void flushReports(ProcessId p);
    /// The Observed region: confirms every pending report but the final
    /// assertions' calls (15.3).
    void confirmReports();
    /// The Postponed region: confirms and runs the final assertions' calls.
    void confirmFinals();
    void addPending(ProcessId p, PendingReport r);
    [[nodiscard]] bool discardDeferredAssertions(std::optional<ProcessId> owner,
                                                 std::uint32_t assertion,
                                                 std::uint32_t site = UINT32_MAX) noexcept;
    AssertionWatcher assertionWatcher_ = nullptr;
    void* assertionWatcherContext_ = nullptr;
    std::vector<std::uint8_t> watchedSites_;
    std::vector<std::uint32_t> sitePoints_;  ///< Of the sites with kWatchCoverage.
    /// By site: the times whose attempts are told step by step.
    std::map<std::uint32_t, std::set<std::uint64_t>> steppedAttempts_;
    std::vector<std::uint32_t> siteProperties_;  ///< The property of each site, or kNone.
    /// What VPI has yet to be told, in the order it happened.
    std::vector<AssertionEvent> assertionEvents_;
    bool tellingAssertions_ = false;
    std::uint8_t watched(std::uint32_t site) const noexcept {
        return site < watchedSites_.size() ? watchedSites_[site] : std::uint8_t{0};
    }
    Property* propertyOf(std::uint32_t site) {
        const auto id = site < siteProperties_.size() ? siteProperties_[site] : kNone;
        return id != kNone && properties_[id].engine ? &properties_[id] : nullptr;
    }
    void tell(AssertionEvent event);
    void tellAssertions();
    void tellLater();
    void tellEnds(const Property& property, AttemptEnd how, std::uint64_t time);
    void tellSteps(const Property& property, const Property::Step& taken);
    void tellBegun(std::uint32_t site, std::size_t attempts, std::uint64_t time, bool disabled);
    void tellResult(std::uint32_t site, bool pass);
    [[nodiscard]] bool discardResults(std::uint32_t site, bool kill);
    [[nodiscard]] bool controlSite(std::uint32_t site, AssertionControl control, bool named);
    std::vector<AssertionSite> sites_;
    std::vector<AssertionScope> siteScopes_;
    std::vector<std::uint8_t> siteStates_;

    // Last, so that the members above keep the short offsets that the
    // interpreter reaches in one instruction.
    std::unique_ptr<Levels> levels_;
    Levels* batchLevels_ = nullptr;              ///< levels_ while a batch runs level functions.
    std::vector<std::uint32_t> waitingBatches_;  ///< By island: its batches in Active.
    std::uint32_t markedBatches_ = 0;
    bool levelMarks_ = false;                ///< levels_ is bound and may mark what a change wakes.
    bool runLevels_ = false;                 ///< Not in --tier-check, which only compares them.
    std::vector<std::uint64_t> fusedEvals_;  ///< By process; empty when not counted.
};

/// Where a Context writes (RUNTIME_ABI.md 9.3.10): the design's output,
/// and the messages (CLI.md 3).
struct OutputDestinations {
    std::FILE* out;
    std::FILE* err;
    std::FILE* log = nullptr;  ///< Borrowed mirror of standard output (CLI.md 2).
};

/// The design's output, on the destinations the Context was made with
/// (CLI.md 3). It remembers whether the output so far ends a line, so that
/// --stats=json can start its own line.
class Output {
public:
    explicit Output(OutputDestinations to) : to_(to) {}

    /// --autoflush: publish each output write immediately (SYSTEM_TASKS.md 2).
    void setRaceScheduler(const Scheduler* scheduler) { raceScheduler_ = scheduler; }
    void setAutoFlush(bool enabled) { autoFlush_ = enabled; }
    void write(std::string_view text);
    /// The VPI output routines also report stream errors to the application.
    bool writeChecked(std::string_view text);
    bool flushChecked();
    /// The design's text on the messages' destination (STDERR, 21.3.1),
    /// after flushing the output's.
    void writeError(std::string_view text);
    /// One line on the messages' destination, after flushing the output's
    /// (CLI.md 3).
    void message(std::string_view line);
    /// Flushes the output's destination, so that it comes before what
    /// follows on the messages'.
    void flush();
    /// Whether nothing was written, or the last thing written ended a line.
    [[nodiscard]] bool atLineStart() const { return atLineStart_; }

private:
    const Scheduler* raceScheduler_ = nullptr;
    OutputDestinations to_;
    bool atLineStart_ = true;
    bool autoFlush_ = false;
};

}  // namespace kirimasim::kernel
