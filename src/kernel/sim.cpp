// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/sim.h"
#include "deep_checks.h"
#include "island_pool.h"
#include "kirimasim/kernel/code_coverage_abi.h"
#include "level.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/scalar_value.h"

namespace kirimasim::kernel {

namespace {

/// Adds x to a wait list. A wait that one of its items wakes leaves its
/// other items behind (SCHEDULER_SPEC.md 9.5); they are swept out when the
/// list has doubled since its last sweep, so that a list holds at most
/// about twice its live entries, at a cost of O(1) a push on average. Only
/// waits push, and no wait runs while a list is walked.
template <typename T, typename Stale>
void pushSwept(std::vector<T>& list, std::uint32_t& limit, const T& x, Stale stale) {
    if (list.size() >= limit) {
        std::erase_if(list, stale);
        limit = static_cast<std::uint32_t>(std::max<std::size_t>(16, 2 * list.size()));
    }
    list.push_back(x);
}

// Each evaluation owns its buffer through callbacks. Nested registration can
// borrow the recycler, but cannot replace the current evaluation's words.
struct MonitorScratch {
    std::vector<std::uint64_t>& recycler;
    std::vector<std::uint64_t> words;
    MonitorScratch(std::vector<std::uint64_t>& source, std::size_t size) : recycler(source) {
        words.swap(recycler);
        words.assign(size, 0);
    }
    ~MonitorScratch() {
        if (words.capacity() > recycler.capacity()) words.swap(recycler);
    }
};

bool overlaps(std::uint32_t a, std::uint32_t na, std::uint32_t b, std::uint32_t nb) {
    if (na == 0 || nb == 0) return true;  // 0 means "all"
    return a < b + nb && b < a + na;
}

bool edgeMatches(Edge e, unsigned from, unsigned to) {
    switch (e) {
        case Edge::Any: return from != to;
        case Edge::Pos: return isPosedge(from, to);
        case Edge::Neg: return isNegedge(from, to);
        case Edge::Both: return isPosedge(from, to) || isNegedge(from, to);
    }
    return false;
}

/// Bit i of an element of the given domain, as a logic value.
unsigned logicAt(Domain d, const std::uint64_t* p, std::uint64_t i) {
    if (d == Domain::Four) return logicOf(bitAt(p, 2, i), bitAt(p + 1, 2, i));
    if (d == Domain::Two) return bitAt(p, 1, i) ? 1U : 0U;
    return (p[0] != 0) ? 1U : 0U;  // real or handle: only "changed" matters
}

/// The bits of the first word that a write has changed.
std::uint64_t lowChanges(const SlotLayout& layout, const std::uint64_t* old,
                         const std::uint64_t* now) {
    return (old[0] ^ now[0]) | (layout.domain == Domain::Four ? (old[1] ^ now[1]) : 0);
}
/// Whether bits [lsb, lsb + width) are equal in two elements.
bool sameBits(Domain d, const std::uint64_t* x, const std::uint64_t* y, std::uint64_t lsb,
              std::uint64_t width) {
    switch (d) {
        case Domain::Four:
            return equalBits(x, 2, lsb, y, 2, lsb, width) &&
                   equalBits(x + 1, 2, lsb, y + 1, 2, lsb, width);
        case Domain::Two: return equalBits(x, 1, lsb, y, 1, lsb, width);
        case Domain::Real:
        case Domain::Handle: return x[0] == y[0];
    }
    return true;
}

/// The same for a part of two states in a value of four: x and z read as 0
/// (7.2.1).
bool sameKnownOnes(const std::uint64_t* x, const std::uint64_t* y, std::uint64_t lsb,
                   std::uint64_t width) {
    for (std::uint64_t done = 0; done < width;) {
        const auto at = lsb + done, bit = at % 64, n = std::min(width - done, 64 - bit);
        const auto* p = x + 2 * (at / 64);
        const auto* q = y + 2 * (at / 64);
        if ((((p[0] & ~p[1]) ^ (q[0] & ~q[1])) >> bit) & mask(static_cast<std::uint32_t>(n)))
            return false;
        done += n;
    }
    return true;
}

/// Whether a value is true: some bit is a known 1 (VALUE_SEMANTICS.md 3.5),
/// or a real is not 0.0.
bool isTrue(Domain d, std::uint32_t width, const std::uint64_t* p) {
    if (d == Domain::Real) return (p[0] << 1) != 0;  // +0.0 and -0.0 are false
    const std::size_t n = wordsFor(width);
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint64_t a = d == Domain::Four ? p[2 * i] : p[i];
        const std::uint64_t b = d == Domain::Four ? p[2 * i + 1] : 0;
        if ((a & ~b) != 0) return true;
    }
    return false;
}

std::uint32_t elementWords(Domain d, std::uint32_t width) {
    if (d == Domain::Four) return 2 * wordsFor(width);
    if (d == Domain::Two) return wordsFor(width);
    return 1;
}

/// Order of future events: time, then region, then the order they were
/// scheduled in (SCHEDULER_SPEC.md 8).
template <typename F> bool before(const F& x, const F& y) {
    if (x.time != y.time) return x.time < y.time;
    if (x.region != y.region) return x.region < y.region;
    return x.seq < y.seq;
}

struct HeapReads {
    std::pmr::vector<HeapRoot> roots;
    HeapResult<bool> (*filter)(const void*, HeapRoot) noexcept;
    const void* filterFrame;
    HeapError error = HeapError::None;
    std::pmr::vector<HeapRoot> created{roots.get_allocator().resource()};
    HeapHook previousAllocation;
    static void allocated(void* frame, HeapRoot root) noexcept {
        auto& r = *static_cast<HeapReads*>(frame);
        // Nested evaluations also create objects private to outer evaluation.
        if (r.previousAllocation.fn != nullptr)
            r.previousAllocation.fn(r.previousAllocation.frame, root);
        if (r.error != HeapError::None) return;
        try {
            r.created.push_back(root);
            std::erase(r.roots, root);
        } catch (const std::bad_alloc&) {
            r.error = HeapError::ResourceLimit;
        } catch (const std::length_error&) {
            r.error = HeapError::ResourceLimit;
        }
    }
    static void record(void* frame, HeapRoot root) noexcept {
        auto& r = *static_cast<HeapReads*>(frame);
        if (r.error != HeapError::None) return;
        try {
            // Work values allocated by this evaluation are not external inputs.
            if (std::find(r.created.begin(), r.created.end(), root) != r.created.end()) return;
            if (r.filter != nullptr) {
                const auto keep = r.filter(r.filterFrame, root);
                if (!keep) {
                    r.error = keep.status.error;
                    return;
                }
                if (!keep.value) return;
            }
            if (std::find(r.roots.begin(), r.roots.end(), root) == r.roots.end())
                r.roots.push_back(root);
        } catch (const std::bad_alloc&) {
            r.error = HeapError::ResourceLimit;
        } catch (const std::length_error&) {
            r.error = HeapError::ResourceLimit;
        }
    }
};

struct ActivationReads {
    std::pmr::vector<ActivationRegion> regions;
    std::span<const ActivationLease> leases;
    bool limited = false;
    static void record(void* frame, const ActivationAccess& access) noexcept {
        auto& reads = *static_cast<ActivationReads*>(frame);
        if (reads.limited) return;
        // Calls with private automatic locals do not expand the waiter's
        // lexical environment. Its explicit extents own all captured reads.
        if (std::none_of(reads.leases.begin(), reads.leases.end(),
                         [&](const auto& lease) { return lease.token() == access.token; }))
            return;
        const ActivationRegion region{access.token, access.field, access.element, 1,
                                      access.lsb,   access.width};
        try {
            if (std::find(reads.regions.begin(), reads.regions.end(), region) ==
                reads.regions.end())
                reads.regions.push_back(region);
        } catch (const std::bad_alloc&) {
            reads.limited = true;
        } catch (const std::length_error&) {
            reads.limited = true;
        }
    }
};

bool dependsOn(const ActivationRegion& region, const ActivationAccess& access) {
    return region.token == access.token && region.field == access.field &&
           overlaps(region.firstElem, region.numElems, access.element, 1) &&
           overlaps(region.lsb, region.width, access.lsb, access.width);
}

}  // namespace

const char* endReasonName(EndReason r) {
    switch (r) {
        case EndReason::Finish: return "finish";
        case EndReason::Quiescent: return "quiescent";
        case EndReason::Stop: return "stop";
        case EndReason::Fatal: return "fatal";
        case EndReason::TimeLimit: return "time_limit";
        case EndReason::WallTimeLimit: return "wall_time_limit";
        case EndReason::ZeroTimeLimit: return "zero_time_limit";
        case EndReason::ResourceLimit: return "resource_limit";
        case EndReason::Interrupted: return "interrupted";
        case EndReason::Error: return "error";
        case EndReason::Internal: return "internal";
    }
    return "internal";
}

const char* regionName(Region r) {
    switch (r) {
        case Region::Preponed: return "preponed";
        case Region::PreActive: return "pre_active";
        case Region::Active: return "active";
        case Region::Inactive: return "inactive";
        case Region::PreNba: return "pre_nba";
        case Region::Nba: return "nba";
        case Region::PostNba: return "post_nba";
        case Region::PreObserved: return "pre_observed";
        case Region::Observed: return "observed";
        case Region::PostObserved: return "post_observed";
        case Region::Reactive: return "reactive";
        case Region::ReInactive: return "re_inactive";
        case Region::PreReNba: return "pre_re_nba";
        case Region::ReNba: return "re_nba";
        case Region::PostReNba: return "post_re_nba";
        case Region::PrePostponed: return "pre_postponed";
        case Region::Postponed: return "postponed";
    }
    return "?";
}

// --- Setup -------------------------------------------------------------------

Scheduler::Scheduler(Context& ctx, Store& store, Counters& counters)
    : ctx_(ctx), store_(store), counters_(counters), modulePaths_(ctx.heap().memoryResource()),
      modulePathConditions_(ctx.heap().memoryResource()),
      modulePathOrigins_(ctx.heap().memoryResource()),
      modulePathSources_(ctx.heap().memoryResource()),
      modulePathSourceOrder_(ctx.heap().memoryResource()),
      modulePathHeadTimes_(ctx.heap().memoryResource()),
      modulePathLater_(ctx.heap().memoryResource()),
      modulePathScratch_(ctx.heap().memoryResource()),
      modulePathOutcomes_(ctx.heap().memoryResource()),
      modulePathPlace_(ctx.heap().memoryResource()),
      modulePathTransitionLimits_(ctx.heap().memoryResource()),
      modulePathWrites_(ctx.heap().memoryResource()), netDelayOrigins_(ctx.heap().memoryResource()),
      netDelays_(ctx.heap().memoryResource()), clocking_(ctx.heap().memoryResource()),
      sampled_(ctx.heap().memoryResource()), samplesByClock_(ctx.heap().memoryResource()),
      samplesByEvent_(ctx.heap().memoryResource()),
      pendingEventValues_(ctx.heap().memoryResource()), capturedNbas_(ctx.heap().memoryResource()),
      nbaEvents_(ctx.heap().memoryResource()), nbaEventSlots_(ctx.heap().memoryResource()),
      nbaEventNames_(ctx.heap().memoryResource()), nbaNotices_(ctx.heap().memoryResource()),
      nbaHeapPending_(ctx.heap().memoryResource()), lateChanges_(ctx.heap().memoryResource()),
      monitor_(ctx.heap().memoryResource()), loadPoints_(ctx.heap().memoryResource()),
      loadPointChildren_(ctx.heap().memoryResource()),
      loadPointChildOrder_(ctx.heap().memoryResource()),
      loadPointPassing_(ctx.heap().memoryResource()) {}

Scheduler::~Scheduler() {
    parallel_.reset();
    abandon();
}
void Scheduler::abandon() noexcept {
    ending_ = true;
    cancelNbaEvents();
    cancelCapturedNbas();
    cancelManagedEventOperations();
}

IslandStateHook Scheduler::setIslandStateHook(IslandStateHook hook) noexcept {
    return std::exchange(islandState_, hook);
}

PulseHook Scheduler::setPulseHook(PulseHook hook) noexcept {
    return std::exchange(pulseHook_, hook);
}

void Scheduler::pulseRemoved(PulseKind kind, std::uint32_t id) noexcept {
    const auto hook = pulseHook_;
    if (hook.fn != nullptr) hook.fn(hook.frame, kind, id, time_);
}

void Scheduler::begin() {
    if (begun_) return;
    begun_ = true;
    // The order of PERFORMANCE.md 3.2.
    cTimeSlots_ = counters_.add("sched.time_slots");
    cTimeAdvances_ = counters_.add("sched.time_advances");
    cActiveLoops_ = counters_.add("sched.active_loops");
    cReactiveLoops_ = counters_.add("sched.reactive_loops");
    for (int r = 0; r < kNumRegions; ++r)
        cEvents_[r] =
            counters_.add(std::string("sched.events.") + regionName(static_cast<Region>(r)));
    cWakeups_ = counters_.add("proc.wakeups");
    cCreated_ = counters_.add("proc.created");
    cFinished_ = counters_.add("proc.finished");
    cKeptPeak_ = counters_.add("proc.kept_peak");
    cWrites_ = counters_.add("slot.writes");
    cChanges_ = counters_.add("slot.changes");
    cNbaScheduled_ = counters_.add("nba.scheduled");
    cNbaSlotPeak_ = counters_.add("nba.slot_peak");
    cSubscriptions_ = counters_.add("wait.subscriptions");
    cMonitorEvals_ = counters_.add("wait.monitor_evals");
    cEndTime_ = counters_.add("sim.end_time");
    cEndReason_ = counters_.addText("sim.end_reason");
}

ProcessId Scheduler::addProcess(ResumeFn fn, void* frame, Group group) {
    return addProcessRecord(fn, frame, group, true);
}

ProcessId Scheduler::addProcessRecord(ResumeFn fn, void* frame, Group group, bool count) {
    if (nextSerial_ == UINT64_MAX) throw std::length_error("process creation serial exhausted");
    begin();
    ProcessId id{0};
    if (freeProcesses_.empty()) {
        if (processes_.size() >= UINT32_MAX - 1)
            throw std::length_error("process identifiers exhausted");
        id = static_cast<ProcessId>(processes_.size());
        processes_.emplace_back(ctx_.heap().memoryResource());
    } else {
        // The wait numbers go on from the released process's, so that its
        // stale wake-ups never match (SCHEDULER_SPEC.md 10.8).
        id = freeProcesses_.back();
        freeProcesses_.pop_back();
        auto& old = processes_[id.index()];
        const auto generation = old.gen + 1;
        // Reconstruct with the Context allocator instead of moving a PMR
        // vector through allocator-dependent assignment.
        std::destroy_at(&old);
        std::construct_at(&old, ctx_.heap().memoryResource());
        old.gen = generation;
    }
    auto& proc = processes_[id.index()];
    proc.fn = fn;
    proc.frame = frame;
    proc.group = group;
    proc.serial = nextSerial_++;
    if (count) {
        counters_.increment(cCreated_);
        if (++kept_ > counters_.value(cKeptPeak_)) counters_.set(cKeptPeak_, kept_);
    }
    return id;
}

ProcessId Scheduler::addIslandMember(ResumeFn fn, void* frame, std::uint32_t island,
                                     std::uint32_t level, bool clocked, bool continuous,
                                     std::uint32_t component) {
    if (registeredIslands_.empty()) {
        begin();
        cIslands_ = counters_.add("island.count");
        cIslandMembers_ = counters_.add("island.members");
        cIslandEvals_ = counters_.add("island.evals4");
        cIslandKnown_ = counters_.add("island.evals2");
        cMemberEvals_ = counters_.add("island.member_evals");
    }
    if (registeredIslands_.size() <= island) registeredIslands_.resize(std::size_t{island} + 1);
    if (reportIslandStates_ && islandStates_.size() <= island)
        islandStates_.resize(std::size_t{island} + 1);
    const bool first = !registeredIslands_[island];
    const auto p = addProcessRecord(fn, frame, Group::Active, first);
    if (first) counters_.increment(cIslands_);
    counters_.increment(cIslandMembers_);
    registeredIslands_[island] = true;
    auto& record = processes_[p.index()];
    record.island = island;
    record.islandLevel = level;
    record.component = component;
    if (component != UINT32_MAX && iterationHistory_.size() <= component)
        iterationHistory_.resize(std::size_t{component} + 1);
    record.clocked = clocked;
    record.continuous = continuous;
    return p;
}

ProcessId Scheduler::addNetResolver(ResumeFn fn, void* frame) noexcept try {
    const ProcessId id = addProcess(fn, frame, Group::Active);
    processes_[id.index()].netResolver = true;
    return id;
} catch (const std::bad_alloc&) {
    outOfMemory();
    return kNone;
} catch (const std::length_error&) {
    outOfMemory();
    return kNone;
}

ProgramId Scheduler::addProgram() {
    if (programs_.size() >= kNone) throw std::length_error("program identifiers exhausted");
    const ProgramId id{static_cast<std::uint32_t>(programs_.size())};
    programs_.emplace_back();
    return id;
}

ProcessId Scheduler::addProgramInitial(ResumeFn fn, void* frame, ProgramId program) {
    const ProcessId p = addProcess(fn, frame, Group::Reactive);
    processes_[p.index()].program = program;
    processes_[p.index()].programInitial = true;
    if (programs_[program.index()].initials++ == 0) ++activePrograms_;
    return p;
}

ProcessId Scheduler::addChildProcess(ResumeFn fn, void* frame, ProcessId parent) {
    // The shared admission gate counts running and waiting children alike.
    // Static processes and records retained after completion do not count.
    if (limits_.maxProcs != 0 && liveRuntime_ >= limits_.maxProcs) {
        endNote_ =
            "resource limit reached: " + std::to_string(liveRuntime_) +
            " live processes made at run time (--max-procs=" + std::to_string(limits_.maxProcs) +
            ")";
        resourceLimit();
        return kNone;
    }
    const Group group = processes_[parent.index()].group;
    const ProgramId program = processes_[parent.index()].program;
    const ProcessId child = addProcess(fn, frame, group);
    processes_[child.index()].program = program;
    processes_[child.index()].runtimeCreated = true;
    ++liveRuntime_;
    return child;
}

void Scheduler::markProcessDone(ProcessId p) {
    Process& process = processes_[p.index()];
    if (process.done) return;
    process.done = true;
    if (process.runtimeCreated) --liveRuntime_;
}

void Scheduler::initialEnded(ProcessId p) {
    Process& process = processes_[p.index()];
    if (!process.programInitial) return;
    process.programInitial = false;
    const ProgramId program = process.program;
    if (--programs_[program.index()].initials == 0) completeProgram(program);
}

void Scheduler::completeProgram(ProgramId program) {
    Program& state = programs_[program.index()];
    if (state.ended) return;
    state.ended = true;
    --activePrograms_;
    // Only initial threads and their descendants carry this origin.
    // Continuous assignments and final procedures are not terminated here.
    for (std::uint32_t i = 0; i < processes_.size(); ++i) {
        if (processes_[i].program != program || processes_[i].done) continue;
        const ProcessId p{i};
        processes_[i].programStopped = true;
        endedProgramProcesses_.push_back({p, processes_[p.index()].serial});
        kill(p);
    }
    // An implicit call of $finish has no argument, so level 1 (20.2, 24.3, 24.7).
    if (activePrograms_ == 0) requestEnd(EndReason::Finish, 1);
}

void Scheduler::exitProgram(ProcessId caller) {
    const ProgramId program = processes_[caller.index()].program;
    if (program != kNone) completeProgram(program);
}

bool Scheduler::takeEnded(std::vector<EndedProcess>& notices, ProcessId& out) {
    while (!notices.empty()) {
        const auto notice = notices.back();
        notices.pop_back();
        if (processSerial(notice.id) == notice.serial) {
            out = notice.id;
            return true;
        }
    }
    return false;
}
bool Scheduler::takeEndedProgramProcess(ProcessId& process) {
    return takeEnded(endedProgramProcesses_, process);
}

std::optional<std::uint64_t> Scheduler::processSerial(ProcessId p) const noexcept {
    if (p.index() >= processes_.size() || !processes_[p.index()].fn) return std::nullopt;
    return processes_[p.index()].serial;
}
bool Scheduler::releasable(ProcessId p) const noexcept {
    if (!processSerial(p)) return false;
    const auto& proc = processes_[p.index()];
    return proc.done && !proc.resuming && proc.pending.empty() && !proc.nbaOrigins;
}
namespace {
struct RestoreBody {
    std::uint32_t& current;
    std::uint32_t old;
    ~RestoreBody() { current = old; }
};
}  // namespace
Status Scheduler::resumeProcess(ProcessId p) {
    // A callback may grow the process vector. Resolve the row again on exit.
    struct Guard {
        Scheduler& scheduler;
        ProcessId id;
        bool prior;
        ~Guard() {
            scheduler.processes_[id.index()].resuming = prior;
            if (!prior && scheduler.countedSlot_.process == id) scheduler.countedSlot_ = {};
        }
    } guard{*this, p, std::exchange(processes_[p.index()].resuming, true)};
    auto& proc = processes_[p.index()];
    if (!tracingRace()) return static_cast<Status>(proc.fn(toC(ctx_), proc.frame));
    RestoreBody source{raceBody_, std::exchange(raceBody_, proc.sourceBody)};
    if (std::exchange(proc.awaitingRaceWake, false) && proc.island == UINT32_MAX &&
        !proc.netResolver && proc.sourceBody != UINT32_MAX)
        raceEvent(RaceKind::Wake, proc.sourceBody, 0, {}, proc.raceWaitSite);
    return static_cast<Status>(proc.fn(toC(ctx_), proc.frame));
}

void Scheduler::releaseProcess(ProcessId p) {
    if (hasCallbackOrigins(p)) return;
    Process& proc = processes_[p.index()];
    if (proc.gen < kReuseGenLimit) freeProcesses_.push_back(p);
    detachDisplayMonitor(p);
    proc.fn = nullptr;
    proc.frame = nullptr;
    proc.pending.clear();
    if (p.index() < countedSlotBindings_.size()) countedSlotBindings_[p.index()] = kNone;
    if (countedSlot_.process == p) countedSlot_ = {};
    --kept_;
}

void Scheduler::kill(ProcessId p) {
    Process& proc = processes_[p.index()];
    if (proc.done) return;
    // A new wait number makes every pending wake-up of the process stale:
    // its delay events, subscriptions and named-event waits are dropped
    // when they come up (SCHEDULER_SPEC.md 10.7). NBAs it scheduled stay.
    // A display callback owns its registration independently of its issuer.
    // Killing that callback must detach it before its frame can be released.
    detachDisplayMonitor(p);
    freeMonitor(p);
    markProcessDone(p);
    ++proc.gen;
    counters_.increment(cFinished_);
    initialEnded(p);
}

void Scheduler::suspend(ProcessId p) {
    Process& proc = processes_[p.index()];
    if (proc.done || proc.suspended) return;
    proc.suspended = true;
    // The process that runs stops where it stands, which is no flush point.
    proc.due = proc.resuming;
    if (proc.resuming) proc.flushOnResume = false;
}

void Scheduler::resume(ProcessId p) {
    Process& proc = processes_[p.index()];
    if (proc.done || !proc.suspended) return;
    proc.suspended = false;
    if (std::exchange(proc.due, false)) {
        begin();
        wake(p, proc.flushOnResume);
        return;
    }
    // Its wait goes on: a condition that is true now ends it, and an event
    // control on an expression sees the changes from here (9.7).
    const auto monitors = proc.monitors;
    const auto gen = proc.gen;
    for (const auto id : monitors) {
        if (processes_[p.index()].gen != gen) return;
        if (monitors_[id].spec.untilTrue)
            evaluateMonitor(id);
        else
            restartMonitor(id);
    }
}

void Scheduler::endSuspendedWait(ProcessId p, bool flushPoint) {
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    Process& proc = processes_[p.index()];
    proc.flushOnResume = flushPoint;
    proc.due = true;
    ++proc.gen;
}

void Scheduler::ended(ProcessId p) {
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    Process& proc = processes_[p.index()];
    const bool wasDone = proc.done;
    if (!wasDone) counters_.increment(cFinished_);
    markProcessDone(p);
    ++proc.gen;
    if (!wasDone) initialEnded(p);
}

void Scheduler::start(ProcessId p) {
    // A start, or going on after a disable, is no flush point (15.4).
    begin();
    wake(p, false);
}

EventId Scheduler::addEvent() {
    if (events_.size() >= kNone) throw std::bad_alloc{};
    events_.emplace_back();
    return EventId{static_cast<std::uint32_t>(events_.size() - 1)};
}

ManagedEventBackend Scheduler::managedEventBackend() noexcept {
    return {this,
            [](void* frame) noexcept -> ManagedEventResult<EventId> {
                auto& scheduler = *static_cast<Scheduler*>(frame);
                if (scheduler.events_.size() >= kNone)
                    return {kNone, ManagedEventError::ResourceLimit};
                try {
                    const auto event = scheduler.addEvent();
                    scheduler.events_[event.index()].managed = true;
                    return {event};
                } catch (const std::bad_alloc&) {
                    return {kNone, ManagedEventError::ResourceLimit};
                } catch (const std::length_error&) {
                    return {kNone, ManagedEventError::ResourceLimit};
                }
            },
            [](void* frame, EventId id) noexcept {
                auto& event = static_cast<Scheduler*>(frame)->events_[id.index()];
                event.waiters.clear();
                event.monitors.clear();
                event.waiterLimit = event.monitorLimit = 0;
                event.triggeredAt = UINT64_MAX;
                event.wasTriggered = false;
            }};
}

void Scheduler::ensureSlotTables() {
    if (subscriptions_.size() < store_.size()) {
        subscriptions_.resize(store_.size());
        slotMonitors_.resize(store_.size());
        slotMonitorLimit_.resize(store_.size());
        monitorSlot_.resize(store_.size());
    }
}

std::size_t Scheduler::waitListEntries() const {
    std::size_t n = heapMonitors_.size();
    for (const auto& l : subscriptions_)
        n += l.entries.size() + l.bound.size();
    for (const auto& l : slotMonitors_)
        n += l.size();
    for (const NamedEvent& e : events_)
        n += e.waiters.size() + e.monitors.size();
    return n;
}

// --- $strobe and $monitor ----------------------------------------------------

void Scheduler::strobe(ProcessId p) {
    begin();
    schedule(Region::Postponed, {Kind::Postponed, Region::Postponed, p.index(), 0}, 0);
}

void Scheduler::strobe(ProcessId p, FileTargets to) {
    begin();
    strobeTargets_.push_back(std::move(to));
    schedule(Region::Postponed,
             {Kind::Postponed, Region::Postponed, p.index(), strobeTargets_.size()}, 0);
}

void Scheduler::countMonitorParts(const DisplayMonitor& m, bool add) {
    for (const SlotPart& part : m.parts) {
        observersChanged(subscriptions_[part.slot.index()]);
        monitorSlot_[part.slot.index()] =
            add ? monitorSlot_[part.slot.index()] + 1 : monitorSlot_[part.slot.index()] - 1;
    }
}

void Scheduler::setMonitor(ProcessId p, std::span<const SlotPart> parts) {
    setMonitor(p, parts, {});
}
void Scheduler::setMonitor(ProcessId p, std::span<const SlotPart> parts, DisplayReadSpec reads) {
    begin();
    ensureSlotTables();
    countMonitorParts(monitor_, false);
    clearDisplayReads(monitor_);
    monitor_.process = p;
    monitor_.parts.assign(parts.begin(), parts.end());
    monitor_.reads = reads;
    monitor_.serial = ++monitorSerial_;
    if (reads.heap) retainHeapHook();
    countMonitorParts(monitor_, true);
    monitor_.due = true;
}
void Scheduler::addFileMonitor(ProcessId p, std::span<const SlotPart> parts, FileTargets to) {
    addFileMonitor(p, parts, std::move(to), {});
}
void Scheduler::addFileMonitor(ProcessId p, std::span<const SlotPart> parts, FileTargets to,
                               DisplayReadSpec reads) {
    begin();
    ensureSlotTables();
    fileMonitors_.emplace_back(ctx_.heap().memoryResource());
    auto& monitor = fileMonitors_.back();
    monitor.process = p;
    monitor.parts.assign(parts.begin(), parts.end());
    monitor.to = std::move(to);
    monitor.due = true;
    monitor.reads = reads;
    monitor.serial = ++monitorSerial_;
    if (reads.heap) retainHeapHook();
    countMonitorParts(monitor, true);
}

bool Scheduler::takeEndedFileMonitor(ProcessId& ended) {
    return takeEnded(endedFileMonitors_, ended);
}

void Scheduler::setMonitoring(bool on) {
    monitorOn_ = on;
    if (on) monitor_.due = true;
}

void Scheduler::runPostponed(ProcessId p, const FileTargets* to) {
    counters_.increment(cWakeups_);
    printingTo_ = to;
    const auto st = resumeProcess(p);
    printingTo_ = nullptr;
    if (st == Status::Error) {
        if (error_.empty()) error_ = "a process failed";
        requestEnd(EndReason::Internal, 1);
    }
}

void Scheduler::observeVpiContainers() {
    if (vpiContainers_) return;
    retainHeapHook();
    vpiContainers_ = true;
}
void Scheduler::retainHeapHook() {
    if (heapMonitorCount_++ == 0) {
        previousHeapHook_ = ctx_.heap().setChangeHook({&changedHeap, this});
        previousActivationHook_ = ctx_.activations().setChangeHook({&changedActivation, this});
    }
}

void Scheduler::releaseHeapHook() noexcept {
    if (--heapMonitorCount_ == 0) {
        ctx_.heap().setChangeHook(previousHeapHook_);
        ctx_.activations().setChangeHook(previousActivationHook_);
        heapMonitors_.clear();
        heapMonitorLimit_ = 0;
    }
}

void Scheduler::clearDisplayReads(DisplayMonitor& monitor) noexcept {
    for (const auto token : monitor.strengthWatches)
        ctx_.strengths().cancel(token);
    monitor.strengthWatches.clear();
    monitor.strengthReads.clear();
    for (const auto root : monitor.heapReads)
        ctx_.heap().watch(root, false);
    monitor.heapReads.clear();
    if (monitor.reads.heap) releaseHeapHook();
    monitor.reads = {};
}

void Scheduler::removeDisplayMonitor(ProcessId p) noexcept {
    if (monitor_.process == p) {
        countMonitorParts(monitor_, false);
        clearDisplayReads(monitor_);
        monitor_.process = kNoHolder;
        monitor_.parts.clear();
        monitor_.due = false;
        monitor_.serial = ++monitorSerial_;
    }
    for (std::size_t i = 0; i < fileMonitors_.size();) {
        if (fileMonitors_[i].process != p) {
            ++i;
            continue;
        }
        countMonitorParts(fileMonitors_[i], false);
        clearDisplayReads(fileMonitors_[i]);
        fileMonitors_.erase(fileMonitors_.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void Scheduler::runHeapDisplayMonitor(std::uint64_t serial, ProcessId p, const FileTargets* to,
                                      DisplayReadSpec spec) {
    if (!spec.heap) {
        runPostponed(p, to);
        return;
    }
    // Retain the hook while a callback replaces/removes its own registration.
    retainHeapHook();
    struct Release {
        Scheduler& scheduler;
        ~Release() { scheduler.releaseHeapHook(); }
    } release{*this};
    HeapReads reads{std::pmr::vector<HeapRoot>(ctx_.heap().memoryResource()), spec.filter,
                    spec.frame};
    {
        struct Restore {
            Heap& heap;
            HeapHook previous, allocation;
            ~Restore() {
                heap.setReadHook(previous);
                heap.setAllocationHook(allocation);
            }
        } restore{ctx_.heap(), ctx_.heap().setReadHook({&HeapReads::record, &reads}),
                  ctx_.heap().setAllocationHook({&HeapReads::allocated, &reads})};
        reads.previousAllocation = restore.allocation;
        runPostponed(p, to);
    }
    if (reads.error != HeapError::None) {
        if (reads.error == HeapError::ResourceLimit)
            heapLimit(p);
        else
            requestEnd(EndReason::Internal, 1);
        return;
    }
    DisplayMonitor* target = monitor_.serial == serial ? &monitor_ : nullptr;
    if (target == nullptr)
        for (auto& monitor : fileMonitors_)
            if (monitor.serial == serial) {
                target = &monitor;
                break;
            }
    if (target == nullptr || ending_) return;
    for (const auto root : target->heapReads)
        ctx_.heap().watch(root, false);
    for (const auto root : reads.roots)
        ctx_.heap().watch(root, true);
    target->heapReads.swap(reads.roots);
}

// --- Scheduling --------------------------------------------------------------

std::uint32_t Scheduler::allocateMonitor() {
    std::uint32_t id;
    if (freeMonitors_ != kNone) {
        id = freeMonitors_;
        freeMonitors_ = monitors_[id].control;
    } else {
        if (monitors_.size() >= kNone) throw std::bad_alloc{};
        id = static_cast<std::uint32_t>(monitors_.size());
        monitors_.emplace_back(ctx_.heap().memoryResource());
    }
    auto& monitor = monitors_[id];
    monitor.control = kNone;
    monitor.hooked = false;
    monitor.serial = ++monitorSerial_;
    return id;
}

void Scheduler::releaseMonitor(std::uint32_t id, bool eager) noexcept {
    Monitor& m = monitors_[id];
    const MonitorRef ref{id, m.serial};
    const auto same = [&](const MonitorRef& old) {
        return old.id == ref.id && old.serial == ref.serial;
    };
    if (eager) {
        for (const auto& part : m.spec.slots)
            std::erase_if(slotMonitors_[part.slot.index()], same);
        for (const auto event : m.spec.events)
            std::erase_if(events_[event.index()].monitors, same);
        for (const auto& binding : m.eventBindings)
            std::erase_if(events_[binding.event.index()].monitors, same);
        std::erase_if(heapMonitors_, same);
    }
    for (const auto root : m.heapReads)
        ctx_.heap().watch(root, false);
    if (m.hooked) releaseHeapHook();
    m.hooked = false;
    m.heapReads.clear();
    m.containerValue.clear();
    m.activationReads.clear();
    m.activationParts.clear();
    m.activationLeases.clear();
    m.serial = ++monitorSerial_;  // references from slots and events go stale
    m.eventBindings.clear();
    m.spec = {};
    m.control = kNone;
    if (eager) {
        Monitor empty(ctx_.heap().memoryResource());
        m.last.swap(empty.last);
        m.containerValue.swap(empty.containerValue);
        m.heapReads.swap(empty.heapReads);
        m.activationReads.swap(empty.activationReads);
        m.activationParts.swap(empty.activationParts);
        m.activationLeases.swap(empty.activationLeases);
        m.eventBindings.swap(empty.eventBindings);
    }
    // The unused owner's word links free records; release cannot allocate.
    m.control = freeMonitors_;
    freeMonitors_ = id;
}

void Scheduler::freeMonitor(ProcessId p) {
    Process& proc = processes_[p.index()];
    if (!proc.hasWaitResources()) return;
    for (const auto token : proc.strengthWaits)
        ctx_.strengths().cancel(token);
    proc.strengthWaits.clear();
    for (const auto id : proc.monitors)
        releaseMonitor(id, false);
    proc.monitors.clear();
    proc.eventPins.clear();
}

void Scheduler::wake(ProcessId p, bool flushPoint) {
    if (processes_[p.index()].suspended) [[unlikely]] {
        // An event is lost to it; the end of what it waits for is not.
        if (!flushPoint) endSuspendedWait(p, false);
        return;
    }
    if (batchLevels_ && batchLevels_->wake(p)) return;
    if (levelMarks_ && processes_[p.index()].island != UINT32_MAX) {
        if (markedBatches_ && levels_->marked(p)) return;
        if (processes_[p.index()].clocked) levels_->loosen(p);
    }
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    Process& proc = processes_[p.index()];
    if (tracingRace()) proc.awaitingRaceWake = flushPoint;
    proc.flushOnResume = flushPoint;
    ++proc.gen;  // ends every other item of the wait
    if (proc.island != UINT32_MAX) {
        wakeIslandMember(p, flushPoint);
        return;
    }
    const Group group = proc.netResolver ? evaluationGroup_ : proc.group;
    const Region r = group == Group::Active ? Region::Active : Region::Reactive;
    schedule(r, {Kind::Resume, r, p.index(), proc.gen}, 0);
}

// The batch of an island that takes what wakes now: the running one, or the
// last entry of Active, or a new one.
[[gnu::always_inline]] inline std::uint32_t Scheduler::batchOf(std::uint32_t island,
                                                               unsigned phase) {
    auto& queue = regions_[static_cast<int>(Region::Active)];
    auto batch = UINT32_MAX;
    if (queue.empty())
        batch = runningBatch_;
    else if (queue.back().kind == Kind::Island)
        batch = queue.back().id;
    if (batch != UINT32_MAX && islandBatches_[batch].island == island &&
        islandBatches_[batch].phase == phase)
        return batch;
    if (freeBatches_.empty()) {
        if (islandBatches_.size() >= UINT32_MAX)
            throw std::length_error("island batches exhausted");
        batch = static_cast<std::uint32_t>(islandBatches_.size());
        islandBatches_.emplace_back();
    } else {
        batch = freeBatches_.back();
        freeBatches_.pop_back();
    }
    auto& fresh = islandBatches_[batch];
    fresh.island = island;
    fresh.phase = phase;
    enqueueRegion(Region::Active, {Kind::Island, Region::Active, batch, 0});
    if (levelMarks_) ++waitingBatches_[island];
    return batch;
}
std::uint32_t Scheduler::islandBatch(std::uint32_t island) { return batchOf(island, 0); }

// A queued outside event separates batches. In particular an ordinary
// process armed between two ff waits keeps its position in the NBA order.
void Scheduler::wakeIslandMember(ProcessId p, bool event) {
    const auto& proc = processes_[p.index()];
    const auto batch = batchOf(proc.island, event ? 0U : (proc.continuous ? 1U : 2U));
    auto& pending = islandBatches_[batch];
    auto& dirty = pending.dirty;
    // Creation IDs preserve SIR order for the combinational members. A
    // clocked member uses the sequence of the matching wait notification.
    const auto order = proc.clocked ? (++islandOrder_ | (UINT64_C(1) << 63)) : p.index();
    std::uint64_t round = 0;
    if (proc.component != UINT32_MAX) {
        round = 1;
        if (proc.component == activeComponent_) {
            round = activeRound_;
            if (p.index() <= activeMember_ && round != UINT64_MAX)
                ++round;
            else if (batchLevels_ && batch == runningBatch_)
                batchLevels_->beside(p);
        }
    }
    dirty.push_back({proc.islandLevel, p.index(), order, proc.gen, round});
    // An ordered suffix is itself a heap. A new notification may
    // precede the current head, so resume normal ordering on that suffix.
    pending.ordered = false;
    std::push_heap(dirty.begin() + pending.first, dirty.end());
    if (reportFusion_) {
        if (auto* region = fusionFor(proc.island)) ++region->counts.heapPushes;
    }
}

void Scheduler::nameIterationSlot(SlotId slot, std::string name) {
    if (iterationNames_.size() <= slot.index())
        iterationNames_.resize(std::size_t{slot.index()} + 1);
    if (iterationNames_[slot.index()].empty()) iterationNames_[slot.index()] = std::move(name);
}
void Scheduler::recordIterationChange(SlotId slot) {
    // Only a loop that comes near its limit is reported.
    if (!limits_.maxSccIter || activeRound_ + 1 < limits_.maxSccIter) return;
    auto& history = iterationHistory_[activeComponent_];
    if (history.time != time_) {
        history.time = time_;
        history.previous.clear();
        history.last.clear();
        history.changedTwice = false;
    }
    auto& changed = activeRound_ < limits_.maxSccIter ? history.previous : history.last;
    if (std::ranges::find(changed, slot) == changed.end())
        changed.push_back(slot);
    else
        history.changedTwice = true;
}
bool Scheduler::enterIteration(std::uint32_t component, const DirtyMember& member) {
    if (limits_.maxSccIter && member.iteration > limits_.maxSccIter) {
        const auto names = [&](const auto& slots) {
            std::string result;
            for (auto slot : slots) {
                if (!result.empty()) result += ',';
                result +=
                    slot.index() < iterationNames_.size() && !iterationNames_[slot.index()].empty()
                        ? iterationNames_[slot.index()]
                        : std::to_string(slot.index());
            }
            return result.empty() ? std::string{"-"} : result;
        };
        const auto& history = iterationHistory_[component];
        setEndNote("kirima-comb-not-converged: component=" + std::to_string(component) +
                   " --max-scc-iter=" + std::to_string(limits_.maxSccIter) +
                   " previous=" + names(history.previous) + " last=" + names(history.last) +
                   (history.changedTwice
                        ? ". If final values repeat, check for a default assignment followed by "
                          "an override. A single if/else assignment may avoid retriggering."
                        : ""));
        requestEnd(EndReason::ZeroTimeLimit, 1);
        return false;
    }
    activeComponent_ = component;
    activeMember_ = member.process;
    activeRound_ = member.iteration;
    return true;
}

void Scheduler::indexRegions() {
    std::ranges::sort(fusionRegions_, {}, &FusionRegion::island);
    fusionIndex_.assign(registeredIslands_.size(), UINT32_MAX);
    for (std::uint32_t i = 0; i < fusionRegions_.size(); ++i)
        fusionIndex_[fusionRegions_[i].island] = i;
}

Scheduler::FusionRegion* Scheduler::fusionFor(std::uint32_t island) {
    if (island >= fusionIndex_.size() || fusionIndex_[island] == UINT32_MAX) return nullptr;
    return &fusionRegions_[fusionIndex_[island]];
}

void Scheduler::bindClockedRuns(std::span<const std::uint32_t> islands) {
    if (islands.empty()) return;
    for (const auto island : islands)
        if (island < registeredIslands_.size() && registeredIslands_[island] && !fusionFor(island))
            fusionRegions_.push_back({island, 0, {}});
    indexRegions();
}

void Scheduler::bindCombGroup(std::vector<CombMember> members, bool (*ready)(void*), void* host,
                              const kirima_fusion_body* fusion, const kirima_fusion_body* known) {
    if (members.size() < 2 || members.size() > 64) return;
    std::ranges::sort(members, [&](const auto& a, const auto& b) {
        return std::pair{processes_[a.process.index()].islandLevel, a.process.index()} <
               std::pair{processes_[b.process.index()].islandLevel, b.process.index()};
    });
    // Service 19 uses descriptor-wide ranks. Partition them by the queue
    // entry they can belong to, without compacting or renumbering ranks.
    const auto islandOf = [&](const auto& m) { return processes_[m.process.index()].island; };
    std::vector<FusionRegion> regions;
    std::uint64_t blocked = 0;
    std::vector<CombStep> steps;
    for (const auto& member : members) {
        const auto island = islandOf(member);
        const auto group = std::ranges::find(regions, island, &FusionRegion::island);
        const auto producer = UINT64_C(1) << steps.size();
        if (group == regions.end())
            regions.push_back({island, producer, {}});
        else
            group->mask |= producer;
        if (member.observed) blocked |= producer;
        const auto output = member.output;
        const auto& list = subscriptions_[output.index()];
        if (list.shared) blocked |= producer;
        CombStep step{member, 0, {}, list.observationGeneration};
        for (const auto arm : list.bound) {
            const auto at = std::ranges::find(members, arm.process, &CombMember::process);
            if (at == members.end() || islandOf(*at) != island) {
                blocked |= producer;
                continue;
            }
            const auto rank = static_cast<std::size_t>(at - members.begin());
            const auto& item = preparedArms_[arm.index].item;
            if (rank <= steps.size() || item.edge != Edge::Any || item.guard || item.twoState) {
                blocked |= producer;
                continue;
            }
            const auto bit = UINT64_C(1) << rank;
            if (!item.part.width || item.part.width == store_.layout(output).width)
                step.consumers |= bit;
            else
                step.partial.push_back({mask(item.part.width) << item.part.lsb, bit});
        }
        steps.push_back(std::move(step));
    }
    std::erase_if(regions, [&](const auto& region) {
        return (region.mask & blocked) || std::popcount(region.mask) < 2;
    });
    if (regions.empty()) return;
    fusionRegions_ = std::move(regions);
    indexRegions();
    combSteps_ = std::move(steps);
    combHostReady_ = ready;
    combHost_ = host;
    if (!fusion) return;
    const auto matches = [&](const kirima_fusion_body& body) {
        if (!body.evaluate || !body.slots || !body.members || body.member_count != members.size() ||
            body.slot_count == 0 || body.slot_count > store_.size())
            return false;
        for (std::size_t i = 0; i < members.size(); ++i)
            if (body.members[i] != members[i].row) return false;
        for (const auto& slot : std::span(body.slots, body.slot_count)) {
            if (slot.slot >= store_.size() || !slot.width || slot.width > 64 ||
                (slot.planes != 1 && slot.planes != 2))
                return false;
            const auto& layout = store_.layout(SlotId{slot.slot});
            if (layout.domain != (slot.planes == 2 ? Domain::Four : Domain::Two) ||
                layout.width != slot.width || layout.elements != 1 ||
                layout.elemWords != slot.planes)
                return false;
        }
        return true;
    };
    if (!matches(*fusion)) return;
    const auto* table = kirima_get_kernel_api();
    const auto* capability = static_cast<const kirima_fusion_api*>(
        table->query_service(KIRIMA_SERVICE_FUSION, KIRIMA_FUSION_VERSION));
    if (!capability || capability->table_bytes < sizeof(kirima_fusion_api)) return;
    // Generated fusion bodies are straight-line and visit each member at most once.
    // The vector limit also checks the byte multiplication for the ABI allocation.
    if (!members.front().evaluate) {
        const auto limit = std::min<std::uint64_t>(UINT64_MAX - 1, fusionCheck_.records.max_size());
        for (const auto& member : members) {
            if (member.writeSites > limit - combTraceCapacity_) return;
            combTraceCapacity_ += member.writeSites;
        }
    }
    combFusion_ = fusion;
    for (const auto& slot : std::span(fusion->slots, fusion->slot_count))
        combOffsets_.push_back(store_.layout(SlotId{slot.slot}).offset);
    for (const auto& step : combSteps_)
        combEdges_.push_back(
            {step.consumers, step.partial.data(), static_cast<std::uint32_t>(step.partial.size())});
    if (known && matches(*known) && known->slot_count == fusion->slot_count) {
        for (std::uint32_t i = 0; i < known->slot_count; ++i)
            if (known->slots[i].slot != fusion->slots[i].slot) return;
        knownCombFusion_ = known;
    }
}

void Scheduler::failFusionCheck(SlotId slot) {
    fail("tier-check island=" + std::to_string(islandBatches_[runningBatch_].island) +
         " member=" + std::to_string(fusionCheck_.row) + " time=" + std::to_string(time_) +
         " slot=" + std::to_string(slot.index()) + " fused write or member order mismatch");
}

void Scheduler::startFusionCheck(const kirima_fusion_body& body, std::uint64_t ready,
                                 FusionCounts& counts) {
    auto& check = fusionCheck_;
    try {
        check.records.resize(combTraceCapacity_);
        for (unsigned plane = 0; plane != 2; ++plane) {
            const auto words = store_.domainWords(plane ? Domain::Four : Domain::Two);
            check.domains[plane].assign(words.begin(), words.end());
        }
    } catch (const std::bad_alloc&) {
        return;  // No shadow has run. The ordinary tier check still uses the live VM.
    } catch (const std::length_error&) {
        return;
    }

    kirima_fusion_trace trace{check.records.data(), combTraceCapacity_, 0};
    kirima_fusion_batch view{nullptr,
                             {check.domains[0].data(), check.domains[1].data()},
                             combOffsets_.data(),
                             combEdges_.data(),
                             ready,
                             0,
                             0,
                             0,
                             &trace};
    check.hits.clear();
    check.nextHit = 0;
    if (ctx_.coverage().codeCounts().empty()) {
        body.evaluate(nullptr, &view);
    } else {
        // Fused replay runs first on private storage. Keep the member rank
        // with each probe so moving a hit across evaluations cannot pass.
        struct Shadow {
            FusionCheck& check;
            kirima_fusion_batch& batch;
            const Coverage& coverage;
            kirima_status record(std::uint32_t point, std::span<const std::uint64_t> states) const {
                const auto rank = std::countr_zero(batch.ready & ~batch.visited);
                try {
                    check.hits.push_back(
                        {static_cast<std::uint32_t>(rank), point, {states.begin(), states.end()}});
                } catch (const std::bad_alloc&) {
                    return KIRIMA_ERROR;
                } catch (const std::length_error&) {
                    return KIRIMA_ERROR;
                }
                return KIRIMA_DONE;
            }
        };
        static constexpr kirima_code_coverage_api_v2 service{
            {sizeof(kirima_code_coverage_api_v2),
             [](kirima_context* ctx, uint32_t point) {
                 return reinterpret_cast<Shadow*>(ctx)->record(point, {});
             }},
            [](kirima_context* ctx, uint32_t index, const std::uint64_t* states) {
                const auto& shadow = *reinterpret_cast<Shadow*>(ctx);
                const auto n = shadow.coverage.expressionWords(index);
                if (!states || !n) return KIRIMA_ERROR;
                return shadow.record(index, {states, n});
            }};
        kirima_code_coverage_batch_v1 covered{view, &service.v1, 0};
        Shadow shadow{check, covered.batch, ctx_.coverage()};
        body.evaluate(reinterpret_cast<kirima_context*>(&shadow), &covered.batch);
        if (covered.failed) {
            outOfMemory();
            return;
        }
        view = covered.batch;
    }
    if (reportFusion_) {
        ++counts.calls;
        counts.members += std::popcount(view.visited);
        counts.writes += view.changes;
    }
    const auto& first = combSteps_[std::countr_zero(ready)].member;
    check.output = first.output;
    check.row = first.row;
    if (trace.count > trace.capacity || trace.count > combTraceCapacity_) {
        fail("tier-check island=" + std::to_string(islandBatches_[runningBatch_].island) +
             " member=" + std::to_string(check.row) + " time=" + std::to_string(time_) +
             " fused write trace overflow");
        return;
    }
    if (view.writes != trace.count) {
        failFusionCheck(first.output);
        return;
    }
    check.remaining = view.visited;
    check.count = trace.count;
    check.consumed = 0;
    check.writes = counters_.value(cWrites_) + view.writes;
    check.changes = counters_.value(cChanges_) + view.changes;
    check.subscriptions = counters_.value(cSubscriptions_);
    check.wakeups = counters_.value(cWakeups_);
    check.waitOrder = waitOrder_;
    check.active = true;
}

void Scheduler::checkFusionMember(ProcessId process) {
    auto& check = fusionCheck_;
    if (!check.remaining) {
        failFusionCheck(check.output);
        return;
    }
    check.rank = static_cast<std::uint32_t>(std::countr_zero(check.remaining));
    if (check.rank >= combSteps_.size() || combSteps_[check.rank].member.process != process) {
        failFusionCheck(check.output);
        return;
    }
    const auto& member = combSteps_[check.rank].member;
    check.row = member.row;
    check.output = member.output;
    check.remaining &= check.remaining - 1;
    check.subscriptions += boundWaits_[process.index()].wait.count;
    ++check.waitOrder;
}

void Scheduler::failFusionHit(std::optional<std::uint32_t> expected) {
    const auto& check = fusionCheck_;
    const bool recorded =
        check.nextHit < check.hits.size() && check.hits[check.nextHit].rank == check.rank;
    const auto where = "tier-check fused code hit mismatch in process " +
                       std::to_string(check.row) + " at hit " + std::to_string(check.nextHit);
    if (recorded && expected && *expected == check.hits[check.nextHit].point) {
        fail(where + " expression term states differ at index " + std::to_string(*expected));
        return;
    }
    fail(where + " expected " + (expected ? std::to_string(*expected) : "end") + " got " +
         (recorded ? std::to_string(check.hits[check.nextHit].point) : "end"));
}

void Scheduler::checkFusionHit(std::uint32_t point, std::span<const std::uint64_t> states) {
    auto& check = fusionCheck_;
    if (!check.active) return;
    if (check.nextHit >= check.hits.size() || check.hits[check.nextHit].rank != check.rank ||
        check.hits[check.nextHit].point != point ||
        !std::ranges::equal(check.hits[check.nextHit].states, states)) {
        failFusionHit(point);
        return;
    }
    ++check.nextHit;
}

void Scheduler::checkFusionWrite(SlotBits target, const std::uint64_t* value) {
    auto& check = fusionCheck_;
    if (!check.active) return;
    const auto& layout = store_.layout(target.slot);
    if (target.slot != check.output || target.elem || target.lsb ||
        (target.width && target.width != layout.width) || check.consumed >= check.count) {
        failFusionCheck(target.slot);
        return;
    }
    const auto& record = check.records[check.consumed++];
    const auto* live = store_.element(target.slot, 0);
    const bool four = layout.domain == Domain::Four;
    const auto bits = mask(layout.width);
    const bool approximate = four && store_.approximateTwoState();
    const auto newA = (approximate ? value[0] & ~value[1] : value[0]) & bits;
    const auto newB = four && !approximate ? value[1] & bits : 0;
    if (record.member != check.rank || record.slot != target.slot.index() ||
        record.old_a != live[0] || record.old_b != (four ? live[1] : 0) || record.new_a != newA ||
        record.new_b != newB)
        failFusionCheck(target.slot);
}

void Scheduler::rearmComb(ProcessId p) {
    auto& proc = processes_[p.index()];
    auto& binding = boundWaits_[p.index()];
    binding.generation = ++proc.gen;
    binding.order = ++waitOrder_;
    counters_.increment(cSubscriptions_, binding.wait.count);
}

void Scheduler::evaluateFusedComb(const kirima_fusion_body& fusion, std::uint64_t ready,
                                  FusionCounts& counts) {
    kirima_fusion_batch view{
        interruptTaken_ ? nullptr : interruptFlag_,
        {store_.domainWords(Domain::Two).data(), store_.domainWords(Domain::Four).data()},
        combOffsets_.data(),
        combEdges_.data(),
        ready,
        0,
        0,
        0,
        nullptr,
    };
    if (ctx_.coverage().codeCounts().empty()) {
        if (!parallel_ || !parallel_->evaluateFused(fusion, view))
            fusion.evaluate(toC(ctx_), &view);
    } else {
        const auto* service =
            static_cast<const kirima_code_coverage_api_v2*>(kirima_get_kernel_api()->query_service(
                KIRIMA_SERVICE_CODE_COVERAGE, KIRIMA_CODE_COVERAGE_EXPR_VERSION));
        kirima_code_coverage_batch_v1 covered{view, &service->v1, 0};
        fusion.evaluate(toC(ctx_), &covered.batch);
        if (covered.failed) {
            fail("invalid generated coverage point in fused body");
            return;
        }
        view = covered.batch;
    }
    const auto visits = static_cast<std::uint64_t>(std::popcount(view.visited));
    counters_.increment(cMemberEvals_, visits);
    counters_.increment(cWrites_, view.writes);
    counters_.increment(cChanges_, view.changes);
    // Every edge leads to a later member. With synchronous observers excluded,
    // publishing the completed wait prefix here retains the original order.
    while (view.visited) {
        const auto p = combSteps_[std::countr_zero(view.visited)].member.process;
        view.visited &= view.visited - 1;
        auto& proc = processes_[p.index()];
        if (proc.gen == boundWaits_[p.index()].generation) ++proc.gen;
        proc.flushOnResume = false;
        if (!fusedEvals_.empty()) ++fusedEvals_[p.index()];
        rearmComb(p);
    }
    if (reportFusion_) {
        ++counts.calls;
        counts.members += visits;
        counts.writes += view.changes;
    }
    // The signal handler latches its flag for the run. Consume it only after
    // every completed write, logical counter and wait is visible.
    takeInterrupt();
}

// The general queue still decides when this batch may run. A queued outside
// event, a partly armed startup batch, or a live observer keeps its ordinary
// position. Only changes to a member's proved output use local propagation.
void Scheduler::evaluateCombGroup(std::uint32_t batch, FusionRegion& region) {
    auto& counts = region.counts;
    auto& pending = islandBatches_[batch];
    if (ending_) return;
    if (ctx_.vpi().enabled() || ctx_.dump().glitches() || liveNbaEvents_ || !heldOf_.empty() ||
        !clocking_.empty() || !samplesByClock_.empty()) {
        if (reportFusion_) ++counts.observerFallbacks;
        return;
    }
    if (pending.phase != 0 || !combHostReady_(combHost_) ||
        !regions_[static_cast<int>(Region::Active)].empty() || raceOrder_ || tracingRace() ||
        !lateChanges_.empty() || walking_ || draining_ || waitOrder_ >= UINT64_MAX - 65) {
        if (reportFusion_) ++counts.schedulingFallbacks;
        return;
    }
    std::uint64_t ready = 0;
    for (const auto& entry : pending.dirty) {
        if (processes_[entry.process].gen != entry.generation) continue;
        const auto at = std::ranges::find_if(combSteps_, [&](const auto& step) {
            return step.member.process.index() == entry.process;
        });
        if (at == combSteps_.end() || !(region.mask & (UINT64_C(1) << (at - combSteps_.begin())))) {
            if (reportFusion_) ++counts.schedulingFallbacks;
            return;
        }
        ready |= UINT64_C(1) << (at - combSteps_.begin());
    }
    for (auto remaining = region.mask; remaining; remaining &= remaining - 1) {
        const auto i = std::countr_zero(remaining);
        const auto& m = combSteps_[i].member;
        const auto p = m.process.index(), s = m.output.index();
        const auto& proc = processes_[p];
        const auto& binding = boundWaits_[p];
        if (subscriptions_[s].observationGeneration == UINT64_MAX ||
            subscriptions_[s].observationGeneration != combSteps_[i].observationGeneration ||
            subscriptions_[s].shared || !slotMonitors_[s].empty() || monitorSlot_[s] ||
            (s < modulePathSources_.size() && modulePathSources_[s].count)) {
            if (reportFusion_) ++counts.observerFallbacks;
            return;
        }
        if (!binding.order || proc.done ||
            (!(ready & (UINT64_C(1) << i)) && binding.generation != proc.gen) ||
            !proc.pending.empty() || proc.hasWaitResources()) {
            if (reportFusion_) ++counts.schedulingFallbacks;
            return;
        }
    }
    const auto* fusion =
        runningKnownIsland_ != UINT32_MAX && knownCombFusion_ ? knownCombFusion_ : combFusion_;
    // A wall-clock deadline requires a kernel call at every checkpoint.
    // Keep that case on the established per-member path.
    if (fusion && ready && !wallTimeLimit_ && !combSteps_.front().member.evaluate) {
        startFusionCheck(*fusion, ready, counts);
        return;  // The live VM uses the original dirty heap and wait delivery.
    }
    pending.dirty.clear();
    if (fusion && ready && !wallTimeLimit_) {
        evaluateFusedComb(*fusion, ready, counts);
        return;
    }
    readyComb_ = ready;
    while (readyComb_ && !ending_) {
        const auto& step = combSteps_[std::countr_zero(readyComb_)];
        readyComb_ &= readyComb_ - 1;
        const auto p = step.member.process;
        auto& proc = processes_[p.index()];
        auto& binding = boundWaits_[p.index()];
        // An internal notification ends the old wait exactly once, even when
        // several predecessors changed in this batch.
        if (proc.gen == binding.generation) ++proc.gen;
        proc.flushOnResume = false;
        writingComb_ = &step;
        counters_.increment(cMemberEvals_);
        if (step.member.evaluate) {
            const auto status = step.member.evaluate(toC(ctx_), proc.frame);
            if (status == KIRIMA_DONE)
                rearmComb(p);
            else if (!ending_) {
                fail("generated combinational member did not complete");
            }
        } else {
            executeMember(p);  // tier-check evaluates each write against the VM.
        }
        writingComb_ = nullptr;
        if (takeInterrupt()) break;
    }
}

void Scheduler::evaluateIsland(std::uint32_t batch) {
    runningBatch_ = batch;
    if (levelMarks_) --waitingBatches_[islandBatches_[batch].island];
    counters_.increment(cWakeups_);
    const bool known =
        islandState_.known && islandState_.known(islandState_.frame, islandBatches_[batch].island);
    runningKnownIsland_ = known ? islandBatches_[batch].island : UINT32_MAX;
    counters_.increment(known ? cIslandKnown_ : cIslandEvals_);
    if (reportIslandStates_) {
        auto& stats = islandStates_[islandBatches_[batch].island];
        ++(known ? stats.two : stats.four);
    }
    auto* region = fusionFor(islandBatches_[batch].island);
    FusionCounts* clocked = nullptr;
    auto* clock = clockDomain_ ? &*clockDomain_ : nullptr;
    const bool clockEdge = clock && region && region->counts.clockDomain;
    if (clockEdge) beginClockEdge(*clock, islandBatches_[batch], region->counts);
    // The binding accounts for every island member in the design.
    // Ignore the time-zero fan-out until a clock edge actually arrives.
    if (clock && clock->time != time_) clock = nullptr;
    if (region) {
        if (region->mask) {
            evaluateCombGroup(batch, *region);
        } else if (raceOrder_ || tracingRace() || liveNbaEvents_ || ctx_.vpi().enabled() ||
                   !heldOf_.empty() || wallTimeLimit_) {
            if (reportFusion_ && !clockEdge) ++region->counts.observerFallbacks;
        } else {
            const auto& pending = islandBatches_[batch];
            // A single port driver can still wake several clocked members
            // while the same Active entry is running.
            if (pending.phase ||
                (pending.dirty.size() == 1 && processes_[pending.dirty.front().process].clocked)) {
                if (reportFusion_ && !clockEdge) ++region->counts.schedulingFallbacks;
            } else {
                clocked = &region->counts;
            }
        }
    }
    // Clock fan-out and independent straight-line runs often arrive in
    // reference order. In that case every suffix is already a heap. Keep
    // executing each logical event, including P15's clock-domain checks.
    auto& initial = islandBatches_[batch];
    if (initial.dirty.size() >= 8)
        initial.ordered =
            std::ranges::adjacent_find(initial.dirty, [](const auto& a, const auto& b) {
                return !(b < a);
            }) == initial.dirty.end();
    auto* pool =
        parallel_ && !clock && !fusionCheck_.active && parallel_->beginBatch(initial.island)
            ? parallel_.get()
            : nullptr;
    auto* levels = runLevels_ && !(region && region->mask) && levels_->worthwhile(initial) &&
                           levels_->enter(batch)
                       ? levels_.get()
                       : nullptr;
    if (!levels && initial.marked) levels_->unmark(batch);
    while (!ending_) {
        if (levels) {
            const auto next = levels->step(islandBatches_[batch]);
            if (next == Levels::Step::Ran) {
                if (takeInterrupt()) break;
                continue;
            }
            if (next == Levels::Step::Leave) std::exchange(levels, nullptr)->leave(batch);
        }
        // A resume may create another batch and move the batch table.
        auto& pending = islandBatches_[batch];
        auto& dirty = pending.dirty;
        if (pending.first == dirty.size()) break;
        if (pool) pool->prepare(std::span(dirty).subspan(pending.first), pending.ordered);
        DirtyMember member;
        if (pending.ordered) {
            member = dirty[pending.first++];
        } else {
            std::pop_heap(dirty.begin() + pending.first, dirty.end());
            member = dirty.back();
            dirty.pop_back();
        }
        if (reportFusion_ && region) ++region->counts.heapPops;
        const auto& proc = processes_[member.process];
        if (proc.done || proc.gen != member.generation) continue;
        if (proc.component != UINT32_MAX && !enterIteration(proc.component, member)) break;
        if (clocked) {
            if (!proc.clocked) {
                issuingRun_ = nullptr;
            } else if (!issuingRun_ && !liveNbaEvents_) {
                issuingRun_ = clocked;
                firstIssueSlot_ = slotNbas_.size();
                countedRun_ = UINT32_MAX;
            }
        }
        counters_.increment(cMemberEvals_);
        if (fusionCheck_.active) {
            checkFusionMember(ProcessId{member.process});
            if (ending_) break;
        }
        const ProcessId id{member.process};
        if (levels) levels->taken(member.process);
        if (clock)
            executeClockMember(*clock, id);
        else
            executeMember(id);
        if (fusionCheck_.active && !ending_) {
            const auto& check = fusionCheck_;
            const auto& binding = boundWaits_[member.process];
            if (check.nextHit < check.hits.size() && check.hits[check.nextHit].rank == check.rank)
                failFusionHit({});
            else if ((check.consumed < check.count &&
                      check.records[check.consumed].member == check.rank) ||
                     binding.generation != processes_[member.process].gen ||
                     binding.order != check.waitOrder)
                failFusionCheck(check.output);
        }
        activeComponent_ = UINT32_MAX;
        if (takeInterrupt()) break;
        if (levels && levels->disturbed()) std::exchange(levels, nullptr)->leave(batch);
    }
    if (levels) levels->finish();
    if (fusionCheck_.active) {
        const auto& check = fusionCheck_;
        if (!ending_ && check.nextHit != check.hits.size()) failFusionHit({});
        if (!ending_ && (check.remaining || check.consumed != check.count ||
                         check.writes != counters_.value(cWrites_) ||
                         check.changes != counters_.value(cChanges_) ||
                         check.subscriptions != counters_.value(cSubscriptions_) ||
                         check.wakeups != counters_.value(cWakeups_) ||
                         !std::ranges::equal(check.domains[0], store_.domainWords(Domain::Two)) ||
                         !std::ranges::equal(check.domains[1], store_.domainWords(Domain::Four))))
            failFusionCheck(check.output);
        fusionCheck_.active = false;
    }
    if (parallel_) parallel_->discard();
    issuingRun_ = nullptr;
    runningKnownIsland_ = UINT32_MAX;
    runningBatch_ = UINT32_MAX;
    islandBatches_[batch].dirty.clear();
    islandBatches_[batch].first = 0;
    if (std::exchange(islandBatches_[batch].marked, false)) {
        --markedBatches_;
        islandBatches_[batch].rows.clear();
        islandBatches_[batch].nextRow = 0;
    }
    islandBatches_[batch].ordered = false;
    freeBatches_.push_back(batch);
}

void Scheduler::schedule(Region r, Event e, std::uint64_t delay) {
    e.origin = r;
    if (delay == 0) {
        enqueueRegion(r, e);
        return;
    }
    if (delay > UINT64_MAX - time_) {  // past the largest time: an error of the design (8)
        overflow_ = true;
        return;
    }
    pushFuture({time_ + delay, seq_++, r, e});
}

std::vector<Scheduler::QueuedTime> Scheduler::queuedTimes() const {
    std::vector<QueuedTime> result;
    const auto collect = [&](std::uint64_t tick, const Event& event) {
        if (event.kind == Kind::Vpi && !ctx_.vpi().scheduledLive(event.id, event.gen)) return;
        if (event.kind == Kind::TimingTimer) {
            const auto& check = timingChecks_[event.id];
            if (!check.active || check.generation != event.gen) return;
        }
        result.push_back({tick, event.kind == Kind::Vpi ? event.id : UINT32_MAX});
    };
    if (!postponed_) {
        for (int i = 0; i < static_cast<int>(Region::Postponed); ++i)
            for (const auto& event : regions_[i])
                collect(time_, event);
    }
    for (const auto& bucket : wheel_)
        for (const auto& row : bucket)
            collect(row.time, row.event);
    for (const auto& row : heap_)
        collect(row.time, row.event);
    std::ranges::sort(result, {}, &QueuedTime::ticks);
    return result;
}
void Scheduler::vpiSchedule(Region region, std::uint32_t id, std::uint64_t generation,
                            std::uint64_t delay) {
    if (postponed_ && delay == 0) {
        runtimeError("VPI event in the read-only region");
        return;
    }
    // The Pre-Active region runs once in a time slot. A callback asked for
    // with no delay after it has run is an event of the region group that
    // is running (SCHEDULER_SPEC.md 17.2).
    if (delay == 0 && region == Region::PreActive && preActiveDone_)
        region = evaluationGroup_ == Group::Reactive ? Region::Reactive : Region::Active;
    Event event{Kind::Vpi, region, id, generation};
    if (delay != 0 || region != Region::PreActive) {
        schedule(region, event, delay);
        return;
    }
    auto& queue = regions_[static_cast<int>(region)];
    const auto at = std::find_if(queue.begin(), queue.end(), [&](const auto& row) {
        return row.kind == Kind::Vpi && row.id > id;
    });
    queue.insert(at, event);
    occupiedRegions_ |= regionBit(region);
}
bool Scheduler::vpiCallbackPoint(Region region, bool cleanup) {
    begin();
    if (!cleanup && takeInterrupt()) return false;
    if (!cleanup && limits_.maxSlotEvents != 0 && eventsThisSlot_ >= limits_.maxSlotEvents) {
        setEndNote(std::to_string(limits_.maxSlotEvents) +
                   " events ran in one time slot (--max-slot-events=" +
                   std::to_string(limits_.maxSlotEvents) + ")");
        requestEnd(EndReason::ZeroTimeLimit, 1);
        return false;
    }
    ++eventsThisSlot_;
    counters_.increment(cEvents_[static_cast<int>(region)]);
    return true;
}
void Scheduler::forceFromVpi(SlotBits target, const std::uint64_t* value, bool releasing) {
    markHeld(target.slot, false, false);
    SlotPart part{target.slot, target.elem, 1, target.lsb, target.width};
    if (releasing)
        release(Hold::Force, part);
    else {
        hold(Hold::Force, kVpiHolder, part);
        writeHeld(Hold::Force, kVpiHolder, target, value);
    }
}

void Scheduler::pushFuture(const Future& f) {
    if (f.time - time_ < kWheel) {
        wheel_[f.time % kWheel].push_back(f);
        ++wheelCount_;
        return;
    }
    pushHeap(f);
}
void Scheduler::pushHeap(const Future& f) {
    // 4-ary heap: the children of i are 4i+1 .. 4i+4.
    heap_.push_back(f);
    std::size_t i = heap_.size() - 1;
    while (i > 0) {
        const std::size_t parent = (i - 1) / 4;
        if (!before(heap_[i], heap_[parent])) break;
        std::swap(heap_[i], heap_[parent]);
        i = parent;
    }
}

// Deep check: the future events (docs/notes/deep-checks.md). advance() scans the
// wheel's buckets 1 to kWheel - 1 ahead of now and empties the bucket it takes,
// and pushFuture() puts an event there only when it is less than kWheel ahead,
// so every wheel event must lie in its bucket and in (now, now + kWheel); the
// count must match; the heap must keep its order; nothing may be due by now.
bool Scheduler::checkFutureEvents() {
    const auto broken = [&](const std::string& what) {
        fail("deep check future-events: " + what + " at time " + std::to_string(time_));
        return false;
    };
    std::uint64_t count = 0;
    for (std::uint64_t b = 0; b < kWheel; ++b)
        for (const Future& f : wheel_[b]) {
            ++count;
            if (f.time % kWheel != b || f.time <= time_ || f.time - time_ >= kWheel)
                return broken("a wheel event for time " + std::to_string(f.time) +
                              " is in bucket " + std::to_string(b));
        }
    if (count != wheelCount_)
        return broken("the wheel holds " + std::to_string(count) + " events but counts " +
                      std::to_string(wheelCount_));
    for (std::size_t i = 1; i < heap_.size(); ++i)
        if (before(heap_[i], heap_[(i - 1) / 4])) return broken("the event heap is out of order");
    for (const Future& f : heap_)
        if (f.time <= time_)
            return broken("a heap event for time " + std::to_string(f.time) + " is not ahead");
    return true;
}

// Deep check: the bits of a value above its width are 0, in both the a and the
// b words of a four-state value (wide.h). Only the last chunk can have them.
// It runs inside noexcept callers (flushHeapChanges): without memory for the
// text, the run still ends as an internal error.
bool Scheduler::checkValueForm(SlotId s, std::uint32_t elem, const std::uint64_t* now) noexcept {
    const SlotLayout& l = store_.layout(s);
    if ((l.domain != Domain::Four && l.domain != Domain::Two) || l.width % 64 == 0) return true;
    const std::uint32_t chunks = (l.width + 63) / 64;
    const std::uint32_t stride = l.domain == Domain::Four ? 2 : 1;
    const std::uint64_t above = ~std::uint64_t{0} << (l.width % 64);
    for (std::uint32_t w = 0; w < stride; ++w)
        if ((now[std::size_t{chunks - 1} * stride + w] & above) != 0) {
            try {
                fail("deep check value-form: slot " + std::to_string(s.index()) + " element " +
                     std::to_string(elem) + " of width " + std::to_string(l.width) +
                     " has bits above its width");
            } catch (...) {  // building the text: bad_alloc or length_error
                requestEnd(EndReason::Internal, 1);
            }
            return false;
        }
    return true;
}

// Deep check: the process records (docs/notes/deep-checks.md). Every wait of a
// process has a number (Process::gen) that the waits, wake, kill and ended
// advance; a queued item that carries another number is stale and is dropped
// when it comes up. A released place is a finished, emptied record; the count
// of unfinished runtime processes is right; a process has at most one current
// resume ahead, and none once it is done. deepAhead_ marks the processes that
// have one, for checkSubscriptions.
bool Scheduler::checkProcesses() {
    // The text is built only for a broken invariant: these loops run at
    // every time step.
    const auto broken = [&](const std::string& what) {
        fail("deep check processes: " + what + " at time " + std::to_string(time_));
        return false;
    };
    const auto place = [](ProcessId p) { return "released place " + std::to_string(p.index()); };
    deepReleased_.assign(processes_.size(), 0);
    for (const ProcessId p : freeProcesses_) {
        if (p.index() >= processes_.size()) return broken(place(p) + " does not exist");
        if (deepReleased_[p.index()]++ != 0) return broken(place(p) + " is listed twice");
        const Process& proc = processes_[p.index()];
        if (!proc.done || proc.fn != nullptr || proc.frame != nullptr || proc.gen >= kReuseGenLimit)
            return broken(place(p) + " is not a finished, emptied record");
    }
    std::uint64_t live = 0;
    for (const Process& proc : processes_)
        if (proc.runtimeCreated && !proc.done) ++live;
    if (live != liveRuntime_)
        return broken(std::to_string(live) + " runtime processes are unfinished but " +
                      std::to_string(liveRuntime_) + " are counted");
    deepAhead_.assign(processes_.size(), 0);
    const auto resume = [&](const Future& f) {
        if (f.event.kind != Kind::Resume) return true;
        if (f.event.id >= processes_.size()) return broken("a resume ahead names no process");
        const Process& proc = processes_[f.event.id];
        if (proc.gen != f.event.gen) return true;  // stale
        if (proc.done)
            return broken("finished process " + std::to_string(f.event.id) +
                          " has a current resume ahead");
        if (deepAhead_[f.event.id]++ != 0)
            return broken("process " + std::to_string(f.event.id) +
                          " has two current resumes ahead");
        return true;
    };
    for (const std::vector<Future>& bucket : wheel_)
        for (const Future& f : bucket)
            if (!resume(f)) return false;
    for (const Future& f : heap_)
        if (!resume(f)) return false;
    return true;
}

// Deep check: the slot subscriptions and the waiters of named events. Stale ones
// may remain until a sweep or until they come up; a current one (its number is
// its process's) names a process that is not done and does not also wait on a
// delay, and no item is ahead of its process's number. Uses the marks that
// checkProcesses left in deepAhead_.
bool Scheduler::checkSubscriptions() {
    const auto problem = [&](ProcessId p, std::uint64_t gen) -> const char* {
        if (p.index() >= processes_.size()) return "names no process";
        const Process& proc = processes_[p.index()];
        if (gen > proc.gen) return "is ahead of its process's wait number";
        if (gen != proc.gen) return nullptr;  // stale
        if (proc.done) return "is current for a finished process";
        if (deepAhead_[p.index()] != 0)
            return "is current for a process that also waits on a delay";
        return nullptr;
    };
    const auto broken = [&](const std::string& what) {
        fail("deep check subscriptions: " + what + " at time " + std::to_string(time_));
        return false;
    };
    for (std::size_t s = 0; s < subscriptions_.size(); ++s)
        for (const Subscription& sub : subscriptions_[s].entries)
            if (const char* what = problem(sub.process, sub.gen))
                return broken("a subscription of process " + std::to_string(sub.process.index()) +
                              " to slot " + std::to_string(s) + " " + what);
    for (std::size_t e = 0; e < events_.size(); ++e)
        for (const Waiter& w : events_[e].waiters)
            if (const char* what = problem(w.process, w.gen))
                return broken("a waiter of process " + std::to_string(w.process.index()) +
                              " on event " + std::to_string(e) + " " + what);
    return true;
}

// Deep check: the NBA records, the heap's pools and the activation records
// (docs/notes/deep-checks.md, step 3). liveNbaEvents_ counts the Active event
// controls; at the end of a time slot no captured NBA is ready or being
// applied; the heap and the activation store check their own tables.
bool Scheduler::checkNbaHeapActivations() {
    const auto broken = [&](std::string_view area, std::string_view what) {
        fail("deep check " + std::string(area) + ": " + std::string(what) + " at time " +
             std::to_string(time_));
        return false;
    };
    std::uint64_t active = 0;
    for (const auto& record : nbaEvents_)
        if (record.state == NbaEventState::Active) ++active;
    if (active != liveNbaEvents_)
        return broken("nba", std::to_string(active) + " event controls are active but " +
                                 std::to_string(liveNbaEvents_) + " are counted");
    for (std::size_t i = 0; i < capturedNbas_.size(); ++i)
        if ((capturedNbas_[i].state == NbaState::Ready && capturedNbas_[i].due <= time_) ||
            capturedNbas_[i].state == NbaState::Executing)
            return broken("nba", "captured NBA " + std::to_string(i) +
                                     " is still ready or being applied after its region");
    if (const HeapPoolCheck heap = ctx_.heap().checkPools(); !heap.problem.empty())
        return broken("heap", std::string(heap.pool) + ": " + std::string(heap.problem));
    if (const std::string_view problem = ctx_.activations().checkCounts(); !problem.empty())
        return broken("activations", problem);
    return true;
}

bool Scheduler::advance(const std::uint64_t* horizon) {
    if constexpr (kDeepChecks) {
        if (!checkFutureEvents()) return false;
        if (!checkProcesses() || !checkSubscriptions() || !checkNbaHeapActivations()) return false;
    }
    const bool vpiEnabled = ctx_.vpi().enabled();
    if (timingStaleTimers_ != 0) dropStaleTimingTimers();
    // A canceled VPI event is no longer an event and must not make a time
    // slot of its own (SCHEDULER_SPEC.md 3: time advances to the next time
    // with events). Only a cancellation leaves one in the queues, so they
    // are searched only after one.
    if (vpiEnabled && std::exchange(vpiStale_, false)) {
        const auto stale = [&](const Future& event) {
            return event.event.kind == Kind::Vpi &&
                   !ctx_.vpi().scheduledLive(event.event.id, event.event.gen);
        };
        for (auto& bucket : wheel_)
            wheelCount_ -= std::erase_if(bucket, stale);
        if (std::any_of(heap_.begin(), heap_.end(), stale)) {
            // The survivors stay in the heap: moving one into the wheel
            // would put it after wheel events scheduled later.
            auto previous = std::move(heap_);
            heap_.clear();
            for (const auto& event : previous)
                if (!stale(event)) pushHeap(event);
        }
    }

    // The earliest future time: the nearest wheel bucket or the heap's top.
    std::uint64_t next = UINT64_MAX;
    bool found = false;
    if (wheelCount_ != 0) {
        for (std::uint64_t i = 1; i < kWheel; ++i) {
            if (!wheel_[(time_ + i) % kWheel].empty()) {
                next = time_ + i;
                found = true;
                break;
            }
        }
    }
    if (!heap_.empty() && (!found || heap_[0].time < next)) {
        next = heap_[0].time;
        found = true;
    }
    // A skew check's open window does not keep the run going: when only
    // timers are left, the run ends and the windows report nothing (O9).
    if (found && horizon == nullptr && onlyTimingTimers()) found = false;
    const bool hostTime = horizon && (!found || next > *horizon);
    if (hostTime) {
        if (time_ == *horizon) return false;
        next = *horizon;
    } else if (!found)
        return false;
    if (next > limits_.maxTime) {
        time_ = limits_.maxTime;
        requestEnd(EndReason::TimeLimit, 1);
        return false;
    }
    time_ = next;
    slotBegun_ = false;
    counters_.increment(cTimeAdvances_);

    if (hostTime) {
        ctx_.vpi().nextTime();
        return true;
    }
    auto& bucket = wheel_[next % kWheel];
    if (heap_.empty() || heap_[0].time != next) {
        // Each region sees wheel events in their original scheduling order:
        // a bucket holds them in that order. Sort only when the heap has
        // events at this time too.
        for (const Future& f : bucket)
            if (f.time == next) enqueueRegion(f.region, f.event);
        wheelCount_ -= bucket.size();
        bucket.clear();
        if (vpiEnabled) ctx_.vpi().nextTime();
        return true;
    }

    auto& due = due_;
    due.clear();
    for (const Future& f : bucket)
        if (f.time == next) due.push_back(f);
    wheelCount_ -= bucket.size();
    bucket.clear();
    while (!heap_.empty() && heap_[0].time == next) {
        due.push_back(heap_[0]);
        heap_[0] = heap_.back();
        heap_.pop_back();
        std::size_t i = 0;
        for (;;) {
            std::size_t best = i;
            for (std::size_t c = 4 * i + 1; c <= 4 * i + 4 && c < heap_.size(); ++c)
                if (before(heap_[c], heap_[best])) best = c;
            if (best == i) break;
            std::swap(heap_[i], heap_[best]);
            i = best;
        }
    }
    std::sort(due.begin(), due.end(),
              [](const Future& x, const Future& y) { return before(x, y); });
    for (const Future& f : due)
        enqueueRegion(f.region, f.event);
    ctx_.vpi().nextTime();
    return true;
}

// --- The reference algorithm (SCHEDULER_SPEC.md 3) ---------------------------

void Scheduler::dispatchThrough(const std::uint64_t* horizon) {
    clockingSealed_ = true;
    begin();
    for (;;) {
        if (ending_) break;
        if (!anyEvents(Region::Preponed, Region::Postponed) && !advance(horizon)) break;
        runSlot();
    }
}

bool Scheduler::runThrough(std::uint64_t until) {
    if (until < time_ || ending_) return false;
    dispatchThrough(&until);
    return !ending_;
}

// --- An embedded model's time slot (SCHEDULER_SPEC.md, "Approved embedded
// time slot"; LIB_EXPORT_SPEC.md 4) ------------------------------------------

bool Scheduler::enterEmbedded(std::uint64_t at) {
    if (ending_ || at < time_) return false;
    clockingSealed_ = true;
    begin();
    if (embeddedOpen_) {
        if (at == time_) return true;
        embeddedOpen_ = false;
        closeSlot();
        if (ending_) return false;
    }
    // The model's own time slots before the host's time run whole; a design
    // that LIB_EXPORT_SPEC.md 2 accepts has none after time 0.
    while (time_ < at) {
        if (anyEvents(Region::Preponed, Region::Postponed)) {
            runSlot();
        } else {
            if (!advance(&at)) return false;
            if (time_ < at) runSlot();
        }
        if (ending_) return false;
    }
    openSlot();
    embeddedOpen_ = true;
    return !ending_;
}

bool Scheduler::settleEmbedded(SafePointHook firstNba) {
    if (!embeddedOpen_ || ending_) return false;
    firstNba_ = firstNba;
    settleSlot();
    firstNba_ = {};
    return !ending_;
}

void Scheduler::closeEmbedded() {
    if (!embeddedOpen_) return;
    embeddedOpen_ = false;
    closeSlot();
}

EndReason Scheduler::run() {
    dispatchThrough(nullptr);
    cancelNbaEvents();
    cancelCapturedNbas();
    if (ending_) cancelManagedEventOperations();
    publishPropertyCounts();
    publishTimingCounts();
    counters_.set(cEndTime_, time_);
    counters_.setText(cEndReason_, endReasonName(reason()));
    return reason();
}

SafePointHook Scheduler::setSafePointHook(SafePointHook hook) noexcept {
    return std::exchange(safePoint_, hook);
}
void Scheduler::safePoint() noexcept {
    if (ending_ || walking_ != 0 || draining_ || safePoint_.fn == nullptr) return;
    safePoint_.fn(safePoint_.frame);
    // A collection clears weak references, and a wait may have read one.
    if (!lateChanges_.empty()) flushHeapChanges();
}
bool Scheduler::visitMonitorStrings(bool (*visitor)(void*, std::uint64_t) noexcept,
                                    void* frame) const noexcept {
    for (std::uint32_t i = 0; i < monitors_.size(); ++i) {
        const auto& monitor = monitors_[i];
        if (!monitor.spec.stringValue || !live({i, monitor.serial})) continue;
        for (const auto word : monitor.last)
            if (visitor == nullptr || !visitor(frame, word)) return false;
    }
    return true;
}
bool Scheduler::visitPendingValues(PendingValueVisitor visitor, void* frame) const noexcept {
    for (const NbaRecord& n : slotNbas_)
        if (!visitor(frame, n.slot, n.payload(arena_))) return false;
    for (const auto& n : delayedNbas_)
        if (!n.value.empty() && !visitor(frame, n.slot, n.value)) return false;
    for (const CapturedNba& batch : capturedNbas_)
        if (batch.state != NbaState::Free)
            for (const NbaField& field : batch.fields) {
                // Each captured property holds a pin on the entire instance
                // (8.29), and visitPendingHandles gives its handle.
                if (field.property != kNone) continue;
                if (!visitor(frame, field.target.slot,
                             {batch.value.data() + field.offset, field.words}))
                    return false;
            }
    for (const DelayedDriver& d : drivers_)
        // The value of a user-defined nettype holds no handle (6.6.7).
        if (d.pending && d.fields.empty() && !visitor(frame, d.slot, d.value)) return false;
    for (std::size_t s = 0; s < heldOf_.size(); ++s) {
        if (heldOf_[s] == kNotHeld) continue;
        const Held& h = held_[heldOf_[s]];
        const SlotId slot{static_cast<std::uint32_t>(s)};
        if (!h.base.empty() && !visitor(frame, slot, h.base)) return false;
        const SlotLayout& layout = store_.layout(slot);
        const auto stride = elementWords(layout.domain, layout.width);
        for (unsigned level = 0; level < 2; ++level) {
            if (h.value[level].empty()) continue;
            for (std::uint32_t e = 0; e < layout.elements; ++e) {
                const auto first = h.owner[level].begin() + std::size_t{e} * layout.width;
                const bool live = std::any_of(first, first + layout.width,
                                              [](ProcessId owner) { return owner != kNoHolder; });
                if (live && !visitor(frame, slot,
                                     {h.value[level].data() + std::size_t{e} * stride, stride}))
                    return false;
            }
        }
    }
    return true;
}

bool Scheduler::visitPendingHandles(bool (*visitor)(void*, ObjectFieldId, W4) noexcept,
                                    void* frame) const noexcept {
    for (const CapturedNba& batch : capturedNbas_)
        for (const CapturedProperty& property : batch.properties)
            if (property.handle && !visitor(frame, property.target.field, property.value.front()))
                return false;
    return true;
}

void Scheduler::runFinal(std::span<const ProcessId> finals) {
    parallel_.reset();
    if (reason() == EndReason::Internal) return;
    const bool wasEnding = ending_;
    const EndReason endReason = reason_;
    const int endLevel = level_;
    runningFinal_ = true;
    for (const ProcessId p : finals) {
        if (processes_[p.index()].done) continue;
        ending_ = false;
        counters_.increment(cWakeups_);
        const auto st = resumeProcess(p);
        markProcessDone(p);
        ++processes_[p.index()].gen;
        counters_.increment(cFinished_);
        // A run-time error of the design, or a limit on resources, that
        // the final procedure reached stays one (16.2); any other failure
        // is internal.
        const bool designError =
            ending_ && (reason_ == EndReason::Error || reason_ == EndReason::ResourceLimit);
        if (st == Status::Error && reason_ != EndReason::Internal && !designError) {
            if (error_.empty()) error_ = "a final procedure failed";
            reason_ = EndReason::Internal;
        }
        if (ending_) break;  // $finish, or a failure
    }
    runningFinal_ = false;
    if (ending_ && reason_ == EndReason::Internal) {
        counters_.setText(cEndReason_, endReasonName(EndReason::Internal));
        return;
    }
    ending_ = wasEnding;
    reason_ = endReason;
    level_ = endLevel;
}

bool Scheduler::anyEvents(Region first, Region last) const {
    const auto range = (regionBit(last) << 1) - regionBit(first);
    return (occupiedRegions_ & range) != 0;
}

std::optional<Region> Scheduler::firstOccupied(Region first, Region last) const {
    const auto range = (regionBit(last) << 1) - regionBit(first);
    const auto available = occupiedRegions_ & range;
    if (available == 0) return {};
    return static_cast<Region>(std::countr_zero(available));
}

bool Scheduler::moveFirst(Region first, Region last, Region to) {
    const auto found = firstOccupied(first, last);
    if (!found) return false;
    const auto from = *found;
    auto& q = regions_[static_cast<int>(from)];
    auto& dst = regions_[static_cast<int>(to)];
    if (dst.empty()) {
        dst.swap(q);
    } else {
        dst.insert(dst.end(), q.begin(), q.end());
        q.clear();
    }
    occupiedRegions_ = (occupiedRegions_ & ~regionBit(from)) | regionBit(to);
    ++movesThisSlot_;
    if (limits_.maxZeroDelay != 0 && movesThisSlot_ > limits_.maxZeroDelay) {
        const std::string n = std::to_string(limits_.maxZeroDelay);
        std::string note = n;
        note += " moves into the ";
        note += to == Region::Active ? "Active" : "Reactive";
        note += " region in one time slot (--max-zero-delay=";
        note += n;
        note += ')';
        setEndNote(std::move(note));
        requestEnd(EndReason::ZeroTimeLimit, 1);
    }
    return true;
}

// A time slot runs in three parts (SCHEDULER_SPEC.md, "Approved embedded
// time slot"): a direct run calls them in a row; an embedded model opens a
// slot once, settles it at each call of its host, and closes it once.
void Scheduler::runSlot() {
    openSlot();
    settleSlot();
    closeSlot();
}

void Scheduler::runIfOccupied(Region region) {
    if ((occupiedRegions_ & regionBit(region)) != 0 || safePoint_.fn != nullptr) runRegion(region);
}

void Scheduler::openSlot() {
    slotBegun_ = true;
    if (!clocking_.empty()) sampleClocking();
    if (!sampled_.empty()) sampleInputs();
    // The first time step has the initial values (17.7).
    if (time_ != 0)
        for (const auto set : unclockedFreeSets_)
            freeSetDue(set);
    for (const auto id : abortable_)
        if (const auto& engine = properties_[id].engine; engine && engine->live() != 0)
            schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id, 4}, 0);
    counters_.increment(cTimeSlots_);
    movesThisSlot_ = 0;
    eventsThisSlot_ = 0;
    runIfOccupied(Region::Preponed);
    runIfOccupied(Region::PreActive);
    preActiveDone_ = true;
}

void Scheduler::settleSlot() {
    // A pending report counts as an event of the Observed region (15.3), and
    // a recorded change of a timing check's terminal as one of the
    // Pre-Postponed region (UNSPECIFIED_BEHAVIOR.md O8).
    while (!ending_ && (anyEvents(Region::Active, Region::PrePostponed) || pendingProcesses_ != 0 ||
                        !timingPending_.empty())) {
        while (!ending_ &&
               (anyEvents(Region::Active, Region::PostObserved) || pendingProcesses_ != 0)) {
            counters_.increment(cActiveLoops_);
            runRegion(Region::Active);
            if (ending_) break;
            if (pendingProcesses_ != 0 && !anyEvents(Region::Inactive, Region::PreObserved)) {
                confirmReports();
                continue;
            }
            // An embedded model reads its outputs before its first NBA
            // region of a call (LIB_EXPORT_SPEC.md 4, rule 4).
            if (firstNba_.fn != nullptr &&
                firstOccupied(Region::Inactive, Region::PostObserved) == Region::Nba) {
                const auto hook = std::exchange(firstNba_, SafePointHook{});
                hook.fn(hook.frame);
            }
            moveFirst(Region::Inactive, Region::PostObserved, Region::Active);
        }
        while (!ending_ && anyEvents(Region::Reactive, Region::PostReNba)) {
            counters_.increment(cReactiveLoops_);
            runRegion(Region::Reactive);
            if (!ending_) moveFirst(Region::ReInactive, Region::PostReNba, Region::Reactive);
        }
        if (!ending_ && !anyEvents(Region::Active, Region::PostReNba)) {
            // The checks see the settled values of the slot; a notifier they
            // write runs the regions again (4.4.3.9).
            if (!timingPending_.empty()) {
                runTimingChecks();
                continue;
            }
            runIfOccupied(Region::PrePostponed);
        }
    }
}

void Scheduler::closeSlot() {
    if (!ending_) {
        // The final assertions, then the file monitors in the order made
        // and the monitor, then the strobes (SCHEDULER_SPEC.md 15.2,
        // SYSTEM_TASKS.md 4). A file monitor none of whose files is open
        // any more ends (SYSTEM_TASKS.md 6.2).
        postponed_ = true;
        if (!pendingOrder_.empty()) confirmFinals();
        for (std::size_t i = 0; i < fileMonitors_.size();) {
            if (!ctx_.files().live(fileMonitors_[i].to)) {
                countMonitorParts(fileMonitors_[i], false);
                clearDisplayReads(fileMonitors_[i]);
                const ProcessId p = fileMonitors_[i].process;
                fileMonitors_.erase(fileMonitors_.begin() + static_cast<std::ptrdiff_t>(i));
                // The monitor ends with its last file; its process ends
                // too, and the tier releases its frame (SYSTEM_TASKS.md 6.2).
                kill(p);
                endedFileMonitors_.push_back({p, processes_[p.index()].serial});
                continue;
            }
            if (fileMonitors_[i].due) {
                fileMonitors_[i].due = false;
                const FileTargets to = fileMonitors_[i].to;  // the run may add monitors
                const auto serial = fileMonitors_[i].serial;
                runDisplayMonitor(serial, fileMonitors_[i].process, &to, fileMonitors_[i].reads);
                if (i >= fileMonitors_.size() || fileMonitors_[i].serial != serial) continue;
            }
            ++i;
        }
        const bool due = monitor_.due && monitorOn_ && monitor_.process != kNoHolder;
        monitor_.due = false;
        if (due) runDisplayMonitor(monitor_.serial, monitor_.process, nullptr, monitor_.reads);
        runIfOccupied(Region::Postponed);
        strobeTargets_.clear();
        postponed_ = false;
        // The waveform takes the values at the end of the time slot
        // (WAVEFORM.md 4).
        if (!ending_ && ctx_.coverage().hasToggles()) ctx_.coverage().sampleToggles(store_);
        if (!ending_ && ctx_.coverage().hasFsms()) ctx_.coverage().sampleFsms(store_);
        if (ctx_.dump().busy()) ctx_.dump().endSlot(*this);
        if (ctx_.portDumps().busy()) ctx_.portDumps().endSlot(time_);
    }
    // What is placed between two time slots is for the Pre-Active region
    // of the next one.
    preActiveDone_ = false;
    // The arena of NBA values without a delay is freed with the slot at the
    // latest (SCHEDULER_SPEC.md 5).
    nbasApplied(waitingSlotNbas_);
    if (safePoint_.fn != nullptr) safePoint();
}

void Scheduler::watchRaceSlot(SlotId slot, std::uint32_t source) {
    if (raceSlots_.size() <= slot.index())
        raceSlots_.resize(std::size_t{slot.index()} + 1, UINT32_MAX);
    if (raceSlots_[slot.index()] == UINT32_MAX) raceSlots_[slot.index()] = source;
}
void Scheduler::raceEvent(RaceKind kind, std::uint32_t subject, std::uint32_t element,
                          std::span<const std::byte> bytes, RaceSite site) const noexcept {
    if (raceHook_.event)
        raceHook_.event(raceHook_.frame, {kind, time_, raceBody_, subject, element, site, bytes});
}
void Scheduler::observeRaceSlot(SlotId slot, std::uint32_t elem) const noexcept {
    if (slot.index() >= raceSlots_.size() || raceSlots_[slot.index()] == UINT32_MAX) return;
    const auto data = std::span(store_.element(slot, elem), store_.layout(slot).elemWords);
    raceEvent(RaceKind::Slot, raceSlots_[slot.index()], elem, std::as_bytes(data));
}

std::optional<std::uint64_t> Scheduler::raceKey(const Event& event) const noexcept {
    switch (event.kind) {
        case Kind::Resume: return event.id;
        case Kind::Island: return (UINT64_C(1) << 32) | islandBatches_[event.id].island;
        case Kind::Nba:
            if (raceNba_) return slotNbas_[event.id].origin.index();
            break;
        case Kind::NbaDelayed:
            if (raceNba_) return delayedNbas_[event.id].origin.index();
            break;
        case Kind::NbaCaptured:
            if (raceNba_ && capturedNbas_[event.id].serial == event.gen)
                return capturedNbas_[event.id].origin.index();
            break;
        default: break;
    }
    return {};
}

void Scheduler::chooseRaceEvent(std::deque<Event>& q) {
    // Presence in one queue does not suffice: after region promotion it may
    // contain entries from several regions. Keep callbacks and other ordered
    // events as barriers. Treat all members of an island as one origin.
    if (!raceOrder_ || !raceKey(q.front())) return;
    std::size_t count = 1;
    while (count < q.size() && count < 64 && q[count].origin == q.front().origin &&
           raceKey(q[count]))
        ++count;
    if (count == 1) return;
    const auto selected = raceOrder_->next() % count;
    const auto key = raceKey(q[selected]);
    // Take the first entry from the selected origin. In particular, an NBA
    // never overtakes an earlier NBA issued by the same process.
    auto first = q.begin();
    while (raceKey(*first) != key)
        ++first;
    std::rotate(q.begin(), first, std::next(first));
}

void Scheduler::expandNbaRuns() {
    // A host may enable race exploration after a group was queued. Restore
    // the individual entries before choosing from its logical 64-event window.
    for (auto& queue : regions_) {
        if (std::ranges::none_of(queue, [](const Event& e) { return e.following != 0; })) continue;
        std::deque<Event> expanded;
        for (const auto& event : queue)
            for (unsigned i = 0; i <= event.following; ++i)
                expanded.emplace_back(event.kind, event.origin, event.id + i, event.gen + i);
        queue.swap(expanded);
    }
    hasNbaRuns_ = false;
}

void Scheduler::runRegion(Region r) {
    auto& q = regions_[static_cast<int>(r)];
    // With no events or collection hook, the region has no work to publish.
    if (q.empty() && safePoint_.fn == nullptr) return;

    struct RestoreRegion {
        Region& current;
        Region previous;
        ~RestoreRegion() { current = previous; }
    } restoreRegion{executingRegion_, executingRegion_};
    executingRegion_ = r;
    struct RestoreGroup {
        Group& current;
        Group previous;
        ~RestoreGroup() { current = previous; }
    } restore{evaluationGroup_, evaluationGroup_};
    evaluationGroup_ = r == Region::Reactive ? Group::Reactive : Group::Active;
    while (!ending_ && !q.empty()) {
        // SIGINT is looked at before each event, so at every time-slot
        // boundary too (SCHEDULER_SPEC.md 16.2).
        if (takeInterrupt()) return;
        // The events of one time slot, in any region (CLI.md 2.6): this
        // stops processes that wake each other inside one region, which
        // move nothing between regions. The event past the limit does not
        // run.
        if (limits_.maxSlotEvents != 0 && eventsThisSlot_ == limits_.maxSlotEvents) {
            const std::string n = std::to_string(limits_.maxSlotEvents);
            std::string note = n;
            note += " events ran in one time slot (--max-slot-events=";
            note += n;
            note += ')';
            setEndNote(std::move(note));
            requestEnd(EndReason::ZeroTimeLimit, 1);
            return;
        }
        ++eventsThisSlot_;
        if (raceOrder_) {
            if (hasNbaRuns_) expandNbaRuns();
            if (q.size() > 1) chooseRaceEvent(q);
        }
        const Event e = q.front();
        if (e.following) {
            // Expose the unexecuted suffix before writing this NBA. A
            // synchronous callback can insert an older ready capture here.
            ++q.front().id;
            ++q.front().gen;
            --q.front().following;
        } else {
            q.pop_front();
        }
        execute(e);
    }
    // Queue ranges are inspected between region runs. Clear the bit before
    // the safe point, which can schedule another event in this region.
    if (q.empty()) occupiedRegions_ &= ~regionBit(r);
    safePoint();
}

void Scheduler::executeMember(ProcessId p) {
    auto& proc = processes_[p.index()];
    if (proc.flushOnResume) {
        proc.flushOnResume = false;
        if (!proc.pending.empty()) flushReports(p);
    }
    // proc may be stale after the call: the table may have grown.
    const auto st = resumeProcess(p);
    if (!lateChanges_.empty()) flushHeapChanges();
    switch (st) {
        case Status::Waiting: break;
        case Status::Done:
        case Status::Killed: ended(p); break;
        case Status::Error:
            if (error_.empty()) error_ = "a process failed";
            requestEnd(EndReason::Internal, 1);
            break;
        case Status::Stop: break;
    }
}

void Scheduler::nbasApplied(std::size_t count) {
    waitingSlotNbas_ -= count;
    if (waitingSlotNbas_) return;
    slotNbas_.clear();
    arena_.clear();
    if (levels_) levels_->clearNbas();
}

void Scheduler::execute(const Event& e) {
    counters_.increment(cEvents_[static_cast<int>(e.origin)]);
    switch (e.kind) {
        case Kind::Vpi: {
            const auto previous = evaluationGroup_;
            evaluationGroup_ = Group::Active;
            ctx_.vpi().dispatch(e.id, e.gen);
            evaluationGroup_ = previous;
            return;
        }
        case Kind::Island: evaluateIsland(e.id); return;
        case Kind::TimingTimer: timingTimer(e.id, e.gen); return;
        case Kind::Resume: {
            const auto& proc = processes_[e.id];
            if (proc.done || proc.gen != e.gen) return;
            if (proc.suspended) [[unlikely]] {
                processes_[e.id].due = true;
                return;
            }
            counters_.increment(cWakeups_);
            executeMember(ProcessId{e.id});
            return;
        }
        case Kind::Nba: {
            const NbaRecord n = slotNbas_[e.id];
            RestoreBody source{raceBody_, std::exchange(raceBody_, n.raceBody)};
            if (n.stringChar) {
                writeStringChar(n.slot, n.elem, n.charIndex, n.charByte);
            } else {
                // write consumes every input bit before calling guards or
                // monitors, which may grow the arena and the record table.
                // The value lives until no update of the table waits
                // (SCHEDULER_SPEC.md 5); no second snapshot is needed.
                write({.slot = n.slot, .elem = n.elem, .lsb = n.lsb, .width = n.width},
                      n.payload(arena_).data());
            }
            // The table and the arena are freed once none of their updates
            // waits, so NBAs that wake each other within one slot do not
            // grow them without bound (SCHEDULER_SPEC.md 5).
            nbasApplied(1);
            return;
        }
        case Kind::NbaBatch: levels_->apply(e); return;
        case Kind::NbaDelayed: {
            auto& n = delayedNbas_[e.id];
            RestoreBody source{raceBody_, std::exchange(raceBody_, n.raceBody)};
            if (n.stringChar) {
                const NbaRecord where = n;
                freeDelayedNbas_.push_back(e.id);
                writeStringChar(where.slot, where.elem, where.charIndex, where.charByte);
                return;
            }
            const std::vector<std::uint64_t> value = std::move(n.value);
            const NbaRecord where = n;
            write({.slot = where.slot, .elem = where.elem, .lsb = where.lsb, .width = where.width},
                  value.data());
            delayedNbas_[e.id].value.clear();
            freeDelayedNbas_.push_back(e.id);
            return;
        }
        case Kind::NbaCaptured: deliverCapturedNba({e.id, e.gen}); return;
        case Kind::TriggerNb: trigger(EventId{e.id}); return;
        case Kind::Writes: e.id == 0 ? beginWalk() : endWalk(); return;
        case Kind::TriggerValue: deliverEventValue(e); return;
        case Kind::Postponed: {
            if (e.gen == 0) {
                runPostponed(ProcessId{e.id});
            } else {
                const FileTargets to = strobeTargets_[e.gen - 1];  // the run may add strobes
                runPostponed(ProcessId{e.id}, &to);
            }
            return;
        }
        case Kind::Deferred: {
            const PendingReport r = std::move(deferredCalls_[e.id]);
            freeDeferred_.push_back(e.id);
            r.fn(toC(ctx_), r.frame, r.token, 1);
            return;
        }
        case Kind::Show:
            showHeld(SlotId{e.id}, static_cast<std::uint32_t>(e.gen), 0,
                     store_.layout(SlotId{e.id}).width);
            return;
        case Kind::StrengthDrive: deliverStrengthDrive(e.id, e.gen); return;
        case Kind::StrengthResolve: resolveStrengthComponent(e.id); return;
        case Kind::StrengthEdge: deliverStrengthEdge(e.id, e.gen); return;
        case Kind::StrengthDecay: deliverStrengthDecay(e.id, e.gen); return;
        case Kind::ClockingPublish: publishClocking(e.id); return;
        case Kind::ClockingDrive: applyClocking(e.id); return;
        case Kind::PropertyEvaluate:
            if (e.gen == 2)
                endDisabledExpects(e.id);
            else if (e.gen == 3)
                takeKeptSteps(e.id);
            else if (e.gen == 4)
                abortProperty(e.id);
            else if (e.gen != 5)
                evaluateProperty(e.id, e.gen != 0);
            tellAssertions();
            return;
        case Kind::PropertyCall: propertyCall(e.id); return;
        case Kind::FreeSolve: solveFreeSets(e.id); return;
        case Kind::Drive: {
            DelayedDriver& d = drivers_[e.id];
            if (!d.pending || d.gen != e.gen) return;  // dropped
            d.pending = false;
            // Copy all targets before callbacks can grow the driver table.
            const SlotBits target{d.slot, d.elem, d.lsb, d.width};
            const std::vector<std::uint64_t> value = d.value;
            if (!d.fields.empty()) {
                const std::vector<DelayedField> fields = d.fields;
                beginWalk();
                for (const DelayedField& field : fields)
                    write(field.at, value.data() + field.offset);
                endWalk();
                return;
            }
            const std::vector<DelayedSideUpdate> sides = d.sides;
            if (sides.empty()) {
                write(target, value.data());
                return;
            }
            // Defer notifications until the complete state has committed.
            beginWalk();
            write(target, value.data());
            for (const auto& side : sides) {
                const std::uint64_t bit = side.value ? 1 : 0;
                write(side.at, &bit);
            }
            endWalk();
            return;
        }
    }
}

// --- Waits -------------------------------------------------------------------

void Scheduler::waitDelay(ProcessId p, std::uint64_t ticks) {
    if (!lateChanges_.empty()) flushHeapChanges();
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    Process& proc = processes_[p.index()];
    if (tracingRace()) proc.awaitingRaceWake = true;
    ++proc.gen;
    const bool active = proc.group == Group::Active;
    if (ticks == 0) {
        const Region r = active ? Region::Inactive : Region::ReInactive;
        schedule(r, {Kind::Resume, r, p.index(), proc.gen}, 0);
    } else {
        const Region r = active ? Region::Active : Region::Reactive;
        schedule(r, {Kind::Resume, r, p.index(), proc.gen}, ticks);
    }
}

PreparedWait Scheduler::prepareWait(std::span<const WaitItem> items) {
    if (items.size() > kBothSlot - preparedArms_.size()) return {};
    if (std::any_of(items.begin(), items.end(), [&](const WaitItem& item) {
            return item.guard != nullptr || item.part.slot.index() >= store_.size();
        }))
        return {};
    const PreparedWait wait{static_cast<std::uint32_t>(preparedArms_.size()),
                            static_cast<std::uint32_t>(items.size())};
    // Reserve the entire range before publishing any prepared item. Geometric
    // growth keeps preparation linear over all processes.
    const auto total = preparedArms_.size() + items.size();
    if (total > preparedArms_.capacity())
        preparedArms_.reserve(
            std::max(total, std::min<std::size_t>(kBothSlot, 2 * preparedArms_.size())));
    for (const auto& item : items) {
        const auto& part = item.part;
        const auto match = static_cast<std::uint32_t>(preparedArms_.size());
        std::uint32_t test = match;
        const auto& layout = store_.layout(part.slot);
        const bool allElements =
            part.numElems == 0 || (part.firstElem == 0 && part.numElems == layout.elements);
        const bool allBits = part.width == 0 || (part.lsb == 0 && part.width == layout.width);
        std::uint64_t anyBits = 0;
        if (item.twoState && layout.domain == Domain::Four) {
            // Compared as it reads, by slotEventMatches.
        } else if (allElements && allBits) {
            switch (item.edge) {
                case Edge::Any:
                    test = kAnySlot;
                    anyBits = UINT64_MAX;
                    break;
                case Edge::Pos: test = kRiseSlot; break;
                case Edge::Neg: test = kFallSlot; break;
                case Edge::Both: test = kBothSlot; break;
            }
        } else if (allElements && item.edge == Edge::Any && layout.width <= 64 &&
                   (layout.domain == Domain::Two || layout.domain == Domain::Four) &&
                   part.lsb < layout.width && part.width <= layout.width - part.lsb) {
            anyBits = mask(part.width) << part.lsb;
        }
        preparedArms_.push_back({item, test, anyBits});
    }
    return wait;
}

void Scheduler::sweepSubscriptions(SlotSubscriptions& list) {
    auto& entries = list.entries;
    std::size_t keep = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (processes_[entry.process.index()].gen == entry.gen) list.retain(keep++, i);
    }
    entries.resize(keep);
    list.sweepAt = static_cast<std::uint32_t>(std::max<std::size_t>(16, 2 * keep));
}

void Scheduler::bindPreparedWait(ProcessId p, PreparedWait wait) {
    if (!wait.count || wait.first > preparedArms_.size() ||
        wait.count > preparedArms_.size() - wait.first)
        return;
    if (boundWaits_.size() <= p.index()) boundWaits_.resize(std::size_t{p.index()} + 1);
    auto& binding = boundWaits_[p.index()];
    if (binding.wait.count) return;
    binding.wait = wait;
    ensureSlotTables();
    for (std::uint32_t i = 0; i < wait.count; ++i) {
        const auto index = wait.first + i;
        auto& list = subscriptions_[preparedArms_[index].item.part.slot.index()];
        observersChanged(list);
        list.bound.push_back({p, index, preparedArms_[index].anyBits});
        list.orderedThrough = 0;
    }
}

void Scheduler::orderBoundArms(SlotSubscriptions& list) {
    const auto earlier = [&](BoundArm a, BoundArm b) {
        const auto x = boundWaits_[a.process.index()].order;
        const auto y = boundWaits_[b.process.index()].order;
        return x == y ? a.index < b.index : x < y;
    };
    // Sorting short lists in place avoids building the suffix.
    if (list.bound.size() == 2) {
        if (earlier(list.bound[1], list.bound[0])) std::swap(list.bound[1], list.bound[0]);
        return;
    }
    if (list.bound.size() < 32) {
        if (!std::ranges::is_sorted(list.bound, earlier)) std::ranges::sort(list.bound, earlier);
        return;
    }
    if (!std::ranges::is_sorted(list.bound, earlier)) {
        if (list.orderedThrough == 0) {
            std::ranges::sort(list.bound, earlier);
        } else {
            // Unchanged registrations retain their previous sorted order.
            // Every rearmed process has a newer sequence number than all
            // of them. Only that suffix can require sorting.
            rearmed_.clear();
            rearmed_.reserve(list.bound.size());
            std::size_t kept = 0;
            for (const auto arm : list.bound) {
                if (boundWaits_[arm.process.index()].order > list.orderedThrough)
                    rearmed_.push_back(arm);
                else
                    list.bound[kept++] = arm;
            }
            if (!std::ranges::is_sorted(rearmed_, earlier)) std::ranges::sort(rearmed_, earlier);
            std::copy(rearmed_.begin(), rearmed_.end(), list.bound.begin() + kept);
        }
    }
    list.orderedThrough = waitOrder_;
}

void Scheduler::appendPreparedArm(SlotSubscriptions& list, ProcessId p, std::uint32_t match,
                                  std::uint64_t gen) {
    // Replace only the last stale arm, which preserves registration order.
    if (walking_ == 0 && !list.entries.empty()) {
        auto& last = list.entries.back();
        if (last.process == p && last.prepared == match && last.gen != gen) {
            last.gen = gen;
            last.order = ++waitOrder_;
            return;
        }
    }
    if (list.entries.size() >= list.sweepAt) sweepSubscriptions(list);
    list.entries.push_back({p, match, gen, ++waitOrder_});
}

void Scheduler::appendSlotWait(ProcessId p, std::uint64_t gen, const WaitItem& item) {
    auto& list = subscriptions_[item.part.slot.index()];
    shareSlot(list);
    auto& entries = list.entries;
    if (entries.size() >= list.sweepAt) sweepSubscriptions(list);
    if (list.dynamic.size() <= entries.size()) list.dynamic.resize(entries.size() + 1);
    list.dynamic[entries.size()] = item;
    entries.push_back({p, UINT32_MAX, gen, ++waitOrder_});
    counters_.increment(cSubscriptions_);
}

void Scheduler::waitPrepared(ProcessId p, PreparedWait wait) {
    if (wait.count && p.index() < boundWaits_.size()) {
        auto& binding = boundWaits_[p.index()];
        auto& proc = processes_[p.index()];
        // Binding validated this range and installed its arms in the slot tables.
        if (binding.wait.first == wait.first && binding.wait.count == wait.count &&
            lateChanges_.empty() && !proc.hasWaitResources()) {
            binding.generation = ++proc.gen;
            binding.order = ++waitOrder_;
            counters_.increment(cSubscriptions_, wait.count);
            return;
        }
    }
    waitPreparedGeneral(p, wait);
}

[[gnu::noinline]] void Scheduler::waitPreparedGeneral(ProcessId p, PreparedWait wait) {
    if (wait.first > preparedArms_.size() || wait.count > preparedArms_.size() - wait.first) {
        fail("invalid prepared wait");
        return;
    }
    if (!lateChanges_.empty()) flushHeapChanges();
    if (subscriptions_.size() < store_.size()) ensureSlotTables();
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    const auto gen = ++processes_[p.index()].gen;
    if (p.index() < boundWaits_.size() && wait.count &&
        boundWaits_[p.index()].wait.first == wait.first &&
        boundWaits_[p.index()].wait.count == wait.count) {
        auto& binding = boundWaits_[p.index()];
        binding.generation = gen;
        binding.order = ++waitOrder_;
    } else {
        for (std::uint32_t i = 0; i < wait.count; ++i) {
            const auto& arm = preparedArms_[wait.first + i];
            auto& list = subscriptions_[arm.item.part.slot.index()];
            shareSlot(list);
            appendPreparedArm(list, p, arm.match, gen);
        }
    }
    counters_.increment(cSubscriptions_, wait.count);
    if (!lateChanges_.empty()) {
        beginWalk();
        endWalk();
    }
}

void Scheduler::waitEvent(ProcessId p, std::span<const WaitItem> items) {
    registerWait(p, items, {}, {}, nullptr);
}

void Scheduler::waitMonitor(ProcessId p, const MonitorSpec& m) { waitAny(p, {}, {&m, 1}); }

void Scheduler::waitAny(ProcessId p, std::span<const WaitItem> items,
                        std::span<const MonitorSpec> monitors,
                        std::span<const NamedWaitItem> named) {
    const bool containers = std::any_of(monitors.begin(), monitors.end(), [](const auto& m) {
        return m.implicitContainer.has_value();
    });
    if (!containers) {
        registerWait(p, items, monitors, named, nullptr);
        return;
    }
    const auto walking = walking_;
    const auto draining = draining_;
    try {
        registerWait(p, items, monitors, named, nullptr);
        if (ending_) cancelWait(p);
        return;
    } catch (const std::bad_alloc&) {
        heapLimit(p);
    } catch (const std::length_error&) {
        heapLimit(p);
    }
    walking_ = walking;
    draining_ = draining;
    if (walking == 0 && !draining) lateChanges_.clear();
    cancelWait(p);
}

void Scheduler::registerWait(ProcessId p, std::span<const WaitItem> items,
                             std::span<const MonitorSpec> monitors,
                             std::span<const NamedWaitItem> named, std::uint64_t* registered) {
    if (!lateChanges_.empty()) flushHeapChanges();
    if (subscriptions_.size() < store_.size()) ensureSlotTables();
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    const std::uint64_t gen = ++processes_[p.index()].gen;
    if (registered != nullptr) *registered = gen;
    for (const WaitItem& item : items)
        appendSlotWait(p, gen, item);
    for (const NamedWaitItem& item : named)
        pushSwept(events_[item.event.index()].waiters, events_[item.event.index()].waiterLimit,
                  Waiter{p, gen, item.flushPoint, item.guard, item.guardFrame},
                  [&](const Waiter& w) { return processes_[w.process.index()].gen != w.gen; });
    if (monitors.empty() && lateChanges_.empty()) return;

    // The monitors' first evaluation may write or trigger: announced once
    // the whole wait is registered.
    beginWalk();
    std::vector<MonitorRef> initialize;
    initialize.reserve(monitors.size());
    processes_[p.index()].monitors.reserve(monitors.size());
    for (const auto& spec : monitors) {
        initialize.push_back(addMonitor(p, spec));
        if (ending_) break;
    }
    for (const auto ref : initialize)
        if (!ending_ && live(ref)) static_cast<void>(initializeMonitor(ref.id));
    endWalk();
}

Scheduler::MonitorRef Scheduler::addMonitor(ProcessId p, const MonitorSpec& spec) {
    usedEventValues_ = usedEventValues_ || spec.captureEvents || !spec.eventValues.empty();
    const auto id = allocateMonitor();
    processes_[p.index()].monitors.push_back(id);
    Monitor& mon = monitors_[id];
    mon.process = p;
    mon.gen = processes_[p.index()].gen;
    mon.spec = spec;
    const MonitorRef ref{id, mon.serial};
    if (spec.implicitContainer) {
        const auto slot = spec.implicitContainer->slot;
        bool valid = slot.index() < store_.size() && spec.slots.empty() && spec.events.empty() &&
                     spec.eventValues.empty() && !spec.captureEvents && spec.eval == nullptr &&
                     spec.guard == nullptr && !spec.heap && !spec.activation.enabled() &&
                     !spec.stringValue && !spec.untilTrue && spec.edge == Edge::Any;
        if (valid) {
            const auto& layout = store_.layout(slot);
            valid = layout.domain == Domain::Handle && layout.width == 64 && layout.elements == 1;
        }
        if (!valid) {
            fail("invalid implicit container binding");
            return ref;
        }
        mon.spec.slots.push_back({slot, 0, 0, 0, 0});
        static_cast<void>(observeContainer(id, true));
        if (ending_) return ref;
    }
    for (const auto value : spec.eventValues) {
        if (value.bits == 0) continue;
        auto binding = bindEventValue(value);
        if (!binding) {
            if (binding.error == ManagedEventError::ResourceLimit)
                heapLimit(p);
            else
                fail("invalid managed monitor dependency");
            return ref;
        }
        mon.eventBindings.push_back(std::move(binding.value));
    }
    if (!prepareActivationReads(id)) return ref;
    activateMonitor(id);
    return ref;
}

void Scheduler::activateMonitor(std::uint32_t id) {
    auto& monitor = monitors_[id];
    const MonitorRef ref{id, monitor.serial};
    const auto& spec = monitor.spec;
    usedEventValues_ = usedEventValues_ || spec.captureEvents || !spec.eventValues.empty();
    if (spec.heap || spec.activation.enabled() || spec.implicitContainer) {
        retainHeapHook();
        monitor.hooked = true;
        pushSwept(heapMonitors_, heapMonitorLimit_, ref,
                  [&](const auto& old) { return !live(old); });
    }
    for (const auto& part : spec.slots) {
        observersChanged(subscriptions_[part.slot.index()]);
        auto& list = slotMonitors_[part.slot.index()];
        if (list.empty() || list.back().id != ref.id || list.back().serial != ref.serial)
            pushSwept(list, slotMonitorLimit_[part.slot.index()], ref,
                      [&](const auto& old) { return !live(old); });
    }
    for (const auto event : spec.events)
        attachEventMonitor(event, ref);
    for (const auto& binding : monitor.eventBindings)
        attachEventMonitor(binding.event, ref);
}

void Scheduler::waitNamed(ProcessId p, EventId e, bool flushPoint) {
    freeMonitor(p);
    Process& proc = processes_[p.index()];
    ++proc.gen;
    pushSwept(events_[e.index()].waiters, events_[e.index()].waiterLimit,
              Waiter{p, proc.gen, flushPoint},
              [&](const Waiter& w) { return processes_[w.process.index()].gen != w.gen; });
}

// --- Effects -----------------------------------------------------------------

void Scheduler::bindCountedSlot(ProcessId p, SlotId slot) {
    if (p.index() >= countedSlotBindings_.size())
        countedSlotBindings_.resize(std::size_t{p.index()} + 1, kNone);
    countedSlotBindings_[p.index()] = slot;
}

bool Scheduler::canPrepareCountedSlot(ProcessId p, SlotId slot) const {
    const auto s = slot.index();
    if (countedSlot_.process != kNone || !nextCountedSlotSerial_ ||
        p.index() >= countedSlotBindings_.size() || countedSlotBindings_[p.index()] != slot ||
        p.index() >= processes_.size() || !processes_[p.index()].resuming ||
        processes_[p.index()].done || ending_ || walking_ || draining_ || !lateChanges_.empty() ||
        raceOrder_ || tracingRace() || ctx_.vpi().enabled() || ctx_.dump().glitchesConfigured() ||
        s >= subscriptions_.size() || ctx_.strengths().registered(slot) ||
        (s < heldOf_.size() && heldOf_[s] != kNotHeld) || !slotMonitors_[s].empty() ||
        monitorSlot_[s] ||
        ((!clocking_.empty() || !samplesByClock_.empty()) && hasClocking(slot)) ||
        (s < modulePathSources_.size() && modulePathSources_[s].count) ||
        (liveNbaEvents_ && s < nbaEventSlots_.size() && !nbaEventSlots_[s].empty()))
        return false;
    const auto& layout = store_.layout(slot);
    if (layout.domain != Domain::Four || layout.width != 32 || layout.elements != 1) return false;
    const auto& list = subscriptions_[s];
    if (list.shared) return false;
    return std::ranges::all_of(list.bound, [&](const auto& arm) {
        if (arm.process != p) return false;
        const auto& binding = boundWaits_[p.index()];
        return !binding.order || binding.generation != processes_[p.index()].gen;
    });
}

std::uint64_t Scheduler::prepareCountedSlot(ProcessId p, SlotId slot, W4& initial) {
    if (!canPrepareCountedSlot(p, slot)) return 0;
    const auto* words = store_.element(slot, 0);
    initial = {words[0], words[1]};
    countedSlot_ = {p, slot, initial, nextCountedSlotSerial_++};
    return countedSlot_.serial;
}

bool Scheduler::commitCountedSlot(std::uint64_t serial, W4 value, std::uint64_t writes,
                                  std::uint64_t changes) {
    if (!serial || serial != countedSlot_.serial || !writes || changes > writes ||
        ((value.a | value.b) >> 32) || (store_.approximateTwoState() && value.b))
        return false;
    auto* words = store_.element(countedSlot_.slot, 0);
    const auto [a, b] = countedSlot_.initial;
    const bool changed = a != value.a || b != value.b;
    if (words[0] != a || words[1] != b || (changed && !changes) || (!changed && changes == 1))
        return false;
    countedSlot_.serial = 0;
    // The verified activation has exclusive use of this slot and its wait is
    // disarmed. End-of-slot waveforms read the value from storage.
    if (changed) {
        words[0] = value.a;
        words[1] = value.b;
    }
    counters_.increment(cWrites_, writes);
    counters_.increment(cChanges_, changes);
    return true;
}

bool Scheduler::write(SlotBits at, const std::uint64_t* value) {
    if (ctx_.strengths().registered(at.slot)) {
        fail("a strength-owned slot needs complete publication");
        return false;
    }
    auto [s, elem, lsb, width] = at;
    if (heldOf_.empty() || heldOf_[s.index()] == kNotHeld)
        return writeRaw(s, elem, lsb, width, value);
    // A held slot: the write goes to the value of the ordinary writes,
    // which shows where nothing holds the bits (SCHEDULER_SPEC.md 14).
    const SlotLayout& l = store_.layout(s);
    if (width == 0) {
        lsb = 0;
        width = l.width;
    }
    const unsigned stride = l.domain == Domain::Four ? 2 : 1;
    Held& h = held_[heldOf_[s.index()]];
    std::uint64_t* base = h.base.data() + std::uint64_t{elem} * l.elemWords;
    // A driver's write that changes a bit of a deposited net ends the
    // deposit, and the net shows its drivers again (VPI_SPEC.md, held
    // net-write amendment; net-write contract 3).
    bool ended = false;
    if (h.net && h.deposited) {
        for (std::uint32_t i = 0; i < width && !ended; ++i)
            for (unsigned k = 0; k < stride && !ended; ++k)
                ended = ((base[std::size_t{(lsb + i) / 64} * stride + k] >> ((lsb + i) % 64)) &
                         1U) != ((value[std::size_t{i / 64} * stride + k] >> (i % 64)) & 1U);
        if (ended) {
            const auto first = h.owner[0].begin() + std::int64_t{elem} * l.width;
            std::fill(first, first + l.width, kNoHolder);
            h.deposited =
                std::ranges::any_of(h.owner[0], [](ProcessId p) { return p != kNoHolder; });
        }
    }
    for (unsigned k = 0; k < stride; ++k)
        copyBits(base + k, stride, lsb, value + k, stride, 0, width);
    return ended ? showHeld(s, elem, 0, l.width) : showHeld(s, elem, lsb, width);
}

void Scheduler::noteHeldNet(SlotId s) {
    if (heldNets_.size() <= s.index()) heldNets_.resize(std::size_t{s.index()} + 1, false);
    heldNets_[s.index()] = true;
}

void Scheduler::noteDriven(const SlotPart& part) {
    driven_.push_back(part);
    drivenSorted_ = false;
}

bool Scheduler::eligibleVariableSite(SlotId s) const {
    return !ctx_.strengths().registered(s) && !hasHoldStorage(s);
}

void Scheduler::markHeld(SlotId s, bool net, bool driven, bool strength) {
    if (ctx_.strengths().registered(s) && (!strength || !net)) {
        fail("strength-owned overrides require the strength force bridge");
        return;
    }
    if (heldOf_.size() < store_.size()) heldOf_.resize(store_.size(), kNotHeld);
    if (heldOf_[s.index()] != kNotHeld) return;
    const SlotLayout& l = store_.layout(s);
    Held h;
    h.strength = strength && net;
    h.net = net;
    const std::uint64_t bits = std::uint64_t{l.elements} * l.width;
    if (driven) h.driven.assign(bits, true);
    const auto bySlot = [](const SlotPart& part) { return part.slot.index(); };
    if (!drivenSorted_) {
        std::ranges::stable_sort(driven_, {}, bySlot);
        drivenSorted_ = true;
    }
    for (const SlotPart& part : std::ranges::equal_range(driven_, s.index(), {}, bySlot)) {
        if (h.driven.empty()) h.driven.assign(bits, false);
        const std::uint32_t n = part.numElems == 0 ? l.elements : part.numElems;
        const std::uint32_t lsb = part.width == 0 ? 0 : part.lsb;
        const std::uint32_t width = part.width == 0 ? l.width : part.width;
        for (std::uint64_t e = part.firstElem; e < std::uint64_t{part.firstElem} + n; ++e)
            std::fill_n(h.driven.begin() + static_cast<std::ptrdiff_t>(e * l.width + lsb), width,
                        true);
    }
    const std::uint64_t* first = store_.element(s, 0);
    h.base.assign(first, first + std::uint64_t{l.elements} * l.elemWords);
    for (int level = 0; level < 2; ++level) {
        h.value[level].assign(h.base.size(), 0);
        h.owner[level].assign(bits, kNoHolder);
    }
    const auto row = static_cast<std::uint32_t>(held_.size());
    held_.push_back(std::move(h));
    store_.invalidateVariableSites();
    heldOf_[s.index()] = row;
}

void Scheduler::hold(Hold level, ProcessId owner, const SlotPart& part) {
    Held& h = held_[heldOf_[part.slot.index()]];
    const SlotLayout& l = store_.layout(part.slot);
    const std::uint32_t n = part.numElems == 0 ? l.elements : part.numElems;
    const std::uint32_t lsb = part.width == 0 ? 0 : part.lsb;
    const std::uint32_t width = part.width == 0 ? l.width : part.width;
    std::vector<ProcessId>& who = h.owner[static_cast<int>(level)];
    for (std::uint32_t e = part.firstElem; e < part.firstElem + n; ++e)
        for (std::uint32_t i = lsb; i < lsb + width; ++i) {
            who[std::uint64_t{e} * l.width + i] = owner;
            give(h, level, std::uint64_t{e} * l.width + i, std::nullopt);
            // A force on a net takes the place of the deposits under it,
            // with no effect after release (net-write contract 3).
            if (level == Hold::Force && h.net && h.deposited)
                h.owner[0][std::uint64_t{e} * l.width + i] = kNoHolder;
        }
}

void Scheduler::writeHeld(Hold level, ProcessId owner, SlotBits at, const std::uint64_t* value) {
    auto [s, elem, lsb, width] = at;
    Held& h = held_[heldOf_[s.index()]];
    const SlotLayout& l = store_.layout(s);
    if (width == 0) {
        lsb = 0;
        width = l.width;
    }
    const unsigned stride = l.domain == Domain::Four ? 2 : 1;
    const int k = static_cast<int>(level);
    std::uint64_t* v = h.value[k].data() + std::uint64_t{elem} * l.elemWords;
    const ProcessId* who = h.owner[k].data() + std::uint64_t{elem} * l.width;
    for (std::uint32_t i = 0; i < width; ++i) {
        if (who[lsb + i] != owner) continue;
        for (unsigned plane = 0; plane < stride; ++plane)
            copyBits(v + plane, stride, lsb + i, value + plane, stride, i, 1);
    }
    if (ctx_.strengths().registered(s)) {
        try {
            if (level != Hold::Force) {
                fail("a strength net only accepts force overrides");
                return;
            }
            std::vector<StrengthForceUpdate> updates;
            auto& bank = ctx_.strengthDrivers();
            for (std::uint32_t node = 0; node < bank.nodes_.size(); ++node) {
                const auto& target = bank.nodes_[node].spec.at;
                if (target.slot != s || target.elem != elem || target.lsb < lsb ||
                    target.lsb - lsb >= width || who[target.lsb] != owner)
                    continue;
                const auto bit = target.lsb;
                updates.push_back(
                    {node,
                     W4{(v[std::size_t{bit / 64} * stride] >> (bit % 64)) & 1U,
                        stride == 2 ? (v[std::size_t{bit / 64} * stride + 1] >> (bit % 64)) & 1U
                                    : 0}});
            }
            if (!updates.empty()) {
                const auto result = setStrengthForces(updates);
                if (result.error == StrengthError::ResourceLimit)
                    resourceLimit();
                else if (result.error == StrengthError::Interrupted)
                    requestEnd(EndReason::Interrupted, 1);
                else if (result.error != StrengthError::None)
                    fail("strength force publication failed");
            }
        } catch (const std::bad_alloc&) {
            outOfMemory();
        } catch (const std::length_error&) {
            outOfMemory();
        }
    } else {
        showHeld(s, elem, lsb, width);
    }
}

void Scheduler::release(Hold level, const SlotPart& part) {
    Held& h = held_[heldOf_[part.slot.index()]];
    const SlotLayout& l = store_.layout(part.slot);
    const std::uint32_t n = part.numElems == 0 ? l.elements : part.numElems;
    const std::uint32_t lsb = part.width == 0 ? 0 : part.lsb;
    const std::uint32_t width = part.width == 0 ? l.width : part.width;
    const unsigned stride = l.domain == Domain::Four ? 2 : 1;
    const int k = static_cast<int>(level);
    if (ctx_.strengths().registered(part.slot)) {
        const auto savedWalking = walking_;
        const auto savedDraining = draining_;
        try {
            if (level != Hold::Force) {
                fail("a strength net only accepts force release");
                return;
            }
            std::vector<StrengthForceUpdate> updates;
            auto& bank = ctx_.strengthDrivers();
            for (std::uint32_t node = 0; node < bank.nodes_.size(); ++node) {
                const auto& target = bank.nodes_[node].spec.at;
                if (target.slot == part.slot && target.elem >= part.firstElem &&
                    target.elem - part.firstElem < n && target.lsb >= lsb &&
                    target.lsb - lsb < width &&
                    h.owner[k][std::size_t{target.elem} * l.width + target.lsb] != kNoHolder)
                    updates.push_back({node, {}});
            }
            if (updates.empty()) return;
            beginWalk();
            const auto result = setStrengthForces(updates);
            if (result.committed)
                for (std::uint32_t e = part.firstElem; e < part.firstElem + n; ++e)
                    for (std::uint32_t i = lsb; i < lsb + width; ++i)
                        h.owner[k][std::size_t{e} * l.width + i] = kNoHolder;
            endWalk();
            if (result.error == StrengthError::ResourceLimit)
                resourceLimit();
            else if (result.error == StrengthError::Interrupted)
                requestEnd(EndReason::Interrupted, 1);
            else if (result.error != StrengthError::None)
                fail("strength release publication failed");
        } catch (const std::bad_alloc&) {
            walking_ = savedWalking;
            draining_ = savedDraining;
            if (savedWalking == 0 && !savedDraining) lateChanges_.clear();
            outOfMemory();
        } catch (const std::length_error&) {
            walking_ = savedWalking;
            draining_ = savedDraining;
            if (savedWalking == 0 && !savedDraining) lateChanges_.clear();
            outOfMemory();
        }
        return;
    }
    for (std::uint32_t e = part.firstElem; e < part.firstElem + n; ++e) {
        const std::uint64_t first = std::uint64_t{e} * l.width;
        std::uint64_t* base = h.base.data() + std::uint64_t{e} * l.elemWords;
        const std::uint64_t* now = store_.element(part.slot, e);
        bool later = false;
        for (std::uint32_t i = lsb; i < lsb + width; ++i) {
            h.owner[k][first + i] = kNoHolder;
            if (h.net) continue;
            const bool other = h.owner[1 - k][first + i] != kNoHolder;
            const bool driven = !h.driven.empty() && h.driven[first + i];
            if (level == Hold::Force && (other || driven)) {
                // The assign or the continuous assignment is evaluated
                // again in its region (10.6.2).
                later = true;
            } else if (!other) {
                // Keeps its value until the next write (10.6.1, 10.6.2).
                for (unsigned plane = 0; plane < stride; ++plane)
                    copyBits(base + plane, stride, i, now + plane, stride, i, 1);
            }
        }
        // A net takes its drivers' value now (10.6.2). A variable's other
        // bits show what they show already.
        if (h.net)
            showHeld(part.slot, e, lsb, width);
        else if (later)
            schedule(Region::Active, {Kind::Show, Region::Active, part.slot.index(), e}, 0);
    }
}

bool Scheduler::holdsAny(Hold level, ProcessId owner, const SlotPart* part) const {
    if (part != nullptr) {
        const auto s = part->slot.index();
        if (s >= heldOf_.size() || heldOf_[s] == kNotHeld) return false;
        const auto& who = held_[heldOf_[s]].owner[static_cast<int>(level)];
        const std::uint64_t width = store_.layout(part->slot).width;
        for (std::uint32_t e = 0; e < part->numElems; ++e) {
            const auto first = (part->firstElem + std::uint64_t{e}) * width + part->lsb;
            for (std::uint64_t bit = first; bit < first + part->width && bit < who.size(); ++bit)
                if (who[bit] == owner) return true;
        }
        return false;
    }
    for (const Held& h : held_)
        for (const ProcessId p : h.owner[static_cast<int>(level)])
            if (p == owner) return true;
    return false;
}

void Scheduler::cancelWait(ProcessId p) {
    if (processes_[p.index()].hasWaitResources()) freeMonitor(p);
    ++processes_[p.index()].gen;
}

bool Scheduler::showHeld(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width) {
    const Held& h = held_[heldOf_[s.index()]];
    const SlotLayout& l = store_.layout(s);
    const unsigned stride = l.domain == Domain::Four ? 2 : 1;
    const std::uint64_t at = std::uint64_t{elem} * l.elemWords;
    const std::uint64_t first = std::uint64_t{elem} * l.width;
    shown_.assign(std::uint64_t{stride} * wordsFor(width), 0);
    for (std::uint32_t i = 0; i < width; ++i) {
        const std::uint64_t bit = first + lsb + i;
        const std::uint64_t* from = h.owner[1][bit] != kNoHolder   ? h.value[1].data() + at
                                    : h.owner[0][bit] != kNoHolder ? h.value[0].data() + at
                                                                   : h.base.data() + at;
        for (unsigned plane = 0; plane < stride; ++plane)
            copyBits(shown_.data() + plane, stride, i, from + plane, stride, lsb + i, 1);
    }
    const bool given = !h.given[0].empty() || !h.given[1].empty();
    const bool changed = writeRaw(s, elem, lsb, width, shown_.data());
    if (given && ctx_.vpi().enabled()) ctx_.vpi().strengthsChanged(s, elem);
    return changed;
}

bool Scheduler::writeRaw(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                         const std::uint64_t* value) {
    if (!begun_) begin();
    if (subscriptions_.size() < store_.size()) ensureSlotTables();
    const SlotLayout& l = store_.layout(s);
    if (width == 0) {
        lsb = 0;
        width = l.width;
    }
    const bool narrow = l.width <= 64 && (l.domain == Domain::Four || l.domain == Domain::Two);
    const bool four = l.domain == Domain::Four;
    std::uint64_t old[2], now[2];
    auto* p = store_.element(s, elem);
    if (narrow) {
        // Preserve unselected bits and normalize X/Z before comparing in two-state mode.
        const auto bits = mask(width) << lsb;
        const auto unknown = four ? value[1] : 0;
        const bool approximate = four && store_.approximateTwoState();
        const auto a = approximate ? value[0] & ~unknown : value[0];
        const auto b = approximate ? 0 : unknown;
        old[0] = p[0];
        old[1] = four ? p[1] : 0;
        now[0] = (old[0] & ~bits) | ((a << lsb) & bits);
        now[1] = (old[1] & ~bits) | ((b << lsb) & bits);
        if (now[0] == old[0] && now[1] == old[1]) {
            counters_.increment(cWrites_);
            return false;
        }
    }
    if (writingComb_ && s == writingComb_->member.output && narrow) {
        counters_.increment(cWrites_);
        counters_.increment(cChanges_);
        p[0] = now[0];
        if (four) p[1] = now[1];
        readyComb_ |= writingComb_->woken((now[0] ^ old[0]) | (now[1] ^ old[1]));
        return true;
    }
    const auto slot = s.index();
    // A source of a module path or a terminal of a timing check.
    const bool pathSource =
        (slot < modulePathSources_.size() && modulePathSources_[slot].count != 0) ||
        (slot < timingSources_.size() && timingSources_[slot].count != 0);
    const bool clockWatched = (!clocking_.empty() || !samplesByClock_.empty()) && hasClocking(s);
    const bool watched =
        pathSource || !subscriptions_[slot].empty() || !slotMonitors_[slot].empty() ||
        monitorSlot_[slot] != 0 ||
        (liveNbaEvents_ != 0 && slot < nbaEventSlots_.size() && !nbaEventSlots_[slot].empty()) ||
        clockWatched || (ctx_.vpi().enabled() && ctx_.vpi().watches(s));
    if (narrow && !pathSource && !hasCoverageClock(s) && !hasPropertyInput(s) &&
        (!watched || walking_ == 0)) {
        counters_.increment(cWrites_);
        p[0] = now[0];
        if (four) p[1] = now[1];
        counters_.increment(cChanges_);
        if (activeComponent_ != UINT32_MAX) recordIterationChange(s);
        if (tracingRace()) observeRaceSlot(s, elem);
        if (ctx_.dump().glitches()) ctx_.dump().changed(s, time_);
        if (watched) {
            if (!kDeepChecks && !ending_ && !draining_ && lateChanges_.empty() &&
                !ctx_.vpi().enabled() && liveNbaEvents_ == 0 && clocking_.empty() &&
                !clockWatched && slotMonitors_[slot].empty() && monitorSlot_[slot] == 0 &&
                subscriptions_[slot].dynamic.empty()) {
                beginWalk();
                deliverSubscriptions(s, l, elem, lsb, width, old, now);
                endWalk();
            } else {
                notify(s, elem, lsb, width, old, now);
            }
        }
        return true;
    }
    return writeObserved({s, elem, lsb, width}, value, watched, pathSource);
}

// Wide words and changes that need snapshots for observers share this path.
// Keep the snapshot and wide-normalization buffers off the common narrow write path.
bool Scheduler::writeObserved(SlotBits at, const std::uint64_t* value, bool watched,
                              bool pathSource) {
    const auto [s, elem, lsb, width] = at;
    const auto slot = s.index();
    const auto& l = store_.layout(s);
    auto* p = store_.element(s, elem);
    // Preserve the declared interleaved layout seen by foreign code and
    // observers. Convert before comparing so X/Z cannot introduce an edge.
    std::uint64_t scalar[2];
    std::vector<std::uint64_t> normalized;
    if (store_.approximateTwoState() && l.domain == Domain::Four) {
        if (width <= 64) {
            scalar[0] = value[0] & ~value[1];
            scalar[1] = 0;
            value = scalar;
        } else {
            const std::size_t chunks = wordsFor(width);
            bool unknown = false;
            for (std::size_t i = 0; i < chunks; ++i)
                unknown |= value[2 * i + 1] != 0;
            if (unknown) {
                normalized.resize(2 * chunks);
                for (std::size_t i = 0; i < chunks; ++i)
                    normalized[2 * i] = value[2 * i] & ~value[2 * i + 1];
                value = normalized.data();
            }
        }
    }
    // During a walk, the change waits for its end with its own copies. The
    // old element is copied only for a write that changes something: an
    // unchanged write returns before anything is announced.
    const bool late = watched && walking_ > 0;
    std::vector<std::uint64_t> lateOld;
    const auto snapshot = [&](std::vector<std::uint64_t>& words) {
        if (words.size() < l.elemWords) words.resize(l.elemWords);
        std::copy_n(p, l.elemWords, words.data());
    };
    const auto saveOld = [&] {
        if (watched) snapshot(late ? lateOld : old_);
    };
    bool changed = false;
    switch (l.domain) {
        case Domain::Four: {
            const unsigned shift = lsb % 64;
            if (width != 0 && width <= 64 - shift) {
                const std::size_t word = std::size_t{lsb / 64} * 2;
                const auto mask = kernel::mask(width) << shift;
                const auto oldA = p[word];
                const auto oldB = p[word + 1];
                const auto nextA = (value[0] << shift) & mask;
                const auto nextB = (value[1] << shift) & mask;
                changed = ((oldA ^ nextA) & mask) != 0 || ((oldB ^ nextB) & mask) != 0;
                if (changed) {
                    saveOld();
                    // Keep the existing a-then-b order.
                    p[word] = (oldA & ~mask) | nextA;
                    p[word + 1] = (oldB & ~mask) | nextB;
                }
                break;
            }
            changed = !equalBits(p, 2, lsb, value, 2, 0, width) ||
                      !equalBits(p + 1, 2, lsb, value + 1, 2, 0, width);
            if (changed) {
                saveOld();
                copyBits(p, 2, lsb, value, 2, 0, width);
                copyBits(p + 1, 2, lsb, value + 1, 2, 0, width);
            }
            break;
        }
        case Domain::Two: {
            const unsigned shift = lsb % 64;
            if (width != 0 && width <= 64 - shift) {
                const std::size_t word = lsb / 64;
                const auto mask = kernel::mask(width) << shift;
                const auto old = p[word];
                const auto next = (value[0] << shift) & mask;
                changed = ((old ^ next) & mask) != 0;
                if (changed) {
                    saveOld();
                    p[word] = (old & ~mask) | next;
                }
                break;
            }
            changed = !equalBits(p, 1, lsb, value, 1, 0, width);
            if (changed) {
                saveOld();
                copyBits(p, 1, lsb, value, 1, 0, width);
            }
            break;
        }
        case Domain::Real:
        case Domain::Handle:
            changed = p[0] != value[0];
            if (changed) {
                saveOld();
                p[0] = value[0];
            }
            break;
    }
    counters_.increment(cWrites_);
    if (!changed) return false;
    counters_.increment(cChanges_);
    if (activeComponent_ != UINT32_MAX) recordIterationChange(s);
    if (tracingRace()) observeRaceSlot(s, elem);
    // Typed binding comparisons occur at commit, including inside a walk.
    // Deferred integral notifications must not hide a transient A -> B -> A.
    if (l.domain == Domain::Handle && !slotMonitors_[slot].empty()) notifyContainerBinding(s);
    if (hasPropertyInput(s)) propertyInputChanged(s);
    if (hasCoverageClock(s)) sampleCoverageClocks(coverageSlotClocks_[slot]);
    if (pathSource) {
        const auto* before = late ? lateOld.data() : old_.data();
        captureModulePathSources(s, elem, lsb, width, before, p);
        captureTimingChecks(s, elem, lsb, width, before, p);
    }
    if (ctx_.dump().glitches()) ctx_.dump().changed(s, time_);  // --wave-glitches
    if (late) {
        LateChange change;
        change.old = std::move(lateOld);
        change.slot = s;
        change.elem = elem;
        change.lsb = lsb;
        change.width = width;
        change.now.assign(p, p + l.elemWords);
        lateChanges_.push_back(std::move(change));
    } else if (watched) {
        snapshot(now_);
        notify(s, elem, lsb, width, old_.data(), now_.data());
    }
    return true;
}

void Scheduler::drainLateChanges() {
    draining_ = true;
    for (std::size_t i = 0; i < lateChanges_.size() && !ending_; ++i) {  // grows while announcing
        LateChange c = std::move(lateChanges_[i]);
        if (c.canceled) continue;
        if (c.eventPin.token().bits != 0 && !c.eventPin) {
            fail("invalid managed event in a deferred notification");
            break;
        }
        if (c.nba) {
            beginWalk();
            deliverNbaMonitorNotice(c.monitor);
            endWalk();
        } else if (c.heap) {
            if (live(c.monitor)) {
                beginWalk();
                evaluateMonitor(c.monitor.id);
                endWalk();
            }
        } else if (c.trigger)
            trigger(c.event);
        else
            notify(c.slot, c.elem, c.lsb, c.width, c.old.data(), c.now.data());
    }
    lateChanges_.clear();
    draining_ = false;
}

void Scheduler::markDue(DisplayMonitor& m, SlotId s, std::uint32_t elem, std::uint32_t lsb,
                        std::uint32_t width, const std::uint64_t* old, const std::uint64_t* now) {
    if (m.due) return;
    const SlotLayout& l = store_.layout(s);
    for (const SlotPart& part : m.parts) {
        const std::uint32_t plsb = part.width == 0 ? 0 : part.lsb;
        const std::uint32_t pwidth = part.width == 0 ? l.width : part.width;
        if (part.slot == s && overlaps(part.firstElem, part.numElems, elem, 1) &&
            overlaps(plsb, pwidth, lsb, width) && !sameBits(l.domain, old, now, plsb, pwidth)) {
            m.due = true;
            return;
        }
    }
}

bool Scheduler::clockConditionMatches(const ModulePathEvaluator& evaluator, std::uint32_t id) {
    W4 value{};
    if (!evaluator.read || !evaluator.read(evaluator.user, id, value)) {
        if (!ending_) fail("clock condition evaluation failed");
        return false;
    }
    return trueBit(value);
}

// Signal terms qualify at their write. Named terms qualify at their
// trigger in Observed. Both mark the same sample at most once (16.9.3).
template <class Match>
void Scheduler::markHistories(std::span<const std::size_t> rows, Match matches) {
    for (auto index : rows) {
        auto& row = sampled_[index];
        if (row.history && row.history->anyTrigger([&](const SampleTrigger& term) {
                return matches(term.clock) &&
                       std::ranges::all_of(term.conditions, [&](const auto id) {
                           return clockConditionMatches(row.history->evaluator, id);
                       });
            }))
            row.ticked = true;
    }
}

bool Scheduler::slotEventMatches(const WaitItem& item, SlotId s, const SlotLayout& layout,
                                 std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                                 const std::uint64_t* old, const std::uint64_t* now) {
    const auto& part = item.part;
    if (part.slot != s) return false;
    const auto plsb = part.width == 0 ? 0 : part.lsb;
    const auto pwidth = part.width == 0 ? layout.width : part.width;
    if (!overlaps(part.firstElem, part.numElems, elem, 1) || !overlaps(plsb, pwidth, lsb, width))
        return false;
    if (item.twoState && layout.domain == Domain::Four)
        return !sameKnownOnes(old, now, plsb, pwidth);
    if (item.edge == Edge::Any) return !sameBits(layout.domain, old, now, plsb, pwidth);
    return edgeMatches(item.edge, logicAt(layout.domain, old, plsb),
                       logicAt(layout.domain, now, plsb));
}

bool Scheduler::preparedMatches(std::uint32_t match, SlotId s, const SlotLayout& layout,
                                std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                                const std::uint64_t* old, const std::uint64_t* now) {
    if (match == kAnySlot) return true;
    if (match >= kBothSlot) {
        const auto edge = match == kRiseSlot   ? Edge::Pos
                          : match == kFallSlot ? Edge::Neg
                                               : Edge::Both;
        return edgeMatches(edge, logicAt(layout.domain, old, 0), logicAt(layout.domain, now, 0));
    }
    return slotEventMatches(preparedArms_[match].item, s, layout, elem, lsb, width, old, now);
}

inline void Scheduler::deliverBound(const BoundArm& arm, std::uint64_t changed, SlotId s,
                                    const SlotLayout& layout, std::uint32_t elem, std::uint32_t lsb,
                                    std::uint32_t width, const std::uint64_t* old,
                                    const std::uint64_t* now) {
    const auto& bind = boundWaits_[arm.process.index()];
    if (!bind.order || bind.generation != processes_[arm.process.index()].gen) return;
    // A whole-slot arm also matches changes above bit 63. A nontrivial mask is
    // only prepared for a single-word integral element.
    const bool matches = arm.anyBits ? arm.anyBits == UINT64_MAX || (arm.anyBits & changed) != 0
                                     : preparedMatches(preparedArms_[arm.index].match, s, layout,
                                                       elem, lsb, width, old, now);
    if (matches) wake(arm.process, true);
}

void Scheduler::deliverSubscriptions(SlotId s, const SlotLayout& layout, std::uint32_t elem,
                                     std::uint32_t lsb, std::uint32_t width,
                                     const std::uint64_t* old, const std::uint64_t* now) {
    auto& fixed = subscriptions_[s.index()];
    if (levelMarks_) {
        if (levels_->clock(s)
                ? levels_->edge(s, layout, old, now)
                : levels_->marks(s) && levels_->deliver(s, layout, elem, lsb, width, old, now))
            return;
        levels_->settleOrders();
    }
    // Waking only enqueues a process. No user code runs before the complete
    // list is visited, except the conditions of the waits that are not bound.
    if (fixed.bound.size() > 1) orderBoundArms(fixed);
    if (!fixed.entries.empty()) return deliverShared(s, layout, elem, lsb, width, old, now);
    const auto changed = lowChanges(layout, old, now);
    for (const auto& arm : fixed.bound)
        deliverBound(arm, changed, s, layout, elem, lsb, width, old, now);
}

// Both kinds of waits, in the order in which they were made.
void Scheduler::deliverShared(SlotId s, const SlotLayout& layout, std::uint32_t elem,
                              std::uint32_t lsb, std::uint32_t width, const std::uint64_t* old,
                              const std::uint64_t* now) {
    const auto changed = lowChanges(layout, old, now);
    std::size_t keep = 0, arm = 0;
    const auto visitBefore = [&](std::uint64_t order) {
        const auto& bound = subscriptions_[s.index()].bound;
        for (; arm < bound.size() && boundWaits_[bound[arm].process.index()].order < order; ++arm)
            deliverBound(bound[arm], changed, s, layout, elem, lsb, width, old, now);
    };
    for (std::size_t i = 0; i < subscriptions_[s.index()].entries.size(); ++i) {
        const auto& list = subscriptions_[s.index()];
        const auto sub = list.entries[i];
        if (processes_[sub.process.index()].gen != sub.gen) continue;
        visitBefore(sub.order);
        bool matches;
        if (processes_[sub.process.index()].suspended) [[unlikely]] {
            matches = false;  // It stays at its wait (SCHEDULER_SPEC.md 10.6).
        } else if (sub.prepared == UINT32_MAX) {
            const auto& item = list.dynamic[i];
            matches = slotEventMatches(item, s, layout, elem, lsb, width, old, now) &&
                      (item.guard == nullptr || item.guard(toC(ctx_), item.guardFrame) != 0);
        } else {
            matches = preparedMatches(sub.prepared, s, layout, elem, lsb, width, old, now);
        }
        if (matches)
            wake(sub.process, true);
        else
            subscriptions_[s.index()].retain(keep++, i);
    }
    visitBefore(UINT64_MAX);
    subscriptions_[s.index()].entries.resize(keep);
}

void Scheduler::notify(SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                       const std::uint64_t* old, const std::uint64_t* now) {
    if constexpr (kDeepChecks) {
        if (!checkValueForm(s, elem, now)) return;
    }
    beginWalk();
    if (ctx_.vpi().enabled()) ctx_.vpi().changed(s, elem, now);
    if (liveNbaEvents_ != 0) notifyNbaSlot(s, elem, lsb, width, old, now);
    if (ending_) {
        endWalk();
        return;
    }
    const SlotLayout& l = store_.layout(s);
    // Subscriptions. Waking a process makes its other items stale; they
    // are dropped here or on the next write of their slot.
    try {
        if (clockingSealed_ && s.index() < samplesByClock_.size())
            markHistories(samplesByClock_[s.index()], [&](const auto& binding) {
                const auto* item = std::get_if<WaitItem>(&binding);
                return item && slotEventMatches(*item, s, l, elem, lsb, width, old, now);
            });
        for (std::uint32_t i = 0; i < clocking_.size(); ++i) {
            auto& block = clocking_[i];
            // 9.4.2.1: one event for this change even if several terms
            // qualify. Only publication waits until Observed.
            if (block.anyTrigger([&](const ClockingTrigger& trigger) {
                    if (!slotEventMatches(trigger.clock, s, l, elem, lsb, width, old, now))
                        return false;
                    const auto& condition = trigger.condition;
                    return !condition || clockConditionMatches(condition->evaluator, condition->id);
                })) {
                ++block.occurred;
                schedule(Region::Observed, {Kind::ClockingPublish, Region::Observed, i}, 0);
            }
        }
    } catch (const std::bad_alloc&) {
        outOfMemory();
        endWalk();
        return;
    } catch (const std::length_error&) {
        outOfMemory();
        endWalk();
        return;
    }
    deliverSubscriptions(s, l, elem, lsb, width, old, now);

    // A part that the monitor or a file monitor shows (SYSTEM_TASKS.md 4,
    // 6.2).
    if (monitorSlot_[s.index()] != 0) {
        markDue(monitor_, s, elem, lsb, width, old, now);
        for (DisplayMonitor& m : fileMonitors_)
            markDue(m, s, elem, lsb, width, old, now);
    }

    // Monitor records that depend on the changed part.
    if (!slotMonitors_[s.index()].empty()) {
        const auto mons = slotMonitors_[s.index()];
        for (const MonitorRef ref : mons) {
            if (!live(ref) || monitors_[ref.id].control != kNone ||
                monitors_[ref.id].spec.implicitContainer)
                continue;
            if (monitorDependsOnSlot(ref, s, elem, lsb, width)) evaluateMonitor(ref.id);
        }
        // Callbacks can remove entries or append new registrations. Traverse the
        // committed snapshot once, then sweep the current list without restoring it.
        std::erase_if(slotMonitors_[s.index()], [&](const auto ref) { return !live(ref); });
    }
    endWalk();
}

bool Scheduler::monitorDependsOnSlot(MonitorRef ref, SlotId slot, std::uint32_t elem,
                                     std::uint32_t lsb, std::uint32_t width) const {
    const auto& layout = store_.layout(slot);
    return std::any_of(monitors_[ref.id].spec.slots.begin(), monitors_[ref.id].spec.slots.end(),
                       [&](const auto& part) {
                           const auto first = part.width == 0 ? 0 : part.lsb;
                           const auto count = part.width == 0 ? layout.width : part.width;
                           return part.slot == slot &&
                                  overlaps(part.firstElem, part.numElems, elem, 1) &&
                                  overlaps(first, count, lsb, width);
                       });
}

void Scheduler::heapLimit(ProcessId p) noexcept {
    if (!heapMonitorLimited_) heapMonitorProcess_ = p;
    heapMonitorLimited_ = true;
    resourceLimit();
}

void Scheduler::changedHeap(void* frame, HeapRoot root) noexcept {
    auto& s = *static_cast<Scheduler*>(frame);
    if (s.ending_) return;
    try {
        if (s.vpiContainers_ && root.kind != HeapRoot::Kind::Object) s.ctx_.vpi().heapChanged(root);
        if (root.kind == HeapRoot::Kind::Cell && !s.coverageCellClocks_.empty()) {
            const auto it = s.coverageCellClocks_.find(root.bits);
            if (it != s.coverageCellClocks_.end()) s.sampleCoverageClocks(it->second);
        }
        if (s.ctx_.heap().watched(root) || s.heapCapture_ != nullptr) {
            const auto mark = [&](DisplayMonitor& monitor) {
                if (std::find(monitor.heapReads.begin(), monitor.heapReads.end(), root) !=
                    monitor.heapReads.end())
                    monitor.due = true;
            };
            mark(s.monitor_);
            for (auto& monitor : s.fileMonitors_)
                mark(monitor);
            // A typed wake can remove the final heap observer and clear this
            // list. Indexing avoids retaining an iterator across that release.
            for (std::size_t i = 0; i < s.heapMonitors_.size(); ++i) {
                const MonitorRef ref = s.heapMonitors_[i];
                if (!s.live(ref)) continue;
                const auto& monitor = s.monitors_[ref.id];
                const auto inProgress = [&] {
                    for (auto* capture = s.heapCapture_; capture != nullptr;
                         capture = capture->previous)
                        if (capture->monitor.id == ref.id &&
                            capture->monitor.serial == ref.serial &&
                            std::find(capture->reads->begin(), capture->reads->end(), root) !=
                                capture->reads->end())
                            return true;
                    return false;
                };
                if (std::find(monitor.heapReads.begin(), monitor.heapReads.end(), root) ==
                        monitor.heapReads.end() &&
                    !inProgress())
                    continue;
                if (monitor.spec.implicitContainer) {
                    // Heap hooks run after the whole operation commits, even
                    // for a batch that announces several changed cells.
                    s.evaluateMonitor(ref.id);
                } else if (monitor.control != kNone) {
                    s.nbaHeapPending_.push_back(ref);
                } else {
                    LateChange notice;
                    notice.heap = true;
                    notice.monitor = ref;
                    s.lateChanges_.push_back(std::move(notice));
                }
            }
        }
        // The last root can be unwatched even when an earlier one matched.
        if (s.ctx_.heap().lastChangeInBatch()) s.queueNbaMonitorNotice(s.nbaHeapPending_);
    } catch (const std::bad_alloc&) {
        s.heapLimit();
    } catch (const std::length_error&) {
        s.heapLimit();
    }
}

bool Scheduler::prepareActivationReads(std::uint32_t id) {
    auto& monitor = monitors_[id];
    std::pmr::vector<ActivationLease> leases(ctx_.heap().memoryResource());
    std::pmr::vector<ActivationRegion> parts(ctx_.heap().memoryResource());
    const auto retain = [&](const ActivationBinding& binding) {
        auto held = ctx_.activations().retain(binding);
        if (!held) {
            if (held.error == ActivationError::ResourceLimit)
                heapLimit(monitor.process);
            else
                fail("invalid automatic monitor binding");
            return false;
        }
        if (std::none_of(leases.begin(), leases.end(),
                         [&](const auto& lease) { return lease.token() == held.value.token(); }))
            leases.push_back(std::move(held.value));
        return true;
    };
    try {
        for (const auto& binding : monitor.spec.activation.bindings)
            if (!retain(binding)) return false;
        for (const auto& part : monitor.spec.activation.parts) {
            const auto region = ctx_.activations().region(part);
            if (!region) {
                fail("invalid automatic monitor range");
                return false;
            }
            if (!retain(part.binding)) return false;
            parts.push_back(region.value);
        }
        monitor.activationLeases.swap(leases);
        monitor.activationParts.swap(parts);
        return true;
    } catch (const std::bad_alloc&) {
        heapLimit(monitor.process);
    } catch (const std::length_error&) {
        heapLimit(monitor.process);
    }
    return false;
}

void Scheduler::changedActivation(void* frame, const ActivationAccess& access) noexcept {
    auto& scheduler = *static_cast<Scheduler*>(frame);
    if (scheduler.ending_) return;
    try {
        std::pmr::vector<MonitorRef> independent(scheduler.ctx_.heap().memoryResource());
        for (const auto ref : scheduler.heapMonitors_) {
            if (!scheduler.live(ref)) continue;
            const auto& monitor = scheduler.monitors_[ref.id];
            const auto matches = [&](const auto& region) { return dependsOn(region, access); };
            const auto inProgress = [&] {
                for (auto* capture = scheduler.activationCapture_; capture != nullptr;
                     capture = capture->previous)
                    if (capture->monitor.id == ref.id && capture->monitor.serial == ref.serial &&
                        std::any_of(capture->reads->begin(), capture->reads->end(), matches))
                        return true;
                return false;
            };
            if (!std::any_of(monitor.activationParts.begin(), monitor.activationParts.end(),
                             matches) &&
                !std::any_of(monitor.activationReads.begin(), monitor.activationReads.end(),
                             matches) &&
                !inProgress())
                continue;
            if (monitor.control != kNone) {
                independent.push_back(ref);
            } else {
                LateChange notice;
                notice.heap = true;
                notice.monitor = ref;
                scheduler.lateChanges_.push_back(std::move(notice));
            }
        }
        scheduler.queueNbaMonitorNotice(independent);
    } catch (const std::bad_alloc&) {
        scheduler.heapLimit();
    } catch (const std::length_error&) {
        scheduler.heapLimit();
    }
}

ActivationError Scheduler::writeActivation(const ActivationBinding& binding, std::uint32_t element,
                                           std::span<const W4> value, std::uint32_t lsb,
                                           std::uint32_t width) noexcept {
    const auto result = ctx_.activations().write(binding, element, value, lsb, width);
    flushHeapChanges();
    return result;
}

void Scheduler::flushHeapChanges() noexcept {
    if (walking_ != 0 || draining_ || lateChanges_.empty() || ending_) return;
    try {
        beginWalk();
        endWalk();
    } catch (const std::bad_alloc&) {
        walking_ = 0;
        draining_ = false;
        heapLimit();
    } catch (const std::length_error&) {
        walking_ = 0;
        draining_ = false;
        heapLimit();
    }
}

bool Scheduler::evalMonitorBody(std::uint32_t id, std::span<std::uint64_t> out) {
    const auto serial = monitors_[id].serial;
    const EvalFn eval = monitors_[id].spec.eval;
    void* const frame = monitors_[id].spec.frame;
    if (!monitors_[id].spec.heap && !monitors_[id].spec.activation.enabled() &&
        heapCapture_ == nullptr && activationCapture_ == nullptr) {
        eval(toC(ctx_), frame, out.data());
        return live({id, serial});
    }
    HeapReads reads{std::pmr::vector<HeapRoot>(ctx_.heap().memoryResource()),
                    monitors_[id].spec.heapReadFilter, monitors_[id].spec.heapReadFrame};
    ActivationReads activation{std::pmr::vector<ActivationRegion>(ctx_.heap().memoryResource()),
                               {}};
    // Evaluating source code may cancel this very wait or grow the monitor
    // table. Keep the environment alive until the callback has returned.
    std::pmr::vector<ActivationLease> leases(ctx_.heap().memoryResource());
    try {
        for (const auto& lease : monitors_[id].activationLeases) {
            auto held = ctx_.activations().retain(lease);
            if (!held) {
                fail("invalid automatic monitor extent");
                return false;
            }
            leases.push_back(std::move(held.value));
        }
    } catch (const std::bad_alloc&) {
        heapLimit();
        return false;
    } catch (const std::length_error&) {
        heapLimit();
        return false;
    }
    activation.leases = leases;
    ActivationCapture capture{{id, serial}, &activation.regions, activationCapture_};
    HeapCapture heapCapture{{id, serial}, &reads.roots, heapCapture_};
    struct Restore {
        Heap& heap;
        HeapHook previous, allocation;
        ActivationStore& store;
        ActivationHook activation;
        ActivationCapture*& current;
        ActivationCapture* previousCapture;
        HeapCapture*& heapCurrent;
        HeapCapture* previousHeapCapture;
        ~Restore() {
            current = previousCapture;
            heapCurrent = previousHeapCapture;
            heap.setReadHook(previous);
            heap.setAllocationHook(allocation);
            store.setReadHook(activation);
        }
    } restore{ctx_.heap(),        {},           {},
              ctx_.activations(), {},           activationCapture_,
              activationCapture_, heapCapture_, heapCapture_};
    if (monitors_[id].spec.activation.capture) activationCapture_ = &capture;
    if (monitors_[id].spec.heap) heapCapture_ = &heapCapture;
    restore.previous = ctx_.heap().setReadHook(
        monitors_[id].spec.heap ? HeapHook{&HeapReads::record, &reads} : HeapHook{});
    restore.allocation = ctx_.heap().setAllocationHook({&HeapReads::allocated, &reads});
    reads.previousAllocation = restore.allocation;
    restore.activation =
        ctx_.activations().setReadHook(monitors_[id].spec.activation.capture
                                           ? ActivationHook{&ActivationReads::record, &activation}
                                           : ActivationHook{});
    eval(toC(ctx_), frame, out.data());
    if (activation.limited) {
        heapLimit();
        return false;
    }
    if (reads.error != HeapError::None) {
        if (reads.error == HeapError::ResourceLimit)
            heapLimit();
        else
            fail("invalid heap monitor dependency");
        return false;
    }
    if (ending_ || !live({id, serial})) return false;
    // The callback can grow the monitor table. Reacquire the entry.
    for (const auto root : monitors_[id].heapReads)
        ctx_.heap().watch(root, false);
    for (const auto root : reads.roots)
        ctx_.heap().watch(root, true);
    monitors_[id].heapReads.swap(reads.roots);
    monitors_[id].activationReads.swap(activation.regions);
    return true;
}

bool Scheduler::initializeMonitor(std::uint32_t id) {
    const MonitorRef ref{id, monitors_[id].serial};
    const auto& spec = monitors_[id].spec;
    if (spec.implicitContainer) return !ending_;  // Captured before registration publication.
    const auto words = elementWords(spec.domain, spec.width);
    monitors_[id].last.assign(words, 0);
    MonitorScratch value(scratch_, words);
    if (!evalMonitorValue(id, value.words) || !live(ref)) return false;
    counters_.increment(cMonitorEvals_);
    monitors_[id].last = value.words;
    return true;
}

bool Scheduler::updateMonitor(std::uint32_t id) {
    const MonitorRef ref{id, monitors_[id].serial};
    if (!live(ref)) return false;
    if (monitors_[id].spec.implicitContainer) return observeContainer(id, false);
    MonitorScratch value(scratch_, monitors_[id].last.size());
    if (!evalMonitorValue(id, value.words) || !live(ref)) return false;
    counters_.increment(cMonitorEvals_);
    const auto& spec = monitors_[id].spec;
    const auto guard = spec.guard;
    void* const frame = spec.guardFrame;
    bool fire = false;
    if (spec.untilTrue) {
        fire = isTrue(spec.domain, spec.width, value.words.data());
    } else if (!sameBits(spec.domain, monitors_[id].last.data(), value.words.data(), 0,
                         spec.width)) {
        fire = spec.edge == Edge::Any ||
               edgeMatches(spec.edge, logicAt(spec.domain, monitors_[id].last.data(), 0),
                           logicAt(spec.domain, value.words.data(), 0));
        // iff: read when the item's event occurs, and only then (9.4.2.3).
        if (fire && guard != nullptr && guard(toC(ctx_), frame) == 0) fire = false;
    }
    if (!live(ref)) return false;
    monitors_[id].last = value.words;
    return fire;
}

bool Scheduler::observeContainer(std::uint32_t id, bool initialize) {
    auto& monitor = monitors_[id];
    if (!monitor.spec.implicitContainer) {
        fail("missing implicit container binding");
        return false;
    }
    const auto binding = *monitor.spec.implicitContainer;
    std::pmr::vector<W4> value(ctx_.heap().memoryResource());
    std::pmr::vector<HeapRoot> roots(ctx_.heap().memoryResource());
    const auto status = ctx_.heap().integralObservation(
        binding.type, ContainerToken{*store_.element(binding.slot, 0)}, value, roots);
    if (!status) {
        if (status.error == HeapError::ResourceLimit)
            heapLimit(monitor.process);
        else
            fail("invalid implicit container value");
        return false;
    }
    const bool different =
        !initialize && (value.size() != monitor.containerValue.size() ||
                        !std::equal(value.begin(), value.end(), monitor.containerValue.begin(),
                                    [](W4 a, W4 b) { return a.a == b.a && a.b == b.b; }));
    for (const auto root : monitor.heapReads)
        ctx_.heap().watch(root, false);
    for (const auto root : roots)
        ctx_.heap().watch(root, true);
    monitor.heapReads.swap(roots);
    monitor.containerValue.swap(value);
    return different;
}

void Scheduler::notifyContainerBinding(SlotId slot) {
    for (std::size_t i = 0; i < slotMonitors_[slot.index()].size(); ++i) {
        const auto ref = slotMonitors_[slot.index()][i];
        if (live(ref) && monitors_[ref.id].spec.implicitContainer) evaluateMonitor(ref.id);
    }
}

void Scheduler::evaluateMonitor(std::uint32_t id) {
    const auto control = monitors_[id].control;
    if (control != kNone) {
        const MonitorRef ref{id, monitors_[id].serial};
        notifyNbaMonitors({&ref, 1});
        return;
    }
    const auto process = monitors_[id].process;
    if (processes_[process.index()].gen != monitors_[id].gen) return;
    if (processes_[process.index()].suspended) return;  // Evaluated when it is resumed.
    if (updateMonitor(id)) wake(process, true);         // frees the record; a flush point (15.4)
}

void Scheduler::restartMonitor(std::uint32_t id) {
    if (monitors_[id].spec.implicitContainer) {
        observeContainer(id, true);
        return;
    }
    const MonitorRef ref{id, monitors_[id].serial};
    MonitorScratch value(scratch_, monitors_[id].last.size());
    if (evalMonitorValue(id, value.words) && live(ref)) monitors_[id].last = value.words;
}

void Scheduler::scheduleNba(ProcessId p, SlotBits at, const std::uint64_t* value,
                            std::uint64_t delay) {
    auto [s, elem, lsb, width] = at;
    if (!begun_) begin();
    const SlotLayout& l = store_.layout(s);
    const std::uint32_t bits = width == 0 ? l.width : width;
    const std::uint32_t words = elementWords(l.domain, bits);
    const auto issue = detail::takeNbaIssue(nextNbaIssue_);
    if (issue == 0) {
        resourceLimit();
        return;
    }
    counters_.increment(cNbaScheduled_);
    const Region r = processes_[p.index()].group == Group::Active ? Region::Nba : Region::ReNba;
    NbaRecord n;
    n.origin = p;
    n.raceBody = raceBody_;
    n.slot = s;
    n.elem = elem;
    n.lsb = lsb;
    n.width = width;
    n.words = words;
    if (delay == 0) {
        if (words <= n.sampled.size()) {
            n.sampled[0] = value[0];
            if (words == 2) n.sampled[1] = value[1];
        } else {
            n.sampled[0] = arena_.size();
            arena_.insert(arena_.end(), value, value + words);
        }
        addSlotNba(n, r, issue);
        return;
    }
    DelayedSlotNba delayed{n, {value, value + words}};
    std::uint32_t id = 0;
    if (!freeDelayedNbas_.empty()) {
        id = freeDelayedNbas_.back();
        freeDelayedNbas_.pop_back();
        delayedNbas_[id] = std::move(delayed);
    } else {
        id = static_cast<std::uint32_t>(delayedNbas_.size());
        delayedNbas_.push_back(std::move(delayed));
    }
    schedule(r, {Kind::NbaDelayed, r, id, 0}, delay);
}

void Scheduler::addSlotNba(NbaRecord n, Region r, std::uint64_t issue) {
    slotNbas_.push_back(n);
    ++waitingSlotNbas_;
    // nba.slot_peak: the most records the table has held at once, which
    // its freeing bounds (PERFORMANCE.md 3.2).
    const auto held = slotNbas_.size() + (levels_ ? levels_->nbas() : 0);
    if (held > counters_.value(cNbaSlotPeak_)) counters_.set(cNbaSlotPeak_, held);
    // Keep the sampled value, destination and origin of every assignment.
    // A run may cross an issuer boundary only inside this clocked batch.
    // The ordinary NBA drain exposes the unconsumed suffix before each write.
    const auto id = static_cast<std::uint32_t>(slotNbas_.size() - 1);
    auto& queue = regions_[static_cast<int>(r)];
    if (!raceOrder_ && !queue.empty()) {
        auto& last = queue.back();
        if (last.kind == Kind::Nba && last.following != UINT16_MAX && id > last.id &&
            id - last.id == std::uint32_t{last.following} + 1 &&
            issue - last.gen == std::uint32_t{last.following} + 1) {
            const bool same = slotNbas_[last.id].origin == n.origin;
            const bool adjacent = issuingRun_ && last.id >= firstIssueSlot_ && r == Region::Nba;
            if (adjacent || (same && !issuingRun_)) {
                if (!same && reportFusion_ && countedRun_ != last.id) {
                    ++issuingRun_->nbaRuns;
                    countedRun_ = last.id;
                }
                ++last.following;
                hasNbaRuns_ = true;
                return;
            }
        }
    }
    // This is always a fresh issue. Older controlled NBAs still use
    // enqueueNba's ordered insertion; no run can span their issue number.
    enqueueRegion(r, {Kind::Nba, r, id, issue});
}

void Scheduler::scheduleNbaWrites(ProcessId p, bool end, std::uint64_t delay) {
    if (!begun_) begin();
    const Region r = processes_[p.index()].group == Group::Active ? Region::Nba : Region::ReNba;
    schedule(r, {Kind::Writes, r, end ? 1U : 0U, 0}, delay);
}

void Scheduler::scheduleNbaStringChar(ProcessId p, SlotId slot, std::uint32_t elem,
                                      std::optional<std::int64_t> index, std::uint8_t byte,
                                      std::uint64_t delay) {
    begin();
    const auto issue = detail::takeNbaIssue(nextNbaIssue_);
    if (issue == 0) {
        resourceLimit();
        return;
    }
    const Region r = processes_[p.index()].group == Group::Active ? Region::Nba : Region::ReNba;
    counters_.increment(cNbaScheduled_);
    NbaRecord n;
    n.origin = p;
    n.raceBody = raceBody_;
    n.slot = slot;
    n.elem = elem;
    n.stringChar = true;
    n.charIndex = index;
    n.charByte = byte;
    if (delay == 0) {
        addSlotNba(n, r, issue);
        return;
    }
    std::uint32_t id = 0;
    if (!freeDelayedNbas_.empty()) {
        id = freeDelayedNbas_.back();
        freeDelayedNbas_.pop_back();
        delayedNbas_[id] = DelayedSlotNba{n, {}};
    } else {
        id = static_cast<std::uint32_t>(delayedNbas_.size());
        delayedNbas_.push_back(DelayedSlotNba{n, {}});
    }
    schedule(r, {Kind::NbaDelayed, r, id, 0}, delay);
}

void Scheduler::writeStringChar(SlotId slot, std::uint32_t elem, std::optional<std::int64_t> index,
                                std::uint8_t byte) {
    // The string held now, not when the NBA was issued (SCHEDULER_SPEC.md
    // 13); the text is copied before interning, which may move it.
    std::uint64_t handle = 0;
    try {
        const std::string text(ctx_.strings().get(store_.element(slot, elem)[0]));
        const std::string changed = putChar(text, index, byte);
        if (changed == text) return;
        handle = ctx_.strings().intern(changed);
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return;
    } catch (const std::length_error&) {
        outOfMemory();
        return;
    }
    write({.slot = slot, .elem = elem, .lsb = 0, .width = 0}, &handle);
}

std::uint32_t Scheduler::addDelayedDriver() {
    if (drivers_.size() >= kNone) throw std::bad_alloc{};
    drivers_.emplace_back();
    return static_cast<std::uint32_t>(drivers_.size() - 1);
}

void Scheduler::cancelDelayedDrive(std::uint32_t driver) {
    auto& d = drivers_.at(driver);
    if (d.pending) {
        d.pending = false;
        ++d.gen;
    }
}

void Scheduler::driveDelayed(std::uint32_t driver, SlotBits at, const std::uint64_t* value,
                             std::uint64_t rise, std::uint64_t fall, std::uint64_t off,
                             std::span<const DelayedSideUpdate> sides) {
    auto [s, elem, lsb, width] = at;
    if (!begun_) begin();
    const SlotLayout& l = store_.layout(s);
    if (width == 0) {
        lsb = 0;
        width = l.width;
    }
    const bool four = l.domain == Domain::Four;
    const unsigned stride = four ? 2 : 1;
    const std::uint32_t words = stride * wordsFor(width);
    DelayedDriver& d = drivers_[driver];
    const auto sameTarget = [](SlotBits a, SlotBits b) {
        return a.slot == b.slot && a.elem == b.elem && a.lsb == b.lsb && a.width == b.width;
    };
    const bool sameSides =
        sides.size() == d.sides.size() &&
        std::all_of(sides.begin(), sides.end(), [&](const DelayedSideUpdate& side) {
            return std::any_of(d.sides.begin(), d.sides.end(), [&](const DelayedSideUpdate& old) {
                return sameTarget(side.at, old.at) && side.value == old.value;
            });
        });
    // A side-only change is a changed complete output (SCHEDULER_SPEC 12).
    const bool samePending = sameTarget({s, elem, lsb, width}, {d.slot, d.elem, d.lsb, d.width}) &&
                             sameSides &&
                             std::equal(value, value + words, d.value.begin(), d.value.end());
    const bool removed = d.pending && !samePending;
    if (removed) cancelDelayedDrive(driver);
    // The value there now, laid out like `value`.
    std::vector<std::uint64_t> now(words, 0);
    const std::uint64_t* p = store_.element(s, elem);
    for (unsigned k = 0; k < stride; ++k)
        copyBits(now.data() + k, stride, 0, p + k, stride, lsb, width);
    const bool sidesCommitted = std::all_of(sides.begin(), sides.end(), [&](const auto& side) {
        return bitAt(store_.element(side.at.slot, side.at.elem), 1, side.at.lsb) == side.value;
    });
    if ((std::equal(value, value + words, now.begin()) && sidesCommitted) || d.pending) {
        if (removed) pulseRemoved(PulseKind::Drive, driver);
        return;
    }
    // The delay for the change (10.3.3, 28.16, table 28-9).
    const auto all = [&](const std::uint64_t* v, bool a, bool b) {
        for (std::uint32_t i = 0; i < width; ++i) {
            if (bitAt(v, stride, i) != a) return false;
            if (four && bitAt(v + 1, stride, i) != b) return false;
            if (!four && b) return false;
        }
        return true;
    };
    std::uint64_t delay = rise;
    if (width == 1) {
        const bool a = bitAt(value, stride, 0);
        const bool b = four && bitAt(value + 1, stride, 0);
        delay = !b ? (a ? rise : fall) : (a ? std::min({rise, fall, off}) : off);
    } else if (!all(now.data(), false, false) && all(value, false, false)) {
        delay = fall;
    } else if (all(value, false, true)) {
        delay = off;
    }
    d.slot = s;
    d.elem = elem;
    d.lsb = lsb;
    d.width = width;
    d.value.assign(value, value + words);
    d.sides.assign(sides.begin(), sides.end());
    d.pending = true;
    ++d.gen;
    const bool reactive = evaluationGroup_ == Group::Reactive;
    const Region region = delay == 0 ? (reactive ? Region::ReInactive : Region::Inactive)
                                     : (reactive ? Region::Reactive : Region::Active);
    const bool validDue = delay <= UINT64_MAX - time_;
    schedule(region, {Kind::Drive, region, driver, d.gen}, delay);
    if (removed && validDue) pulseRemoved(PulseKind::Drive, driver);
}

void Scheduler::driveWholeDelayed(std::uint32_t driver, std::span<const DelayedField> fields,
                                  std::span<const std::uint64_t> words, std::uint64_t delay) {
    if (!begun_) begin();
    DelayedDriver& d = drivers_[driver];
    if (d.pending && std::ranges::equal(fields, d.fields) && std::ranges::equal(words, d.value))
        return;  // keeps its time
    const bool removed = d.pending;
    if (removed) {
        cancelDelayedDrive(driver);
        pulseRemoved(PulseKind::Drive, driver);
    }
    const bool committed = std::ranges::all_of(fields, [&](const DelayedField& field) {
        const SlotLayout& l = store_.layout(field.at.slot);
        const std::uint32_t lsb = field.at.width == 0 ? 0 : field.at.lsb;
        const std::uint32_t width = field.at.width == 0 ? l.width : field.at.width;
        const unsigned stride = l.domain == Domain::Four ? 2 : 1;
        const std::uint64_t* from = store_.element(field.at.slot, field.at.elem);
        std::vector<std::uint64_t> now(std::size_t{stride} * wordsFor(width), 0);
        for (unsigned k = 0; k < stride; ++k)
            copyBits(now.data() + k, stride, 0, from + k, stride, lsb, width);
        return std::equal(now.begin(), now.end(), words.begin() + field.offset);
    });
    if (committed) return;
    d.fields.assign(fields.begin(), fields.end());
    d.value.assign(words.begin(), words.end());
    d.pending = true;
    ++d.gen;
    const bool reactive = evaluationGroup_ == Group::Reactive;
    const Region region = delay == 0 ? (reactive ? Region::ReInactive : Region::Inactive)
                                     : (reactive ? Region::Reactive : Region::Active);
    schedule(region, {Kind::Drive, region, driver, d.gen}, delay);
}

void Scheduler::trigger(EventId e) {
    if (walking_ > 0) {  // made during a walk: after it
        LateChange c;
        c.trigger = true;
        c.event = e;
        lateChanges_.push_back(std::move(c));
        return;
    }
    beginWalk();
    NamedEvent& ev = events_[e.index()];
    ev.triggeredAt = time_;
    ev.wasTriggered = true;
    if (ctx_.vpi().enabled()) ctx_.vpi().triggered(e);
    if (clockingSealed_ && e.index() < samplesByEvent_.size())
        markHistories(samplesByEvent_[e.index()], [&](const auto& binding) {
            const auto* event = std::get_if<EventId>(&binding);
            return event && *event == e;
        });
    // The clock of a property (16.5.2): evaluated in Observed.
    if (e.index() < propertiesByEvent_.size())
        for (const auto id : propertiesByEvent_[e.index()]) {
            const auto& binding = properties_[id].binding;
            for (std::uint32_t k = 0; k < binding.clocks.size(); ++k)
                if (binding.clocks[k].event == e) tickProperty(id, k);
            if (binding.future && binding.future->tick == e)
                schedule(Region::Observed, {Kind::PropertyEvaluate, Region::Observed, id, 3}, 0);
        }
    if (ctx_.dump().glitches()) ctx_.dump().triggered(e.index(), time_);  // --wave-glitches
    notifyNbaNamed(e);
    if (ending_) {
        endWalk();
        return;
    }
    const auto waiters = std::move(events_[e.index()].waiters);
    events_[e.index()].waiters.clear();
    for (const Waiter& w : waiters) {
        if (processes_[w.process.index()].gen != w.gen) continue;
        const bool lost = w.flushPoint && processes_[w.process.index()].suspended;
        if (!lost && (w.guard == nullptr || w.guard(toC(ctx_), w.guardFrame))) {
            if (processes_[w.process.index()].gen == w.gen) wake(w.process, w.flushPoint);
        } else if (processes_[w.process.index()].gen == w.gen) {
            // A false iff leaves this subscription live for the next trigger,
            // and so does a suspended process.
            pushSwept(events_[e.index()].waiters, events_[e.index()].waiterLimit, w,
                      [&](const Waiter& x) { return processes_[x.process.index()].gen != x.gen; });
        }
    }
    const auto mons = events_[e.index()].monitors;
    for (const MonitorRef ref : mons)
        if (observesEvent(ref, e) && monitors_[ref.id].control == kNone) evaluateMonitor(ref.id);
    std::erase_if(events_[e.index()].monitors,
                  [&](const auto ref) { return !observesEvent(ref, e); });
    endWalk();
}

void Scheduler::triggerNb(ProcessId p, EventId e, std::uint64_t delay) {
    const Region r = processes_[p.index()].group == Group::Active ? Region::Nba : Region::ReNba;
    schedule(r, {Kind::TriggerNb, r, e.index(), 0}, delay);
}

std::vector<ProcessId> Scheduler::waitingFor(EventId e) const {
    std::vector<ProcessId> found;
    const auto add = [&](ProcessId p) {
        if (!std::ranges::contains(found, p)) found.push_back(p);
    };
    const NamedEvent& event = events_[e.index()];
    for (const Waiter& w : event.waiters)
        if (processes_[w.process.index()].gen == w.gen) add(w.process);
    // The event control of a nonblocking assignment holds no process.
    for (const MonitorRef ref : event.monitors)
        if (observesEvent(ref, e) && monitors_[ref.id].control == kNone)
            add(monitors_[ref.id].process);
    return found;
}

bool Scheduler::triggered(EventId e) const {
    const auto& event = events_[e.index()];
    return event.wasTriggered && event.triggeredAt == time_;
}

// --- Pending reports (SCHEDULER_SPEC.md 15) -------------------------------------

void Scheduler::addPending(ProcessId p, PendingReport r) {
    Process& proc = processes_[p.index()];
    const bool addOrder =
        std::find(pendingOrder_.begin(), pendingOrder_.end(), p) == pendingOrder_.end();
    if (addOrder) pendingOrder_.push_back(p);
    const bool observed = !r.final;
    try {
        proc.pending.push_back(std::move(r));
    } catch (...) {
        if (addOrder) pendingOrder_.pop_back();
        throw;
    }
    if (observed && proc.observed++ == 0) ++pendingProcesses_;
}

void Scheduler::deferReport(ProcessId p, std::string line, std::uint32_t site) {
    // A violation report site that is off adds nothing (20.11).
    if (!(assertionSite(site) & kSiteOn)) return;
    PendingReport r;
    r.line = std::move(line);
    r.site = site;
    addPending(p, std::move(r));
}

void Scheduler::deferCall(ProcessId p, bool final, DeferredFn fn, void* frame, std::uint32_t token,
                          std::uint32_t assertion, std::uint32_t site) {
    PendingReport r;
    r.fn = fn;
    r.frame = frame;
    r.token = token;
    r.final = final;
    r.assertion = assertion;
    r.site = site;
    addPending(p, std::move(r));
}

void Scheduler::flushReports(ProcessId p) {
    Process& proc = processes_[p.index()];
    if (proc.pending.empty()) return;
    std::vector<PendingReport> dropped = std::move(proc.pending);
    proc.pending.clear();
    if (proc.observed != 0) --pendingProcesses_;
    proc.observed = 0;
    for (const PendingReport& r : dropped)
        if (r.fn != nullptr) r.fn(toC(ctx_), r.frame, r.token, 0);
}

bool Scheduler::flushDeferredAssertions(ProcessId p) noexcept {
    return discardDeferredAssertions(p, kNone);
}

bool Scheduler::cancelDeferredAssertions(std::uint32_t assertion) noexcept {
    if (assertion == kNone) return !ending_;
    return discardDeferredAssertions(std::nullopt, assertion);
}

bool Scheduler::discardDeferredAssertions(std::optional<ProcessId> owner, std::uint32_t assertion,
                                          std::uint32_t site) noexcept {
    try {
        // A site drops its reports of either kind (Kill, 20.11); otherwise
        // only deferred assertion calls go.
        const auto matches = [&](const PendingReport& r) {
            if (site != UINT32_MAX) return r.site == site;
            return r.cancellable() && (assertion == kNone || r.assertion == assertion);
        };
        const std::size_t first = owner ? owner->index() : 0;
        const std::size_t end = owner ? first + 1 : processes_.size();
        std::size_t count = 0;
        for (std::size_t i = first; i < end; ++i)
            count += static_cast<std::size_t>(
                std::count_if(processes_[i].pending.begin(), processes_[i].pending.end(), matches));
        if (count == 0) return !ending_;
        std::pmr::vector<PendingReport> dropped(ctx_.heap().memoryResource());
        // Finish allocation before changing any queue, count or callback token.
        dropped.reserve(count);
        for (std::size_t i = first; i < end; ++i) {
            Process& proc = processes_[i];
            std::size_t kept = 0;
            std::uint32_t observed = 0;
            for (PendingReport& r : proc.pending) {
                if (matches(r)) {
                    dropped.push_back(std::move(r));
                } else {
                    if (!r.final) ++observed;
                    if (&r != &proc.pending[kept]) proc.pending[kept] = std::move(r);
                    ++kept;
                }
            }
            proc.pending.resize(kept);
            if (proc.observed != 0 && observed == 0) --pendingProcesses_;
            proc.observed = observed;
        }
        // Drop callbacks may release completed process records. All queues
        // and their counters are stable before the first callback runs.
        for (const PendingReport& r : dropped)
            if (r.fn != nullptr) r.fn(toC(ctx_), r.frame, r.token, 0);
        return !ending_;
    } catch (const std::bad_alloc&) {
        outOfMemory();
    } catch (const std::length_error&) {
        outOfMemory();
    } catch (...) {
        // Callbacks share the nonthrowing boundary contract. A violation is
        // internal; even reporting it must not let an allocation escape.
        try {
            fail("deferred assertion drop callback threw");
        } catch (const std::bad_alloc&) {
            outOfMemory();
        } catch (const std::length_error&) {
            outOfMemory();
        }
    }
    return false;
}

void Scheduler::confirmReports() {
    // In the order of the processes' numbers, not of their first reports
    // (SCHEDULER_SPEC.md 15.4; the numbers are the creation order, 10.8);
    // within a process, in the order held. A confirmed call runs in the
    // Reactive region; final ones wait for the Postponed region (15.2).
    sortPending();
    std::vector<ProcessId> left;
    for (const ProcessId p : pendingOrder_) {
        std::vector<PendingReport> finals;
        for (PendingReport& r : processes_[p.index()].pending) {
            if (r.final) {
                finals.push_back(std::move(r));
            } else if (r.property != UINT32_MAX) {
                matureProperty(r.property, std::move(r.captured));
            } else if (r.result) {
                tellResult(r.site, *r.result);
            } else if (r.fn == nullptr) {
                ctx_.output().message(r.line);
            } else {
                std::uint32_t id = 0;
                if (!freeDeferred_.empty()) {
                    id = freeDeferred_.back();
                    freeDeferred_.pop_back();
                    deferredCalls_[id] = std::move(r);
                } else {
                    id = static_cast<std::uint32_t>(deferredCalls_.size());
                    deferredCalls_.push_back(std::move(r));
                }
                schedule(Region::Reactive, {Kind::Deferred, Region::Reactive, id, 0}, 0);
            }
        }
        processes_[p.index()].pending = std::move(finals);
        processes_[p.index()].observed = 0;
        if (!processes_[p.index()].pending.empty()) left.push_back(p);
    }
    pendingOrder_ = std::move(left);
    pendingProcesses_ = 0;
    tellAssertions();
}

void Scheduler::sortPending() {
    std::sort(pendingOrder_.begin(), pendingOrder_.end(), [&](ProcessId a, ProcessId b) {
        return processes_[a.index()].serial < processes_[b.index()].serial;
    });
}

void Scheduler::confirmFinals() {
    sortPending();
    const std::vector<ProcessId> order = std::move(pendingOrder_);
    pendingOrder_.clear();
    for (const ProcessId p : order) {
        const std::vector<PendingReport> calls = std::move(processes_[p.index()].pending);
        processes_[p.index()].pending.clear();
        for (const PendingReport& r : calls) {
            if (ending_) break;
            if (r.result)
                tellResult(r.site, *r.result);
            else if (r.fn != nullptr)
                r.fn(toC(ctx_), r.frame, r.token, 1);
        }
    }
    tellAssertions();
}

// --- Ending ------------------------------------------------------------------

bool Scheduler::takeWallTimeLimit() {
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::steady_clock::now() - wallStarted_)
                             .count();
    if (elapsed < 0 || static_cast<std::uint64_t>(elapsed) < wallTimeLimit_) return false;
    interruptTaken_ = true;
    const std::string n = std::to_string(wallTimeLimit_);
    setEndNote("wall-clock limit reached: " + n + " seconds (--max-wall-time=" + n + ")");
    requestEnd(EndReason::WallTimeLimit, 1);
    return true;
}

// $stop suspends the run at the call (20.2): the design's output is written,
// and the application hears of both ends of the wait (38.36.3). The time of
// the wait is no part of --max-wall-time. A stop that a callback asks for
// meanwhile adds nothing, and an end that one asks for stays.
bool Scheduler::goesOnAfterStop() {
    if (suspended_) return true;
    if (stopDialogue_ == nullptr) return false;
    suspended_ = true;
    ctx_.output().flush();
    ctx_.vpi().interactive(true);
    const auto began = std::chrono::steady_clock::now();
    const bool goesOn = ending_ || stopDialogue_->resumes();
    wallStarted_ += std::chrono::steady_clock::now() - began;
    ctx_.vpi().interactive(false);
    suspended_ = false;
    return goesOn || ending_;
}

void Scheduler::requestEnd(EndReason r, int level) {
    if (r == EndReason::Stop && stopAction_ == StopAction::Ignore) {
        ignoredStopStatistics_ = ignoredStopStatistics_ || level == 2;
        return;
    }
    if (ending_) return;
    if (r == EndReason::Stop && stopAction_ == StopAction::Suspend && goesOnAfterStop()) {
        ignoredStopStatistics_ = ignoredStopStatistics_ || level == 2;
        return;
    }
    ending_ = true;
    reason_ = r;
    level_ = level;
}

void Scheduler::fail(std::string message) {
    if (error_.empty()) error_ = std::move(message);
    requestEnd(EndReason::Internal, 1);
}

void Scheduler::writeDisplay(std::string text, bool newline, const FileTargets* explicitFile) {
    if (newline) text += '\n';
    const auto* target = explicitFile ? explicitFile : printingTo();
    if (target)
        ctx_.files().write(*target, text);
    else
        ctx_.output().write(text);
}

void Output::write(std::string_view text) { writeChecked(text); }

bool Output::writeChecked(std::string_view text) {
    bool ok = true;
    if (!text.empty()) {
        if (raceScheduler_)
            raceScheduler_->raceEvent(RaceKind::Output, 0, 0, std::as_bytes(std::span(text)));
        const auto written = std::fwrite(text.data(), 1, text.size(), to_.out);
        ok = written == text.size();
        if (to_.log && std::fwrite(text.data(), 1, text.size(), to_.log) != text.size()) ok = false;
        atLineStart_ = text.back() == '\n';
    }
    if (autoFlush_ && !flushChecked()) ok = false;
    return ok;
}

bool Output::flushChecked() {
    const bool ok = std::fflush(to_.out) == 0;
    if (to_.log && (std::fflush(to_.log) != 0 || std::ferror(to_.log))) return false;
    return ok;
}

void Output::flush() { flushChecked(); }

void Output::writeError(std::string_view text) {
    if (raceScheduler_ && !text.empty())
        raceScheduler_->raceEvent(RaceKind::ErrorOutput, 0, 0, std::as_bytes(std::span(text)));
    std::fflush(to_.out);
    std::fwrite(text.data(), 1, text.size(), to_.err);
}

void Output::message(std::string_view line) {
    std::fflush(to_.out);
    std::fwrite(line.data(), 1, line.size(), to_.err);
    std::fputc('\n', to_.err);
}

}  // namespace kirimasim::kernel
