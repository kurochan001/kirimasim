// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/vm/vm.h"
#include "kirimasim/sir/constraints.h"
#include "kirimasim/sir/dpi.h"
#include "ordinary_reference.h"

#include "constraint_calls.h"
#include "constraint_choice.h"
#include "constraint_guard.h"
#include "constraint_problem.h"
#include "coverage_bins.h"
#include "dpi_call_storage.h"
#include "event_temporaries.h"
#include "event_transfers.h"
#include "frame_layout.h"
#include "frame_value.h"
#include "heap_plan.h"
#include "level_check.h"
#include "native_check.h"
#include "object_values.h"
#include "scoped_reference.h"
#include "value_temporaries.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/coverage_access.h"
#include "kirimasim/kernel/disable_plan.h"
#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/kernel/dpi_task.h"
#include "kirimasim/kernel/dump.h"
#include "kirimasim/kernel/entry_list.h"
#include "kirimasim/kernel/execution.h"
#include "kirimasim/kernel/files.h"
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/logic_array.h"
#include "kirimasim/kernel/memfile.h"
#include "kirimasim/kernel/pattern.h"
#include "kirimasim/kernel/process_control.h"
#include "kirimasim/kernel/random.h"
#include "kirimasim/kernel/scalar_value.h"
#include "kirimasim/kernel/scan.h"
#include "kirimasim/kernel/sdf_annotate.h"
#include "kirimasim/kernel/stack.h"
#include "kirimasim/kernel/strength.h"
#include "kirimasim/kernel/strength_value.h"
#include "kirimasim/kernel/udp.h"
#include "kirimasim/kernel/urandom.h"
#include "kirimasim/kernel/vpi_host.h"
#include "kirimasim/kernel/w4ops.h"
#include "kirimasim/kernel/wide.h"
#include "kirimasim/sir/classes.h"
#include "kirimasim/sir/clock_domain.h"
#include "kirimasim/sir/code_coverage.h"
#include "kirimasim/sir/coverage_layout.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/monitor_reads.h"
#include "kirimasim/sir/pattern.h"
#include "kirimasim/sir/process_policy.h"
#include "kirimasim/sir/property_program.h"
#include "kirimasim/sir/static_condition.h"
#include "kirimasim/sir/strength.h"
#include "kirimasim/sir/systasks.h"
#include "kirimasim/sir/timescale.h"
#include "kirimasim/sir/types.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/sir/violations.h"
#include <memory_resource>

namespace kirimasim::vm {

namespace {

using detail::DpiArguments;
using detail::ForeignTaskCall;
using detail::PendingDpi;
using kernel::W4;
using sir::Op;
using sir::Operand;
using Environment = detail::ActivationEnvironment;

W4 constantChunk(const sir::Constant& c, std::size_t k) {
    return {k < c.aWords.size() ? c.aWords[k] : 0, k < c.bWords.size() ? c.bWords[k] : 0};
}

struct StorageFailure {
    kernel::ActivationError error;
};

/// System tasks and functions the VM knows. Names are resolved to these
/// when the design is loaded, so nothing compares names while the design
/// runs (SIR_SPEC.md 1).
// The kinds of system task and the built-in methods are those of
// systasks.def; the VM decides only how each one runs.
using SysTask = sir::SysTaskKind;

using Method = sir::BuiltinMethod;

// Dispatch the SIR opcode. The kernel owns all four-state truth rules.
W4 logicalResult(Op op, W4 x, W4 y) {
    using L = kernel::Logical;
    const auto operation = op == Op::Land   ? L::And
                           : op == Op::Lor  ? L::Or
                           : op == Op::Limp ? L::Implies
                                            : L::Equivalent;
    return kernel::logicalValue(operation, x, y);
}
bool isRealType(sir::Type t) {
    return t.kind == sir::TypeKind::Real || t.kind == sir::TypeKind::ShortReal;
}

double toReal(W4 v, sir::Type t) { return kernel::readReal(v, t.kind == sir::TypeKind::ShortReal); }
W4 fromReal(double d, sir::Type t) {
    return kernel::writeReal(d, t.kind == sir::TypeKind::ShortReal);
}
W4 truthOf(W4 v, sir::Type t) {
    return isRealType(t) ? kernel::realTruth(v, t.kind == sir::TypeKind::ShortReal)
                         : kernel::truth4(v);
}

enum class ScalarOp : std::uint8_t {
    Load,
    Store,
    Nba,
    LoadFrame,
    StoreFrame,
    LoadElem,
    StoreElem,
    NbaElem,
    StoreBits,
    NbaBits,
    IdentityCall,
    ReadProperty,
    WriteProperty,
    SameObject,
    OtherObject,
    Add,
    Sub,
    Mul,
    Neg,
    Lt,
    Le,
    Gt,
    Ge,
    Eq,
    Ne,
    Ceq,
    Cne,
    And,
    Or,
    Xor,
    Xnor,
    Not,
    Lnot,
    Truth,
    Land,
    Lor,
    Shl,
    Shr,
    Ashr,
    Select,
    Concat,
    Move,
    Sext,
    Trunc,
    Slice,
    IndexedSlice,
    ScaledOffset,
    Udp,
    WaitDelay,
    Br,
    BrIf,
    Ret,
    Watched,  ///< Left to runBody, as a statement with a callback is here.
};

/// A decoded, one-word instruction. Offsets stay valid when callbacks grow temps.
struct ScalarCode {
    const sir::Instr* source = nullptr;
    const sir::ArrayDim* indexRange = nullptr;
    std::array<std::uint32_t, 3> inputs{};
    std::uint32_t result = 0;
    std::uint32_t slot = 0, element = 0, lsb = 0;
    std::uint16_t runLength = 0;  ///< The words from here to the end of a consecutive run.
    ScalarOp op = ScalarOp::Ret;
    std::array<std::uint8_t, 3> inputWidths{};
    std::uint8_t width = 0, count = 0, partWidth = 0, constantInputs = 0;
    bool twoState : 1 = false;
    bool argumentSigned : 1 = false;
    bool resultSigned : 1 = false;
    bool changesState : 1 = false;
    bool checkSchedulerAfter : 1 = false;
    bool directFrame : 1 = false;
    bool indexSigned : 1 = false;
    bool slotFourState : 1 = false;
};

struct ScalarTransfer {
    std::uint32_t source, dest;
    bool constant;
};

struct ScalarEdge {
    std::size_t first, count;
};

/// What the VM works out once per instruction when it loads the design.
struct InstrInfo {
    std::optional<SysTask> task;    ///< A syscall of a name systasks.def has.
    std::optional<Method> method;   ///< A builtin of a method systasks.def has.
    std::uint32_t formatStart = 0;  ///< systasks.def: where a format starts.
    union {
        kernel::Math1Fn fn1 = nullptr;
        const DpiFunction* dpi;
    };
    union {
        kernel::Math2Fn fn2 = nullptr;
        svScope dpiScope;
    };
    /// For $display and $write: the parsed format of each text operand
    /// (empty for the others).
    std::vector<std::vector<kernel::FormatPiece>> formats;
    kernel::NetKind netKind = kernel::NetKind::Wire;  ///< For resolve.
    kernel::MosKind mosKind = kernel::MosKind::Nmos;  ///< Decoded strength.mos kind.
    bool strengthEdgeActiveHigh = true;   ///< Decoded static conditional-device polarity.
    sir::StrengthLoadShape strengthLoad;  ///< Static shape, decoded before execution.
    /// How values without a specifier print: 'd', or the radix of a b, o
    /// or h form (SYSTEM_TASKS.md 3.1).
    char radix = 'd';
    union {
        std::uint32_t driver = 0;  ///< For drive.delay: its kernel driver.
        std::uint32_t dpiCall;     ///< For $dpi.call: its arguments, in dpiCalls_.
        std::uint32_t construct;   ///< For object.new, object.base.init: in constructions_.
    };
    /// For the delayed writes of a gate written without a delay (SIR's
    /// gate-delay rows, P6 M6 step 3): its row; UINT32_MAX for the others.
    std::uint32_t gate = UINT32_MAX;
    /// The kind a text operand names, read once: "force" of an override
    /// instruction, "casex" of match.mask, "final" of report.call.
    bool textFlag = false;
    /// Whether executeWide carries the instruction out: one it handles,
    /// with a result or an operand of more than one chunk. The types do
    /// not change while the design runs, so this is decided once.
    bool wide = false;
    /// Whether all value types are integral, ignoring a void result.
    bool integralOnly = false;
    /// What the loop does before or instead of the instruction's own case. One
    /// question for all of them, as most instructions have none.
    enum Apart : std::uint8_t {
        kObjectOp = 1,
        kWatched = 2,  ///< A statement with a callback is about to execute, or has.
    };
    std::uint8_t apart = 0;
    bool containerOp : 1 = false;
    bool containerMutation : 1 = false;
    sir::PostponedAccess postponed = sir::PostponedAccess::Local;
    /// Static type of operand zero, resolved after all body types exist.
    sir::Type firstType = sir::voidType();
};

/// The kind of net a resolve instruction names (SIR_SPEC.md 3.5).
std::optional<kernel::NetKind> netKindOf(std::string_view name) {
    static constexpr std::pair<std::string_view, kernel::NetKind> kKinds[] = {
        {"wire", kernel::NetKind::Wire},       {"tri", kernel::NetKind::Tri},
        {"wand", kernel::NetKind::Wand},       {"triand", kernel::NetKind::Triand},
        {"wor", kernel::NetKind::Wor},         {"trior", kernel::NetKind::Trior},
        {"tri0", kernel::NetKind::Tri0},       {"tri1", kernel::NetKind::Tri1},
        {"supply0", kernel::NetKind::Supply0}, {"supply1", kernel::NetKind::Supply1},
        {"uwire", kernel::NetKind::Uwire},     {"trireg", kernel::NetKind::Trireg}};
    for (const auto& [n, k] : kKinds)
        if (n == name) return k;
    return std::nullopt;
}

kernel::Domain kernelDomain(sir::Domain d) {
    switch (d) {
        case sir::Domain::Two: return kernel::Domain::Two;
        case sir::Domain::Four: return kernel::Domain::Four;
        case sir::Domain::Real: return kernel::Domain::Real;
        case sir::Domain::Handle: return kernel::Domain::Handle;
    }
    return kernel::Domain::Four;
}

/// The domain in which an event compares two values of an expression. A
/// virtual interface is the number of an instance, which no heap holds.
kernel::Domain comparedDomain(const sir::Type& t) {
    if (t.kind == sir::TypeKind::VirtualInterface) return kernel::Domain::Two;
    return kernelDomain(sir::domainOf(t));
}

kernel::Init kernelInit(sir::InitValue v) {
    switch (v) {
        case sir::InitValue::Zero: return kernel::Init::Zero;
        case sir::InitValue::One: return kernel::Init::One;
        case sir::InitValue::X: return kernel::Init::X;
        case sir::InitValue::Z: return kernel::Init::Z;
    }
    return kernel::Init::X;
}

kernel::Edge kernelEdge(sir::Edge e) {
    switch (e) {
        case sir::Edge::Any: return kernel::Edge::Any;
        case sir::Edge::Pos: return kernel::Edge::Pos;
        case sir::Edge::Neg: return kernel::Edge::Neg;
        case sir::Edge::Both: return kernel::Edge::Both;
    }
    return kernel::Edge::Any;
}

class Interpreter;

/// The frame of a process run by the VM (RUNTIME_ABI.md 4.3): where it
/// goes on when the kernel resumes it, and its frame variables.
/// A body the VM runs: process p is body p, and subroutine s is body
/// processCount() + s. It has its own type, so that neither a process row
/// nor a subroutine number can be given for one; Interpreter::bodyOf and
/// bodyOfProcess make them.
struct BodyTag;
using BodyId = sir::Id<BodyTag>;
/// A live activation's number, which refs to its frame variables carry
/// (Interpreter::enroll).
struct VarsTag;
using VarsId = sir::Id<VarsTag>;

struct Frame {
    Interpreter* vm = nullptr;
    ProcessTierCounts* tierCounts = nullptr;
    const IslandMember* island = nullptr;
    kernel::PreparedWait nativeWait;
    kirima_resume_fn ordinaryNative = nullptr;
    std::unique_ptr<kirima_shared_activation> mixed;  ///< One per generated waiting caller.
    /// While the VM runs a shared body: SharedBody::blocks, and whether the
    /// VM stops at its own blocks too.
    const std::uint8_t* roles = nullptr;
    bool stopsAtKept = false;
    kirima_site_resume_v1 siteNative = nullptr;
    sir::ProcessId process{0};                   ///< Row in the SIR process table.
    kernel::ProcessId kernelId = kernel::kNone;  ///< Id in the kernel, once registered.
    sir::BlockId block{0};                       ///< Block to resume at.
    sir::BlockId orderFailed{0};                 ///< That after a failed wait_order.
    const sir::Instr* expecting = nullptr;       ///< The expect it waits in.
    std::vector<W4> vars;                        ///< Frame variables (SIR_SPEC.md 7.4).
    VarsId varsId{sir::kNone};                   ///< Their number for refs (Interpreter::enroll).

    // Process control (SCHEDULER_SPEC.md 10).
    kernel::ForkState forkState;
    kernel::ChildBirth born{};
    Frame* parent = nullptr;  ///< The process that forked this one.
    /// The children whose records are kept: running, or ended with
    /// descendants left (SCHEDULER_SPEC.md 10.8).
    std::vector<Frame*> children;
    std::uint32_t place = 0;    ///< Its place in parent->children.
    std::uint32_t reports = 0;  ///< Its deferred assertion calls on the kernel's queues.
    bool armBeforeBody = false;
    bool finished = false;
    bool released = false;        ///< Its record was released; the frame waits to be reused.
    std::size_t nativeDepth = 0;  ///< Native execution still borrowing this record.
    kernel::EventId joinEvent = kernel::kNone;  ///< Triggered when a child ends.
    /// An override process: whether it holds a target and so runs when what
    /// it reads changes (SIR_SPEC.md 5.6), and at which level.
    bool holding = false;
    kernel::Hold level = kernel::Hold::Assign;
    /// The generator of $urandom (SYSTEM_TASKS.md 13.2): the frame's own,
    /// for a procedure or a fork branch.
    kernel::Rng rng;
    bool ownRng = false;
    /// The object process.self made for it, by its identity, and whether
    /// a kill or disable ended it (SIR_SPEC.md 7.7; SCHEDULER_SPEC.md 10.6).
    std::uint64_t processIdentity = 0;
    kernel::ObjectToken processObject;
    bool killed = false;
    /// The semaphore whose queue it waits in, by identity (SIR_SPEC.md 7.8).
    std::uint64_t semaphoreWait = 0;
    /// A disable unwound it to where its body ends: it ends by disable.
    bool endsByDisable = false;
    /// The covergroup instance that a sampling process samples (19.3).
    std::uint64_t coverageHandle = 0;
    /// The guard of the wait.cond it waits at (SIR_SPEC.md 7.2).
    sir::SubroutineId cond{0};
    /// A guard or a watch of the event control it waits at, which the
    /// kernel calls with a pointer to this record (SIR_SPEC.md 7.2).
    struct Callback {
        Frame* frame = nullptr;
        sir::SubroutineId body{0};
    };
    std::vector<Callback> iffs;     ///< The items' iff guards.
    std::vector<Callback> watches;  ///< The items on expressions.

    /// Calls of tasks that may wait, innermost last (SIR_SPEC.md 7.4): each
    /// keeps its frame variables and the block to go on at. Their temps do
    /// not live across the call.task, so they start at 0.
    struct TaskCall {
        BodyId body{0};
        std::vector<W4> vars;
        VarsId varsId{sir::kNone};
        sir::BlockId block{0};
        const sir::Instr* site = nullptr;  ///< The call.task in the caller.
        std::unique_ptr<PendingDpi> importer;
        std::unique_ptr<sir::Instr> ownedSite;  ///< Resolved waiting instance call.
        std::uint64_t children = 0;             ///< The frame's births when it was called.
    };
    std::vector<TaskCall> calls;
    // A disable that targets the exported task itself returns normally to C.
    std::unique_ptr<PendingDpi> dpiReturn;

    // disable (SIR_SPEC.md 7.2, SCHEDULER_SPEC.md 10.4). Where the frame
    // stands: its task calls, and the calls run on the C++ stack (call)
    // within the innermost one, each with the frame's births then.
    struct SyncCall {
        BodyId body{0};
        std::uint64_t children = 0;
        const sir::Instr* site = nullptr;  ///< The call in the caller; none for a deferred one.
        VarsId varsId{sir::kNone};
        bool internal = false;  ///< A fresh callback activation, not a language call.
    };
    std::vector<SyncCall> syncCalls;
    /// The activations of scoped named blocks, innermost last: the block,
    /// its exit, and where the frame stood when it began.
    struct ScopeAct {
        std::uint32_t scope = 0;
        sir::BlockId exit{0};
        std::uint32_t calls = 0;
        std::uint32_t sync = 0;
        std::uint64_t children = 0;
        VarsId varsId{sir::kNone};
        std::size_t activationDepth = 0;
    };
    std::vector<ScopeAct> scopes;
    /// Numeric activities active when the parent forked this process.
    /// Retained parent links carry membership to further descendants.
    std::vector<std::uint32_t> enclosingScopes;
    /// Where a disable sends the running frame: the task calls and
    /// synchronous calls it keeps, and the block it goes on at, or kNone to
    /// go on after the call it ends.
    using Unwind = kernel::UnwindPoint<sir::BlockId>;
    std::optional<Unwind> unwind;

    /// A procedural scope that the thread has activated, as VPI sees it
    /// (37.43): its procedure, a routine or a block. They are noted once an
    /// application asks for a thread (thread_interpreter.inc).
    struct Record {
        std::uint64_t id = 0;
        std::uint32_t scope = 0;  ///< Its row in the object model.
        VarsId vars{sir::kNone};
        BodyId body{0};
        /// What the thread held with it: calls of tasks, calls on the C++
        /// stack, and scopes that a disable can end.
        std::uint32_t calls = 0, sync = 0, scopes = 0;
        bool block = false;
        bool begun = false;                ///< Its declarations are initialized.
        const sir::Instr* site = nullptr;  ///< The call, in the caller.
        const sir::Instr* at = nullptr;    ///< Where its last statement began.
    };
    std::vector<Record> records;
    std::uint64_t thread = 0;  ///< Its number for VPI, never used again.
    bool noted = false;        ///< The records are complete.
    bool begun = false;        ///< It has executed, or waits at its triggers.
};
// The numbers that count forks over a whole run stay 64 bits (#36).
static_assert(sizeof(kernel::ChildBirth::order) == 8 && sizeof(kernel::ChildBirth::group) == 8);
static_assert(sizeof(Frame::TaskCall::children) == 8 && sizeof(Frame::SyncCall::children) == 8 &&
              sizeof(Frame::ScopeAct::children) == 8);

class Interpreter {
public:
    Interpreter(const sir::Design& d, kernel::Context& ctx, const RunOptions& options)
        : d_(d), context_(ctx), vpi_(ctx.vpi()), sched_(ctx.scheduler()), store_(ctx.store()),
          output_(ctx.output()), files_(ctx.files()), dump_(ctx.dump()),
          portDumps_(ctx.portDumps()), randomSeed_(ctx.randomSeed()), jobQueues_(ctx.jobQueues()),
          strings_(ctx.strings()), heap_(ctx.heap()), events_(ctx.managedEvents()),
          activations_(ctx.activations()), references_(ctx.activations()),
          counters_(ctx.counters()), strengths_(ctx.strengths()), stack_(ctx.stack()),
          options_(options), defaultInitRng_{options.seed} {
        ctx.setReportPrecision(d.timePrecision);
        const auto hasForeign = [](const auto& bodies) {
            for (const auto& body : bodies)
                for (const auto& block : body.blocks)
                    for (const auto& in : block.instrs)
                        if (in.op == Op::Syscall && !in.operands.empty() &&
                            in.operands[0].text == "$vpi.call")
                            return true;
            return false;
        };
        // SIR's validity is checked once, by sir::verifyDesign, before a run
        // (docs/notes/verified-design.md); what follows is what this run can do.
        // Reflected declarations are passive until a foreign observer is active.
        if (!vpi_.enabled() && (hasForeign(d.processes) || hasForeign(d.subroutines))) {
            loadError_ = "VPI SIR has no registered host";
            return;
        }
        const bool classes = sir::hasClassMetadata(d);
        if (classes) {
            if (options_.initValues != InitValuesMode::X) {
                loadError_ = "class SIR execution adapter: source initialization overrides are not "
                             "connected";
                return;
            }
            if (!sir::classExecutionShapeSupported(d)) {
                loadError_ =
                    "class SIR execution adapter: observation or formatting is not connected";
                return;
            }
        }
        // Sample defaults are installed before the first process can
        // initialize the heap lazily.
        if (classes || std::ranges::any_of(d_.sampledInputs, [&](const auto& input) {
                return sir::isContainer(d_.slot(input.source.slot).type);
            })) {
            auto plan = detail::HeapPlan::compile(heap_, d_, heap_.memoryResource(), &strings_);
            if (!plan) {
                if (plan.status.error == kernel::HeapError::ResourceLimit)
                    throw StorageFailure{kernel::ActivationError::ResourceLimit};
                loadError_ = classes ? "class SIR execution adapter: unsupported storage"
                                     : "unsupported sampled container storage";
                return;
            }
            heapPlan_.emplace(std::move(plan.value));
            heapReady_ = true;
        }
        // The shapes of the pattern layouts; the gate has already rejected
        // any layout with errors, so an error here is an internal one.
        auto patterns = sir::validatePatterns(d);
        if (!patterns.errors.empty()) loadError_ = "invalid pattern layout metadata";
        patternShapes_ = std::move(patterns.shapes);
        timeFormat_.unit = d.timePrecision;
        consts_.reserve(d.constants.size());
        constOff_.reserve(d.constants.size());
        for (const sir::Constant& c : d.constants) {
            constOff_.push_back(static_cast<std::uint32_t>(consts_.size()));
            if (c.type.kind == sir::TypeKind::String) {
                const auto handle = strings_.intern(c.bytes);
                consts_.push_back({handle, 0});
                if (handle) literalStrings_.push_back(handle);
                continue;
            }
            for (std::uint32_t k = 0; k < chunksOf(c.type); ++k) {
                const W4 value = constantChunk(c, k);
                consts_.push_back(options_.approximateTwoState && sir::isIntegral(c.type)
                                      ? kernel::to2(value)
                                      : value);
            }
        }
        std::ranges::sort(literalStrings_);
        literalStrings_.erase(std::unique(literalStrings_.begin(), literalStrings_.end()),
                              literalStrings_.end());
        // Bodies: processes first, then subroutines (bodyBlocks).
        const std::size_t bodies = d.processes.size() + d.subroutines.size();
        info_.resize(bodies);
        tempTypes_.resize(bodies);
        // The UDP tables, compiled once (VALUE_SEMANTICS.md 5.9).
        udpTables_.resize(d.types.size());
        for (std::size_t i = 0; i < d.types.size(); ++i) {
            const sir::TypeEntry& te = d.types[i];
            if (te.kind != sir::TypeEntryKind::Udp) continue;
            udpTables_[i].inputs = te.inputs;
            for (const sir::UdpRow& r : te.rows)
                udpTables_[i].rows.push_back(kernel::compileUdpRow(r.inputs, r.state, r.output));
        }
        // A value of more than 64 bits takes consecutive W4 chunks, the
        // least significant first, like a slot element (kernel/wide.h). The
        // frame variables come in order, one chunk each when narrow, and the
        // elements of the arrays after them.
        layouts_.reserve(bodies);
        bodyFrames_.reserve(bodies);
        startVars_.resize(bodies);
        for (std::uint32_t p = 0; p < bodies; ++p) {
            bodyFrames_.push_back(&sir::effectiveFrame(d_, bodyOwner(BodyId{p})));
            layouts_.emplace_back(bodyFrame(BodyId{p}));
        }
        // Plans remain at stable addresses until every descendant is gone.
        plans_.reserve(bodies);
        referenceShapes_.resize(bodies, sir::kNone);
        environmentNeeded_.resize(bodies, false);
        rootFourRows_.resize(bodies);
        for (std::uint32_t p = 0; p < bodies; ++p) {
            const BodyId body{p};
            if (isSubBody(body) && sir::readsWaiterFrame(subOf(body).kind)) {
                plans_.emplace_back();
                continue;
            }
            const auto& info =
                isSubBody(body) ? subOf(body).activation : processOf(body).activation;
            const auto& frame = bodyFrame(body);
            for (std::uint32_t row = 0; row < frame.size(); ++row)
                if ((isSubBody(body) || frame[row].defaultInit) &&
                    frame[row].home == sir::FrameHome::Scoped &&
                    frame[row].activationScope == info.root && sir::isFourState(frame[row].type))
                    rootFourRows_[p].push_back(sir::FrameVarId{row});
            auto plan = detail::ActivationPlan::compile(activations_, bodyFrame(body), info);
            if (!plan) throw StorageFailure{plan.error};
            plans_.push_back(std::move(plan.value));
            environmentNeeded_[p] = !info.scopes.empty() || !info.extents.empty() ||
                                    info.inheritCaptures ||
                                    std::ranges::any_of(bodyFrame(body), [](const auto& row) {
                                        return row.home != sir::FrameHome::Ordinary;
                                    });
            if (environmentNeeded_[p]) {
                const auto shape = references_.addShape(plans_.back());
                if (!shape) throw StorageFailure{shape.error};
                referenceShapes_[p] = shape.value;
            }
        }
        for (std::uint32_t p = 0; p < bodies; ++p) {
            const auto& blocks = bodyBlocks(BodyId{p});
            const std::uint32_t n = numTemps(BodyId{p});
            tempTypes_[p].resize(n);
            info_[p].resize(blocks.size());
            for (std::size_t b = 0; b < blocks.size(); ++b) {
                for (const sir::BlockParam& bp : blocks[b].params)
                    if (bp.temp.index() < n) tempTypes_[p][bp.temp.index()] = bp.type;
                for (const sir::Instr& in : blocks[b].instrs) {
                    if (in.result != sir::kNone && in.result.index() < n)
                        tempTypes_[p][in.result.index()] = in.type;
                    info_[p][b].push_back(decode(in, BodyId{p}));
                    // Each drive.delay keeps its own pending update
                    // (SIR_SPEC.md 5.4).
                    if (in.op == Op::DriveDelay || in.op == Op::DriveWholeDelay)
                        info_[p][b].back().driver = sched_.addDelayedDriver();
                }
            }
        }
        // P6 M6 step 3: the delayed writes of a gate written without a delay
        // take effect at once until its table is written (SIR_SPEC.md).
        for (std::uint32_t g = 0; g < d_.gateDelays.size(); ++g) {
            const auto& gate = d_.gateDelays[g];
            if (gate.delayed) continue;
            const auto body = bodyOfProcess(gate.process).index();
            const auto& blocks = bodyBlocks(BodyId{body});
            for (std::size_t b = 0; b < blocks.size(); ++b)
                for (std::size_t k = 0; k < blocks[b].instrs.size(); ++k) {
                    const auto op = blocks[b].instrs[k].op;
                    if (op == Op::DriveDelay || op == Op::StrengthDriveDelay ||
                        op == Op::StrengthEdgeDelay)
                        info_[body][b][k].gate = g;
                }
        }
        // The temps of a body, one chunk each when narrow.
        tempOff_.resize(bodies);
        tempTotal_.assign(bodies, 0);
        eventTempOff_.resize(bodies);
        eventParameters_.resize(bodies);
        valueTempRoots_.resize(bodies);
        bodyCollects_.resize(bodies, false);
        for (std::uint32_t p = 0; p < bodies; ++p) {
            std::uint32_t at = 0;
            tempOff_[p].resize(tempTypes_[p].size());
            for (std::size_t t = 0; t < tempTypes_[p].size(); ++t) {
                tempOff_[p][t] = at;
                if (tempTypes_[p][t].kind == sir::TypeKind::Event) eventTempOff_[p].push_back(at);
                const auto type = tempTypes_[p][t];
                using RootKind = detail::ValueTemporaries::Kind;
                if (sir::isContainer(type))
                    valueTempRoots_[p].push_back({at, RootKind::Container});
                else if (type.kind == sir::TypeKind::Ref)
                    valueTempRoots_[p].push_back({at, RootKind::Reference});
                else if (type.kind == sir::TypeKind::String)
                    valueTempRoots_[p].push_back({at, RootKind::String});
                else if (sir::isClass(type))
                    valueTempRoots_[p].push_back({at, RootKind::Object});
                hasStrings_ = hasStrings_ || type.kind == sir::TypeKind::String;
                const auto words = chunksOf(tempTypes_[p][t]);
                if (words > UINT32_MAX - at) throw std::length_error("temporary word capacity");
                at += words;
            }
            tempTotal_[p] = at;
            const BodyId body{p};
            bodyCollects_[p] = !valueTempRoots_[p].empty();
            for (const auto& field : bodyFrame(body)) {
                hasStrings_ = hasStrings_ || field.type.kind == sir::TypeKind::String;
                bodyCollects_[p] = bodyCollects_[p] || sir::isContainer(field.type) ||
                                   field.type.kind == sir::TypeKind::Ref ||
                                   field.type.kind == sir::TypeKind::String ||
                                   sir::isClass(field.type);
            }
            if (isSubBody(body)) {
                const auto& params = subOf(body).params;
                for (std::size_t i = 0; i < params.size(); ++i)
                    if (params[i].type.kind == sir::TypeKind::Event &&
                        !sir::isRefParam(params[i])) {
                        if (i > UINT32_MAX) throw std::length_error("event parameter capacity");
                        eventParameters_[p].push_back(static_cast<std::uint32_t>(i));
                    }
            }
        }
        // After every temp has its type, which a later block may give.
        for (std::uint32_t p = 0; p < bodies; ++p) {
            const auto& blocks = bodyBlocks(BodyId{p});
            for (std::size_t b = 0; b < blocks.size(); ++b) {
                for (std::size_t k = 0; k < blocks[b].instrs.size(); ++k) {
                    const sir::Instr& in = blocks[b].instrs[k];
                    if (info_[p][b][k].task == SysTask::CoverageNew) {
                        const auto sub = isSubBody(BodyId{p});
                        coverageSites_.emplace(
                            &in, CoverageConstructor{{sub ? 1U : 0U, sub ? p - processCount() : p,
                                                      static_cast<std::uint32_t>(b),
                                                      static_cast<std::uint32_t>(k)}});
                    }
                    if (in.op == Op::ObjectNew || in.op == Op::ObjectBaseInit) {
                        info_[p][b][k].construct =
                            static_cast<std::uint32_t>(constructions_.size());
                        constructions_.push_back(constructionOf(BodyId{p}, in));
                    }
                    if (!in.operands.empty())
                        info_[p][b][k].firstType = typeIn(BodyId{p}, in.operands[0]);
                    info_[p][b][k].integralOnly =
                        (sir::isIntegral(in.type) || in.type.kind == sir::TypeKind::Void) &&
                        std::ranges::all_of(in.operands, [&](const Operand& o) {
                            return sir::isIntegral(typeIn(BodyId{p}, o));
                        });
                    info_[p][b][k].wide = wideHandles(in.op) && isWide(BodyId{p}, in);
                    if (in.op == Op::Call || in.op == Op::CallTask) bodyCollects_[p] = true;
                }
            }
        }
        for (const auto& value : d_.constants)
            hasStrings_ = hasStrings_ || value.type.kind == sir::TypeKind::String;
        for (const auto& slot : d_.slots)
            hasStrings_ = hasStrings_ || slot.type.kind == sir::TypeKind::String;
        for (const auto& type : d_.types)
            hasStrings_ = hasStrings_ || type.value.kind == sir::TypeKind::String ||
                          std::ranges::any_of(type.keyParts, [](sir::Type field) {
                              return field.kind == sir::TypeKind::String;
                          });
        // A numeric-only producer may allocate through synchronous observers.
        // Its next branch must check pressure after callback publication ends.
        for (const auto& type : d_.classes)
            for (const auto& field : type.fields)
                hasStrings_ = hasStrings_ || field.type.kind == sir::TypeKind::String;
        if (hasStrings_ || !d_.classes.empty() ||
            std::any_of(d_.types.begin(), d_.types.end(), [](const auto& type) {
                return type.kind == sir::TypeEntryKind::DynArray ||
                       type.kind == sir::TypeEntryKind::Queue ||
                       type.kind == sir::TypeEntryKind::Assoc;
            }))
            std::fill(bodyCollects_.begin(), bodyCollects_.end(), true);
        if (!tempOff_.empty()) act_.offsets = tempOff_[0].data();
    }

    ~Interpreter() {
        for (const auto& property : propertyBindings_)
            if (property.id) sched_.removeProperty(*property.id);
        for (const auto handle : coverageWatches_)
            sched_.removeCoverageClock(handle);
        if (hooksInstalled_) {
            vpi_.detachBindings(this);
            dropHeapWaits();
            for (auto& f : frames_)
                disposeMixed(f);
            for (std::uint32_t i = 0; i < varSets_.size(); ++i)
                if (varSets_[i].live) finishValues(VarsId{i});
            sched_.setSafePointHook(oldSafePoint_);
            sched_.setPulseHook(oldPulse_);
            sched_.setIslandStateHook(oldIsland_);
        }
        if (siteBinding_.bound_generation) {
            store_.watchVariableSites(nullptr);
            counters_.watchVariableSites(nullptr);
        }
        sched_.detachModulePathEvaluator(this);
        sched_.detachSampleConditions(this);
        sched_.detachTimingChecks(this);
    }

    RunResult run() {
        auto prepared = initialize();
        if (!initialized_) return prepared;
        sched_.run();
        return finalize();
    }

    bool initialized() const { return initialized_; }

    /// The words of one element of an integral slot in kernel order, or 0.
    std::size_t integralWords(sir::SlotId slot) const {
        if (!initialized_ || slot.index() >= kernelSlots_.size() ||
            !sir::isIntegral(d_.slot(slot).type))
            return 0;
        return store_.layout(kernelSlot(slot)).elemWords;
    }

    std::optional<kernel::SlotId> integralSlot(sir::SlotId slot, std::uint32_t element,
                                               std::size_t words) const {
        if (!initialized_ || slot.index() >= kernelSlots_.size() ||
            !sir::isIntegral(d_.slot(slot).type))
            return {};
        const auto id = kernelSlot(slot);
        const auto& layout = store_.layout(id);
        if (element >= layout.elements || words != layout.elemWords) return {};
        return id;
    }

    RunResult initialize() {
        context_.coverage().resetCode(d_.codePoints.size());
        for (std::size_t i = 0; i < d_.codePoints.size(); ++i)
            // Only line and branch probes address counters directly.
            if (!d_.codePoints[i].reason.empty() || d_.codePoints[i].kind == "toggle" ||
                d_.codePoints[i].kind == "expression")
                context_.coverage().markUnmeasured(i);
        for (const auto& binding : d_.codeAssertions)
            sched_.countAssertion(binding.site, binding.first);
        for (const auto& binding : d_.codeExpressions) {
            std::vector<kernel::Coverage::ExpressionTerm> terms;
            terms.reserve(binding.terms.size());
            for (const auto& term : binding.terms)
                terms.push_back({term.constant, term.fourState, term.maySkip});
            if (!context_.coverage().bindExpression(binding.shape, terms, binding.first))
                return {kernel::EndReason::Internal, "invalid expression coverage binding"};
            expressionWords_.resize(std::max(expressionWords_.size(), (terms.size() + 31) / 32));
        }
        if (!loadError_.empty()) return {kernel::EndReason::Internal, loadError_};
        if (!options_.tierCounts.empty() && options_.tierCounts.size() != d_.processes.size())
            return {kernel::EndReason::Internal,
                    "tier report size does not match the process table"};
        stack_ = kernel::StackRange::ofThisThread();
        if (store_.size() != 0) return {kernel::EndReason::Internal, "the store is not empty"};
        store_.setApproximateTwoState(options_.approximateTwoState);
        oldSafePoint_ = sched_.setSafePointHook({});
        oldPulse_ = sched_.setPulseHook({});
        oldIsland_ = sched_.setIslandStateHook({});
        hooksInstalled_ = true;
        if (hasStrings_ || heapReady_) sched_.setSafePointHook({&collectSafePoint, this});
        if (options_.reportPulses) sched_.setPulseHook({&capturePulse, this});
        kernelSlots_.clear();
        for (const sir::Slot& s : d_.slots) {
            if (s.viewOf != sir::kNone) {
                kernelSlots_.push_back(kernelSlots_[s.viewOf.index()]);
                continue;
            }
            const sir::Domain dom = sir::domainOf(s.type);
            kernelSlots_.push_back(store_.add(
                kernelDomain(dom), s.type.width, static_cast<std::uint32_t>(sir::elementCount(s)),
                dom == sir::Domain::Four ? kernelInit(sir::initialValue(s.kind))
                                         : kernel::Init::Zero));
            if (heapSlots_.size() <= kernelSlots_.back().index())
                heapSlots_.resize(kernelSlots_.back().index() + 1, false);
            heapSlots_[kernelSlots_.back().index()] = sir::isContainer(s.type);
            if (stringKernelSlots_.size() <= kernelSlots_.back().index())
                stringKernelSlots_.resize(kernelSlots_.back().index() + 1, false);
            stringKernelSlots_[kernelSlots_.back().index()] = s.type.kind == sir::TypeKind::String;
            if (objectKernelSlots_.size() <= kernelSlots_.back().index())
                objectKernelSlots_.resize(kernelSlots_.back().index() + 1, false);
            objectKernelSlots_[kernelSlots_.back().index()] = sir::isClass(s.type);
            if (sir::isClass(s.type)) objectSlots_.push_back(kernelSlots_.back());
            if (s.type.kind == sir::TypeKind::String) stringSlots_.push_back(kernelSlots_.back());
            if (s.type.kind == sir::TypeKind::Event) eventSlots_.push_back(kernelSlots_.back());
            if (sir::isContainer(s.type)) rootSlots_.push_back(kernelSlots_.back());
        }
        for (const auto& binding : d_.codeToggles)
            context_.coverage().bindToggle(store_, kernelSlot(binding.slot), binding.first);
        for (const auto& binding : d_.codeFsms) {
            std::vector<std::vector<std::uint64_t>> states;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> arcs;
            states.reserve(binding.states.size());
            arcs.reserve(binding.arcs.size());
            for (const auto id : binding.states)
                states.push_back(d_.constant(id).aWords);
            for (const auto& arc : binding.arcs)
                arcs.emplace_back(arc.from, arc.to);
            std::vector<kernel::FsmPart> parts;
            for (const auto& part : sir::fsmParts(d_, binding))
                parts.push_back({kernelSlot(part.slot), part.offset, part.width});
            context_.coverage().bindFsm(store_, std::move(parts), binding.first, std::move(states),
                                        std::move(arcs), binding.other, binding.unknown);
        }
        if (std::ranges::any_of(options_.islands, [](const auto& member) {
                return member.component != UINT32_MAX;
            })) {
            for (std::uint32_t i = 0; i < d_.slots.size(); ++i)
                sched_.nameIterationSlot(kernelSlot(sir::SlotId{i}), d_.slots[i].name);
        }
        if (sched_.tracingRace()) {
            for (std::uint32_t i = 0; i < d_.slots.size(); ++i)
                if (d_.slots[i].flags & sir::kObservable)
                    sched_.watchRaceSlot(kernelSlot(sir::SlotId{i}), i);
        }
        if (options_.approximateTwoState)
            sched_.setIslandStateHook(
                {[](void*, std::uint32_t) noexcept { return true; }, nullptr});
        else if (!options_.knownIslands.empty() && !vpi_.enabled()) {
            prepareKnownIslands();
            sched_.setIslandStateHook({&selectKnownIsland, this});
        }
        if (options_.tierCheck) {
            nativeBudgets_.resize(d_.processes.size());
            for (const auto id : options_.checkpointBodies)
                nativeBudgets_.at(id.index()).checkBranches = true;
            const auto budgetFor = [&](sir::ProcessId id) {
                auto& budget = nativeBudgets_[id.index()];
                for (const auto& block : d_.process(id).blocks)
                    for (const auto& in : block.instrs) {
                        ++budget.accesses;
                        if (in.operands.empty() || in.operands.front().kind != Operand::Kind::Slot)
                            continue;
                        const auto id = kernelSlot(in.operands.front().asSlot());
                        const std::size_t n = store_.layout(id).elemWords;
                        if (n > SIZE_MAX - budget.words) throw std::length_error("native overlay");
                        budget.words += n;
                        budget.widest = std::max(budget.widest, n);
                    }
            };
            for (const auto& member : options_.islands)
                if (member.native) budgetFor(member.process);
            for (std::uint32_t p = 0;
                 p < std::min(options_.combinationalBodies.size(), d_.processes.size()); ++p)
                if (options_.combinationalBodies[p]) budgetFor(sir::ProcessId{p});
            for (std::uint32_t p = 0; p < options_.waitingCallers.size(); ++p)
                if (options_.waitingCallers[p]) budgetFor(sir::ProcessId{p});
        }
        sharedSteps_.resize(std::min(options_.sharedBodies.size(), d_.processes.size()));
        for (std::uint32_t p = 0; p < sharedSteps_.size(); ++p)
            for (const auto& block : d_.process(sir::ProcessId{p}).blocks)
                for (const auto& in : block.instrs)
                    sharedSteps_[p] += in.op == Op::Call ? kFunctionSteps : 1;
        ownWaitSites_.resize(std::min(options_.waitingCallers.size(), d_.processes.size()));
        for (std::uint32_t p = 0; p < ownWaitSites_.size(); ++p) {
            if (!options_.waitingCallers[p]) continue;
            const auto& blocks = d_.process(sir::ProcessId{p}).blocks;
            ownWaitSites_[p].assign(blocks.size(), nullptr);
            for (const auto& block : blocks) {
                const auto& end = block.instrs.back();
                if (end.op != Op::WaitDelay && end.op != Op::WaitEvent) continue;
                if (auto& site = ownWaitSites_[p][end.operands.back().id]; !site) site = &end;
            }
        }
        compileTriggerWaits();
        compileScalarBlocks();
        // The bits a driver drives are x until it first writes them
        // (VALUE_SEMANTICS.md 5.3, SIR_SPEC.md 3.5).
        if (!options_.approximateTwoState)
            for (const sir::SlotRange& r : sir::unknownAtStart(d_)) {
                const kernel::SlotLayout& l = store_.layout(kernelSlot(r.slot));
                const std::uint32_t lsb = r.width == 0 ? 0 : r.lsb;
                const std::uint32_t width = r.width == 0 ? l.width : r.width;
                const std::uint32_t n = r.numElems == 0 ? l.elements : r.numElems;
                for (std::uint32_t e = r.firstElem; e < r.firstElem + n; ++e) {
                    std::uint64_t* p = store_.element(kernelSlot(r.slot), e);
                    for (std::uint32_t done = 0; done < width;) {
                        const unsigned k = width - done < 64 ? width - done : 64U;
                        kernel::writeField(p, 2, lsb + done, k, kernel::mask(k));
                        kernel::writeField(p + 1, 2, lsb + done, k, kernel::mask(k));
                        done += k;
                    }
                }
            }
        if (options_.initValues != InitValuesMode::X) {
            for (std::uint32_t i = 0; i < d_.slots.size(); ++i) {
                const auto& slot = d_.slots[i];
                if (!slot.defaultInit || slot.kind != sir::SlotKind::Var ||
                    !sir::isFourState(slot.type) || slot.viewOf != sir::kNone ||
                    slot.driverOf != sir::kNone)
                    continue;
                for (std::uint64_t e = 0; e < sir::elementCount(slot); ++e) {
                    auto* words =
                        store_.element(kernelSlot(sir::SlotId{i}), static_cast<std::uint32_t>(e));
                    for (std::uint32_t k = 0; k < chunksOf(slot.type); ++k) {
                        const auto width = std::min(64U, slot.type.width - 64U * k);
                        const auto word = std::size_t{k} * 2;
                        words[word] = sourceInitialBits() & kernel::mask(width);
                        words[word + 1] = 0;
                    }
                }
            }
        }
        // Before any write starts the scheduler: the strength network's
        // first publication, or a VPI callback at the end of compilation.
        if (!initializeTimingChecks())
            return {kernel::EndReason::Internal, "timing-check registration failed"};
        // O14's solve at the start of the run (P6 M6 step 2b).
        if (const auto failure = sched_.startNegativeTiming();
            failure.error != kernel::NegativeTimingError::None) {
            if (failure.error == kernel::NegativeTimingError::OutOfMemory)
                return {kernel::EndReason::Internal, "out of memory"};
            const auto& check = d_.timingChecks[failure.check];
            context_.report(KIRIMA_REPORT_RUNTIME, 0,
                            reportSite(check.loc, d_.instance(check.instance).scopeName),
                            "unsupported: " +
                                std::string(kernel::negativeTimingErrorText(failure.error)));
            return {kernel::EndReason::Error, {}};
        }
        negativeTimingStarted_ = true;
        {
            // The sites of the assertion control tasks (SIR_SPEC.md 5.12).
            std::vector<kernel::AssertionSite> sites;
            sites.reserve(d_.assertionSites.size());
            for (const auto& s : d_.assertionSites)
                sites.push_back({s.type, s.directive, s.scope});
            std::vector<kernel::AssertionScope> scopes;
            scopes.reserve(d_.dumpScopes.size());
            for (const auto& s : d_.dumpScopes)
                scopes.push_back({s.parent, s.kind == sir::DumpScopeKind::Module});
            sched_.setAssertionSites(std::move(sites), std::move(scopes));
        }
        if (vpi_.enabled()) {
            if (!prepareVpi() || !vpi_.endCompile())
                return {kernel::EndReason::Error, vpi_.error()};
            if (options_.vpiCompileOnly) return {kernel::EndReason::Quiescent, {}};
            vpi_.beginRuntime();
        }
        if (!initializeStrengthNetwork())
            return {sched_.reason(), "strength network registration failed"};
        // Every element of an event slot holds its own event from the
        // start; the handle is the event's number plus 1, 0 being null
        // (SIR_SPEC.md 3.2.1).
        for (std::uint32_t i = 0; i < d_.slots.size(); ++i) {
            const sir::SlotId s{i};
            if (d_.slot(s).type.kind != sir::TypeKind::Event) continue;
            const auto n = static_cast<std::uint32_t>(sir::elementCount(d_.slot(s)));
            for (std::uint32_t e = 0; e < n; ++e)
                *store_.element(kernelSlot(s), e) = kernel::eventHandle(sched_.addEvent());
        }
        // The nets VPI may write through held storage (VPI_SPEC.md, held
        // net-write amendment).
        if (d_.foreignReflection)
            for (std::uint32_t i = 0; i < d_.slots.size(); ++i)
                if (sir::isHeldNetWriteSlot(d_, sir::SlotId{i}))
                    sched_.noteHeldNet(kernelSlot(sir::physicalSlot(d_, sir::SlotId{i})));
        // The slots assign and force may hold (SCHEDULER_SPEC.md 14.4). A
        // net, or a variable that a continuous assignment drives, gets its
        // drivers' value back when released; what a function the assignment
        // calls writes is not driven (14.3, SIR_SPEC.md 3.4).
        // Each part counts on its own: an element or a member that no
        // assignment drives keeps its value (6.5). A force from VPI may come
        // to any variable, so the kernel is told of every driven part.
        std::vector<bool> variable(d_.slots.size(), false);
        for (std::uint32_t i = 0; i < d_.slots.size(); ++i)
            if (d_.slots[i].kind == sir::SlotKind::Var)
                variable[sir::physicalSlot(d_, sir::SlotId{i}).index()] = true;
        for (const sir::Process& proc : d_.processes)
            for (const sir::SlotRange& w : proc.drives)
                if (variable[sir::physicalSlot(d_, w.slot).index()])
                    sched_.noteDriven(
                        {kernelSlot(w.slot), w.firstElem, w.numElems, w.lsb, w.width});
        for (std::uint32_t i = 0; i < d_.slots.size(); ++i)
            if ((d_.slots[i].flags & sir::kForceTarget) != 0)
                sched_.markHeld(kernelSlot(sir::SlotId{i}), d_.slots[i].kind != sir::SlotKind::Var,
                                false, sir::isStrengthNet(d_, sir::SlotId{i}));
        const auto clockingEventId = [&](sir::SlotId slot) {
            return kernel::EventId{
                static_cast<std::uint32_t>(*store_.element(kernelSlot(slot), 0) - 1)};
        };
        for (const auto& input : d_.sampledInputs) {
            const auto& src = input.source;
            std::optional<kernel::SampleHistory> history;
            if (const auto& binding = input.clock; binding.has_value()) {
                history.emplace();
                history->previous = kernelSlot(binding->previous);
                for (const auto slot : binding->earlier)
                    history->earlier.push_back(kernelSlot(slot));
                const auto bind = [&](const auto& term, auto& target) {
                    const auto& r = term.range;
                    if (d_.slot(r.slot).type.kind == sir::TypeKind::Event)
                        target.clock = clockingEventId(r.slot);
                    else
                        target.clock = kernel::WaitItem{
                            {kernelSlot(r.slot), r.firstElem, r.numElems, r.lsb, r.width},
                            static_cast<kernel::Edge>(term.edge)};
                    for (const auto guard : term.guards)
                        target.conditions.push_back(guard.index());
                };
                history->evaluator = {&evalStaticCondition, this,
                                      static_cast<std::uint32_t>(d_.subroutines.size())};
                bind(*binding, *history);
                for (const auto& term : binding->alternatives)
                    bind(term, history->alternatives.emplace_back());
            }
            const auto& source = d_.slot(src.slot);
            std::vector<std::uint64_t> words;
            const auto count = sir::elementCount(source);
            if (sir::isContainer(source.type)) {
                std::vector<W4> initial;
                for (const auto id : input.elementInitials) {
                    const auto offset = constOff_[id.index()];
                    for (std::size_t j = 0; j < d_.constant(id).aWords.size(); ++j)
                        initial.push_back(consts_[offset + j]);
                }
                const auto value =
                    heap_.fromValues(heapPlan().containers()[source.type.detail.index()], initial);
                if (!value)
                    return {value.status.error == kernel::HeapError::ResourceLimit
                                ? kernel::EndReason::ResourceLimit
                                : kernel::EndReason::Internal,
                            "sampled container initialization failed"};
                words.push_back(value.value.bits);
            } else {
                for (std::size_t element = 0; element < count; ++element) {
                    const auto id = input.elementInitials.empty() ? input.initial
                                                                  : input.elementInitials[element];
                    const auto& initial = d_.constant(id);
                    for (std::size_t i = 0; i < initial.aWords.size(); ++i) {
                        const auto value = consts_[constOff_[id.index()] + i];
                        words.push_back(value.a);
                        if (sir::isFourState(initial.type)) words.push_back(value.b);
                    }
                }
            }
            if (sched_.addSampledInput({kernelSlot(src.slot), src.firstElem, src.lsb, src.width},
                                       kernelSlot(input.current), words, history,
                                       !source.dims.empty(), sir::isContainer(source.type)) !=
                kernel::ClockingError::None)
                return {sched_.ending() ? sched_.reason() : kernel::EndReason::Internal,
                        "sampled input registration failed"};
        }
        // Static initializers first, in process order, run on the spot
        // rather than scheduled (SIR_SPEC.md 7.1, SCHEDULER_SPEC.md 6.1).
        // Each is a process of the kernel, with a pending queue whose
        // reports are settled in the Observed region of time 0 (15.3). A
        // run-time error of the design ends the run with the reason error,
        // after which no other process runs but final does (16.2).
        std::uint64_t initSteps = 0;
        // The generators of $urandom (SYSTEM_TASKS.md 13.2): one for each
        // instance and package, every one from the seed (18.14.1); the
        // procedures take theirs from it in order, before any static
        // initializer.
        initRngs_.assign(d_.instances.size(), {kernel::initialState(options_.seed)});
        std::vector<sir::ProcessPolicy> policy;
        policy.reserve(d_.processes.size());
        for (const auto& process : d_.processes)
            policy.push_back(sir::processPolicy(d_, process, options_.approximateTwoState));
        std::vector<kernel::Rng> procRngs(d_.processes.size());
        for (std::uint32_t p = 0; p < d_.processes.size(); ++p)
            if (policy[p].procedureRng)
                procRngs[p] = initRngs_[d_.processes[p].instance.index()].child();
        // The processes of $strobe and $monitor first: an initializer's
        // function may call them, and they wait on nothing until then.
        overrides_.assign(d_.processes.size(), nullptr);
        for (std::uint32_t p = 0; p < d_.processes.size(); ++p) {
            if (d_.processes[p].kind != sir::ProcessKind::Postponed) continue;
            Frame& f = newFrame(sir::ProcessId{p});
            f.kernelId = sched_.addProcess(&resume, &f, kernel::Group::Active);
            if (sched_.tracingRace()) sched_.nameRaceProcess(f.kernelId, p);
            overrides_[p] = &f;
        }
        for (std::uint32_t p = 0; p < d_.processes.size() && !sched_.ending(); ++p) {
            if (d_.processes[p].kind != sir::ProcessKind::StaticInit) continue;
            Frame& f = newFrame(sir::ProcessId{p});
            f.kernelId = sched_.addProcess(&resume, &f, kernel::Group::Active);
            if (sched_.tracingRace()) sched_.nameRaceProcess(f.kernelId, p);
            running_ = &f;
            const auto before = initSteps;
            if (f.tierCounts) ++f.tierCounts->vmEntries;
            const kernel::Status st = runProcess(f, initSteps);
            if (f.tierCounts) f.tierCounts->vmInstructions += initSteps - before;
            running_ = nullptr;
            if (st == kernel::Status::Error && sched_.reason() == kernel::EndReason::Internal)
                return {kernel::EndReason::Internal, sched_.error()};
            ended(f);
            sched_.ended(f.kernelId);
        }
        if (!d_.strengthNodes.empty()) sched_.settleStrengthStart();
        clockingOfEvent_.assign(d_.slots.size(), UINT32_MAX);
        for (const auto& block : d_.clockingBlocks) {
            clockingOfEvent_[block.event.index()] =
                static_cast<std::uint32_t>(&block - d_.clockingBlocks.data());
            std::vector<kernel::ClockingTrigger> triggers;
            const auto append = [&](const auto& term) {
                const auto& c = term.clock;
                kernel::WaitItem clock{
                    {kernelSlot(c.slot), c.firstElem, c.numElems, c.lsb, c.width},
                    static_cast<kernel::Edge>(term.edge)};
                std::optional<kernel::ClockingCondition> condition;
                if (term.condition != sir::kNone)
                    condition = kernel::ClockingCondition{
                        term.condition.index(),
                        {&evalStaticCondition, this,
                         static_cast<std::uint32_t>(d_.subroutines.size())}};
                triggers.push_back({clock, condition});
            };
            append(block);
            for (const auto& term : block.alternatives)
                append(term);
            std::vector<kernel::ClockingInput> inputs;
            for (const auto& in : block.inputs) {
                const auto& s = in.source;
                if (in.expression == sir::kNone) {
                    inputs.push_back({{kernelSlot(s.slot), s.firstElem, s.lsb, s.width},
                                      {kernelSlot(in.target)},
                                      in.skew});
                } else {
                    inputs.push_back({{kernel::kNone},
                                      {kernelSlot(in.target)},
                                      in.skew,
                                      kernel::ClockingExpression{
                                          &evalClockingInput, this, in.expression.index(),
                                          static_cast<std::uint32_t>(d_.subroutines.size())}});
                }
            }
            std::vector<kernel::ClockingOutput> outputs;
            for (const auto& out : block.outputs) {
                const auto& t = out.target;
                outputs.push_back({{kernelSlot(t.slot), t.firstElem, t.lsb, t.width}, out.skew});
            }
            const auto event = clockingEventId(block.event);
            if (sched_.addClockingBlock(triggers, event, inputs, outputs) !=
                kernel::ClockingError::None)
                return {sched_.ending() ? sched_.reason() : kernel::EndReason::Internal,
                        "clocking block registration failed"};
        }
        if (vpi_.enabled()) vpi_.start();
        std::vector<kernel::ProgramId> programs(d_.instances.size(), kernel::kNone);
        for (std::size_t i = 0; i < d_.instances.size(); ++i)
            if (d_.instances[i].kind == sir::InstanceKind::Program)
                programs[i] = sched_.addProgram();
        std::vector<kernel::ProcessId> conts;
        std::vector<kernel::ProcessId> alwayses;
        std::vector<kernel::ProcessId> initials;
        std::vector<kernel::ProcessId> combs;
        std::vector<Frame*> arms;
        std::vector<std::uint32_t> freeSets;
        std::size_t islandMember = 0;
        for (std::uint32_t p = 0; p < d_.processes.size(); ++p) {
            const sir::Process& proc = d_.processes[p];
            using Start = sir::ProcessStart;
            const auto start = policy[p].start;
            if (start == Start::Invalid)
                return {kernel::EndReason::Internal, "unknown process kind"};
            if (start == Start::Child || start == Start::Postponed || start == Start::StaticInit)
                continue;
            Frame& f = newFrame(sir::ProcessId{p});
            if (proc.kind == sir::ProcessKind::CombAt &&
                (start == Start::ArmNow || start == Start::Combinational) &&
                p < options_.combinationalBodies.size())
                f.ordinaryNative = options_.combinationalBodies[p];
            if (policy[p].procedureRng) {
                f.rng = procRngs[p];
                f.ownRng = true;
            }
            using Reg = sir::ProcessRegistration;
            const auto& blocks = scalarBlocks_[p];
            const bool direct = start == Start::Continuous &&
                                triggerWaits_[p].first != UINT32_MAX && scalarBodies_[p] &&
                                blocks.size() == 1 && blocks.front().back().op == ScalarOp::Ret;
            const auto* waiting = start == Start::Initial || start == Start::Always
                                      ? waitingCaller(f.process)
                                      : nullptr;
            const auto fn = start == Start::Final ? &resumeFinal
                            : waiting             ? &resumeBody<false, true>
                            : direct              ? &resumeBody<true>
                                                  : &resume;
            switch (policy[p].registration) {
                case Reg::ProgramInitial:
                    f.kernelId = sched_.addProgramInitial(fn, &f, programs[proc.instance.index()]);
                    break;
                case Reg::NetResolver:
                    f.kernelId = sched_.addNetResolver(fn, &f);
                    if (f.kernelId == kernel::kNone) return {sched_.reason(), {}};
                    break;
                case Reg::Active:
                    if (islandMember < options_.islands.size() &&
                        options_.islands[islandMember].process == sir::ProcessId{p}) {
                        const auto& member = options_.islands[islandMember++];
                        f.island = &member;
                        // P15 native members with immutable slot triggers need
                        // neither a fresh SIR lookup nor dynamic monitor setup.
                        if (member.native && !options_.tierCheck) {
                            f.nativeWait = triggerWaits_[p];
                            f.armBeforeBody = sir::sensitiveDuringExecution(proc.kind, false);
                        }
                        f.kernelId = sched_.addIslandMember(
                            fn, &f, member.island, member.level,
                            proc.kind == sir::ProcessKind::Ff ||
                                proc.kind == sir::ProcessKind::FfPlain,
                            proc.kind == sir::ProcessKind::Cont, member.component);
                    } else
                        f.kernelId = sched_.addProcess(fn, &f, kernel::Group::Active);
                    break;
                case Reg::Reactive:
                    f.kernelId = sched_.addProcess(fn, &f, kernel::Group::Reactive);
                    break;
            }
            if (proc.kind == sir::ProcessKind::Initial && !proc.blocks[0].instrs.empty() &&
                info_[p][0][0].task == SysTask::AssertProperty &&
                proc.blocks[0].instrs[0].op == Op::Syscall) {
                if (!bindProperty(f, proc.blocks[0].instrs[0]))
                    return {kernel::EndReason::Internal, "concurrent property registration failed"};
                continue;
            }
            if (proc.kind == sir::ProcessKind::Initial && !proc.blocks[0].instrs.empty() &&
                info_[p][0][0].task == SysTask::CheckerFree &&
                proc.blocks[0].instrs[0].op == Op::Syscall) {
                freeSets.push_back(p);
                continue;
            }
            if (waiting) bindWaitingCaller(f, *waiting);
            if (!options_.islands.empty()) sched_.bindPreparedWait(f.kernelId, triggerWaits_[p]);
            if (f.ordinaryNative && p < options_.countedLoopSlots.size()) {
                const auto slot = options_.countedLoopSlots[p];
                if (slot != sir::kNone) sched_.bindCountedSlot(f.kernelId, kernelSlot(slot));
            }
            if (sched_.tracingRace()) sched_.nameRaceProcess(f.kernelId, p);
            switch (start) {
                case Start::Continuous: conts.push_back(f.kernelId); break;
                case Start::Always: alwayses.push_back(f.kernelId); break;
                case Start::Initial: initials.push_back(f.kernelId); break;
                case Start::Combinational: combs.push_back(f.kernelId); break;
                case Start::Final: finals_.push_back(f.kernelId); break;
                case Start::Override: overrides_[p] = &f; break;
                case Start::ArmNow: waitTriggers(f, proc); break;
                case Start::ArmAfterRegistration:
                case Start::RunEntryBeforeStart: arms.push_back(&f); break;
                case Start::Invalid:
                case Start::Child:
                case Start::Postponed:
                case Start::StaticInit: break;
            }
        }
        if (threadRows_)
            for (auto& f : frames_)
                if (!f.finished && !f.released && !isFinal(f) && !sched_.ending()) threadCreated(f);
        for (const auto p : freeSets)
            if (!bindFreeSet(d_.processes[p]))
                return {kernel::EndReason::Internal, "registration of free variables failed"};
        if (interpretsAll_)
            for (auto& f : frames_)
                interpretFrame(f);
        prepareCombGroup();
        prepareLevels();
        prepareViolations();
        prepareClockedRuns();
        if (!options_.tierCounts.empty()) sched_.enableFusedEvals();
        dump_.setup(dumpSetup());
        portDumps_.setup(dumpedPorts());
        // After the kernel's own counters, which the first process registers.
        cInstrs_ = counters_.add("vm.instrs");
        counters_.increment(cInstrs_, initSteps);
        // Expression triggers and diagnostic entry waits must be armed
        // before an initial can change their inputs. Every frame and
        // final is registered first, so an arming error still runs final.
        // General diagnostic entries contain only the wait; ff watches
        // use their trigger table and leave the body unexecuted.
        for (Frame* f : arms) {
            if (sched_.ending()) break;
            if (policy[f->process.index()].start == sir::ProcessStart::ArmAfterRegistration) {
                waitTriggers(*f, d_.process(f->process));
                continue;
            }
            const auto status = static_cast<kernel::Status>(resume(nullptr, f));
            if (status != kernel::Status::Waiting && !sched_.ending())
                fail(d_.process(f->process), "pre-start event wait did not suspend");
        }
        // Steps 4 to 7 of SCHEDULER_SPEC.md 6.1, in that order, however the
        // source orders the procedures. The networks of strengths are first
        // solved at the end of step 4, from what its processes drive.
        startThreads();
        startStatements();
        kernel::startTimeZero(
            conts, alwayses, initials, combs, [&](kernel::ProcessId k) { sched_.start(k); },
            [&] {
                if (!d_.strengthNodes.empty() &&
                    sched_.queueStrengthStart() != kernel::StrengthError::None)
                    sched_.resourceLimit();
            });
        bindVariableSites();
        if (options_.simThreads > 1) prepareParallel();
        initialized_ = true;
        return {};
    }

    RunResult finalize() {
        sweepCallbackOrigins();
        sched_.runFinal(finals_);
        for (const auto& f : frames_)
            if (f.island && f.tierCounts) f.tierCounts->fusedEvals += sched_.fusedEvals(f.kernelId);
        if (Frame* last = std::exchange(finalCaller_, nullptr)) finishProcessHandle(*last);
        if (vpi_.enabled()) vpi_.finish();
        const auto bounds = diagnostics_.counts(kernel::SourceCheck::Bounds);
        if (bounds.positions)
            output_.message("kirimasim: info: bounds check: " + std::to_string(bounds.occurrences) +
                            " invalid accesses at " + std::to_string(bounds.positions) +
                            " source positions");
        const auto conditions = diagnostics_.counts(kernel::SourceCheck::Condition);
        if (options_.condX == CondXMode::Warn && conditions.positions)
            output_.message(
                "kirimasim: info: condition X check: " + std::to_string(conditions.occurrences) +
                " evaluations at " + std::to_string(conditions.positions) + " source positions");
        dump_.finish(sched_);
        portDumps_.finish(sched_.time());
        return endResult();
    }
    /// The reason for the end and its error, without running the end.
    RunResult endResult() {
        const kernel::EndReason reason = sched_.reason();
        std::string error;
        if (reason == kernel::EndReason::Internal) {
            if (callbackError_ != nullptr)
                error = callbackError_;
            else
                error = sched_.error();
        }
        return {reason, std::move(error)};
    }

    enum class FunctionEntry { Language, NbaCallback, DpiExport };
    struct NbaInvocation {
        Frame* origin;
        sir::SubroutineId body;
        const sir::Instr* site;
        std::vector<std::vector<W4>> arguments{};
    };
    struct NbaCallbacks {
        std::vector<NbaInvocation> guards, watches;
        static void release(void* raw) noexcept { delete static_cast<NbaCallbacks*>(raw); }
    };
    static void evalNbaValue(void* raw, std::uint64_t* out) noexcept {
        const auto& invocation = *static_cast<const NbaInvocation*>(raw);
        auto& vm = *invocation.origin->vm;
        CollectionHold callback{vm};
        std::uint64_t steps = 0;
        try {
            try {
                W4 ret{};
                std::vector<W4> wide;
                const auto result = vm.callWith(*invocation.origin, *invocation.site,
                                                invocation.body, invocation.arguments, steps, &ret,
                                                &wide, FunctionEntry::NbaCallback);
                if (result == Exit::Ret) {
                    const auto type = vm.d_.subroutine(invocation.body).returnType;
                    const auto words = packed(wide.empty() ? &ret : wide.data(), chunksOf(type),
                                              sir::isFourState(type));
                    std::copy(words.begin(), words.end(), out);
                }
            } catch (const StorageFailure& failure) {
                // Reporting a storage error can itself exhaust diagnostic memory.
                vm.frameStatus(failure.error);
            }
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        } catch (...) {
            // Keep even unexpected tier failures inside the callback boundary.
            // The run's final result materializes its diagnostic outside it.
            vm.callbackError_ = "unexpected exception in event-NBA callback";
            vm.sched_.requestEnd(kernel::EndReason::Internal, 1);
        }
        vm.counters_.increment(vm.cInstrs_, steps);
    }
    static void evalNbaWatch(kirima_context*, void* raw, std::uint64_t* out) noexcept {
        evalNbaValue(raw, out);
    }
    static int evalNbaGuard(kirima_context*, void* raw) noexcept {
        std::uint64_t value[2]{};
        evalNbaValue(raw, value);
        const auto& invocation = *static_cast<const NbaInvocation*>(raw);
        const auto type = invocation.origin->vm->d_.subroutine(invocation.body).returnType;
        return kernel::trueBit({value[0], sir::isFourState(type) ? value[1] : 0}) ? 1 : 0;
    }

    /// The monitor record of a wait.cond evaluates its guard (SCHEDULER_SPEC.md
    /// 9.5): 1 when true.
    static void evalCond(kirima_context* /*ctx*/, void* frame, std::uint64_t* out) {
        auto* f = static_cast<Frame*>(frame);
        Interpreter& vm = *f->vm;
        std::uint64_t steps = 0;
        try {
            out[0] = vm.guard(*f, f->cond, steps).value_or(false) ? 1U : 0U;
        } catch (const std::bad_alloc&) {
            out[0] = 0;
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            out[0] = 0;
            vm.sched_.outOfMemory();
        }
        vm.counters_.increment(vm.cInstrs_, steps);
    }

    /// An iff guard of an event-control item: nonzero when true.
    static int evalIff(kirima_context* /*ctx*/, void* iff) {
        const auto* g = static_cast<const Frame::Callback*>(iff);
        Interpreter& vm = *g->frame->vm;
        CollectionHold callback{vm};
        std::uint64_t steps = 0;
        bool on = false;
        try {
            on = vm.guard(*g->frame, g->body, steps).value_or(false);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        }
        vm.counters_.increment(vm.cInstrs_, steps);
        return on ? 1 : 0;
    }

    /// A watch's value, laid out like a slot element of its type.
    static void evalWatch(kirima_context* /*ctx*/, void* watch, std::uint64_t* out) {
        const auto* w = static_cast<const Frame::Callback*>(watch);
        Interpreter& vm = *w->frame->vm;
        CollectionHold callback{vm};
        std::uint64_t steps = 0;
        try {
            W4 ret{0, 0};
            if (vm.runWaiter(*w->frame, w->body, steps, ret)) {
                vm.copyEvaluatorResult(w->body, ret, out);
            }
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        }
        vm.counters_.increment(vm.cInstrs_, steps);
    }

    // The same slot representation for an event expression and a
    // clocking input, including full-width four-state return values.
    void copyEvaluatorResult(sir::SubroutineId body, W4 result, std::uint64_t* out) const {
        const auto type = d_.subroutine(body).returnType;
        const auto count = chunksOf(type);
        const auto* words = count > 1 ? retWide_.data() : &result;
        for (std::uint32_t i = 0; i < count; ++i) {
            *out++ = words[i].a;
            if (sir::isFourState(type)) *out++ = words[i].b;
        }
    }

    static bool evalClockingInput(void* raw, std::uint32_t id,
                                  std::span<std::uint64_t> out) noexcept {
        auto& vm = *static_cast<Interpreter*>(raw);
        const sir::SubroutineId body{id};
        const auto type = vm.d_.subroutine(body).returnType;
        if (out.size() != std::size_t{chunksOf(type)} * (sir::isFourState(type) ? 2 : 1))
            return false;
        W4 value{};
        if (!evalStaticCondition(raw, id, value)) return false;
        vm.copyEvaluatorResult(body, value, out.data());
        return true;
    }

    /// A timing check, history or clocking block can test a static condition
    /// outside a process. The scratch frame then names the first process
    /// for cancellation and diagnostics only (UNSPECIFIED_BEHAVIOR.md O8).
    static bool evalStaticCondition(void* raw, std::uint32_t id, W4& out) noexcept {
        auto& vm = *static_cast<Interpreter*>(raw);
        if (vm.running_ != nullptr) return evalModulePath(raw, id, out);
        if (vm.frames_.empty()) return false;
        CollectionHold callback{vm};
        Frame scratch;
        scratch.vm = &vm;
        scratch.process = vm.frames_.front().process;
        scratch.kernelId = vm.frames_.front().kernelId;
        std::uint64_t steps = 0;
        bool ok = false;
        const Act caller = vm.act_;
        try {
            ok = vm.runWaiter(scratch, sir::SubroutineId{id}, steps, out);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        } catch (...) {
            if (!vm.sched_.ending()) {
                vm.callbackError_ = "unexpected exception in static condition callback";
                vm.sched_.requestEnd(kernel::EndReason::Internal, 1);
            }
        }
        vm.act_ = caller;
        vm.counters_.increment(vm.cInstrs_, steps);
        return ok;
    }

    /// Evaluate verified static SIR without borrowing a user activation.
    static bool evalModulePath(void* raw, std::uint32_t id, W4& out) noexcept {
        auto& vm = *static_cast<Interpreter*>(raw);
        CollectionHold callback{vm};
        Frame scratch;
        scratch.vm = &vm;
        if (vm.running_ == nullptr) return false;
        // Use the current execution owner for cancellation and diagnostics,
        // with no access to its variables, call stack or activation.
        scratch.process = vm.running_->process;
        scratch.kernelId = vm.running_->kernelId;
        std::uint64_t steps = 0;
        bool ok = false;
        const Act caller = vm.act_;
        try {
            ok = vm.runWaiter(scratch, sir::SubroutineId{id}, steps, out);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        } catch (...) {
            if (!vm.sched_.ending()) {
                vm.callbackError_ = "unexpected exception in module-path condition callback";
                vm.sched_.requestEnd(kernel::EndReason::Internal, 1);
            }
        }
        vm.act_ = caller;
        vm.counters_.increment(vm.cInstrs_, steps);
        return ok;
    }

    /// A deferred assertion's call, confirmed (run) or dropped.
    static void deferredCall(kirima_context* /*ctx*/, void* frame, std::uint32_t token, int run) {
        auto* f = static_cast<Frame*>(frame);
        Interpreter& vm = *f->vm;
        try {
            Deferred d = std::move(vm.deferred_[token]);
            vm.deferred_[token] = {};
            vm.freeDeferred_.push_back(token);
            if (run != 0) {
                std::uint64_t steps = 0;
                vm.callWith(*f, *d.site, d.subroutine, d.args, steps);
                vm.counters_.increment(vm.cInstrs_, steps);
            }
            --f->reports;
            vm.tryRelease(*f);
        } catch (const StorageFailure& failure) {
            vm.frameStatus(failure.error);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        }
    }

    // All final procedures are calls from one process (9.2.3). Keep their SIR
    // bodies and local variables separate while the caller's identity and
    // generator travel to the next body in the scheduler's final sequence.
    static kirima_status resumeFinal(kirima_context* ctx, void* frame) {
        auto& next = *static_cast<Frame*>(frame);
        auto& vm = *next.vm;
        if (Frame* previous = std::exchange(vm.finalCaller_, &next)) {
            next.rng = previous->rng;
            next.processIdentity = std::exchange(previous->processIdentity, 0);
            next.processObject = previous->processObject;
            if (next.processIdentity != 0)
                vm.processBindings_.at(next.processIdentity).frame = &next;
        }
        return resume(ctx, frame);
    }

    static kirima_status resume(kirima_context* ctx, void* frame) {
        return resumeBody<false>(ctx, frame);
    }

    template <bool Continuous, bool Mixed = false>
    static kirima_status resumeBody(kirima_context* /*ctx*/, void* frame) {
        auto* f = static_cast<Frame*>(frame);
        Interpreter& vm = *f->vm;
        auto* counts = f->tierCounts;
        std::uint64_t* instructions = nullptr;
        std::uint64_t steps = 0;
        auto* previous = std::exchange(vm.running_, f);
        kernel::Status status = kernel::Status::Stop;
        try {
            vm.sweep();
            const auto interpret = [&]() {
                if constexpr (Continuous)
                    return vm.runContinuous(*f, steps);
                else
                    return vm.runProcess(*f, steps);
            };
            kirima_resume_fn native = f->ordinaryNative;
            if (f->island)
                native = vm.sched_.usingKnownIsland(f->island->island) && f->island->nativeKnown
                             ? f->island->nativeKnown
                             : f->island->native;
            if constexpr (Mixed) {
                status = vm.resumeMixed(*f, steps);
            } else if (native) {
                const auto site =
                    f->island && native != f->island->native ? nullptr : f->siteNative;
                if (vm.options_.tierCheck) {
                    // A synchronous observer can start another evaluation. Each active
                    // evaluation owns its snapshots until the native comparison finishes.
                    auto check = std::move(vm.idleNativeCheck_);
                    if (!check) check = std::make_unique<detail::NativeCheck>(vm.store_);
                    auto countedSlot = kernel::SlotId{kernel::kNone};
                    const auto p = f->process.index();
                    if (p < vm.options_.countedLoopSlots.size()) {
                        const auto slot = vm.options_.countedLoopSlots[p];
                        if (slot != sir::kNone) {
                            const auto candidate = vm.kernelSlot(slot);
                            if (vm.sched_.canPrepareCountedSlot(f->kernelId, candidate))
                                countedSlot = candidate;
                        }
                    }
                    check->reset(vm.nativeBudgets_[p], f->vars, countedSlot);
                    if (site)
                        check->setVariableSites(&vm.siteBinding_, vm.checkSiteMap_[p],
                                                vm.siteElements_.size());
                    else
                        check->setVariableSites(nullptr, {}, 0);
                    const bool leveled =
                        f->island && vm.levelCheck_ && vm.levelCheck_->covers(f->process);
                    std::vector<std::uint64_t> sampled;
                    if (leveled) sampled = vm.levelCheck_->sample(f->process);
                    {
                        struct Restore {
                            detail::NativeCheck*& active;
                            detail::NativeCheck* previous;
                            ~Restore() { active = previous; }
                        } restore{vm.nativeCheck_, vm.nativeCheck_};
                        vm.nativeCheck_ = check.get();
                        if (counts) {
                            ++counts->checkVmEntries;
                            instructions = &counts->checkVmInstructions;
                        }
                        status = interpret();
                    }
                    if (counts) ++counts->checkNativeCalls;
                    const auto generated = check->evaluate(native, f->kernelId.index(), site);
                    if (const auto mismatch = check->codeMismatch(p); !mismatch.empty())
                        vm.sched_.fail(mismatch);
                    else if (generated != KIRIMA_DONE &&
                             !(generated == KIRIMA_STOP && vm.sched_.ending()))
                        vm.sched_.fail("generated member did not return");
                    else if (!check->matchesFrame(f->vars) ||
                             ((!f->vars.empty() ||
                               vm.nativeBudgets_[f->process.index()].checkBranches) &&
                              !check->matchesBranches()))
                        vm.sched_.fail("tier-check frame or branch mismatch in process " +
                                       std::to_string(f->process.index()));
                    else {
                        auto slot = check->mismatch();
                        if (!slot && leveled && !vm.sched_.ending())
                            slot = vm.levelCheck_->mismatch(f->process, sampled, *check);
                        if (slot)
                            vm.sched_.fail(
                                (f->island
                                     ? "tier-check island=" + std::to_string(f->island->island)
                                     : std::string{"tier-check ordinary process"}) +
                                " member=" + std::to_string(f->process.index()) +
                                " time=" + std::to_string(vm.sched_.time()) +
                                " slot=" + std::to_string(*slot));
                    }
                    vm.idleNativeCheck_ = std::move(check);
                } else {
                    const bool early =
                        f->nativeWait.count
                            ? f->armBeforeBody
                            : sir::sensitiveDuringExecution(vm.d_.process(f->process).kind, false);
                    if (!early || vm.armNative(*f)) {
                        kirima_model_activation activation{kirima_get_kernel_api(),
                                                           f->kernelId.index(), 0, f->vars.data(),
                                                           nullptr};
                        if (counts) ++counts->nativeCalls;
                        auto* ctx = kernel::toC(vm.context_);
                        // The generated body checks ending immediately after
                        // its effect. Check the live result at the same point.
                        kirima_status result;
                        if (vm.sched_.parallelPending() && f->island &&
                            vm.sched_.commitParallel(f->kernelId, native))
                            result = vm.sched_.ending() ? KIRIMA_STOP : KIRIMA_DONE;
                        else if (site)
                            result = site(ctx, &activation, &vm.siteBinding_);
                        else
                            result = native(ctx, &activation);
                        if (result == KIRIMA_DONE && (early || vm.armNative(*f)))
                            status = kernel::Status::Waiting;
                        else if (result == KIRIMA_ERROR)
                            status = kernel::Status::Error;
                    }
                }
            } else {
                if (counts) {
                    ++counts->vmEntries;
                    instructions = &counts->vmInstructions;
                }
                status = interpret();
            }
            if (status == kernel::Status::Done || status == kernel::Status::Killed) vm.ended(*f);
        } catch (const StorageFailure& failure) {
            vm.frameStatus(failure.error);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        }
        vm.counters_.increment(vm.cInstrs_, steps);
        if (instructions) *instructions += steps;
        vm.running_ = previous;
        return static_cast<kirima_status>(status);
    }

private:
    const sir::Design& d_;
    kernel::Context& context_;
    struct CoverageConstructor {
        kernel::Coverage::Site site;
        /// The operands that the bins read, none for constant bins, and the
        /// definition for each set of their values.
        std::optional<std::vector<std::uint32_t>> reads{};
        std::map<std::vector<std::uint64_t>, kernel::Coverage::Type> types{};
    };
    std::map<const sir::Instr*, CoverageConstructor> coverageSites_;
    /// Where a construction has warned of bins that it laid out.
    std::set<std::array<std::uint32_t, 3>> coverageWarned_;
    std::optional<kernel::CoverageAccess> coverageAccess_;
    std::map<kernel::Coverage::Handle, kernel::ObjectPin> coverageOwners_;
    std::vector<kernel::Coverage::Handle> coverageWatches_;
    /// The instances that sample at the end of this time slot, by the
    /// Postponed process that takes the samples (type_option.strobe, 19.7.1).
    std::map<std::uint32_t, std::deque<kernel::Coverage::Handle>> coverageStrobes_;
    /// The constructor arguments of each instance: values, and references to
    /// static variables for ref formals (19.3).
    struct CoverageArgument {
        W4 value{};
        bool reference = false;
    };
    std::map<kernel::Coverage::Handle, std::vector<CoverageArgument>> coverageArguments_;
    struct PropertyRuntime {
        Frame* frame;
        const sir::Instr* descriptor;
        std::optional<std::uint32_t> id;
        std::uint32_t subroutines = 0;  ///< Guards and items, from operand 8.
        /// The slots of the local variables, their chunks, and the
        /// valuation they hold now.
        std::vector<kernel::SlotId> locals;
        std::vector<std::uint32_t> chunks;
        std::vector<std::uint64_t> loaded;
    };
    std::deque<PropertyRuntime> propertyBindings_;
    /// The property of each assertion site, null for a site of another kind.
    std::vector<const PropertyRuntime*> propertyOfSite_;
    detail::NativeCheck* nativeCheck_ = nullptr;
    std::unique_ptr<detail::NativeCheck> idleNativeCheck_;
    std::vector<detail::NativeCheck::Budget> nativeBudgets_;
    /// For each process with a generated body bound to its activation, the
    /// first wait that each continuation block follows (RUNTIME_ABI.md 4.3).
    std::vector<std::vector<const sir::Instr*>> ownWaitSites_;
    struct GuardWord {
        std::uint64_t offset;
        std::uint64_t mask;
    };
    struct Guard {
        std::vector<GuardWord> words;
        bool enabled = false;
    };
    std::vector<Guard> knownGuards_;

    static kirima_status evaluateComb(kirima_context* ctx, void* raw) {
        auto& f = *static_cast<Frame*>(raw);
        auto& vm = *f.vm;
        const auto& m = *f.island;
        const auto body =
            m.nativeKnown && vm.sched_.usingKnownIsland(m.island) ? m.nativeKnown : m.native;
        kirima_model_activation activation{kirima_get_kernel_api(), f.kernelId.index(), 0, nullptr,
                                           nullptr};
        if (f.tierCounts) ++f.tierCounts->nativeCalls;
        return body(ctx, &activation);
    }

    // Publish after frame creation, initial registration and counter setup. The
    // binding stays at a stable address until all resume callbacks have finished.
    kirima_site_binding_v1 siteBinding_{};
    std::vector<const std::uint64_t*> siteElements_;
    std::vector<std::vector<detail::NativeCheck::BoundSite>> checkSiteMap_;
    void bindVariableSites() {
        const auto* module = options_.variableModule;
        if (!module) return;
        auto* writes = sched_.variableSiteCounter();
        if (!writes) return;
        if (options_.tierCheck) checkSiteMap_.resize(d_.processes.size());
        siteElements_.reserve(module->site_count);
        for (const auto& site : std::span{module->sites, module->site_count}) {
            const auto slot = kernelSlot(sir::SlotId{site.sir_slot});
            const auto& layout = store_.layout(slot);
            const bool valid = site.domain == static_cast<unsigned>(layout.domain) &&
                               site.element_width == layout.width &&
                               site.element < layout.elements && sched_.eligibleVariableSite(slot);
            siteElements_.push_back(valid ? store_.element(slot, site.element) : nullptr);
            if (valid && options_.tierCheck)
                checkSiteMap_[site.process_row].push_back(
                    {siteElements_.size() - 1, slot, site.element});
        }
        const auto& base = module->prefix.base;
        std::vector<kirima_site_resume_v1> entries(d_.processes.size());
        for (std::uint32_t i = 0; i < base.body_count; ++i)
            entries[base.bodies[i].layout.row] = module->entries[i];
        for (auto& frame : frames_)
            frame.siteNative = entries[frame.process.index()];
        siteBinding_ = {1, 1, siteElements_.data(), writes};
        store_.watchVariableSites(&siteBinding_.generation);
        counters_.watchVariableSites(&siteBinding_.generation);
    }

    // Property predicates have already registered their sampled and disable
    // inputs. A property action can be transparent to this island only when
    // its statically named storage is disjoint from the intermediate slots.
    bool propertyRoutinesAllowFusion(const std::vector<bool>& intermediate) const {
        if (d_.subroutines.empty()) return true;
        std::vector<bool> seen(d_.subroutines.size());
        for (const auto& binding : propertyBindings_) {
            const auto& ops = binding.descriptor->operands;
            for (std::size_t i = 5; i < ops.size(); ++i) {
                const auto& ref = ops[i];
                if (ref.kind != Operand::Kind::Subroutine) continue;
                seen[ref.id] = true;
                if (i != 6 && i != 7) continue;
                for (const auto& block : d_.subroutines[ref.id].blocks) {
                    for (const auto& ins : block.instrs) {
                        // The implicit failure action reports a fixed message.
                        if (ins.op == Op::Syscall && !ins.operands.empty() &&
                            ins.operands.front().text == "$error" &&
                            ins.errorOrigin == sir::ErrorOrigin::DefaultAssertion &&
                            std::ranges::all_of(ins.operands, [](const auto& arg) {
                                return arg.kind == Operand::Kind::Text ||
                                       arg.kind == Operand::Kind::Name;
                            }))
                            continue;
                        if (ins.op != Op::Store && !sir::staticIntegralConditionOp(ins.op))
                            return false;
                        for (const auto& arg : ins.operands) {
                            if (arg.kind == Operand::Kind::Slot &&
                                intermediate[sir::physicalSlot(d_, arg.asSlot()).index()])
                                return false;
                        }
                    }
                }
            }
        }
        // Keep the existing restrictions for ordinary subroutines.
        return std::ranges::find(seen, false) == seen.end();
    }

    // A worker never enters the interpreter or a live ABI service. Initially
    // admit straight-line scalar evaluation ending in exactly one effect.
    // The ordinary resume path still owns the wait, tier counts and status.
    void prepareParallel() {
        if (options_.tierCheck || vpi_.enabled() || options_.waveGlitches || d_.foreignReflection ||
            !d_.foreignObjects.empty() || !d_.strengthNodes.empty() || !d_.modulePaths.empty() ||
            !d_.timingChecks.empty())
            return;
        using Member = kernel::Scheduler::IndependentMember;
        const auto eligible = [&](const Frame& f) -> std::optional<Member> {
            if (!f.island || !f.island->native || f.island->component != UINT32_MAX ||
                !triggerWaits_[f.process.index()].count)
                return std::nullopt;
            const auto& p = d_.process(f.process);
            const bool nba = p.kind == sir::ProcessKind::Ff || p.kind == sir::ProcessKind::FfPlain;
            if (!nba && p.kind != sir::ProcessKind::Comb && p.kind != sir::ProcessKind::CombAt &&
                p.kind != sir::ProcessKind::Cont)
                return std::nullopt;
            if (p.blocks.size() != 1 || p.writes.size() != 1 || !p.frame.empty() ||
                !p.implicitContainers.empty() || !p.strengthTriggers.empty() || p.numTemps > 256)
                return std::nullopt;
            const auto& code = p.blocks.front().instrs;
            if (code.size() < 2 || code.back().op != Op::Ret ||
                !kernel::stepsFit(0, code.size(), options_.maxSteps))
                return std::nullopt;
            const auto& effect = code[code.size() - 2];
            if (effect.op != (nba ? Op::Nba : Op::Store) ||
                effect.operands.front().asSlot() != p.writes.front().slot)
                return std::nullopt;
            const auto scalar = [&](sir::SlotId id) {
                const auto& slot = d_.slot(id);
                return slot.dims.empty() && sir::isIntegral(slot.type) && slot.type.width <= 64;
            };
            // At a variable write site the canonical ABI has the same
            // logical write count, including for an unchanged value.
            // Only the live thread rearms continuous assignments.
            const auto out = p.writes.front().slot;
            if (!scalar(out) || d_.slot(out).kind != sir::SlotKind::Var) return std::nullopt;
            Member member{f.kernelId,
                          kernelSlot(out),
                          {},
                          f.island->native,
                          f.island->nativeKnown,
                          nba,
                          static_cast<std::uint32_t>(code.size() - 1)};
            const auto addRead = [&](sir::SlotId slot) {
                if (!scalar(slot)) return false;
                const auto key = kernelSlot(slot);
                if (std::ranges::find(member.reads, key) == member.reads.end())
                    member.reads.push_back(key);
                return true;
            };
            for (const auto& t : f.island->triggers) {
                if (t.watch != sir::kNone || t.guard != sir::kNone || !addRead(t.range.slot))
                    return std::nullopt;
            }
            for (std::size_t i = 0; i < code.size() - 2; ++i) {
                const auto& in = code[i];
                if (in.result == sir::kNone || !sir::isIntegral(in.type) || in.type.width > 64 ||
                    !sir::staticIntegralConditionOp(in.op) || in.op == Op::CondX)
                    return std::nullopt;
                if (in.op == Op::Load) {
                    if (!addRead(in.operands.front().asSlot())) return std::nullopt;
                } else if (std::ranges::any_of(in.operands, [](const auto& arg) {
                               return arg.kind != Operand::Kind::Temp &&
                                      arg.kind != Operand::Kind::Const;
                           })) {
                    return std::nullopt;
                }
            }
            return member;
        };
        try {
            std::vector<Member> members;
            for (const auto& f : frames_)
                if (auto member = eligible(f)) members.push_back(std::move(*member));
            sched_.bindParallel(options_.simThreads, std::move(members), &readyForFusion, this);
        } catch (const std::bad_alloc&) {
            // Optional execution metadata. Nothing has been published.
            return;
        } catch (const std::length_error&) {
            return;
        }
    }

    void prepareClockedRuns() {
        if (vpi_.enabled() || d_.foreignReflection ||
            std::ranges::none_of(options_.islands, &IslandMember::native))
            return;
        // Only full, generated, fixed-trigger islands qualify. Every
        // effect before re-arming must be an immediate, sampled NBA or
        // a coverage hit. The kernel verifies actual queue adjacency.
        const auto eligible = [&](const IslandMember& row) {
            if (row.triggers.empty() || std::ranges::any_of(row.triggers, [](const auto& trigger) {
                    return trigger.guard != sir::kNone || trigger.watch != sir::kNone;
                }))
                return false;
            const auto& p = d_.process(row.process);
            if ((p.kind != sir::ProcessKind::Ff && p.kind != sir::ProcessKind::FfPlain) ||
                !p.frame.empty())
                return false;
            bool issues = false;
            for (const auto& block : p.blocks) {
                for (const auto& ins : block.instrs) {
                    if (ins.op == Op::Nba) {
                        const auto& slot = d_.slot(ins.operands.front().asSlot());
                        if (!sir::isIntegral(slot.type) || !slot.dims.empty() ||
                            slot.viewOf != sir::kNone || slot.kind != sir::SlotKind::Var)
                            return false;
                        issues = true;
                    } else if (ins.op != Op::CodeHit && ins.op != Op::CodeExpr &&
                               !sir::staticIntegralConditionOp(ins.op))
                        return false;
                }
            }
            return issues;
        };
        struct Candidate {
            std::size_t count = 0;
            bool valid = true;
        };
        std::vector<Candidate> candidates(options_.islands.size());
        for (const auto& row : options_.islands) {
            if (row.island >= candidates.size()) return;
            auto& candidate = candidates[row.island];
            if (!row.native || row.component != UINT32_MAX) candidate.valid = false;
            // A port connection can share the clock's island. Its own
            // evaluation stays on the queue and breaks any issuing run.
            if (d_.process(row.process).kind == sir::ProcessKind::Cont) continue;
            ++candidate.count;
            candidate.valid = candidate.valid && eligible(row);
        }
        std::vector<std::uint32_t> ids;
        for (std::uint32_t i = 0; i < candidates.size(); ++i)
            if (candidates[i].valid && candidates[i].count > 1) ids.push_back(i);
        sched_.bindClockedRuns(ids);
        if (!ids.empty()) prepareClockDomain();
    }

    static bool readyForFusion(void* host) {
        const auto& vm = *static_cast<Interpreter*>(host);
        return vm.later_.empty() && !vm.sched_.hasEndedProcessNotifications();
    }

    void prepareClockDomain() {
        const auto plan = sir::directClockDomain(d_);
        if (!plan || plan->clocked.size() + plan->fanout.size() != options_.islands.size()) return;
        std::vector<kernel::Scheduler::ClockMember> members;
        const auto bind = [&](const sir::ClockCopy& copy) {
            const auto frame = std::ranges::find(frames_, copy.process, &Frame::process);
            if (frame == frames_.end() || !frame->island || !frame->island->native ||
                frame->island->component != UINT32_MAX ||
                triggerWaits_[copy.process.index()].count != 1 ||
                kernelSlot(copy.output).index() != copy.output.index())
                return false;
            members.push_back({frame->kernelId, copy.process.index(), kernelSlot(copy.input),
                               kernelSlot(copy.output), copy.width});
            return true;
        };
        if (!std::ranges::all_of(plan->clocked, bind) || !std::ranges::all_of(plan->fanout, bind))
            return;
        // Each of these bodies is exactly load, assignment, return.
        const auto* entry =
            kernel::stepsFit(0, 3, options_.maxSteps) ? options_.clockDomain : nullptr;
        sched_.bindClockDomain(std::move(members), static_cast<std::uint32_t>(plan->clocked.size()),
                               plan->producer, entry, options_.tierCheck, &readyForFusion, this);
    }

    void prepareCombGroup() {
        const auto& rows = options_.islands;
        if (rows.size() < 2 || rows.size() > 64 || !rows.front().native || vpi_.enabled() ||
            options_.waveGlitches || d_.foreignReflection || !d_.foreignObjects.empty() ||
            !d_.strengthNodes.empty() || !d_.modulePaths.empty() || !d_.timingChecks.empty())
            return;
        std::vector<kernel::Scheduler::CombMember> members;
        std::vector<bool> internalRead(d_.slots.size());
        for (const auto& f : frames_) {
            const auto& proc = d_.process(f.process);
            if (!f.island) {
                if (proc.kind != sir::ProcessKind::Initial &&
                    proc.kind != sir::ProcessKind::StaticInit)
                    return;
                continue;
            }
            const auto& row = *f.island;
            if (row.component != UINT32_MAX || !row.native ||
                (proc.kind != sir::ProcessKind::Comb && proc.kind != sir::ProcessKind::CombAt) ||
                !proc.frame.empty() || proc.writes.size() != 1 ||
                !triggerWaits_[f.process.index()].count)
                return;
            const auto output = proc.writes.front().slot;
            const auto& slot = d_.slot(output);
            if (slot.kind != sir::SlotKind::Var || !slot.dims.empty() ||
                !sir::isIntegral(slot.type) || slot.type.width > 64)
                return;
            std::size_t writeSites = 0;
            for (const auto& block : proc.blocks) {
                for (const auto& in : block.instrs) {
                    if (in.op == Op::Store) {
                        ++writeSites;
                        if (in.operands.front().asSlot() != output) return;
                    } else if (in.op != Op::Load && in.op != Op::Br && in.op != Op::BrIf &&
                               in.op != Op::Ret && in.op != Op::CodeHit && in.op != Op::CodeExpr &&
                               (in.result == sir::kNone ||
                                std::ranges::any_of(in.operands, [](const auto& arg) {
                                    return arg.kind != Operand::Kind::Temp &&
                                           arg.kind != Operand::Kind::Const;
                                })))
                        return;
                }
            }
            for (const auto& t : row.triggers)
                internalRead[sir::physicalSlot(d_, t.range.slot).index()] = true;
            members.push_back({f.kernelId, kernelSlot(output),
                               options_.tierCheck ? nullptr : &evaluateComb, f.process.index(),
                               writeSites});
        }
        if (members.size() != rows.size()) return;
        // Keep intermediate values on the ordinary path whenever an outside
        // body names them, including a wait installed later in the simulation.
        std::vector<bool> intermediate(d_.slots.size());
        for (const auto& row : rows) {
            const auto slot = sir::physicalSlot(d_, d_.process(row.process).writes.front().slot);
            intermediate[slot.index()] = internalRead[slot.index()];
        }
        if (!propertyRoutinesAllowFusion(intermediate)) return;
        std::vector<bool> observed(d_.slots.size());
        for (const auto& binding : d_.codeToggles)
            observed[sir::physicalSlot(d_, binding.slot).index()] = true;
        for (const auto& binding : d_.codeFsms)
            for (const auto& part : sir::fsmParts(d_, binding))
                observed[sir::physicalSlot(d_, part.slot).index()] = true;
        for (const auto& proc : d_.processes) {
            if (proc.parent.kind != sir::Owner::Kind::None) return;
            if (proc.kind == sir::ProcessKind::Comb || proc.kind == sir::ProcessKind::CombAt)
                continue;
            if (proc.kind != sir::ProcessKind::Initial && proc.kind != sir::ProcessKind::StaticInit)
                return;
            for (const auto& block : proc.blocks)
                for (const auto& in : block.instrs) {
                    // Clock bindings take effect when the group is constructed.
                    // That registration changes the affected slot generations.
                    if (in.op == Op::Syscall && (in.operands[0].text == "$coverage.watch" ||
                                                 in.operands[0].text == "$assert.property"))
                        continue;
                    for (const auto& arg : in.operands)
                        if (arg.kind == Operand::Kind::Slot)
                            observed[sir::physicalSlot(d_, arg.asSlot()).index()] = true;
                }
        }
        for (auto& member : members) {
            const auto slot = d_.process(sir::ProcessId{member.row}).writes.front().slot;
            const auto s = sir::physicalSlot(d_, slot).index();
            member.observed = intermediate[s] && observed[s];
        }
        // Ordinary resume services deferred frame releases before executing.
        // If there is such work, let it run with its normal process context.
        sched_.bindCombGroup(std::move(members), &readyForFusion, this, options_.combFusion,
                             options_.knownCombFusion);
    }

    // A violation of unique, unique0 or priority (SYSTEM_TASKS.md 10.4). The
    // kernel holds it until the Observed region (SCHEDULER_SPEC.md 15.3).
    void queueViolation(kernel::ProcessId process, const sir::Instr& in) {
        const auto& ops = in.operands;
        std::string line = in.loc.file < d_.sources.size() ? d_.sources[in.loc.file] : "?";
        line += ':';
        line += std::to_string(in.loc.line);
        line += ": warning: ";
        line += ops[0].text;
        line += " violation: ";
        line += ops[1].text;
        line += " [";
        line += ops[2].text;
        line += " @ ";
        line += sir::diagnosticTime(sched_.time(), d_.timePrecision);
        line += ']';
        sched_.deferReport(process, std::move(line),
                           ops.size() > 3 ? static_cast<std::uint32_t>(
                                                d_.constant(ops[3].asConst()).aWords.front())
                                          : UINT32_MAX);
    }

    // The entry of service 25: a generated body has found the violation.
    static kirima_status violated(void* host, std::uint32_t process, std::uint32_t site) noexcept {
        auto& vm = *static_cast<Interpreter*>(host);
        if (process >= vm.violators_.size() || site >= vm.violationSites_.size())
            return KIRIMA_ERROR;
        auto owner = vm.violators_[process];
        if (owner == kernel::kNone) {
            // A process of a fork: each start has its own, and the body that
            // reports is the one that runs.
            if (!vm.running_ || vm.running_->process.index() != process) return KIRIMA_ERROR;
            owner = vm.running_->kernelId;
        }
        try {
            vm.queueViolation(owner, *vm.violationSites_[site]);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
            return KIRIMA_STOP;
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
            return KIRIMA_STOP;
        }
        return KIRIMA_DONE;
    }

    void prepareViolations() {
        violationSites_ = sir::violationSites(d_);
        if (violationSites_.empty()) return;
        violators_.assign(d_.processes.size(), kernel::kNone);
        for (const auto& f : frames_)
            violators_[f.process.index()] = f.kernelId;
        context_.violation = {this, &violated};
    }

    // The level functions of the module (CODEGEN_SPEC, P15 M1). --tier-check
    // compares them with the VM and leaves the run on the ordinary path.
    void prepareLevels() {
        if (!options_.levels) return;
        std::vector<kernel::ProcessId> rows(d_.processes.size(), kernel::kNone);
        for (const auto& f : frames_)
            if (f.island && f.island->native) rows[f.process.index()] = f.kernelId;
        sched_.bindLevels(*options_.levels, std::move(rows), &readyForFusion, this,
                          !options_.tierCheck);
        if (!options_.tierCheck) return;
        if (!sched_.levelsAgree()) {
            sched_.fail("tier-check: the level functions disagree with the registered waits");
            return;
        }
        std::vector<std::vector<kernel::SlotId>> slots(d_.processes.size());
        for (const auto& row : options_.islands) {
            auto& named = slots[row.process.index()];
            for (const auto& block : d_.process(row.process).blocks)
                for (const auto& in : block.instrs)
                    for (const auto& arg : in.operands)
                        if (arg.kind == Operand::Kind::Slot)
                            named.push_back(kernelSlot(arg.asSlot()));
            std::ranges::sort(named);
            named.erase(std::unique(named.begin(), named.end()), named.end());
        }
        levelCheck_.emplace(*options_.levels, store_, std::move(slots));
    }

    void prepareKnownIslands() {
        for (const auto& row : options_.knownIslands) {
            if (row.island >= options_.islands.size()) continue;
            if (knownGuards_.size() <= row.island) knownGuards_.resize(row.island + 1);
            auto& guard = knownGuards_[row.island];
            guard.enabled = true;
            for (const auto& range : row.inputs) {
                if (range.slot.index() >= kernelSlots_.size()) {
                    guard.enabled = false;
                    break;
                }
                const auto& l = store_.layout(kernelSlot(range.slot));
                if (l.domain != kernel::Domain::Four || range.width > 64 || range.numElems != 1 ||
                    range.firstElem >= l.elements || !range.width || range.lsb >= l.width ||
                    range.width > l.width - range.lsb) {
                    guard.enabled = false;
                    break;
                }
                const auto offset = l.offset + std::uint64_t{range.firstElem} * l.elemWords +
                                    (std::uint64_t{range.lsb} / 64) * 2 + 1;
                const auto shift = range.lsb % 64;
                guard.words.push_back({offset, kernel::mask(range.width) << shift});
                if (range.width > 64 - shift)
                    guard.words.push_back({offset + 2, kernel::mask(range.width - (64 - shift))});
            }
        }
        // Different fields and alias views can guard bits in the same B word.
        // Read that word once per wake, using the union of the requested bits.
        for (auto& guard : knownGuards_) {
            auto& words = guard.words;
            std::ranges::sort(words, {}, &GuardWord::offset);
            std::size_t count = 0;
            for (const auto word : words) {
                if (count && words[count - 1].offset == word.offset)
                    words[count - 1].mask |= word.mask;
                else
                    words[count++] = word;
            }
            words.resize(count);
        }
        // Keep the alternate form atomic even if a client supplies an
        // incomplete module. Both function pointers must cover every member.
        for (const auto& m : options_.islands)
            if (m.island < knownGuards_.size() && (!m.native || !m.nativeKnown))
                knownGuards_[m.island].enabled = false;
    }

    static bool selectKnownIsland(void* frame, std::uint32_t island) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        if (island >= vm.knownGuards_.size()) return false;
        const auto& guard = vm.knownGuards_[island];
        const auto words = vm.store_.domainWords(kernel::Domain::Four);
        return guard.enabled && std::ranges::none_of(guard.words, [&](const auto& word) {
                   return (words[word.offset] & word.mask) != 0;
               });
    }

    kernel::Vpi& vpi_;
    std::vector<std::vector<std::uint32_t>> vpiWidths_;
    // kirimasim: unordered-ok looked up by name only
    std::unordered_map<std::string_view, sir::TimeScale> vpiScopes_;
    kernel::Scheduler& sched_;
    kernel::Store& store_;
    kernel::Output& output_;
    kernel::Files& files_;
    kernel::Dump& dump_;
    kernel::PortDumps& portDumps_;
    std::int32_t& randomSeed_;  ///< $random with no argument (SYSTEM_TASKS.md 12.3).
    kernel::JobQueues& jobQueues_;
    kernel::Strings& strings_;
    kernel::Heap& heap_;
    kernel::ManagedEvents& events_;
    bool eventsReady_ = false;
    std::vector<kernel::SlotId> eventSlots_;
    std::vector<bool> eventKernelSlots_;
    std::vector<kernel::ManagedEventToken> eventRoots_, heapEventRoots_;
    std::optional<std::uint64_t> heapEventRevision_;
    std::size_t heapEventOffset_ = 0;
    kernel::ActivationStore& activations_;
    std::vector<detail::ActivationPlan> plans_;
    detail::ScopedReferences references_;
    std::vector<std::uint32_t> referenceShapes_;
    std::vector<bool> environmentNeeded_;
    std::vector<std::vector<sir::FrameVarId>> rootFourRows_;
    std::vector<sir::PatternShape> patternShapes_;
    std::optional<detail::HeapPlan> heapPlan_;
    bool heapReady_ = false;
    bool hasStrings_ = false, collectingValues_ = false, rootPublicationFailed_ = false;
    std::size_t collectionHolds_ = 0;
    class CollectionHold {
    public:
        explicit CollectionHold(Interpreter& vm) noexcept : vm_(vm) { acquire(); }
        CollectionHold(const CollectionHold&) = delete;
        CollectionHold& operator=(const CollectionHold&) = delete;
        ~CollectionHold() { release(); }
        void acquire() noexcept {
            if (!held_) {
                ++vm_.collectionHolds_;
                held_ = true;
            }
        }
        void release() noexcept {
            if (held_) {
                --vm_.collectionHolds_;
                held_ = false;
            }
        }

    private:
        Interpreter& vm_;
        bool held_ = false;
    };
    std::vector<kernel::SlotId> stringSlots_;
    std::vector<std::uint64_t> literalStrings_;
    std::vector<bool> stringKernelSlots_;
    std::vector<std::uint64_t> stringRoots_, publishedStringRoots_;
    std::optional<std::uint64_t> publishedHeapRevision_, publishedStringRevision_;
    bool heapMonitorReported_ = false;
    kernel::RunDiagnostics diagnostics_;
    std::vector<bool> heapSlots_;
    std::vector<kernel::SlotId> rootSlots_, objectSlots_;
    std::vector<bool> objectKernelSlots_;
    std::vector<kernel::HeapRoot> roots_, publishedRoots_;
    std::vector<bool> rootActivationsSeen_;
    std::vector<VarsId> rootActivations_;
    sir::SourceLoc heapSite_;
    sir::InstanceId heapInstance_{0};
    /// The places that gave a run-time warning, which each gives once
    /// (UNSPECIFIED_BEHAVIOR.md 4).
    /// One source access can lower to several instructions (an update,
    /// or the leaves of a structure). Bounds warnings name that access.
    /// Counts only marked evaluations containing X/Z, including repeats
    /// and distinct lowered copies of the same source construct.
    kernel::Counters& counters_;
    kernel::StrengthStorage& strengths_;
    kernel::StackRange& stack_;  ///< Read when the run starts (RUNTIME_ABI.md 5).
    kernel::CounterId cInstrs_{0};
    RunOptions options_;
    detail::ExactLists exactLists_;  ///< Of randomize() calls with few random bits.
    bool hooksInstalled_ = false, initialized_ = false;
    /// O14's solve at the start of the run is done; the positions its
    /// warnings named (P6 M6 step 2b).
    bool negativeTimingStarted_ = false;
    std::set<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> negativeTimingWarned_;
    /// The arrays whose sizes constraints name, and of these the ones through
    /// whose elements they go: what the latter hold is sized after them.
    struct SizedArrays {
        std::set<std::pair<std::uint32_t, std::uint32_t>> named, onTheWay;
    };
    /// What sizedArrays() found, once a call of randomize() has asked for it.
    std::optional<SizedArrays> sizedArrays_;
    kernel::SafePointHook oldSafePoint_{};
    kernel::PulseHook oldPulse_{};
    kernel::IslandStateHook oldIsland_{};
    std::vector<kernel::ProcessId> finals_;
    Frame* finalCaller_ = nullptr;  ///< Last final body, retained until the next call or exit.
    kernel::Rng defaultInitRng_;
    kernel::TimeFormat timeFormat_;
    std::string loadError_;
    const char* callbackError_ = nullptr;
    /// The pulses removed or changed during the current instruction, for
    /// --report-pulses.
    std::vector<std::pair<kernel::PulseKind, std::uint64_t>> pulseNotes_;
    std::vector<W4> consts_;
    std::vector<std::uint32_t> constOff_;  ///< By constant: its first chunk in consts_.
    /// By body and temp: where the temp's chunks start above the body's
    /// base; and by body, the chunks of all its temps.
    std::vector<std::vector<std::uint32_t>> tempOff_;
    std::vector<std::uint32_t> tempTotal_;
    /// What newVars() makes a frame from.
    struct StartVars {
        std::vector<W4> words;
        std::vector<std::uint32_t> drawn;  ///< The rows whose default each call makes.
    };
    std::vector<std::optional<StartVars>> startVars_;            ///< By body, once it is called.
    std::vector<sir::Instr> constructions_;                      ///< By InstrInfo::construct.
    std::vector<const std::vector<sir::FrameVar>*> bodyFrames_;  ///< By body.
    std::vector<std::vector<sir::Type>> tempTypes_;              ///< [process][temp]
    std::vector<std::vector<std::vector<InstrInfo>>> info_;      ///< [process][block][instr]
    std::vector<std::vector<std::vector<ScalarCode>>> scalarBlocks_;
    std::vector<ScalarEdge> scalarEdges_;
    std::vector<ScalarTransfer> scalarTransfers_;
    /// The temps of the running body and of the calls below it. Temps never
    /// live across a wait (SIR_SPEC.md 5.1), so a process starts at 0.
    std::vector<W4> tempStack_;
    std::vector<std::vector<std::uint32_t>> eventTempOff_;
    std::vector<std::vector<std::uint32_t>> eventParameters_;
    detail::EventTemporaries eventTemps_{tempStack_};
    std::vector<std::vector<detail::ValueTemporaries::Root>> valueTempRoots_;
    std::vector<bool> bodyCollects_;
    detail::ValueTemporaries valueTemps_{tempStack_};
    /// The body being run: a process or a called subroutine, its frame
    /// variables and where its temps start.
    struct Act {
        BodyId body{0};
        std::size_t base = 0;
        VarsId varsId{sir::kNone};
        // Body metadata is immutable; temporary storage may relocate on a call.
        const std::uint32_t* offsets = nullptr;
    };
    /// Publishes native activations by stable variable-set IDs. A canceled
    /// callback's record remains allocated until the native stack unwinds.
    struct NativeRoots {
        Interpreter& vm;
        Frame& frame;
        VarsId vars;
        NativeRoots* previous;
        bool linked = true;
        NativeRoots(Interpreter& owner, Frame& f, VarsId id) noexcept
            : vm(owner), frame(f), vars(id), previous(owner.nativeRoots_) {
            ++frame.nativeDepth;
// GCC warns that a local's address outlives the function, as it cannot prove
// that `linked` is still set when clear() runs at the end of the scope. Records
// live only on the native stack and nest strictly; no longjmp or fiber leaves
// a scope past the destructor, and only clear() resets `linked`, in the same
// step that restores `previous`. So the head never outlives the record.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdangling-pointer"
#endif
            vm.nativeRoots_ = this;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
        }
        NativeRoots(const NativeRoots&) = delete;
        NativeRoots& operator=(const NativeRoots&) = delete;
        void clear() noexcept {
            if (!linked) return;
            vm.nativeRoots_ = previous;
            --frame.nativeDepth;
            linked = false;
        }
        ~NativeRoots() { clear(); }
    };
    NativeRoots* nativeRoots_ = nullptr;
    /// Restores execution state even if copy-in, callbacks or a nested call
    /// exhaust resources. Data owners end without depending on the C++ stack.
    struct CallCleanup {
        Interpreter& vm;
        Frame& frame;
        Act caller;
        VarsId callee;
        std::uint32_t depth;
        std::size_t sync;
        NativeRoots native{vm, frame, callee};
        ~CallCleanup() {
            if (frame.syncCalls.size() > sync)
                frame.syncCalls.erase(frame.syncCalls.begin() + static_cast<std::ptrdiff_t>(sync),
                                      frame.syncCalls.end());
            while (!frame.scopes.empty() && frame.scopes.back().calls == frame.calls.size() &&
                   frame.scopes.back().sync > frame.syncCalls.size())
                frame.scopes.pop_back();
            vm.callDepth_ = depth;
            vm.act_ = caller;
            native.clear();
            try {
                vm.retire(callee);
            } catch (...) {
                vm.sched_.resourceLimit();
            }
        }
    };
    /// Where the frame variables of a body lie (RUNTIME_ABI.md 4.3): a word
    /// pair for each, by number, then the elements of each array in order.
    using Layout = detail::FrameLayout;
    std::vector<Layout> layouts_;              ///< By body.
    std::vector<kernel::SlotId> kernelSlots_;  ///< By SIR slot: the store's number.
    std::vector<std::uint64_t> expressionWords_;
    /// By SIR slot: the clocking block whose event it is (clocking.drive).
    std::vector<std::uint32_t> clockingOfEvent_;
    std::vector<kernel::UdpTable> udpTables_;  ///< By type-table row.
    /// The initialization generator of each row of the instance table
    /// (SYSTEM_TASKS.md 13.2).
    std::vector<kernel::Rng> initRngs_;
    /// The frame variables of each live activation, by number, for refs
    /// (SIR_SPEC.md 8): a ref to a frame variable is its activation's
    /// number and the word's place in it.
    struct VarSet {
        W4* words = nullptr;
        std::size_t size = 0;
        BodyId body{0};
        bool live = false;
        Environment::Pointer environment;
        std::optional<kernel::ObjectStage> construction;
        std::uint32_t referenceGeneration = 1;
    };
    std::vector<VarSet> varSets_;
    /// The calls of applications that are running, from the outermost, by
    /// numbers that are never used again.
    std::vector<std::uint64_t> foreignCalls_;
    std::uint64_t lastForeignCall_ = 0;
    std::vector<VarsId> freeVarSets_;
    Act act_;
    std::uint32_t callDepth_ = 0;  ///< Calls running on the C++ stack.

    /// One more call of f would nest deeper than --max-call-depth allows,
    /// or the stack of this thread is nearly used up: reports it at the
    /// call and ends the run with resource_limit (SCHEDULER_SPEC.md 16.2,
    /// RUNTIME_ABI.md 5).
    bool tooDeep(const Frame& f, const sir::Instr& in) {
        const sir::InstanceId inst = instanceOf(d_.process(f.process));
        if (kernel::callDepthFull(f.calls.size(), callDepth_, options_.maxCallDepth)) {
            const std::string n = std::to_string(options_.maxCallDepth);
            limitAt(inst, in.loc,
                    "calls nested more than " + n + " deep (--max-call-depth=" + n + ")");
            return true;
        }
        if (!stack_.nearlyUsedUp()) return false;
        stackLimit(inst, in.loc);
        return true;
    }
    /// The stack of this thread is nearly used up where a call of the
    /// design would start (RUNTIME_ABI.md 5).
    void stackLimit(sir::InstanceId inst, sir::SourceLoc loc) {
        limitAt(inst, loc, "the stack of this thread is nearly used up");
    }
    /// A limit on resources reached at loc (CLI.md 2.7): the line of a
    /// run-time error of the design, then the end of the run, reason
    /// resource_limit (SCHEDULER_SPEC.md 16.2).
    void limitAt(sir::InstanceId inst, sir::SourceLoc loc, const std::string& what) {
        output_.message(runtimeLine(inst, loc, what));
        sched_.resourceLimit();
    }

    std::uint32_t processCount() const { return static_cast<std::uint32_t>(d_.processes.size()); }
    /// The body of subroutine s, and of process p: the one place these
    /// numbers become a body.
    [[nodiscard]] BodyId bodyOf(sir::SubroutineId s) const {
        return BodyId{processCount() + s.index()};
    }
    static BodyId bodyOfProcess(sir::ProcessId p) { return BodyId{p.index()}; }
    bool isSubBody(BodyId body) const { return body.index() >= processCount(); }
    const sir::Subroutine& subOf(BodyId body) const {
        return d_.subroutines[body.index() - processCount()];
    }
    const sir::Process& processOf(BodyId body) const { return d_.processes[body.index()]; }
    const std::vector<sir::BasicBlock>& bodyBlocks(BodyId body) const {
        return isSubBody(body) ? subOf(body).blocks : processOf(body).blocks;
    }
    sir::Owner bodyOwner(BodyId body) const {
        return isSubBody(body) ? sir::Owner::of(sir::SubroutineId{body.index() - processCount()})
                               : sir::Owner::of(sir::ProcessId{body.index()});
    }
    const std::vector<sir::FrameVar>& bodyFrame(BodyId body) const {
        return *bodyFrames_[body.index()];
    }
    std::uint32_t numTemps(BodyId body) const {
        return isSubBody(body) ? subOf(body).numTemps : processOf(body).numTemps;
    }
    /// The chunks a body's temps take on the temp stack.
    std::uint32_t bodyTemps(BodyId body) const { return tempTotal_[body.index()]; }
    W4& temp(sir::TempId id) { return tempStack_[act_.base + act_.offsets[id.index()]]; }
    /// W4 chunks of integral values, or packed strength words (eight bits each).
    static std::uint32_t chunksOf(sir::Type t) {
        if (t.kind == sir::TypeKind::Strength) return kernel::strengthWordCount(t.width);
        return sir::isIntegral(t) && t.width > 64 ? (t.width - 1) / 64 + 1 : 1;
    }
    /// Enters a body: its temps above the current ones.
    void enter(Act a) {
        a.offsets = tempOff_[a.body.index()].data();
        act_ = a;
        if (tempStack_.size() < a.base + bodyTemps(a.body))
            tempStack_.resize(a.base + bodyTemps(a.body));
    }
    std::deque<Frame> frames_;                       ///< A deque, so that frames never move.
    std::vector<const sir::Instr*> violationSites_;  ///< By number (sir::violationSites).
    std::vector<kernel::ProcessId> violators_;       ///< By SIR process; none for a fork's.
    /// The processes process.self has given objects for, by object identity
    /// (SIR_SPEC.md 7.7): the frame until its record is released, and what
    /// the process ended with. Identities are never reused.
    struct ProcessBinding {
        Frame* frame = nullptr;
        bool ended = false;
        std::int32_t status = 0;                   ///< FINISHED 0 or KILLED 4 once ended.
        kernel::Rng rng;                           ///< The generator it ended with.
        kernel::EventId endEvent = kernel::kNone;  ///< Triggered when it ends (await).
    };
    std::map<std::uint64_t, ProcessBinding> processBindings_;
    /// Semaphores and mailboxes by object identity (SIR_SPEC.md 7.8): a
    /// semaphore's keys and its FIFO of waiting frames, each waiting on an
    /// event of its own that a grant triggers; a mailbox's bound and the
    /// event mailbox.wait waits on.
    struct SyncWaiter {
        Frame* frame = nullptr;
        std::int64_t keys = 0;
        kernel::EventId event = kernel::kNone;
    };
    struct SyncState {
        std::int64_t keys = 0;
        std::int32_t bound = 0;
        std::deque<SyncWaiter> waiters;
        kernel::EventId changed = kernel::kNone;
    };
    std::map<std::uint64_t, SyncState> syncStates_;
    std::vector<kernel::EventId> freeSyncEvents_;
    /// Released frames to reuse, frames to look at again, and the frame
    /// running now (SCHEDULER_SPEC.md 10.8).
    std::vector<Frame*> freeFrames_;
    std::vector<Frame*> later_;
    /// The $fmonitor frames, which outlive the call that made them until
    /// their files close (SYSTEM_TASKS.md 6.2).
    std::vector<Frame*> fileMonitorFrames_;
    std::vector<W4> retWide_;  ///< A function's result wider than 64 bits, at its ret.
    Frame* running_ = nullptr;
    std::vector<kernel::EventId> freeJoinEvents_;  ///< Join events of released frames.
    std::vector<kernel::PreparedWait> triggerWaits_;
    std::vector<kernel::WaitItem> items_;
    std::vector<kernel::NamedValueWaitItem> namedItems_;  ///< Scratch for wait.event.
    std::vector<kernel::EventValue> orderEvents_;         ///< Scratch for wait.order.
    std::vector<kernel::MonitorSpec> monitors_;           ///< Scratch for wait.event.
    std::vector<kernel::StrengthDriver> drivers_;         ///< Scratch for resolve.
    std::vector<kernel::ScanValue> scanValues_;           ///< Scratch for $sscanf.
    /// By process: the frame of an override or postponed process.
    std::vector<Frame*> overrides_;
    Frame* monitor_ = nullptr;  ///< The postponed process of the $monitor in effect.
    /// The calls of deferred assertions on the kernel's queues: the function
    /// and its arguments' values (SIR_SPEC.md 5.7).
    struct Deferred {
        sir::SubroutineId subroutine{0};
        std::vector<std::vector<W4>> args;  ///< Each argument's chunks.
        const sir::Instr* site = nullptr;
    };
    std::vector<Deferred> deferred_;
    std::vector<std::uint32_t> freeDeferred_;
    /// What a guard depends on, found on its first wait (SCHEDULER_SPEC.md
    /// 9.5): the slot parts it and the functions it calls read, and the
    /// event slots among them, whose events `triggered` may read.
    struct GuardDeps : sir::MonitorReads {
        Interpreter* vm;
        std::vector<kernel::SlotPart> slots;
    };
    std::vector<std::optional<GuardDeps>> guardDeps_;  ///< By body.

    InstrInfo decode(const sir::Instr& in, BodyId body) {
        InstrInfo info;
        info.postponed = sir::postponedAccess(d_, in);
        info.apart = sir::isObjectOp(in.op) ? InstrInfo::kObjectOp : 0;
        info.containerOp = sir::isContainerOp(in.op);
        // A cell of an array that may only be read makes no entry there (associativeCell).
        info.containerMutation = sir::isContainerMutation(in.op) && in.op != Op::AssocCell;
        if (in.op == Op::Resolve && !in.operands.empty()) {
            const std::optional<kernel::NetKind> k = netKindOf(in.operands[0].text);
            if (!k && loadError_.empty()) loadError_ = "resolve of net kind " + in.operands[0].text;
            info.netKind = k.value_or(kernel::NetKind::Wire);
            return info;
        }
        if (in.op == Op::StrengthLoad) {
            const auto shape = sir::strengthLoadShape(d_, in);
            if (!shape)
                loadError_ = "invalid strength.load shape";
            else
                info.strengthLoad = *shape;
            return info;
        }
        if (in.op == Op::StrengthEdge || in.op == Op::StrengthEdgeDelay) {
            const auto count = in.op == Op::StrengthEdge ? 2U : 4U;
            if (in.operands.size() != count || in.operands[0].kind != Operand::Kind::StrengthEdge ||
                in.operands[0].id >= d_.strengthEdges.size())
                loadError_ = "invalid strength.edge target";
            else
                info.strengthEdgeActiveHigh =
                    sir::activeHighStrengthEdge(d_.strengthEdges[in.operands[0].id].kind);
            return info;
        }
        if (in.op == Op::StrengthDrive || in.op == Op::StrengthDriveDelay) {
            const auto count = in.op == Op::StrengthDrive ? 2U : 5U;
            if (in.operands.size() != count ||
                in.operands[0].kind != Operand::Kind::StrengthOrigin ||
                in.operands[0].id >= d_.strengthOrigins.size())
                loadError_ = "invalid strength.drive target";
            return info;
        }
        if (in.op == Op::StrengthMos && !in.operands.empty()) {
            static constexpr std::pair<std::string_view, kernel::MosKind> kinds[] = {
                {"nmos", kernel::MosKind::Nmos},   {"pmos", kernel::MosKind::Pmos},
                {"rnmos", kernel::MosKind::Rnmos}, {"rpmos", kernel::MosKind::Rpmos},
                {"cmos", kernel::MosKind::Cmos},   {"rcmos", kernel::MosKind::Rcmos}};
            for (const auto& [name, kind] : kinds)
                if (in.operands[0].text == name) {
                    info.mosKind = kind;
                    return info;
                }
            if (loadError_.empty()) loadError_ = "invalid strength.mos kind";
            return info;
        }
        if (in.op == Op::Builtin && !in.operands.empty()) {
            info.method = sir::builtinMethod(in.operands[0].text);
            if (!info.method && loadError_.empty())
                loadError_ = "method " + in.operands[0].text + " is not supported by the VM yet";
            return info;
        }
        switch (in.op) {
            case Op::OverrideStart:
            case Op::OverrideStop:
            case Op::StoreOverride:
                info.textFlag = !in.operands.empty() && in.operands[0].text == "force";
                return info;
            case Op::MatchMask:
                info.textFlag = in.operands.size() > 2 && in.operands[2].text == "casex";
                return info;
            case Op::ReportCall:
            case Op::ReportCallNamed:
                info.textFlag = !in.operands.empty() && in.operands[0].text == "final";
                return info;
            default: break;
        }
        if ((in.op != Op::Syscall && in.op != Op::WaitDpi) || in.operands.empty()) return info;
        const auto entry = sir::sysTask(in.operands[0].text);
        if (entry) {
            info.task = entry->kind;
            info.formatStart = entry->formatStart;
        }
        if (info.task == SysTask::DpiCall) {
            info.dpiScope = nullptr;
            const auto size = in.operands.size() - (in.op == Op::WaitDpi ? 1 : 0);
            auto arguments = detail::dpiArguments(in.operands[2].text, 3);
            const auto last =
                arguments.empty() ? 3 : arguments.back().first + arguments.back().count;
            if (size == last + 1) {
                auto& scopes = context_.dpiScopes();
                if (!dpiScopesInitialized_) {
                    for (const auto& instance : d_.instances)
                        scopes.declare(instance.scopeName);
                    for (const auto& object : d_.foreignObjects)
                        if (object.scopeKind == sir::ForeignScopeKind::Generate)
                            scopes.declare(object.name);
                    for (std::uint32_t i = 0; i < d_.subroutines.size(); ++i) {
                        const auto& sub = d_.subroutines[i];
                        if (!sub.dpiExport.empty()) {
                            scopes.declare(sub.dpiScope);
                            hasDpiTaskExport_ |= sub.kind == sir::SubroutineKind::Task;
                            dpiExports_.emplace(DpiExportKey{sub.dpiScope, sub.dpiExport},
                                                sir::SubroutineId{i});
                            auto& formals = dpiExportArguments_[&sub];
                            formals = detail::dpiArguments(sub.dpiSignature, 0);
                            for (auto& formal : formals)
                                if (formal.byLayout())
                                    formal.layout = dpiLayout(formal, [&](std::size_t k) {
                                        const auto& param = sub.params[k];
                                        return std::pair{
                                            param.type,
                                            param.frameVar == sir::kNone
                                                ? std::span(d_.slot(param.slot).dims)
                                                : std::span(
                                                      sub.frame[param.frameVar.index()].dims)};
                                    });
                        }
                    }
                    dpiScopesInitialized_ = true;
                }
                info.dpiScope = scopes.declare(in.operands[size - 1].text);
            }
            for (auto& argument : arguments) {
                if (!argument.byLayout()) continue;
                const auto frameVar = [&](std::size_t k) -> const sir::FrameVar& {
                    return bodyFrame(body)[in.operands[k].asFrame().index()];
                };
                if (sir::isContainer(frameVar(argument.first).type)) continue;
                argument.layout = dpiLayout(argument, [&](std::size_t k) {
                    return std::pair{frameVar(k).type, std::span(frameVar(k).dims)};
                });
            }
            info.dpiCall = static_cast<std::uint32_t>(dpiCalls_.size());
            dpiCalls_.push_back(std::move(arguments));
            info.dpi = options_.dpi ? options_.dpi->bind(in.operands[1].text, in.operands[2].text)
                                    : nullptr;
            return info;
        }
        // The handler reads these operands by position.
        if (entry && in.operands.size() < entry->minOperands && loadError_.empty())
            loadError_ = "syscall " + in.operands[0].text + " with too few operands";
        const std::string& n = in.operands[0].text;
        if ((info.task == SysTask::Display || info.task == SysTask::Write ||
             info.task == SysTask::SFormatF || info.task == SysTask::FDisplay ||
             info.task == SysTask::FWrite) &&
            (n.back() == 'b' || n.back() == 'o' || n.back() == 'h'))
            info.radix = n.back();
        for (const auto& m : kernel::mathFunctions()) {
            if (m.name != in.operands[0].text) continue;
            info.fn1 = m.fn1;
            info.fn2 = m.fn2;
        }
        const std::size_t start = info.formatStart;
        if (start == 0) return info;
        info.formats.resize(in.operands.size());
        for (std::size_t i = start; i < in.operands.size(); ++i) {
            if (in.operands[i].kind != Operand::Kind::Text) continue;
            std::string error;
            if (!kernel::parseFormat(in.operands[i].text, info.formats[i], error) &&
                loadError_.empty())
                loadError_ = error;
            for (const auto& piece : info.formats[i])
                if (piece.isSpec && piece.spec.conv == 'p' && loadError_.empty())
                    loadError_ = "%p requires typed presentation metadata";
        }
        return info;
    }

    Frame& newFrame(sir::ProcessId process, Environment::Pointer environment = {}) {
        sweep();
        Frame* place = nullptr;
        if (freeFrames_.empty()) {
            place = &frames_.emplace_back();
        } else {
            place = freeFrames_.back();
            freeFrames_.pop_back();
            // Reconstruct in the same slot without moving every member
            // from a temporary. The deque must always own a live frame.
            static_assert(std::is_nothrow_default_constructible_v<Frame>);
            std::destroy_at(place);
            std::construct_at(place);
        }
        Frame& f = *place;
        f.vm = this;
        f.process = process;
        f.thread = ++lastThread_;
        if (!options_.tierCounts.empty()) f.tierCounts = &options_.tierCounts[process.index()];
        try {
            const auto body = bodyOfProcess(process);
            if (layouts_[body.index()].size) f.vars = newVars(body);
            f.varsId = enroll(f.vars, body, std::move(environment));
            return f;
        } catch (...) {
            f.finished = f.released = true;
            f.vars = {};
            throw;
        }
    }

    // --- Process control (SCHEDULER_SPEC.md 10) ---

    void finishProcessHandle(Frame& f) {
        if (f.processIdentity == 0) return;
        const auto it = processBindings_.find(f.processIdentity);
        if (it == processBindings_.end()) return;
        auto& binding = it->second;
        binding.ended = true;
        binding.status = f.killed ? 4 : 0;
        binding.rng = rngOf(f);
        if (binding.endEvent != kernel::kNone) sched_.trigger(binding.endEvent);
    }

    /// Bookkeeping when a process ends, normally or killed: its parent may
    /// be waiting for it at a join or wait fork.
    void ended(Frame& c, bool killed = false) {
        if (c.finished) return;
        if (threadRows_) [[unlikely]]
            endThread(c);
        c.finished = true;
        // Ended by disable (SCHEDULER_SPEC.md 10.6): killed, or unwound by a
        // disable to where its body ends.
        killed = killed || c.endsByDisable;
        c.killed = killed;
        if (killed) {
            cancelDpi(c, c.dpiReturn);
            for (auto call = c.calls.rbegin(); call != c.calls.rend(); ++call)
                cancelDpi(c, call->importer);
        }
        if (c.semaphoreWait != 0) {
            // It leaves the queue, and the next waiter may be served (10.7).
            auto& state = syncStates_[c.semaphoreWait];
            std::erase_if(state.waiters, [&](const SyncWaiter& w) {
                if (w.frame != &c) return false;
                freeSyncEvents_.push_back(w.event);
                return true;
            });
            c.semaphoreWait = 0;
            serveSemaphore(state);
        }
        if (&c != finalCaller_) finishProcessHandle(c);
        if (c.kernelId != kernel::kNone) {
            sched_.cancelWait(c.kernelId);
            sched_.detachDisplayMonitor(c.kernelId);
        }
        // Retained data never retains a returned PC, call or executing owner.
        for (const auto& call : c.syncCalls)
            finishValues(call.varsId);
        for (const auto& call : c.calls)
            finishValues(call.varsId);
        finishValues(c.varsId);
        if (Frame* parent = c.parent; parent != nullptr) {
            parent->forkState.ended(c.born);
            if (parent->forkState.waiting() && !parent->finished &&
                parent->joinEvent != kernel::kNone)
                sched_.trigger(parent->joinEvent);
        }
        tryRelease(c);
    }

    /// Releases the record of a frame as soon as it may go (SCHEDULER_SPEC.md
    /// 10.8): it has ended, its children's records are released, and no
    /// report of it is left, then looks at its parent. The running frame,
    /// which the kernel still marks after it returns, and a frame whose
    /// reports the kernel still holds are looked at again later (sweep).
    void tryRelease(Frame& f) {
        const auto release = kernel::frameRelease(
            f.released, f.finished, f.children.size(), f.reports,
            &f == running_ || &f == finalCaller_ || f.nativeDepth != 0,
            [&] { return sched_.hasPending(f.kernelId) || sched_.hasCallbackOrigins(f.kernelId); });
        if (release == kernel::FrameRelease::Keep) return;
        if (release == kernel::FrameRelease::Retry) {
            later_.push_back(&f);
            return;
        }
        f.released = true;
        disposeMixed(f);
        for (const Frame::TaskCall& c : f.calls)
            retire(c.varsId);
        retire(f.varsId);
        if (f.joinEvent != kernel::kNone) freeJoinEvents_.push_back(f.joinEvent);
        if (f.processIdentity != 0) processBindings_[f.processIdentity].frame = nullptr;
        sched_.releaseProcess(f.kernelId);
        f.vars.clear();
        f.calls.clear();
        f.syncCalls.clear();
        f.scopes.clear();
        f.enclosingScopes.clear();
        freeFrames_.push_back(&f);
        if (Frame* parent = f.parent; parent != nullptr) {
            Frame* last = parent->children.back();
            parent->children[f.place] = last;
            last->place = f.place;
            parent->children.pop_back();
            tryRelease(*parent);
        }
    }

    /// Looks again at the frames tryRelease left for later, and releases
    /// the frames of file monitors the kernel ended because their files
    /// closed (SYSTEM_TASKS.md 6.2).
    std::uint64_t callbackReleaseEpoch_ = 0;
    void sweepCallbackOrigins() {
        const auto epoch = sched_.callbackReleaseEpoch();
        if (epoch == callbackReleaseEpoch_) return;
        callbackReleaseEpoch_ = epoch;
        sweep();
    }

    void drainEndNotifications() {
        kernel::ProcessId endedProcess = kernel::kNone;
        while (sched_.takeEndedProgramProcess(endedProcess)) {
            for (Frame& f : frames_) {
                if (!f.released && f.kernelId == endedProcess) {
                    ended(f, true);
                    break;
                }
            }
        }
        while (!fileMonitorFrames_.empty() && sched_.takeEndedFileMonitor(endedProcess)) {
            for (std::size_t i = 0; i < fileMonitorFrames_.size(); ++i) {
                if (fileMonitorFrames_[i]->kernelId != endedProcess) continue;
                Frame& f = *fileMonitorFrames_[i];
                fileMonitorFrames_[i] = fileMonitorFrames_.back();
                fileMonitorFrames_.pop_back();
                ended(f);
                break;
            }
        }
    }

    void sweep() {
        if (sched_.hasEndedProcessNotifications()) drainEndNotifications();
        if (later_.empty()) return;
        // Retry only the entries present at the start. tryRelease may
        // append frames that still hold reports, or their parents; those
        // wait for the next sweep. Keep the queue's allocation for reuse.
        const std::size_t count = later_.size();
        if (count == 1) {
            auto* item = later_.back();
            later_.pop_back();
            tryRelease(*item);
            return;
        }
        for (std::size_t i = 0; i < count; ++i)
            tryRelease(*later_[i]);
        later_.erase(later_.begin(), later_.begin() + static_cast<std::ptrdiff_t>(count));
    }

    /// The children of a frame from birth number `from` on, in the order
    /// they were made: a copy, since ending them may release them.
    static std::vector<Frame*> childrenFrom(const Frame& f, std::uint64_t from) {
        std::vector<std::pair<std::uint64_t, Frame*>> born;
        for (Frame* c : f.children)
            if (c->born.order >= from) born.emplace_back(c->born.order, c);
        std::sort(born.begin(), born.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<Frame*> kids;
        kids.reserve(born.size());
        for (const auto& [birth, c] : born)
            kids.push_back(c);
        return kids;
    }

    /// Waits until the frame's pending join is satisfied. Returns false if
    /// it already is, so the process goes on at once.
    bool waitJoin(Frame& f) {
        return kernel::suspendForJoin(
            f.forkState,
            [&] {
                if (f.joinEvent == kernel::kNone) {
                    if (freeJoinEvents_.empty()) {
                        f.joinEvent = sched_.addEvent();
                    } else {
                        f.joinEvent = freeJoinEvents_.back();
                        freeJoinEvents_.pop_back();
                    }
                }
                return f.joinEvent;
            },
            [&](kernel::EventId e, bool flush) { sched_.waitNamed(f.kernelId, e, flush); });
    }

    /// fork: makes a frame and a kernel process for each child, in order.
    /// They run after the parent waits or ends (9.3.2): start() queues
    /// them behind the running parent.
    struct BorrowFrame {
        Interpreter* vm;
        BodyId body;
        VarsId vars;
    };
    static kernel::ActivationResult<detail::BorrowedReference>
    borrowedReference(void* frame, sir::FrameVarId row) noexcept {
        try {
            auto& source = *static_cast<BorrowFrame*>(frame);
            auto& vm = *source.vm;
            W4 token{};
            const auto error = vm.framePlace(source.body, source.vars, row).read({&token, 1});
            if (error != kernel::ActivationError::None) return {{}, error};
            if (isScopedRef(token)) {
                const auto valid = vm.references_.resolveWord(token.a, 0);
                if (!valid) return {{}, valid.error};
            } else if (isFrameRef(token)) {
                const auto index = token.a >> 32;
                if (!vm.liveOrdinary(token) || (token.a & UINT32_MAX) >= vm.varSets_[index].size)
                    return {{}, kernel::ActivationError::InvalidBinding};
            } else if (!isHeapRef(token) && refSlot(token).index() >= vm.d_.slots.size()) {
                return {{}, kernel::ActivationError::InvalidBinding};
            }
            return {{token, readonlyRef(token), !isFrameRef(token) && !isHeapRef(token)}};
        } catch (const std::bad_alloc&) {
            return {{}, kernel::ActivationError::ResourceLimit};
        } catch (const std::length_error&) {
            return {{}, kernel::ActivationError::ResourceLimit};
        }
    }
    void fork(Frame& f, const std::vector<Operand>& ops) {
        const std::string& join = ops[ops.size() - 2].text;
        const std::size_t count = ops.size() - 2;
        const bool none = join == "join_none";
        const auto mode = none             ? kernel::JoinMode::None
                          : join == "join" ? kernel::JoinMode::All
                                           : kernel::JoinMode::Any;
        if (!f.forkState.canFork(mode, count)) {
            sched_.outOfMemory();
            return;
        }
        bool environments = environmentOf(act_.varsId) != nullptr;
        for (std::size_t i = 0; i < count; ++i) {
            const auto body = bodyOfProcess(ops[i].asProcess()).index();
            environments = environments || environmentNeeded_[body];
        }
        Environment::Children prepared;
        if (environments) {
            std::vector<const detail::ActivationPlan*> plans;
            plans.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
                plans.push_back(&plans_[bodyOfProcess(ops[i].asProcess()).index()]);
            BorrowFrame source{this, act_.body, act_.varsId};
            auto result = Environment::children(activations_, plans_[act_.body.index()],
                                                environmentOf(act_.varsId), plans,
                                                none             ? detail::CaptureJoin::None
                                                : join == "join" ? detail::CaptureJoin::All
                                                                 : detail::CaptureJoin::Any,
                                                &borrowedReference, &source);
            if (!result) throw StorageFailure{result.error};
            prepared = std::move(result.value);
        }
        std::array<Frame*, 8> localChildren{};
        std::vector<Frame*> overflowChildren;
        if (count > localChildren.size()) overflowChildren.resize(count);
        const auto storage = count > localChildren.size() ? std::span(overflowChildren)
                                                          : std::span(localChildren).first(count);
        std::size_t created = 0;
        // Room for the children before any is made. The capacity at least
        // doubles: reserving the exact size here would move the whole list
        // on every fork of a parent that keeps forking.
        if (const std::size_t need = f.children.size() + count; need > f.children.capacity())
            f.children.reserve(std::max(need, f.children.capacity() * 2));
        auto rng = rngOf(f);
        try {
            for (std::size_t i = 0; i < count; ++i) {
                Frame& c = newFrame(ops[i].asProcess(),
                                    environments ? std::move(prepared[i]) : Environment::Pointer{});
                storage[created++] = &c;  // Track even a failed process registration.
                for (const auto& activity : f.scopes)
                    if (std::find(c.enclosingScopes.begin(), c.enclosingScopes.end(),
                                  activity.scope) == c.enclosingScopes.end())
                        c.enclosingScopes.push_back(activity.scope);
                c.rng = rng.child();
                c.ownRng = true;
                const auto* waiting = waitingCaller(c.process);
                c.kernelId = sched_.addChildProcess(waiting ? &resumeBody<false, true> : &resume,
                                                    &c, f.kernelId);
                if (c.kernelId != kernel::kNone && sched_.tracingRace())
                    sched_.nameRaceProcess(c.kernelId, c.process.index());
                if (c.kernelId == kernel::kNone)
                    throw StorageFailure{kernel::ActivationError::ResourceLimit};
                if (waiting) bindWaitingCaller(c, *waiting);
            }
            for (Frame* child : storage)
                sched_.start(child->kernelId);
        } catch (...) {
            for (Frame* child : storage.first(created)) {
                if (child->kernelId != kernel::kNone) {
                    sched_.kill(child->kernelId);
                    // Queued stale wakes retain their process/frame until sweep.
                    child->finished = true;
                }
                finishValues(child->varsId);
                if (child->kernelId == kernel::kNone) {
                    retire(child->varsId);
                    child->released = true;
                }
            }
            throw;
        }
        rngOf(f) = rng;
        f.forkState.begin(mode, static_cast<std::uint32_t>(count));
        for (Frame* child : storage) {
            child->parent = &f;
            child->born = f.forkState.born(mode);
            child->place = static_cast<std::uint32_t>(f.children.size());
            f.children.push_back(child);
        }
        if (threadRows_) [[unlikely]]
            for (Frame* child : storage)
                if (!sched_.ending()) threadCreated(*child);
    }

    /// disable fork: ends every descendant, also those of children that
    /// have already finished (9.6.3).
    void disableFork(Frame& f) {
        for (Frame* c : childrenFrom(f, 0)) {
            if (c->released) continue;
            if (!c->finished) {
                sched_.kill(c->kernelId);
                ended(*c, true);
            }
            disableFork(*c);
        }
    }

    kernel::Status fail(const sir::Process& p, const std::string& what) {
        sched_.fail("process \"" + p.name + "\": " + what);
        return kernel::Status::Error;
    }

    /// A run-time error of the design (SCHEDULER_SPEC.md 16.2): one line in
    /// the form of the severity tasks, at the instruction's position and
    /// with the instance's name, then the end of the run, reason error.
    void designError(const Frame& f, const sir::Instr& in, const std::string& what) {
        designErrorIn(d_.process(f.process), in, what);
    }
    /// A run-time error of the design whose result the standard gives
    /// (SCHEDULER_SPEC.md 16.2): the same line, reported as `$error` is,
    /// and the run goes on with that result.
    void designErrorWithResult(const Frame& f, const sir::Instr& in, const std::string& what) {
        designErrorWithResultIn(d_.process(f.process), in, what);
    }
    /// The same, given the process that runs.
    void designErrorWithResultIn(const sir::Process& p, const sir::Instr& in,
                                 const std::string& what) {
        if (context_.requested()) return;
        context_.report(KIRIMA_REPORT_ERROR, 0,
                        reportSite(in.loc, d_.instance(instanceOf(p)).scopeName), what);
    }
    /// A run-time error of the design that ends the run, given the process
    /// that runs.
    void designErrorIn(const sir::Process& p, const sir::Instr& in, const std::string& what) {
        context_.report(KIRIMA_REPORT_RUNTIME, 0,
                        reportSite(in.loc, d_.instance(instanceOf(p)).scopeName), what);
    }
    kernel::ReportSite reportSite(sir::SourceLoc loc, std::string_view scope) const {
        const std::string_view file =
            loc.file < d_.sources.size() ? d_.sources[loc.file] : std::string_view{};
        return {file, scope, loc.line, loc.column};
    }
    /// The instance whose code runs: the subroutine's, or process p's.
    sir::InstanceId instanceOf(const sir::Process& p) const {
        return isSubBody(act_.body) ? subOf(act_.body).instance : p.instance;
    }
    /// The line of a run-time error of the design (SCHEDULER_SPEC.md
    /// 16.2): `<file>:<line>: error: <what> [<instance> @ <time>]`.
    std::string runtimeLine(sir::InstanceId inst, sir::SourceLoc loc, const std::string& what) {
        std::string line = loc.file < d_.sources.size() ? d_.sources[loc.file] : "?";
        line += ":" + std::to_string(loc.line) + ": error: " + what + " [" +
                d_.instance(inst).scopeName + " @ " +
                sir::diagnosticTime(sched_.time(), d_.timePrecision) + "]";
        return line;
    }

    bool changesState(const sir::Instr& in, sir::PostponedAccess access) const {
        return sir::changesPostponedState(
            access, [&](std::size_t index) { return localRef(value(in.operands[index])); });
    }

    // --- Values ---

    sir::Type typeOf(const Operand& o) const { return typeIn(act_.body, o); }

    /// The type of an operand of an instruction of the given body.
    sir::Type typeIn(BodyId body, const Operand& o) const {
        switch (o.kind) {
            case Operand::Kind::Temp: return tempTypes_[body.index()][o.id];
            case Operand::Kind::Const: return d_.constants[o.id].type;
            case Operand::Kind::Frame: return bodyFrame(body)[o.id].type;
            case Operand::Kind::Slot: return d_.slot(o.asSlot()).type;
            default: return sir::voidType();
        }
    }

    W4 value(const Operand& o) const {
        switch (o.kind) {
            case Operand::Kind::Temp: return tempStack_[act_.base + act_.offsets[o.id]];
            case Operand::Kind::Const: return consts_[constOff_[o.id]];
            case Operand::Kind::Frame: return frameVar(o.asFrame());
            default: return {0, 0};
        }
    }

    // The constant of an operand that says what to look for
    // (sir::seeksConstant), when consts_ lacks its x and z: the same constant
    // can also be used as data, so consts_ stays normalized.
    const sir::Constant* soughtConstant(const Operand& o) const {
        return options_.approximateTwoState && o.kind == Operand::Kind::Const
                   ? &d_.constant(o.asConst())
                   : nullptr;
    }
    W4 soughtValue(const Operand& o) const {
        const auto* constant = soughtConstant(o);
        return constant ? constantChunk(*constant, 0) : value(o);
    }

    /// A delay operand in ticks of the precision (SIR_SPEC.md 1): 0 when
    /// a bit is x or z (9.4.1), and nothing when it is 2^64 or more, which
    /// takes the time past the largest time (SCHEDULER_SPEC.md 8).
    std::optional<std::uint64_t> ticksOf(const Operand& o) const {
        const sir::Type t = typeOf(o);
        if (chunksOf(t) == 1) {
            const W4 d = value(o);
            return kernel::delayValue(std::span(&d, 1));
        }
        return kernel::delayValue(chunks(o));
    }

    /// The kernel's slot of a SIR slot, as the store numbered it when run()
    /// added the slots. Every slot the VM gives the kernel goes through here.
    [[nodiscard]] kernel::SlotId kernelSlot(sir::SlotId s) const { return kernelSlots_[s.index()]; }
    /// The k-th slot after s: the leaves of an unpacked structure are
    /// consecutive slots (SIR_SPEC.md 4.2).
    static sir::SlotId leafSlot(sir::SlotId s, std::uint32_t k) {
        return sir::SlotId{s.index() + k};
    }

    W4 readSlotWord(kernel::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                    bool fourState) const {
        if (nativeCheck_) nativeCheck_->read(s, elem);
        const std::uint64_t* p = store_.element(s, elem);
        if (fourState)
            return {kernel::readField(p, 2, lsb, width), kernel::readField(p + 1, 2, lsb, width)};
        return {kernel::readField(p, 1, lsb, width), 0};
    }

    W4 readSlot(sir::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width) const {
        const auto slot = kernelSlot(s);
        const auto& layout = store_.layout(slot);
        return readSlotWord(slot, elem, lsb, width == 0 ? layout.width : width,
                            layout.domain == kernel::Domain::Four);
    }

    // An iff condition or VPI callback can run synchronously inside a kernel
    // write. Its effects belong to that observer, not the emitting member.
    struct ObserverScope {
        detail::NativeCheck*& active;
        detail::NativeCheck* previous;
        kernel::Scheduler& scheduler;
        ObserverScope(kernel::Scheduler& sched, detail::NativeCheck*& check,
                      kernel::SlotBits target, const std::uint64_t* words,
                      std::optional<detail::NativeCheck::Nba> nba = {})
            : active(check), previous(check), scheduler(sched) {
            if (check) {
                if (!nba) scheduler.checkFusionWrite(target, words);
                check->observe(target, words, nba);
                active = nullptr;
            }
        }
        ~ObserverScope() {
            active = previous;
            if (previous && scheduler.ending()) previous->endAfterEffect();
        }
    };

    void writeSlot(kernel::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                   W4 v) {
        const std::uint64_t buf[2] = {v.a, v.b};
        ObserverScope observer(sched_, nativeCheck_, {s, elem, lsb, width}, buf);
        sched_.write({.slot = s, .elem = elem, .lsb = lsb, .width = width}, buf);
    }

    void writeSlot(sir::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                   W4 v) {
        writeSlot(kernelSlot(s), elem, lsb, width, v);
    }

    void nbaSlot(const Frame& f, kernel::SlotId s, std::uint32_t elem, std::uint32_t lsb,
                 std::uint32_t width, W4 v, std::uint64_t delay = 0) {
        const std::uint64_t buf[2] = {v.a, v.b};
        ObserverScope observer(sched_, nativeCheck_, {s, elem, lsb, width}, buf,
                               detail::NativeCheck::Nba{f.kernelId, delay});
        sched_.scheduleNba(f.kernelId, {.slot = s, .elem = elem, .lsb = lsb, .width = width}, buf,
                           delay);
    }

    void nbaSlot(const Frame& f, sir::SlotId s, std::uint32_t elem, std::uint32_t lsb,
                 std::uint32_t width, W4 v, std::uint64_t delay = 0) {
        nbaSlot(f, kernelSlot(s), elem, lsb, width, v, delay);
    }

    // Values of any width, in W4 chunks (kernel/wide.h). A two-state slot
    // keeps a words only; its chunks have b 0.

    /// Bits [lsb, lsb + width) (width 0: all) of a slot element.
    void readSlotWide(sir::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                      W4* out) const {
        const kernel::SlotLayout& l = store_.layout(kernelSlot(s));
        if (width == 0) width = l.width;
        if (nativeCheck_) nativeCheck_->read(kernelSlot(s), elem);
        const std::uint64_t* p = store_.element(kernelSlot(s), elem);
        const bool four = l.domain == kernel::Domain::Four;
        if (l.domain == kernel::Domain::Real || l.domain == kernel::Domain::Handle) {
            out[0] = {p[0], 0};
            return;
        }
        // An aligned four-state range already has the VM's a/b word order.
        // Its last word may also contain bits above the requested range.
        if (four && lsb % 64 == 0) {
            const auto count = kernel::wordsFor(width);
            const auto* words = p + 2 * std::size_t{lsb / 64};
            for (std::size_t k = 0; k < count; ++k)
                out[k] = {words[2 * k], words[2 * k + 1]};
            if (const unsigned tail = width % 64) {
                out[count - 1].a &= kernel::mask(tail);
                out[count - 1].b &= kernel::mask(tail);
            }
            return;
        }
        for (std::uint32_t k = 0; k * 64 < width; ++k) {
            const std::uint32_t n = width - k * 64 < 64 ? width - k * 64 : 64;
            out[k] = {kernel::readField(p, four ? 2 : 1, lsb + k * 64, n),
                      four ? kernel::readField(p + 1, 2, lsb + k * 64, n) : 0};
        }
    }

    /// The chunks as the words of a slot element of that many bits.
    static std::vector<std::uint64_t> slotWords(const W4* v, std::uint32_t chunks) {
        std::vector<std::uint64_t> buf(std::size_t{2} * chunks);
        for (std::size_t k = 0; k < chunks; ++k) {
            buf[2 * k] = v[k].a;
            buf[2 * k + 1] = v[k].b;
        }
        return buf;
    }

    /// Writes the bits [lsb, lsb + width) (width 0: all) of a slot element.
    void writeSlotWide(sir::SlotId s, std::uint32_t elem, std::uint32_t lsb, std::uint32_t width,
                       const W4* v) {
        const kernel::SlotLayout& l = store_.layout(kernelSlot(s));
        const std::uint32_t w = width == 0 ? l.width : width;
        if (l.domain != kernel::Domain::Four && l.domain != kernel::Domain::Two) {
            writeSlot(s, elem, lsb, width, v[0]);
            return;
        }
        const std::uint32_t c = kernel::wordsFor(w);
        const std::vector<std::uint64_t> buf = packed(v, c, l.domain == kernel::Domain::Four);
        ObserverScope observer(sched_, nativeCheck_, {kernelSlot(s), elem, lsb, width}, buf.data());
        sched_.write({.slot = kernelSlot(s), .elem = elem, .lsb = lsb, .width = width}, buf.data());
    }

    /// A value laid out for the kernel's write() into the slot range
    /// `target`: a and b words in turn for a four-state slot (store.h).
    std::vector<std::uint64_t> slotWords(const Operand& target, const Operand& value) const {
        const kernel::SlotLayout& l = store_.layout(kernelSlot(target.asSlot()));
        if (l.domain != kernel::Domain::Four && l.domain != kernel::Domain::Two) {
            const W4 x = this->value(value);
            return {x.a, x.b};
        }
        const std::uint32_t w = target.width == 0 ? l.width : target.width;
        std::vector<W4> v(kernel::wordsFor(w));
        readOperand(value, v.data(), static_cast<std::uint32_t>(v.size()));
        return packed(v.data(), static_cast<std::uint32_t>(v.size()),
                      l.domain == kernel::Domain::Four);
    }

    /// drive.whole.delay: the fields of a net of a user-defined nettype
    /// (SIR_SPEC.md 5.4).
    [[gnu::noinline]] bool driveWhole(Frame& f, const sir::Instr& in, std::uint32_t driver) {
        const auto& ops = in.operands;
        const auto delay = ticksOf(ops[2]);
        if (!delay) {
            designError(f, in, "the delay takes the time past the largest time");
            return false;
        }
        std::vector<kernel::DelayedField> fields;
        std::vector<std::uint64_t> words;
        for (std::size_t i = 0; i < ops.size(); i += i == 0 ? 3 : 2) {
            const auto slot = kernelSlot(ops[i].asSlot());
            fields.push_back({{slot, ops[i].firstElem, ops[i].lsb, ops[i].width},
                              static_cast<std::uint32_t>(words.size())});
            const auto value = slotWords(ops[i], ops[i + 1]);
            // A real takes one word of the two that a value has.
            const bool real = store_.layout(slot).domain == kernel::Domain::Real;
            words.insert(words.end(), value.begin(), real ? value.begin() + 1 : value.end());
        }
        sched_.driveWholeDelayed(driver, fields, words, *delay);
        return true;
    }

    // The writes of one assignment begin or end (SIR_SPEC.md 5.3).
    [[gnu::noinline]] bool joinWrites(Frame& f, const sir::Instr& in) {
        const bool end = in.op == Op::WritesEnd;
        if (in.operands.empty()) {
            if (end)
                sched_.endWrites();
            else
                sched_.beginWrites();
            return true;
        }
        const auto delay =
            in.operands.size() > 1 ? ticksOf(in.operands[1]) : std::optional<std::uint64_t>(0);
        if (!delay) {
            designError(f, in, "the delay takes the time past the largest time");
            return false;
        }
        sched_.scheduleNbaWrites(f.kernelId, end, *delay);
        return true;
    }

    // The array that an NBA stores in an element of a slot: made when the
    // statement runs, with the default for missing keys that the element
    // holds then (SIR_SPEC.md 4.3).
    bool nbaArray(Frame& f, const sir::Instr& in, sir::SlotId s, std::uint32_t elem, W4& value) {
        if (!prepareHeap(f, in)) return false;
        const auto type = heapPlan().containers()[d_.slot(s).type.detail.index()];
        const auto made = heap_.assigned(type, {readSlot(s, elem, 0, 0).a}, {value.a});
        if (!heapStatus(f, in, made.status)) return false;
        value = {made.value.bits, 0};
        return true;
    }
    // Whether the front's snapshot is not yet the array to store: only an
    // associative array has a default of its own.
    bool keepsDefault(sir::SlotId s) const { return d_.slot(s).type.kind == sir::TypeKind::Assoc; }

    void nbaSlotWide(const Frame& f, sir::SlotId s, std::uint32_t elem, std::uint32_t lsb,
                     std::uint32_t width, const W4* v, std::uint64_t delay = 0) {
        const kernel::SlotLayout& l = store_.layout(kernelSlot(s));
        const std::uint32_t w = width == 0 ? l.width : width;
        if (l.domain != kernel::Domain::Four && l.domain != kernel::Domain::Two) {
            nbaSlot(f, s, elem, lsb, width, v[0], delay);
            return;
        }
        const std::vector<std::uint64_t> buf =
            packed(v, kernel::wordsFor(w), l.domain == kernel::Domain::Four);
        ObserverScope observer(sched_, nativeCheck_, {kernelSlot(s), elem, lsb, width}, buf.data(),
                               detail::NativeCheck::Nba{f.kernelId, delay});
        sched_.scheduleNba(f.kernelId,
                           {.slot = kernelSlot(s), .elem = elem, .lsb = lsb, .width = width},
                           buf.data(), delay);
    }

    /// Chunks laid out like a slot element: a and b words interleaved when
    /// four-state, a words only otherwise.
    static std::vector<std::uint64_t> packed(const W4* v, std::uint32_t chunks, bool four) {
        if (four) return slotWords(v, chunks);
        std::vector<std::uint64_t> buf(chunks);
        for (std::uint32_t k = 0; k < chunks; ++k)
            buf[k] = v[k].a;
        return buf;
    }

    /// Reads any value operand into `chunks` chunks: a temp, a constant, a
    /// frame variable, or the range of a slot.
    void readOperand(const Operand& o, W4* out, std::uint32_t chunks) const {
        switch (o.kind) {
            case Operand::Kind::Slot:
                readSlotWide(o.asSlot(), o.firstElem, o.lsb, o.width, out);
                return;
            case Operand::Kind::Temp: {
                const W4* p = &tempStack_[act_.base + act_.offsets[o.id]];
                for (std::uint32_t k = 0; k < chunks; ++k)
                    out[k] = p[k];
                return;
            }
            case Operand::Kind::Const: {
                const W4* p = &consts_[constOff_[o.id]];
                for (std::uint32_t k = 0; k < chunks; ++k)
                    out[k] = p[k];
                return;
            }
            case Operand::Kind::Frame: {
                readFrame(o.asFrame(), 0, {out, chunks});
                return;
            }
            default: out[0] = {0, 0}; return;
        }
    }

    /// The element number of an unpacked-array access from the index
    /// operands ops[first .. first + dims), or nothing for an invalid index
    /// (VALUE_SEMANTICS.md 3.11).
    std::optional<std::uint32_t> elementOf(const std::vector<sir::ArrayDim>& dims,
                                           std::span<const Operand> ops, std::size_t first) const {
        std::uint64_t elem = 0;
        for (std::size_t d = 0; d < dims.size(); ++d) {
            const Operand& o = ops[first + d];
            const std::optional<std::int64_t> idx = indexOf(o);
            if (!idx) return std::nullopt;
            const std::int64_t l = dims[d].left;
            const std::int64_t r = dims[d].right;
            const std::int64_t lo = l < r ? l : r;
            const std::int64_t hi = l < r ? r : l;
            if (*idx < lo || *idx > hi) return std::nullopt;
            const std::int64_t off = l <= r ? *idx - l : l - *idx;
            elem = elem * static_cast<std::uint64_t>(hi - lo + 1) + static_cast<std::uint64_t>(off);
        }
        return static_cast<std::uint32_t>(elem);
    }

    /// Writes `width` bits of v at a run-time position `pos` of an
    /// element; only the bits inside the element (VALUE_SEMANTICS.md 3.11).
    void storeBits(const Frame& f, sir::SlotId s, std::uint32_t elem,
                   std::optional<std::int64_t> pos, W4 v, std::uint32_t width, bool nba,
                   std::uint64_t delay = 0, std::uint32_t windowLsb = 0,
                   std::uint32_t windowWidth = 0) {
        const std::optional<kernel::Inside> in =
            pos ? kernel::inside(*pos, width, d_.slot(s).type.width, windowLsb, windowWidth)
                : std::nullopt;
        if (!in) return;
        const W4 part{(v.a >> in->skip) & kernel::mask(in->n),
                      (v.b >> in->skip) & kernel::mask(in->n)};
        if (nba)
            nbaSlot(f, s, elem, in->lo, in->n, part, delay);
        else
            writeSlot(s, elem, in->lo, in->n, part);
    }

    kernel::WaitItem triggerItem(const sir::Trigger& t) const {
        return {{kernelSlot(t.range.slot), t.range.firstElem, t.range.numElems, t.range.lsb,
                 t.range.width},
                kernelEdge(t.edge),
                nullptr,
                nullptr,
                t.twoState};
    }

    void compileTriggerWaits() {
        triggerWaits_.resize(d_.processes.size());
        std::vector<kernel::WaitItem> items;
        std::size_t member = 0;
        for (std::size_t p = 0; p < d_.processes.size(); ++p) {
            const auto& process = d_.processes[p];
            const auto* triggers = &process.triggers;
            if (member < options_.islands.size() && options_.islands[member].process.index() == p)
                triggers = &options_.islands[member++].triggers;
            if (!process.implicitContainers.empty() || !process.strengthTriggers.empty() ||
                std::ranges::any_of(*triggers, [](const sir::Trigger& t) {
                    return t.watch != sir::kNone || t.guard != sir::kNone || t.triggered;
                }))
                continue;
            items.clear();
            for (const auto& t : *triggers)
                items.push_back(triggerItem(t));
            triggerWaits_[p] = sched_.prepareWait(items);
        }
    }

    bool triggerWaitReady(const sir::Process& proc) {
        if (sched_.heapMonitorLimited()) {
            reportHeapMonitorLimit(proc.instance, proc.loc);
            return false;
        }
        return !sched_.ending();
    }

    void noteWait(const Frame& f, sir::SourceLoc loc) {
        if (sched_.tracingRace())
            sched_.setRaceWaitSite(f.kernelId, {loc.file, loc.line, loc.column});
    }

    bool armNative(Frame& f) {
        if (!f.nativeWait.count || sched_.tracingRace())
            return waitTriggers(f, d_.process(f.process));
        sched_.waitPrepared(f.kernelId, f.nativeWait);
        if (sched_.heapMonitorLimited()) return triggerWaitReady(d_.process(f.process));
        return !sched_.ending();
    }

    bool waitTriggers(Frame& f, const sir::Process& proc) {
        noteWait(f, proc.loc);
        f.iffs.clear();
        f.watches.clear();
        const auto wait = triggerWaits_[f.process.index()];
        if (wait.first != UINT32_MAX) {
            sched_.waitPrepared(f.kernelId, wait);
            return triggerWaitReady(proc);
        }
        items_.clear();
        monitors_.clear();
        namedItems_.clear();
        f.iffs.reserve(proc.triggers.size());  // the kernel keeps pointers into it
        f.watches.reserve(proc.triggers.size());
        if (!proc.implicitContainers.empty()) {
            sir::Instr at;
            at.loc = proc.loc;
            if (!prepareHeap(f, at)) return false;
            for (const auto& binding : proc.implicitContainers) {
                kernel::MonitorSpec monitor;
                monitor.implicitContainer = kernel::ImplicitContainerBinding{
                    kernelSlot(binding.slot), heapPlan().containers()[binding.type.index()]};
                monitors_.push_back(std::move(monitor));
            }
        }
        for (const sir::Trigger& t : proc.triggers) {
            if (t.watch != sir::kNone) {
                auto source = Operand::subroutine(t.watch);
                source.edge = t.edge;
                monitors_.push_back(watchMonitor(f, source));
                if (sched_.ending()) return false;
                if (t.guard != sir::kNone) withIff(f, monitors_.back(), t.guard);
                continue;
            }
            auto item = triggerItem(t);
            if (t.guard != sir::kNone) withIff(f, item, t.guard);
            items_.push_back(item);
            if (t.triggered) noteEvents(t.range);
        }
        if (!namedItems_.empty()) {
            const auto status = sched_.waitAnyValues(f.kernelId, items_, monitors_, namedItems_);
            sir::Instr at;
            at.loc = proc.loc;
            return eventStatus(f, at, status) && triggerWaitReady(proc);
        }
        if (proc.strengthTriggers.empty()) {
            if (monitors_.empty())
                sched_.waitEvent(f.kernelId, items_);
            else
                sched_.waitAny(f.kernelId, items_, monitors_);
            return triggerWaitReady(proc);
        }
        std::vector<kernel::SlotPart> strengths;
        strengths.reserve(proc.strengthTriggers.size());
        for (const auto& r : proc.strengthTriggers)
            strengths.push_back({kernelSlot(r.slot), r.firstElem, r.numElems, r.lsb, r.width});
        const auto error = sched_.waitEventStrength(f.kernelId, items_, strengths);
        if (error == kernel::StrengthError::None) return true;
        if (error == kernel::StrengthError::ResourceLimit)
            sched_.resourceLimit();
        else
            sched_.fail("invalid strength sensitivity");
        return false;
    }

    /// Waits for a trigger of each event that the elements of a range hold.
    void noteEvents(const sir::SlotRange& range) {
        auto element = Operand::slot(range.slot);
        element.numElems = 1;
        const auto count = range.numElems != 0 ? std::uint64_t{range.numElems}
                                               : sir::elementCount(d_.slot(range.slot));
        for (std::uint64_t k = 0; k < count; ++k) {
            element.firstElem = range.firstElem + static_cast<std::uint32_t>(k);
            // A null event has no triggers, and here no one waits for it.
            if (const auto event = eventValue(element); event != kernel::EventValue{})
                namedItems_.push_back({event});
        }
    }

    /// Gives an item, a subscription or a monitor record, its iff guard,
    /// which the kernel calls when the item's event occurs and only then
    /// (9.4.2.3). f.iffs has room for it.
    template <typename Item> static void withIff(Frame& f, Item& item, sir::SubroutineId g) {
        item.guard = &evalIff;
        item.guardFrame = &f.iffs.emplace_back(Frame::Callback{&f, g});
    }

    /// The monitor record of a watch, an item on an expression: evaluated
    /// again when what the watch reads changes (SIR_SPEC.md 7.2,
    /// SCHEDULER_SPEC.md 9.5). f.watches has room for it.
    kernel::MonitorSpec watchMonitor(Frame& f, const Operand& o) {
        const sir::Type t = d_.subroutines[o.id].returnType;
        kernel::MonitorSpec m;
        if (!readsOf(f, bodyOf(o.asSubroutine()), m)) return m;
        m.eval = &evalWatch;
        m.frame = &f.watches.emplace_back(Frame::Callback{&f, o.asSubroutine()});
        m.domain = comparedDomain(t);
        m.stringValue = t.kind == sir::TypeKind::String;
        m.width = t.width;
        if (!sir::isIntegral(t)) m.width = t.kind == sir::TypeKind::ShortReal ? 32 : 64;
        m.edge = kernelEdge(o.edge);
        return m;
    }

    // --- Running ---

    /// Mechanically bind typed SIR capture ordinals to the shared kernel API.
    /// No process is made and no resume PC is installed for an event NBA.
    bool executeNbaEvent(Frame& origin, const sir::Instr& in) try {
        if (in.operands.size() < 2 || in.operands[0].kind != Operand::Kind::NbaLayout ||
            in.operands[0].id >= d_.nbaLayouts.size()) {
            fail(d_.process(origin.process), "invalid event-NBA SIR layout");
            return false;
        }
        const auto& layout = d_.nbaLayouts[in.operands[0].id];
        const auto operand = [&](sir::NbaValueId value) -> const Operand& {
            return in.operands[2 + value.index()];
        };
        if (std::ranges::any_of(layout.values, [](auto type) { return sir::isContainer(type); }) &&
            !prepareHeap(origin, in))
            return false;
        if (!eventsReady_ && std::ranges::any_of(layout.values, [](auto type) {
                return type.kind == sir::TypeKind::Event;
            })) {
            eventKernelSlots_.assign(store_.size(), false);
            for (const auto slot : eventSlots_)
                eventKernelSlots_[slot.index()] = true;
            eventsReady_ = true;
        }
        // Scalar-only controls also release ended origins at kernel safe points.
        sched_.setSafePointHook({&collectSafePoint, this});
        struct Captured {
            kernel::SlotBits target;
            std::vector<std::uint64_t> words;
            std::optional<kernel::NbaStringChar> character{};
            std::optional<kernel::NbaProperty> property{};
            std::vector<W4> propertyValue{};
            std::optional<kernel::EventValue> event{};
        };
        std::vector<Captured> captured;
        captured.reserve(layout.targets.size());
        const auto sameType = [&](sir::Type a, sir::Type b) {
            return sir::isIntegral(a) && sir::isIntegral(b)
                       ? a.width == b.width && sir::isFourState(a) == sir::isFourState(b)
                       : sir::equivalentValueTypes(d_, a, b);
        };
        bool valid = true;
        const auto add = [&](sir::SlotId slot, std::uint32_t element, std::uint32_t lsb,
                             std::uint32_t width, sir::Type type, std::vector<W4> data) {
            // Assignment conversion and ownership use the existing typed heap copy.
            if (sir::isContainer(type) && !nbaArray(origin, in, slot, element, data[0])) {
                valid = false;
                return;
            }
            const auto& target = store_.layout(kernelSlot(slot));
            const auto bits = width == 0 ? target.width : width;
            captured.push_back({{kernelSlot(slot), element, lsb, width},
                                packed(data.data(), kernel::wordsFor(bits),
                                       target.domain == kernel::Domain::Four)});
        };
        for (const auto& item : layout.targets) {
            std::visit(
                [&](const auto& target) {
                    using T = std::decay_t<decltype(target)>;
                    auto type = layout.values[target.value.index()];
                    auto data = chunks(operand(target.value));
                    sir::SlotId slot = sir::kNone;
                    std::uint32_t element = 0, lsb = 0, width = 0;
                    if constexpr (std::is_same_v<T, sir::NbaTriggerTarget>) {
                        // A null event triggers nothing (SCHEDULER_SPEC.md 9.4).
                        if (data[0].a == 0) return;
                        auto& entry = captured.emplace_back();
                        entry.target.slot = kernel::kNone;
                        entry.event = kernel::EventValue{data[0].a};
                        return;
                    } else if constexpr (std::is_same_v<T, sir::NbaSlotTarget>) {
                        slot = target.part.slot;
                        element = target.part.firstElem;
                        lsb = target.part.lsb;
                        width = target.part.width;
                    } else if constexpr (std::is_same_v<T, sir::NbaElementTarget> ||
                                         std::is_same_v<T, sir::NbaBitsTarget>) {
                        if constexpr (std::is_same_v<T, sir::NbaElementTarget>)
                            slot = target.slot;
                        else
                            slot = target.parent.slot;
                        std::vector<Operand> indices;
                        indices.reserve(target.indices.size());
                        for (auto value : target.indices)
                            indices.push_back(operand(value));
                        const auto selected = elementOf(d_.slot(slot).dims, indices, 0);
                        if (!selected) {
                            if (options_.boundsCheck) invalidBounds(in);
                            return;  // A bad selection still registers the control.
                        }
                        element = *selected;
                        if constexpr (std::is_same_v<T, sir::NbaBitsTarget>) {
                            const auto position = indexOf(operand(target.position));
                            if (options_.boundsCheck &&
                                !kernel::fullyInside(position, type.width, d_.slot(slot).type.width,
                                                     target.parent.lsb, target.parent.width))
                                invalidBounds(in);
                            const auto inside =
                                position ? kernel::inside(*position, type.width,
                                                          d_.slot(slot).type.width,
                                                          target.parent.lsb, target.parent.width)
                                         : std::nullopt;
                            if (!inside) return;
                            std::vector<W4> selectedData(kernel::wide::chunks(inside->n));
                            kernel::wide::bits(selectedData.data(), inside->n, data.data(),
                                               type.width, inside->skip);
                            data.swap(selectedData);
                            lsb = inside->lo;
                            width = inside->n;
                        }
                    } else if constexpr (std::is_same_v<T, sir::NbaStringCharTarget>) {
                        // The string element now; the byte goes into the
                        // string it holds when the update applies
                        // (SCHEDULER_SPEC.md 13).
                        std::vector<Operand> indices;
                        indices.reserve(target.indices.size());
                        for (auto index : target.indices)
                            indices.push_back(operand(index));
                        if (target.slot != sir::SlotId{sir::kNone}) {
                            slot = target.slot;
                            if (!d_.slot(slot).dims.empty()) {
                                const auto selected = elementOf(d_.slot(slot).dims, indices, 0);
                                if (!selected) {
                                    if (options_.boundsCheck) invalidBounds(in);
                                    return;
                                }
                                element = *selected;
                            }
                        } else {
                            const auto reference = value(operand(target.reference));
                            if (isFrameRef(reference) || isHeapRef(reference) ||
                                readonlyRef(reference)) {
                                designError(
                                    origin, in,
                                    "event-NBA target must refer to a writable static variable");
                                valid = false;
                                return;
                            }
                            slot = refSlot(reference);
                            element = refElem(reference);
                            if (slot.index() >= d_.slots.size() ||
                                element >= sir::elementCount(d_.slot(slot)) ||
                                d_.slot(slot).kind != sir::SlotKind::Var ||
                                d_.slot(slot).type.kind != sir::TypeKind::String) {
                                designError(
                                    origin, in,
                                    "event-NBA reference target differs from its declared leaf");
                                valid = false;
                                return;
                            }
                            if (!target.dims.empty()) {
                                sir::Slot shape;
                                shape.dims = target.dims;
                                if (sir::elementCount(shape) >
                                    sir::elementCount(d_.slot(slot)) - element) {
                                    designError(
                                        origin, in,
                                        "event-NBA reference array exceeds its static target");
                                    valid = false;
                                    return;
                                }
                                const auto selected = elementOf(target.dims, indices, 0);
                                if (!selected) {
                                    if (options_.boundsCheck) invalidBounds(in);
                                    return;
                                }
                                element += *selected;
                            }
                        }
                        const W4 byte = data[0];
                        captured.push_back({{kernelSlot(slot), element, 0, 0},
                                            {},
                                            kernel::NbaStringChar{indexOf(operand(target.position)),
                                                                  static_cast<std::uint8_t>(
                                                                      byte.a & ~byte.b & 0xffU)}});
                        return;
                    } else {
                        const auto reference = value(operand(target.reference));
                        const bool property = isPropertyRef(reference) && !readonlyRef(reference) &&
                                              target.leaf == 0 && target.dims.empty() &&
                                              nbaPropertyType(target.target);
                        if (property) {
                            if (!reference.a) return;
                        } else {
                            if (isFrameRef(reference) || isHeapRef(reference) ||
                                readonlyRef(reference)) {
                                designError(
                                    origin, in,
                                    "event-NBA target must refer to a writable static variable");
                                valid = false;
                                return;
                            }
                            const auto leaf =
                                std::uint64_t{refSlot(reference).index()} + target.leaf;
                            if (leaf >= d_.slots.size()) {
                                designError(origin, in, "event-NBA reference leaf is out of range");
                                valid = false;
                                return;
                            }
                            slot = sir::SlotId{static_cast<std::uint32_t>(leaf)};
                            element = refElem(reference);
                            if (element >= sir::elementCount(d_.slot(slot)) ||
                                d_.slot(slot).kind != sir::SlotKind::Var ||
                                !sameType(d_.slot(slot).type, target.target)) {
                                designError(
                                    origin, in,
                                    "event-NBA reference target differs from its declared leaf");
                                valid = false;
                                return;
                            }
                            if (!target.dims.empty()) {
                                sir::Slot shape;
                                shape.dims = target.dims;
                                if (sir::elementCount(shape) >
                                    sir::elementCount(d_.slot(slot)) - element) {
                                    designError(
                                        origin, in,
                                        "event-NBA reference array exceeds its static target");
                                    valid = false;
                                    return;
                                }
                                std::vector<Operand> indices;
                                indices.reserve(target.indices.size());
                                for (auto index : target.indices)
                                    indices.push_back(operand(index));
                                const auto selected = elementOf(target.dims, indices, 0);
                                if (!selected) {
                                    if (options_.boundsCheck) invalidBounds(in);
                                    return;
                                }
                                element += *selected;
                            }
                        }
                        if constexpr (std::is_same_v<T, sir::NbaRefBitsTarget>) {
                            const auto position = indexOf(operand(target.position));
                            if (options_.boundsCheck &&
                                !kernel::fullyInside(position, type.width, target.target.width,
                                                     target.windowLsb, target.windowWidth))
                                invalidBounds(in);
                            const auto inside =
                                position
                                    ? kernel::inside(*position, type.width, target.target.width,
                                                     target.windowLsb, target.windowWidth)
                                    : std::nullopt;
                            if (!inside) return;
                            std::vector<W4> selectedData(kernel::wide::chunks(inside->n));
                            kernel::wide::bits(selectedData.data(), inside->n, data.data(),
                                               type.width, inside->skip);
                            data.swap(selectedData);
                            lsb = inside->lo;
                            width = inside->n;
                        }
                        if (property) {
                            auto& entry = captured.emplace_back();
                            entry.target = {kernel::kNone, 0, lsb, width};
                            if (!objectWords(origin, in, target.target, data, true)) {
                                valid = false;
                                return;
                            }
                            entry.propertyValue = std::move(data);
                            entry.property =
                                propertyPayload(reference, target.target, entry.propertyValue);
                            return;
                        }
                    }
                    add(slot, element, lsb, width, type, std::move(data));
                },
                item);
            if (!valid || sched_.ending()) return false;
        }
        std::vector<kernel::NbaWrite> writes;
        writes.reserve(captured.size());
        for (const auto& value : captured)
            writes.push_back(
                {value.target, value.words, value.character, value.property, value.event});
        const auto payload = sched_.captureNba(origin.kernelId, writes);
        if (!payload) {
            if (payload.error == kernel::NbaError::ResourceLimit)
                sched_.resourceLimit();
            else
                designError(origin, in, "event-NBA payload capture failed");
            return false;
        }
        struct Drop {
            kernel::Scheduler& scheduler;
            kernel::NbaTicket ticket;
            bool owned = true;
            ~Drop() {
                if (owned) static_cast<void>(scheduler.discardNba(ticket));
            }
        } drop{sched_, payload.ticket};
        const auto countType = typeOf(in.operands[1]);
        const auto count = chunks(in.operands[1]);
        const kernel::NbaRepeat repeat{countType.width, sir::isSigned(countType),
                                       sir::isFourState(countType), count};
        const auto action = kernel::classifyNbaRepeat(repeat);
        if (action != kernel::NbaCountAction::Bind) {
            const auto registered =
                sched_.registerNbaEvent(origin.kernelId, payload.ticket, repeat, {});
            if (!registered) {
                if (registered.error == kernel::NbaError::ResourceLimit)
                    sched_.resourceLimit();
                else
                    designError(origin, in, "event-NBA count or registration is invalid");
                return false;
            }
            drop.owned = false;
            return true;
        }
        auto callbacks = std::make_unique<NbaCallbacks>();
        callbacks->guards.reserve(layout.events.size());
        callbacks->watches.reserve(layout.events.size());
        std::vector<kernel::NbaEventItem> items;
        items.reserve(layout.events.size());
        for (const auto& item : layout.events)
            std::visit(
                [&](const auto& event) {
                    using T = std::decay_t<decltype(event)>;
                    const auto withGuard = [&](auto& bound) {
                        if (event.guard == sir::kNone) return;
                        bound.guard = &evalNbaGuard;
                        bound.guardFrame = &callbacks->guards.emplace_back(
                            NbaInvocation{&origin, event.guard, &in});
                    };
                    if constexpr (std::is_same_v<T, sir::NbaSlotEvent>) {
                        const auto& p = event.part;
                        kernel::WaitItem bound{
                            {kernelSlot(p.slot), p.firstElem, p.numElems, p.lsb, p.width},
                            kernelEdge(event.edge)};
                        withGuard(bound);
                        items.emplace_back(bound);
                    } else if constexpr (std::is_same_v<T, sir::NbaNamedEvent>) {
                        kernel::NamedValueWaitItem bound{{value(operand(event.value)).a}};
                        withGuard(bound);
                        items.emplace_back(bound);
                    } else {
                        kernel::MonitorSpec bound;
                        staticReadsOf(bodyOf(event.watch), bound);
                        const auto type = d_.subroutine(event.watch).returnType;
                        bound.width = sir::isIntegral(type) ? type.width : 64;
                        bound.domain = comparedDomain(type);
                        bound.stringValue = type.kind == sir::TypeKind::String;
                        bound.edge = kernelEdge(event.edge);
                        bound.eval = &evalNbaWatch;
                        auto& invocation = callbacks->watches.emplace_back(
                            NbaInvocation{&origin, event.watch, &in});
                        for (const auto id : event.indices)
                            invocation.arguments.push_back(chunks(operand(id)));
                        bound.frame = &invocation;
                        withGuard(bound);
                        items.emplace_back(std::move(bound));
                    }
                },
                item);
        auto* owner = callbacks.release();
        const auto registered = sched_.registerNbaEvent(origin.kernelId, payload.ticket, repeat,
                                                        items, {&NbaCallbacks::release, owner});
        if (!registered) {
            NbaCallbacks::release(owner);
            if (registered.error == kernel::NbaError::ResourceLimit)
                sched_.resourceLimit();
            else
                designError(origin, in, "event-NBA registration failed");
            return false;
        }
        drop.owned = false;  // Acceptance transfers cleanup, possibly synchronously.
        if (sched_.heapMonitorLimited()) {
            reportHeapMonitorLimit(instanceOf(d_.process(origin.process)), in.loc);
            return false;
        }
        return !sched_.ending();
    } catch (const std::bad_variant_access&) {
        fail(d_.process(origin.process), "invalid event-NBA SIR layout");
        return false;
    }

    /// Runs a process from where it stopped until it waits, returns or the
    /// simulation ends.
    /// Counts the instructions it runs in `steps` (vm.instrs).
    kernel::Status runProcess(Frame& f, std::uint64_t& steps, bool stopAtCaller = false) {
        const sir::Process& p = d_.process(f.process);
        // Woken at a join or wait fork: wait again until it is satisfied.
        if (f.forkState.waiting() && waitJoin(f)) return kernel::Status::Waiting;
        if (threadRows_) [[unlikely]]
            if (const auto stop = enterThread(f)) return *stop;
        const bool early = sir::sensitiveDuringExecution(p.kind, f.holding);
        if (early && !waitTriggers(f, p)) return kernel::Status::Stop;
        W4 ret{0, 0};
        for (;;) {
            if (f.dpiReturn) {
                if (f.calls.empty())
                    enter({bodyOfProcess(f.process), 0, f.varsId});
                else
                    enter({f.calls.back().body, 0, f.calls.back().varsId});
                const auto resumed = pumpDpi(f, std::move(f.dpiReturn), steps, 0);
                if (resumed != Exit::Entered) return static_cast<kernel::Status>(resumed);
            }
            Exit e = Exit::Ret;
            if (f.calls.empty()) {
                enter({bodyOfProcess(f.process), 0, f.varsId});
                e = runProcessBody(f, f.block, steps, ret);
            } else {
                Frame::TaskCall& c = f.calls.back();
                enter({c.body, 0, c.varsId});
                e = runProcessBody(f, c.block, steps, ret);
            }
            if (e == Exit::Entered) continue;  // a task was called
            if (e == Exit::Disabled && f.unwind.has_value()) {
                // The task calls a disable ended go, without their outputs.
                const Frame::Unwind u = *f.unwind;
                f.unwind.reset();
                while (f.calls.size() > u.calls) {
                    cancelDpi(f, f.calls.back().importer);
                    retire(f.calls.back().varsId);
                    f.calls.pop_back();
                }
                if (u.exit != sir::kNone) resumeAt(f) = u.exit;
                continue;
            }
            if (e != Exit::Ret) return static_cast<kernel::Status>(e);
            if (f.calls.empty()) break;
            if (!returnFromTask(f, steps)) return kernel::Status::Stop;
            if (stopAtCaller && f.calls.empty()) return kernel::Status::Done;
            if (f.roles != nullptr && f.calls.empty() &&
                sharedBody(f.process)->tokens[f.block.index() + 1])
                return static_cast<kernel::Status>(Exit::HandOver);
        }
        switch (p.kind) {
            case sir::ProcessKind::Cont:
            case sir::ProcessKind::Comb:
            case sir::ProcessKind::Latch:
            case sir::ProcessKind::Ff:
            case sir::ProcessKind::FfPlain:
            case sir::ProcessKind::CombAt:
                f.block = sir::kEntryBlock;
                if (!early && !waitTriggers(f, p)) return kernel::Status::Stop;
                return kernel::Status::Waiting;
            case sir::ProcessKind::Override:
                // Idle once it holds nothing, until override.start again.
                f.block = sir::kEntryBlock;
                if (f.holding && !early && !waitTriggers(f, p)) return kernel::Status::Stop;
                return kernel::Status::Waiting;
            case sir::ProcessKind::Postponed:
                // Runs again from its start, each time the kernel runs it.
                f.block = sir::kEntryBlock;
                return kernel::Status::Waiting;
            default: return kernel::Status::Done;
        }
    }

    /// How running a body stops: like kernel::Status, or at its ret.
    enum class Exit : std::uint8_t {
        Waiting = static_cast<std::uint8_t>(kernel::Status::Waiting),
        Error = static_cast<std::uint8_t>(kernel::Status::Error),
        Stop = static_cast<std::uint8_t>(kernel::Status::Stop),
        Killed = static_cast<std::uint8_t>(kernel::Status::Killed),
        HandOver = 0xfb,  ///< Generated code goes on at f.block (RUNTIME_ABI 4.3).
        Watched = 0xfc,   ///< The words stop before watchedWord_.
        Disabled = 0xfd,  ///< A disable sends the frame to f.unwind.
        Entered = 0xfe,   ///< call.task made a new innermost call.
        Ret = 0xff,
    };

    /// A settled report or final call may start after its owner ended. A
    /// transfer stops only on cancellation newly requested by its callbacks.
    struct TransferProgress {
        Interpreter& vm;
        Frame& frame;
        bool ending = vm.sched_.ending();
        bool finished = frame.finished;
        bool stopped = vm.sched_.programStopped(frame.kernelId);
        Exit state() const {
            if (!ending && vm.sched_.ending()) return Exit::Stop;
            if ((!finished && frame.finished) ||
                (!stopped && vm.sched_.programStopped(frame.kernelId)))
                return Exit::Killed;
            return Exit::Ret;
        }
    };

    const kirima_model_body* waitingCaller(sir::ProcessId id) const {
        return id.index() < options_.waitingCallers.size() ? options_.waitingCallers[id.index()]
                                                           : nullptr;
    }

    static void bindWaitingCaller(Frame& f, const kirima_model_body& body) {
        f.ordinaryNative = body.resume;
        f.mixed = std::make_unique<kirima_shared_activation>(kirima_shared_activation{
            {kirima_get_kernel_api(), f.kernelId.index(), 0, f.vars.data(), nullptr}, 0, 0});
    }

    void disposeMixed(Frame& f) {
        if (!f.mixed) return;
        const auto p = f.process.index();
        if (auto dispose = options_.waitingCallers[p]->dispose)
            dispose(kernel::toC(context_), &f.mixed->base);
        f.mixed.reset();
    }

    kernel::Status resumeVmTask(Frame& f, uint64_t& steps) {
        const auto before = steps;
        const auto result = runProcess(f, steps, true);
        if (auto* counts = f.tierCounts) {
            ++counts->vmEntries;
            counts->vmInstructions += steps - before;
        }
        return result;
    }

    kernel::Status enterMixedTask(Frame& f, uint32_t process, uint32_t block,
                                  std::span<const W4> inputs, uint64_t& steps) {
        const auto& blocks = d_.process(f.process).blocks;
        if (&f != running_ || !f.mixed || f.kernelId.index() != process || f.finished ||
            !f.calls.empty() || block != f.block.index() || block >= blocks.size())
            return kernel::Status::Error;
        const auto& site = blocks[block].instrs.back();
        if (site.op != Op::CallTask || f.mixed->base.continuation != site.operands.back().id + 1)
            return kernel::Status::Error;
        const auto& task = d_.subroutine(site.operands.front().asSubroutine());
        if (!task.automatic || !task.mayWait || inputs.size() != task.params.size())
            return kernel::Status::Error;
        for (size_t i = 0; i < inputs.size(); ++i) {
            const auto& param = task.params[i];
            const auto type = param.type;
            if (param.dir != sir::Direction::Input || param.frameVar == sir::kNone ||
                !sir::isIntegral(type) || type.width > 64 || sir::isArrayParam(task, param, d_))
                return kernel::Status::Error;
            const auto cell = inputs[i];
            if (((cell.a | cell.b) & ~kernel::mask(type.width)) ||
                ((options_.approximateTwoState || !sir::isFourState(type)) && cell.b))
                return kernel::Status::Error;
        }
        enter({bodyOfProcess(f.process), 0, f.varsId});
        const auto status = enterTask(f, site, {}, inputs);
        if (status != Exit::Entered) return static_cast<kernel::Status>(status);
        return resumeVmTask(f, steps);
    }

    struct MixedDispatch {
        Frame& frame;
        uint64_t& steps;
        static kirima_status call(void* target, uint32_t process, uint32_t block, const W4* inputs,
                                  uint32_t count) noexcept {
            auto& dispatch = *static_cast<MixedDispatch*>(target);
            auto& vm = *dispatch.frame.vm;
            try {
                return static_cast<kirima_status>(vm.enterMixedTask(
                    dispatch.frame, process, block, {inputs, count}, dispatch.steps));
            } catch (const StorageFailure& failure) {
                vm.frameStatus(failure.error);
            } catch (const std::bad_alloc&) {
                vm.sched_.outOfMemory();
            } catch (const std::length_error&) {
                vm.sched_.outOfMemory();
            } catch (...) {
                // The host reports a failed transfer after the generated caller returns.
                return KIRIMA_ERROR;
            }
            return KIRIMA_STOP;
        }
    };

    kernel::Status resumeMixed(Frame& f, uint64_t& steps) {
        if (const auto* body = sharedBody(f.process)) return resumeShared(f, *body, steps);
        if (!f.calls.empty()) {
            const auto task = resumeVmTask(f, steps);
            if (task != kernel::Status::Done) return task;
        }
        if (options_.tierCheck) return checkMixed(f, steps);
        MixedDispatch dispatch{f, steps};
        struct Restore {
            kernel::Context& ctx;
            kernel::Context::WaitingTaskDispatch previous;
            ~Restore() { ctx.waitingTask = previous; }
        } restore{context_, context_.waitingTask};
        context_.waitingTask = {&dispatch, &MixedDispatch::call};
        if (f.tierCounts) ++f.tierCounts->nativeCalls;
        const auto status = f.ordinaryNative(kernel::toC(context_), &f.mixed->base);
        if (status == KIRIMA_ERROR ||
            (status == KIRIMA_DONE && (!f.calls.empty() || f.mixed->base.continuation))) {
            if (!sched_.ending()) sched_.fail("invalid waiting task transfer");
            return kernel::Status::Error;
        }
        return static_cast<kernel::Status>(status);
    }

    /// An event control the reference VM registered, for the comparison of a
    /// generated entry that ends at its own wait.
    void checkedEventWait(std::uint32_t token) {
        detail::NativeCheck::Wait wait{.kind = detail::NativeCheck::Wait::Event, .token = token};
        if (items_.size() == 1 && monitors_.empty() && namedItems_.empty() && !items_[0].guard) {
            const auto& part = items_[0].part;
            wait.slot = part.slot.index();
            wait.firstElem = part.firstElem;
            wait.numElems = part.numElems;
            wait.lsb = part.lsb;
            wait.width = part.width;
            wait.edge = static_cast<std::uint32_t>(items_[0].edge);
        } else {
            wait.others =
                static_cast<std::uint32_t>(items_.size() + monitors_.size() + namedItems_.size());
        }
        nativeCheck_->registered(wait);
    }

    /// The generated body registered its own wait and returned. Record the
    /// block it resumes at, as the VM does, and report a delay past the
    /// largest time at that wait (RUNTIME_ABI.md 4.3).
    kernel::Status ownWait(Frame& f) {
        const auto token = f.mixed->base.continuation;
        const auto& sites = ownWaitSites_[f.process.index()];
        if (token == 0 || token > sites.size() || !sites[token - 1]) {
            if (!sched_.ending()) sched_.fail("invalid generated wait");
            return kernel::Status::Error;
        }
        f.block = sir::BlockId{token - 1};
        if (sched_.takeOverflow()) {
            designError(f, *sites[token - 1], "the delay takes the time past the largest time");
            return kernel::Status::Error;
        }
        return kernel::Status::Waiting;
    }

    kernel::Status checkMixed(Frame& f, uint64_t& steps) {
        detail::NativeCheck check{store_};
        for (;;) {
            const auto block = f.block.index();
            const auto token = f.mixed->base.continuation;
            check.reset(nativeBudgets_[f.process.index()], f.vars);
            enter({bodyOfProcess(f.process), 0, f.varsId});
            W4 ret{};
            const auto before = steps;
            Exit segment;
            {
                struct Restore {
                    detail::NativeCheck*& active;
                    detail::NativeCheck* previous;
                    ~Restore() { active = previous; }
                } restore{nativeCheck_, std::exchange(nativeCheck_, &check)};
                segment = runProcessBody(f, f.block, steps, ret);
            }
            if (auto* counts = f.tierCounts) {
                ++counts->checkVmEntries;
                counts->checkVmInstructions += steps - before;
                ++counts->checkNativeCalls;
            }
            const bool transfer = segment == Exit::Entered;
            const auto expected = transfer               ? KIRIMA_STOP
                                  : segment == Exit::Ret ? KIRIMA_DONE
                                                         : static_cast<kirima_status>(segment);
            const auto actual =
                check.evaluate(f.ordinaryNative, f.kernelId.index(), nullptr, token);
            if (const auto mismatch = check.codeMismatch(f.process.index()); !mismatch.empty()) {
                sched_.fail(mismatch);
                return kernel::Status::Error;
            }
            if (actual != expected || !check.matchesFrame(f.vars) ||
                ((!f.vars.empty() || nativeBudgets_[f.process.index()].checkBranches) &&
                 !check.matchesBranches()) ||
                check.mismatch()) {
                sched_.fail("tier-check waiting caller mismatch in process " +
                            std::to_string(f.process.index()) + " block " + std::to_string(block));
                return kernel::Status::Error;
            }
            if (!transfer) return static_cast<kernel::Status>(expected);
            f.mixed->base.continuation =
                d_.process(f.process).blocks[block].instrs.back().operands.back().id + 1;
            const auto task =
                enterMixedTask(f, f.kernelId.index(), block, check.taskInputs(), steps);
            if (task != kernel::Status::Done) return task;
        }
    }

    /// How many instructions a loop in generated code runs before it lets the
    /// host look for an interrupt.
    static constexpr std::uint64_t kLoopSlice = 4096;
    /// By process, a bound for the instructions that a shared body runs
    /// between two heads of loops, with the functions that it calls.
    std::vector<std::uint64_t> sharedSteps_;
    static constexpr std::uint64_t kFunctionSteps = 1U << 16U;  ///< At most, by the generator.

    [[nodiscard]] const SharedBody* sharedBody(sir::ProcessId id) const {
        if (id.index() >= options_.sharedBodies.size()) return nullptr;
        const auto& body = options_.sharedBodies[id.index()];
        return body.tokens.empty() ? nullptr : &body;
    }

    /// Whether the VM hands the body over before this block.
    [[nodiscard]] static bool stopsAt(const Frame& f, sir::BlockId b) {
        const auto role = f.roles[b.index()];
        return role == 2 || (role == 0 && f.stopsAtKept);
    }

    /// Runs a body in turns: generated code from the entries that have it, and
    /// the VM elsewhere, up to the head of a loop in generated code.
    kernel::Status resumeShared(Frame& f, const SharedBody& body, std::uint64_t& steps) {
        auto& token = f.mixed->base.continuation;
        // A disable may have moved a body that waited.
        if (token != 0) token = f.block.index() + 1;
        // While the body runs, its limit covers both tiers. The caller counts
        // what the VM ran.
        struct Generated {
            std::uint64_t& steps;
            std::uint64_t count = 0;
            ~Generated() { steps -= count; }
        } generated{steps};
        // A task, a DPI call and a join finish where they began.
        bool interpret = !f.calls.empty() || f.dpiReturn || f.forkState.waiting();
        std::unique_ptr<detail::NativeCheck> check;
        for (;;) {
            // Near --max-steps the VM counts each instruction.
            const auto ahead = kLoopSlice + sharedSteps_[f.process.index()];
            const bool close = !kernel::stepsFit(steps, ahead, options_.maxSteps);
            if (std::exchange(interpret, false) || close || !body.tokens[token]) {
                token = 0;
                f.roles = body.blocks.data();
                f.stopsAtKept = false;
                const auto before = steps;
                const auto status = runProcess(f, steps);
                f.roles = nullptr;
                if (auto* counts = f.tierCounts) {
                    ++counts->vmEntries;
                    counts->vmInstructions += steps - before;
                }
                const bool handed = status == static_cast<kernel::Status>(Exit::HandOver);
                if (handed || status == kernel::Status::Waiting) token = f.block.index() + 1;
                if (!handed) return status;
                continue;
            }
            if (options_.tierCheck) {
                if (!check) check = std::make_unique<detail::NativeCheck>(store_);
                const auto status = checkShared(f, body, *check, steps);
                if (status != static_cast<kernel::Status>(Exit::HandOver)) return status;
                continue;
            }
            f.mixed->budget = kLoopSlice;
            f.mixed->steps = 0;
            if (f.tierCounts) ++f.tierCounts->nativeCalls;
            const auto status = f.ordinaryNative(kernel::toC(context_), &f.mixed->base);
            generated.count += f.mixed->steps;
            steps += f.mixed->steps;
            if (status == KIRIMA_WAITING) return ownWait(f);
            if (status != KIRIMA_DONE || token == 0) return static_cast<kernel::Status>(status);
            if (token > body.blocks.size()) {
                if (!sched_.ending()) sched_.fail("invalid generated hand-over");
                return kernel::Status::Error;
            }
            f.block = sir::BlockId{token - 1};
            if (sched_.takeInterrupt()) return kernel::Status::Stop;
        }
    }

    /// Runs one entry on the VM, up to where generated code stops at the
    /// latest, and compares generated code with it.
    kernel::Status checkShared(Frame& f, const SharedBody& body, detail::NativeCheck& check,
                               std::uint64_t& steps) {
        const auto block = f.block.index();
        auto& token = f.mixed->base.continuation;
        check.reset(nativeBudgets_[f.process.index()], f.vars);
        check.acceptWaits();
        enter({bodyOfProcess(f.process), 0, f.varsId});
        W4 ret{};
        const auto before = steps;
        Exit segment;
        {
            struct Restore {
                Frame& frame;
                detail::NativeCheck*& active;
                detail::NativeCheck* previous;
                ~Restore() {
                    active = previous;
                    frame.roles = nullptr;
                }
            } restore{f, nativeCheck_, std::exchange(nativeCheck_, &check)};
            f.roles = body.blocks.data();
            f.stopsAtKept = true;
            segment = runProcessBody(f, f.block, steps, ret);
        }
        if (auto* counts = f.tierCounts) {
            ++counts->checkVmEntries;
            counts->checkVmInstructions += steps - before;
            ++counts->checkNativeCalls;
        }
        // Generated code looks for an interrupt only between its calls.
        if (check.interrupted()) return static_cast<kernel::Status>(segment);
        const bool handed = segment == Exit::HandOver;
        if (handed) check.handedOver(f.block.index() + 1);
        // A registered wait ends the entry; a delay past the largest time then
        // makes the reference an error after that same boundary.
        const bool waited = check.waited();
        const auto expected = waited ? KIRIMA_WAITING
                              : handed || segment == Exit::Ret
                                  ? KIRIMA_DONE
                                  : static_cast<kirima_status>(segment);
        const auto actual = check.evaluate(f.ordinaryNative, f.kernelId.index(), nullptr, token);
        if (const auto mismatch = check.codeMismatch(f.process.index()); !mismatch.empty()) {
            sched_.fail(mismatch);
            return kernel::Status::Error;
        }
        const bool counted = expected == KIRIMA_WAITING || expected == KIRIMA_DONE;
        const char* differs = actual != expected                           ? "result"
                              : !check.matchesFrame(f.vars)                ? "frame"
                              : check.mismatch()                           ? "effects"
                              : counted && check.steps() != steps - before ? "steps"
                                                                           : nullptr;
        if (differs != nullptr) {
            sched_.fail("tier-check shared body mismatch (" + std::string{differs} +
                        ") in process " + std::to_string(f.process.index()) + " block " +
                        std::to_string(block));
            return kernel::Status::Error;
        }
        token = handed || segment == Exit::Waiting ? f.block.index() + 1 : 0;
        return segment == Exit::Ret ? kernel::Status::Done : static_cast<kernel::Status>(segment);
    }

    /// Where the innermost activation of a frame goes on after a wait.
    static sir::BlockId& resumeAt(Frame& f) {
        return f.calls.empty() ? f.block : f.calls.back().block;
    }

    /// The end of a task called with call.task: outputs and inouts back to
    /// the caller's places (4.9.7), then the call is gone.
    bool returnFromTask(Frame& f, std::uint64_t& steps) {
        if (threadRows_) [[unlikely]]
            if (!leaveRoutine(f)) return false;
        CollectionHold transport{*this};
        Frame::TaskCall c = std::move(f.calls.back());
        f.calls.pop_back();
        NativeRoots native{*this, f, c.varsId};
        try {
            const sir::Subroutine& s = subOf(c.body);
            auto outs = readOuts(c.body, s, c.varsId);
            while (!f.scopes.empty() && f.scopes.back().calls > f.calls.size())
                f.scopes.pop_back();
            if (c.importer) {
                auto pending = std::move(c.importer);
                const auto& r = pending->fiber->request();
                DpiActivation active{*this,         f,     d_.process(f.process),
                                     pending->site, steps, true,
                                     true,          false, pending->returnedStrings};
                const auto reply =
                    finishDpiExport(active, s, r.name, r.signature, r.arguments, outs, {});
                native.clear();
                retire(c.varsId);
                c.varsId = sir::kNone;
                if (active.failed) return false;
                if (f.calls.empty())
                    enter({bodyOfProcess(f.process), 0, f.varsId});
                else
                    enter({f.calls.back().body, 0, f.calls.back().varsId});
                return pumpDpi(f, std::move(pending), steps, reply) == Exit::Entered;
            }
            const bool copied = f.calls.empty()
                                    ? writeOuts(f, *c.site, c.body, s, c.site->operands, outs,
                                                f.varsId, bodyOfProcess(f.process))
                                    : writeOuts(f, *c.site, c.body, s, c.site->operands, outs,
                                                f.calls.back().varsId, f.calls.back().body);
            native.clear();
            retire(c.varsId);
            return copied;
        } catch (...) {
            native.clear();
            try {
                if (c.varsId != sir::kNone) retire(c.varsId);
            } catch (...) {
                sched_.resourceLimit();
            }
            throw;
        }
    }

    /// call.task: copies the inputs in and makes the call the innermost
    /// one; the caller goes on at the block the instruction names. Stops
    /// before publication if copy-in fails or a callback cancels the call.
    Exit enterTask(Frame& f, const sir::Instr& in, std::unique_ptr<sir::Instr> owned = {},
                   std::optional<std::span<const W4>> inputCells = {},
                   std::vector<std::vector<W4>>* foreignInputs = nullptr) {
        CollectionHold transport{*this};
        if (tooDeep(f, in)) return Exit::Error;
        const auto& ops = in.operands;
        const sir::Subroutine& s = d_.subroutines[ops[0].id];
        kernel::reserveMore(f.calls);
        Frame::TaskCall c;
        c.body = bodyOf(ops[0].asSubroutine());
        c.ownedSite = std::move(owned);
        c.site = &in;
        c.children = f.forkState.births();
        c.vars = newVars(c.body);
        std::vector<std::vector<W4>> args;
        if (foreignInputs) {
            args = std::move(*foreignInputs);
        } else if (inputCells) {
            args.reserve(inputCells->size());
            for (auto cell : *inputCells)
                args.push_back({cell});
        } else {
            args = readArgs(s, ops);
        }
        detail::EventTransfers inputPins{events_, heap_.memoryResource()};
        detail::ObjectTransfers objectInputs{heap_};
        if (!objectStatus(f, in, objectInputs.retainArguments(s.params, args))) return Exit::Error;
        if (!eventStatus(f, in, inputPins.retainArguments(args, eventParameters_[c.body.index()])))
            return Exit::Error;
        c.varsId = enroll(c.vars, c.body);
        NativeRoots native{*this, f, c.varsId};
        try {
            const auto bound = bindArgs(f, c.body, s, args, c.varsId);
            if (bound != Exit::Ret) {
                native.clear();
                retire(c.varsId);
                return bound;
            }
        } catch (...) {
            native.clear();
            retire(c.varsId);
            throw;
        }
        resumeAt(f) = ops.back().asBlock();
        f.calls.push_back(std::move(c));
        if (threadRows_) [[unlikely]]
            enterRoutine(f, f.calls.back().body, f.calls.back().varsId, takeCall(in));
        return Exit::Entered;
    }

    // --- Frames and arguments (SIR_SPEC.md 7.4, 8) ---

    /// The frame variables of a new activation of a body: a subroutine's at
    /// their defaults, a process's at 0 until its declarations run; array
    /// elements at their defaults.
    /// The frame variables of a body as they stand at its start. The words that
    /// follow from the types alone are made at the first call and copied; a
    /// default of --init-values may be drawn, so each call makes its own.
    std::vector<W4> newVars(BodyId body) {
        auto& made = startVars_[body.index()];
        if (!made) made = startVars(body);
        std::vector<W4> vars = made->words;
        for (const auto i : made->drawn) {
            const auto& row = bodyFrame(body)[i];
            const Layout& l = layouts_[body.index()];
            for (std::uint64_t e = 0; e < sir::elementCount(row); ++e)
                fillSourceDefault(&vars[l.offset[i] + e * l.chunks[i]], row.type);
        }
        return vars;
    }
    StartVars startVars(BodyId body) const {
        const auto& frame = bodyFrame(body);
        const Layout& l = layouts_[body.index()];
        StartVars made{std::vector<W4>(l.size, W4{0, 0}), {}};
        for (std::uint32_t i = 0; i < frame.size(); ++i) {
            if (frame[i].home != sir::FrameHome::Ordinary) continue;
            if (frame[i].defaultInit) {
                made.drawn.push_back(i);
                continue;
            }
            const bool array = !frame[i].dims.empty() && frame[i].type.kind != sir::TypeKind::Ref;
            if (!array && !isSubBody(body)) continue;
            const std::uint64_t n = array ? sir::elementCount(frame[i]) : 1;
            for (std::uint64_t e = 0; e < n; ++e)
                fillDefault(&made.words[l.offset[i] + e * l.chunks[i]], frame[i].type);
        }
        return made;
    }

    /// Gives an activation's frame variables a number for refs.
    VarsId acquireVarSet() {
        VarsId id{0};
        if (freeVarSets_.empty()) {
            if (varSets_.size() >= sir::kNone)
                throw StorageFailure{kernel::ActivationError::ResourceLimit};
            id = VarsId{static_cast<std::uint32_t>(varSets_.size())};
            // retire() must not allocate, so the free list has room for every
            // set. The capacity at least doubles: reserving the exact size
            // here would move the whole list for each new set.
            if (const std::size_t need = varSets_.size() + 1; need > freeVarSets_.capacity())
                freeVarSets_.reserve(std::max(need, freeVarSets_.capacity() * 2));
            varSets_.emplace_back();
        } else {
            id = freeVarSets_.back();
            freeVarSets_.pop_back();
        }
        return id;
    }

    VarsId enroll(std::vector<W4>& vars, BodyId body, Environment::Pointer environment = {}) {
        if (!environment && environmentNeeded_[body.index()]) {
            auto created = Environment::root(activations_, plans_[body.index()]);
            if (!created) throw StorageFailure{created.error};
            environment = std::move(created.value);
        }
        const auto id = acquireVarSet();
        // retire has already released the previous activation's ownership.
        // Keep the new reference generation in place when reusing a row.
        auto& entry = varSets_[id.index()];
        entry.words = vars.data();
        entry.size = vars.size();
        entry.body = body;
        entry.live = true;
        entry.environment = std::move(environment);
        if (isSubBody(body) || !rootFourRows_[body.index()].empty()) initializeRoot(id, body);
        return id;
    }

    void initializeRoot(VarsId id, BodyId body) {
        // Root four-state storage includes implicit return values, even when
        // no output formal names them. Declarations then store their values.
        try {
            if (isSubBody(body)) {
                for (const auto& param : subOf(body).params) {
                    if (param.dir != sir::Direction::Output || param.frameVar == sir::kNone)
                        continue;
                    const auto& row = bodyFrame(body)[param.frameVar.index()];
                    if (row.home != sir::FrameHome::Scoped ||
                        (sir::isFourState(row.type) &&
                         row.activationScope == subOf(body).activation.root))
                        continue;
                    std::vector<W4> value(chunksOf(row.type));
                    fillDefault(value.data(), row.type);
                    for (std::uint64_t e = 0; e < sir::elementCount(row); ++e)
                        frameStatus(framePlace(body, id, param.frameVar, e).write(value));
                }
            }
            for (const auto rowId : rootFourRows_[body.index()]) {
                const auto& row = bodyFrame(body)[rowId.index()];
                std::vector<W4> value(chunksOf(row.type));
                for (std::uint64_t e = 0; e < sir::elementCount(row); ++e) {
                    if (row.defaultInit)
                        fillSourceDefault(value.data(), row.type);
                    else
                        fillDefault(value.data(), row.type);
                    frameStatus(framePlace(body, id, rowId, e).write(value));
                }
            }
        } catch (...) {
            retire(id);
            throw;
        }
    }

    Environment* environmentOf(VarsId id) const {
        return id.index() < varSets_.size() && varSets_[id.index()].live
                   ? varSets_[id.index()].environment.get()
                   : nullptr;
    }
    std::size_t activationDepth(VarsId id) const {
        const auto* environment = environmentOf(id);
        return environment != nullptr ? environment->active().size() : 0;
    }
    void finishValues(VarsId id) {
        if (id.index() < varSets_.size()) varSets_[id.index()].construction.reset();
        if (!references_.empty()) references_.release(id.index());
        if (auto* environment = environmentOf(id)) environment->finish();
    }
    void retire(VarsId id) {
        if (id.index() >= varSets_.size() || !varSets_[id.index()].live) return;
        finishValues(id);
        auto& row = varSets_[id.index()];
        const auto generation = row.referenceGeneration;
        row = {};
        // Never issue an old reference identity, even after the narrow
        // register generation is exhausted. Other frame rows remain reusable.
        if (generation < detail::OrdinaryReference::lastGeneration) {
            row.referenceGeneration = generation + 1;
            freeVarSets_.push_back(id);
        }
    }

    /// One value transport boundary for ordinary, owned and captured homes.
    detail::FrameValue framePlace(BodyId body, VarsId vars, sir::FrameVarId fv,
                                  std::uint64_t element = 0, bool initializeBinding = false) const {
        const Layout& l = layouts_[body.index()];
        const auto& row = bodyFrame(body)[fv.index()];
        const std::uint32_t width = sir::isIntegral(row.type)                   ? row.type.width
                                    : row.type.kind == sir::TypeKind::ShortReal ? 32
                                                                                : 64;
        if (row.home != sir::FrameHome::Ordinary) {
            auto* environment = environmentOf(vars);
            if (environment == nullptr || element > UINT32_MAX) return {{}, 0};
            if (row.type.kind == sir::TypeKind::Ref) {
                auto ref = environment->reference(fv);
                if (!ref) {
                    frameStatus(ref.error);
                    return {{}, 0};
                }
                if (ref.value.readonly) ref.value.token.b |= readonlyRefFlag;
                return detail::FrameValue::reference(ref.value.token);
            }
            const auto binding = environment->binding(fv);
            if (!binding) {
                frameStatus(binding.error);
                return {{}, 0};
            }
            return {activations_, sched_, binding.value, static_cast<std::uint32_t>(element),
                    width};
        }
        const auto& set = varSets_[vars.index()];
        const auto offset = l.wordOf(fv) + element * l.chunksOfVar(fv);
        if (!set.live || offset > set.size || l.chunksOfVar(fv) > set.size - offset) return {{}, 0};
        if (initializeBinding && row.type.kind != sir::TypeKind::Ref) return {{}, 0};
        return {{set.words + offset, l.chunksOfVar(fv)}, width, row.readonly && !initializeBinding};
    }
    detail::FrameValue framePlace(sir::FrameVarId fv, std::uint64_t element = 0) const {
        return framePlace(act_.body, act_.varsId, fv, element);
    }
    void frameStatus(kernel::ActivationError error) const noexcept {
        if (error == kernel::ActivationError::ResourceLimit) {
            sched_.resourceLimit();
        } else if (error != kernel::ActivationError::None) {
            // This diagnostic can run inside a C service's exception handler.
            try {
                sched_.fail("invalid VM frame storage access");
            } catch (const std::bad_alloc&) {
                sched_.outOfMemory();
            } catch (const std::length_error&) {
                sched_.outOfMemory();
            }
        }
    }
    void readFrame(sir::FrameVarId fv, std::uint64_t element, std::span<W4> out) const {
        frameStatus(framePlace(fv, element).read(out));
    }
    void writeFrame(sir::FrameVarId fv, std::uint64_t element, std::span<const W4> value) {
        frameStatus(framePlace(fv, element).write(value));
    }
    W4 frameElem(sir::FrameVarId fv, std::uint64_t element) const {
        W4 out{};
        const auto& row = bodyFrame(act_.body)[fv.index()];
        const auto width = sir::isIntegral(row.type) ? std::min(64U, row.type.width)
                           : row.type.kind == sir::TypeKind::ShortReal ? 32
                                                                       : 64;
        frameStatus(framePlace(fv, element).read({&out, 1}, 0, width));
        return out;
    }
    W4 frameVar(sir::FrameVarId fv) const { return frameElem(fv, 0); }

    /// The object of a handle in a frame or a temp, and the property that a
    /// word of the compact form names.
    kernel::ObjectToken objectOf(W4 value) const {
        return {value.a, value.a == 0 ? nullptr : &heap_};
    }
    static sir::ClassFieldId propertyOf(const ScalarCode& word) {
        return {sir::ClassId{word.slot}, word.element};
    }
    W4* scalarFrameWord(const ScalarCode& word) const {
        if (!word.directFrame || act_.varsId.index() >= varSets_.size()) return nullptr;
        const auto& set = varSets_[act_.varsId.index()];
        return set.live && word.element < set.size ? set.words + word.element : nullptr;
    }

    void writeFrame(sir::FrameVarId fv, W4 value, std::uint64_t element = 0) {
        writeFrame(fv, element, {&value, 1});
    }
    /// A clipped part commits only its selected range, with no synthetic
    /// read of the previous value or per-chunk intermediate notification.
    void writeFrameBits(detail::FrameValue place, std::uint32_t targetWidth,
                        std::optional<std::int64_t> pos, std::span<const W4> value,
                        std::uint32_t valueWidth, std::uint32_t parentLsb,
                        std::uint32_t parentWidth) {
        if (!pos) return;
        const auto at = kernel::inside(*pos, valueWidth, targetWidth, parentLsb, parentWidth);
        if (!at) return;
        W4 narrow{};
        std::vector<W4> wide;
        W4* part = at->n <= 64 ? &narrow : (wide.resize(kernel::wide::chunks(at->n)), wide.data());
        kernel::wide::bits(part, at->n, value.data(), valueWidth, at->skip);
        frameStatus(place.write({part, kernel::wide::chunks(at->n)}, at->lo, at->n));
    }

    /// The elements of an array argument, read in the running body: a run
    /// of elements of a slot, or an array frame variable; each element's
    /// chunks in order.
    std::vector<W4> readArray(const Operand& o) {
        std::vector<W4> out;
        if (o.kind == Operand::Kind::Slot) {
            const std::uint32_t c = chunksOf(d_.slot(o.asSlot()).type);
            const std::uint64_t n =
                o.numElems != 0 ? o.numElems : sir::elementCount(d_.slot(o.asSlot()));
            out.resize(n * c);
            for (std::uint64_t e = 0; e < n; ++e)
                readSlotWide(o.asSlot(), static_cast<std::uint32_t>(o.firstElem + e), 0, 0,
                             &out[e * c]);
            return out;
        }
        const Layout& l = layouts_[act_.body.index()];
        const std::uint64_t n = sir::elementCount(bodyFrame(act_.body)[o.asFrame().index()]);
        const auto c = l.chunksOfVar(o.asFrame());
        out.resize(n * c);
        for (std::uint64_t e = 0; e < n; ++e)
            readFrame(o.asFrame(), e, {out.data() + e * c, c});
        return out;
    }

    /// What each argument passes in, read in the caller before anything is
    /// written: a ref, an array's elements, or a value (none for an
    /// output), as chunks.
    std::vector<std::vector<W4>> readArgs(const sir::Subroutine& s,
                                          const std::vector<Operand>& ops) {
        std::vector<std::vector<W4>> args(s.params.size());
        for (std::size_t i = 0; i < s.params.size(); ++i) {
            const sir::Param& prm = s.params[i];
            const Operand& o = ops[1 + i];
            if (sir::isRefParam(prm)) {
                auto reference = value(o);
                if (prm.dir == sir::Direction::ConstRef) reference.b |= readonlyRefFlag;
                args[i].push_back(reference);
            } else if (prm.dir == sir::Direction::Output) {
                continue;
            } else if (sir::isArrayParam(s, prm, d_)) {
                args[i] = readArray(o);
            } else {
                args[i].resize(chunksOf(prm.type));
                readOperand(o, args[i].data(), chunksOf(prm.type));
            }
        }
        return args;
    }

    /// Copies the arguments into the callee's formals (4.9.7). A static
    /// output keeps its value.
    Exit bindArgs(Frame& f, BodyId body, const sir::Subroutine& s,
                  const std::vector<std::vector<W4>>& args, VarsId vars) {
        const TransferProgress progress{*this, f};
        const Layout& l = layouts_[body.index()];
        for (std::size_t i = 0; i < s.params.size(); ++i) {
            const sir::Param& prm = s.params[i];
            if (args[i].empty()) continue;  // an output
            if (prm.frameVar == sir::kNone) {
                const std::uint32_t c = chunksOf(d_.slot(prm.slot).type);
                for (std::size_t e = 0; e * c < args[i].size(); ++e) {
                    writeSlotWide(prm.slot, static_cast<std::uint32_t>(e), 0, 0, &args[i][e * c]);
                    if (const auto state = progress.state(); state != Exit::Ret) return state;
                }
            } else {
                const auto c = l.chunksOfVar(prm.frameVar);
                for (std::size_t e = 0; e * c < args[i].size(); ++e) {
                    const auto error = framePlace(body, vars, prm.frameVar, e, sir::isRefParam(prm))
                                           .write({args[i].data() + e * c, c});
                    frameStatus(error);
                    if (error != kernel::ActivationError::None) return Exit::Error;
                    if (const auto state = progress.state(); state != Exit::Ret) return state;
                }
            }
        }
        return Exit::Ret;
    }

    /// The values of the outputs and inouts at the callee's end, as chunks.
    std::vector<std::vector<W4>> readOuts(BodyId body, const sir::Subroutine& s,
                                          VarsId vars) const {
        const Layout& l = layouts_[body.index()];
        std::vector<std::vector<W4>> outs(s.params.size());
        for (std::size_t i = 0; i < s.params.size(); ++i) {
            const sir::Param& prm = s.params[i];
            if (!sir::copiesOutput(prm)) continue;
            if (prm.frameVar == sir::kNone) {
                const sir::Slot& slot = d_.slot(prm.slot);
                const std::uint32_t c = chunksOf(slot.type);
                const std::uint64_t n = sir::elementCount(slot);
                outs[i].resize(n * c);
                for (std::uint64_t e = 0; e < n; ++e)
                    readSlotWide(prm.slot, static_cast<std::uint32_t>(e), 0, 0, &outs[i][e * c]);
                continue;
            }
            const sir::FrameVar& fv = s.frame[prm.frameVar.index()];
            const std::uint64_t n = fv.dims.empty() ? 1 : sir::elementCount(fv);
            const auto c = l.chunksOfVar(prm.frameVar);
            outs[i].resize(n * c);
            for (std::uint64_t e = 0; e < n; ++e)
                frameStatus(
                    framePlace(body, vars, prm.frameVar, e).read({outs[i].data() + e * c, c}));
        }
        return outs;
    }

    /// Copies the outputs and inouts back to the caller's places like
    /// blocking assignments (4.9.7).
    bool writeOuts(Frame& f, const sir::Instr& site, BodyId callee, const sir::Subroutine& s,
                   const std::vector<Operand>& ops, const std::vector<std::vector<W4>>& outs,
                   VarsId callerVars, BodyId callerBody) {
        const TransferProgress progress{*this, f};
        detail::ObjectTransfers objectOutputs{heap_};
        if (!objectStatus(f, site, objectOutputs.retainArguments(s.params, outs))) return false;
        detail::EventTransfers outputPins{events_, heap_.memoryResource()};
        if (!eventStatus(f, site,
                         outputPins.retainArguments(outs, eventParameters_[callee.index()])))
            return false;
        const Layout& l = layouts_[callerBody.index()];
        for (std::size_t i = 0; i < s.params.size(); ++i) {
            if (outs[i].empty()) continue;
            const Operand& o = ops[1 + i];
            const std::uint32_t c = chunksOf(s.params[i].type);
            if (o.kind == Operand::Kind::Slot) {
                if (!sir::isArrayParam(s, s.params[i], d_)) {
                    writeSlotWide(o.asSlot(), o.firstElem, o.lsb, o.width, outs[i].data());
                    if (progress.state() != Exit::Ret) return false;
                    continue;
                }
                for (std::size_t e = 0; e * c < outs[i].size(); ++e) {
                    writeSlotWide(o.asSlot(), static_cast<std::uint32_t>(o.firstElem + e), 0, 0,
                                  &outs[i][e * c]);
                    if (progress.state() != Exit::Ret) return false;
                }
                continue;
            }
            const auto fc = l.chunksOfVar(o.asFrame());
            for (std::size_t e = 0; e * fc < outs[i].size(); ++e) {
                const auto error = framePlace(callerBody, callerVars, o.asFrame(), e)
                                       .write({outs[i].data() + e * fc, fc});
                frameStatus(error);
                if (error != kernel::ActivationError::None || progress.state() != Exit::Ret)
                    return false;
            }
        }
        return true;
    }

    // --- References (SIR_SPEC.md 8) ---

    /// Frame refs pack the activation in a's high half and its word in
    /// the low half; bit 0 of b is 1. Slot refs pack the slot in a's low
    /// half and the element above bit 0 of b. Actual container type + 1
    /// occupies bits 1..32 of b, or a's high half for a slot. Ordinary
    /// frames additionally carry the row generation in bits 33..59 of b.
    /// Cell refs use bit 63 of b, the cell token in a and layout + 1 in
    /// b's bits 1..32; bit 0 records whether its origin is local.
    /// A ref to word `at` of activation `vars`; nothing when the word's
    /// place does not fit the low half, which it would overrun into the
    /// activation's number.
    static constexpr std::uint64_t scopedRefFlag = std::uint64_t{1} << 61;
    static constexpr std::uint64_t readonlyRefFlag = std::uint64_t{1} << 62;
    static bool isScopedRef(W4 r) { return !isHeapRef(r) && (r.b & scopedRefFlag) != 0; }
    static bool readonlyRef(W4 r) { return (r.b & readonlyRefFlag) != 0; }
    std::optional<W4> frameRef(VarsId vars, std::uint64_t at) const {
        if (vars.index() >= varSets_.size() || !varSets_[vars.index()].live) return {};
        return detail::OrdinaryReference::make(vars.index(),
                                               varSets_[vars.index()].referenceGeneration, at);
    }
    bool liveOrdinary(W4 token) const {
        const auto index = token.a >> 32;
        if (index >= varSets_.size()) return false;
        const auto& row = varSets_[index];
        return detail::OrdinaryReference::matches(token, row.live, row.referenceGeneration);
    }
    /// The frame ref `words` words further on, on the same terms.
    std::optional<W4> refStep(W4 r, std::uint64_t words) {
        if (isScopedRef(r)) {
            const auto moved =
                references_.step(r.a, words, act_.varsId.index(), activationDepth(act_.varsId));
            if (!moved) {
                frameStatus(moved.error);
                return std::nullopt;
            }
            r.a = moved.value;
            return r;
        }
        if (!liveOrdinary(r) || words > UINT32_MAX - (r.a & UINT32_MAX)) return std::nullopt;
        auto moved =
            frameRef(VarsId{static_cast<std::uint32_t>(r.a >> 32)}, (r.a & 0xffffffffU) + words);
        if (moved) moved->b = r.b;  // Preserve the actual container type, if present.
        return moved;
    }
    static W4 slotRef(sir::SlotId s, std::uint32_t e) { return {s.index(), std::uint64_t{e} << 1}; }
    static bool isHeapRef(W4 r) { return (r.b >> 63) != 0; }
    // Heap reference kinds in bits 60..61. A missing queue cell still
    // warns only on a write. Its default can be a row, so its offset,
    // like that of a row element, counts bits (zero for a whole cell).
    static constexpr std::uint64_t rowElementRefFlag = std::uint64_t{1} << 60;
    static constexpr std::uint64_t propertyRefFlag = std::uint64_t{1} << 61;
    static constexpr std::uint64_t heapRefKind = rowElementRefFlag | propertyRefFlag;
    static constexpr std::uint64_t invalidQueueRefFlag = heapRefKind;
    static bool isPropertyRef(W4 r) {
        return isHeapRef(r) && (r.b & heapRefKind) == propertyRefFlag;
    }
    static bool isRowElementRef(W4 r) {
        return isHeapRef(r) && (r.b & heapRefKind) == rowElementRefFlag;
    }
    /// What ref.make gives for an element that its array does not have: a
    /// property's cell of no object, which reads the default of the type and
    /// ignores writes (SIR_SPEC.md 8). One of a container names its type in
    /// the place of a layout, at a word that no cell has.
    W4 missingElement(const sir::Instr& in, sir::Type type) {
        if (options_.boundsCheck) invalidBounds(in);
        W4 r{0, (std::uint64_t{1} << 63) | propertyRefFlag};
        if (sir::isContainer(type))
            r.b |= (std::uint64_t{heapPlan().containers()[type.detail.index()].index()} + 1) << 1 |
                   (refWordLimit - 1) << refWordShift;
        return r;
    }
    static bool missingContainer(W4 r) {
        return isPropertyRef(r) && r.a == 0 && refWord(r) == refWordLimit - 1;
    }
    static bool invalidQueueRef(W4 r) {
        return isHeapRef(r) && r.a == 0 && (r.b & heapRefKind) == invalidQueueRefFlag;
    }
    static bool isFrameRef(W4 r) { return !isHeapRef(r) && (r.b & 1U) != 0; }
    detail::FrameValue
    scopedPlace(detail::ScopedReferences::Result<detail::ScopedReferences::Selection> selected,
                bool readonly) const {
        if (!selected) {
            frameStatus(selected.error);
            return {{}, 0};
        }
        auto& at = selected.value;
        if (readonly) {
            const auto narrowed = activations_.readOnly(at.binding);
            if (!narrowed) {
                frameStatus(narrowed.error);
                return {{}, 0};
            }
            at.binding = narrowed.value;
        }
        return {activations_, sched_, at.binding, at.element, at.width, at.lsb};
    }
    detail::FrameValue refPlace(W4 r, std::uint64_t off, std::uint32_t width) const {
        if (isScopedRef(r))
            return scopedPlace(references_.resolve(r.a, off, width), readonlyRef(r));
        const auto index = r.a >> 32;
        if (!liveOrdinary(r)) return {{}, 0};
        const auto& vars = varSets_[index];
        const auto start = r.a & UINT32_MAX;
        if (off > vars.size || start > vars.size - off ||
            kernel::wide::chunks(width) > vars.size - off - start)
            return {{}, 0};
        return {{vars.words + start + off, kernel::wide::chunks(width)}, width, readonlyRef(r)};
    }
    detail::FrameValue refWordPlace(W4 r, std::uint64_t off) const {
        return isScopedRef(r) ? scopedPlace(references_.resolveWord(r.a, off), readonlyRef(r))
                              : refPlace(r, off, 64);
    }
    W4 refWord(W4 r, std::uint64_t off) const {
        W4 value{};
        frameStatus(refWordPlace(r, off).read({&value, 1}));
        return value;
    }
    void writeRefWord(W4 r, std::uint64_t off, W4 value) {
        frameStatus(refWordPlace(r, off).write({&value, 1}));
    }
    static sir::SlotId refSlot(W4 r) { return sir::SlotId{static_cast<std::uint32_t>(r.a)}; }
    static std::uint32_t refElem(W4 r) { return static_cast<std::uint32_t>(r.b >> 1); }

    // --- Typed container operands (SIR_SPEC.md 5.8) ---

    void rootContainer(std::uint64_t bits) {
        if (bits != 0) roots_.push_back(kernel::HeapRoot::container({bits}));
    }
    void rootObject(std::uint64_t bits) {
        if (bits != 0) roots_.push_back(kernel::HeapRoot::object({bits, &heap_}));
    }
    bool rootActivation(VarsId id) {
        if (id.index() >= varSets_.size() || !varSets_[id.index()].live) return false;
        if (!rootActivationsSeen_[id.index()]) {
            rootActivationsSeen_[id.index()] = true;
            rootActivations_.push_back(id);
        }
        return true;
    }
    bool rootReference(W4 ref) {
        if (isHeapRef(ref)) {
            if (ref.a != 0) roots_.push_back(kernel::HeapRoot::cell({ref.a}));
            return true;
        }
        if (isScopedRef(ref)) return static_cast<bool>(references_.resolveWord(ref.a, 0));
        if (!isFrameRef(ref)) return true;  // The typed slots are already roots.
        const VarsId vars{static_cast<std::uint32_t>(ref.a >> 32)};
        if (!liveOrdinary(ref) || (ref.a & UINT32_MAX) >= varSets_[vars.index()].size) return false;
        // An interior ref keeps its activation live. Trace its typed
        // fields, never arbitrary words that happen to resemble handles.
        return rootActivation(vars);
    }
    static bool rootPendingHandle(void* frame, kernel::ObjectFieldId field, W4 value) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        const auto& type = vm.d_.classes[field.declaring.index()].fields[field.index].type;
        try {
            if (!sir::isClass(type)) {
                vm.stringRoots_.push_back(value.a);
                return true;
            }
            const auto object =
                vm.heap_.wordObject(value, kernel::ObjectClassId{type.object.index()});
            if (!object) return false;
            vm.rootObject(object.value.bits);
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        } catch (const std::length_error&) {
            return false;
        }
    }
    static bool rootPendingValue(void* frame, kernel::SlotId slot,
                                 std::span<const std::uint64_t> values) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        const bool container = slot.index() < vm.heapSlots_.size() && vm.heapSlots_[slot.index()];
        const bool event =
            slot.index() < vm.eventKernelSlots_.size() && vm.eventKernelSlots_[slot.index()];
        const bool string =
            slot.index() < vm.stringKernelSlots_.size() && vm.stringKernelSlots_[slot.index()];
        const bool object =
            slot.index() < vm.objectKernelSlots_.size() && vm.objectKernelSlots_[slot.index()];
        if (!container && !event && !string && !object) return true;
        try {
            for (const auto value : values) {
                if (container) vm.rootContainer(value);
                if (object) vm.rootObject(value);
                if (event) vm.rootEvent(value);
                if (string) vm.stringRoots_.push_back(value);
            }
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        } catch (const std::length_error&) {
            return false;
        }
    }
    void collectionLimit(bool eventsOnly = false) noexcept {
        try {
            limitAt(heapInstance_, heapSite_,
                    eventsOnly   ? "event collection resource limit"
                    : heapReady_ ? "container collection resource limit"
                                 : "string collection resource limit");
        } catch (...) {
            // Failure to allocate the diagnostic must not escape the
            // kernel callback, or prevent the resource-limit result.
            sched_.resourceLimit();
        }
    }
    void collectAtInstruction(Frame& frame, const sir::Instr& instruction) noexcept {
        if (collectionHolds_ != 0 || collectingValues_ || !sched_.permitsTransientCollection())
            return;
        if (!(heapReady_ && heap_.underPressure()) && !(hasStrings_ && strings_.underPressure()))
            return;
        const auto previousSite = heapSite_;
        const auto previousInstance = heapInstance_;
        heapSite_ = instruction.loc;
        heapInstance_ = instanceOf(d_.process(frame.process));
        struct Collection {
            bool& active;
            ~Collection() { active = false; }
        } scope{collectingValues_};
        collectingValues_ = true;
        const At at(*this, here(frame, instruction));
        try {
            collectValues();
        } catch (const std::bad_alloc&) {
            collectionLimit();
        } catch (const std::length_error&) {
            collectionLimit();
        }
        heapSite_ = previousSite;
        heapInstance_ = previousInstance;
    }
    std::span<const std::uint64_t> rootWords(kernel::SlotId slot) const {
        // Managed slots use one storage word per element in the handle domain.
        const auto& layout = store_.layout(slot);
        return store_.domainWords(kernel::Domain::Handle).subspan(layout.offset, layout.elements);
    }
    bool allStringsStaticallyRooted() const {
        // If literals and a few static elements already account for every live
        // handle, tracing processes, references and pending work cannot reclaim
        // anything. A missing or duplicated handle never proves reachability.
        // Keep the normal collection path when updating the pressure watermark.
        if (strings_.underPressure()) return false;
        const auto live = strings_.stats().live;
        if (live == literalStrings_.size()) return true;
        std::array<std::uint64_t, 8> additional{};
        if (live < literalStrings_.size() || live - literalStrings_.size() > additional.size())
            return false;
        std::size_t count = 0, inspected = 0;
        for (const auto slot : stringSlots_) {
            for (const auto handle : rootWords(slot)) {
                if (++inspected > additional.size()) return false;
                const auto seen = std::span(additional).first(count);
                if (!handle || std::ranges::binary_search(literalStrings_, handle) ||
                    std::ranges::find(seen, handle) != seen.end() || strings_.get(handle).empty())
                    continue;
                additional[count++] = handle;
                if (literalStrings_.size() + count == live) return true;
            }
        }
        return false;
    }
    static void collectSafePoint(void* frame) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        if (vm.running_ != nullptr || vm.callDepth_ != 0) return;
        try {
            vm.sweepCallbackOrigins();
            if (!vm.heapReady_ && !vm.eventsReady_) {
                if (!vm.hasStrings_ || vm.allStringsStaticallyRooted()) return;
            }
            // Collection at safe points (RUNTIME_ABI.md 6, P7 W2): by default
            // only when the heap or the strings are under pressure, by the
            // thresholds that collectAtInstruction uses. The event registry
            // is collected with them, and before physical growth as before.
            if (vm.context_.collection() == kernel::Context::Collection::Pressure &&
                !(vm.heapReady_ && vm.heap_.underPressure()) &&
                !(vm.hasStrings_ && vm.strings_.underPressure()))
                return;
            vm.collectValues();
        } catch (const std::bad_alloc&) {
            vm.collectionLimit();
        } catch (const std::length_error&) {
            vm.collectionLimit();
        }
    }
    void rootEvent(std::uint64_t bits) {
        if ((bits >> 32) != 0) eventRoots_.push_back({bits});
    }
    static void rootHeapEvent(void* frame, std::uint64_t bits) {
        auto& vm = *static_cast<Interpreter*>(frame);
        try {
            if ((bits >> 32) != 0) vm.heapEventRoots_.push_back({bits});
        } catch (...) {
            vm.rootPublicationFailed_ = true;
        }
    }
    static bool publishString(void* frame, std::uint64_t value) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        try {
            vm.stringRoots_.push_back(value);
            return true;
        } catch (const std::bad_alloc&) {
            vm.rootPublicationFailed_ = true;
        } catch (const std::length_error&) {
            vm.rootPublicationFailed_ = true;
        }
        return false;
    }
    static bool publishTemporary(void* frame, detail::ValueTemporaries::Kind kind,
                                 W4 value) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        try {
            using Kind = detail::ValueTemporaries::Kind;
            if (kind == Kind::String) return publishString(frame, value.a);
            if (kind == Kind::Container) vm.rootContainer(value.a);
            if (kind == Kind::Object) {
                if (value.b != 0) return false;
                vm.rootObject(value.a);
            }
            if (kind == Kind::Reference && (value.a != 0 || value.b != 0)) {
                if (isScopedRef(value)) {
                    const auto selected = vm.references_.resolveWord(value.a, 0);
                    // A scoped ticket is nonowning and is retired on scope
                    // unwind. Its unused SSA alias then names no live value.
                    return selected || selected.error == kernel::ActivationError::InvalidBinding;
                }
                return vm.rootReference(value);
            }
            return true;
        } catch (const std::bad_alloc&) {
            vm.rootPublicationFailed_ = true;
        } catch (const std::length_error&) {
            vm.rootPublicationFailed_ = true;
        }
        return false;
    }
    static kernel::ManagedEventError enumerateEvents(const void* raw,
                                                     kernel::ManagedEventRoots& roots) noexcept {
        const auto& vm = *static_cast<const Interpreter*>(raw);
        const auto publish = [&](std::span<const kernel::ManagedEventToken> tokens) {
            for (const auto token : tokens) {
                const auto status = roots.add(token);
                if (status != kernel::ManagedEventError::None) return status;
            }
            return kernel::ManagedEventError::None;
        };
        const auto events = std::span(vm.eventRoots_);
        if (const auto status = publish(events.first(vm.heapEventOffset_));
            status != kernel::ManagedEventError::None)
            return status;
        if (const auto status = publish(vm.heapEventRoots_);
            status != kernel::ManagedEventError::None)
            return status;
        return publish(events.subspan(vm.heapEventOffset_));
    }
    /// Collects, and again once an application has heard of what goes.
    void collectValues() {
        collectRoots();
        while (vpi_.objectsUnused())
            collectRoots();
        heap_.announceCleared();
    }
    void collectRoots(bool eventsOnly = false) {
        roots_.clear();
        eventRoots_.clear();
        stringRoots_.clear();
        rootPublicationFailed_ = false;
        if (!eventsOnly && hasStrings_) {
            stringRoots_.assign(literalStrings_.begin(), literalStrings_.end());
            for (const auto slot : stringSlots_)
                for (const auto handle : rootWords(slot))
                    stringRoots_.push_back(handle);
            if (!activations_.visitStringRoots(&publishString, this) ||
                !sched_.visitMonitorStrings(&publishString, this)) {
                if (rootPublicationFailed_) throw std::bad_alloc{};
                sched_.fail("invalid typed string roots");
                return;
            }
        }
        if (eventsReady_)
            for (const auto slot : eventSlots_)
                for (const auto handle : rootWords(slot))
                    rootEvent(handle);
        heapEventOffset_ = eventRoots_.size();
        // Events held by object fields (RUNTIME_ABI.md 6): every cell's event
        // words, a superset of those reachable objects hold. An unchanged
        // heap between collections holds the same typed words in the same order.
        if (eventsReady_ && heapReady_) {
            const auto revision = heap_.collectionRevision();
            if (!revision || revision != heapEventRevision_) {
                heapEventRoots_.clear();
                heapEventRevision_.reset();
                heap_.visitEventWords(&rootHeapEvent, this);
                if (rootPublicationFailed_) throw std::bad_alloc{};
                heapEventRevision_ = revision;
            }
        }
        rootActivations_.clear();
        rootActivationsSeen_.assign(varSets_.size(), false);
        if (!eventsOnly && !valueTemps_.visit(&publishTemporary, this)) {
            if (rootPublicationFailed_) throw std::bad_alloc{};
            sched_.fail("invalid typed temporary roots");
            return;
        }
        for (const auto* native = nativeRoots_; native != nullptr; native = native->previous)
            if (!rootActivation(native->vars)) {
                sched_.fail("invalid native activation at an event safe point");
                return;
            }
        for (const auto slot : rootSlots_)
            for (const auto handle : rootWords(slot))
                rootContainer(handle);
        for (const auto slot : objectSlots_)
            for (const auto handle : rootWords(slot))
                rootObject(handle);
        // Retained lexical extents are independent of live tier frames.
        // Reserve before the nonallocating typed-root visitor runs.
        std::size_t automaticRoots = 0;
        activations_.visitRoots(
            [](void* count, kernel::HeapRoot) noexcept { ++*static_cast<std::size_t*>(count); },
            &automaticRoots);
        if (automaticRoots > roots_.max_size() - roots_.size())
            throw std::length_error("automatic storage root capacity");
        const auto firstAutomaticRoot = roots_.size();
        roots_.resize(firstAutomaticRoot + automaticRoots);
        struct RootBuffer {
            std::span<kernel::HeapRoot> values;
            std::size_t next = 0;
        } automaticBuffer{std::span(roots_).subspan(firstAutomaticRoot)};
        activations_.visitRoots(
            [](void* frame, kernel::HeapRoot root) noexcept {
                auto& output = *static_cast<RootBuffer*>(frame);
                output.values[output.next++] = root;
            },
            &automaticBuffer);
        for (const Frame& f : frames_) {
            if (f.released || ((f.finished || sched_.finished(f.kernelId)) &&
                               !sched_.hasCallbackOrigins(f.kernelId)))
                continue;
            if (!rootActivation(f.varsId)) {
                sched_.fail("invalid activation at a heap safe point");
                return;
            }
            for (const auto& c : f.calls)
                if (!rootActivation(c.varsId)) {
                    sched_.fail("invalid task activation at a heap safe point");
                    return;
                }
        }
        for (const Deferred& call : deferred_) {
            const auto& params = d_.subroutine(call.subroutine).params;
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                for (const auto value : call.args[i]) {
                    if (sir::isRefParam(params[i]) || params[i].type.kind == sir::TypeKind::Ref) {
                        if (!rootReference(value)) {
                            sched_.fail("invalid deferred reference at a heap safe point");
                            return;
                        }
                    } else if (sir::isContainer(params[i].type))
                        rootContainer(value.a);
                    else if (sir::isClass(params[i].type))
                        rootObject(value.a);
                    else if (eventsReady_ && params[i].type.kind == sir::TypeKind::Event)
                        rootEvent(value.a);
                    else if (!eventsOnly && params[i].type.kind == sir::TypeKind::String)
                        stringRoots_.push_back(value.a);
                }
            }
        }
        // References may keep an otherwise finished activation alive.
        // Follow those edges iteratively, including cycles of refs.
        for (std::size_t i = 0; i < rootActivations_.size(); ++i) {
            const VarSet& vars = varSets_[rootActivations_[i].index()];
            const auto& fields = bodyFrame(vars.body);
            const auto& layout = layouts_[vars.body.index()];
            if (!eventsOnly)
                for (const auto field : layout.stringRoots)
                    for (std::uint64_t e = 0; e < sir::elementCount(fields[field]); ++e)
                        stringRoots_.push_back(
                            vars.words[layout.offset[field] + e * layout.chunks[field]].a);
            for (const auto field : layout.objectRoots)
                for (std::uint64_t e = 0; e < sir::elementCount(fields[field]); ++e)
                    rootObject(vars.words[layout.offset[field] + e].a);
            if (vars.environment) {
                struct ReferenceRoots {
                    Interpreter* vm;
                    bool valid = true, resource = false;
                } state{this};
                vars.environment->visitReferences(
                    [](void* raw, detail::BorrowedReference reference) noexcept {
                        auto& state = *static_cast<ReferenceRoots*>(raw);
                        try {
                            state.valid = state.vm->rootReference(reference.token) && state.valid;
                        } catch (const std::bad_alloc&) {
                            state.resource = true;
                        } catch (const std::length_error&) {
                            state.resource = true;
                        }
                    },
                    &state);
                if (state.resource) throw std::bad_alloc();
                if (!state.valid) {
                    sched_.fail("invalid captured reference at a heap safe point");
                    return;
                }
            }
            if (eventsReady_)
                for (const auto field : layout.eventRoots) {
                    const auto count = sir::elementCount(fields[field]);
                    for (std::uint64_t e = 0; e < count; ++e)
                        rootEvent(vars.words[layout.offset[field] + e * layout.chunks[field]].a);
                }
            for (const auto field : layout.roots) {
                const auto& fv = fields[field];
                const auto at = layout.offset[field];
                if (fv.type.kind == sir::TypeKind::Ref) {
                    if (!rootReference(vars.words[at])) {
                        sched_.fail("invalid frame reference at a heap safe point");
                        return;
                    }
                } else {
                    const auto count = fv.dims.empty() ? 1 : sir::elementCount(fv);
                    for (std::uint64_t e = 0; e < count; ++e)
                        rootContainer(vars.words[at + e].a);
                }
            }
        }
        if (!sched_.visitPendingValues(&rootPendingValue, this) ||
            !sched_.visitPendingHandles(&rootPendingHandle, this)) {
            collectionLimit(eventsOnly);
            return;
        }
        if (eventsReady_) {
            // At instruction points native fields, SSA and transfer pins
            // retain the complete currently implemented event value types.
            const kernel::ManagedEventRootProvider providers[] = {
                {this, &enumerateEvents}, activations_.eventRootProvider(), eventTemps_.provider()};
            events_.rootsChanged();
            const auto status = events_.collect(providers);
            if (status == kernel::ManagedEventError::ResourceLimit) {
                collectionLimit(eventsOnly);
                return;
            }
            if (status != kernel::ManagedEventError::None) {
                sched_.fail("invalid typed event root at a safe point");
                return;
            }
            activations_.acknowledgeEventRoots();
        }
        if (eventsOnly) return;
        const bool same = roots_.size() == publishedRoots_.size() &&
                          std::equal(roots_.begin(), roots_.end(), publishedRoots_.begin(),
                                     [](const auto& a, const auto& b) { return a == b; });
        if (!hasStrings_ && (!heapReady_ || (same && !heap_.needsCollection()))) return;
        // The completed trace covered these roots and their reachable edges.
        // A new collection or a mutation to either store invalidates it.
        if (hasStrings_ && heapReady_ && same && publishedHeapRevision_ &&
            publishedStringRevision_ && heap_.collectionRevision() == publishedHeapRevision_ &&
            strings_.collectionRevision() == publishedStringRevision_ &&
            stringRoots_ == publishedStringRoots_)
            return;
        if (hasStrings_ && strings_.beginCollection(stringRoots_) != kernel::StringError::None) {
            sched_.fail("invalid typed string root at a safe point");
            return;
        }
        struct StringCollection {
            kernel::Strings& strings;
            bool owned;
            ~StringCollection() {
                if (owned) strings.cancelCollection();
            }
        } stringsScope{strings_, hasStrings_};
        const kernel::HeapStringRoots stringEdges{
            [](void* raw, std::uint64_t token) noexcept {
                return static_cast<kernel::Strings*>(raw)->mark(token) == kernel::StringError::None;
            },
            &strings_};
        const auto status = heapReady_ ? heap_.collect(roots_, stringEdges) : kernel::HeapStatus{};
        if (status.error == kernel::HeapError::ResourceLimit) {
            collectionLimit();
            return;
        }
        if (!status) {
            sched_.fail("invalid typed root at a heap safe point");
            return;
        }
        if (hasStrings_) {
            strings_.finishCollection();
            if (heapReady_) {
                publishedHeapRevision_ = heap_.collectionRevision();
                publishedStringRevision_ = strings_.collectionRevision();
                if (publishedHeapRevision_ && publishedStringRevision_)
                    publishedStringRoots_.swap(stringRoots_);
                else
                    publishedStringRoots_.clear();
            }
        }
        publishedRoots_.swap(roots_);
    }

    // One source operation can touch several member containers (7.2.2).
    // Report a heap warning once at its source site (UNSPECIFIED_BEHAVIOR 4).
    void warnHeapOnce(const sir::Instr& in, std::string_view text) {
        if (diagnostics_.firstHeap({in.loc.file, in.loc.line, in.loc.column})) warnOnce(in, text);
    }

    bool reportStatus(Frame& f, const sir::Instr& in, kernel::RuntimeDiagnostic diagnostic) {
        using A = kernel::DiagnosticAction;
        if (diagnostic.action == A::Quiet) return true;
        if (diagnostic.action == A::Warn) {
            warnHeapOnce(in, diagnostic.text);
            return true;
        }
        const std::string text(diagnostic.text);
        if (diagnostic.action == A::Resource)
            limitAt(instanceOf(d_.process(f.process)), in.loc, text);
        else if (diagnostic.action == A::Design)
            designError(f, in, text);
        else
            fail(d_.process(f.process), text);
        return false;
    }
    bool heapStatus(Frame& f, const sir::Instr& in, kernel::HeapStatus s) {
        if (s.error == kernel::HeapError::None && s.warning == kernel::HeapWarning::None)
            return true;
        return reportStatus(f, in, kernel::heapDiagnostic(s));
    }
    bool objectStatus(Frame& f, const sir::Instr& in, kernel::ObjectError e) {
        return e == kernel::ObjectError::None || reportStatus(f, in, kernel::objectDiagnostic(e));
    }
    bool objectWords(Frame& f, const sir::Instr& in, sir::Type type, std::span<W4> words,
                     bool importing) {
        if (!sir::isClass(type)) return true;
        for (auto& word : words) {
            if (importing) {
                const auto token = detail::localObject(heap_, type, word);
                if (!objectStatus(f, in, token.error)) return false;
                word = heap_.objectWord(token.value);
            } else {
                const auto token =
                    heap_.wordObject(word, kernel::ObjectClassId{type.object.index()});
                if (!objectStatus(f, in, token.error)) return false;
                word = {token.value.bits, 0};
            }
        }
        return true;
    }
    /// The call of the constructor that an object.new or object.base.init of
    /// this body makes, with the object as its first argument.
    sir::Instr constructionOf(BodyId body, const sir::Instr& in) const {
        sir::Instr made = in;
        made.op = Op::Call;
        auto receiver = Operand::temp(in.result);
        auto owner = in.type.object;
        if (in.op == Op::ObjectNew) {
            made.type = sir::voidType();
            made.result = sir::kNone;
        } else {
            const auto& sub = subOf(body);
            receiver = Operand::frame(sub.params[0].frameVar);
            owner = d_.classes[sub.classOwner.index()].base;
        }
        made.operands.insert(
            made.operands.begin(),
            {Operand::subroutine(d_.classes[owner.index()].constructor), std::move(receiver)});
        return made;
    }
    Exit objectInstruction(Frame& f, const sir::Instr& in, const InstrInfo& info,
                           std::uint64_t& steps) {
        using E = kernel::ObjectError;
        const auto& ops = in.operands;
        const auto get = [&](std::size_t at) {
            return typeOf(ops[at]).kind == sir::TypeKind::Chandle
                       ? kernel::ObjectResult<kernel::ObjectToken>{}
                       : detail::localObject(heap_, typeOf(ops[at]), value(ops[at]));
        };
        const auto put = [&](kernel::ObjectToken object) {
            const auto result = detail::objectValue(heap_, in.type, object);
            if (!objectStatus(f, in, result.error)) return false;
            temp(in.result) = result.value;
            return true;
        };
        const auto receiver = [&]() {
            const auto& sub = subOf(act_.body);
            const auto parameter = sub.params[0].frameVar;
            W4 value{};
            frameStatus(framePlace(parameter).read({&value, 1}));
            return detail::localObject(heap_, sub.params[0].type, value);
        };
        if (in.op == Op::ObjectNew || in.op == Op::ObjectWeakNew) {
            kernel::ObjectResult<kernel::ObjectPin> allocated;
            if (in.op == Op::ObjectWeakNew) {
                const auto target = get(0);
                if (!objectStatus(f, in, target.error)) return Exit::Error;
                allocated = heap_.newWeakObject(kernel::ObjectClassId{in.type.object.index()},
                                                target.value, rngOf(f));
            } else {
                allocated =
                    heap_.newObject(kernel::ObjectClassId{in.type.object.index()}, rngOf(f));
            }
            if (!objectStatus(f, in, allocated.error) || !put(allocated.value.token()))
                return Exit::Error;
            if (in.op == Op::ObjectWeakNew)
                return !tellsObjects_ || objectMade(f, in, allocated.value.token().bits)
                           ? Exit::Ret
                           : Exit::Stop;
            const auto constructed = call(f, constructions_[info.construct], steps);
            if (tellsObjects_ && constructed == Exit::Ret) [[unlikely]]
                if (!objectMade(f, in, allocated.value.token().bits)) return Exit::Stop;
            return constructed;
        }
        if (in.op == Op::ObjectBaseInit) {
            const auto object = receiver();
            if (!objectStatus(f, in, object.error)) return Exit::Error;
            return call(f, constructions_[info.construct], steps);
        }
        if (in.op == Op::ObjectStageBegin || in.op == Op::ObjectStageBody ||
            in.op == Op::ObjectStageEnd) {
            auto& stage = varSets_[act_.varsId.index()].construction;
            if (in.op == Op::ObjectStageBegin) {
                const auto object = receiver();
                if (!objectStatus(f, in, object.error)) return Exit::Error;
                auto started = heap_.beginObjectStage(
                    object.value, kernel::ObjectClassId{subOf(act_.body).classOwner.index()});
                if (!objectStatus(f, in, started.error)) return Exit::Error;
                stage.emplace(std::move(started.value));
            } else {
                if (!stage) return objectStatus(f, in, E::InvalidStage) ? Exit::Ret : Exit::Error;
                const auto error = in.op == Op::ObjectStageBody ? heap_.beginObjectBody(*stage)
                                                                : heap_.finishObjectStage(*stage);
                if (!objectStatus(f, in, error)) return Exit::Error;
                if (in.op == Op::ObjectStageEnd) stage.reset();
            }
            return Exit::Ret;
        }
        if (in.op == Op::ObjectRef) {
            // The cell of an object field or one element of its fixed array
            // (SIR_SPEC.md 5.8).
            const auto object = get(1);
            if (!objectStatus(f, in, object.error)) return Exit::Error;
            const auto cell = heap_.objectCell(
                object.value,
                kernel::ObjectFieldId{kernel::ObjectClassId{ops[0].id}, ops[0].member});
            if (!objectStatus(f, in, cell.error)) return Exit::Error;
            // A fixed array of containers holds one handle per word, and one
            // of vectors the words of each element. An invalid selection names
            // no cell, like a missing parent in container.cell.
            const auto& field = d_.classes[ops[0].id].fields[ops[0].member];
            std::optional<std::uint64_t> word = elementOf(field.dims, ops, 2);
            if (word) *word *= chunksOf(field.type);
            if (!word && options_.boundsCheck) invalidBounds(in);
            if (word && *word >= refWordLimit) {
                objectStatus(f, in, E::InvalidField);
                return Exit::Error;
            }
            temp(in.result) = {word ? cell.value.cell.bits : 0,
                               (std::uint64_t{1} << 63) | propertyRefFlag |
                                   ((std::uint64_t{cell.value.layout.index()} + 1) << 1) |
                                   (std::uint64_t{word.value_or(0)} << refWordShift)};
            return Exit::Ret;
        }
        if (in.op == Op::ObjectInit || in.op == Op::ObjectRead || in.op == Op::ObjectWrite) {
            const auto object = in.op == Op::ObjectInit ? receiver() : get(1);
            if (!objectStatus(f, in, object.error)) return Exit::Error;
            const sir::ClassFieldId name{sir::ClassId{ops[0].id}, ops[0].member};
            const auto& field = d_.classes[ops[0].id].fields[ops[0].member];
            if (in.op != Op::ObjectInit && chunksOf(field.type) == 1 &&
                !sir::isContainer(field.type)) {
                const auto word = field.dims.empty() ? std::optional<std::uint32_t>{0}
                                                     : elementOf(field.dims, ops, 2);
                if (word) {
                    const auto error =
                        in.op == Op::ObjectRead
                            ? heapPlan().readWord(object.value, name, *word, temp(in.result))
                            : heapPlan().writeWord(object.value, name, *word, value(ops.back()));
                    return objectStatus(f, in, error) ? Exit::Ret : Exit::Error;
                }
            }
            auto property = heapPlan().property(object.value, name);
            if (!objectStatus(f, in, property.error)) return Exit::Error;
            if (in.op == Op::ObjectInit) {
                std::vector<W4> data;
                for (std::size_t i = 1; i < ops.size(); ++i) {
                    const auto element = chunks(ops[i]);
                    data.insert(data.end(), element.begin(), element.end());
                }
                const auto& stage = varSets_[act_.varsId.index()].construction;
                if (!stage) return objectStatus(f, in, E::InvalidStage) ? Exit::Ret : Exit::Error;
                return objectStatus(f, in, property.value.write(data, &*stage)) ? Exit::Ret
                                                                                : Exit::Error;
            }
            if (!field.dims.empty()) {
                const auto element = elementOf(field.dims, ops, 2);
                if (!element) {
                    if (options_.boundsCheck) invalidBounds(in);
                    if (in.op == Op::ObjectRead) fillDefault(&temp(in.result), in.type);
                    return Exit::Ret;
                }
                auto selected = property.value.element(*element);
                if (!objectStatus(f, in, selected.error)) return Exit::Error;
                property.value = std::move(selected.value);
            }
            const auto error = in.op == Op::ObjectRead
                                   ? property.value.read({&temp(in.result), chunksOf(in.type)})
                                   : property.value.write(chunks(ops.back()));
            return objectStatus(f, in, error) ? Exit::Ret : Exit::Error;
        }
        if (in.op == Op::ObjectElementMode || in.op == Op::ObjectElementModeSet ||
            in.op == Op::ObjectElementModeResize) {
            const auto object = get(1);
            return objectStatus(f, in, object.error) ? elementModeInstruction(f, in, object.value)
                                                     : Exit::Error;
        }
        if (in.op == Op::ObjectCall || in.op == Op::ObjectCallDirect ||
            in.op == Op::ObjectCallTask || in.op == Op::ObjectCallTaskDirect) {
            const auto object = get(1);
            if (!objectStatus(f, in, object.error)) return Exit::Error;
            // pinObject accepts null; selecting/calling an instance body does not.
            const auto called = heap_.objectInfo(object.value);
            if (!objectStatus(f, in, called.error)) return Exit::Error;
            auto retained = heap_.pinObject(object.value);
            if (!objectStatus(f, in, retained.error)) return Exit::Error;
            std::uint32_t method = ops[0].id;
            if (in.op == Op::ObjectCall || in.op == Op::ObjectCallTask) {
                const auto resolved = heap_.virtualMethod(
                    object.value,
                    kernel::ObjectClassId{d_.virtualSlots[ops[0].id].declaring.index()}, ops[0].id);
                if (!objectStatus(f, in, resolved.error)) return Exit::Error;
                method = resolved.value;
            }
            calling_ = &in;
            if (in.op == Op::ObjectCall || in.op == Op::ObjectCallDirect)
                return call(f, in, steps, sir::SubroutineId{method});
            // The site of a task outlives this step, and names what it entered.
            auto invocation = std::make_unique<sir::Instr>(in);
            invocation->operands[0] = Operand::subroutine(sir::SubroutineId{method});
            invocation->op = Op::CallTask;
            const auto* site = invocation.get();
            return enterTask(f, *site, std::move(invocation));
        }
        const auto object = get(in.op == Op::ObjectCastCheck ? 1 : 0);
        if (!objectStatus(f, in, object.error)) return Exit::Error;
        if (in.op == Op::ObjectCopy) {
            auto copy = heap_.copyObject(object.value);
            if (!objectStatus(f, in, copy.error) || !put(copy.value.token())) return Exit::Error;
            return !tellsObjects_ || objectMade(f, in, copy.value.token().bits) ? Exit::Ret
                                                                                : Exit::Stop;
        }
        if (in.op == Op::ObjectView) return put(object.value) ? Exit::Ret : Exit::Error;
        if (in.op == Op::ObjectCastCheck || in.op == Op::ObjectCast ||
            in.op == Op::ObjectCastRequired) {
            const auto sourceType = typeOf(ops[in.op == Op::ObjectCastCheck ? 1 : 0]);
            const auto source = sir::isClass(sourceType)
                                    ? kernel::ObjectClassId{sourceType.object.index()}
                                    : kernel::ObjectClassId{kernel::kNone};
            const auto destination =
                in.op == Op::ObjectCastCheck ? ops[0].id : in.type.object.index();
            const auto cast =
                heap_.castObject(object.value, source, kernel::ObjectClassId{destination},
                                 in.op == Op::ObjectCastRequired);
            if (!objectStatus(f, in, cast.error)) return Exit::Error;
            if (in.op == Op::ObjectCastCheck)
                temp(in.result) = {cast.value ? 1U : 0U, 0};
            else if (!put(cast.value ? object.value : kernel::ObjectToken{}))
                return Exit::Error;
        } else if (in.op == Op::ObjectId) {
            const auto id = heap_.objectId(object.value);
            if (!objectStatus(f, in, id.error)) return Exit::Error;
            temp(in.result) = {id.value, 0};
        } else if (in.op == Op::ObjectSeed) {
            if (!objectStatus(
                    f, in,
                    heap_.seedObject(object.value, static_cast<std::uint32_t>(value(ops[1]).a))))
                return Exit::Error;
        } else if (in.op == Op::ObjectRandstate) {
            // RANDOMIZE_SPEC.md: 16 lowercase hexadecimal digits, as a process's.
            const auto info = heap_.objectInfo(object.value);
            if (!objectStatus(f, in, info.error)) return Exit::Error;
            temp(in.result) = {strings_.intern(randstateText(info.value.randomState)), 0};
        } else if (in.op == Op::ObjectRandstateSet) {
            const auto state = randstateValue(strings_.get(value(ops[1]).a));
            if (!state) {
                warnOnce(in, "set_randstate of a string get_randstate did not give; the state "
                             "is unchanged");
            } else if (!objectStatus(f, in, heap_.setObjectRandomState(object.value, *state))) {
                return Exit::Error;
            }
        } else if (in.op == Op::ObjectWeakLock) {
            auto locked = heap_.lockWeakObject(object.value);
            if (!objectStatus(f, in, locked.error) || !put(locked.value.token()))
                return Exit::Error;
        } else if (in.op == Op::ObjectWeakClear) {
            if (!objectStatus(f, in, heap_.clearWeakObject(object.value))) return Exit::Error;
        } else
            return objectStatus(f, in, E::InvalidValue) ? Exit::Ret : Exit::Error;
        return Exit::Ret;
    }

    const detail::HeapPlan& heapPlan() const {
        if (!heapPlan_) throw StorageFailure{kernel::ActivationError::InvalidLayout};
        return *heapPlan_;
    }

    bool prepareHeap(Frame& f, const sir::Instr& in) {
        if (heapReady_) return true;
        try {
            auto plan = detail::HeapPlan::compile(heap_, d_, heap_.memoryResource(), &strings_);
            if (!heapStatus(f, in, plan.status)) return false;
            heapPlan_.emplace(std::move(plan.value));
            heapReady_ = true;
            sched_.setSafePointHook({&collectSafePoint, this});
            return true;
        } catch (const std::bad_alloc&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        } catch (const std::length_error&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        }
    }

    static kernel::HeapLayoutId refLayout(W4 r) {
        return kernel::HeapLayoutId{static_cast<std::uint32_t>(r.b >> 1) - 1};
    }
    // The word of its cell where a heap reference's target starts: the element
    // after an associative key or a fixed array element of an object field (5.8).
    static constexpr unsigned refWordShift = 33;
    static constexpr std::uint64_t refWordLimit = std::uint64_t{1} << 27;
    static std::size_t refWord(W4 r) {
        return static_cast<std::size_t>((r.b >> refWordShift) & (refWordLimit - 1));
    }
    // In a cell the first element of a fixed row occupies its high
    // bits. The offset includes the words of any associative key.
    bool selectCellElement(Frame& f, const sir::Instr& in, W4& r, const sir::FrameVar& fv,
                           std::optional<std::uint32_t> element) {
        if (missingContainer(r)) return true;
        if (!element && sir::isContainer(fv.target)) {
            r = missingElement(in, fv.target);
            return true;
        }
        if (!element) {
            // An invalid inner index has the leaf type's own default.
            // There is no selected element of the declared row default.
            r.a = 0;
            r.b &= ~(std::uint64_t{UINT32_MAX} << 1);
            return true;
        }
        const auto count = sir::elementCount(fv);
        if (*element >= count) return heapStatus(f, in, {kernel::HeapError::InvalidType});
        // Object fields hold consecutive words. A container instead packs
        // its entire row into the value part of a single cell (5.8).
        const bool property = isPropertyRef(r);
        if (!property && (!sir::isIntegral(fv.target) || fv.target.width == 0 ||
                          count > UINT32_MAX / fv.target.width))
            return heapStatus(f, in, {kernel::HeapError::InvalidType});
        // A selected subarray already points to its first (highest)
        // leaf. A whole cell still points to the first storage word.
        std::size_t off = refWord(r);
        if (property) {
            off += std::size_t{*element} * chunksOf(fv.target);
        } else if (isRowElementRef(r) || (invalidQueueRef(r) && off != 0)) {
            const auto delta = std::size_t{*element} * fv.target.width;
            if (delta > off) return heapStatus(f, in, {kernel::HeapError::InvalidType});
            off -= delta;
        } else {
            off = refWord(r) * 64 + (count - 1 - *element) * fv.target.width;
        }
        if (off >= refWordLimit) return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        r.b &= ~((refWordLimit - 1) << refWordShift);
        if (property)
            r.b |= off << refWordShift;
        else
            r.b |= rowElementRefFlag | (off << refWordShift);
        return true;
    }
    bool localRef(W4 r) const {
        return isHeapRef(r) ? (r.b & 1U) != 0
                            : isFrameRef(r) || d_.slot(refSlot(r)).subroutine != sir::kNone;
    }
    W4 typedRef(W4 r, sir::Type type) const {
        if (!sir::isContainer(type)) return r;
        const auto encoded =
            std::uint64_t{heapPlan().containers()[type.detail.index()].index()} + 1;
        if (isFrameRef(r))
            r.b |= encoded << 1;
        else
            r.a |= encoded << 32;
        return r;
    }
    kernel::HeapResult<kernel::HeapTypeId> receiverType(W4 r) const {
        if (missingContainer(r))
            return {kernel::HeapTypeId{static_cast<std::uint32_t>(r.b >> 1) - 1}, {}};
        if (isHeapRef(r)) {
            const auto w = heap_.describeWord(refLayout(r), refWord(r));
            return {w.value.nested, w.status};
        }
        const auto encoded = static_cast<std::uint32_t>(isFrameRef(r) ? r.b >> 1 : r.a >> 32);
        return {encoded ? kernel::HeapTypeId{encoded - 1} : kernel::HeapTypeId{kernel::kNone}, {}};
    }
    kernel::HeapResult<kernel::HeapTypeId> valueHeapType(sir::Type nominal,
                                                         kernel::ContainerToken value) const {
        auto t = heap_.actualType(value);
        if (t && t.value == kernel::kNone)
            t.value = heapPlan().containers()[nominal.detail.index()];
        return t;
    }
    bool readReceiver(Frame& f, const sir::Instr& in, W4 r, kernel::ContainerToken& out) {
        if (missingContainer(r)) {
            out = {};
            return true;
        }
        if (isHeapRef(r)) {
            const auto nested = heap_.readNested(refLayout(r), kernel::CellToken{r.a}, refWord(r));
            if (!heapStatus(f, in, nested.status)) return false;
            out = nested.value;
            return true;
        }
        const auto value = isFrameRef(r) ? refWord(r, 0) : readSlot(refSlot(r), refElem(r), 0, 0);
        out = {value.a};
        return true;
    }
    bool storeReceiver(Frame& f, const sir::Instr& in, W4 r, kernel::ContainerToken value) {
        if (missingContainer(r)) return true;
        if (isHeapRef(r))
            return heapStatus(
                f, in, heap_.storeNested(refLayout(r), kernel::CellToken{r.a}, refWord(r), value));
        if (isFrameRef(r))
            writeRefWord(r, 0, {value.bits, 0});
        else
            writeSlot(refSlot(r), refElem(r), 0, 0, {value.bits, 0});
        return true;
    }

    // The element that heap type `type` gives where it has none: the initial words of its
    // layout, which hold the row's element default or else its type's (SIR_SPEC.md 4.3;
    // Heap::readCell of no cell). Two-state under --state=2, as fillDefault gives it.
    bool elementDefault(Frame& f, const sir::Instr& in, kernel::HeapTypeId type,
                        std::span<W4> out) {
        const auto described = heap_.describeType(type);
        if (!heapStatus(f, in, described.status)) return false;
        const auto layout = described.value.element;
        std::vector<W4> cell(heap_.words(layout));
        if (!heapStatus(f, in, heap_.readCell(layout, kernel::CellToken{}, cell))) return false;
        if (out.size() > cell.size()) return heapStatus(f, in, {kernel::HeapError::InvalidType});
        std::copy_n(cell.begin(), out.size(), out.begin());
        if (options_.approximateTwoState)
            for (auto& word : out)
                word = kernel::to2(word);
        return true;
    }
    bool associativeAccess(Frame& f, const sir::Instr& in, sir::Type type) {
        const auto& ops = in.operands;
        const auto& desc = d_.typeEntry(type.detail);
        const bool write = in.op == Op::ContainerWrite;
        kernel::ContainerToken handle;
        if (write) {
            if (!readReceiver(f, in, value(ops[1]), handle)) return false;
        } else
            handle = {value(ops[0]).a};
        // The actual array's type: a ref formal's can have other bounds.
        const auto actual = write ? receiverType(value(ops[1])) : valueHeapType(type, handle);
        if (!heapStatus(f, in, actual.status)) return false;
        const auto ht = actual.value;
        const auto parts = heapPlan().keyParts(type.detail);
        std::size_t keyWords = 0;
        for (const auto part : desc.keyParts)
            keyWords += chunksOf(part);
        std::vector<W4> cell(keyWords + chunksOf(desc.value));
        if (!write && ops[1].kind == Operand::Kind::Text) {
            if (!heapStatus(f, in, heap_.read(ht, handle, indexOf(ops[2]), cell))) return false;
            const auto field = d_.constant(ops[3].asConst()).aWords[0];
            std::size_t offset = 0;
            for (std::size_t j = 0; j < field; ++j)
                offset += chunksOf(desc.keyParts[j]);
            std::copy_n(cell.data() + offset, chunksOf(in.type), &temp(in.result));
            return objectWords(f, in, in.type, {&temp(in.result), chunksOf(in.type)}, false);
        }
        const auto key = keyOperands(desc, in, write ? 2 : 1, keyWords);
        const auto result = heap_.locateKey(ht, handle, strings_, parts, key, cell);
        if (!heapStatus(f, in, result.status)) return false;
        const auto pos = result.value;
        if (!pos.valid || (!write && !pos.found)) {
            const auto own = heap_.missing(ht, handle, cell);  // 7.8.6, 7.9.11
            if (!heapStatus(f, in, own.status)) return false;
            if (!pos.valid)
                warnHeapOnce(in, "associative array index contains X or Z");
            else if (!own.value && !desc.userDefault)
                warnHeapOnce(in, "read of a nonexistent associative array entry");
            if (write) return true;
            const std::span<W4> out{&temp(in.result), chunksOf(in.type)};
            std::copy_n(cell.data() + keyWords, out.size(), out.begin());
            if (options_.approximateTwoState && !own.value)
                for (auto& word : out)
                    word = kernel::to2(word);
            return objectWords(f, in, in.type, out, false);
        }
        if (!write) {
            std::copy_n(cell.data() + keyWords, chunksOf(in.type), &temp(in.result));
            return objectWords(f, in, in.type, {&temp(in.result), chunksOf(in.type)}, false);
        }
        std::ranges::copy(key, cell.begin());
        std::size_t offset = 0;
        for (const auto part : desc.keyParts) {
            if (!objectWords(f, in, part, {cell.data() + offset, chunksOf(part)}, true))
                return false;
            offset += chunksOf(part);
        }
        readOperand(ops.back(), cell.data() + keyWords, chunksOf(desc.value));
        if (!objectWords(f, in, desc.value, {cell.data() + keyWords, chunksOf(desc.value)}, true))
            return false;
        const auto status = pos.found ? heap_.write(ht, handle, pos.index, cell)
                                      : heap_.insert(ht, handle, pos.index, cell);
        return heapStatus(f, in, status) && storeReceiver(f, in, value(ops[1]), handle);
    }
    // The words of the key parts, from operand `first` on, laid out as in a cell.
    std::vector<W4> keyOperands(const sir::TypeEntry& desc, const sir::Instr& in, std::size_t first,
                                std::size_t keyWords) {
        std::vector<W4> key(keyWords);
        std::size_t offset = 0;
        for (std::size_t j = 0; j < desc.keyParts.size(); ++j) {
            const auto n = chunksOf(desc.keyParts[j]);
            readOperand(in.operands[first + j], key.data() + offset, n);
            offset += n;
        }
        return key;
    }
    // assoc.find, assoc.next and assoc.prev (SIR_SPEC.md 5.8, "P5.1 associative
    // arrays with integral and string keys"): the position of the entry with the
    // key, of the first entry after it or of the last entry before it; -1 when
    // there is none or the key has X or Z (with the warning of a read).
    bool associativeLocate(Frame& f, const sir::Instr& in) {
        const auto type = typeOf(in.operands[0]);
        const auto& desc = d_.typeEntry(type.detail);
        const kernel::ContainerToken handle{value(in.operands[0]).a};
        const auto actual = valueHeapType(type, handle);
        if (!heapStatus(f, in, actual.status)) return false;
        const auto ht = actual.value;
        const auto parts = heapPlan().keyParts(type.detail);
        std::size_t keyWords = 0;
        for (const auto part : desc.keyParts)
            keyWords += chunksOf(part);
        const auto key = keyOperands(desc, in, 1, keyWords);
        std::vector<W4> cell(keyWords + chunksOf(desc.value));
        const auto result = heap_.locateKey(ht, handle, strings_, parts, key, cell);
        if (!heapStatus(f, in, result.status)) return false;
        const auto pos = result.value;
        std::int64_t answer = -1;
        if (!pos.valid) {
            warnHeapOnce(in, "associative array index contains X or Z");
        } else if (in.op == Op::AssocFind) {
            if (pos.found) answer = pos.index;
        } else if (in.op == Op::AssocPrev) {
            answer = pos.index - 1;
        } else {
            const auto size = heap_.size(ht, handle);
            if (!heapStatus(f, in, size.status)) return false;
            const auto next = pos.index + (pos.found ? 1 : 0);
            if (static_cast<std::uint64_t>(next) < size.value) answer = next;
        }
        temp(in.result) = {static_cast<std::uint64_t>(answer), 0};
        return true;
    }
    // assoc.cell (SIR_SPEC.md 5.8): a reference to the element of the entry
    // with the key, after creating it with the element's default when it is
    // missing (7.8.7). An X or Z key creates nothing: the warning of 7.8.6
    // and a reference that ignores writes.
    bool associativeCell(Frame& f, const sir::Instr& in) {
        const auto& ops = in.operands;
        const auto type = sir::assocType(ops[0].asType());
        const auto& desc = d_.typeEntry(type.detail);
        const W4 ref = value(ops[1]);
        const auto actual = receiverType(ref);
        if (!heapStatus(f, in, actual.status)) return false;
        const auto ht = actual.value;
        kernel::ContainerToken handle;
        if (!readReceiver(f, in, ref, handle)) return false;
        const auto parts = heapPlan().keyParts(type.detail);
        std::size_t keyWords = 0;
        for (const auto part : desc.keyParts)
            keyWords += chunksOf(part);
        if (keyWords >= refWordLimit) return heapStatus(f, in, {kernel::HeapError::InvalidType});
        const auto key = keyOperands(desc, in, 2, keyWords);
        const auto described = heap_.describeType(ht);
        if (!heapStatus(f, in, described.status)) return false;
        const auto layout = described.value.element;
        std::vector<W4> cell(heap_.words(layout));
        const auto result = heap_.locateKey(ht, handle, strings_, parts, key, cell);
        if (!heapStatus(f, in, result.status)) return false;
        const auto pos = result.value;
        const auto flags = (std::uint64_t{1} << 63) | ((std::uint64_t{layout.index()} + 1) << 1) |
                           (std::uint64_t{keyWords} << refWordShift) | (localRef(ref) ? 1U : 0U) |
                           (ref.b & readonlyRefFlag);
        if (!pos.valid) {
            warnHeapOnce(in, "associative array index contains X or Z");
            temp(in.result) = {0, flags};
            return true;
        }
        auto index = pos.index;
        if (!pos.found) {
            // The array's default or the element's after the key (7.8.7, 7.9.11).
            const auto own = heap_.missing(ht, handle, cell);
            if (!heapStatus(f, in, own.status)) return false;
            std::ranges::copy(key, cell.begin());
            std::size_t offset = 0;
            for (const auto part : desc.keyParts) {
                if (!objectWords(f, in, part, {cell.data() + offset, chunksOf(part)}, true))
                    return false;
                offset += chunksOf(part);
            }
            const bool reads = readonlyRef(ref);
            if (reads) {
                // A const ref array gets no entry: the element is one of its own
                // that holds what a read gives (7.8.6, UNSPECIFIED_BEHAVIOR J15).
                if (!own.value && !desc.userDefault)
                    warnHeapOnce(in, "read of a nonexistent associative array entry");
                handle = {};
                index = 0;
            }
            if (!heapStatus(f, in, heap_.insert(ht, handle, index, cell)) ||
                (!reads && !storeReceiver(f, in, ref, handle)))
                return false;
        }
        const auto found = heap_.cell(ht, handle, index);
        if (!heapStatus(f, in, found.status)) return false;
        temp(in.result) = {found.value.bits, flags};
        return true;
    }
    bool executeContainer(Frame& f, const sir::Instr& in) {
        using kernel::ContainerToken;
        using kernel::HeapStatus;
        try {
            heapSite_ = in.loc;
            heapInstance_ = instanceOf(d_.process(f.process));
            if (!prepareHeap(f, in)) return false;
            const auto& ops = in.operands;
            if (in.op == Op::ContainerRead && typeOf(ops[0]).kind == sir::TypeKind::Assoc)
                return associativeAccess(f, in, typeOf(ops[0]));
            if (in.op == Op::ContainerWrite &&
                d_.typeEntry(ops[0].asType()).kind == sir::TypeEntryKind::Assoc)
                return associativeAccess(f, in, sir::assocType(ops[0].asType()));
            if (in.op == Op::AssocFind || in.op == Op::AssocNext || in.op == Op::AssocPrev)
                return associativeLocate(f, in);
            if (in.op == Op::AssocCell) return associativeCell(f, in);
            const auto token = [&](std::size_t i) { return ContainerToken{value(ops[i]).a}; };
            const auto put = [&](ContainerToken t) { temp(in.result) = {t.bits, 0}; };
            if (in.op == Op::ContainerNew || in.op == Op::ContainerCopy ||
                in.op == Op::ContainerSnapshot) {
                const auto t = heapPlan().containers()[in.type.detail.index()];
                // --init-values gives the fresh four-state words of new elements, but never in
                // place of a declared element default (CLI.md 2.2, SIR_SPEC.md 4.3).
                const kernel::HeapFreshInit fresh =
                    options_.initValues == InitValuesMode::X ||
                            d_.typeEntry(in.type.detail).elementDefault != sir::kNone
                        ? kernel::HeapFreshInit{}
                        : kernel::HeapFreshInit{freshHeapWord, this};
                const auto result = in.op == Op::ContainerNew
                                        ? heap_.construct(t, indexOf(ops[0]), token(1), fresh)
                                    : in.op == Op::ContainerCopy ? heap_.copy(t, token(0))
                                                                 : heap_.snapshot(token(0));
                if (!heapStatus(f, in, result.status)) return false;
                put(result.value);
                return true;
            }
            if (in.op == Op::ContainerPack) {
                const sir::Type element = d_.types[in.type.detail.index()].value;
                const std::size_t c = chunksOf(element);
                std::vector<W4> words;
                if (ops.size() > words.max_size() / c)
                    return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
                words.resize(ops.size() * c);
                for (std::size_t i = 0; i < ops.size(); ++i)
                    readOperand(ops[i], words.data() + i * c, static_cast<std::uint32_t>(c));
                if (!objectWords(f, in, element, words, true)) return false;
                const auto result =
                    heap_.fromValues(heapPlan().containers()[in.type.detail.index()], words);
                if (!heapStatus(f, in, result.status)) return false;
                put(result.value);
                return true;
            }
            if (in.op == Op::ContainerSize || in.op == Op::ContainerRead) {
                const auto t = valueHeapType(typeOf(ops[0]), token(0));
                if (!heapStatus(f, in, t.status)) return false;
                if (in.op == Op::ContainerSize) {
                    const auto result = heap_.size(t.value, token(0));
                    if (!heapStatus(f, in, result.status)) return false;
                    temp(in.result) = {result.value, 0};
                    return true;
                }
                const std::span<W4> result{&temp(in.result), chunksOf(in.type)};
                if (!heapStatus(f, in, heap_.read(t.value, token(0), indexOf(ops[1]), result)))
                    return false;
                return objectWords(f, in, in.type, result, false);
            }
            const W4 ref = value(ops[1]);
            const auto t = receiverType(ref);
            if (!heapStatus(f, in, t.status)) return false;
            const auto desc = heap_.describeType(t.value);
            if (!heapStatus(f, in, desc.status)) return false;
            ContainerToken current;
            if (!readReceiver(f, in, ref, current)) return false;
            if (in.op == Op::ContainerCell) {
                // The elements of a fixed-size array that nothing has written yet.
                if (!(isHeapRef(ref) && ref.a == 0) && current.bits == 0 &&
                    desc.value.kind == kernel::ContainerKind::DynamicArray &&
                    desc.value.maxElements != 0 &&
                    (!heapStatus(f, in, heap_.materialize(t.value, current)) ||
                     !storeReceiver(f, in, ref, current)))
                    return false;
                const auto cell = heap_.cell(t.value, current, indexOf(ops[2]));
                if (!heapStatus(f, in, cell.status)) return false;
                // A missing parent already decides the invalid target's
                // origin; a default-empty nested queue must not turn an
                // invalid dynamic-array selection into a queue warning.
                const bool missingParent = isHeapRef(ref) && ref.a == 0;
                const bool invalidQueue =
                    missingParent
                        ? invalidQueueRef(ref)
                        : desc.value.kind == kernel::ContainerKind::Queue && cell.value.bits == 0;
                temp(in.result) = {cell.value.bits,
                                   (std::uint64_t{1} << 63) |
                                       ((std::uint64_t{desc.value.element.index()} + 1) << 1) |
                                       (localRef(ref) ? 1U : 0U) | (ref.b & readonlyRefFlag) |
                                       (invalidQueue ? invalidQueueRefFlag : 0)};
                return true;
            }
            if (isHeapRef(ref) && ref.a == 0) {
                if (invalidQueueRef(ref) &&
                    !heapStatus(f, in,
                                {kernel::HeapError::None, kernel::HeapWarning::InvalidQueueWrite}))
                    return false;
                // A pop through a missing parent gives the receiver's element default
                // (7.4.5, 7.10.2).
                if (in.result != sir::kNone)
                    return elementDefault(f, in, t.value, {&temp(in.result), chunksOf(in.type)});
                return true;  // Invalid element writes leave storage unchanged.
            }
            if (in.op == Op::ContainerAssign) {
                const auto result = heap_.assigned(t.value, current, token(2));
                if (!heapStatus(f, in, result.status)) return false;
                return storeReceiver(f, in, ref, result.value);
            }
            if (in.op == Op::AssocDefault) {
                const auto& row = d_.typeEntry(ops[0].asType());
                std::size_t keyWords = 0;
                for (const auto part : row.keyParts)
                    keyWords += chunksOf(part);
                std::vector<W4> cell;
                if (ops.size() == 3) {
                    // A whole cell, whose key is not used.
                    cell.resize(heap_.words(desc.value.element));
                    if (keyWords + chunksOf(row.value) != cell.size())
                        return heapStatus(f, in, {kernel::HeapError::InvalidType});
                    if (!heapStatus(f, in, heap_.missing(t.value, {}, cell).status)) return false;
                    readOperand(ops[2], cell.data() + keyWords, chunksOf(row.value));
                    if (!objectWords(f, in, row.value,
                                     {cell.data() + keyWords, chunksOf(row.value)}, true))
                        return false;
                }
                return heapStatus(f, in, heap_.setDefault(t.value, current, cell)) &&
                       storeReceiver(f, in, ref, current);
            }
            HeapStatus status;
            if (in.op == Op::ContainerClear)
                status = heap_.clear(t.value, current);
            else if (in.op == Op::ContainerSwapValues)
                status = heap_.swapValues(t.value, current, indexOf(ops[2]), indexOf(ops[3]));
            else if (in.op == Op::QueueErase)
                status = heap_.erase(t.value, current, indexOf(ops[2]));
            else if (in.op == Op::AssocErase) {
                // A position that is no entry's (-1 from assoc.find) does nothing.
                status = heap_.erase(t.value, current, indexOf(ops[2]));
                if (status && status.warning == kernel::HeapWarning::InvalidIndex) status = {};
            } else if (in.op == Op::QueuePopFront || in.op == Op::QueuePopBack)
                status = heap_.pop(t.value, current, in.op == Op::QueuePopFront,
                                   {&temp(in.result), chunksOf(in.type)});
            else {
                auto data = chunks(ops.back());
                if (!objectWords(f, in, typeOf(ops.back()), data, true)) return false;
                if (in.op == Op::ContainerWrite)
                    status = heap_.write(t.value, current, indexOf(ops[2]), data);
                else if (in.op == Op::QueueInsert)
                    status = heap_.insert(t.value, current, indexOf(ops[2]), data);
                else if (in.op == Op::QueuePushFront || in.op == Op::QueuePushBack)
                    status = heap_.push(t.value, current, in.op == Op::QueuePushFront, data);
                else
                    return heapStatus(f, in, {kernel::HeapError::InvalidType});
            }
            if (!heapStatus(f, in, status)) return false;
            if (in.op == Op::QueuePopFront || in.op == Op::QueuePopBack)
                if (!objectWords(f, in, in.type, {&temp(in.result), chunksOf(in.type)}, false))
                    return false;
            return storeReceiver(f, in, ref, current);
        } catch (const std::bad_alloc&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        } catch (const std::length_error&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        }
    }

    bool executeHeapRef(Frame& f, const sir::Instr& in) {
        try {
            const auto& ops = in.operands;
            W4 ref = value(ops[0]);
            const bool load = in.op == Op::LoadRef || in.op == Op::LoadRefElem;
            if (in.op == Op::NbaRef) {
                if (isPropertyRef(ref) && ops.size() == 2)
                    return issuePropertyNba(f, in, ref, typeOf(ops[1]), 0, 0, chunks(ops[1]), 0);
                designError(f, in,
                            "nonblocking assignment to a dynamically sized array element is "
                            "illegal (IEEE 1800-2023 10.4.2)");
                return false;
            }
            if (ref.a == 0 && !load) {
                if (invalidQueueRef(ref))
                    return heapStatus(
                        f, in, {kernel::HeapError::None, kernel::HeapWarning::InvalidQueueWrite});
                return true;
            }
            const auto layout = refLayout(ref);
            if (missingContainer(ref) || (ref.a == 0 && layout == kernel::kNone)) {
                fillDefault(&temp(in.result), in.type);
                return true;
            }
            std::vector<W4> data(heap_.words(layout));
            // A null reference (an invalid index, an X key or a missing parent) names no cell,
            // and a load through it reads its layout's initial words: the element default
            // (SIR_SPEC.md 4.3; 7.4.5, 7.8.6).
            if (!heapStatus(f, in, heap_.readCell(layout, kernel::CellToken{ref.a}, data)))
                return false;
            const bool whole = in.op == Op::LoadRef || in.op == Op::StoreRef;
            std::size_t off = refWord(ref), valueAt = ops.size() - 1;
            sir::Type target = load ? in.type : typeOf(ops.back());
            if (whole) {
                if (ops.size() - (load ? 0 : 1) == 2) off += value(ops[1]).a;
            } else {
                const sir::FrameVar& fv = bodyFrame(act_.body)[ops[0].asFrame().index()];
                target = fv.target;
                if (!fv.dims.empty()) {
                    const auto e = elementOf(fv.dims, ops, 1);
                    if (!e) {
                        if (load) fillDefault(&temp(in.result), in.type);
                        return true;
                    }
                    if (!selectCellElement(f, in, ref, fv, e)) return false;
                    off = refWord(ref);
                }
                valueAt = fv.dims.size() + 1;
            }
            // Re-read the live cell at every access. A row element
            // aliases a bit range, starting after any associative key.
            const bool row = isRowElementRef(ref) || (invalidQueueRef(ref) && off != 0);
            const auto bit = row ? static_cast<unsigned>(off % 64) : 0U;
            if (row) {
                if (!sir::isIntegral(target) || target.width > UINT32_MAX - bit)
                    return heapStatus(f, in, {kernel::HeapError::InvalidType});
                off /= 64;
            }
            const std::size_t count =
                row ? kernel::wide::chunks(bit + target.width) : chunksOf(target);
            if (off > data.size() || count > data.size() - off)
                return heapStatus(f, in, {kernel::HeapError::InvalidType});
            if (load) {
                // A missing cell can hold the default of a whole row.
                // Keep only the result width, including its final word.
                if (row || (ref.a == 0 && sir::isIntegral(target)))
                    kernel::wide::bits(&temp(in.result), target.width, data.data() + off,
                                       bit + target.width, bit);
                else
                    std::copy_n(data.data() + off, chunksOf(in.type), &temp(in.result));
                return objectWords(f, in, in.type, {&temp(in.result), chunksOf(in.type)}, false);
            }
            if (in.op == Op::StoreRefBits) {
                const auto pos = indexOf(ops[valueAt]);
                if (!pos) return true;
                const unsigned width = typeOf(ops[valueAt + 1]).width;
                const auto at = kernel::inside(*pos, width, target.width, ops[0].lsb, ops[0].width);
                if (!at) return true;
                const auto input = chunks(ops[valueAt + 1]);
                std::vector<W4> part(kernel::wide::chunks(at->n));
                kernel::wide::bits(part.data(), at->n, input.data(), width, at->skip);
                kernel::wide::put(data.data() + off, bit + at->lo, part.data(), at->n);
            } else if (row) {
                const auto input = chunks(ops[valueAt]);
                kernel::wide::put(data.data() + off, bit, input.data(), target.width);
            } else if (sir::isContainer(target)) {
                return heapStatus(
                    f, in,
                    heap_.storeNested(layout, kernel::CellToken{ref.a}, {value(ops[valueAt]).a}));
            } else {
                readOperand(ops[valueAt], data.data() + off, static_cast<std::uint32_t>(count));
                if (!objectWords(f, in, target, {data.data() + off, count}, true)) return false;
            }
            return heapStatus(f, in, heap_.writeCell(layout, kernel::CellToken{ref.a}, data));
        } catch (const std::bad_alloc&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        } catch (const std::length_error&) {
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        }
    }

    /// Decode the one-word arguments of an edge. Plan zero needs no copies.
    bool compileScalarEdge(BodyId body, std::span<const Operand> ops, std::size_t first,
                           std::uint32_t& plan) {
        const auto& target = ops[first];
        if (target.count == 0) return true;
        if (scalarEdges_.size() >= UINT32_MAX) return false;
        const auto& params = bodyBlocks(body)[target.id].params;
        const auto& offsets = tempOff_[body.index()];
        const auto start = scalarTransfers_.size();
        for (std::size_t i = 0; i < target.count; ++i) {
            const auto& operand = ops[first + 1 + i];
            const auto& param = params[i];
            if (chunksOf(param.type) != 1 ||
                (operand.kind != Operand::Kind::Temp && operand.kind != Operand::Kind::Const)) {
                scalarTransfers_.resize(start);
                return false;
            }
            const bool constant = operand.kind == Operand::Kind::Const;
            const auto offset = constant ? constOff_[operand.id] : offsets[operand.id];
            scalarTransfers_.push_back({offset, offsets[param.temp.index()], constant});
        }
        scalarEdges_.push_back({start, target.count});
        plan = static_cast<std::uint32_t>(scalarEdges_.size());
        return true;
    }

    void transferScalarArguments(std::uint32_t plan) {
        const auto edge = scalarEdges_[plan - 1];
        const auto transfers =
            std::span<const ScalarTransfer>{scalarTransfers_}.subspan(edge.first, edge.count);
        W4 small[16];
        std::vector<W4> large;
        W4* values = edge.count <= 16 ? small : (large.resize(edge.count), large.data());
        auto* temps = tempStack_.data() + act_.base;
        for (std::size_t i = 0; i < transfers.size(); ++i)
            values[i] =
                transfers[i].constant ? consts_[transfers[i].source] : temps[transfers[i].source];
        // Even on a back edge, no parameter can replace an argument before it is read.
        for (std::size_t i = 0; i < transfers.size(); ++i)
            temps[transfers[i].dest] = values[i];
    }

    // The decoded blocks are immutable once compiled. A transfer points at its first load.
    std::vector<const ScalarCode*> transfers_;
    std::vector<bool> scalarBodies_;

    /// Decode consecutive scalar instructions, skipping over generic instructions.
    std::vector<std::optional<std::uint32_t>> returnedInputs_;
    /// By subroutine: every parameter is an input of one word that the frame
    /// holds itself. Events are left out: their transfer counts references.
    std::vector<bool> plainInputs_;
    bool plainInputs(const sir::Subroutine& s) const {
        return std::ranges::all_of(s.params, [&](const sir::Param& p) {
            if (p.dir != sir::Direction::Input || p.frameVar == sir::kNone) return false;
            const auto& row = s.frame[p.frameVar.index()];
            return row.home == sir::FrameHome::Ordinary && !row.readonly && row.dims.empty() &&
                   chunksOf(row.type) == 1 && row.type.kind != sir::TypeKind::Event &&
                   row.type.kind != sir::TypeKind::Ref;
        });
    }

    void compileScalarBlocks() {
        returnedInputs_.reserve(d_.subroutines.size());
        plainInputs_.reserve(d_.subroutines.size());
        for (const auto& s : d_.subroutines)
            plainInputs_.push_back(plainInputs(s));
        for (const auto& sub : d_.subroutines)
            returnedInputs_.push_back(d_.foreignReflection ? std::nullopt
                                                           : sir::returnedScalarInput(sub));
        scalarBodies_.resize(info_.size());
        transfers_.resize(info_.size());
        scalarBlocks_.resize(info_.size());
        for (std::uint32_t p = 0; p < scalarBlocks_.size(); ++p) {
            const auto& blocks = bodyBlocks(BodyId{p});
            scalarBlocks_[p].resize(blocks.size());
            bool complete = eventTempOff_[p].empty() && valueTempRoots_[p].empty();
            for (std::size_t b = 0; b < blocks.size(); ++b) {
                auto& words = scalarBlocks_[p][b];
                words = compileScalarBlock(BodyId{p}, blocks[b].instrs);
                complete =
                    complete && !words.empty() &&
                    words.front().runLength == blocks[b].instrs.size() &&
                    (words.back().op == ScalarOp::Br || words.back().op == ScalarOp::BrIf ||
                     words.back().op == ScalarOp::Ret || words.back().op == ScalarOp::WaitDelay);
            }
            scalarBodies_[p] = complete;
            if (!complete || blocks.size() != 1) continue;
            const auto& code = scalarBlocks_[p].front();
            const bool sliced = code.size() == 4 && code[1].op == ScalarOp::Slice &&
                                code[1].constantInputs == 0 && code[1].inputs[0] == code[0].result;
            if ((!sliced && code.size() != 3) || code[0].op != ScalarOp::Load ||
                code.back().op != ScalarOp::Ret || code.back().count != 0)
                continue;
            const auto& store = code[code.size() - 2];
            if (store.op == ScalarOp::Store && store.constantInputs == 0 &&
                store.inputs[0] == code[code.size() - 3].result)
                transfers_[p] = code.data();
        }
    }

    std::vector<ScalarCode> compileScalarBlock(BodyId body,
                                               std::span<const sir::Instr> instructions) {
        std::vector<ScalarCode> result;
        result.reserve(instructions.size());
        std::size_t first = 0;
        const auto finishRun = [&] {
            if (first == result.size()) return;
            for (; first < result.size(); ++first)
                result[first].runLength = static_cast<std::uint16_t>(result.size() - first);
        };
        for (const auto& in : instructions) {
            ScalarCode code;
            code.source = &in;
            code.width = static_cast<std::uint8_t>(in.type.width);
            code.twoState = sir::isIntegral(in.type) &&
                            (options_.approximateTwoState || !sir::isFourState(in.type));
            code.resultSigned = sir::isSigned(in.type);
            if (in.result != sir::kNone) code.result = tempOff_[body.index()][in.result.index()];
            const auto scalar = [](sir::Type type) {
                return sir::isIntegral(type) && type.width != 0 && type.width <= 64;
            };
            // What is copied as one word: a handle too, as strings are interned
            // and the heap keeps objects alive by their place.
            const auto word = [&](sir::Type type) {
                return scalar(type) || sir::isClass(type) || type.kind == sir::TypeKind::String ||
                       type.kind == sir::TypeKind::VirtualInterface;
            };
            const auto input = [&](unsigned i, const Operand& operand, bool handles = false) {
                if (operand.kind != Operand::Kind::Temp && operand.kind != Operand::Kind::Const)
                    return false;
                const auto type = typeIn(body, operand);
                if (handles ? !word(type) : !scalar(type)) return false;
                code.inputWidths[i] = static_cast<std::uint8_t>(type.width);
                if (i == 0) code.argumentSigned = sir::isSigned(type);
                code.inputs[i] = operand.kind == Operand::Kind::Temp
                                     ? tempOff_[body.index()][operand.id]
                                     : constOff_[operand.id];
                if (operand.kind == Operand::Kind::Const)
                    code.constantInputs |= static_cast<std::uint8_t>(1U << i);
                return true;
            };
            // A constant that keeps its x and z is not the one in consts_.
            const auto soughtXz = [&](const sir::Instr& at, unsigned i) {
                return options_.approximateTwoState && sir::seeksConstant(at.op, i) &&
                       at.operands[i].kind == Operand::Kind::Const &&
                       constantChunk(*soughtConstant(at.operands[i]), 0).b != 0;
            };
            const auto plain = [&](ScalarOp op, unsigned count) {
                if (!scalar(in.type) || in.operands.size() != count) return false;
                code.op = op;
                code.count = static_cast<std::uint8_t>(count);
                for (unsigned i = 0; i < count; ++i)
                    if (!input(i, in.operands[i]) || soughtXz(in, i)) return false;
                return true;
            };
            const auto cacheSlot = [&](sir::SlotId id) {
                const auto slot = kernelSlot(id);
                code.slot = slot.index();
                code.slotFourState = store_.layout(slot).domain == kernel::Domain::Four;
            };
            const auto slot = [&](const Operand& operand) {
                if (operand.kind != Operand::Kind::Slot) return false;
                const auto type = d_.slot(operand.asSlot()).type;
                const auto width = operand.width == 0 ? type.width : operand.width;
                if (!sir::isIntegral(type) || width == 0 || width > 64) return false;
                cacheSlot(operand.asSlot());
                code.element = operand.firstElem;
                code.lsb = operand.lsb;
                code.partWidth = static_cast<std::uint8_t>(operand.width);
                return true;
            };
            const auto frame = [&](const Operand& operand) {
                if (operand.kind != Operand::Kind::Frame) return false;
                const auto& row = bodyFrame(body)[operand.id];
                if (!word(row.type)) return false;
                code.slot = operand.id;
                if (row.home == sir::FrameHome::Ordinary && !row.readonly && row.dims.empty()) {
                    const auto offset = layouts_[body.index()].wordOf(operand.asFrame());
                    if (offset <= UINT32_MAX) {
                        code.directFrame = true;
                        code.element = static_cast<std::uint32_t>(offset);
                    }
                }
                return true;
            };
            bool ok = false;
            switch (in.op) {
                case Op::Load:
                    code.op = ScalarOp::Load;
                    ok = scalar(in.type) && in.operands.size() == 1 && slot(in.operands[0]);
                    if (ok) {
                        const auto& operand = in.operands[0];
                        const auto width = operand.width == 0 ? d_.slot(operand.asSlot()).type.width
                                                              : operand.width;
                        ok = width == in.type.width;
                    }
                    break;
                case Op::Store:
                case Op::Nba:
                    code.op = in.op == Op::Store ? ScalarOp::Store : ScalarOp::Nba;
                    code.count = 1;
                    ok =
                        in.operands.size() == 2 && slot(in.operands[0]) && input(0, in.operands[1]);
                    break;
                case Op::StoreBits:
                case Op::NbaBits: {
                    const auto& dest = in.operands.front();
                    if (dest.kind != Operand::Kind::Slot) break;
                    const auto& target = d_.slot(dest.asSlot());
                    const auto pos = 1 + target.dims.size();
                    code.op = in.op == Op::StoreBits ? ScalarOp::StoreBits : ScalarOp::NbaBits;
                    ok = sir::isIntegral(target.type) && in.operands.size() == pos + 2 &&
                         input(0, in.operands[pos]) && input(1, in.operands.back());
                    break;
                }
                case Op::Call: {
                    const auto sub = in.operands.front().asSubroutine();
                    const auto returned = returnedInputs_[sub.index()];
                    code.op = ScalarOp::IdentityCall;
                    ok = returned && in.result != sir::kNone && scalar(in.type) &&
                         typeIn(body, in.operands[*returned + 1]) == d_.subroutine(sub).returnType;
                    break;
                }
                case Op::LoadElem:
                case Op::StoreElem:
                case Op::NbaElem:
                    if (!in.operands.empty() && in.operands[0].kind == Operand::Kind::Slot) {
                        const auto& target = d_.slot(in.operands[0].asSlot());
                        cacheSlot(in.operands[0].asSlot());
                        if (in.op == Op::LoadElem) {
                            code.op = ScalarOp::LoadElem;
                            ok = scalar(in.type) && scalar(target.type) &&
                                 in.type.width == target.type.width &&
                                 in.operands.size() == target.dims.size() + 1;
                        } else {
                            code.op =
                                in.op == Op::StoreElem ? ScalarOp::StoreElem : ScalarOp::NbaElem;
                            ok = scalar(target.type) &&
                                 in.operands.size() == target.dims.size() + 2 &&
                                 input(0, in.operands.back());
                        }
                        if (ok && target.dims.size() == 1 && input(1, in.operands[1])) {
                            code.indexRange = &target.dims.front();
                            code.indexSigned = sir::isSigned(typeIn(body, in.operands[1]));
                            if (!options_.boundsCheck &&
                                in.operands[1].kind == Operand::Kind::Const) {
                                const auto idx = indexOf(in.operands[1]);
                                const auto [left, right] = *code.indexRange;
                                const auto [low, high] = std::minmax(left, right);
                                if (idx && *idx >= low && *idx <= high) {
                                    code.element = static_cast<std::uint32_t>(
                                        left <= right ? *idx - left : left - *idx);
                                    code.op = in.op == Op::LoadElem    ? ScalarOp::Load
                                              : in.op == Op::StoreElem ? ScalarOp::Store
                                                                       : ScalarOp::Nba;
                                    code.constantInputs &= ~2U;
                                }
                            }
                        }
                    }
                    break;
                case Op::Fload:
                    code.op = ScalarOp::LoadFrame;
                    ok = word(in.type) && in.operands.size() == 1 && frame(in.operands[0]);
                    break;
                case Op::Fstore:
                    code.op = ScalarOp::StoreFrame;
                    code.count = 1;
                    ok = in.operands.size() == 2 && frame(in.operands[0]) &&
                         input(0, in.operands[1], true);
                    break;
                case Op::ObjectRead:
                case Op::ObjectWrite: {
                    // One word of a property that is no array and no container.
                    const auto& ops = in.operands;
                    const bool read = in.op == Op::ObjectRead;
                    const auto& field = d_.classes[ops[0].id].fields[ops[0].member];
                    code.op = read ? ScalarOp::ReadProperty : ScalarOp::WriteProperty;
                    code.count = read ? 1 : 2;
                    code.slot = ops[0].id;
                    code.element = ops[0].member;
                    ok = word(field.type) && field.dims.empty() && ops.size() == code.count + 1U &&
                         input(0, ops[1], true) && (read || input(1, ops[2], true));
                    break;
                }
                case Op::Udp:
                    code.op = ScalarOp::Udp;
                    if (scalar(in.type) && !in.operands.empty() &&
                        in.operands[0].id < udpTables_.size()) {
                        code.slot = in.operands[0].id;
                        const auto count = udpTables_[code.slot].inputs;
                        ok = count <= 3 && in.operands.size() == count + 1;
                        code.count = static_cast<std::uint8_t>(count);
                        for (unsigned i = 0; ok && i < count; ++i)
                            ok = input(i, in.operands[i + 1]);
                    }
                    break;
                case Op::Bitsel:
                case Op::Partsel:
                case Op::IdxPartsel:
                    if (!options_.boundsCheck && scalar(in.type) && in.operands.size() == 2 &&
                        in.operands[1].kind == Operand::Kind::Const &&
                        sir::isIntegral(d_.constants[in.operands[1].id].type) &&
                        input(0, in.operands[0])) {
                        const auto position = indexOf(in.operands[1]);
                        if (position && *position >= 0 &&
                            static_cast<std::uint64_t>(*position) + in.type.width <=
                                code.inputWidths[0]) {
                            code.op = ScalarOp::Slice;
                            code.count = 1;
                            code.lsb = static_cast<std::uint32_t>(*position);
                            ok = true;
                        }
                    }
                    if (!ok && !options_.boundsCheck && in.op != Op::Partsel &&
                        plain(ScalarOp::IndexedSlice, 2)) {
                        code.indexSigned = sir::isSigned(typeIn(body, in.operands[1]));
                        ok = true;
                    }
                    break;
                case Op::Add: ok = plain(ScalarOp::Add, 2); break;
                case Op::Sub: ok = plain(ScalarOp::Sub, 2); break;
                case Op::Mul: ok = plain(ScalarOp::Mul, 2); break;
                case Op::Neg: ok = plain(ScalarOp::Neg, 1); break;
                case Op::Lt: ok = plain(ScalarOp::Lt, 2); break;
                case Op::Le: ok = plain(ScalarOp::Le, 2); break;
                case Op::Gt: ok = plain(ScalarOp::Gt, 2); break;
                case Op::Ge: ok = plain(ScalarOp::Ge, 2); break;
                case Op::Eq:
                case Op::Ne:
                    if (const auto kind = typeIn(body, in.operands[0]).kind;
                        kind == sir::TypeKind::Class || kind == sir::TypeKind::VirtualInterface) {
                        code.op = in.op == Op::Eq ? ScalarOp::SameObject : ScalarOp::OtherObject;
                        if (kind != sir::TypeKind::Class)
                            code.op = in.op == Op::Eq ? ScalarOp::Eq : ScalarOp::Ne;
                        code.count = 2;
                        ok = input(0, in.operands[0], true) && input(1, in.operands[1], true);
                    } else {
                        ok = plain(in.op == Op::Eq ? ScalarOp::Eq : ScalarOp::Ne, 2);
                    }
                    break;
                case Op::Ceq: ok = plain(ScalarOp::Ceq, 2); break;
                case Op::Cne: ok = plain(ScalarOp::Cne, 2); break;
                case Op::And: ok = plain(ScalarOp::And, 2); break;
                case Op::Or: ok = plain(ScalarOp::Or, 2); break;
                case Op::Xor: ok = plain(ScalarOp::Xor, 2); break;
                case Op::Xnor: ok = plain(ScalarOp::Xnor, 2); break;
                case Op::Not: ok = plain(ScalarOp::Not, 1); break;
                case Op::Lnot: ok = plain(ScalarOp::Lnot, 1); break;
                case Op::Truth: ok = plain(ScalarOp::Truth, 1); break;
                case Op::Land: ok = plain(ScalarOp::Land, 2); break;
                case Op::Lor: ok = plain(ScalarOp::Lor, 2); break;
                case Op::Shl: ok = plain(ScalarOp::Shl, 2); break;
                case Op::Shr: ok = plain(ScalarOp::Shr, 2); break;
                case Op::Ashr: ok = plain(ScalarOp::Ashr, 2); break;
                case Op::Select: ok = plain(ScalarOp::Select, 3); break;
                case Op::Concat:
                    ok = !in.operands.empty() && in.operands.size() <= 3 &&
                         plain(ScalarOp::Concat, static_cast<unsigned>(in.operands.size()));
                    break;
                case Op::Zext:
                case Op::To2:
                case Op::To4: ok = plain(ScalarOp::Move, 1); break;
                case Op::Sext: ok = plain(ScalarOp::Sext, 1); break;
                case Op::Trunc: ok = plain(ScalarOp::Trunc, 1); break;
                case Op::Br:
                case Op::BrIf: {
                    const bool conditional = in.op == Op::BrIf;
                    const std::size_t taken = conditional ? 1 : 0;
                    const auto& ops = in.operands;
                    const std::size_t other = taken + 1 + ops[taken].count;
                    if (conditional && !input(0, ops[0])) break;
                    const auto edgeCount = scalarEdges_.size();
                    const auto transferCount = scalarTransfers_.size();
                    ok = compileScalarEdge(body, ops, taken, code.inputs[1]) &&
                         (!conditional || compileScalarEdge(body, ops, other, code.inputs[2]));
                    if (ok) {
                        code.op = conditional ? ScalarOp::BrIf : ScalarOp::Br;
                        code.slot = ops[taken].id;
                        if (conditional) code.element = ops[other].id;
                    } else {
                        scalarEdges_.resize(edgeCount);
                        scalarTransfers_.resize(transferCount);
                    }
                    break;
                }
                case Op::WaitDelay:
                    ok = in.operands.size() == 2 && input(0, in.operands[0]);
                    if (ok) {
                        code.op = ScalarOp::WaitDelay;
                        code.slot = in.operands[1].id;
                    }
                    break;
                case Op::Ret:
                    code.op = ScalarOp::Ret;
                    code.count = static_cast<std::uint8_t>(in.operands.size());
                    ok = in.operands.empty() || (code.count == 1 && input(0, in.operands[0]));
                    break;
                default: break;
            }
            if (!ok) {
                finishRun();
                continue;
            }
            if (result.size() - first == UINT16_MAX) finishRun();
            code.changesState = changesState(in, sir::postponedAccess(d_, in));
            // Check even a pure first instruction for status inherited from a caller.
            code.checkSchedulerAfter =
                result.size() == first || code.op == ScalarOp::Store || code.op == ScalarOp::Nba ||
                code.op == ScalarOp::StoreElem || code.op == ScalarOp::NbaElem ||
                code.op == ScalarOp::LoadElem || code.op == ScalarOp::LoadFrame ||
                code.op == ScalarOp::StoreFrame || code.op == ScalarOp::StoreBits ||
                code.op == ScalarOp::WriteProperty || code.op == ScalarOp::NbaBits ||
                code.op == ScalarOp::IdentityCall || code.op == ScalarOp::Br ||
                code.op == ScalarOp::BrIf;
            result.push_back(code);
            // Packed indexing commonly widens an index, subtracts the lower
            // bound, and multiplies by the element width. Keep the three SIR
            // results and steps, but pass the intermediate values in registers.
            if (code.op == ScalarOp::Mul && result.size() - first >= 3) {
                auto& move = result[result.size() - 3];
                const auto& sub = result[result.size() - 2];
                if (move.op == ScalarOp::Move && sub.op == ScalarOp::Sub &&
                    sub.constantInputs == 2 && code.constantInputs == 2 &&
                    sub.inputs[0] == move.result && code.inputs[0] == sub.result &&
                    !move.checkSchedulerAfter && !sub.checkSchedulerAfter &&
                    !code.checkSchedulerAfter)
                    move.op = ScalarOp::ScaledOffset;
            }
        }
        finishRun();
        result.shrink_to_fit();
        return result;
    }

    bool exceedsStepLimit(std::uint64_t& steps) const {
        return !kernel::takeStep(steps, options_.maxSteps);
    }

    void instructionLimit(const sir::Process& p) {
        const std::string n = std::to_string(options_.maxSteps);
        std::string note = "process \"";
        note += p.name;
        note += "\" ran ";
        note += n;
        note += " instructions without waiting (--max-steps=";
        note += n;
        note += ')';
        sched_.setEndNote(std::move(note));
        sched_.requestEnd(kernel::EndReason::ZeroTimeLimit, 1);
    }

    [[gnu::always_inline]] std::optional<Exit> runScalarBlock(Frame& f, const sir::Process& p,
                                                              std::span<const ScalarCode> code,
                                                              std::uint64_t& steps, bool wasStopped,
                                                              bool wasFinished, bool collectsValues,
                                                              sir::BlockId& next, W4& ret) {
        if (!wasFinished && f.finished) return Exit::Killed;
        const auto limit = options_.maxSteps;
        bool checkSteps = !kernel::stepsFit(steps, code.size(), limit);
        const bool postponed = sched_.inPostponed();
        for (auto it = code.begin(); it != code.end(); ++it) {
            const auto& word = *it;
            if (checkSteps) [[unlikely]] {
                if (!kernel::takeStep(steps, limit)) {
                    instructionLimit(p);
                    return Exit::Stop;
                }
            } else {
                ++steps;
            }
            if (postponed && word.changesState) [[unlikely]] {
                designError(f, *word.source, "a write or an event in the Postponed region");
                return Exit::Error;
            }
            const auto v = [&](unsigned i) {
                return (word.constantInputs & (1U << i)) != 0
                           ? consts_[word.inputs[i]]
                           : tempStack_[act_.base + word.inputs[i]];
            };
            const auto set = [&](W4 value) {
                if (word.twoState) value = kernel::to2(value);
                tempStack_[act_.base + word.result] = value;
            };
            const auto indexedElement = [&]() -> std::optional<std::uint32_t> {
                const auto& in = *word.source;
                if (options_.boundsCheck) checkBounds(in);
                if (word.indexRange == nullptr)
                    return elementOf(d_.slot(in.operands[0].asSlot()).dims, in.operands, 1);
                const auto index = kernel::position4(v(1), word.inputWidths[1], word.indexSigned);
                const auto [left, right] = *word.indexRange;
                const auto [low, high] = std::minmax(left, right);
                if (!index || *index < low || *index > high) return std::nullopt;
                return static_cast<std::uint32_t>(left <= right ? *index - left : left - *index);
            };
            switch (word.op) {
                case ScalarOp::IdentityCall: {
                    const auto result = call(f, *word.source, steps);
                    if (result != Exit::Ret) return result;
                    normalizeResult(*word.source);
                    // The call consumed its callee's logical instructions.
                    checkSteps = !kernel::stepsFit(steps, code.size(), limit);
                    break;
                }
                case ScalarOp::StoreBits:
                case ScalarOp::NbaBits: {
                    const auto& in = *word.source;
                    if (options_.boundsCheck) checkBounds(in);
                    const auto& target = in.operands.front();
                    const auto& dims = d_.slot(target.asSlot()).dims;
                    const auto elem = dims.empty() ? std::optional<std::uint32_t>{0}
                                                   : elementOf(dims, in.operands, 1);
                    if (elem)
                        storeBits(f, target.asSlot(), *elem,
                                  kernel::position4(v(0), word.inputWidths[0], word.argumentSigned),
                                  v(1), word.inputWidths[1], word.op == ScalarOp::NbaBits, 0,
                                  target.lsb, target.width);
                    break;
                }
                case ScalarOp::Load:
                    set(readSlotWord(kernel::SlotId{word.slot}, word.element, word.lsb, word.width,
                                     word.slotFourState));
                    break;
                case ScalarOp::Store:
                    writeSlot(kernel::SlotId{word.slot}, word.element, word.lsb, word.partWidth,
                              v(0));
                    break;
                case ScalarOp::Nba:
                    nbaSlot(f, kernel::SlotId{word.slot}, word.element, word.lsb, word.partWidth,
                            v(0));
                    break;
                case ScalarOp::LoadElem: {
                    const auto slot = kernel::SlotId{word.slot};
                    const auto element = indexedElement();
                    set(element ? readSlotWord(slot, *element, 0, word.width, word.slotFourState)
                                : defaultValue(word.source->type));
                    break;
                }
                case ScalarOp::StoreElem:
                case ScalarOp::NbaElem: {
                    const auto slot = kernel::SlotId{word.slot};
                    const auto element = indexedElement();
                    if (element) {
                        if (word.op == ScalarOp::StoreElem)
                            writeSlot(slot, *element, 0, 0, v(0));
                        else
                            nbaSlot(f, slot, *element, 0, 0, v(0));
                    }
                    break;
                }
                case ScalarOp::LoadFrame: {
                    const auto* cell = scalarFrameWord(word);
                    set(cell != nullptr ? *cell : frameVar(sir::FrameVarId{word.slot}));
                    break;
                }
                case ScalarOp::StoreFrame:
                    if (auto* cell = scalarFrameWord(word))
                        *cell = v(0);
                    else
                        writeFrame(sir::FrameVarId{word.slot}, v(0));
                    break;
                case ScalarOp::ReadProperty: {
                    W4 value{};
                    if (!objectStatus(
                            f, *word.source,
                            heapPlan().readWord(objectOf(v(0)), propertyOf(word), 0, value)))
                        return Exit::Error;
                    set(value);
                    break;
                }
                case ScalarOp::WriteProperty:
                    if (!objectStatus(
                            f, *word.source,
                            heapPlan().writeWord(objectOf(v(0)), propertyOf(word), 0, v(1))))
                        return Exit::Error;
                    sched_.flushHeapChanges();
                    break;
                case ScalarOp::SameObject:
                case ScalarOp::OtherObject: {
                    const auto same = heap_.equalObjects(objectOf(v(0)), objectOf(v(1)));
                    if (!objectStatus(f, *word.source, same.error)) return Exit::Error;
                    set({same.value == (word.op == ScalarOp::SameObject) ? 1U : 0U, 0});
                    break;
                }
                case ScalarOp::Udp: {
                    std::array<std::uint8_t, 3> values{};
                    for (unsigned i = 0; i < word.count; ++i) {
                        const auto value = v(i);
                        values[i] = (value.b & 1U) != 0 ? kernel::kUdpX
                                                        : static_cast<std::uint8_t>(value.a & 1U);
                    }
                    const auto output = kernel::udpOutput(udpTables_[word.slot], values.data());
                    set(output == kernel::kUdpX ? W4{1, 1} : W4{output, 0});
                    break;
                }
                case ScalarOp::Add: set(kernel::add4(v(0), v(1), word.width)); break;
                case ScalarOp::Sub: set(kernel::sub4(v(0), v(1), word.width)); break;
                case ScalarOp::Mul: set(kernel::mul4(v(0), v(1), word.width)); break;
                case ScalarOp::Neg: set(kernel::neg4(v(0), word.width)); break;
                case ScalarOp::Lt:
                    set(kernel::lt4(v(0), v(1), word.inputWidths[0], word.argumentSigned));
                    break;
                case ScalarOp::Le:
                    set(kernel::le4(v(0), v(1), word.inputWidths[0], word.argumentSigned));
                    break;
                case ScalarOp::Gt:
                    set(kernel::gt4(v(0), v(1), word.inputWidths[0], word.argumentSigned));
                    break;
                case ScalarOp::Ge:
                    set(kernel::ge4(v(0), v(1), word.inputWidths[0], word.argumentSigned));
                    break;
                case ScalarOp::Eq: set(kernel::eq4(v(0), v(1))); break;
                case ScalarOp::Ne: set(kernel::ne4(v(0), v(1))); break;
                case ScalarOp::Ceq: set(kernel::ceq4(v(0), v(1))); break;
                case ScalarOp::Cne: set(kernel::cne4(v(0), v(1))); break;
                case ScalarOp::And: set(kernel::and4(v(0), v(1))); break;
                case ScalarOp::Or: set(kernel::or4(v(0), v(1))); break;
                case ScalarOp::Xor: set(kernel::xor4(v(0), v(1))); break;
                case ScalarOp::Xnor: set(kernel::xnor4(v(0), v(1), word.width)); break;
                case ScalarOp::Not: set(kernel::not4(v(0), word.width)); break;
                case ScalarOp::Lnot: set(kernel::lnot4(v(0))); break;
                case ScalarOp::Truth: set(kernel::truth4(v(0))); break;
                case ScalarOp::Land: set(kernel::land4(v(0), v(1))); break;
                case ScalarOp::Lor: set(kernel::lor4(v(0), v(1))); break;
                case ScalarOp::Shl: set(kernel::shl4(v(0), v(1), word.width)); break;
                case ScalarOp::Shr: set(kernel::shr4(v(0), v(1), word.width)); break;
                case ScalarOp::Ashr:
                    set(kernel::ashr4(v(0), v(1), word.width, word.resultSigned));
                    break;
                case ScalarOp::Select: set(kernel::select4(v(0), v(1), v(2), word.width)); break;
                case ScalarOp::Concat: {
                    W4 result{0, 0};
                    for (unsigned i = 0; i < word.count; ++i)
                        result = kernel::concat4(result, v(i), word.inputWidths[i]);
                    set(result);
                    break;
                }
                case ScalarOp::ScaledOffset: {
                    if (checkSteps) {
                        set(v(0));
                        break;
                    }
                    const auto& sub = *++it;
                    const auto& mul = *++it;
                    W4 index = v(0);
                    if (word.twoState) index = kernel::to2(index);
                    tempStack_[act_.base + word.result] = index;
                    W4 delta = kernel::sub4(index, consts_[sub.inputs[1]], sub.width);
                    if (sub.twoState) delta = kernel::to2(delta);
                    tempStack_[act_.base + sub.result] = delta;
                    W4 offset = kernel::mul4(delta, consts_[mul.inputs[1]], mul.width);
                    tempStack_[act_.base + mul.result] =
                        mul.twoState ? kernel::to2(offset) : offset;
                    steps += 2;
                    break;
                }
                case ScalarOp::Move: set(v(0)); break;
                case ScalarOp::Sext:
                    set(kernel::sext4(v(0), word.inputWidths[0], word.width));
                    break;
                case ScalarOp::Trunc: set(kernel::trunc4(v(0), word.width)); break;
                case ScalarOp::Slice:
                    set(kernel::bits4(v(0), word.inputWidths[0], word.lsb, word.width));
                    break;
                case ScalarOp::IndexedSlice: {
                    const auto pos = kernel::position4(v(1), word.inputWidths[1], word.indexSigned);
                    set(pos ? kernel::bits4(v(0), word.inputWidths[0], *pos, word.width)
                            : kernel::allX(word.width));
                    break;
                }
                case ScalarOp::Br:
                case ScalarOp::BrIf: {
                    const bool taken = word.op == ScalarOp::Br || kernel::trueBit(v(0));
                    const auto plan = word.inputs[taken ? 1 : 2];
                    if (plan != 0) transferScalarArguments(plan);
                    next = sir::BlockId{taken ? word.slot : word.element};
                    if (!finishBranch(f, *word.source, collectsValues)) return Exit::Stop;
                    break;
                }
                case ScalarOp::WaitDelay: {
                    noteWait(f, word.source->loc);
                    const W4 ticks = v(0);
                    sched_.waitDelay(f.kernelId, ticks.b != 0 ? 0 : ticks.a);
                    if (nativeCheck_ && f.calls.empty())
                        nativeCheck_->registered({.kind = detail::NativeCheck::Wait::Delay,
                                                  .ticks = ticks.b != 0 ? 0 : ticks.a,
                                                  .token = word.slot + 1});
                    if (sched_.takeOverflow()) {
                        designError(f, *word.source,
                                    "the delay takes the time past the largest time");
                        return Exit::Error;
                    }
                    resumeAt(f) = sir::BlockId{word.slot};
                    return Exit::Waiting;
                }
                case ScalarOp::Ret:
                    if (word.count != 0) ret = v(0);
                    return Exit::Ret;
                case ScalarOp::Watched:
                    // The instruction itself takes the step that was taken here.
                    --steps;
                    watchedWord_ = &word;
                    return Exit::Watched;
            }
            if (!word.checkSchedulerAfter) continue;
            if (sched_.ending()) return Exit::Stop;
            if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
            if (sched_.takeOverflow()) {
                designError(f, *word.source, "the delay takes the time past the largest time");
                return Exit::Error;
            }
            // Cancellation originally took effect before the next instruction.
            if (!wasFinished && f.finished && &word != &code.back()) return Exit::Killed;
        }
        return std::nullopt;
    }

    bool finishBranch(Frame& f, const sir::Instr& in, bool collectsValues) {
        // SIGINT is looked at on each branch, including loop back edges (RUNTIME_ABI.md 4.4).
        const bool interrupted = sched_.takeInterrupt();
        if (nativeCheck_) nativeCheck_->branch(interrupted);
        if (interrupted) return false;
        if (!collectsValues) return true;
        collectAtInstruction(f, in);
        return !sched_.ending();
    }

    const ScalarCode* watchedWord_ = nullptr;
    /// Goes on at the instruction of that word, in a block that is all words.
    [[gnu::noinline, gnu::cold]] Exit runWatched(Frame& f, sir::BlockId b, std::uint64_t& steps,
                                                 W4& ret) {
        first_ = static_cast<std::size_t>(watchedWord_ -
                                          scalarBlocks_[act_.body.index()][b.index()].data());
        return runBody(f, b, steps, ret);
    }
    std::size_t first_ = 0;  ///< Where the next block to run begins.
    Exit runTransfer(Frame& f, const ScalarCode* copy, std::uint64_t& steps, bool wasStopped,
                     bool wasFinished) {
        const auto& load = copy[0];
        const auto& store = copy[copy->runLength - 2];
        W4 value = readSlotWord(kernel::SlotId{load.slot}, load.element, load.lsb, load.width,
                                load.slotFourState);
        if (load.twoState) value = kernel::to2(value);
        tempStack_[act_.base + load.result] = value;
        ++steps;
        if (sched_.ending()) return Exit::Stop;
        if (sched_.takeOverflow()) {
            designError(f, *load.source, "the delay takes the time past the largest time");
            return Exit::Error;
        }
        if (copy->runLength == 4) {
            const auto& slice = copy[1];
            value = kernel::bits4(value, slice.inputWidths[0], slice.lsb, slice.width);
            if (slice.twoState) value = kernel::to2(value);
            tempStack_[act_.base + slice.result] = value;
            ++steps;
        }
        ++steps;
        writeSlot(kernel::SlotId{store.slot}, store.element, store.lsb, store.partWidth, value);
        if (sched_.ending()) return Exit::Stop;
        if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
        if (sched_.takeOverflow()) {
            designError(f, *store.source, "the delay takes the time past the largest time");
            return Exit::Error;
        }
        if (!wasFinished && f.finished) return Exit::Killed;
        ++steps;
        return Exit::Ret;
    }

    void normalizeResult(const sir::Instr& in) {
        if (options_.approximateTwoState && in.result != sir::kNone && sir::isIntegral(in.type)) {
            auto* result = &temp(in.result);
            for (std::uint32_t i = 0; i < chunksOf(in.type); ++i)
                result[i] = kernel::to2(result[i]);
        }
    }

    /// A non-suspending, single-block continuous body always restarts at entry.
    kernel::Status runContinuous(Frame& f, std::uint64_t& steps) {
        const auto index = f.process.index();
        const auto& proc = d_.process(f.process);
        sched_.waitPrepared(f.kernelId, triggerWaits_[index]);
        if (!triggerWaitReady(proc)) return kernel::Status::Stop;
        enter({bodyOfProcess(f.process), 0, f.varsId});
        NativeRoots native{*this, f, f.varsId};
        const bool stopped = sched_.programStopped(f.kernelId);
        const bool finished = f.finished;
        const auto* transfer = transfers_[index];
        Exit result;
        if (transfer != nullptr && !sched_.inPostponed() &&
            kernel::stepsFit(0, transfer->runLength, options_.maxSteps)) {
            result = runTransfer(f, transfer, steps, stopped, finished);
        } else {
            sir::BlockId next = sir::kNone;
            W4 ret{};
            result = runScalarBlock(f, proc, scalarBlocks_[index].front(), steps, stopped, finished,
                                    bodyCollects_[index], next, ret)
                         .value_or(Exit::Error);
            if (result == Exit::Watched) [[unlikely]]
                result = runWatched(f, sir::kEntryBlock, steps, ret);
        }
        return result == Exit::Ret ? kernel::Status::Waiting : static_cast<kernel::Status>(result);
    }

    Exit runProcessBody(Frame& f, sir::BlockId b, std::uint64_t& steps, W4& ret) {
        const auto index = act_.body.index();
        if (!scalarBodies_[index]) return runBody(f, b, steps, ret);
        NativeRoots native{*this, f, act_.varsId};
        const bool wasStopped = sched_.programStopped(f.kernelId);
        const bool wasFinished = f.finished;
        const auto* copy = transfers_[index];
        if (copy != nullptr && !sched_.inPostponed() &&
            kernel::stepsFit(steps, copy->runLength, options_.maxSteps)) {
            return runTransfer(f, copy, steps, wasStopped, wasFinished);
        }
        const auto& blocks = scalarBlocks_[index];
        const auto& p = d_.process(f.process);
        const bool collects = bodyCollects_[index];
        const bool shared = f.roles != nullptr && f.calls.empty() && !isSubBody(act_.body);
        for (;;) {
            sir::BlockId next = sir::kNone;
            const auto result = runScalarBlock(f, p, blocks[b.index()], steps, wasStopped,
                                               wasFinished, collects, next, ret);
            if (result) {
                if (*result != Exit::Watched) return *result;
                return runWatched(f, b, steps, ret);
            }
            b = next;
            if (shared && stopsAt(f, b)) {
                f.block = b;
                return Exit::HandOver;
            }
        }
    }

    /// Runs the current body (act_) from block b until a wait, its ret, an
    /// error or the end of the simulation. A ret's value goes to `ret`.
    /// Arms the wait of an event control for f and leaves it waiting
    /// (SIR_SPEC.md 7.2). A covergroup's sampling process is armed by
    /// the construction (ASSERTION_COVERAGE_SPEC, "Sampling").
    Exit waitEvent(Frame& f, const sir::Process& p, const sir::Instr& in) {
        const auto& ops = in.operands;
        noteWait(f, in.loc);
        items_.clear();
        monitors_.clear();
        namedItems_.clear();
        // The kernel keeps pointers into these.
        f.iffs.clear();
        f.iffs.reserve(ops.size());
        f.watches.clear();
        f.watches.reserve(ops.size());
        enum class LastItem { Slot, Watch, Named };
        LastItem last = LastItem::Slot;
        for (std::size_t i = 0; i + 1 < ops.size(); ++i) {
            const Operand& o = ops[i];
            if (o.kind == Operand::Kind::Subroutine &&
                d_.subroutines[o.id].kind == sir::SubroutineKind::Watch) {
                monitors_.push_back(watchMonitor(f, o));
                if (sched_.ending()) return Exit::Error;
                last = LastItem::Watch;
            } else if (o.kind == Operand::Kind::Subroutine) {  // the item's iff
                if (last == LastItem::Watch)
                    withIff(f, monitors_.back(), o.asSubroutine());
                else if (last == LastItem::Named)
                    withIff(f, namedItems_.back(), o.asSubroutine());
                else
                    withIff(f, items_.back(), o.asSubroutine());
            } else if (o.kind != Operand::Kind::Slot ||
                       d_.slot(o.asSlot()).type.kind == sir::TypeKind::Event) {
                namedItems_.push_back({eventValue(o)});
                last = LastItem::Named;
            } else {
                kernel::WaitItem item;
                item.part = {kernelSlot(o.asSlot()), o.firstElem, o.numElems, o.lsb, o.width};
                item.edge = kernelEdge(o.edge);
                items_.push_back(item);
                last = LastItem::Slot;
            }
        }
        const auto status = sched_.waitAnyValues(f.kernelId, items_, monitors_, namedItems_);
        if (nativeCheck_ && f.calls.empty()) checkedEventWait(ops.back().id + 1);
        if (sched_.heapMonitorLimited()) {
            reportHeapMonitorLimit(instanceOf(p), in.loc);
            return Exit::Stop;
        }
        if (!eventStatus(f, in, status)) return Exit::Error;
        resumeAt(f) = ops.back().asBlock();
        return Exit::Waiting;
    }

    Exit runBody(Frame& f, sir::BlockId b, std::uint64_t& steps, W4& ret,
                 kernel::ManagedEventPin* eventReturn = nullptr,
                 kernel::ObjectPin* objectReturn = nullptr) {
        NativeRoots native{*this, f, act_.varsId};
        detail::EventTemporaries::Region eventRegion{eventTemps_, act_.base, bodyTemps(act_.body),
                                                     eventTempOff_[act_.body.index()]};
        detail::ValueTemporaries::Region valueRegion{valueTemps_, act_.base, bodyTemps(act_.body),
                                                     valueTempRoots_[act_.body.index()]};
        // A confirmed report can run after its originating process ended.
        // Stop only when this execution is newly canceled by the kernel.
        const bool wasStopped = sched_.programStopped(f.kernelId);
        const bool wasFinished = f.finished;
        const sir::Process& p = d_.process(f.process);
        const BodyId body = act_.body;
        const bool collectsValues = bodyCollects_[body.index()];
        const auto& blocks = bodyBlocks(body);
        const auto& decoded = scalarBlocks_[body.index()];
        const auto& metadata = info_[body.index()];
        const bool shared = f.roles != nullptr && !isSubBody(body);
        for (;;) {
            std::span<const ScalarCode> scalar = decoded[b.index()];
            const auto& instrs = blocks[b.index()].instrs;
            const auto& blockInfo = metadata[b.index()];
            bool jumped = false;
            std::size_t k = 0;
            if (first_ != 0) [[unlikely]]
                scalar = scalar.subspan(k = std::exchange(first_, 0));
            for (; k < instrs.size() && !jumped; ++k) {
                const sir::Instr& in = instrs[k];
                if (!scalar.empty() && scalar.front().source == &in) {
                    const auto count = scalar.front().runLength;
                    sir::BlockId next = sir::kNone;
                    if (const auto result =
                            runScalarBlock(f, p, scalar.first(count), steps, wasStopped,
                                           wasFinished, collectsValues, next, ret)) {
                        if (*result != Exit::Watched) return *result;
                        // On to that instruction, and then the words after it.
                        const auto done = static_cast<std::size_t>(watchedWord_ - scalar.data());
                        scalar = scalar.subspan(done + 1);
                        k += done - 1;
                        continue;
                    }
                    if (next != sir::kNone) {
                        b = next;
                        jumped = true;
                    }
                    scalar = scalar.subspan(count);
                    k += count - 1U;
                    continue;
                }
                if (!wasFinished && f.finished) return Exit::Killed;
                if (exceedsStepLimit(steps)) [[unlikely]] {
                    instructionLimit(p);
                    return Exit::Stop;
                }
                // Nothing may be written or scheduled from the Postponed
                // region (4.4.2.9, SCHEDULER_SPEC.md 2.2): a run-time error.
                if (sched_.inPostponed() && changesState(in, blockInfo[k].postponed)) [[unlikely]] {
                    designError(f, in, "a write or an event in the Postponed region");
                    return Exit::Error;
                }
                const auto& ops = in.operands;
                const auto apart = blockInfo[k].apart;
                if (apart > InstrInfo::kObjectOp) [[unlikely]]
                    if (const auto stop = statementsAt(f, in, wasStopped, wasFinished))
                        return *stop;
                if ((apart & InstrInfo::kObjectOp) != 0) {
                    const auto result = objectInstruction(f, in, blockInfo[k], steps);
                    if (result == Exit::Disabled && unwindsHere(f)) {
                        b = goOn(f, b, jumped);
                        continue;
                    }
                    if (result != Exit::Ret) return result;
                    normalizeResult(in);
                    sched_.flushHeapChanges();
                    if (sched_.ending()) return Exit::Stop;
                    if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
                    continue;
                }
                switch (in.op) {
                    case Op::DefaultInit: fillSourceDefault(&temp(in.result), in.type); break;
                    case Op::Br:
                        b = takeBranch(ops, 0);
                        jumped = true;
                        if (!finishBranch(f, in, collectsValues)) return Exit::Stop;
                        break;
                    case Op::BrIf: {
                        const std::size_t second = 2 + ops[1].count;
                        b = takeBranch(ops, kernel::trueBit(value(ops[0])) ? 1 : second);
                        jumped = true;
                        if (!finishBranch(f, in, collectsValues)) return Exit::Stop;
                        break;
                    }
                    case Op::Ret:
                        if (!ops.empty()) {
                            ret = value(ops[0]);
                            if (eventReturn != nullptr && (ret.a >> 32) != 0) {
                                auto pin = events_.retain({ret.a});
                                if (!eventStatus(f, in, pin.error)) return Exit::Error;
                                *eventReturn = std::move(pin.value);
                            }
                            if (objectReturn != nullptr) {
                                const auto object = detail::localObject(heap_, typeOf(ops[0]), ret);
                                if (!objectStatus(f, in, object.error)) return Exit::Error;
                                auto pin = heap_.pinObject(object.value);
                                if (!objectStatus(f, in, pin.error)) return Exit::Error;
                                *objectReturn = std::move(pin.value);
                            }
                            // A value wider than 64 bits goes back in retWide_.
                            if (const std::uint32_t c = chunksOf(typeOf(ops[0])); c > 1) {
                                retWide_.resize(c);
                                readOperand(ops[0], retWide_.data(), c);
                            }
                        }
                        return Exit::Ret;
                    case Op::WaitDpi: return startDpi(f, in, blockInfo[k], steps);
                    case Op::CallTask:
                        if (f.mixed && nativeCheck_ && f.calls.empty()) {
                            nativeCheck_->expectTask(
                                b.index(), ops.back().id + 1,
                                readArgs(d_.subroutine(ops.front().asSubroutine()), ops));
                            return Exit::Entered;
                        }
                        return enterTask(f, in);
                    case Op::Call: {
                        const Exit e = call(f, in, steps);
                        if (e == Exit::Disabled && unwindsHere(f)) {
                            b = goOn(f, b, jumped);  // a disable ended the call
                            break;
                        }
                        if (e != Exit::Ret) return e;
                        if (sched_.ending()) return Exit::Stop;
                        if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
                        break;
                    }
                    case Op::ActivationEnter:
                    case Op::ActivationLeave: {
                        auto* environment = environmentOf(act_.varsId);
                        if (environment == nullptr) {
                            frameStatus(kernel::ActivationError::InvalidBinding);
                            return Exit::Error;
                        }
                        if (in.op == Op::ActivationEnter)
                            frameStatus(environment->enter(sir::ActivationScopeId{ops[0].id}));
                        else {
                            const auto depth = environment->active().size();
                            const auto error =
                                environment->leave(sir::ActivationScopeId{ops[0].id});
                            frameStatus(error);
                            if (error == kernel::ActivationError::None)
                                references_.release(act_.varsId.index(), depth);
                        }
                        if (sched_.ending()) return Exit::Stop;
                        break;
                    }
                    case Op::ScopeEnter:
                        f.scopes.push_back({ops[0].id, ops[1].asBlock(),
                                            static_cast<std::uint32_t>(f.calls.size()),
                                            static_cast<std::uint32_t>(f.syncCalls.size()),
                                            f.forkState.births(), act_.varsId,
                                            activationDepth(act_.varsId)});
                        break;
                    case Op::ScopeLeave: leaveScope(f, ops[0].id); break;
                    case Op::DisableScope:
                    case Op::DisableTask: {
                        bool any = false;
                        const Exit e = disable(f, in, any);
                        if (any && (blockInfo[k].apart & InstrInfo::kWatched) != 0) {
                            toldOfDisable(in);
                            if (sched_.ending()) return Exit::Stop;
                        }
                        if (e == Exit::Ret) break;
                        if (e == Exit::Disabled && unwindsHere(f)) {
                            b = goOn(f, b, jumped);
                            break;
                        }
                        return e;
                    }
                    case Op::Fork:
                    case Op::WaitFork: {
                        noteWait(f, in.loc);
                        if (in.op == Op::Fork)
                            fork(f, ops);
                        else
                            f.forkState.waitFork();
                        resumeAt(f) = ops.back().asBlock();
                        if (f.forkState.waiting() && waitJoin(f)) return Exit::Waiting;
                        b = resumeAt(f);
                        jumped = true;
                        break;
                    }
                    case Op::DisableFork: disableFork(f); break;
                    case Op::ProcessSelf:
                    case Op::ProcessStatus:
                    case Op::ProcessKill:
                    case Op::ProcessRandstate:
                    case Op::ProcessRandstateSet:
                    case Op::ProcessSrandom:
                    case Op::ProcessSuspendOther:
                    case Op::ProcessResume: {
                        const Exit e = processInstruction(f, in);
                        if (e != Exit::Ret) return e;
                        break;
                    }
                    case Op::Randomize: {
                        const Exit e = randomizeObject(f, in, steps);
                        if (e != Exit::Ret) return e;
                        break;
                    }
                    case Op::RandomizeVars: {
                        const Exit e = randomizeVariables(f, p, in, steps);
                        if (e != Exit::Ret) return e;
                        break;
                    }
                    case Op::DesignError:
                        // SIR_SPEC.md 5.10: the run ends as at other design errors.
                        designError(f, in, std::string(ops[0].text));
                        return Exit::Error;
                    case Op::ClockingDrive: {
                        // SIR_SPEC.md 5.13: the kernel decides when the
                        // drive matures and updates the output.
                        std::vector<W4> bits = chunks(ops[2]);
                        std::int64_t width = typeOf(ops[2]).width;
                        std::int64_t position = 0;
                        if (ops.size() == 5) {
                            const auto pos = indexOf(ops[4]);
                            if (!pos) break;  // An x or z position writes nothing.
                            position = *pos;
                        }
                        if (position < 0) {
                            // Only the bits from the output's bit 0 on.
                            if (-position >= width) break;
                            std::vector<W4> rest(
                                kernel::wide::chunks(static_cast<std::uint32_t>(width + position)));
                            kernel::wide::bits(
                                rest.data(), static_cast<std::uint32_t>(width + position),
                                bits.data(), static_cast<std::uint32_t>(width), -position);
                            bits = std::move(rest);
                            width += position;
                            position = 0;
                        }
                        if (position > UINT32_MAX) break;
                        static_cast<void>(sched_.driveClocking(
                            clockingOfEvent_[ops[0].id],
                            static_cast<std::uint32_t>(value(ops[1]).a),
                            static_cast<std::uint32_t>(position), static_cast<std::uint32_t>(width),
                            bits, value(ops[3]).a));
                        break;
                    }
                    case Op::SemaphoreNew:
                    case Op::SemaphorePut:
                    case Op::SemaphoreTryget:
                    case Op::MailboxNew:
                    case Op::MailboxBound:
                    case Op::MailboxNotify: {
                        SyncState* state = syncState(f, in, value(ops[0]));
                        if (state == nullptr) return Exit::Error;
                        const auto count = static_cast<std::int32_t>(
                            ops.size() > 1 ? static_cast<std::uint32_t>(value(ops[1]).a) : 0);
                        // A negative count is an error (15.3.2); try_get()
                        // has a result for it, 0, and goes on (15.3.4,
                        // SCHEDULER_SPEC.md 16.2).
                        if (in.op == Op::SemaphoreTryget && count < 0) {
                            temp(in.result) = {};
                            designErrorWithResult(f, in, "negative semaphore key count");
                            break;
                        }
                        if (in.op == Op::SemaphorePut && count < 0) {
                            designError(f, in, "negative semaphore key count");
                            return Exit::Error;
                        }
                        if (in.op == Op::SemaphoreNew)
                            state->keys = count;
                        else if (in.op == Op::SemaphorePut) {
                            state->keys += count;
                            serveSemaphore(*state);
                        } else if (in.op == Op::SemaphoreTryget) {
                            // A request does not pass a waiting one (I11).
                            const bool ok = state->waiters.empty() && state->keys >= count;
                            if (ok) state->keys -= count;
                            temp(in.result) = {ok ? 1U : 0U, 0};
                        } else if (in.op == Op::MailboxNew)
                            state->bound = count;
                        else if (in.op == Op::MailboxBound)
                            temp(in.result) = {static_cast<std::uint32_t>(state->bound), 0};
                        else if (state->changed != kernel::kNone)
                            sched_.trigger(state->changed);
                        break;
                    }
                    case Op::SemaphoreGet: {
                        noteWait(f, in.loc);
                        SyncState* state = syncState(f, in, value(ops[0]));
                        if (state == nullptr) return Exit::Error;
                        const auto count =
                            static_cast<std::int32_t>(static_cast<std::uint32_t>(value(ops[1]).a));
                        if (count < 0) {
                            designError(f, in, "negative semaphore key count");
                            return Exit::Error;
                        }
                        resumeAt(f) = ops[2].asBlock();
                        if (state->waiters.empty() && state->keys >= count) {
                            state->keys -= count;
                            b = resumeAt(f);
                            jumped = true;
                            break;
                        }
                        // Into the FIFO queue, until a grant triggers its event.
                        kernel::EventId event;
                        if (freeSyncEvents_.empty())
                            event = sched_.addEvent();
                        else {
                            event = freeSyncEvents_.back();
                            freeSyncEvents_.pop_back();
                        }
                        state->waiters.push_back({&f, count, event});
                        f.semaphoreWait = syncIdentity(value(ops[0]), in);
                        sched_.waitNamed(f.kernelId, event, false);
                        return Exit::Waiting;
                    }
                    case Op::MailboxWait: {
                        noteWait(f, in.loc);
                        SyncState* state = syncState(f, in, value(ops[0]));
                        if (state == nullptr) return Exit::Error;
                        if (state->changed == kernel::kNone) state->changed = sched_.addEvent();
                        sched_.waitNamed(f.kernelId, state->changed, false);
                        resumeAt(f) = ops[1].asBlock();
                        return Exit::Waiting;
                    }
                    case Op::ProcessAwait: {
                        noteWait(f, in.loc);
                        ProcessBinding* binding = processBinding(f, in, value(ops[0]));
                        if (binding == nullptr) return Exit::Error;
                        resumeAt(f) = ops[1].asBlock();
                        if (binding->ended) {
                            b = resumeAt(f);
                            jumped = true;
                            break;
                        }
                        if (binding->frame == &f) {
                            designError(f, in,
                                        "await of the process that runs (IEEE 1800-2023 9.7)");
                            return Exit::Error;
                        }
                        if (binding->endEvent == kernel::kNone)
                            binding->endEvent = sched_.addEvent();
                        sched_.waitNamed(f.kernelId, binding->endEvent, false);
                        return Exit::Waiting;
                    }
                    case Op::ProcessSuspend: {
                        noteWait(f, in.loc);
                        resumeAt(f) = ops[1].asBlock();
                        const Exit e = processInstruction(f, in);
                        if (e != Exit::Ret) return e;
                        b = resumeAt(f);
                        jumped = true;
                        break;
                    }
                    case Op::WaitDelay: {
                        noteWait(f, in.loc);
                        const std::optional<std::uint64_t> t = ticksOf(ops[0]);
                        if (t) sched_.waitDelay(f.kernelId, *t);
                        if (t && nativeCheck_ && f.calls.empty())
                            nativeCheck_->registered({.kind = detail::NativeCheck::Wait::Delay,
                                                      .ticks = *t,
                                                      .token = ops[1].id + 1});
                        if (!t || sched_.takeOverflow()) {
                            designError(f, in, "the delay takes the time past the largest time");
                            return Exit::Error;
                        }
                        resumeAt(f) = ops[1].asBlock();
                        return Exit::Waiting;
                    }
                    case Op::EventNew: {
                        if (!heapReady_) {
                            heapSite_ = in.loc;
                            heapInstance_ = instanceOf(p);
                        }
                        if (!eventsReady_) {
                            eventKernelSlots_.assign(store_.size(), false);
                            for (const auto slot : eventSlots_)
                                eventKernelSlots_[slot.index()] = true;
                            eventsReady_ = true;
                            sched_.setSafePointHook({&collectSafePoint, this});
                        }
                        if (sched_.permitsEventCollection() && events_.allocatedObjects() != 0 &&
                            !events_.hasReusableObject()) {
                            const auto previousSite = heapSite_;
                            const auto previousInstance = heapInstance_;
                            heapSite_ = in.loc;
                            heapInstance_ = instanceOf(p);
                            try {
                                collectRoots(true);
                            } catch (const std::bad_alloc&) {
                                collectionLimit(true);
                            } catch (const std::length_error&) {
                                collectionLimit(true);
                            }
                            heapSite_ = previousSite;
                            heapInstance_ = previousInstance;
                            if (sched_.ending()) return Exit::Error;
                        }
                        auto created = events_.create();
                        if (!eventStatus(f, in, created.error)) return Exit::Error;
                        temp(in.result) = {created.value.token().bits, 0};
                        break;
                    }
                    case Op::NbaEvent:
                        if (!executeNbaEvent(f, in)) return Exit::Error;
                        break;
                    case Op::WaitEvent: return waitEvent(f, p, in);
                    case Op::WaitCond: {
                        noteWait(f, in.loc);
                        const std::optional<bool> waits = waitCond(f, ops[0].asSubroutine(), steps);
                        if (sched_.heapMonitorLimited()) {
                            reportHeapMonitorLimit(instanceOf(p), in.loc);
                            return Exit::Stop;
                        }
                        if (!waits) return sched_.ending() ? Exit::Stop : Exit::Error;
                        if (*waits) {
                            resumeAt(f) = ops[1].asBlock();
                            return Exit::Waiting;
                        }
                        b = ops[1].asBlock();
                        jumped = true;
                        break;
                    }
                    case Op::WaitNamed: {
                        noteWait(f, in.loc);
                        if (!eventStatus(f, in,
                                         sched_.waitNamedValue(f.kernelId, eventValue(ops[0]))))
                            return Exit::Error;
                        resumeAt(f) = ops[1].asBlock();
                        return Exit::Waiting;
                    }
                    case Op::WaitExpect:
                        noteWait(f, in.loc);
                        return expectProperty(f, p, in) ? Exit::Waiting : Exit::Error;
                    case Op::WaitOrder: {
                        noteWait(f, in.loc);
                        const auto done = ops[ops.size() - 2].asBlock();
                        orderEvents_.clear();
                        for (const auto& o : std::span(ops).first(ops.size() - 2))
                            orderEvents_.push_back(eventValue(o));
                        // A failure sends the waiting activation to the last
                        // operand before it goes on.
                        f.orderFailed = ops.back().asBlock();
                        const auto failed = [](void* frame) {
                            auto& waiting = *static_cast<Frame*>(frame);
                            resumeAt(waiting) = waiting.orderFailed;
                        };
                        bool complete = false;
                        if (!eventStatus(f, in,
                                         sched_.waitOrderValues(f.kernelId, orderEvents_, failed,
                                                                &f, complete)))
                            return Exit::Error;
                        if (!complete) {
                            resumeAt(f) = done;
                            return Exit::Waiting;
                        }
                        b = done;
                        jumped = true;
                        break;
                    }
                    case Op::Trigger:
                    case Op::TriggerNb: {
                        const auto target = eventValue(ops[0]);
                        const auto status =
                            in.op == Op::Trigger
                                ? sched_.triggerValue(target)
                                : sched_.triggerNbValue(f.kernelId, target,
                                                        ops.size() > 1
                                                            ? ticksOf(ops[1])
                                                            : std::optional<std::uint64_t>{0});
                        if (!eventStatus(f, in, status)) return Exit::Error;
                        break;
                    }
                    case Op::Builtin:
                        builtin(f, in, blockInfo[k]);
                        if (sched_.ending()) return Exit::Error;
                        break;
                    case Op::DriveDelay: {
                        const std::vector<std::uint64_t> buf = slotWords(ops[0], ops[1]);
                        if (!gateDelayed(blockInfo[k])) {
                            // As store would: the value, then each side.
                            const kernel::SlotBits at{.slot = kernelSlot(ops[0].asSlot()),
                                                      .elem = ops[0].firstElem,
                                                      .lsb = ops[0].lsb,
                                                      .width = ops[0].width};
                            {
                                ObserverScope observer(sched_, nativeCheck_, at, buf.data());
                                sched_.write(at, buf.data());
                            }
                            for (std::size_t i = 5; i + 1 < ops.size(); i += 2)
                                writeSlot(ops[i].asSlot(), ops[i].firstElem, ops[i].lsb, 1,
                                          value(ops[i + 1]));
                            break;
                        }
                        const std::optional<std::uint64_t> rise = ticksOf(ops[2]);
                        const std::optional<std::uint64_t> fall = ticksOf(ops[3]);
                        const std::optional<std::uint64_t> off = ticksOf(ops[4]);
                        if (!rise || !fall || !off) {
                            designError(f, in, "the delay takes the time past the largest time");
                            return Exit::Error;
                        }
                        std::vector<kernel::DelayedSideUpdate> sides;
                        sides.reserve((ops.size() - 5) / 2);
                        for (std::size_t i = 5; i + 1 < ops.size(); i += 2)
                            sides.push_back(
                                {{kernelSlot(ops[i].asSlot()), ops[i].firstElem, ops[i].lsb, 1},
                                 (value(ops[i + 1]).a & 1) != 0});
                        sched_.driveDelayed(blockInfo[k].driver,
                                            {.slot = kernelSlot(ops[0].asSlot()),
                                             .elem = ops[0].firstElem,
                                             .lsb = ops[0].lsb,
                                             .width = ops[0].width},
                                            buf.data(), *rise, *fall, *off, sides);
                        reportPulse(in);
                        break;
                    }
                    case Op::DriveWholeDelay:
                        if (!driveWhole(f, in, blockInfo[k].driver)) return Exit::Error;
                        break;
                    case Op::WritesBegin:
                    case Op::WritesEnd:
                        if (!joinWrites(f, in)) return Exit::Error;
                        if (sched_.ending()) return Exit::Error;
                        break;
                    case Op::StrengthEdge:
                    case Op::StrengthEdgeDelay: {
                        const auto state = kernel::strengthConduction(
                            value(ops[1]), blockInfo[k].strengthEdgeActiveHigh);
                        kernel::StrengthError error;
                        if (in.op == Op::StrengthEdge || !gateDelayed(blockInfo[k]))
                            error = sched_.setStrengthEdge(ops[0].id, state);
                        else {
                            const auto on = ticksOf(ops[2]), off = ticksOf(ops[3]);
                            if (!on || !off) {
                                designError(f, in,
                                            "the delay takes the time past the largest time");
                                return Exit::Error;
                            }
                            error = sched_.setStrengthEdgeDelayed(ops[0].id, state, *on, *off);
                        }
                        reportPulse(in);
                        if (error != kernel::StrengthError::None) {
                            if (sched_.takeOverflow())
                                designError(f, in,
                                            "the delay takes the time past the largest time");
                            else if (error == kernel::StrengthError::ResourceLimit)
                                sched_.resourceLimit();
                            else
                                sched_.fail("invalid passive strength edge");
                            return Exit::Error;
                        }
                        break;
                    }
                    case Op::StrengthDrive:
                    case Op::StrengthDriveDelay: {
                        const auto captured = chunks(ops[1]);
                        const auto range = kernel::strengthRangeAt(captured, 0);
                        if (!range) {
                            sched_.fail("invalid complete strength drive");
                            return Exit::Error;
                        }
                        kernel::StrengthError error;
                        if (in.op == Op::StrengthDrive || !gateDelayed(blockInfo[k]))
                            error = sched_.driveStrength(ops[0].id, *range);
                        else {
                            const auto rise = ticksOf(ops[2]), fall = ticksOf(ops[3]),
                                       off = ticksOf(ops[4]);
                            if (!rise || !fall || !off) {
                                designError(f, in,
                                            "the delay takes the time past the largest time");
                                return Exit::Error;
                            }
                            error =
                                sched_.driveStrengthDelayed(ops[0].id, *range, *rise, *fall, *off);
                        }
                        reportPulse(in);
                        if (error != kernel::StrengthError::None) {
                            if (sched_.ending()) return Exit::Error;
                            if (sched_.takeOverflow())
                                designError(f, in,
                                            "the delay takes the time past the largest time");
                            else if (error == kernel::StrengthError::ResourceLimit)
                                sched_.resourceLimit();
                            else
                                sched_.fail("invalid physical strength origin");
                            return Exit::Error;
                        }
                        break;
                    }
                    case Op::StrengthLoad:
                    case Op::StrengthMake:
                    case Op::StrengthValue:
                    case Op::StrengthMos:
                        if (!strengthInstruction(in, blockInfo[k])) return Exit::Error;
                        break;
                    case Op::Resolve: resolve(in, blockInfo[k]); break;
                    case Op::Syscall: {
                        const InstrInfo& info = blockInfo[k];
                        if (info.task == SysTask::Stacktrace) {
                            stacktrace(f, in);
                            break;
                        }
                        if (info.task == SysTask::Urandom || info.task == SysTask::UrandomRange) {
                            urandom(f, in, info.task == SysTask::UrandomRange);
                            break;
                        }
                        if (info.task == SysTask::DpiCall) {
                            const Exit e = dpiCall(f, p, in, info, steps);
                            if (e == Exit::Disabled && unwindsHere(f)) {
                                b = goOn(f, b, jumped);
                                break;
                            }
                            if (e != Exit::Ret) return e;
                        } else if (!syscall(f, p, in, info, steps)) {
                            return Exit::Error;
                        }
                        if (sched_.ending()) return Exit::Stop;
                        if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
                        break;
                    }
                    case Op::OverrideStart: {
                        const Exit e = overrideStart(in, blockInfo[k], steps);
                        if (e != Exit::Ret) return e;
                        if (sched_.ending()) return Exit::Stop;
                        if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
                        break;
                    }
                    case Op::Strobe:
                        if (ops.size() < 2)
                            sched_.strobe(overrides_[ops[0].id]->kernelId);
                        else  // $fstrobe: the files of its descriptor now (SYSTEM_TASKS.md 6.2)
                            sched_.strobe(overrides_[ops[0].id]->kernelId,
                                          fileTargets(in, value(ops[1]), "$fstrobe"));
                        break;
                    case Op::Monitor: {
                        if (ops.size() >= 2) {
                            // $fmonitor: one more monitor, with a frame of
                            // its own, printing to the files of its
                            // descriptor now (SYSTEM_TASKS.md 6.2).
                            kernel::FileTargets to = fileTargets(in, value(ops[1]), "$fmonitor");
                            Frame& m = newFrame(ops[0].asProcess());
                            m.kernelId = sched_.addProcess(&resume, &m, kernel::Group::Active);
                            if (sched_.tracingRace())
                                sched_.nameRaceProcess(m.kernelId, m.process.index());
                            const auto& deps = depsOf(bodyOfProcess(ops[0].asProcess()));
                            sched_.addFileMonitor(
                                m.kernelId, deps.slots, std::move(to),
                                {deps.heap,
                                 deps.privateContainers.empty() ? nullptr : &keepHeapRead, &deps,
                                 deps.strength});
                            // It lives until its files close; sweep frees
                            // the frame when the kernel says it ended.
                            fileMonitorFrames_.push_back(&m);
                            break;
                        }
                        // The new monitor starts afresh and shows what it
                        // reads (SYSTEM_TASKS.md 4).
                        Frame& m = *overrides_[ops[0].id];
                        freshVars(m);
                        monitor_ = &m;
                        const auto& deps = depsOf(bodyOfProcess(ops[0].asProcess()));
                        sched_.setMonitor(m.kernelId, deps.slots,
                                          {deps.heap,
                                           deps.privateContainers.empty() ? nullptr : &keepHeapRead,
                                           &deps, deps.strength});
                        break;
                    }
                    case Op::OverrideStop: {
                        const kernel::Hold level = holdLevel(blockInfo[k]);
                        for (std::size_t i = 1; i < ops.size(); ++i)
                            sched_.release(level, partOf(ops[i]));
                        dropIdle(level);
                        break;
                    }
                    case Op::StoreOverride: {
                        const std::vector<std::uint64_t> buf = slotWords(ops[1], ops[2]);
                        sched_.writeHeld(holdLevel(blockInfo[k]), f.kernelId,
                                         {.slot = kernelSlot(ops[1].asSlot()),
                                          .elem = ops[1].firstElem,
                                          .lsb = ops[1].lsb,
                                          .width = ops[1].width},
                                         buf.data());
                        break;
                    }
                    default:
                        if (!execute(f, p, in, blockInfo[k])) return Exit::Error;
                        if (sched_.ending()) return Exit::Stop;
                        if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
                        break;
                }
                normalizeResult(in);
                // An NBA, a ->> or a driver's update with a delay past the
                // largest time (SCHEDULER_SPEC.md 8): a run-time error.
                if (sched_.takeOverflow()) {
                    designError(f, in, "the delay takes the time past the largest time");
                    return Exit::Error;
                }
            }
            if (!jumped) {
                fail(p, "block bb" + std::to_string(b.index()) + " has no terminator");
                return Exit::Error;
            }
            if (shared && stopsAt(f, b)) {
                f.block = b;
                return Exit::HandOver;
            }
        }
    }

    // --- Procedural continuous assignments (SIR_SPEC.md 5.6) ---

    static kernel::Hold holdLevel(const InstrInfo& info) {
        return info.textFlag ? kernel::Hold::Force : kernel::Hold::Assign;
    }

    [[nodiscard]] kernel::SlotPart partOf(const Operand& o) const {
        return {kernelSlot(o.asSlot()), o.firstElem, o.numElems, o.lsb, o.width};
    }

    /// override.start: the targets go to the override process, which runs
    /// once now and then whenever what it reads changes. A process that no
    /// longer holds anything stops (10.6.1, 10.6.2).
    Exit overrideStart(const sir::Instr& in, const InstrInfo& info, std::uint64_t& steps) {
        const auto& ops = in.operands;
        const kernel::Hold level = holdLevel(info);
        Frame& o = *overrides_[ops[1].id];
        for (std::size_t i = 2; i < ops.size(); ++i)
            sched_.hold(level, o.kernelId, partOf(ops[i]));
        dropIdle(level);
        // It holds its targets from now, and so waits on its triggers
        // before it runs (sensitiveWhileRunning).
        o.holding = true;
        o.level = level;
        waitTriggers(o, d_.process(ops[1].asProcess()));
        const Act caller = act_;
        enter({bodyOfProcess(ops[1].asProcess()), caller.base + bodyTemps(caller.body), o.varsId});
        W4 ret{0, 0};
        const Exit e = runBody(o, sir::kEntryBlock, steps, ret);
        act_ = caller;
        return e;
    }

    // --- wait (expr) (SIR_SPEC.md 7.2) ---

    /// Runs guard g on the frame of the activation that waits: the process,
    /// or its innermost task call. Empty on an error.
    std::optional<bool> guard(Frame& f, sir::SubroutineId g, std::uint64_t& steps) {
        W4 ret{0, 0};
        if (!runWaiter(f, g, steps, ret)) return std::nullopt;
        return kernel::trueBit(ret);
    }

    /// Runs guard or watch g like guard(), its value in ret (and in
    /// retWide_ when wider than 64 bits). False on an error.
    bool runWaiter(Frame& f, sir::SubroutineId g, std::uint64_t& steps, W4& ret) {
        const VarsId varsId = f.calls.empty() ? f.varsId : f.calls.back().varsId;
        return runInFrame(f, g, steps, ret, varsId);
    }

    // A VPI call can be inside an automatic function. Its active variables
    // can differ from those of the waiting task in the same process.
    bool runInFrame(Frame& f, sir::SubroutineId g, std::uint64_t& steps, W4& ret, VarsId varsId) {
        // The kernel calls it in the middle of a write, which may be deep
        // in the calls of another process (SCHEDULER_SPEC.md 9.5).
        if (stack_.nearlyUsedUp()) {
            stackLimit(d_.subroutine(g).instance, d_.subroutine(g).loc);
            return false;
        }
        const Act caller = act_;
        try {
            Environment::Pins pins;
            if (const auto* environment = environmentOf(varsId)) {
                auto retained = environment->pin();
                if (!retained) throw StorageFailure{retained.error};
                pins = std::move(retained.value);
            }
            enter({bodyOf(g), caller.base + bodyTemps(caller.body), varsId});
            const Exit e = runBody(f, sir::kEntryBlock, steps, ret);
            act_ = caller;
            return e == Exit::Ret;
        } catch (const StorageFailure& failure) {
            frameStatus(failure.error);
        } catch (const std::bad_alloc&) {
            sched_.outOfMemory();
        } catch (const std::length_error&) {
            sched_.outOfMemory();
        }
        act_ = caller;
        return false;
    }

    /// What a body (a guard, or a postponed process) reads, found on its
    /// first use.
    const GuardDeps& depsOf(BodyId body) {
        if (guardDeps_.empty()) guardDeps_.resize(processCount() + d_.subroutines.size());
        std::optional<GuardDeps>& cached = guardDeps_[body.index()];
        if (cached) return *cached;
        GuardDeps deps{sir::monitorReads(d_, bodyOwner(body), patternShapes_), this, {}};
        // The kernel's parts, made from the SIR's slots in one place (#39).
        for (const sir::SlotRange& r : deps.reads)
            deps.slots.push_back({kernelSlot(r.slot), r.firstElem, r.numElems, r.lsb, r.width});
        return cached.emplace(std::move(deps));
    }

    /// The frame variables of a process back to their values at its start.
    void freshVars(Frame& f) {
        const std::vector<W4> fresh = newVars(bodyOfProcess(f.process));
        std::copy(fresh.begin(), fresh.end(), f.vars.begin());
    }

    /// What a monitor record of frame f depends on: the slot parts guard or
    /// watch `body` reads, those its refs refer to now, and for
    /// ev.triggered the events its event slots hold now (15.5.3). A ref to
    /// an automatic variable is left out: only its own process writes it.
    /// The body reads the frame of the activation that waits, so a ref is
    /// found where the body's own reads find it, by its layout (SIR_SPEC.md
    /// 7.4).
    static kernel::HeapResult<bool> keepHeapRead(const void* frame,
                                                 kernel::HeapRoot root) noexcept {
        const auto& deps = *static_cast<const GuardDeps*>(frame);
        const auto& vm = *deps.vm;
        try {
            std::vector<kernel::HeapRoot> privateRoots;
            for (const auto slot : deps.privateContainers)
                for (std::uint64_t e = 0; e < sir::elementCount(vm.d_.slot(slot)); ++e)
                    privateRoots.push_back(kernel::HeapRoot::container(
                        {*vm.store_.element(vm.kernelSlot(slot), static_cast<std::uint32_t>(e))}));
            const auto privateRead = vm.heap_.reaches(privateRoots, root);
            return {!privateRead.value, privateRead.status};
        } catch (const std::bad_alloc&) {
            return {false, {kernel::HeapError::ResourceLimit}};
        } catch (const std::length_error&) {
            return {false, {kernel::HeapError::ResourceLimit}};
        }
    }

    void dropHeapWaits() noexcept {
        sched_.cancelNbaEvents();
        for (const auto& f : frames_) {
            if (f.released || f.kernelId == kernel::kNone) continue;
            sched_.detachDisplayMonitor(f.kernelId);
            sched_.cancelWait(f.kernelId);
        }
    }

    void reportHeapMonitorLimit(sir::InstanceId instance, sir::SourceLoc loc) {
        if (!heapMonitorReported_) {
            const auto failed = sched_.failedHeapMonitorProcess();
            for (const auto& frame : frames_)
                if (!frame.released && frame.kernelId == failed) {
                    const auto& process = d_.process(frame.process);
                    instance = instanceOf(process);
                    loc = process.loc;
                    break;
                }
            heapMonitorReported_ = true;
            limitAt(instance, loc, "container monitor resource limit");
        }
    }

    const GuardDeps& staticReadsOf(BodyId body, kernel::MonitorSpec& m) {
        const GuardDeps& deps = depsOf(body);
        m.heap = deps.heap;
        if (!deps.privateContainers.empty()) {
            m.heapReadFilter = &keepHeapRead;
            m.heapReadFrame = &deps;
        }
        m.slots = deps.slots;
        m.captureEvents = deps.events;
        return deps;
    }

    bool readsOf(const Frame& f, BodyId body, kernel::MonitorSpec& m) {
        const GuardDeps& deps = staticReadsOf(body, m);
        const VarsId vars = f.calls.empty() ? f.varsId : f.calls.back().varsId;
        if (const auto* environment = environmentOf(vars)) {
            m.activation.capture = true;
            for (std::uint32_t row = 0; row < bodyFrame(body).size(); ++row) {
                const auto binding = environment->binding(sir::FrameVarId{row});
                if (binding) m.activation.bindings.push_back(binding.value);
            }
            for (const auto& read : deps.frames) {
                const auto& row = bodyFrame(body)[read.var.index()];
                if (row.home == sir::FrameHome::Ordinary) continue;
                const auto binding = environment->binding(read.var);
                if (!binding) {
                    frameStatus(binding.error);
                    return false;
                }
                m.activation.parts.push_back({binding.value, 0,
                                              static_cast<std::uint32_t>(sir::elementCount(row)),
                                              read.lsb, read.width});
            }
        }
        for (const GuardDeps::RefRead& rr : deps.refs) {
            W4 r{};
            frameStatus(framePlace(body, vars, rr.var).read({&r, 1}));
            if (isHeapRef(r)) {
                m.heap = true;
                continue;
            }
            if (isScopedRef(r)) {
                const auto& formal = bodyFrame(body)[rr.var.index()];
                const auto width = sir::isIntegral(formal.target) ? formal.target.width
                                   : formal.target.kind == sir::TypeKind::ShortReal ? 32U
                                   : formal.target.kind == sir::TypeKind::Void      ? 0U
                                                                                    : 64U;
                const auto selected = width == 0 ? references_.resolveWord(r.a, rr.leaf)
                                                 : references_.resolve(r.a, rr.leaf, width);
                if (!selected) {
                    frameStatus(selected.error);
                    return false;
                }
                const auto& at = selected.value;
                m.activation.capture = true;
                m.activation.bindings.push_back(at.binding);
                m.activation.parts.push_back(
                    {at.binding, at.element,
                     rr.anyElement ? static_cast<std::uint32_t>(sir::elementCount(formal)) : 1,
                     at.lsb, at.width});
                continue;
            }
            if (isFrameRef(r)) continue;
            m.slots.push_back({kernelSlot(leafSlot(refSlot(r), rr.leaf)),
                               rr.anyElement ? 0 : refElem(r), rr.anyElement ? 0U : 1U, 0, 0});
        }
        return true;
    }

    /// wait.cond: goes on when the guard is true, else waits on a monitor
    /// record that wakes the process when the guard becomes true
    /// (SCHEDULER_SPEC.md 9.3, 9.5). Returns whether it waits; empty on an
    /// error.
    std::optional<bool> waitCond(Frame& f, sir::SubroutineId g, std::uint64_t& steps) {
        const std::optional<bool> now = guard(f, g, steps);
        if (!now || *now) return now ? std::optional<bool>(false) : std::nullopt;
        kernel::MonitorSpec m;
        if (!readsOf(f, bodyOf(g), m)) return std::nullopt;
        m.eval = &evalCond;
        m.frame = &f;
        m.domain = kernel::Domain::Two;
        m.width = 1;
        m.untilTrue = true;
        f.cond = g;
        sched_.waitMonitor(f.kernelId, m);
        return true;
    }

    // --- disable (SIR_SPEC.md 7.2, SCHEDULER_SPEC.md 10.4) ---

    /// Whether the disable that sends the running frame on goes on in the
    /// body running now.
    static bool unwindsHere(const Frame& f) {
        return f.unwind && f.unwind->at(f.calls.size(), f.syncCalls.size());
    }

    /// Where the running body goes on after a disable: its exit block, or
    /// the instruction after the call it ended (block b).
    static sir::BlockId goOn(Frame& f, sir::BlockId b, bool& jumped) {
        const sir::BlockId exit = f.unwind.has_value() ? f.unwind->exit : sir::kNone;
        f.unwind.reset();
        if (exit == sir::kNone) return b;
        jumped = true;
        return exit;
    }

    /// scope.leave: the innermost activation of the block at this level
    /// ends, with any left inside it.
    void unwindValues(VarsId vars, std::size_t depth) {
        if (auto* environment = environmentOf(vars)) {
            references_.release(vars.index(), depth + 1);
            frameStatus(environment->unwind(depth));
        }
    }
    void leaveScope(Frame& f, std::uint32_t scope) {
        for (std::size_t i = f.scopes.size(); i-- > 0;) {
            const Frame::ScopeAct& a = f.scopes[i];
            if (a.scope == scope && a.calls == f.calls.size() && a.sync == f.syncCalls.size()) {
                unwindValues(a.varsId, a.activationDepth);
                f.scopes.resize(i);
                return;
            }
        }
    }

    /// Ends the children a frame made from birth number `from` on, with
    /// their descendants.
    void killChildren(Frame& f, std::uint64_t from) {
        for (Frame* c : childrenFrom(f, from)) {
            if (c->released) continue;
            if (!c->finished) {
                sched_.kill(c->kernelId);
                ended(*c, true);
            }
            disableFork(*c);
        }
    }

    /// Whether going on at block b of a process body reaches its end with
    /// nothing else done: scope leaves and jumps, then ret. A disable that
    /// goes on there ends the process (SCHEDULER_SPEC.md 10.6).
    bool endsAt(BodyId body, sir::BlockId b) const {
        const auto blocks = bodyBlocks(body);
        for (int hops = 0; hops < 16 && b.index() < blocks.size(); ++hops) {
            const auto& instrs = blocks[b.index()].instrs;
            std::size_t k = 0;
            while (k < instrs.size() && instrs[k].op == Op::ScopeLeave)
                ++k;
            if (k + 1 != instrs.size()) return false;
            if (instrs[k].op == Op::Ret) return true;
            if (instrs[k].op != Op::Br || instrs[k].operands.size() != 1) return false;
            b = instrs[k].operands[0].asBlock();
        }
        return false;
    }
    /// The identity of a semaphore or mailbox handle (0 for an invalid one).
    std::uint64_t syncIdentity(W4 handle, const sir::Instr& in) {
        const auto token = detail::localObject(heap_, typeOf(in.operands[0]), handle);
        if (token.error != kernel::ObjectError::None) return 0;
        const auto id = heap_.objectId(token.value);
        return id.error == kernel::ObjectError::None ? id.value : 0;
    }
    /// The state of a semaphore or mailbox, made when first used, or nullptr
    /// after a run-time error (a null handle, J2).
    SyncState* syncState(Frame& f, const sir::Instr& in, W4 handle) {
        const auto token = detail::localObject(heap_, typeOf(in.operands[0]), handle);
        if (!objectStatus(f, in, token.error)) return nullptr;
        const auto id = heap_.objectId(token.value);
        if (!objectStatus(f, in, id.error)) return nullptr;
        return &syncStates_[id.value];
    }
    /// Gives keys to the waiting gets, first in, first out (15.3.3): each one
    /// served goes on at its continuation when its event is triggered.
    void serveSemaphore(SyncState& state) {
        while (!state.waiters.empty() && state.waiters.front().keys <= state.keys) {
            const SyncWaiter w = state.waiters.front();
            state.waiters.pop_front();
            state.keys -= w.keys;
            w.frame->semaphoreWait = 0;
            sched_.trigger(w.event);
            freeSyncEvents_.push_back(w.event);
        }
    }
    /// The binding of a process handle, or nullptr after a run-time error
    /// (a null handle, J2; a handle no process.self made cannot exist).
    ProcessBinding* processBinding(Frame& f, const sir::Instr& in, W4 handle) {
        const auto token = detail::localObject(heap_, typeOf(in.operands[0]), handle);
        if (!objectStatus(f, in, token.error)) return nullptr;
        const auto id = heap_.objectId(token.value);
        if (!objectStatus(f, in, id.error)) return nullptr;
        const auto found = processBindings_.find(id.value);
        if (found == processBindings_.end()) {
            designError(f, in, "a process handle that no process gave");
            return nullptr;
        }
        return &found->second;
    }
    static std::string randstateText(std::uint64_t state) {
        static constexpr char digits[] = "0123456789abcdef";
        std::string text(16, '0');
        for (std::size_t i = 0; i < 16; ++i)
            text[15 - i] = digits[(state >> (4 * i)) & 0xF];
        return text;
    }
    static std::optional<std::uint64_t> randstateValue(std::string_view text) {
        if (text.size() != 16) return std::nullopt;
        std::uint64_t state = 0;
        for (const char c : text) {
            const int digit = c >= '0' && c <= '9'   ? c - '0'
                              : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                     : -1;
            if (digit < 0) return std::nullopt;
            state = (state << 4) | static_cast<std::uint64_t>(digit);
        }
        return state;
    }
    /// process.self, status, kill and the random state (SIR_SPEC.md 7.7;
    /// SCHEDULER_SPEC.md 10.6).
    /// The bound on a random array's size (RANDOMIZE_SPEC, the second
    /// slice), and how many combinations the first phase counts exactly:
    /// one size, 0 to the bound and one more, and a little more.
    static constexpr std::uint64_t kMaxRandomSize = 65536;
    static constexpr const char* kMissingKey =
        "a constraint selects an element of an associative array by a key that it does not have "
        "(18.5.7.1)";
    static constexpr std::uint64_t kExactSizeCombinations = std::uint64_t{1} << 17;

    /// A call of a function in a constraint (18.5.11): its row, the object
    /// whose block it is in, and the indices of the loops around it.
    struct ConstraintCall {
        sir::ConstraintExprId row{sir::kNone};
        kernel::ObjectToken object{};
        std::uint64_t identity = 0;
        std::vector<std::int64_t> loops;
    };
    /// The calls of one randomization, each made once for the same arguments.
    struct ConstraintCalls {
        std::vector<ConstraintCall> calls;
        std::map<std::tuple<std::uint64_t, std::uint32_t, std::vector<std::int64_t>,
                            std::vector<std::uint64_t>>,
                 std::uint64_t>
            values;
        std::size_t first = 0;     ///< The instruction's operand for argument 0.
        Exit stopped = Exit::Ret;  ///< How a call ended that did not return.
        bool unknown = false;      ///< A call returned x or z bits.
        bool invalid = false;      ///< A constraint reads through a null handle or bad index.
    };
    /// Whether an operand of a call is a value of the solver: the others are
    /// values of the caller, and the object of the block.
    bool solverOperand(sir::ConstraintExprId id) const {
        const auto& row = d_.constraintExprs[id.index()];
        using RK = sir::ConstraintExpr::Kind;
        return row.kind != RK::Argument && (row.kind != RK::Field || !row.path.empty()) &&
               !isKeyVariable(row);
    }
    /// The variable of a loop over an associative array whose keys are strings.
    static bool isKeyVariable(const sir::ConstraintExpr& row) {
        return row.kind == sir::ConstraintExpr::Kind::Loop &&
               row.type.kind == sir::TypeKind::String;
    }
    /// The ranks of the soft items by their places (18.5.13.1), the lowest first.
    template <class Place>
    static void rankSoftItems(detail::ConstraintProblem& problem, std::span<const Place> places) {
        std::vector<Place> ranked;
        for (std::size_t i = 0; i < places.size(); ++i)
            if (problem.items[i].soft) ranked.push_back(places[i]);
        std::ranges::sort(ranked);
        for (std::size_t i = 0; i < places.size(); ++i)
            if (problem.items[i].soft)
                problem.items[i].rank = static_cast<std::uint64_t>(
                    std::ranges::lower_bound(ranked, places[i]) - ranked.begin());
    }
    /// The nodes of an operation's operands. The elements of a list are each an
    /// item of the Inside (11.4.13), whose other bound is the same list.
    /// `stepsOf` gives the loop variables of each step of a reduction, and
    /// `bind` the node of a row.
    template <class Steps, class Bind>
    bool bindOperands(const sir::ConstraintExpr& row, const std::vector<std::int64_t>& loops,
                      const Steps& stepsOf, const Bind& bind,
                      std::vector<std::uint32_t>& out) const {
        const auto listed = [&](auto& self, const sir::ConstraintExpr& list,
                                const std::vector<std::int64_t>& around) -> bool {
            std::vector<std::vector<std::int64_t>> each;
            if (!stepsOf(list, around, each)) return false;
            const auto& element = d_.constraintExprs[list.operands[0].index()];
            for (const auto& inner : each) {
                if (sir::isElementList(element)) {
                    if (!self(self, element, inner)) return false;
                    continue;
                }
                const auto item = bind(list.operands[0], inner);
                if (!item) return false;
                out.insert(out.end(), 2, *item);
            }
            return true;
        };
        for (std::size_t k = 0; k < row.operands.size(); ++k) {
            const auto& of = d_.constraintExprs[row.operands[k].index()];
            if (sir::isElementList(of)) {
                if (!listed(listed, of, loops)) return false;
                ++k;
                continue;
            }
            const auto operand = bind(row.operands[k], loops);
            if (!operand) return false;
            out.push_back(*operand);
        }
        return true;
    }
    /// The errors of a constraint that is being bound, which its binder has.
    struct BindErrors {
        std::string& error;
        bool &invalidAccess, &unknownState;
    };
    /// The element that a Select chooses (RANDOMIZE_SPEC.md, "Random indexes"):
    /// of a known key that one alone, and otherwise one of those that are
    /// there, as the solver chooses the key. `steps` are the loop variables of
    /// each step of its loop, and `bind` gives the node of a row.
    template <class Bind>
    std::optional<std::uint32_t>
    bindSelection(const sir::ConstraintExpr& row, const std::vector<std::int64_t>& loops,
                  const std::vector<std::vector<std::int64_t>>& steps, const Bind& bind,
                  detail::NodeMaker& nodes, const std::vector<bool>& isKnown,
                  const std::vector<std::uint64_t>& known, BindErrors errors) const {
        const auto subject = bind(row.operands[2], loops);
        if (!subject) return {};
        const bool random = !isKnown[*subject];
        if (random && !nodes.allows(steps.size())) {
            errors.error = "random indexes that select from more than " +
                           std::to_string(detail::kMostChoices) +
                           " elements in the constraints [kirima-constraint-unsupported]";
            return {};
        }
        std::vector<detail::NodeMaker::Element> elements;
        for (const auto& step : steps) {
            const auto key = bind(row.operands[1], step);
            if (!key) return {};
            if (!random) {
                if (known[*key] == known[*subject]) return bind(row.operands[0], step);
                continue;
            }
            const auto value = bind(row.operands[0], step);
            if (value) {
                elements.push_back({*key, *value});
            } else if (errors.invalidAccess && !errors.unknownState) {
                // Behind a null handle, or an index outside its own array.
                errors.invalidAccess = false;
                errors.error.clear();
            } else {
                return {};
            }
        }
        if (random) {
            detail::ConstraintNode like;
            like.width = row.type.width;
            like.isSigned = sir::isSigned(row.type);
            return nodes.select(*subject, std::move(elements), like);
        }
        errors.invalidAccess = true;
        errors.unknownState = false;
        const auto keyed = [&](sir::ClassFieldId id) {
            const auto& field = d_.classes[id.declaring.index()].fields[id.index];
            return field.type.kind == sir::TypeKind::Assoc;
        };
        errors.error = !row.path.empty() && keyed(row.path.back())
                           ? kMissingKey
                           : "a constraint selects an element at index " +
                                 std::to_string(static_cast<std::int64_t>(known[*subject])) +
                                 ", outside its array (18.5.7.1)";
        return {};
    }
    /// The elements of a reduction joined by its operator (18.5.7.2), or of no
    /// elements the operator's identity (VALUE_SEMANTICS.md 7.9).
    template <class Node>
    static std::uint32_t joined(const sir::ConstraintExpr& row,
                                std::span<const std::uint32_t> elements, const Node& node) {
        using CO = sir::ConstraintOp;
        detail::ConstraintNode n;
        n.width = row.type.width;
        n.isSigned = sir::isSigned(row.type);
        if (elements.empty()) {
            n.value = row.op == CO::Mul ? 1 : row.op == CO::And ? ~std::uint64_t{0} : 0;
            return node(std::move(n));
        }
        // By halves: the order of the elements does not matter to these
        // operators, and so an element is under few rows.
        std::vector<std::uint32_t> parts(elements.begin(), elements.end());
        while (parts.size() > 1) {
            std::size_t made = 0;
            for (std::size_t k = 0; k < parts.size(); k += 2) {
                if (k + 1 == parts.size()) {
                    parts[made++] = parts[k];
                    continue;
                }
                auto next = n;
                next.kind = detail::ConstraintNode::Kind::Operation;
                next.op = row.op;
                next.operands = {parts[k], parts[k + 1]};
                parts[made++] = node(std::move(next));
            }
            parts.resize(made);
        }
        return parts.front();
    }
    std::optional<std::uint64_t> callConstraintFunction(Frame& f, const sir::Instr& in,
                                                        ConstraintCalls& calls,
                                                        const ConstraintCall& call,
                                                        std::span<const std::uint64_t> arguments,
                                                        std::uint64_t& steps) {
        const auto& row = d_.constraintExprs[call.row.index()];
        auto key = std::make_tuple(call.identity, call.row.index(), call.loops,
                                   std::vector<std::uint64_t>(arguments.begin(), arguments.end()));
        if (const auto found = calls.values.find(key); found != calls.values.end())
            return found->second;
        std::vector<std::vector<W4>> args;
        std::size_t next = 0;
        for (const auto operand : row.operands) {
            const auto& o = d_.constraintExprs[operand.index()];
            if (solverOperand(operand)) {
                args.push_back({W4{arguments[next++], 0}});
            } else if (isKeyVariable(o)) {
                args.push_back({W4{static_cast<std::uint64_t>(call.loops.at(o.index)), 0}});
            } else if (o.kind == sir::ConstraintExpr::Kind::Argument) {
                args.push_back(chunks(in.operands[calls.first + o.index]));
            } else {
                const auto object = detail::objectValue(heap_, o.type, call.object);
                if (!objectStatus(f, in, object.error)) {
                    calls.stopped = Exit::Error;
                    return std::nullopt;
                }
                args.push_back({object.value});
            }
        }
        W4 result{0, 0};
        // The objects gathered for the choice stay while the function runs.
        const CollectionHold hold{*this};
        const Exit e = callWith(f, in, row.subroutine, args, steps, &result);
        if (e != Exit::Ret) {
            calls.stopped = e;
            return std::nullopt;
        }
        if (result.b != 0) {
            calls.unknown = true;
            return std::nullopt;
        }
        calls.values.emplace(std::move(key), result.a);
        return result.a;
    }

    /// randomize (SIR_SPEC.md 5.11; RANDOMIZE_SPEC.md): the sets of the
    /// object's dynamic class chain and of the objects of its active rand
    /// handles and arrays of handles, with the inline set, bound into
    /// problems whose state is taken now. First the sizes of the random
    /// arrays that an active constraint sizes, with the constraints that
    /// read no element of a random array (18.5.7.1); then every variable and
    /// element, with every constraint and every foreach unrolled at those
    /// sizes. The values are chosen as UNSPECIFIED_BEHAVIOR.md K7 says, from
    /// the object's generator; only then are the arrays resized (18.4) and
    /// the values written. When the constraints cannot be met the result is 0
    /// and nothing is written (K5).
    /// The arrays, by class and field, whose size some row names, and those of
    /// handles through whose elements another names a size.
    const SizedArrays& sizedArrays() {
        if (sizedArrays_) return *sizedArrays_;
        std::set<std::pair<std::uint32_t, std::uint32_t>> named, through, both;
        for (const auto& row : d_.constraintExprs) {
            if (row.kind != sir::ConstraintExpr::Kind::Size || row.path.empty()) continue;
            named.emplace(row.path.back().declaring.index(), row.path.back().index);
            for (std::size_t i = 0; i + 1 < row.selects.size(); ++i)
                if (row.selects[i] != 0)
                    through.emplace(row.path[i].declaring.index(), row.path[i].index);
        }
        std::ranges::set_intersection(named, through, std::inserter(both, both.end()));
        return sizedArrays_.emplace(std::move(named), std::move(both));
    }

    Exit randomizeObject(Frame& f, const sir::Instr& in, std::uint64_t& steps) {
        const auto& ops = in.operands;
        const auto root = detail::localObject(heap_, typeOf(ops[1]), value(ops[1]));
        if (!objectStatus(f, in, root.error)) return Exit::Error;
        const auto rootInfo = heap_.objectInfo(root.value);
        if (!objectStatus(f, in, rootInfo.error)) return Exit::Error;
        if (!prepareHeap(f, in)) return Exit::Error;
        const auto fieldOf = [&](sir::ClassFieldId id) -> const sir::ClassField& {
            return d_.classes[id.declaring.index()].fields[id.index];
        };
        // A static random variable is one for all objects (18.4). Its slot
        // stands for the field, and there is no object.
        const auto staticField = [](sir::SlotId slot) {
            return sir::ClassFieldId{sir::ClassId{sir::kNone}, slot.index()};
        };
        const auto isStatic = [](sir::ClassFieldId id) { return id.declaring == sir::kNone; };
        const auto words = [&](kernel::ObjectToken o, sir::ClassFieldId id, std::vector<W4>& out) {
            if (isStatic(id)) {
                const sir::SlotId slot{id.index};
                out.assign(chunksOf(d_.slot(slot).type), W4{});
                readSlotWide(slot, 0, 0, 0, out.data());
                return true;
            }
            out.assign(chunksOf(fieldOf(id).type), W4{});
            auto property = heapPlan().property(o, id);
            if (!objectStatus(f, in, property.error)) return false;
            return objectStatus(f, in, property.value.read({out.data(), out.size()}));
        };
        const auto bit = [](const std::vector<W4>& w, std::uint32_t k) {
            return k / 64 < w.size() && ((w[k / 64].a >> (k % 64)) & 1) != 0;
        };
        // Arrays: a field of fixed dimensions, or a container of single values.
        const auto isContainer = [](sir::Type t) { return sir::isContainer(t); };
        const auto isAssociative = [](const sir::ClassField& field) {
            return field.dims.empty() && field.type.kind == sir::TypeKind::Assoc;
        };
        const auto elementType = [&](const sir::ClassField& field) {
            return field.dims.empty() ? d_.types[field.type.detail.index()].value : field.type;
        };
        const auto heapType = [&](const sir::ClassField& field) {
            return heapPlan().containers()[field.type.detail.index()];
        };
        const auto extentOf = [](const sir::ArrayDim& dim) {
            return static_cast<std::uint64_t>(std::max(dim.left, dim.right) -
                                              std::min(dim.left, dim.right)) +
                   1;
        };
        // Whether constraints both size this array of handles and go through
        // its elements: the sizes of what they hold wait for it.
        const auto sizedOnTheWay = [&](sir::ClassFieldId id) {
            return sizedArrays().onTheWay.contains({id.declaring.index(), id.index});
        };
        const auto currentSize = [&](kernel::ObjectToken o, sir::ClassFieldId id,
                                     std::uint64_t& n) {
            const auto& field = fieldOf(id);
            if (!field.dims.empty()) {
                n = 1;
                for (const auto& dim : field.dims)
                    n *= extentOf(dim);
                return true;
            }
            std::vector<W4> w;
            if (!words(o, id, w)) return false;
            const auto size = heap_.size(heapType(field), kernel::ContainerToken{w[0].a});
            if (!heapStatus(f, in, size.status)) return false;
            n = size.value;
            return true;
        };
        // The position of a key of an associative array, if it has the key.
        const auto locate = [&](const sir::ClassField& field, kernel::ContainerToken token, W4 key,
                                std::vector<W4>& cell, kernel::KeyPosition& at) {
            cell.assign(1 + chunksOf(elementType(field)), {});
            // An index is a value of 64 bits, and a key one of its own width.
            const auto type = d_.typeEntry(field.type.detail).keyParts.front();
            if (sir::isIntegral(type) && type.width < 64)
                key.a &= (std::uint64_t{1} << type.width) - 1;
            const auto found =
                heap_.locateKey(heapType(field), token, strings_,
                                heapPlan().keyParts(field.type.detail), {&key, 1}, cell);
            at = found.value;
            return heapStatus(f, in, found.status);
        };
        // The position of the element that the indices select, or nothing when
        // one is out of range or no element has the key. The elements of a
        // fixed-size array lie with the last dimension varying first.
        const auto position = [&](kernel::ObjectToken o, sir::ClassFieldId id,
                                  std::span<const std::int64_t> at, std::uint64_t size,
                                  std::optional<std::uint64_t>& out) {
            const auto& field = fieldOf(id);
            out.reset();
            if (isAssociative(field)) {
                std::vector<W4> w, cell;
                if (!words(o, id, w)) return false;
                kernel::KeyPosition found;
                if (!locate(field, {w[0].a}, {static_cast<std::uint64_t>(at[0]), 0}, cell, found))
                    return false;
                if (found.valid && found.found) out = found.index;
                return true;
            }
            if (field.dims.empty()) {
                if (at[0] >= 0 && static_cast<std::uint64_t>(at[0]) < size)
                    out = static_cast<std::uint64_t>(at[0]);
                return true;
            }
            std::uint64_t pos = 0;
            for (std::size_t k = 0; k < field.dims.size(); ++k) {
                const auto& dim = field.dims[k];
                if (at[k] < std::min(dim.left, dim.right) || at[k] > std::max(dim.left, dim.right))
                    return true;
                pos = pos * extentOf(dim) + static_cast<std::uint64_t>(dim.left <= dim.right
                                                                           ? at[k] - dim.left
                                                                           : dim.left - at[k]);
            }
            out = pos;
            return true;
        };
        // The indices of the element at a position: a loop goes from left to
        // right (18.5.7.1), or over the keys in their order.
        const auto indicesAt = [&](kernel::ObjectToken o, sir::ClassFieldId id, std::uint64_t at,
                                   std::vector<std::int64_t>& out) {
            const auto& field = fieldOf(id);
            if (isAssociative(field)) {
                std::vector<W4> w, cell(1 + chunksOf(elementType(field)));
                if (!words(o, id, w) ||
                    !heapStatus(f, in,
                                heap_.read(heapType(field), kernel::ContainerToken{w[0].a},
                                           static_cast<std::int64_t>(at), cell)))
                    return false;
                out.assign(1, static_cast<std::int64_t>(cell[0].a));
                return true;
            }
            if (field.dims.empty()) {
                out.assign(1, static_cast<std::int64_t>(at));
                return true;
            }
            out.resize(field.dims.size());
            for (std::size_t k = out.size(); k-- > 0;) {
                const auto& dim = field.dims[k];
                const auto step = static_cast<std::int64_t>(at % extentOf(dim));
                at /= extentOf(dim);
                out[k] = dim.left <= dim.right ? dim.left + step : dim.left - step;
            }
            return true;
        };
        const auto readElement = [&](kernel::ObjectToken o, sir::ClassFieldId id, std::uint64_t at,
                                     W4& out, std::uint32_t word = 0) {
            const auto& field = fieldOf(id);
            std::vector<W4> value(chunksOf(elementType(field)));
            if (!field.dims.empty()) {
                auto property = heapPlan().property(o, id);
                if (!objectStatus(f, in, property.error)) return false;
                auto element = property.value.element(static_cast<std::uint32_t>(at));
                if (!objectStatus(f, in, element.error) ||
                    !objectStatus(f, in, element.value.read(value)))
                    return false;
                out = value[word];
                return true;
            }
            std::vector<W4> w;
            if (!words(o, id, w)) return false;
            // An entry of an associative array is its key and its value.
            if (isAssociative(field)) value.insert(value.begin(), W4{});
            if (!heapStatus(f, in,
                            heap_.read(heapType(field), kernel::ContainerToken{w[0].a},
                                       static_cast<std::int64_t>(at), value)))
                return false;
            out = value[(isAssociative(field) ? 1 : 0) + word];
            return true;
        };
        // The object of a handle, which an array can hold.
        const auto handleOf = [&](const sir::ClassField& field, W4 w, kernel::ObjectToken& out) {
            const bool held = field.dims.empty() && isContainer(field.type);
            const auto type = held ? elementType(field) : field.type;
            const auto handle =
                held ? heap_.wordObject(w, kernel::ObjectClassId{type.object.index()})
                     : detail::localObject(heap_, type, w);
            out = handle.value;
            return objectStatus(f, in, handle.error);
        };
        struct Variable {
            kernel::ObjectToken object;
            sir::ClassFieldId field;
            std::int64_t element = -1;              ///< The position of an array's element.
            std::uint32_t cycleField = sir::kNone;  ///< Of a static one, a slot.
            std::uint32_t word = 0;  ///< Of a value of more than 64 bits, whose words follow
                                     ///< each other from the highest one down.
        };
        struct Array {
            kernel::ObjectToken object;
            std::uint64_t identity;
            sir::ClassFieldId field;
            std::uint32_t cycleField = sir::kNone;
            ElementModes modes;  ///< Of the elements it has when the call begins.
        };
        struct Block {
            kernel::ObjectToken object;
            std::uint64_t identity;
            std::uint64_t depth;
            const sir::ConstraintSet* set;
            std::size_t block;  ///< set->blocks.size(): its solve-before pairs.
            /// Its object's place among the objects' soft priorities, higher
            /// first (18.5.13.1).
            std::uint64_t order = 0;
        };
        struct Domain {
            kernel::ObjectToken object;
            std::uint64_t identity;
            sir::ConstraintExprId row;
            /// An array, whose row holds for each element with its indices as loops.
            sir::ClassFieldId array{sir::kNone, sir::kNone};
        };
        struct Gathered {
            std::vector<Variable> scalars;
            std::vector<Array> arrays;  ///< Random arrays that are active or have an element
                                        ///< that is.
            std::vector<Block> blocks;
            std::vector<Domain> domains;
            /// The round in which the sizes of an object's arrays are chosen, 0
            /// when it is not here: after those of the arrays of handles on the
            /// way to it that a constraint both sizes and goes through.
            std::map<std::uint64_t, std::uint32_t> rounds;
        };
        // Sizes chosen in the first phase, by (object identity, field).
        std::map<std::tuple<std::uint64_t, std::uint32_t, std::uint32_t>, std::uint64_t> sizes;
        const auto sizeOf = [&](kernel::ObjectToken o, std::uint64_t identity, sir::ClassFieldId id,
                                std::uint64_t& n) {
            if (const auto found = sizes.find({identity, id.declaring.index(), id.index});
                found != sizes.end()) {
                n = found->second;
                return true;
            }
            return currentSize(o, id, n);
        };
        ConstraintCalls calls;
        calls.first = 2;
        // The variables that the call names, if it does (18.11).
        const auto inlineId = sir::ConstraintSetId{ops[0].id};
        const auto* const named = inlineId != sir::kNone && d_.constraintSets[ops[0].id].named
                                      ? &d_.constraintSets[ops[0].id]
                                      : nullptr;
        // The objects: the one randomized, then those of active rand handles
        // and arrays of handles that are not null (18.4.1, 18.8), each once.
        const auto gather = [&](Gathered& g) {
            g = {};
            std::vector<std::uint64_t> visited;
            std::set<std::uint32_t> statics;  // Each once, whatever its objects.
            std::vector<kernel::ObjectToken> queue{root.value};
            // The handles each entry of the queue holds, in declaration order,
            // and its identity, for the soft priorities.
            std::vector<std::vector<std::size_t>> held(1);
            std::vector<std::uint64_t> identities;
            std::vector<std::uint32_t> rounds{0};
            std::vector<W4> scratch;
            for (std::size_t q = 0; q < queue.size(); ++q) {
                const auto o = queue[q];
                const auto info = heap_.objectInfo(o);
                if (!objectStatus(f, in, info.error)) return false;
                identities.resize(queue.size());
                identities[q] = info.value.identity;
                if (std::find(visited.begin(), visited.end(), info.value.identity) != visited.end())
                    continue;
                visited.push_back(info.value.identity);
                if (rounds[q] != 0) g.rounds[info.value.identity] = rounds[q];
                std::vector<std::uint32_t> chain;  // The base first: declaration order.
                for (sir::ClassId c{info.value.dynamicClass.index()}; c != sir::kNone;
                     c = d_.classes[c.index()].base)
                    chain.insert(chain.begin(), c.index());
                for (std::size_t depth = 0; depth < chain.size(); ++depth) {
                    const auto c = chain[depth];
                    const auto setId = d_.classes[c].constraints;
                    const auto* const set =
                        setId == sir::kNone ? nullptr : &d_.constraintSets[setId.index()];
                    // Its random variables in the call, in declaration order: the
                    // active ones, or for the object of a call that names some,
                    // those it names, declared rand or not (18.11).
                    struct Active {
                        sir::ClassFieldId id;
                        std::uint32_t cycle;
                        sir::ConstraintExprId domain;
                        ElementModes modes;
                    };
                    std::vector<Active> variables;
                    std::vector<W4> bits;
                    if (set != nullptr && !words(o, {sir::ClassId{c}, set->randModeField}, bits))
                        return false;
                    const bool byName = q == 0 && named != nullptr;
                    for (std::uint32_t k = 0; set != nullptr && k < set->variables.size(); ++k) {
                        const sir::ClassFieldId id{sir::ClassId{c}, set->variables[k]};
                        ElementModes modes;
                        if (byName)
                            modes.array =
                                std::ranges::find(named->fields, id) != named->fields.end();
                        else if (k >= set->elementModes.size() ||
                                 set->elementModes[k] == sir::kNone)
                            modes.array = bit(bits, k);
                        else if (!readElementModes(f, in, o, id, modes))
                            return false;
                        if (modes.any())
                            variables.push_back(
                                {id, set->cycleStorage.empty() ? sir::kNone : set->cycleStorage[k],
                                 k < set->domains.size() ? set->domains[k]
                                                         : sir::ConstraintExprId{sir::kNone},
                                 std::move(modes)});
                    }
                    for (std::size_t k = 0; byName && k < named->fields.size(); ++k) {
                        const auto id = named->fields[k];
                        if (id.declaring == sir::ClassId{c} && !fieldOf(id).random)
                            variables.push_back({id,
                                                 sir::kNone,
                                                 k < named->domains.size()
                                                     ? named->domains[k]
                                                     : sir::ConstraintExprId{sir::kNone},
                                                 {}});
                    }
                    std::ranges::sort(variables, {}, [](const Active& v) { return v.id.index; });
                    for (auto& [id, cycle, domain, modes] : variables) {
                        const auto& field = fieldOf(id);
                        const bool array = !field.dims.empty() || isContainer(field.type);
                        const auto type = array ? elementType(field) : field.type;
                        std::uint64_t old = 1;
                        if (array && (sir::isClass(type) || !modes.others.empty())) {
                            if (!currentSize(o, id, old)) return false;
                            // An element that the call adds is active (18.4).
                            if (modes.others.size() > old) modes.others.resize(old);
                        }
                        if (array) g.arrays.push_back({o, info.value.identity, id, cycle, modes});
                        if (sir::isClass(type)) {
                            std::uint64_t n = 1;
                            if (array && !sizeOf(o, info.value.identity, id, n)) return false;
                            for (std::uint64_t at = 0; at < std::min(n, old); ++at) {
                                if (!modes.of(at)) continue;
                                W4 w{};
                                if (array) {
                                    if (!readElement(o, id, at, w)) return false;
                                } else {
                                    if (!words(o, id, scratch)) return false;
                                    w = scratch[0];
                                }
                                kernel::ObjectToken handle;
                                if (!handleOf(field, w, handle)) return false;
                                if (!(handle == kernel::ObjectToken{})) {
                                    held[q].push_back(queue.size());
                                    queue.push_back(handle);
                                    held.emplace_back();
                                    rounds.push_back(rounds[q] + (sizedOnTheWay(id) ? 1 : 0));
                                }
                            }
                            continue;
                        }
                        // An enumeration takes its named values only (18.3).
                        if (domain != sir::kNone)
                            g.domains.push_back(
                                {o, info.value.identity, domain,
                                 array ? id : sir::ClassFieldId{sir::kNone, sir::kNone}});
                        if (!array) g.scalars.push_back({o, id, -1, cycle});
                    }
                    if (set == nullptr) continue;
                    for (const auto& one : byName ? named->statics : set->statics) {
                        const bool off = !byName && (readSlot(one.offSlot, 0, 0, 0).a & 1) != 0;
                        if (off || !statics.insert(one.slot.index()).second) continue;
                        if (one.domain != sir::kNone)
                            g.domains.push_back(
                                {o, info.value.identity, one.domain, {sir::kNone, sir::kNone}});
                        g.scalars.push_back({{}, staticField(one.slot), -1, one.cycleSlot.index()});
                    }
                    std::vector<W4> blockModes;
                    if (!words(o, {sir::ClassId{c}, set->constraintModeField}, blockModes))
                        return false;
                    for (std::size_t b = 0; b < set->blocks.size(); ++b) {
                        const auto& name = set->blocks[b].name;
                        const auto declares = [&](std::size_t at) {
                            const auto other = d_.classes[chain[at]].constraints;
                            if (other == sir::kNone) return std::optional<std::uint32_t>{};
                            for (const auto& blk : d_.constraintSets[other.index()].blocks)
                                if (blk.name == name) return std::optional{blk.modeBit};
                            return std::optional<std::uint32_t>{};
                        };
                        // Hidden by a block of the same name in a derived class
                        // (18.5.2); its mode is the first declaration's.
                        bool hidden = false;
                        for (std::size_t at = depth + 1; at < chain.size() && !hidden; ++at)
                            hidden = declares(at).has_value();
                        if (hidden) continue;
                        bool active = bit(blockModes, set->blocks[b].modeBit);
                        for (std::size_t at = 0; at < depth; ++at)
                            if (const auto first = declares(at)) {
                                const auto& base =
                                    d_.constraintSets[d_.classes[chain[at]].constraints.index()];
                                std::vector<W4> baseModes;
                                if (!words(o, {sir::ClassId{chain[at]}, base.constraintModeField},
                                           baseModes))
                                    return false;
                                active = bit(baseModes, *first);
                                break;
                            }
                        // A static block has one mode for all objects (18.5.10).
                        if (const auto off = set->blocks[b].offSlot; off != sir::kNone)
                            active = active && (readSlot(off, 0, 0, 0).a & 1) == 0;
                        if (active) g.blocks.push_back({o, info.value.identity, depth, set, b});
                    }
                    // Older format-1 class sets have no block ownership for these pairs.
                    if (!set->orders.empty())
                        g.blocks.push_back(
                            {o, info.value.identity, depth, set, set->blocks.size()});
                }
            }
            // Soft priorities of the objects (18.5.13.1): a container above
            // all it holds; of the handles it holds, a later one (a later
            // element) above an earlier one, each with all it holds in turn;
            // an object held by several handles in its highest place.
            std::map<std::uint64_t, std::uint64_t> place;
            std::vector<std::size_t> stack{0};
            std::vector<std::uint64_t> descending;
            while (!stack.empty()) {
                const auto at = stack.back();
                stack.pop_back();
                if (!place.try_emplace(identities[at], 0).second) continue;
                descending.push_back(identities[at]);
                stack.insert(stack.end(), held[at].begin(), held[at].end());
            }
            for (std::size_t k = 0; k < descending.size(); ++k)
                place[descending[k]] = descending.size() - k;
            for (auto& b : g.blocks)
                b.order = place[b.identity];
            return true;
        };
        // A problem from what was gathered. In the first phase (sizes),
        // the sizes of the random arrays are its variables, and an item
        // that reads an element of one or lies in a loop is left out.
        std::string error;
        // unknownState: the last evaluation error is an x or z bit of the
        // state, a run-time error (RANDOMIZE_SPEC.md) whose result the
        // standard does not give; the others fail the call (18.5.12).
        bool invalidAccess = false, failedGuard = false, unknownState = false;
        struct Size {
            Array array;
            std::uint32_t variable;
        };
        // `round`: which sizes are the variables of the first phase; those of
        // the rounds before it are chosen, and what reads those of the rounds
        // after it is left out.
        const auto build = [&](bool first, std::uint32_t round, const Gathered& g,
                               detail::ConstraintProblem& problem, std::vector<Variable>& variables,
                               std::vector<Size>& sized) {
            problem = {};
            variables.clear();
            sized.clear();
            // Without an array whose size is random there is none to choose.
            if (first && std::ranges::none_of(g.arrays, [&](const Array& a) {
                    return a.modes.array && isContainer(fieldOf(a.field).type);
                }))
                return true;
            std::vector<std::uint64_t> known;  // Values of the nodes that are known.
            std::vector<bool> isKnown;
            std::map<std::tuple<std::uint64_t, std::uint32_t, std::uint32_t, std::int64_t>,
                     std::uint32_t>
                variableOf;  // The variable of its lowest word.
            const auto addVariable = [&](Variable variable, sir::Type type,
                                         std::uint64_t identity) {
                for (auto word = chunksOf(type); word-- > 0;) {
                    const auto own = sir::wordType(type, word);
                    variable.word = word;
                    variableOf[{identity, variable.field.declaring.index(), variable.field.index,
                                variable.element}] = static_cast<std::uint32_t>(variables.size());
                    variables.push_back(variable);
                    problem.variables.push_back({own.width, sir::isSigned(own), 0});
                }
            };
            for (const auto& s : g.scalars) {
                if (isStatic(s.field)) {
                    addVariable(s, d_.slot(sir::SlotId{s.field.index}).type, 0);
                    continue;
                }
                const auto info = heap_.objectInfo(s.object);
                if (!objectStatus(f, in, info.error)) return false;
                addVariable(s, fieldOf(s.field).type, info.value.identity);
            }
            if (!first)
                for (const auto& a : g.arrays) {
                    std::uint64_t n = 0;
                    if (!sizeOf(a.object, a.identity, a.field, n)) return false;
                    const auto type = elementType(fieldOf(a.field));
                    if (sir::isClass(type)) continue;
                    for (std::uint64_t at = 0; at < n; ++at)
                        if (a.modes.of(at))
                            addVariable(
                                {a.object, a.field, static_cast<std::int64_t>(at), a.cycleField},
                                type, a.identity);
                }
            detail::NodeMaker nodes(problem, isKnown, known, true);
            const auto node = [&](detail::ConstraintNode n) { return nodes.make(std::move(n)); };
            const auto constantNode = [&](sir::Type type, std::uint64_t v) {
                detail::ConstraintNode n;
                n.width = type.width;
                n.isSigned = sir::isSigned(type);
                n.value = v;
                return node(std::move(n));
            };
            const auto twoState = [&](W4 w, std::uint64_t& v) {
                if (w.b != 0) {
                    invalidAccess = unknownState = true;
                    error = "a value of the state in a constraint has x or z bits (18.3) "
                            "[kirima-constraint-unknown]";
                    return false;
                }
                v = w.a;
                return true;
            };
            bool leftOut = false;
            const auto outside = [&](std::span<const std::int64_t> at, bool key) {
                invalidAccess = true;
                unknownState = false;
                if (key) {
                    error = kMissingKey;
                    return;
                }
                error = "a constraint selects an element at index ";
                for (std::size_t k = 0; k < at.size(); ++k)
                    error += (k != 0 ? "][" : at.size() > 1 ? "[" : "") + std::to_string(at[k]);
                error += at.size() > 1 ? "], outside its array (18.5.7.1)"
                                       : ", outside its array (18.5.7.1)";
            };
            const auto roundOf = [&](std::uint64_t identity) {
                const auto found = g.rounds.find(identity);
                return found == g.rounds.end() ? 0U : found->second;
            };
            const auto randomArray = [&](kernel::ObjectToken o,
                                         sir::ClassFieldId id) -> const Array* {
                for (const auto& a : g.arrays)
                    if (a.object == o && a.field == id) return &a;
                return nullptr;
            };
            // One whose size is random too: it is active itself (18.8).
            const auto sizedArray = [&](kernel::ObjectToken o,
                                        sir::ClassFieldId id) -> const Array* {
                const auto* const array = randomArray(o, id);
                return array != nullptr && array->modes.array ? array : nullptr;
            };
            // The place that the path of a row names: the object of its last
            // field, and of its operands the first that is not an index of a
            // field before that one.
            struct Place {
                kernel::ObjectToken object;
                std::uint64_t identity = 0;
                std::size_t first = 0;
            };
            // `index` gives the value of a row that is an index.
            const auto walk = [&](kernel::ObjectToken from, const sir::ConstraintExpr& row,
                                  const auto& index, Place& place) {
                place = {from, 0, 0};
                for (std::size_t i = 0;; ++i) {
                    const auto info = heap_.objectInfo(place.object);
                    if (!objectStatus(f, in, info.error)) return false;
                    place.identity = info.value.identity;
                    if (i + 1 >= row.path.size()) return true;
                    const auto id = row.path[i];
                    const auto& field = fieldOf(id);
                    const auto n = row.selects.empty() ? 0U : row.selects[i];
                    W4 w{};
                    if (n == 0) {
                        std::vector<W4> all;
                        if (!words(place.object, id, all)) return false;
                        w = all[0];
                    } else {
                        // Its size may change in this round or after it.
                        if (first && sizedOnTheWay(id) && roundOf(place.identity) >= round &&
                            sizedArray(place.object, id) != nullptr) {
                            leftOut = true;
                            return false;
                        }
                        std::vector<std::int64_t> at(n);
                        for (std::uint32_t k = 0; k < n; ++k)
                            if (!index(row.operands[place.first + k], at[k])) return false;
                        std::uint64_t size = 0, now = 0;
                        std::optional<std::uint64_t> pos;
                        if (!sizeOf(place.object, place.identity, id, size) ||
                            !currentSize(place.object, id, now) ||
                            !position(place.object, id, at, size, pos))
                            return false;
                        if (!pos) {
                            outside(at, isAssociative(field));
                            return false;
                        }
                        // An element that the call adds is null (18.4).
                        if (*pos < now && !readElement(place.object, id, *pos, w)) return false;
                        place.first += n;
                    }
                    kernel::ObjectToken next;
                    if (!handleOf(field, w, next)) return false;
                    if (next == kernel::ObjectToken{}) {
                        invalidAccess = true;
                        unknownState = false;
                        error = "a constraint reads through a rand handle that is null";
                        return false;
                    }
                    place.object = next;
                }
            };
            // The value of a row that is an index: of a string, its number.
            const auto indexOf = [&](auto& bind, kernel::ObjectToken context,
                                     std::uint64_t identity, const std::vector<std::int64_t>& loops,
                                     sir::ConstraintExprId of, std::int64_t& out) -> bool {
                const auto& selector = d_.constraintExprs[of.index()];
                const auto value = [&](sir::ConstraintExprId id) -> std::optional<std::uint32_t> {
                    const auto n = bind(bind, context, identity, id, loops);
                    if (!n || isKnown[*n]) return n;
                    // A size can be what the index waits for.
                    leftOut = first;
                    if (first) return std::nullopt;
                    error = "a constraint selects an element at a random position "
                            "[kirima-constraint-unsupported]";
                    return std::nullopt;
                };
                if (selector.type.kind == sir::TypeKind::String) {
                    if (selector.kind == sir::ConstraintExpr::Kind::Loop) {
                        leftOut = first && selector.index >= loops.size();
                        if (!leftOut) out = loops.at(selector.index);
                        return !leftOut;
                    }
                    std::vector<std::uint64_t> arguments;
                    for (const auto operand : selector.operands) {
                        if (!solverOperand(operand)) continue;
                        const auto n = value(operand);
                        if (!n) return false;
                        arguments.push_back(known[*n]);
                    }
                    const auto v = callConstraintFunction(
                        f, in, calls, {of, context, identity, loops}, arguments, steps);
                    out = static_cast<std::int64_t>(v.value_or(0));
                    return v.has_value();
                }
                const auto n = value(of);
                if (!n) return false;
                const auto& at = problem.nodes[*n];
                const auto sign = std::uint64_t{1} << (at.width - 1);
                out = static_cast<std::int64_t>(
                    at.isSigned && at.width < 64 ? (known[*n] ^ sign) - sign : known[*n]);
                return true;
            };
            // The loop variables of each step of a reduction (18.5.7.2), whose
            // number the size phase has chosen, or a count gives.
            const auto stepsOf = [&](auto& bind, const sir::ConstraintExpr& row,
                                     kernel::ObjectToken context, std::uint64_t identity,
                                     const std::vector<std::int64_t>& loops,
                                     std::vector<std::vector<std::int64_t>>& each) -> bool {
                const auto index = [&](sir::ConstraintExprId of, std::int64_t& out) {
                    return indexOf(bind, context, identity, loops, of, out);
                };
                Place at;
                std::uint64_t n = 0;
                if (row.path.empty()) {
                    std::int64_t count = 0;
                    if (!index(row.operands.back(), count)) return false;
                    n = static_cast<std::uint64_t>(std::max<std::int64_t>(count, 0));
                } else {
                    if (!walk(context, row, index, at)) return false;
                    leftOut = first && sizedArray(at.object, row.path.back()) != nullptr;
                    if (leftOut || !sizeOf(at.object, at.identity, row.path.back(), n))
                        return false;
                }
                each.assign(n, loops);
                std::vector<std::int64_t> element{0};
                for (std::uint64_t k = 0; k < n; ++k) {
                    if (row.path.empty())
                        element[0] = static_cast<std::int64_t>(k);
                    else if (!indicesAt(at.object, row.path.back(), k, element))
                        return false;
                    each[k].resize(row.index + std::size_t{1});
                    each[k].back() = element[0];
                }
                return true;
            };
            // What a constraint expression names (18.5.13.2): of an object, a
            // field, and -1 for its value, -2 for its size or an element.
            using Name = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t, std::int64_t>;
            std::map<std::uint32_t, Name> nodeNames;  // By the nodes that stand for it.
            std::map<std::pair<std::uint64_t, std::uint32_t>, std::uint32_t> bound;
            const auto bind =
                [&](auto& self, kernel::ObjectToken context, std::uint64_t identity,
                    sir::ConstraintExprId id,
                    const std::vector<std::int64_t>& loops) -> std::optional<std::uint32_t> {
                if (loops.empty())
                    if (const auto found = bound.find({identity, id.index()}); found != bound.end())
                        return found->second;
                const auto& row = d_.constraintExprs[id.index()];
                using RK = sir::ConstraintExpr::Kind;
                if (row.type.width > 64) {
                    error = "a constraint wider than 64 bits [kirima-constraint-unsupported]";
                    return std::nullopt;
                }
                std::optional<std::uint32_t> made;
                const auto index = [&](sir::ConstraintExprId of, std::int64_t& out) {
                    return indexOf(self, context, identity, loops, of, out);
                };
                std::optional<Name> name;
                switch (row.kind) {
                    case RK::Constant: {
                        const auto& c = d_.constants[row.constant.index()];
                        made = constantNode(row.type, c.aWords.empty() ? 0 : c.aWords[row.word]);
                        break;
                    }
                    case RK::Argument: {
                        std::uint64_t v = 0;
                        if (!twoState(wordOf(ops[2 + row.index], row.word), v)) return std::nullopt;
                        made = constantNode(row.type, v);
                        break;
                    }
                    case RK::Loop:
                        if (first && row.index >= loops.size()) {
                            leftOut = true;
                            return {};
                        }
                        made = constantNode(row.type,
                                            static_cast<std::uint64_t>(loops.at(row.index)) &
                                                (~std::uint64_t{0} >> (64 - row.type.width)));
                        break;
                    case RK::Random:
                    case RK::Field:
                    case RK::Slot: {
                        Place at;
                        auto field = staticField(row.slot);
                        if (row.kind != RK::Slot) {
                            if (!walk(context, row, index, at)) return std::nullopt;
                            field = row.path.back();
                        }
                        if (row.kind != RK::Field)
                            name = {at.identity, field.declaring.index(), field.index, -1};
                        if (const auto found = variableOf.find(
                                {at.identity, field.declaring.index(), field.index, -1});
                            found != variableOf.end()) {
                            detail::ConstraintNode n;
                            n.kind = detail::ConstraintNode::Kind::Variable;
                            n.width = row.type.width;
                            n.isSigned = sir::isSigned(row.type);
                            n.variable = found->second - row.word;
                            n.fieldPath = row.path;
                            if (row.kind == RK::Slot) n.element = row.slot.index();
                            made = node(std::move(n));
                            break;
                        }
                        std::vector<W4> w;  // An inactive variable or a field: its value now.
                        if (!words(at.object, field, w)) return std::nullopt;
                        std::uint64_t v = 0;
                        if (!twoState(w[row.word], v)) return std::nullopt;
                        made = constantNode(row.type, v);
                        break;
                    }
                    case RK::Size: {
                        Place at;
                        if (!walk(context, row, index, at)) return std::nullopt;
                        const auto field = row.path.back();
                        name = {at.identity, field.declaring.index(), field.index, -2};
                        const auto* const array = sizedArray(at.object, field);
                        if (first && array != nullptr && roundOf(at.identity) > round) {
                            leftOut = true;
                            return std::nullopt;
                        }
                        if (first && array != nullptr && roundOf(at.identity) == round) {
                            std::uint32_t v = 0;
                            bool have = false;
                            for (const auto& s : sized)
                                if (s.array.object == at.object && s.array.field == field) {
                                    v = s.variable;
                                    have = true;
                                }
                            if (!have) {
                                v = static_cast<std::uint32_t>(variables.size());
                                variables.push_back({at.object, field, -2});
                                const auto capacity =
                                    d_.types[fieldOf(field).type.detail.index()].maxElements;
                                constexpr std::uint64_t intSizes = std::uint64_t{1} << 31;
                                const auto limit =
                                    capacity && capacity < intSizes ? capacity + 1 : intSizes;
                                problem.variables.push_back({32, true, limit, true});
                                sized.push_back({*array, v});
                            }
                            detail::ConstraintNode n;
                            n.kind = detail::ConstraintNode::Kind::Variable;
                            n.width = 32;
                            n.isSigned = true;
                            n.variable = v;
                            made = node(std::move(n));
                            break;
                        }
                        std::uint64_t n = 0;
                        if (!sizeOf(at.object, at.identity, field, n)) return std::nullopt;
                        made = constantNode(row.type, n);
                        break;
                    }
                    case RK::Element: {
                        Place at;
                        if (!walk(context, row, index, at)) return std::nullopt;
                        const auto fieldId = row.path.back();
                        const auto& field = fieldOf(fieldId);
                        const auto* const array = randomArray(at.object, fieldId);
                        // Read in the second phase, but for an element that is
                        // not active of an array that keeps its size.
                        const bool waits =
                            array != nullptr && (array->modes.others.empty() ||
                                                 (array->modes.array && field.dims.empty()));
                        if (first && waits) {
                            leftOut = true;
                            return std::nullopt;
                        }
                        std::vector<std::int64_t> indices(
                            std::max<std::size_t>(field.dims.size(), 1));
                        for (std::size_t k = 0; k < indices.size(); ++k)
                            if (!index(row.operands[at.first + k], indices[k])) return std::nullopt;
                        std::uint64_t n = 0;
                        std::optional<std::uint64_t> pos;
                        if (!sizeOf(at.object, at.identity, fieldId, n) ||
                            !position(at.object, fieldId, indices, n, pos))
                            return std::nullopt;
                        if (!pos) {
                            outside(indices, isAssociative(field));
                            return std::nullopt;
                        }
                        const bool random = array != nullptr && array->modes.of(*pos);
                        if (first && random) {
                            leftOut = true;
                            return std::nullopt;
                        }
                        name = {at.identity, fieldId.declaring.index(), fieldId.index,
                                static_cast<std::int64_t>(*pos)};
                        if (row.operands.size() > at.first + indices.size()) {
                            const auto present =
                                self(self, context, identity, row.operands.back(), loops);
                            if (!present) return std::nullopt;
                            if (!isKnown[*present] || known[*present] == 0) {
                                invalidAccess = isKnown[*present];
                                unknownState = false;
                                error =
                                    isKnown[*present]
                                        ? "a constraint reads through a null class handle"
                                        : "a constraint element's presence must be a state value";
                                return std::nullopt;
                            }
                        }
                        if (random) {
                            const auto found =
                                variableOf.find({at.identity, fieldId.declaring.index(),
                                                 fieldId.index, static_cast<std::int64_t>(*pos)});
                            if (found == variableOf.end()) return std::nullopt;
                            detail::ConstraintNode n2;
                            n2.kind = detail::ConstraintNode::Kind::Variable;
                            n2.width = row.type.width;
                            n2.isSigned = sir::isSigned(row.type);
                            n2.variable = found->second - row.word;
                            n2.fieldPath = row.path;
                            n2.element = *pos;
                            made = node(std::move(n2));
                            break;
                        }
                        W4 w{};
                        if (!readElement(at.object, fieldId, *pos, w, row.word))
                            return std::nullopt;
                        std::uint64_t v = 0;
                        if (!twoState(w, v)) return std::nullopt;
                        made = constantNode(row.type, v);
                        break;
                    }
                    case RK::Reduce: {
                        // The elements joined by the operator (18.5.7.2).
                        std::vector<std::vector<std::int64_t>> steps;
                        if (!stepsOf(self, row, context, identity, loops, steps))
                            return std::nullopt;
                        if (row.op == sir::ConstraintOp::Select) {
                            made = bindSelection(row, loops, steps,
                                                 [&](sir::ConstraintExprId of, const auto& at) {
                                                     return self(self, context, identity, of, at);
                                                 },
                                                 nodes, isKnown, known,
                                                 {error, invalidAccess, unknownState});
                            if (!made) return std::nullopt;
                            break;
                        }
                        std::vector<std::uint32_t> each;
                        for (const auto& inner : steps) {
                            const auto one = self(self, context, identity, row.operands[0], inner);
                            if (!one) return std::nullopt;
                            each.push_back(*one);
                        }
                        made = joined(row, each, node);
                        break;
                    }
                    case RK::Call: {
                        // 18.5.11: called now for values of the state, and
                        // for random variables once they are chosen.
                        detail::ConstraintNode n;
                        n.kind = detail::ConstraintNode::Kind::Call;
                        n.width = row.type.width;
                        n.isSigned = sir::isSigned(row.type);
                        std::vector<std::uint64_t> arguments;
                        bool all = true;
                        for (const auto operand : row.operands) {
                            const auto& of = d_.constraintExprs[operand.index()];
                            if (first && isKeyVariable(of) && of.index >= loops.size()) {
                                leftOut = true;
                                return {};
                            }
                            if (!solverOperand(operand)) continue;
                            const auto o = self(self, context, identity, operand, loops);
                            if (!o) return std::nullopt;
                            n.operands.push_back(*o);
                            all = all && isKnown[*o];
                            arguments.push_back(known[*o]);
                        }
                        ConstraintCall call{id, context, identity, loops};
                        if (all) {
                            const auto v =
                                callConstraintFunction(f, in, calls, call, arguments, steps);
                            if (!v) return std::nullopt;
                            made = constantNode(row.type, *v);
                            break;
                        }
                        n.index = static_cast<std::uint32_t>(calls.calls.size());
                        n.element = id.index();
                        calls.calls.push_back(std::move(call));
                        made = node(std::move(n));
                        break;
                    }
                    case RK::Operation: {
                        if (detail::isGuardedOperation(row.op)) {
                            const auto child = [&](sir::ConstraintExprId operand) {
                                return self(self, context, identity, operand, loops);
                            };
                            made = detail::bindGuardedOperation(d_, id, child, node, isKnown, known,
                                                                invalidAccess, leftOut, failedGuard,
                                                                unknownState, error);
                            if (!made) return {};
                            break;
                        }
                        detail::ConstraintNode n;
                        n.kind = detail::ConstraintNode::Kind::Operation;
                        n.op = row.op;
                        n.width = row.type.width;
                        n.isSigned = sir::isSigned(row.type);
                        n.index = row.index;
                        n.spread = row.spread;
                        const auto each = [&](const sir::ConstraintExpr& list, const auto& at,
                                              auto& out) {
                            return stepsOf(self, list, context, identity, at, out);
                        };
                        const auto operand = [&](sir::ConstraintExprId of, const auto& at) {
                            return self(self, context, identity, of, at);
                        };
                        if (!bindOperands(row, loops, each, operand, n.operands))
                            return std::nullopt;
                        made = node(std::move(n));
                        break;
                    }
                }
                if (loops.empty()) bound.emplace(std::make_pair(identity, id.index()), *made);
                if (name) nodeNames.emplace(*made, *name);
                return made;
            };
            // An item, once for each index of its loops. A guard that is
            // known when it is bound decides whether the rest is made at all
            // (18.5.7.1, 18.5.12).
            // Each soft item's place (18.5.13.1), lowest first: its object's,
            // its class's among the object's classes, the item's in the class
            // (sir::ConstraintItem::priority), its iteration's in a foreach.
            std::vector<std::array<std::uint64_t, 4>> places;
            const auto namesOf = [&](auto& self, kernel::ObjectToken context,
                                     std::uint64_t identity, sir::ConstraintExprId id,
                                     const std::vector<std::int64_t>& loops,
                                     std::set<Name>& names) -> bool {
                const auto& row = d_.constraintExprs[id.index()];
                using RK = sir::ConstraintExpr::Kind;
                if (row.kind == RK::Random || row.kind == RK::Slot || row.kind == RK::Size ||
                    row.kind == RK::Element || row.kind == RK::Reduce) {
                    if (row.kind == RK::Reduce) {
                        std::vector<std::vector<std::int64_t>> each;
                        if (!stepsOf(bind, row, context, identity, loops, each)) return false;
                        std::optional<std::uint64_t> wanted;  // Of a Select, a known key.
                        if (row.op == sir::ConstraintOp::Select) {
                            if (!self(self, context, identity, row.operands[2], loops, names))
                                return false;
                            const auto of = bind(bind, context, identity, row.operands[2], loops);
                            if (!of) return false;
                            if (isKnown[*of]) wanted = known[*of];
                        }
                        for (const auto& inner : each) {
                            if (wanted) {
                                const auto key =
                                    bind(bind, context, identity, row.operands[1], inner);
                                if (!key) return false;
                                if (known[*key] != *wanted) continue;
                            }
                            if (self(self, context, identity, row.operands[0], inner, names))
                                continue;
                            // An element behind a null handle, which no key selects.
                            if (row.op != sir::ConstraintOp::Select || wanted || !invalidAccess ||
                                unknownState)
                                return false;
                            invalidAccess = false;
                            error.clear();
                        }
                        return true;
                    }
                    const auto n = bind(bind, context, identity, id, loops);
                    if (!n) return false;
                    if (const auto at = nodeNames.find(*n); at != nodeNames.end())
                        names.insert(at->second);
                }
                for (const auto operand : row.operands)
                    if (!self(self, context, identity, operand, loops, names)) return false;
                return true;
            };
            // The soft items of the problem and what the call disables.
            struct Soft {
                std::size_t item;
                kernel::ObjectToken context;
                std::uint64_t identity;
                const sir::ConstraintItem* source;
                std::vector<std::int64_t> loops;
            };
            std::vector<Soft> softs;
            // The nodes of the size phase that items of the second one read.
            std::vector<std::uint32_t> constraining;
            std::vector<std::pair<std::array<std::uint64_t, 4>, std::set<Name>>> disabled;
            const auto addItem = [&](kernel::ObjectToken context, std::uint64_t identity,
                                     const sir::ConstraintItem& item, std::uint64_t order,
                                     std::uint64_t depth) {
                // The sizes that the item reads, and whether a part of it waits for
                // the second phase, as one that reads an element of a random array.
                std::vector<std::uint32_t> read;
                bool waits = false;
                if (first) {
                    // Discover every size independently of operand order. The
                    // iterated array's own size is state inside its foreach.
                    std::vector<sir::ConstraintExprId> pending{item.expr};
                    std::set<std::uint32_t> seen;
                    while (!pending.empty()) {
                        const auto id = pending.back();
                        pending.pop_back();
                        if (!seen.insert(id.index()).second) continue;
                        const auto& row = d_.constraintExprs[id.index()];
                        if (row.kind == sir::ConstraintExpr::Kind::Operation &&
                            row.op == sir::ConstraintOp::Implies) {
                            // A false guard cannot require a size from its body.
                            // An element or loop index can first be known in phase two.
                            leftOut = false;
                            const auto guard = bind(bind, context, identity, row.operands[0], {});
                            if (guard && isKnown[*guard] && known[*guard] == 0) continue;
                            if (!guard && !invalidAccess && !leftOut) return false;
                            if (!guard && invalidAccess) {
                                invalidAccess = false;
                                error.clear();
                                continue;
                            }
                            leftOut = false;
                        }
                        if (row.kind == sir::ConstraintExpr::Kind::Size) {
                            const bool iterated = std::any_of(
                                item.loops.begin(), item.loops.end(), [&](const auto& loop) {
                                    if (loop.count == sir::kNone) return loop.path == row.path;
                                    const auto& count = d_.constraintExprs[loop.count.index()];
                                    return count.kind == row.kind && count.path == row.path &&
                                           count.selects == row.selects;
                                });
                            waits = waits || iterated;
                            if (!iterated && (item.loops.empty() || row.selects.empty())) {
                                leftOut = false;
                                if (const auto n = bind(bind, context, identity, id, {})) {
                                    read.push_back(*n);
                                } else if (leftOut) {
                                    leftOut = false;
                                } else if (!invalidAccess) {
                                    return false;
                                } else {
                                    // Discovery cannot decide whether an enclosing
                                    // iterated guard will read through this receiver.
                                    invalidAccess = false;
                                    error.clear();
                                }
                            }
                        }
                        pending.insert(pending.end(), row.operands.begin(), row.operands.end());
                    }
                }
                // Its other sizes are still constrained, and so chosen (18.4).
                const auto postpone = [&] {
                    if (item.disables == sir::kNone)
                        constraining.insert(constraining.end(), read.begin(), read.end());
                    return true;
                };
                if (waits) return postpone();
                std::uint64_t iteration = 0;
                const auto bindOnce = [&](const std::vector<std::int64_t>& indices) -> bool {
                    leftOut = false;
                    const auto n = bind(bind, context, identity, item.expr, indices);
                    if (!n) {
                        if (!leftOut) return false;
                        waits = true;
                    } else if (item.disables != sir::kNone) {
                        if (!isKnown[*n]) {
                            // One that a size decides is known in the second phase.
                            waits = first && d_.constraintExprs[item.disables.index()].kind !=
                                                 sir::ConstraintExpr::Kind::Size;
                            if (waits) return true;
                            error = "disable soft under a condition that a random variable "
                                    "decides [kirima-constraint-unsupported]";
                            return false;
                        }
                        if (known[*n] != 0) {
                            std::set<Name> names;
                            leftOut = false;
                            if (namesOf(namesOf, context, identity, item.disables, indices, names))
                                disabled.push_back(
                                    {{order, depth, item.priority, iteration}, std::move(names)});
                            else if (!leftOut)
                                return false;
                        }
                    } else {
                        if (item.soft)
                            softs.push_back(
                                {problem.items.size(), context, identity, &item, indices});
                        nodes.require(*n, item.soft);
                        places.resize(problem.items.size());
                        places.back() = {order, depth, item.priority, iteration};
                    }
                    ++iteration;
                    return true;
                };
                // The iterations of the loops, the last one varying first; the
                // count of one can depend on those around it.
                std::vector<std::int64_t> indices;
                const auto iterate = [&](auto& self) -> bool {
                    if (indices.size() == item.loops.size()) return bindOnce(indices);
                    const auto& loop = item.loops[indices.size()];
                    const auto index = [&](sir::ConstraintExprId of, std::int64_t& out) {
                        return indexOf(bind, context, identity, indices, of, out);
                    };
                    leftOut = false;
                    Place at;
                    std::uint64_t n = 0;
                    if (loop.count != sir::kNone) {
                        const auto count = bind(bind, context, identity, loop.count, indices);
                        // A size that this round chooses, or that waits for it.
                        if (first && (count ? !isKnown[*count] : leftOut)) return waits = true;
                        if (!count) return false;
                        if (!isKnown[*count]) {
                            error = "a foreach constraint iterates a random number of times "
                                    "[kirima-constraint-unsupported]";
                            return false;
                        }
                        n = static_cast<std::uint64_t>(
                            std::max<std::int64_t>(static_cast<std::int32_t>(known[*count]), 0));
                    } else {
                        sir::ConstraintExpr array;
                        array.path = loop.path;
                        if (!walk(context, array, index, at) ||
                            !sizeOf(at.object, at.identity, loop.path.back(), n))
                            return false;
                        // An array whose size no constraint names keeps it (18.4).
                        const auto id = loop.path.back();
                        if (first &&
                            sizedArrays().named.contains({id.declaring.index(), id.index}) &&
                            roundOf(at.identity) >= round && sizedArray(at.object, id) != nullptr)
                            return waits = true;
                    }
                    std::vector<std::int64_t> element{0};
                    for (std::uint64_t k = 0; k < n; ++k) {
                        if (loop.count != sir::kNone)
                            element[0] = static_cast<std::int64_t>(k);
                        else if (!indicesAt(at.object, loop.path.back(), k, element))
                            return false;
                        indices.push_back(element[0]);
                        if (!self(self)) return false;
                        indices.pop_back();
                    }
                    return true;
                };
                return iterate(iterate) && (!waits || postpone());
            };
            const auto addOrders = [&](kernel::ObjectToken context, std::uint64_t identity,
                                       const std::vector<sir::ConstraintOrder>& orders) {
                for (const auto& order : orders) {
                    leftOut = false;
                    const auto a = bind(bind, context, identity, order.before, {});
                    const auto b = bind(bind, context, identity, order.after, {});
                    if ((!a || !b) && !leftOut) return false;
                    if (!a || !b) continue;
                    const auto& x = problem.nodes[*a];
                    const auto& y = problem.nodes[*b];
                    if (x.kind == detail::ConstraintNode::Kind::Variable &&
                        y.kind == detail::ConstraintNode::Kind::Variable)
                        problem.orders.emplace_back(x.variable, y.variable);
                }
                return true;
            };
            for (const auto& b : g.blocks) {
                if (b.block == b.set->blocks.size()) {
                    if (!addOrders(b.object, b.identity, b.set->orders)) return false;
                    continue;
                }
                const auto& block = b.set->blocks[b.block];
                if (!addOrders(b.object, b.identity, block.orders)) return false;
                for (const auto& item : block.items)
                    if (!addItem(b.object, b.identity, item, b.order, b.depth)) return false;
            }
            for (const auto& domain : g.domains) {
                const bool array = domain.array.declaring != sir::kNone;
                if (first && array) continue;
                std::uint64_t n = 1;
                if (array && !sizeOf(domain.object, domain.identity, domain.array, n)) return false;
                const auto* const elements =
                    array ? randomArray(domain.object, domain.array) : nullptr;
                std::vector<std::int64_t> indices;
                for (std::uint64_t k = 0; k < n; ++k) {
                    if (elements != nullptr && !elements->modes.of(k)) continue;
                    if (array && !indicesAt(domain.object, domain.array, k, indices)) return false;
                    leftOut = false;
                    const auto held =
                        bind(bind, domain.object, domain.identity, domain.row, indices);
                    if (held)
                        problem.items.push_back({*held, false, 0});
                    else if (!leftOut)
                        return false;
                }
            }
            // The inline set's items rank above every class's (18.5.13).
            if (ops[0].id != sir::kNone) {
                const auto& inlineSet = d_.constraintSets[ops[0].id];
                for (const auto& blk : inlineSet.blocks)
                    for (const auto& item : blk.items)
                        if (!addItem(root.value, rootInfo.value.identity, item, UINT64_MAX, 0))
                            return false;
                if (!addOrders(root.value, rootInfo.value.identity, inlineSet.orders)) return false;
            }
            // The soft items that a `disable soft` above them names (18.5.13.2),
            // in the expression itself, not in the conditions it stands under.
            places.resize(problem.items.size());
            if (!disabled.empty())
                for (auto at = softs.rbegin(); at != softs.rend(); ++at) {
                    const auto& soft = *at;
                    auto own = soft.source->expr;
                    for (std::uint32_t k = 0; k < soft.source->guards; ++k)
                        own = d_.constraintExprs[own.index()].operands[1];
                    std::set<Name> names;
                    if (!namesOf(namesOf, soft.context, soft.identity, own, soft.loops, names)) {
                        // A part that is not read, as behind a null handle.
                        if (!invalidAccess && !leftOut) return false;
                        invalidAccess = leftOut = false;
                        error.clear();
                    }
                    const bool dropped = std::ranges::any_of(disabled, [&](const auto& by) {
                        return places[soft.item] < by.first &&
                               std::ranges::any_of(
                                   by.second, [&](const auto& n) { return names.contains(n); });
                    });
                    if (!dropped) continue;
                    const auto item = static_cast<std::ptrdiff_t>(soft.item);
                    problem.items.erase(problem.items.begin() + item);
                    places.erase(places.begin() + item);
                }
            // A size that no constraint is left for stays as it is (18.4), also
            // where an ordering or a `disable soft` names it.
            if (first && !sized.empty()) {
                for (const auto& item : problem.items)
                    constraining.push_back(item.node);
                std::vector<bool> reached(problem.nodes.size());
                std::set<std::uint32_t> constrained;
                while (!constraining.empty()) {
                    const auto id = constraining.back();
                    constraining.pop_back();
                    if (reached[id]) continue;
                    reached[id] = true;
                    const auto& n = problem.nodes[id];
                    if (n.kind == detail::ConstraintNode::Kind::Variable)
                        constrained.insert(n.variable);
                    constraining.insert(constraining.end(), n.operands.begin(), n.operands.end());
                }
                std::erase_if(sized, [&](const Size& s) {
                    if (constrained.contains(s.variable)) return false;
                    problem.variables[s.variable].limit = 1;
                    return true;
                });
            }
            rankSoftItems(problem, std::span{std::as_const(places)});
            return true;
        };
        const auto failed = [&]() {
            if (const auto ended = endedByCall(f, in, calls)) return *ended;
            if (failedGuard) return invalidGuardFailure(f, in, "randomize()");
            if (error.empty()) return Exit::Error;  // Reported by the heap.
            if (invalidAccess && !unknownState) return evaluationFailure(f, in, error);
            designError(f, in, error);
            return Exit::Error;
        };
        const auto report = [&](detail::Choice& choice,
                                std::optional<std::vector<std::uint64_t>>& chosen) {
            if (choice.status == detail::Choice::Status::CircularCalls) {
                designError(f, in,
                            "circular ordering of the variables that functions in constraints "
                            "read, in randomize() (18.5.11)");
                return false;
            }
            if (choice.status == detail::Choice::Status::CircularOrder) {
                designError(f, in, "circular solve-before ordering in randomize()");
                return false;
            }
            if (choice.status == detail::Choice::Status::NoSolver) {
                designError(f, in,
                            "randomize() of more than " + std::to_string(detail::kExactBits) +
                                " constrained random bits needs the constraint solver, which this "
                                "build does not have [kirima-randomize-no-solver]");
                return false;
            }
            if (choice.status == detail::Choice::Status::Unknown) {
                designError(f, in, "the constraint solver could not decide this randomize()");
                return false;
            }
            if (choice.status == detail::Choice::Status::Chosen) chosen = std::move(choice.values);
            return true;
        };
        const auto chooseOrReport = [&](const detail::ConstraintProblem& problem, kernel::Rng& rng,
                                        std::uint64_t exact,
                                        std::optional<std::vector<std::uint64_t>>& chosen) {
            auto choice = detail::choose(problem, rng, options_.solver, exact, &exactLists_);
            return report(choice, chosen);
        };
        kernel::Rng rng{rootInfo.value.randomState};
        // The choice of a problem that calls functions (18.5.11), one set of
        // its variables after the other. A call that did not return is in
        // `calls`; `prepare` reports what ends the choice itself.
        const auto chooseInSets =
            [&](const detail::ConstraintProblem& problem, detail::CallSets& sets,
                const std::vector<std::optional<std::uint64_t>>& given, std::uint64_t exact,
                std::optional<std::vector<std::uint64_t>>& chosen, auto prepare) {
                auto choice = detail::chooseSets(
                    problem, sets, given, rng, options_.solver, exact,
                    [&](std::uint32_t n, std::span<const std::uint64_t> arguments) {
                        return callConstraintFunction(
                            f, in, calls, calls.calls[problem.nodes[n].index], arguments, steps);
                    },
                    prepare, &exactLists_);
                calls.invalid = sets.invalid();
                if (choice.status == detail::Choice::Status::Stopped) return false;
                return report(choice, chosen);
            };
        const auto stopped = [&] { return endedByCall(f, in, calls).value_or(Exit::Error); };
        // The storage of a randc variable (SIR_SPEC.md 5.11): of the first
        // hidden field its two sets of values, of the second the text of its
        // constraints. An element of an array has its own, and none before its
        // first draw.
        struct History {
            kernel::ObjectToken object;
            sir::ClassFieldId field;
            std::int64_t element = -1;
        };
        const auto historyOf = [&](const Variable& var, std::uint32_t part) {
            if (isStatic(var.field))
                return History{{}, staticField(sir::SlotId{var.cycleField + part}), -1};
            return History{var.object, {var.field.declaring, var.cycleField + part}, var.element};
        };
        // The property that holds it, that of its element in a fixed-size array.
        const auto historyProperty = [&](const History& at, auto&& use) {
            auto property = heapPlan().property(at.object, at.field);
            if (!objectStatus(f, in, property.error)) return false;
            if (at.element < 0 || fieldOf(at.field).dims.empty()) return use(property.value);
            auto element = property.value.element(static_cast<std::uint32_t>(at.element));
            return objectStatus(f, in, element.error) && use(element.value);
        };
        // Where it is in a container: the one element of more than eight bits,
        // or beside the element of the variable, by the same key if it has one.
        struct Beside {
            kernel::HeapTypeId type{};
            kernel::ContainerToken token{};
            std::uint64_t index = 0, size = 0;
            std::vector<W4> key;  ///< Of an associative array.
            bool found = false;
        };
        const auto besideOf = [&](const Variable& var, const History& at, Beside& out) {
            const auto& field = fieldOf(at.field);
            out = {};
            out.type = heapType(field);
            W4 word{};
            if (!historyProperty(at,
                                 [&](auto& p) { return objectStatus(f, in, p.read({&word, 1})); }))
                return false;
            out.token = {word.a};
            const auto size = heap_.size(out.type, out.token);
            if (!heapStatus(f, in, size.status)) return false;
            out.size = size.value;
            const auto& own = fieldOf(var.field);
            if (at.element >= 0 && own.dims.empty()) {
                out.index = static_cast<std::uint64_t>(at.element);
                if (isAssociative(own)) {
                    std::vector<std::int64_t> key;
                    if (!indicesAt(var.object, var.field, out.index, key)) return false;
                    out.key = {{static_cast<std::uint64_t>(key[0]), 0}};
                    std::vector<W4> cell;
                    kernel::KeyPosition where;
                    if (!locate(field, out.token, out.key[0], cell, where)) return false;
                    out.index = where.index;
                    out.found = where.found;
                    return true;
                }
            }
            out.found = out.index < out.size;
            return true;
        };
        const auto readHistory = [&](const Variable& var, std::uint32_t part,
                                     std::vector<W4>& stored) {
            const auto at = historyOf(var, part);
            if (isStatic(at.field)) return words(at.object, at.field, stored);
            const auto& field = fieldOf(at.field);
            if (!isContainer(field.type)) {
                stored.assign(chunksOf(field.type), {});
                return historyProperty(
                    at, [&](auto& p) { return objectStatus(f, in, p.read(stored)); });
            }
            Beside beside;
            if (!besideOf(var, at, beside)) return false;
            stored.clear();
            if (!beside.found) return true;
            stored.assign(beside.key.size() + chunksOf(elementType(field)), {});
            if (!heapStatus(f, in,
                            heap_.read(beside.type, beside.token,
                                       static_cast<std::int64_t>(beside.index), stored)))
                return false;
            stored.erase(stored.begin(),
                         stored.begin() + static_cast<std::ptrdiff_t>(beside.key.size()));
            return true;
        };
        const auto writeHistory = [&](const Variable& var, std::uint32_t part,
                                      std::vector<W4> stored) {
            const auto at = historyOf(var, part);
            if (isStatic(at.field)) {
                const sir::SlotId slot{at.field.index};
                stored.resize(chunksOf(d_.slot(slot).type));
                writeSlotWide(slot, 0, 0, 0, stored.data());
                return true;
            }
            const auto& field = fieldOf(at.field);
            if (isContainer(field.type)) {
                Beside beside;
                if (!besideOf(var, at, beside)) return false;
                stored.resize(chunksOf(elementType(field)));
                const auto index = static_cast<std::int64_t>(beside.index);
                if (!beside.key.empty()) {
                    stored.insert(stored.begin(), beside.key.front());
                    if (!heapStatus(f, in,
                                    beside.found
                                        ? heap_.write(beside.type, beside.token, index, stored)
                                        : heap_.insert(beside.type, beside.token, index, stored)))
                        return false;
                } else {
                    const std::vector<W4> none(stored.size());
                    for (auto n = beside.size; n <= beside.index; ++n)
                        if (!heapStatus(f, in, heap_.push(beside.type, beside.token, false, none)))
                            return false;
                    if (!heapStatus(f, in, heap_.write(beside.type, beside.token, index, stored)))
                        return false;
                }
                stored.assign(1, {beside.token.bits, 0});
            } else {
                stored.resize(chunksOf(field.type));
            }
            return historyProperty(at,
                                   [&](auto& p) { return objectStatus(f, in, p.write(stored)); });
        };
        // The permutations of the randc variables of a problem (18.4.2).
        const auto readCycles = [&](detail::ConstraintProblem& problem,
                                    const std::vector<Variable>& variables,
                                    std::vector<detail::CycleHistory>& cycles) {
            for (std::size_t v = 0; v < variables.size(); ++v) {
                const auto& var = variables[v];
                if (var.cycleField == sir::kNone) continue;
                if (cycles.empty()) cycles.resize(variables.size());
                std::vector<W4> stored;
                if (!readHistory(var, 0, stored)) return false;
                for (std::size_t i = 0; i < stored.size(); ++i)
                    (i < stored.size() / 2 ? cycles[v].used : cycles[v].domain)
                        .push_back(stored[i].a);
                if (!readHistory(var, 1, stored)) return false;
                if (!stored.empty()) cycles[v].constraints = strings_.get(stored[0].a);
                problem.variables[v].cycle = &cycles[v];
            }
            return true;
        };
        Gathered g;
        if (!gather(g)) return Exit::Error;
        std::optional<std::vector<std::uint64_t>> chosen;
        bool contradiction = false;
        // The variables that functions of the first phase order before a size:
        // chosen there, and values of the state in the second.
        struct Early {
            Variable variable;
            std::uint64_t value;
            std::optional<detail::CycleHistory> cycle;
        };
        std::vector<Early> early;
        const auto givenOf = [&](const std::vector<Variable>& variables,
                                 std::vector<detail::CycleHistory>& cycles) {
            std::vector<std::optional<std::uint64_t>> given(early.empty() ? 0 : variables.size());
            for (const auto& e : early)
                for (std::size_t k = 0; k < variables.size(); ++k) {
                    if (!(variables[k].object == e.variable.object) ||
                        variables[k].field != e.variable.field ||
                        variables[k].word != e.variable.word || variables[k].element != -1)
                        continue;
                    given[k] = e.value;
                    if (!cycles.empty() && e.cycle) cycles[k] = *e.cycle;
                }
            return given;
        };
        // The first phase: the sizes (18.5.7.1), those that wait for others in
        // rounds of their own.
        const auto lastRound = [&] {
            std::uint32_t last = 0;
            for (const auto& [identity, round] : g.rounds)
                last = std::max(last, round);
            return last;
        };
        for (std::uint32_t round = 0; !contradiction && round <= lastRound(); ++round) {
            detail::ConstraintProblem problem;
            std::vector<Size> sized;
            std::vector<Variable> earlyVariables;
            std::vector<detail::CycleHistory> earlyCycles;
            if (!build(true, round, g, problem, earlyVariables, sized)) return failed();
            if (!sized.empty()) {
                // A size that may pass the bound is an error (RANDOMIZE_SPEC).
                const auto bounded = [&](detail::ConstraintProblem& problem,
                                         const std::vector<Size>& sized) {
                    for (const auto& s : sized)
                        detail::prepareSizeDomain(problem, s.variable, kMaxRandomSize);
                    for (const auto& s : sized) {
                        if (problem.variables[s.variable].limit <= kMaxRandomSize + 1) continue;
                        auto beyond = problem;
                        for (auto& item : beyond.items)
                            ++item.rank;
                        detail::ConstraintNode var;
                        var.kind = detail::ConstraintNode::Kind::Variable;
                        var.width = 32;
                        var.variable = s.variable;
                        beyond.nodes.push_back(var);
                        detail::ConstraintNode bound;
                        bound.width = 32;
                        bound.value = kMaxRandomSize;
                        beyond.nodes.push_back(bound);
                        detail::ConstraintNode gt;
                        gt.kind = detail::ConstraintNode::Kind::Operation;
                        gt.op = sir::ConstraintOp::Gt;
                        gt.width = 1;
                        gt.operands = {static_cast<std::uint32_t>(beyond.nodes.size() - 2),
                                       static_cast<std::uint32_t>(beyond.nodes.size() - 1)};
                        beyond.nodes.push_back(gt);
                        beyond.items.push_back(
                            {static_cast<std::uint32_t>(beyond.nodes.size() - 1), true, 0});
                        kernel::Rng probe = rng;
                        std::optional<std::vector<std::uint64_t>> over;
                        if (!chooseOrReport(beyond, probe, kExactSizeCombinations, over))
                            return false;
                        if (over && (*over)[s.variable] > kMaxRandomSize) {
                            designError(f, in,
                                        "randomize() may choose a size above " +
                                            std::to_string(kMaxRandomSize) + " for the array " +
                                            fieldOf(s.array.field).name +
                                            " [kirima-randomize-size]");
                            return false;
                        }
                    }
                    return true;
                };
                std::optional<std::vector<std::uint64_t>> first;
                if (!detail::hasCalls(problem) && early.empty()) {
                    if (!bounded(problem, sized) ||
                        !chooseOrReport(problem, rng, kExactSizeCombinations, first))
                        return Exit::Error;
                } else {
                    if (!readCycles(problem, earlyVariables, earlyCycles)) return Exit::Error;
                    const auto given = givenOf(earlyVariables, earlyCycles);
                    detail::CallSets sets(problem, given);
                    const auto prepare = [&](detail::ConstraintProblem& set,
                                             const std::vector<std::uint32_t>& numbers) {
                        std::vector<Size> own;
                        for (auto s : sized) {
                            const auto at = std::ranges::lower_bound(numbers, s.variable);
                            if (at == numbers.end() || *at != s.variable) continue;
                            s.variable = static_cast<std::uint32_t>(at - numbers.begin());
                            own.push_back(s);
                        }
                        return bounded(set, own);
                    };
                    if (!chooseInSets(problem, sets, given, kExactSizeCombinations, first, prepare))
                        return stopped();
                    if (first) {
                        auto last = sets.top();
                        for (const auto& s : sized)
                            last = std::min(last, sets.setOf(s.variable));
                        for (std::size_t v = 0; v < earlyVariables.size(); ++v)
                            if (earlyVariables[v].element != -2 &&
                                (v >= given.size() || !given[v]) &&
                                sets.setOf(static_cast<std::uint32_t>(v)) > last)
                                early.push_back({earlyVariables[v], (*first)[v],
                                                 earlyCycles.empty()
                                                     ? std::nullopt
                                                     : std::optional{earlyCycles[v]}});
                    }
                }
                if (!first) {
                    contradiction = true;
                } else {
                    for (const auto& s : sized)
                        sizes[{s.array.identity, s.array.field.declaring.index(),
                               s.array.field.index}] = (*first)[s.variable];
                    if (!gather(g)) return Exit::Error;
                }
            }
        }
        // The second phase: everything, at those sizes.
        detail::ConstraintProblem problem;
        std::vector<Variable> variables;
        std::vector<Size> unused;
        std::vector<detail::CycleHistory> cycles;
        if (!contradiction) {
            if (!build(false, 0, g, problem, variables, unused)) return failed();
            if (!readCycles(problem, variables, cycles)) return Exit::Error;
            const auto given = givenOf(variables, cycles);
            if (!detail::hasCalls(problem) && given.empty()) {
                if (!chooseOrReport(problem, rng, std::uint64_t{1} << detail::kExactBits, chosen))
                    return Exit::Error;
            } else {
                detail::CallSets sets(problem, given);
                if (!chooseInSets(problem, sets, given, std::uint64_t{1} << detail::kExactBits,
                                  chosen, [](auto&, const auto&) { return true; }))
                    return stopped();
            }
        }
        if (!objectStatus(f, in, heap_.setObjectRandomState(root.value, rng.state)))
            return Exit::Error;
        if (!chosen) {
            // K5: 0, every variable as it was, and a warning naming the blocks.
            std::string names;
            for (const auto& b : g.blocks) {
                if (b.block == b.set->blocks.size()) continue;
                if (!names.empty()) names += ", ";
                names += d_.classes[b.set->owner.index()].name + "::" + b.set->blocks[b.block].name;
            }
            // The set of a call that only names variables has no block (18.11).
            if (ops[0].id != sir::kNone && !d_.constraintSets[ops[0].id].blocks.empty())
                names += names.empty() ? "with {...}" : ", with {...}";
            if (options_.randomizeFailError) {
                designError(f, in,
                            "randomize() cannot meet the constraints (" + names +
                                ") [kirima-randomize-failed]");
                return Exit::Error;
            }
            warnOnce(in, "randomize() cannot meet the constraints (" + names +
                             "); it returns 0 and changes no variable [kirima-randomize-failed]");
            temp(in.result) = {0, 0};
            return Exit::Ret;
        }
        // The arrays resized (18.4): a dynamic array keeps its first
        // elements, a queue grows or shrinks at its back.
        for (const auto& [key, n] : sizes) {
            const auto& [identity, declaring, index] = key;
            const auto* array = static_cast<const Array*>(nullptr);
            for (const auto& a : g.arrays)
                if (a.identity == identity && a.field.declaring.index() == declaring &&
                    a.field.index == index)
                    array = &a;
            if (array == nullptr) continue;
            const auto& field = fieldOf(array->field);
            std::vector<W4> w;
            if (!words(array->object, array->field, w)) return Exit::Error;
            kernel::ContainerToken token{w[0].a};
            const auto t = heapType(field);
            const auto now = heap_.size(t, token);
            if (!heapStatus(f, in, now.status)) return Exit::Error;
            if (field.type.kind == sir::TypeKind::DynArray) {
                const auto made = heap_.construct(t, static_cast<std::int64_t>(n), token);
                if (!heapStatus(f, in, made.status)) return Exit::Error;
                token = made.value;
            } else {
                // New elements take the row's element default (SIR_SPEC.md 4.3).
                std::vector<W4> fill(chunksOf(elementType(field)));
                if (!elementDefault(f, in, t, fill)) return Exit::Error;
                for (std::uint64_t k = now.value; k < n; ++k)
                    if (!heapStatus(f, in, heap_.push(t, token, false, fill))) return Exit::Error;
                for (std::uint64_t k = n; k < now.value; ++k)
                    if (!heapStatus(f, in, heap_.pop(t, token, false, fill))) return Exit::Error;
            }
            auto property = heapPlan().property(array->object, array->field);
            if (!objectStatus(f, in, property.error)) return Exit::Error;
            const W4 word{token.bits, 0};
            if (!objectStatus(f, in, property.value.write({&word, 1}))) return Exit::Error;
            if (!resizeElementModes(f, in, array->object, array->field, std::min(now.value, n), n))
                return Exit::Error;
        }
        std::vector<W4> w;  // The words of a value.
        for (std::size_t v = 0; v < variables.size(); ++v) {
            const auto& var = variables[v];
            if (w.size() <= var.word) w.resize(var.word + std::size_t{1});
            w[var.word] = {(*chosen)[v], 0};
            if (var.word != 0) continue;
            if (isStatic(var.field)) {
                writeSlotWide(sir::SlotId{var.field.index}, 0, 0, 0, w.data());
                w.clear();
                continue;
            }
            if (var.element < 0) {
                auto property = heapPlan().property(var.object, var.field);
                if (!objectStatus(f, in, property.error)) return Exit::Error;
                if (!objectStatus(f, in, property.value.write(w))) return Exit::Error;
                w.clear();
                continue;
            }
            const auto& field = fieldOf(var.field);
            if (!field.dims.empty()) {
                auto property = heapPlan().property(var.object, var.field);
                if (!objectStatus(f, in, property.error)) return Exit::Error;
                auto element = property.value.element(static_cast<std::uint32_t>(var.element));
                if (!objectStatus(f, in, element.error)) return Exit::Error;
                if (!objectStatus(f, in, element.value.write(w))) return Exit::Error;
                w.clear();
                continue;
            }
            std::vector<W4> words0;
            if (!words(var.object, var.field, words0)) return Exit::Error;
            kernel::ContainerToken token{words0[0].a};
            const std::size_t key = isAssociative(field) ? 1 : 0;
            std::vector<W4> cell(key + w.size());
            if (key != 0 &&
                !heapStatus(f, in, heap_.read(heapType(field), token, var.element, cell)))
                return Exit::Error;
            std::ranges::copy(w, cell.begin() + static_cast<std::ptrdiff_t>(key));
            w.clear();
            if (!heapStatus(f, in, heap_.write(heapType(field), token, var.element, cell)))
                return Exit::Error;
            if (token.bits != words0[0].a) {
                auto property = heapPlan().property(var.object, var.field);
                if (!objectStatus(f, in, property.error)) return Exit::Error;
                const W4 word{token.bits, 0};
                if (!objectStatus(f, in, property.value.write({&word, 1}))) return Exit::Error;
            }
        }
        for (std::size_t v = 0; v < cycles.size(); ++v) {
            const auto& var = variables[v];
            if (var.cycleField == sir::kNone) continue;
            std::vector<W4> stored;
            for (const auto* set : {&cycles[v].used, &cycles[v].domain})
                for (const auto word : *set)
                    stored.push_back({word, 0});
            if (!writeHistory(var, 0, std::move(stored)) ||
                !writeHistory(var, 1, {{strings_.intern(cycles[v].constraints), 0}}))
                return Exit::Error;
        }
        temp(in.result) = {1, 0};
        return Exit::Ret;
    }

    /// How a function of a constraint ended the call of randomize(), if one did.
    std::optional<Exit> endedByCall(Frame& f, const sir::Instr& in, const ConstraintCalls& calls) {
        if (calls.stopped != Exit::Ret) return calls.stopped;
        if (calls.invalid) return evaluationFailure(f, in, detail::kInvalidAccess);
        if (!calls.unknown) return std::nullopt;
        designError(f, in,
                    "a function in a constraint returned a value with x or z bits (18.3) "
                    "[kirima-constraint-unknown]");
        return Exit::Error;
    }

    Exit invalidGuardFailure(Frame& f, const sir::Instr& in, std::string_view call) {
        return evaluationFailure(f, in, std::string(call) + " cannot evaluate a constraint guard");
    }

    /// A call of randomize() or std::randomize() that an evaluation error
    /// fails (18.5.12): a guard that evaluates to an error, or an error in
    /// a constraint that no guard removes (18.5.7.1). The error is reported
    /// as $error is and the call returns 0, changing no variable, and the
    /// run goes on (SCHEDULER_SPEC.md 16.2; RANDOMIZE_SPEC.md);
    /// --randomize-fail=error ends the run, as for any failed call.
    Exit evaluationFailure(Frame& f, const sir::Instr& in, const std::string& message) {
        if (options_.randomizeFailError) {
            designError(f, in, message + " [kirima-randomize-failed]");
            return Exit::Error;
        }
        designErrorWithResult(f, in, message);
        temp(in.result) = {0, 0};
        return Exit::Ret;
    }

    /// randomize.vars (SIR_SPEC.md 5.11): std::randomize(v...) with {...}
    /// (18.12). The referenced variables are the random ones, chosen as
    /// randomize() chooses, from the process's generator; each is written
    /// through its reference as a store through it is. There is no object,
    /// and no pre_randomize or post_randomize.
    Exit randomizeVariables(Frame& f, const sir::Process& p, const sir::Instr& in,
                            std::uint64_t& steps) {
        const auto& ops = in.operands;
        const auto& set = d_.constraintSets[ops[0].id];
        const std::size_t first = 1 + set.references;
        if (set.variableTypes.size() != set.references) {
            designError(f, in, "std::randomize without the types of its variables");
            return Exit::Error;
        }
        detail::ConstraintProblem problem;
        std::vector<std::uint32_t> lowest;  // The variable of the lowest word of each.
        for (const auto t : set.variableTypes) {
            for (auto word = chunksOf(t); word-- > 0;) {
                const auto own = sir::wordType(t, word);
                problem.variables.push_back({own.width, sir::isSigned(own)});
            }
            lowest.push_back(static_cast<std::uint32_t>(problem.variables.size() - 1));
        }
        std::string error;
        ConstraintCalls calls;
        calls.first = first;
        std::map<std::uint32_t, std::uint32_t> bound;
        bool invalidAccess = false, failedGuard = false, deferred = false, unknownState = false;
        std::vector<bool> isKnown;
        std::vector<std::uint64_t> known;
        detail::NodeMaker nodes(problem, isKnown, known, false);
        const auto node = [&](detail::ConstraintNode n) { return nodes.make(std::move(n)); };
        // How often a loop runs: the count is a value of the state.
        const auto countOf = [&](auto& bind, sir::ConstraintExprId count,
                                 const std::vector<std::int64_t>& loops, std::uint64_t& n) {
            const auto of = bind(bind, count, loops);
            if (of && !isKnown[*of]) error = "a loop in a constraint runs a random number of times";
            if (!of || !isKnown[*of]) return false;
            n = static_cast<std::uint64_t>(
                std::max<std::int64_t>(static_cast<std::int32_t>(known[*of]), 0));
            return true;
        };
        // The loop variables of each step of a reduction, which has a count:
        // no array has a path without an object.
        const auto stepsOf = [&](auto& bind, const sir::ConstraintExpr& row,
                                 const std::vector<std::int64_t>& loops,
                                 std::vector<std::vector<std::int64_t>>& each) -> bool {
            std::uint64_t n = 0;
            if (!countOf(bind, row.operands.back(), loops, n)) return false;
            each.assign(n, loops);
            for (std::uint64_t k = 0; k < n; ++k) {
                each[k].resize(row.index + std::size_t{1});
                each[k].back() = static_cast<std::int64_t>(k);
            }
            return true;
        };
        const auto bind =
            [&](auto& self, sir::ConstraintExprId id,
                const std::vector<std::int64_t>& loops) -> std::optional<std::uint32_t> {
            if (loops.empty())
                if (const auto found = bound.find(id.index()); found != bound.end())
                    return found->second;
            const auto& row = d_.constraintExprs[id.index()];
            using RK = sir::ConstraintExpr::Kind;
            detail::ConstraintNode n;
            n.width = row.type.width;
            n.isSigned = sir::isSigned(row.type);
            if (row.type.width > 64) {
                error = "a constraint wider than 64 bits [kirima-constraint-unsupported]";
                return std::nullopt;
            }
            switch (row.kind) {
                case RK::Constant: {
                    const auto& c = d_.constants[row.constant.index()];
                    n.value = c.aWords.empty() ? 0 : c.aWords[row.word];
                    break;
                }
                case RK::Argument: {
                    const W4 w = wordOf(ops[first + row.index], row.word);
                    if (w.b != 0) {
                        invalidAccess = unknownState = true;
                        error = "a value of the state in a constraint has x or z bits (18.3) "
                                "[kirima-constraint-unknown]";
                        return std::nullopt;
                    }
                    n.value = w.a;
                    break;
                }
                case RK::Random:
                    n.kind = detail::ConstraintNode::Kind::Variable;
                    n.variable = lowest[row.index] - row.word;
                    break;
                case RK::Operation:
                    if (detail::isGuardedOperation(row.op)) {
                        const auto child = [&](sir::ConstraintExprId operand) {
                            return self(self, operand, loops);
                        };
                        const auto result = detail::bindGuardedOperation(
                            d_, id, child, node, isKnown, known, invalidAccess, deferred,
                            failedGuard, unknownState, error);
                        if (result && loops.empty()) bound.emplace(id.index(), *result);
                        return result;
                    }
                    n.kind = detail::ConstraintNode::Kind::Operation;
                    n.op = row.op;
                    n.index = row.index;
                    n.spread = row.spread;
                    if (!bindOperands(
                            row, loops,
                            [&](const sir::ConstraintExpr& list, const auto& at, auto& each) {
                                return stepsOf(self, list, at, each);
                            },
                            [&](sir::ConstraintExprId of, const auto& at) {
                                return self(self, of, at);
                            },
                            n.operands))
                        return std::nullopt;
                    break;
                case RK::Loop:
                    n.value = static_cast<std::uint64_t>(loops.at(row.index));
                    if (n.width < 64) n.value &= (std::uint64_t{1} << n.width) - 1;
                    break;
                case RK::Reduce: {
                    std::vector<std::vector<std::int64_t>> each;
                    if (!stepsOf(self, row, loops, each)) return std::nullopt;
                    if (row.op == sir::ConstraintOp::Select) {
                        const auto result = bindSelection(
                            row, loops, each,
                            [&](sir::ConstraintExprId of, const auto& at) {
                                return self(self, of, at);
                            },
                            nodes, isKnown, known, {error, invalidAccess, unknownState});
                        if (result && loops.empty()) bound.emplace(id.index(), *result);
                        return result;
                    }
                    std::vector<std::uint32_t> elements;
                    for (const auto& inner : each) {
                        const auto one = self(self, row.operands[0], inner);
                        if (!one) return std::nullopt;
                        elements.push_back(*one);
                    }
                    const auto result = joined(row, elements, node);
                    if (loops.empty()) bound.emplace(id.index(), result);
                    return result;
                }
                case RK::Call: {
                    n.kind = detail::ConstraintNode::Kind::Call;
                    std::vector<std::uint64_t> arguments;
                    bool all = true;
                    for (const auto operand : row.operands) {
                        if (!solverOperand(operand)) continue;
                        const auto o = self(self, operand, loops);
                        if (!o) return std::nullopt;
                        n.operands.push_back(*o);
                        all = all && isKnown[*o];
                        arguments.push_back(known[*o]);
                    }
                    ConstraintCall call{.row = id, .loops = loops};
                    if (all) {
                        const auto v = callConstraintFunction(f, in, calls, call, arguments, steps);
                        if (!v) return std::nullopt;
                        n.kind = detail::ConstraintNode::Kind::Constant;
                        n.operands.clear();
                        n.value = *v;
                    } else {
                        n.index = static_cast<std::uint32_t>(calls.calls.size());
                        calls.calls.push_back(std::move(call));
                    }
                    break;
                }
                default: error = "this row in std::randomize"; return std::nullopt;
            }
            const auto made = node(std::move(n));
            if (loops.empty()) bound.emplace(id.index(), made);
            return made;
        };
        bool ok = true;
        // Whether an expression names a variable (18.5.13.2).
        const auto names = [&](auto& self, sir::ConstraintExprId id,
                               std::uint32_t variable) -> bool {
            const auto& row = d_.constraintExprs[id.index()];
            return (row.kind == sir::ConstraintExpr::Kind::Random && row.index == variable) ||
                   std::ranges::any_of(row.operands,
                                       [&](auto operand) { return self(self, operand, variable); });
        };
        // Every iteration of an item, the last loop varying first.
        const auto iterate = [&](const sir::ConstraintItem& item, const auto& each) {
            std::uint64_t iteration = 0;
            std::vector<std::int64_t> loops;
            const auto run = [&](auto& self) -> bool {
                if (loops.size() == item.loops.size()) return each(loops, iteration++);
                std::uint64_t n = 0;
                if (!countOf(bind, item.loops[loops.size()].count, loops, n)) return false;
                for (std::uint64_t k = 0; k < n; ++k) {
                    loops.push_back(static_cast<std::int64_t>(k));
                    if (!self(self)) return false;
                    loops.pop_back();
                }
                return true;
            };
            return run(run);
        };
        // The place of a soft item (18.5.13.1): its own, and its iteration.
        using Place = std::pair<std::uint32_t, std::uint64_t>;
        std::vector<std::pair<Place, std::uint32_t>> disabled;  // And the variable.
        std::vector<Place> places;                              // Of the items of the problem.
        for (const auto& block : set.blocks)
            for (const auto& item : block.items) {
                if (item.disables == sir::kNone || !ok) continue;
                ok = iterate(item, [&](const auto& loops, std::uint64_t iteration) {
                    const auto n = bind(bind, item.expr, loops);
                    if (n && !isKnown[*n])
                        error = "disable soft under a condition that a random variable decides "
                                "[kirima-constraint-unsupported]";
                    if (!n || !isKnown[*n]) return false;
                    if (known[*n] != 0)
                        disabled.push_back({{item.priority, iteration},
                                            d_.constraintExprs[item.disables.index()].index});
                    return true;
                });
            }
        for (const auto& block : set.blocks)
            for (const auto& item : block.items) {
                if (item.disables != sir::kNone || !ok) continue;
                auto own = item.expr;
                for (std::uint32_t k = 0; k < item.guards; ++k)
                    own = d_.constraintExprs[own.index()].operands[1];
                ok = iterate(item, [&](const auto& loops, std::uint64_t iteration) {
                    const Place place{item.priority, iteration};
                    if (item.soft && std::ranges::any_of(disabled, [&](const auto& by) {
                            return place < by.first && names(names, own, by.second);
                        }))
                        return true;
                    const auto n = bind(bind, item.expr, loops);
                    if (!n) return false;
                    nodes.require(*n, item.soft);
                    places.resize(problem.items.size(), place);
                    return true;
                });
            }
        rankSoftItems(problem, std::span{std::as_const(places)});
        for (const auto domain : set.domains) {
            if (!ok || domain == sir::kNone) continue;
            const auto n = bind(bind, domain, {});
            if (!n)
                ok = false;
            else
                problem.items.push_back({*n, false, 0});
        }
        for (const auto& order : set.orders) {
            if (!ok) break;
            const auto a = bind(bind, order.before, {}), b = bind(bind, order.after, {});
            if (!a || !b) {
                ok = false;
                break;
            }
            if (problem.nodes[*a].kind == detail::ConstraintNode::Kind::Variable &&
                problem.nodes[*b].kind == detail::ConstraintNode::Kind::Variable)
                problem.orders.push_back({problem.nodes[*a].variable, problem.nodes[*b].variable});
        }
        if (!ok) {
            if (const auto ended = endedByCall(f, in, calls)) return *ended;
            if (failedGuard) return invalidGuardFailure(f, in, "std::randomize()");
            if (invalidAccess && !unknownState) return evaluationFailure(f, in, error);
            designError(f, in, error);
            return Exit::Error;
        }
        detail::Choice choice;
        if (!detail::hasCalls(problem)) {
            choice = detail::choose(problem, rngOf(f), options_.solver,
                                    std::uint64_t{1} << detail::kExactBits, &exactLists_);
        } else {
            detail::CallSets sets(problem, {});
            choice = detail::chooseSets(
                problem, sets, {}, rngOf(f), options_.solver,
                std::uint64_t{1} << detail::kExactBits,
                [&](std::uint32_t n, std::span<const std::uint64_t> arguments) {
                    return callConstraintFunction(f, in, calls, calls.calls[problem.nodes[n].index],
                                                  arguments, steps);
                },
                [](auto&, const auto&) { return true; }, &exactLists_);
            calls.invalid = sets.invalid();
        }
        if (choice.status == detail::Choice::Status::Stopped)
            return endedByCall(f, in, calls).value_or(Exit::Error);
        if (choice.status == detail::Choice::Status::CircularCalls) {
            designError(f, in,
                        "circular ordering of the variables that functions in constraints read, "
                        "in std::randomize() (18.5.11)");
            return Exit::Error;
        }
        if (choice.status == detail::Choice::Status::CircularOrder) {
            designError(f, in, "circular solve-before ordering in std::randomize()");
            return Exit::Error;
        }
        if (choice.status == detail::Choice::Status::NoSolver) {
            designError(f, in,
                        "std::randomize() of more than " + std::to_string(detail::kExactBits) +
                            " constrained random bits needs the constraint solver, which this "
                            "build does not have [kirima-randomize-no-solver]");
            return Exit::Error;
        }
        if (choice.status == detail::Choice::Status::Unknown) {
            designError(f, in, "the constraint solver could not decide this std::randomize()");
            return Exit::Error;
        }
        if (choice.status == detail::Choice::Status::Contradiction) {
            if (options_.randomizeFailError) {
                designError(f, in,
                            "std::randomize() cannot meet the constraints (with {...}) "
                            "[kirima-randomize-failed]");
                return Exit::Error;
            }
            warnOnce(in, "std::randomize() cannot meet the constraints (with {...}); it "
                         "returns 0 and changes no variable [kirima-randomize-failed]");
            temp(in.result) = {0, 0};
            return Exit::Ret;
        }
        // Each value written as a store through its reference is.
        for (std::uint32_t k = 0; k < set.references; ++k) {
            const auto type = set.variableTypes[k];
            if (const auto count = chunksOf(type); count > 1) {
                // Front takes such a value in a variable of the body.
                const auto to = value(ops[1 + k]);
                if (!isFrameRef(to)) {
                    designError(f, in, "std::randomize of more than 64 bits writes a frame");
                    return Exit::Error;
                }
                std::vector<W4> words(count);
                for (std::uint32_t word = 0; word < count; ++word)
                    words[word] = {choice.values[lowest[k] - word], 0};
                frameStatus(refPlace(to, 0, type.width).write(words));
                continue;
            }
            temp(in.result) = {choice.values[lowest[k]], 0};
            sir::Instr store;
            store.op = Op::StoreRef;
            store.type = sir::voidType();
            store.operands = {ops[1 + k], Operand::temp(in.result)};
            store.loc = in.loc;
            InstrInfo info;
            info.firstType = typeOf(ops[1 + k]);
            if (!execute(f, p, store, info)) return Exit::Error;
        }
        temp(in.result) = {1, 0};
        return Exit::Ret;
    }

    Exit processInstruction(Frame& f, const sir::Instr& in) {
        const auto& ops = in.operands;
        if (in.op == Op::ProcessSelf) {
            const auto kind = d_.process(f.process).kind;
            if (kind == sir::ProcessKind::StaticInit || kind == sir::ProcessKind::Cont ||
                kind == sir::ProcessKind::Override || kind == sir::ProcessKind::Postponed) {
                fillDefault(&temp(in.result), in.type);  // null outside a process (I9)
                return Exit::Ret;
            }
            if (f.processIdentity != 0) {
                const auto id = heap_.objectId(f.processObject);
                if (id.error == kernel::ObjectError::None && id.value == f.processIdentity) {
                    const auto value = detail::objectValue(heap_, in.type, f.processObject);
                    if (!objectStatus(f, in, value.error)) return Exit::Error;
                    temp(in.result) = value.value;
                    return Exit::Ret;
                }
            }
            // A generator of its own, so that making the object draws nothing
            // from the process's own (SYSTEM_TASKS.md 13).
            kernel::Rng unused;
            auto made = heap_.newObject(kernel::ObjectClassId{in.type.object.index()}, unused);
            if (!objectStatus(f, in, made.error)) return Exit::Error;
            const auto token = made.value.token();
            // The class has no fields and no base: its one construction stage
            // completes at once, with no constructor to run.
            auto stage =
                heap_.beginObjectStage(token, kernel::ObjectClassId{in.type.object.index()});
            if (!objectStatus(f, in, stage.error) ||
                !objectStatus(f, in, heap_.beginObjectBody(stage.value)) ||
                !objectStatus(f, in, heap_.finishObjectStage(stage.value)))
                return Exit::Error;
            const auto id = heap_.objectId(token);
            if (!objectStatus(f, in, id.error)) return Exit::Error;
            if (f.processIdentity != 0) processBindings_[f.processIdentity].frame = nullptr;
            f.processIdentity = id.value;
            f.processObject = token;
            processBindings_[id.value].frame = &f;
            const auto value = detail::objectValue(heap_, in.type, token);
            if (!objectStatus(f, in, value.error)) return Exit::Error;
            temp(in.result) = value.value;
            return Exit::Ret;
        }
        ProcessBinding* binding = processBinding(f, in, value(ops[0]));
        if (binding == nullptr) return Exit::Error;
        Frame* target = binding->frame;
        switch (in.op) {
            case Op::ProcessStatus: {
                const std::int32_t status = binding->ended                       ? binding->status
                                            : target == &f                       ? 1
                                            : sched_.suspended(target->kernelId) ? 3
                                                                                 : 2;
                temp(in.result) = {static_cast<std::uint32_t>(status), 0};
                return Exit::Ret;
            }
            case Op::ProcessKill: {
                // The process and its descendants end before kill returns;
                // an ended one's descendants still end (10.6).
                if (target == nullptr) return Exit::Ret;
                if (!target->finished) {
                    sched_.kill(target->kernelId);
                    ended(*target, true);
                }
                disableFork(*target);
                return target == &f ? Exit::Killed : Exit::Ret;
            }
            case Op::ProcessSuspend:
            case Op::ProcessSuspendOther: {
                if (binding->ended || target == nullptr) return Exit::Ret;
                if (target == &f && in.op == Op::ProcessSuspendOther) {
                    designError(f, in,
                                "suspend of the process that runs, in a function or a procedure "
                                "that cannot wait (IEEE 1800-2023 9.7)");
                    return Exit::Error;
                }
                sched_.suspend(target->kernelId);
                return target == &f ? Exit::Waiting : Exit::Ret;
            }
            case Op::ProcessResume: {
                if (!binding->ended && target != nullptr) sched_.resume(target->kernelId);
                return Exit::Ret;
            }
            case Op::ProcessRandstate: {
                const auto state =
                    binding->ended || target == nullptr ? binding->rng.state : rngOf(*target).state;
                temp(in.result) = {strings_.intern(randstateText(state)), 0};
                return Exit::Ret;
            }
            case Op::ProcessRandstateSet: {
                if (binding->ended || target == nullptr) return Exit::Ret;
                const auto state = randstateValue(strings_.get(value(ops[1]).a));
                if (!state) {
                    warnOnce(in, "set_randstate of a string get_randstate did not give; the state "
                                 "is unchanged");
                    return Exit::Ret;
                }
                rngOf(*target).state = *state;
                return Exit::Ret;
            }
            case Op::ProcessSrandom: {
                if (binding->ended || target == nullptr) return Exit::Ret;
                rngOf(*target).state = value(ops[1]).a & UINT32_MAX;
                return Exit::Ret;
            }
            default: return Exit::Ret;
        }
    }

    /// disable.scope and disable.task: every activation of the block, or
    /// every call of the task, ends in every process. Each process drops
    /// the task calls made in it without their outputs, ends the children
    /// it made in it, drops its wait and goes on at the block's exit or
    /// after the task's call. Returns Ret when the running frame goes on
    /// after the instruction, Disabled when it goes on at f.unwind, Killed
    /// when it ended itself, or Error for a disable from a function of
    /// what is outside it. `any`: something ended.
    Exit disable(Frame& f, const sir::Instr& in, bool& any) {
        const bool task = in.op == Op::DisableTask;
        // The task's body, or the scope's number (#N).
        const BodyId taskBody = task ? bodyOf(in.operands[0].asSubroutine()) : BodyId{};
        const std::uint32_t scope = task ? 0 : in.operands[0].id;
        const bool inFunction =
            isSubBody(act_.body) && subOf(act_.body).kind == sir::SubroutineKind::Function;
        // A completed fork's children can still belong to the present
        // function, even after its scope.leave removed the active entry.
        const bool ownBlock =
            inFunction && !task &&
            std::any_of(bodyBlocks(act_.body).begin(), bodyBlocks(act_.body).end(),
                        [&](const auto& block) {
                            return std::any_of(block.instrs.begin(), block.instrs.end(),
                                               [&](const auto& instruction) {
                                                   return instruction.op == Op::ScopeEnter &&
                                                          instruction.operands[0].id == scope;
                                               });
                        });
        bool self = false;
        for (Frame& g : frames_) {
            if (g.released || g.kernelId == kernel::kNone) continue;
            const auto outer = kernel::disableActivity(
                !task && d_.processes[g.process.index()].outermostScope == scope, false, inFunction,
                ownBlock);
            if (outer == kernel::DisableActivity::Error) {
                designError(f, in, "disable in a function of a block or task outside the function");
                return Exit::Error;
            }
            if (outer == kernel::DisableActivity::Flush) {
                // The report queue may outlive the outermost scope and its process.
                if (!sched_.flushDeferredAssertions(g.kernelId)) return Exit::Stop;
            }
            const bool inherited =
                !task && std::find(g.enclosingScopes.begin(), g.enclosingScopes.end(), scope) !=
                             g.enclosingScopes.end();
            const auto activity = kernel::disableActivity(inherited, true, inFunction, ownBlock);
            if (activity == kernel::DisableActivity::Error) {
                designError(f, in, "disable in a function of a block or task outside the function");
                return Exit::Error;
            }
            if (activity == kernel::DisableActivity::EndTree) {
                any = true;
                if (!sched_.flushDeferredAssertions(g.kernelId)) return Exit::Stop;
                if (!g.finished) {
                    sched_.kill(g.kernelId);
                    ended(g, true);
                }
                disableFork(g);
                continue;
            }
            if (g.finished) continue;
            const auto plan = kernel::planDisable(task, scope, taskBody, sir::BlockId{sir::kNone},
                                                  &g == &f, g.scopes, g.calls, g.syncCalls);
            if (!plan) continue;
            const auto& to = plan->to;
            if (!kernel::mayUnwind(to, inFunction, &g == &f, f.calls.size(), f.syncCalls.size())) {
                designError(f, in, "disable in a function of a block or task outside the function");
                return Exit::Error;
            }
            if (to.calls == 0 && to.exit != sir::kNone && endsAt(bodyOfProcess(g.process), to.exit))
                g.endsByDisable = true;
            sched_.cancelWait(g.kernelId);
            any = true;
            std::optional<std::pair<VarsId, std::size_t>> storage;
            if (plan->scope) {
                const auto& a = g.scopes[plan->keep];
                storage = std::pair{a.varsId, a.activationDepth};
            }
            if (g.dpiReturn) cancelDpi(g, g.dpiReturn);
            if (task && to.calls < g.calls.size() && g.calls[to.calls].body == taskBody)
                g.dpiReturn = std::move(g.calls[to.calls].importer);
            if (threadRows_) [[unlikely]]
                endFrames(g, to.calls, to.sync, plan->keep);
            g.scopes.resize(plan->keep);
            killChildren(g, plan->children);
            if (storage) unwindValues(storage->first, storage->second);
            if (&g == &f) {
                f.unwind = to;
                self = true;
                continue;
            }
            while (g.calls.size() > to.calls) {
                cancelDpi(g, g.calls.back().importer);
                retire(g.calls.back().varsId);
                g.calls.pop_back();
            }
            if (to.exit != sir::kNone) resumeAt(g) = to.exit;
            g.forkState.cancelJoin();
            sched_.start(g.kernelId);
        }
        if (f.finished) return Exit::Killed;
        return self ? Exit::Disabled : Exit::Ret;
    }

    /// Stops the override processes of a level that hold nothing now.
    void dropIdle(kernel::Hold level) {
        for (Frame* o : overrides_) {
            if (o == nullptr || !o->holding || o->level != level) continue;
            if (sched_.holdsAny(level, o->kernelId)) continue;
            o->holding = false;
            sched_.cancelWait(o->kernelId);
        }
    }

    /// A value of a type's default (VALUE_SEMANTICS.md 1.4): x for
    /// four-state, 0 for the others.
    W4 defaultValue(sir::Type t) const {
        return !options_.approximateTwoState && sir::isFourState(t) ? kernel::allX(t.width)
                                                                    : W4{0, 0};
    }
    /// The default of type t in its chunks.
    void fillDefault(W4* p, sir::Type t) const {
        kernel::fillDefault({p, chunksOf(t)}, t.width,
                            !options_.approximateTwoState && sir::isFourState(t));
    }
    std::uint64_t sourceInitialBits() noexcept {
        return kernel::sourceInitialBits(options_.initValues, defaultInitRng_);
    }
    void fillSourceDefault(W4* p, sir::Type t) {
        kernel::fillSourceDefault({p, chunksOf(t)}, t.width, sir::isFourState(t),
                                  options_.approximateTwoState &&
                                          options_.initValues == InitValuesMode::X
                                      ? InitValuesMode::Zero
                                      : options_.initValues,
                                  defaultInitRng_);
    }
    static std::uint64_t freshHeapWord(void* frame) noexcept {
        return static_cast<Interpreter*>(frame)->sourceInitialBits();
    }

    /// call: runs a function, or a task that does not wait, to its ret.
    /// Inputs and inouts are copied in, outputs and inouts copied back to
    /// the caller's places like blocking assignments (SIR_SPEC.md 8, 4.9.7).
    Exit call(Frame& f, const sir::Instr& in, std::uint64_t& steps) {
        return call(f, in, steps, in.operands[0].asSubroutine());
    }
    /// The call of `callee` by `in`, whose operands from the second on are the
    /// arguments; the first names a virtual slot when `in` is an object.call.
    Exit call(Frame& f, const sir::Instr& in, std::uint64_t& steps, sir::SubroutineId callee) {
        const auto& ops = in.operands;
        const sir::Subroutine& s = d_.subroutine(callee);
        if (tooDeep(f, in)) return Exit::Error;
        const auto returned = returnedInputs_[callee.index()];
        if (returned && !threadRows_ && !sched_.inPostponed() && in.result != sir::kNone &&
            typeOf(ops[*returned + 1]) == s.returnType) {
            const auto count = s.blocks.front().instrs.size();
            if (kernel::stepsFit(steps, count, options_.maxSteps)) {
                steps += count;
                temp(in.result) = value(ops[*returned + 1]);
                return Exit::Ret;
            }
        }
        CollectionHold transport{*this};
        const Act caller = act_;
        const BodyId body = bodyOf(callee);
        std::vector<W4> vars = newVars(body);
        // The arguments are read in the caller before anything is written.
        const bool plain = plainInputs_[callee.index()];
        std::vector<std::vector<W4>> args;
        detail::EventTransfers inputPins{events_, heap_.memoryResource()};
        detail::ObjectTransfers objectInputs{heap_};
        if (plain) {
            // Into the frame at once: nothing is collected before it is a root.
            const Layout& l = layouts_[body.index()];
            for (std::size_t i = 0; i < s.params.size(); ++i)
                vars[l.wordOf(s.params[i].frameVar)] = value(ops[i + 1]);
        } else {
            args = readArgs(s, ops);
            if (!objectStatus(f, in, objectInputs.retainArguments(s.params, args)))
                return Exit::Error;
            if (!eventStatus(f, in,
                             inputPins.retainArguments(args, eventParameters_[body.index()])))
                return Exit::Error;
        }
        const VarsId activation = enroll(vars, body);
        CallCleanup cleanup{*this, f, caller, activation, callDepth_, f.syncCalls.size()};
        enter({body, caller.base + bodyTemps(caller.body), activation});
        ++callDepth_;
        f.syncCalls.push_back({body, f.forkState.births(), &in, act_.varsId});
        if (!plain)
            if (const auto bound = bindArgs(f, body, s, args, act_.varsId); bound != Exit::Ret)
                return bound;
        if (threadRows_) [[unlikely]]
            enterRoutine(f, body, act_.varsId, takeCall(in));
        inputPins.clear();
        objectInputs.clear();
        W4 ret{0, 0};
        kernel::ManagedEventPin returnPin;
        kernel::ObjectPin objectReturn;
        transport.release();
        const Exit e = runBody(f, sir::kEntryBlock, steps, ret,
                               s.returnType.kind == sir::TypeKind::Event ? &returnPin : nullptr,
                               sir::isClass(s.returnType) ? &objectReturn : nullptr);
        if (threadRows_ && e == Exit::Ret) [[unlikely]]
            if (!leaveRoutine(f)) return Exit::Stop;
        transport.acquire();
        std::vector<W4> wide;
        if (in.result != sir::kNone && chunksOf(in.type) > 1) wide = std::move(retWide_);
        std::vector<std::vector<W4>> outs;
        if (e == Exit::Ret && !plain) outs = readOuts(body, s, act_.varsId);
        act_ = caller;
        if (e == Exit::Ret && !plain &&
            !writeOuts(f, in, body, s, ops, outs, caller.varsId, caller.body))
            return Exit::Error;
        if (e == Exit::Waiting) {
            fail(d_.process(f.process),
                 "task " + s.name + " waited; tasks that wait are not supported by the VM yet");
            return Exit::Error;
        }
        if (e != Exit::Ret) return e;
        if (in.result != sir::kNone) {
            if (const std::uint32_t c = chunksOf(in.type); c > 1) {
                W4* r = &temp(in.result);
                for (std::uint32_t k = 0; k < c; ++k)
                    r[k] = k < wide.size() ? wide[k] : W4{0, 0};
            } else {
                temp(in.result) = ret;
            }
        }
        return Exit::Ret;
    }

    /// Run a function with values supplied by the scheduler or a foreign caller.
    /// Collect output formals before their activation is released.
    Exit callWith(Frame& f, const sir::Instr& site, sir::SubroutineId s,
                  const std::vector<std::vector<W4>>& args, std::uint64_t& steps,
                  W4* result = nullptr, std::vector<W4>* wideResult = nullptr,
                  FunctionEntry entry = FunctionEntry::Language,
                  std::vector<std::vector<W4>>* outputs = nullptr) {
        CollectionHold transport{*this};
        const sir::Subroutine& sub = d_.subroutine(s);
        if (entry == FunctionEntry::DpiExport) {
            if (tooDeep(f, site)) return Exit::Error;
        } else if (stack_.nearlyUsedUp()) {
            stackLimit(sub.instance, sub.loc);
            return Exit::Error;
        }
        const Act caller = act_;
        const BodyId body = bodyOf(s);
        detail::EventTransfers inputPins{events_, heap_.memoryResource()};
        detail::ObjectTransfers objectInputs{heap_};
        if (!objectStatus(f, site, objectInputs.retainArguments(sub.params, args)))
            return Exit::Error;
        if (!eventStatus(f, site, inputPins.retainArguments(args, eventParameters_[body.index()])))
            return Exit::Error;
        std::vector<W4> vars = newVars(body);
        const VarsId callee = enroll(vars, body);
        CallCleanup cleanup{*this, f, caller, callee, callDepth_, f.syncCalls.size()};
        enter({body, caller.base + bodyTemps(caller.body), callee});
        if (entry == FunctionEntry::NbaCallback) {
            // Logical depth belongs to this origin, not the triggering process.
            // Cleanup restores the outer interpreter entry's depth on every exit.
            callDepth_ = static_cast<std::uint32_t>(
                std::count_if(f.syncCalls.begin(), f.syncCalls.end(),
                              [](const auto& call) { return !call.internal; }));
        } else {
            ++callDepth_;
        }
        f.syncCalls.push_back({body, f.forkState.births(), nullptr, act_.varsId,
                               entry == FunctionEntry::NbaCallback});
        if (const auto bound = bindArgs(f, body, sub, args, act_.varsId); bound != Exit::Ret)
            return bound;
        if (threadRows_) [[unlikely]]
            enterRoutine(f, body, act_.varsId, nullptr);
        inputPins.clear();
        objectInputs.clear();
        W4 ret{0, 0};
        transport.release();
        kernel::ObjectPin objectReturn;
        const Exit e = runBody(f, sir::kEntryBlock, steps, ret, nullptr,
                               sir::isClass(sub.returnType) ? &objectReturn : nullptr);
        if (threadRows_ && e == Exit::Ret) [[unlikely]]
            if (!leaveRoutine(f)) return Exit::Stop;
        transport.acquire();
        if (e == Exit::Ret) {
            if (outputs) *outputs = readOuts(body, sub, act_.varsId);
            if (result != nullptr) *result = ret;
            if (wideResult != nullptr && chunksOf(sub.returnType) > 1)
                *wideResult = std::move(retWide_);
        }
        return e;
    }

    /// Passes the arguments of the block operand at ops[i] to its
    /// parameters and returns the block.
    sir::BlockId takeBranch(const std::vector<Operand>& ops, std::size_t i) {
        const Operand& target = ops[i];
        const auto& params = bodyBlocks(act_.body)[target.id].params;
        if (target.count != 0) {
            // Read every chunk of every argument before writing any
            // parameter; a parameter wider than 64 bits takes all of its
            // chunks (SIR_SPEC.md 5.1).
            std::uint32_t total = 0;
            for (std::uint32_t a = 0; a < target.count; ++a)
                total += chunksOf(params[a].type);
            W4 vals[16];
            std::vector<W4> many;
            W4* v = total <= 16 ? vals : (many.resize(total), many.data());
            std::uint32_t at = 0;
            for (std::uint32_t a = 0; a < target.count; ++a) {
                const std::uint32_t c = chunksOf(params[a].type);
                readOperand(ops[i + 1 + a], v + at, c);
                at += c;
            }
            at = 0;
            for (std::uint32_t a = 0; a < target.count; ++a) {
                const std::uint32_t c = chunksOf(params[a].type);
                W4* p = &temp(params[a].temp);
                for (std::uint32_t k = 0; k < c; ++k)
                    p[k] = v[at + k];
                at += c;
            }
        }
        return target.asBlock();
    }

    bool initializeStrengthNetwork() {
        if (d_.strengthNodes.empty()) return true;
        std::vector<std::vector<kernel::StrengthRange>> initial(d_.slots.size());
        std::vector<kernel::StrengthNodeSpec> nodes;
        nodes.reserve(d_.strengthNodes.size());
        for (const auto& node : d_.strengthNodes) {
            const auto& at = node.target;
            auto& values = initial[at.slot.index()];
            const auto& slot = d_.slot(at.slot);
            if (values.empty())
                values.resize(std::size_t{slot.type.width} * sir::elementCount(slot));
            const kernel::StrengthRange range{node.initial.lo, node.initial.hi};
            values[std::size_t{at.firstElem} * slot.type.width + at.lsb] = range;
            // This is initial storage construction, before any process runs or
            // metadata registration: no observable write or notification.
            const auto resolved = kernel::strengthValue(range);
            const auto value = options_.approximateTwoState ? kernel::to2(resolved) : resolved;
            auto* words = store_.element(kernelSlot(at.slot), at.firstElem);
            kernel::writeField(words, 2, at.lsb, 1, value.a);
            kernel::writeField(words + 1, 2, at.lsb, 1, value.b);
            const auto kind = netKindOf(sir::kindName(node.kind));
            if (!kind) {
                sched_.fail("invalid strength net kind");
                return false;
            }
            // P6 M5: a trireg node takes its net's charge and decay time.
            nodes.push_back({{kernelSlot(at.slot), at.firstElem, at.lsb, 1},
                             *kind,
                             node.component,
                             slot.charge,
                             slot.decay});
        }
        for (std::uint32_t i = 0; i < initial.size(); ++i) {
            if (initial[i].empty()) continue;
            const auto error = sched_.enableStrengths(kernelSlot(sir::SlotId{i}), initial[i]);
            if (error != kernel::StrengthError::None) {
                if (error == kernel::StrengthError::ResourceLimit)
                    sched_.resourceLimit();
                else
                    sched_.fail("invalid initial net strengths");
                return false;
            }
        }
        std::vector<kernel::StrengthOriginSpec> origins;
        origins.reserve(d_.strengthOrigins.size());
        for (const auto& origin : d_.strengthOrigins)
            origins.push_back({origin.node, {origin.initial.lo, origin.initial.hi}});
        std::vector<kernel::StrengthEdgeSpec> edges;
        edges.reserve(d_.strengthEdges.size());
        for (const auto& edge : d_.strengthEdges) {
            auto transfer = kernel::StrengthTransfer::Nonresistive;
            if (edge.kind == sir::StrengthEdgeKind::Identity)
                transfer = kernel::StrengthTransfer::Identity;
            else if (sir::resistiveStrengthEdge(edge.kind))
                transfer = kernel::StrengthTransfer::Resistive;
            edges.push_back({edge.first, edge.second, transfer,
                             sir::conditionalStrengthEdge(edge.kind)
                                 ? kernel::StrengthConduction::Off
                                 : kernel::StrengthConduction::On});
        }
        auto error = sched_.configureStrengthDrivers(nodes, origins, edges);
        if (error == kernel::StrengthError::None &&
            (!d_.modulePaths.empty() || !d_.loadPoints.empty())) {
            std::vector<kernel::ModulePathSpec> paths;
            paths.reserve(d_.modulePaths.size());
            // A terminal as written: its declaration and the bits it names.
            std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t>
                terminals;
            const auto terminal = [&](sir::SlotId declaration, const sir::SlotRange& at) {
                if (declaration == sir::kNone) return kernel::kNoModulePathCondition;
                return terminals
                    .try_emplace({declaration.index(), at.lsb, at.width},
                                 static_cast<std::uint32_t>(terminals.size()))
                    .first->second;
            };
            for (const auto& path : d_.modulePaths) {
                const auto edge = path.edge == sir::Edge::Pos    ? kernel::ModulePathEdge::Pos
                                  : path.edge == sir::Edge::Neg  ? kernel::ModulePathEdge::Neg
                                  : path.edge == sir::Edge::Both ? kernel::ModulePathEdge::Both
                                                                 : kernel::ModulePathEdge::Any;
                kernel::ModulePathSpec spec{{}, 0, edge, path.delays};
                spec.enable = path.enable == sir::ModulePathEnable::Condition
                                  ? kernel::ModulePathEnable::Condition
                              : path.enable == sir::ModulePathEnable::IfNone
                                  ? kernel::ModulePathEnable::IfNone
                                  : kernel::ModulePathEnable::Always;
                spec.condition = path.condition.index();
                spec.group = path.group;
                spec.sourceIdentity = terminal(path.sourceDeclaration, path.source);
                spec.destinationIdentity = terminal(path.destinationDeclaration, path.destination);
                spec.pulseLimits = path.pulseLimits == sir::ModulePathPulseLimits::Ticks
                                       ? kernel::ModulePathPulseLimits::Ticks
                                       : kernel::ModulePathPulseLimits::Percent;
                spec.pulseReject = path.pulseReject;
                spec.pulseError = path.pulseError;
                spec.onDetect = path.onDetect;
                spec.showCancelled = path.showCancelled;
                for (const auto& bit : sir::modulePathBits(path)) {
                    spec.source = {kernelSlot(bit.source.slot), bit.source.firstElem,
                                   bit.source.lsb, 1};
                    spec.origin = bit.origin.index();
                    paths.push_back(spec);
                }
            }
            // P6 M6: a row for each load point after the paths, from the bit
            // of its net that it publishes, with no delay.
            const auto firstLoad = static_cast<std::uint32_t>(paths.size());
            for (const auto& point : d_.loadPoints) {
                const auto& bit = d_.interconnectNets[point.net].bit;
                kernel::ModulePathDelays none{};
                none.fill(0);
                kernel::ModulePathSpec spec{{kernelSlot(bit.slot), bit.firstElem, bit.lsb, 1},
                                            point.origin.index(),
                                            kernel::ModulePathEdge::Any,
                                            none};
                spec.pulseReject = point.pulseReject;
                spec.pulseError = point.pulseError;
                spec.onDetect = point.onDetect;
                spec.showCancelled = point.showCancelled;
                paths.push_back(spec);
            }
            error = sched_.configureModulePaths(
                paths, {&evalModulePath, this, static_cast<std::uint32_t>(d_.subroutines.size())});
            if (error == kernel::StrengthError::None && !d_.loadPoints.empty()) {
                // The node of each net bit, and each row's drivers.
                std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> nodeOf;
                for (std::uint32_t n = 0; n < d_.strengthNodes.size(); ++n)
                    if (const auto& at = d_.strengthNodes[n].target; at.firstElem == 0)
                        nodeOf.try_emplace({at.slot.index(), at.lsb}, n);
                std::vector<std::vector<std::uint32_t>> drivers(d_.loadPoints.size());
                std::vector<kernel::LoadPointSpec> points;
                points.reserve(d_.loadPoints.size());
                for (std::uint32_t i = 0; i < d_.loadPoints.size(); ++i) {
                    const auto& point = d_.loadPoints[i];
                    const auto& bit = d_.interconnectNets[point.net].bit;
                    for (const auto driver : point.drivers)
                        drivers[i].push_back(driver.index());
                    points.push_back({firstLoad + i,
                                      point.parent == sir::kNoLoadPoint ? kernel::kNoParentLoadPoint
                                                                        : point.parent,
                                      nodeOf.at({bit.slot.index(), bit.lsb}),
                                      point.source == sir::kWholeSource, drivers[i]});
                }
                if (!sched_.configureLoadPoints(points))
                    error = kernel::StrengthError::InvalidTarget;
            }
        }
        if (error == kernel::StrengthError::None && !d_.netDelays.empty()) {
            // One kernel row per bit: the relay's origins follow one another,
            // element by element.
            std::vector<kernel::NetDelaySpec> delays;
            // P6 M5: the trireg node of each bit that holds charge before
            // the delay.
            std::map<std::pair<std::uint32_t, std::uint64_t>, std::uint32_t> held;
            for (std::uint32_t n = 0; n < d_.strengthNodes.size(); ++n) {
                const auto& node = d_.strengthNodes[n];
                const auto& at = node.target;
                if (node.kind == sir::SlotKind::Trireg)
                    held[{at.slot.index(),
                          std::uint64_t{at.firstElem} * d_.slot(at.slot).type.width + at.lsb}] = n;
            }
            for (const auto& row : d_.netDelays)
                for (std::uint32_t bit = 0;
                     bit < sir::elementCount(d_.slot(row.net)) * d_.slot(row.net).type.width;
                     ++bit) {
                    const auto it = held.find({row.undelayed.index(), bit});
                    delays.push_back({row.origin.index() + bit, row.delays,
                                      it == held.end() ? std::nullopt : std::optional{it->second}});
                }
            error = sched_.configureNetDelays(delays);
        }
        if (error == kernel::StrengthError::None) error = sched_.startStrengthDrivers(false);
        if (error == kernel::StrengthError::None) return true;
        if (error == kernel::StrengthError::ResourceLimit)
            sched_.resourceLimit();
        else
            sched_.fail("invalid physical strength network");
        return false;
    }

    bool strengthInstruction(const sir::Instr& in, const InstrInfo& info) {
        const auto& ops = in.operands;
        const auto width = in.type.width;
        std::span<W4> out{&temp(in.result), chunksOf(in.type)};
        bool ok = false;
        if (in.op == Op::StrengthLoad) {
            const auto& shape = info.strengthLoad;
            const auto& target = ops[0];
            const auto element = shape.indices != 0
                                     ? elementOf(d_.slot(target.asSlot()).dims, ops, 1)
                                     : std::optional<std::uint32_t>{target.firstElem};
            const auto position =
                shape.position ? indexOf(ops[1 + shape.indices]) : std::optional<std::int64_t>{0};
            ok = strengths_.readSelectedPacked(
                     {kernelSlot(target.asSlot()), 0, target.lsb, target.width}, element, position,
                     width, out) == kernel::StrengthError::None;
            if (ok && element && *element < store_.layout(kernelSlot(target.asSlot())).elements &&
                position) {
                const auto part = kernel::inside(*position, width,
                                                 store_.layout(kernelSlot(target.asSlot())).width,
                                                 target.lsb, target.width);
                if (part)
                    ok = sched_.trackDisplayStrength(
                        {kernelSlot(target.asSlot()), *element, part->lo, part->n});
            }
        } else if (in.op == Op::StrengthMake) {
            const auto input = chunks(ops[0]);
            const auto side = ops.size() == 4 ? chunks(ops[3]) : std::vector<W4>{};
            ok =
                kernel::makeStrengthValue(out, width, input, static_cast<unsigned>(value(ops[1]).a),
                                          static_cast<unsigned>(value(ops[2]).a), side);
        } else if (in.op == Op::StrengthValue) {
            const auto input = chunks(ops[0]);
            ok = kernel::projectStrengthValue(out, width, input);
        } else {
            const auto input = chunks(ops[1]);
            ok = kernel::mosStrengthValue(out, width, info.mosKind, input, value(ops[2]),
                                          ops.size() == 4 ? value(ops[3]) : W4{});
        }
        if (!ok) sched_.fail("invalid complete strength value");
        return ok;
    }

    /// Runs one instruction that is not a terminator or a system call.
    /// resolve (SIR_SPEC.md 3.5): each driver is a value and its strengths
    /// for 1 and for 0 (VALUE_SEMANTICS.md 5.4).
    void resolve(const sir::Instr& in, const InstrInfo& info) {
        const auto& ops = in.operands;
        const unsigned w = in.type.width;
        if (const std::uint32_t c = chunksOf(in.type);
            c > 1 || (w > 32 && std::any_of(ops.begin() + 1, ops.end(), [&](const Operand& o) {
                          return typeOf(o).width > 64;
                      }))) {
            // Side halves can start between words. Extract each half at
            // the net's full width, not at the current chunk's width.
            std::vector<std::vector<W4>> values;
            std::vector<std::vector<W4>> sides;
            std::vector<std::pair<std::uint8_t, std::uint8_t>> strengths;
            for (std::size_t i = 1; i + 2 < ops.size();) {
                values.push_back(chunks(ops[i]));
                strengths.emplace_back(static_cast<std::uint8_t>(value(ops[i + 1]).a),
                                       static_cast<std::uint8_t>(value(ops[i + 2]).a));
                i += 3;
                sides.push_back(i < ops.size() && !sir::isFourState(typeOf(ops[i]))
                                    ? chunks(ops[i++])
                                    : std::vector<W4>{});
            }
            const auto sideWord = [](const std::vector<W4>& mask, std::uint32_t bit) {
                const auto word = bit / 64;
                const auto shift = bit % 64;
                std::uint64_t result = mask[word].a >> shift;
                if (shift != 0 && word + 1 < mask.size())
                    result |= mask[word + 1].a << (64 - shift);
                return result;
            };
            W4* r = &temp(in.result);
            for (std::uint32_t k = 0; k < c; ++k) {
                drivers_.clear();
                for (std::size_t d = 0; d < values.size(); ++d) {
                    kernel::StrengthDriver driver{values[d][k], strengths[d].first,
                                                  strengths[d].second};
                    if (!sides[d].empty()) {
                        driver.one = sideWord(sides[d], 64 * k);
                        driver.zero = sideWord(sides[d], w + 64 * k);
                    }
                    drivers_.push_back(driver);
                }
                r[k] = kernel::resolve4(info.netKind, drivers_.data(),
                                        static_cast<unsigned>(drivers_.size()),
                                        w - 64 * k < 64 ? w - 64 * k : 64);
            }
            return;
        }
        drivers_.clear();
        for (std::size_t i = 1; i + 2 < ops.size();) {
            kernel::StrengthDriver d{value(ops[i]), static_cast<std::uint8_t>(value(ops[i + 1]).a),
                                     static_cast<std::uint8_t>(value(ops[i + 2]).a)};
            i += 3;
            // A two-state operand after the strengths is the driver's side
            // slot: the sides it drives on the low w bits for 1, on the
            // next w for 0 (SIR_SPEC.md 3.5). Driver values are four-state.
            if (i < ops.size() && !sir::isFourState(typeOf(ops[i]))) {
                const std::uint64_t side = value(ops[i++]).a;
                d.one = side & kernel::mask(w);
                d.zero = w < 64 ? side >> w : 0;
            }
            drivers_.push_back(d);
        }
        temp(in.result) = kernel::resolve4(info.netKind, drivers_.data(),
                                           static_cast<unsigned>(drivers_.size()), w);
    }

    // --- Values wider than 64 bits (kernel/wide.h) ---

    /// Whether an instruction has an integral operand or result wider than
    /// 64 bits; those run in executeWide.
    bool isWide(BodyId body, const sir::Instr& in) const {
        if (chunksOf(in.type) > 1) return true;
        for (const Operand& o : in.operands) {
            if (o.kind != Operand::Kind::Temp && o.kind != Operand::Kind::Const &&
                o.kind != Operand::Kind::Frame && o.kind != Operand::Kind::Slot)
                continue;
            if (chunksOf(typeIn(body, o)) > 1) return true;
        }
        return false;
    }

    /// One chunk of an operand.
    W4 wordOf(const Operand& o, std::uint32_t word) const {
        return word == 0 && chunksOf(typeOf(o)) == 1 ? value(o) : chunks(o)[word];
    }
    /// The chunks of operand i, at its own width.
    std::vector<W4> chunks(const Operand& o) const {
        std::vector<W4> x(chunksOf(typeOf(o)));
        readOperand(o, x.data(), static_cast<std::uint32_t>(x.size()));
        return x;
    }

    /// The chunks of operand o resized to width w: extended by its own
    /// signedness, or truncated.
    std::vector<W4> chunksAt(const Operand& o, unsigned w) const {
        const sir::Type t = typeOf(o);
        const std::vector<W4> x = chunks(o);
        std::vector<W4> r(kernel::wide::chunks(w));
        kernel::wide::resize(r.data(), w, x.data(), t.width, sir::isSigned(t));
        return r;
    }

    /// Writes a result of the instruction's type; a two-state type has no
    /// x or z (VALUE_SEMANTICS.md 1.2).
    void setWide(const sir::Instr& in, const std::vector<W4>& r) {
        W4* p = &temp(in.result);
        const sir::Type rt = in.type;
        const std::uint32_t c = chunksOf(rt);
        if (sir::isIntegral(rt) && !sir::isFourState(rt))
            kernel::wide::to2(p, r.data(), rt.width);
        else
            for (std::uint32_t k = 0; k < c; ++k)
                p[k] = k < r.size() ? r[k] : W4{0, 0};
    }

    /// An index or position operand's value, read at its whole width, or
    /// nothing for x, z or a value that does not fit in 64 signed bits
    /// (VALUE_SEMANTICS.md 3.11). Every index the VM reads comes here.
    std::optional<std::int64_t> indexOf(const Operand& o) const {
        const sir::Type t = typeOf(o);
        if (chunksOf(t) == 1) return kernel::position4(value(o), t.width, sir::isSigned(t));
        const std::vector<W4> x = chunks(o);
        return kernel::wide::position(x.data(), t.width, sir::isSigned(t));
    }

    void selectWide(const sir::Instr& in, unsigned sourceWidth) {
        namespace kw = kernel::wide;
        if (options_.boundsCheck) checkBounds(in);
        const auto& source = in.operands[0];
        const auto& index = in.operands[1];
        const auto pos = in.op == Op::Partsel
                             ? std::optional{static_cast<std::int64_t>(value(index).a)}
                             : indexOf(index);
        auto* result = &temp(in.result);
        if (pos) {
            // The verifier requires SSA operands for selects. Both kinds
            // already use the kernel word layout, and bits permits overlap.
            const auto* words = source.kind == Operand::Kind::Temp ? &temp(source.asTemp())
                                                                   : &consts_[constOff_[source.id]];
            kw::bits(result, in.type.width, words, sourceWidth, *pos);
        } else {
            kw::allX(result, in.type.width);
        }
        if (!sir::isFourState(in.type)) kw::to2(result, result, in.type.width);
    }

    bool executeWide(Frame& f, const sir::Process& p, const sir::Instr& in, const InstrInfo& info,
                     std::uint64_t delay) {
        namespace kw = kernel::wide;
        const auto& ops = in.operands;
        const sir::Type rt = in.type;
        const unsigned w = rt.width;
        const auto t = [&](std::size_t i) { return i == 0 ? info.firstType : typeOf(ops[i]); };
        const auto get = [&](std::size_t i) { return chunks(ops[i]); };
        if (in.op == Op::Load) {
            const auto& source = ops.front();
            auto* value = &temp(in.result);
            readSlotWide(source.asSlot(), source.firstElem, source.lsb, source.width, value);
            if (sir::isIntegral(rt) && !sir::isFourState(rt))
                kernel::wide::to2(value, value, rt.width);
            return true;
        }
        if (in.op == Op::Bitsel || in.op == Op::Partsel || in.op == Op::IdxPartsel) {
            selectWide(in, info.firstType.width);
            return true;
        }
        std::vector<W4> r(chunksOf(rt));
        const auto set1 = [&](W4 x) { temp(in.result) = x; };
        const auto binary = [&](auto fn) {
            const std::vector<W4> x = get(0);
            const std::vector<W4> y = get(1);
            fn(r.data(), x.data(), y.data(), w);
            setWide(in, r);
        };
        const auto compare = [&](auto fn) {
            const unsigned ow = t(0).width;
            std::array<std::vector<W4>, 2> x{get(0), get(1)};
            for (std::size_t i = 0; i < x.size(); ++i)
                if (const auto* constant =
                        sir::seeksConstant(in.op, i) ? soughtConstant(ops[i]) : nullptr)
                    for (std::size_t k = 0; k < x[i].size(); ++k)
                        x[i][k] = constantChunk(*constant, k);
            set1(fn(x[0].data(), x[1].data(), ow));
        };
        switch (in.op) {
            case Op::Store: {
                const std::vector<W4> x = get(1);
                writeSlotWide(ops[0].asSlot(), ops[0].firstElem, ops[0].lsb, ops[0].width,
                              x.data());
                return true;
            }
            case Op::Nba:
            case Op::NbaDelay: {
                const std::vector<W4> x = get(1);
                const std::optional<std::uint64_t> delay =
                    in.op == Op::NbaDelay ? ticksOf(ops[2]) : std::optional<std::uint64_t>(0);
                if (!delay) {
                    designError(f, in, "the delay takes the time past the largest time");
                    return false;
                }
                nbaSlotWide(f, ops[0].asSlot(), ops[0].firstElem, ops[0].lsb, ops[0].width,
                            x.data(), *delay);
                return true;
            }
            case Op::Fload: {
                readFrame(ops[0].asFrame(), 0, r);
                setWide(in, r);
                return true;
            }
            case Op::Fstore: {
                const std::vector<W4> x = get(1);
                writeFrame(ops[0].asFrame(), 0, x);
                return true;
            }
            case Op::LoadElem: {
                if (options_.boundsCheck) checkBounds(in);
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::vector<sir::ArrayDim>& dims =
                    frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                          : d_.slot(ops[0].asSlot()).dims;
                const std::optional<std::uint32_t> e = elementOf(dims, ops, 1);
                if (!e) {
                    fillDefault(r.data(), rt);  // VALUE_SEMANTICS.md 3.11
                } else if (frame) {
                    readFrame(ops[0].asFrame(), *e, r);
                } else {
                    readSlotWide(ops[0].asSlot(), *e, 0, 0, r.data());
                }
                setWide(in, r);
                return true;
            }
            case Op::StoreElem:
            case Op::NbaElem:
            case Op::NbaElemDelay: {
                if (options_.boundsCheck) checkBounds(in);
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::vector<sir::ArrayDim>& dims =
                    frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                          : d_.slot(ops[0].asSlot()).dims;
                const std::optional<std::uint32_t> e = elementOf(dims, ops, 1);
                if (!e) return true;  // an invalid index writes nothing
                const std::vector<W4> x = get(dims.size() + 1);
                if (frame) {
                    writeFrame(ops[0].asFrame(), *e, x);
                } else if (in.op == Op::StoreElem) {
                    writeSlotWide(ops[0].asSlot(), *e, 0, 0, x.data());
                } else {
                    nbaSlotWide(f, ops[0].asSlot(), *e, 0, 0, x.data(), delay);
                }
                return true;
            }
            case Op::StoreBits:
            case Op::NbaBits:
            case Op::NbaBitsDelay: {
                if (options_.boundsCheck) checkBounds(in);
                // A part at a run-time position: only the bits inside the
                // element (VALUE_SEMANTICS.md 3.11).
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::vector<sir::ArrayDim>& dims =
                    frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                          : d_.slot(ops[0].asSlot()).dims;
                std::uint32_t e = 0;
                if (!dims.empty()) {
                    const std::optional<std::uint32_t> el = elementOf(dims, ops, 1);
                    if (!el) return true;
                    e = *el;
                }
                const std::size_t n = dims.size();
                const std::optional<std::int64_t> pos = indexOf(ops[n + 1]);
                if (!pos) return true;
                const sir::Type et = frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].type
                                           : d_.slot(ops[0].asSlot()).type;
                const unsigned vw = t(n + 2).width;
                const std::optional<kernel::Inside> at =
                    kernel::inside(*pos, vw, et.width, ops[0].lsb, ops[0].width);
                if (!at) return true;
                const std::vector<W4> x = get(n + 2);
                std::vector<W4> part(kw::chunks(at->n));
                kw::bits(part.data(), at->n, x.data(), vw, at->skip);
                if (frame) {
                    frameStatus(framePlace(ops[0].asFrame(), e).write(part, at->lo, at->n));
                } else if (in.op == Op::StoreBits) {
                    writeSlotWide(ops[0].asSlot(), e, at->lo, at->n, part.data());
                } else {
                    nbaSlotWide(f, ops[0].asSlot(), e, at->lo, at->n, part.data(), delay);
                }
                return true;
            }
            case Op::Add: binary(kw::add); return true;
            case Op::Sub: binary(kw::sub); return true;
            case Op::Mul: binary(kw::mul); return true;
            case Op::Div:
                binary([&](W4* o, const W4* x, const W4* y, unsigned ww) {
                    kw::div(o, x, y, ww, sir::isSigned(rt));
                });
                return true;
            case Op::Mod:
                binary([&](W4* o, const W4* x, const W4* y, unsigned ww) {
                    kw::mod(o, x, y, ww, sir::isSigned(rt));
                });
                return true;
            case Op::Pow: {
                const std::vector<W4> x = get(0);
                const std::vector<W4> y = get(1);
                kw::pow(r.data(), x.data(), w, sir::isSigned(t(0)), y.data(), t(1).width,
                        sir::isSigned(t(1)));
                setWide(in, r);
                return true;
            }
            case Op::Neg: {
                const std::vector<W4> x = get(0);
                kw::neg(r.data(), x.data(), w);
                setWide(in, r);
                return true;
            }
            case Op::And: binary(kw::bitAnd); return true;
            case Op::Or: binary(kw::bitOr); return true;
            case Op::Xor: binary(kw::bitXor); return true;
            case Op::Xnor: binary(kw::bitXnor); return true;
            case Op::Not: {
                const std::vector<W4> x = get(0);
                kw::bitNot(r.data(), x.data(), w);
                setWide(in, r);
                return true;
            }
            case Op::Lt:
                compare([&](const W4* x, const W4* y, unsigned ow) {
                    return kw::lt(x, y, ow, sir::isSigned(t(0)));
                });
                return true;
            case Op::Le:
                compare([&](const W4* x, const W4* y, unsigned ow) {
                    return kw::le(x, y, ow, sir::isSigned(t(0)));
                });
                return true;
            case Op::Gt:
                compare([&](const W4* x, const W4* y, unsigned ow) {
                    return kw::gt(x, y, ow, sir::isSigned(t(0)));
                });
                return true;
            case Op::Ge:
                compare([&](const W4* x, const W4* y, unsigned ow) {
                    return kw::ge(x, y, ow, sir::isSigned(t(0)));
                });
                return true;
            case Op::Eq: compare(kw::eq); return true;
            case Op::Ne: compare(kw::ne); return true;
            case Op::Ceq: compare(kw::ceq); return true;
            case Op::Cne: compare(kw::cne); return true;
            case Op::Weq: compare(kw::weq); return true;
            case Op::Wne: compare(kw::wne); return true;
            case Op::MatchMask: {
                const bool ignoreX = info.textFlag;  // casex
                compare([&](const W4* x, const W4* y, unsigned ow) {
                    return kw::caseMatch(x, y, ow, ignoreX);
                });
                return true;
            }
            case Op::Truth: {
                const std::vector<W4> x = get(0);
                set1(kw::truth(x.data(), t(0).width));
                return true;
            }
            case Op::Lnot: {
                const std::vector<W4> x = get(0);
                set1(kernel::lnot4(kw::truth(x.data(), t(0).width)));
                return true;
            }
            case Op::Land:
            case Op::Lor:
            case Op::Limp:
            case Op::Leqv: {
                // One operand is wide; the other may be narrow or a real,
                // whose truth is not that of its bits (VALUE_SEMANTICS.md 3.5).
                const auto truth = [&](std::size_t i) {
                    if (isRealType(t(i))) return truthOf(value(ops[i]), t(i));
                    const std::vector<W4> x = get(i);
                    return kw::truth(x.data(), t(i).width);
                };
                const W4 a = truth(0);
                const W4 b = truth(1);
                set1(logicalResult(in.op, a, b));
                return true;
            }
            case Op::Rand:
            case Op::Rnand:
            case Op::Ror:
            case Op::Rnor:
            case Op::Rxor:
            case Op::Rxnor: {
                const std::vector<W4> x = get(0);
                const unsigned xw = t(0).width;
                W4 v{0, 0};
                switch (in.op) {
                    case Op::Rand: v = kw::redAnd(x.data(), xw); break;
                    case Op::Rnand: v = kernel::negate1(kw::redAnd(x.data(), xw)); break;
                    case Op::Ror: v = kw::redOr(x.data(), xw); break;
                    case Op::Rnor: v = kernel::negate1(kw::redOr(x.data(), xw)); break;
                    case Op::Rxor: v = kw::redXor(x.data(), xw); break;
                    default: v = kernel::negate1(kw::redXor(x.data(), xw)); break;
                }
                set1(v);
                return true;
            }
            case Op::Shl:
            case Op::Shr:
            case Op::Ashr: {
                const std::vector<W4> x = get(0);
                const std::vector<W4> amount = get(1);
                if (in.op == Op::Shl)
                    kw::shl(r.data(), x.data(), w, amount.data(), t(1).width);
                else
                    kw::ashr(r.data(), x.data(), w, amount.data(), t(1).width,
                             in.op == Op::Ashr && sir::isSigned(rt));
                setWide(in, r);
                return true;
            }
            case Op::Select: {
                const std::vector<W4> x = get(1);
                const std::vector<W4> y = get(2);
                kw::select(r.data(), value(ops[0]), x.data(), y.data(), w);
                setWide(in, r);
                return true;
            }
            case Op::Concat: {
                // Most significant first (VALUE_SEMANTICS.md 7.1).
                unsigned at = w;
                for (std::size_t i = 0; i < ops.size(); ++i) {
                    const unsigned ow = t(i).width;
                    at -= ow;
                    const std::vector<W4> x = get(i);
                    kw::put(r.data(), at, x.data(), ow);
                }
                setWide(in, r);
                return true;
            }
            case Op::Repl: {
                const std::uint64_t n = value(ops[0]).a;
                const unsigned ow = t(1).width;
                const std::vector<W4> x = get(1);
                for (std::uint64_t i = 0; i < n; ++i)
                    kw::put(r.data(), static_cast<unsigned>(i * ow), x.data(), ow);
                setWide(in, r);
                return true;
            }
            case Op::Zext:
            case Op::Sext:
            case Op::Trunc:
            case Op::To2:
            case Op::To4: {
                const std::vector<W4> x = get(0);
                kw::resize(r.data(), w, x.data(), t(0).width, in.op == Op::Sext);
                if (in.op == Op::To2) kw::to2(r.data(), r.data(), w);
                if (chunksOf(rt) == 1)
                    set1(r[0]);
                else
                    setWide(in, r);
                return true;
            }
            case Op::Itor: {
                const std::vector<W4> x = get(0);
                if (rt.kind == sir::TypeKind::ShortReal)
                    temp(in.result) = {std::bit_cast<std::uint32_t>(kw::toShortReal(
                                           x.data(), t(0).width, sir::isSigned(t(0)))),
                                       0};
                else
                    temp(in.result) =
                        fromReal(kw::toReal(x.data(), t(0).width, sir::isSigned(t(0))), rt);
                return true;
            }
            case Op::Rtoi:
                kw::fromReal(r.data(), w, toReal(value(ops[0]), t(0)), sir::isFourState(rt));
                setWide(in, r);
                return true;
            default: break;
        }
        fail(p, std::string("instruction ") + sir::opName(in.op) +
                    " on values wider than 64 bits is not supported by the VM yet");
        return false;
    }

    /// Reads and writes through a ref of a value wider than 64 bits: a
    /// slot element, or the chunks of frame words a ref steps through.
    /// Returns false for a narrower value, which the caller handles.
    bool refWide(Frame& f, const sir::Process& p, const sir::Instr& in) {
        namespace kw = kernel::wide;
        const auto& ops = in.operands;
        const bool load = in.op == Op::LoadRef || in.op == Op::LoadRefElem;
        if (in.op == Op::LoadRef || in.op == Op::StoreRef || in.op == Op::NbaRef) {
            const sir::Type vt = load ? in.type : typeOf(ops.back());
            const std::uint32_t c = chunksOf(vt);
            if (c == 1) return false;
            const W4 r = value(ops[0]);
            const std::size_t n = ops.size() - (load ? 0 : 1);
            const std::uint64_t k = n == 2 ? value(ops[1]).a : 0;
            if (load) {
                W4* out = &temp(in.result);
                if (isFrameRef(r)) {
                    frameStatus(refPlace(r, k, vt.width).read({out, c}));
                } else {
                    readSlotWide(leafSlot(refSlot(r), static_cast<std::uint32_t>(k)), refElem(r), 0,
                                 0, out);
                }
                return true;
            }
            const std::vector<W4> x = chunks(ops.back());
            if (isFrameRef(r)) {
                if (in.op == Op::NbaRef) {
                    fail(p, "nonblocking assignment to an automatic variable through a ref");
                    return true;
                }
                frameStatus(refPlace(r, k, vt.width).write(x));
            } else if (in.op == Op::StoreRef) {
                writeSlotWide(leafSlot(refSlot(r), static_cast<std::uint32_t>(k)), refElem(r), 0, 0,
                              x.data());
            } else {
                nbaSlotWide(f, leafSlot(refSlot(r), static_cast<std::uint32_t>(k)), refElem(r), 0,
                            0, x.data());
            }
            return true;
        }
        const sir::FrameVar& fv = bodyFrame(act_.body)[ops[0].asFrame().index()];
        const std::uint32_t c = chunksOf(fv.target);
        if (c == 1) return false;
        const W4 r = frameVar(ops[0].asFrame());
        std::uint32_t e = 0;
        if (!fv.dims.empty()) {
            const std::optional<std::uint32_t> el = elementOf(fv.dims, ops, 1);
            if (!el) {
                // An invalid index reads the default and writes nothing
                // (VALUE_SEMANTICS.md 3.11).
                if (load) fillDefault(&temp(in.result), in.type);
                return true;
            }
            e = *el;
        }
        const std::size_t n = fv.dims.size();
        if (in.op == Op::LoadRefElem) {
            W4* out = &temp(in.result);
            if (isFrameRef(r)) {
                frameStatus(refPlace(r, std::uint64_t{e} * c, fv.target.width).read({out, c}));
            } else {
                readSlotWide(refSlot(r), refElem(r) + e, 0, 0, out);
            }
            return true;
        }
        if (in.op == Op::StoreRefElem) {
            const std::vector<W4> x = chunks(ops[n + 1]);
            if (isFrameRef(r)) {
                frameStatus(refPlace(r, std::uint64_t{e} * c, fv.target.width).write(x));
            } else {
                writeSlotWide(refSlot(r), refElem(r) + e, 0, 0, x.data());
            }
            return true;
        }
        // A part at a run-time position: only the bits inside the element
        // (VALUE_SEMANTICS.md 3.11).
        const std::optional<std::int64_t> pos = indexOf(ops[n + 1]);
        if (!pos) return true;
        const unsigned vw = typeOf(ops[n + 2]).width;
        const std::optional<kernel::Inside> at =
            kernel::inside(*pos, vw, fv.target.width, ops[0].lsb, ops[0].width);
        if (!at) return true;
        const std::vector<W4> x = chunks(ops[n + 2]);
        std::vector<W4> part(kw::chunks(at->n));
        kw::bits(part.data(), at->n, x.data(), vw, at->skip);
        if (isFrameRef(r))
            frameStatus(
                refPlace(r, std::uint64_t{e} * c, fv.target.width).write(part, at->lo, at->n));
        else
            writeSlotWide(refSlot(r), refElem(r) + e, at->lo, at->n, part.data());
        return true;
    }

    /// The instructions executeWide carries out.
    static bool wideHandles(Op op) {
        switch (op) {
            case Op::Add:
            case Op::And:
            case Op::Ashr:
            case Op::Bitsel:
            case Op::Ceq:
            case Op::Cne:
            case Op::Concat:
            case Op::Div:
            case Op::Eq:
            case Op::Fload:
            case Op::Fstore:
            case Op::Ge:
            case Op::Gt:
            case Op::IdxPartsel:
            case Op::Itor:
            case Op::Land:
            case Op::Le:
            case Op::Leqv:
            case Op::Limp:
            case Op::Lnot:
            case Op::Load:
            case Op::LoadElem:
            case Op::Lor:
            case Op::Lt:
            case Op::MatchMask:
            case Op::Mod:
            case Op::Mul:
            case Op::Nba:
            case Op::NbaBits:
            case Op::NbaBitsDelay:
            case Op::NbaDelay:
            case Op::NbaElem:
            case Op::NbaElemDelay:
            case Op::Ne:
            case Op::Neg:
            case Op::Not:
            case Op::Or:
            case Op::Partsel:
            case Op::Pow:
            case Op::Rand:
            case Op::Repl:
            case Op::Rnand:
            case Op::Rnor:
            case Op::Ror:
            case Op::Rtoi:
            case Op::Rxnor:
            case Op::Rxor:
            case Op::Select:
            case Op::Sext:
            case Op::Shl:
            case Op::Shr:
            case Op::Store:
            case Op::StoreBits:
            case Op::StoreElem:
            case Op::Sub:
            case Op::To2:
            case Op::To4:
            case Op::Trunc:
            case Op::Truth:
            case Op::Weq:
            case Op::Wne:
            case Op::Xnor:
            case Op::Xor:
            case Op::Zext: return true;
            default: return false;
        }
    }

    /// Decode the tier's operands for the existing index/bit-range checks.
    /// This observes the access; the ordinary instructions still perform
    /// it with the same defaults and clipping (VALUE_SEMANTICS.md 3.11).
    void checkBounds(const sir::Instr& in) {
        const auto& ops = in.operands;
        bool invalid = false;
        switch (in.op) {
            case Op::Bitsel:
            case Op::Partsel:
            case Op::IdxPartsel:
                invalid =
                    !kernel::fullyInside(indexOf(ops[1]), in.type.width, typeOf(ops[0]).width);
                break;
            case Op::LoadElem:
            case Op::StoreElem:
            case Op::NbaElem:
            case Op::NbaElemDelay:
            case Op::StoreBits:
            case Op::NbaBits:
            case Op::NbaBitsDelay:
            case Op::LoadRefElem:
            case Op::StoreRefElem:
            case Op::StoreRefBits: {
                const bool ref = in.op == Op::LoadRefElem || in.op == Op::StoreRefElem ||
                                 in.op == Op::StoreRefBits;
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const sir::FrameVar* fv =
                    frame ? &bodyFrame(act_.body)[ops[0].asFrame().index()] : nullptr;
                const std::vector<sir::ArrayDim>& dims =
                    frame ? fv->dims : d_.slot(ops[0].asSlot()).dims;
                invalid = !elementOf(dims, ops, 1);
                const bool bits = in.op == Op::StoreBits || in.op == Op::NbaBits ||
                                  in.op == Op::NbaBitsDelay || in.op == Op::StoreRefBits;
                if (!invalid && bits) {
                    const sir::Type type = ref     ? fv->target
                                           : frame ? fv->type
                                                   : d_.slot(ops[0].asSlot()).type;
                    invalid = !kernel::fullyInside(indexOf(ops[dims.size() + 1]),
                                                   typeOf(ops[dims.size() + 2]).width, type.width,
                                                   ops[0].lsb, ops[0].width);
                }
                break;
            }
            default: return;
        }
        if (invalid) invalidBounds(in);
    }

    void invalidBounds(const sir::Instr& in) {
        if (context_.requested()) return;
        if (diagnostics_.occurrence(kernel::SourceCheck::Bounds,
                                    {in.loc.file, in.loc.line, in.loc.column}))
            warnOnce(in, "index or packed selection is out of range or contains X/Z bits "
                         "(--bounds-check=warn)");
    }

    bool checkConditionX(Frame& f, const sir::Instr& in) {
        if (options_.condX == CondXMode::Off || context_.requested()) return true;
        const auto& ops = in.operands;
        const sir::Type type = typeOf(ops[1]);
        if (!sir::isFourState(type)) return true;
        if (!kernel::wide::hasUnknown(chunks(ops[1]).data(), type.width)) return true;
        const auto text = kernel::conditionDiagnostic(ops[0].text, options_.condX);
        if (options_.condX == CondXMode::Error) {
            designError(f, in, text);
            return false;
        }
        if (diagnostics_.occurrence(kernel::SourceCheck::Condition,
                                    {in.loc.file, in.loc.line, in.loc.column}))
            warnOnce(in, text);
        return true;
    }

    /// The types of the properties that an NBA may write: a container needs its
    /// own copy, and an event its own binding.
    static bool nbaPropertyType(sir::Type type) {
        return !sir::isContainer(type) && type.kind != sir::TypeKind::Event;
    }
    static kernel::NbaProperty propertyPayload(W4 ref, sir::Type type, std::span<const W4> data) {
        const auto width = sir::isIntegral(type)                   ? type.width
                           : type.kind == sir::TypeKind::ShortReal ? 32U
                                                                   : 64U;
        return {{{ref.a}, refLayout(ref)},
                refWord(ref),
                width,
                sir::isFourState(type),
                data,
                type.kind == sir::TypeKind::String || sir::isClass(type)};
    }

    // The existing reference instructions carry a selected element. The
    // scheduler owns the property and RHS, independent of this frame.
    bool issuePropertyNba(Frame& origin, const sir::Instr& in, W4 ref, sir::Type type,
                          std::uint32_t lsb, std::uint32_t width, std::vector<W4> data,
                          std::uint64_t delay) {
        if (readonlyRef(ref) || !nbaPropertyType(type)) {
            designError(origin, in, "NBA target must refer to a writable property");
            return false;
        }
        if (!ref.a) return true;
        if (!objectWords(origin, in, type, data, true)) return false;
        const kernel::NbaWrite write{
            {kernel::kNone, 0, lsb, width}, {}, {}, propertyPayload(ref, type, data)};
        const auto batch = sched_.captureNba(origin.kernelId, {&write, 1});
        const auto error = batch ? sched_.readyNba(batch.ticket, delay) : batch.error;
        if (error == kernel::NbaError::None) return true;
        if (batch) static_cast<void>(sched_.discardNba(batch.ticket));
        if (error == kernel::NbaError::ResourceLimit)
            sched_.resourceLimit();
        else if (batch && error == kernel::NbaError::InvalidValue)
            designError(origin, in, "the delay takes the time past the largest time");
        else
            designError(origin, in, "invalid NBA property target or value");
        return false;
    }

    bool executeDelayedRefNba(Frame& origin, const sir::Instr& in) try {
        const auto& ops = in.operands;
        const auto reference = value(ops[0]);
        const auto delay = ticksOf(ops.back());
        if (!delay) {
            designError(origin, in, "the delay takes the time past the largest time");
            return false;
        }
        if (isPropertyRef(reference) && ops.size() == 3)
            return issuePropertyNba(origin, in, reference, typeOf(ops[1]), 0, 0, chunks(ops[1]),
                                    *delay);
        if (isFrameRef(reference) || isHeapRef(reference) || readonlyRef(reference)) {
            designError(origin, in, "delayed NBA target must refer to a writable static variable");
            return false;
        }
        const auto leaf = ops.size() == 4 ? value(ops[1]).a : 0;
        const auto index = std::uint64_t{refSlot(reference).index()} + leaf;
        if (index >= d_.slots.size()) {
            designError(origin, in, "delayed NBA reference leaf is out of range");
            return false;
        }
        const auto slot = sir::SlotId{static_cast<std::uint32_t>(index)};
        const auto& target = d_.slot(slot);
        const auto valueAt = ops.size() - 2;
        const auto type = typeOf(ops[valueAt]);
        const bool compatible = sir::isIntegral(target.type) && sir::isIntegral(type)
                                    ? target.type.width == type.width &&
                                          sir::isFourState(target.type) == sir::isFourState(type)
                                    : sir::equivalentValueTypes(d_, target.type, type);
        if (target.kind != sir::SlotKind::Var || refElem(reference) >= sir::elementCount(target) ||
            !compatible) {
            designError(origin, in, "delayed NBA reference target differs from its value type");
            return false;
        }
        auto data = chunks(ops[valueAt]);
        if (sir::isContainer(type) && !nbaArray(origin, in, slot, refElem(reference), data[0]))
            return false;
        nbaSlotWide(origin, slot, refElem(reference), 0, 0, data.data(), *delay);
        return !sched_.ending();
    } catch (const std::bad_alloc&) {
        sched_.outOfMemory();
        return false;
    } catch (const std::length_error&) {
        sched_.outOfMemory();
        return false;
    }

    /// nba.ref.elem and nba.ref.bits, with or without a delay: an NBA to an
    /// element or bits of the static variable a ref names; without a delay
    /// it applies in this time slot (a delay of 0, SCHEDULER_SPEC.md 13).
    bool executeSelectedRefNba(Frame& origin, const sir::Instr& in) try {
        const auto& ops = in.operands;
        const bool delayed = in.op == Op::NbaRefElemDelay || in.op == Op::NbaRefBitsDelay;
        const std::string_view what = delayed ? "delayed NBA" : "NBA";
        const auto& formal = bodyFrame(act_.body)[ops[0].asFrame().index()];
        const auto reference = value(ops[0]);
        const bool property = isPropertyRef(reference) && formal.dims.empty();
        sir::SlotId slot{sir::kNone};
        std::uint32_t base = 0;
        if (!property) {
            if (isFrameRef(reference) || isHeapRef(reference) || readonlyRef(reference)) {
                designError(origin, in,
                            std::string(what) + " target must refer to a writable static variable");
                return false;
            }
            slot = refSlot(reference);
            if (slot.index() >= d_.slots.size()) {
                designError(origin, in, std::string(what) + " reference leaf is out of range");
                return false;
            }
            const auto& target = d_.slot(slot);
            const bool compatible =
                sir::isIntegral(target.type) && sir::isIntegral(formal.target)
                    ? target.type.width == formal.target.width &&
                          sir::isFourState(target.type) == sir::isFourState(formal.target)
                    : sir::equivalentValueTypes(d_, target.type, formal.target);
            base = refElem(reference);
            if (target.kind != sir::SlotKind::Var || base >= sir::elementCount(target) ||
                !compatible) {
                designError(origin, in,
                            std::string(what) + " reference target differs from its declared leaf");
                return false;
            }
            if (sir::elementCount(formal) > sir::elementCount(target) - base) {
                designError(origin, in,
                            std::string(what) + " reference array exceeds its static target");
                return false;
            }
        }
        const auto delay = delayed ? ticksOf(ops.back()) : std::optional<std::uint64_t>(0);
        if (!delay) {
            designError(origin, in, "the delay takes the time past the largest time");
            return false;
        }
        const auto selected = elementOf(formal.dims, ops, 1);
        if (!selected) {
            if (options_.boundsCheck) invalidBounds(in);
            return true;
        }
        const auto valueAt = ops.size() - (delayed ? 2 : 1);
        const auto type = typeOf(ops[valueAt]);
        if (sir::isContainer(type) && !prepareHeap(origin, in)) return false;
        auto data = chunks(ops[valueAt]);
        std::uint32_t lsb = 0, width = 0;
        if (in.op == Op::NbaRefBitsDelay || in.op == Op::NbaRefBits) {
            const auto position = indexOf(ops[formal.dims.size() + 1]);
            if (options_.boundsCheck &&
                !kernel::fullyInside(position, type.width, formal.target.width, ops[0].lsb,
                                     ops[0].width))
                invalidBounds(in);
            const auto inside = position
                                    ? kernel::inside(*position, type.width, formal.target.width,
                                                     ops[0].lsb, ops[0].width)
                                    : std::nullopt;
            if (!inside) return true;
            std::vector<W4> clipped(kernel::wide::chunks(inside->n));
            kernel::wide::bits(clipped.data(), inside->n, data.data(), type.width, inside->skip);
            data.swap(clipped);
            lsb = inside->lo;
            width = inside->n;
        }
        if (property)
            return issuePropertyNba(origin, in, reference, formal.target, lsb, width,
                                    std::move(data), *delay);
        if (sir::isContainer(type) && !nbaArray(origin, in, slot, base + *selected, data[0]))
            return false;
        nbaSlotWide(origin, slot, base + *selected, lsb, width, data.data(), *delay);
        return !sched_.ending();
    } catch (const std::bad_alloc&) {
        sched_.outOfMemory();
        return false;
    } catch (const std::length_error&) {
        sched_.outOfMemory();
        return false;
    }

    /// nba.str.char and nba.str.char.delay: an NBA to a character of a string
    /// variable, of an element of a string array, or of the static string a
    /// ref names. The target, the character's index and the byte are taken
    /// now; the kernel writes the byte into the string held when the update
    /// applies (SCHEDULER_SPEC.md 13).
    bool executeStringCharNba(Frame& origin, const sir::Instr& in) try {
        const auto& ops = in.operands;
        const bool delayed = in.op == Op::NbaStrCharDelay;
        const auto delay = delayed ? ticksOf(ops.back()) : std::optional<std::uint64_t>(0);
        if (!delay) {
            designError(origin, in, "the delay takes the time past the largest time");
            return false;
        }
        const std::size_t indexAt = ops.size() - (delayed ? 3 : 2);
        sir::SlotId slot{sir::kNone};
        std::uint32_t elem = 0;
        if (ops[0].kind == Operand::Kind::Slot) {
            slot = ops[0].asSlot();
            const auto& dims = d_.slot(slot).dims;
            if (!dims.empty()) {
                const auto selected = elementOf(dims, ops, 1);
                if (!selected) {  // an invalid index writes nothing
                    if (options_.boundsCheck) invalidBounds(in);
                    return true;
                }
                elem = *selected;
            }
        } else {
            const auto& formal = bodyFrame(act_.body)[ops[0].asFrame().index()];
            const auto reference = value(ops[0]);
            if (isFrameRef(reference) || isHeapRef(reference) || readonlyRef(reference)) {
                designError(origin, in, "NBA target must refer to a writable static variable");
                return false;
            }
            slot = refSlot(reference);
            if (slot.index() >= d_.slots.size() || d_.slot(slot).kind != sir::SlotKind::Var ||
                d_.slot(slot).type.kind != sir::TypeKind::String) {
                designError(origin, in, "NBA reference target differs from its declared leaf");
                return false;
            }
            const auto base = refElem(reference);
            const auto count = sir::elementCount(d_.slot(slot));
            if (base >= count || sir::elementCount(formal) > count - base) {
                designError(origin, in, "NBA reference array exceeds its static target");
                return false;
            }
            std::uint32_t selected = 0;
            if (!formal.dims.empty()) {
                const auto e = elementOf(formal.dims, ops, 1);
                if (!e) {
                    if (options_.boundsCheck) invalidBounds(in);
                    return true;
                }
                selected = *e;
            }
            elem = base + selected;
        }
        const W4 c = value(ops[indexAt + 1]);
        sched_.scheduleNbaStringChar(origin.kernelId, kernelSlot(slot), elem, indexOf(ops[indexAt]),
                                     static_cast<std::uint8_t>(c.a & ~c.b & 0xffU), *delay);
        return !sched_.ending();
    } catch (const std::bad_alloc&) {
        sched_.outOfMemory();
        return false;
    } catch (const std::length_error&) {
        sched_.outOfMemory();
        return false;
    }

    bool execute(Frame& f, const sir::Process& p, const sir::Instr& in, const InstrInfo& info) {
        // Debug and sanitizer builds check the cache against ordinary body
        // lookup, including instructions whose dispatch never needs t(0).
#ifndef NDEBUG
        if (!in.operands.empty() && info.firstType != typeOf(in.operands[0])) {
            sched_.fail("instruction operand type cache differs from its body");
            return false;
        }
#endif
        if (in.op == Op::CondX) return checkConditionX(f, in);
        // What an application asks for executes nothing of the design.
        if ((in.op == Op::CodeExpr || in.op == Op::CodeHit) && context_.requested()) return true;
        if (in.op == Op::CodeExpr) {
            const auto& args = in.operands;
            const auto index = static_cast<std::uint32_t>(value(args.front()).a);
            const auto words = std::span(expressionWords_).first((args.size() - 1 + 31) / 32);
            std::ranges::fill(words, 0);
            for (std::size_t i = 0; i < args.size() - 1; ++i) {
                const auto term = value(args[i + 1]);
                const std::uint64_t state = term.b ? 2 : term.a & 1;
                words[i / 32] |= state << (2 * (i % 32));
            }
            if (!context_.coverage().hitExpression(index, words)) {
                sched_.fail("invalid expression coverage probe");
                return false;
            }
            if (nativeCheck_) {
                nativeCheck_->codeHit(index, words);
                sched_.checkFusionHit(index, words);
            }
            return true;
        }
        if (in.op == Op::CodeHit) {
            const auto& args = in.operands;
            const auto hit = [&](const auto& operand) {
                const auto point = static_cast<std::uint32_t>(value(operand).a);
                context_.coverage().hitCode(point);
                if (nativeCheck_) {
                    nativeCheck_->codeHit(point);
                    sched_.checkFusionHit(point);
                }
            };
            if (args.size() == 1)
                hit(args[0]);
            else {
                const auto predicate = value(args[2]);
                if (predicate.b || predicate.a) hit(args[0]);
                if (predicate.b || !predicate.a) hit(args[1]);
            }
            return true;
        }
        const auto& ops = in.operands;
        const sir::Type rt = in.type;
        const unsigned w = rt.width;
        const auto v = [&](std::size_t i) { return value(ops[i]); };
        const auto sought = [&](std::size_t i) { return soughtValue(ops[i]); };
        const auto t = [&](std::size_t i) { return i == 0 ? info.firstType : typeOf(ops[i]); };
        const auto set = [&](W4 r) {
            // A two-state result has no x or z (VALUE_SEMANTICS.md 1.2).
            if (sir::isIntegral(rt) && !sir::isFourState(rt)) r = kernel::to2(r);
            temp(in.result) = r;
        };
        const auto publishHeap = [&](bool ok) {
            sched_.flushHeapChanges();
            if (sched_.heapMonitorLimited()) reportHeapMonitorLimit(instanceOf(p), in.loc);
            return ok && !sched_.ending();
        };
        if (!info.integralOnly) {
            // Verified string/reference NBA operands exclude integral-only routing.
            if (in.op == Op::NbaStrChar || in.op == Op::NbaStrCharDelay)
                return executeStringCharNba(f, in);
            if (in.op == Op::NbaRefDelay) return executeDelayedRefNba(f, in);
            if (in.op == Op::NbaRefElemDelay || in.op == Op::NbaRefBitsDelay ||
                in.op == Op::NbaRefElem || in.op == Op::NbaRefBits)
                return executeSelectedRefNba(f, in);
            const bool referenceWrite = in.op == Op::StoreRef || in.op == Op::NbaRef ||
                                        in.op == Op::StoreRefElem || in.op == Op::StoreRefBits;
            if ((referenceWrite && readonlyRef(value(ops[0]))) ||
                (info.containerMutation && readonlyRef(value(ops[1])))) {
                frameStatus(kernel::ActivationError::ReadOnly);
                return false;
            }
            if (in.op == Op::Select && sir::isClass(rt)) {
                const auto yes = detail::localObject(heap_, t(1), v(1));
                const auto no = detail::localObject(heap_, t(2), v(2));
                if (!objectStatus(f, in, yes.error) || !objectStatus(f, in, no.error)) return false;
                const auto selected = heap_.selectObject(v(0), yes.value, no.value);
                if (!objectStatus(f, in, selected.error)) return false;
                const auto result = detail::objectValue(heap_, rt, selected.value);
                if (!objectStatus(f, in, result.error)) return false;
                set(result.value);
                return true;
            }
            if (!ops.empty() && sir::isClass(t(0)) &&
                (in.op == Op::Eq || in.op == Op::Ne || in.op == Op::Ceq || in.op == Op::Cne ||
                 in.op == Op::Truth || in.op == Op::Lnot)) {
                const auto left = detail::localObject(heap_, t(0), v(0));
                if (!objectStatus(f, in, left.error)) return false;
                kernel::ObjectResult<bool> result;
                if (in.op == Op::Truth || in.op == Op::Lnot)
                    result = heap_.objectTruth(left.value);
                else {
                    const auto right = detail::localObject(heap_, t(1), v(1));
                    if (!objectStatus(f, in, right.error)) return false;
                    result = heap_.equalObjects(left.value, right.value);
                }
                if (!objectStatus(f, in, result.error)) return false;
                const bool inverse = in.op == Op::Ne || in.op == Op::Cne || in.op == Op::Lnot;
                set({result.value != inverse ? 1U : 0U, 0});
                return true;
            }
            if (in.op == Op::FormatPattern) return publishHeap(executePattern(f, p, in));
            if (info.containerOp) return publishHeap(executeContainer(f, in));
            if ((in.op == Op::LoadRef || in.op == Op::StoreRef || in.op == Op::NbaRef ||
                 in.op == Op::LoadRefElem || in.op == Op::StoreRefElem ||
                 in.op == Op::StoreRefBits) &&
                isHeapRef(value(ops[0])))
                return publishHeap(executeHeapRef(f, in));
        }
        const bool delayedTarget = in.op == Op::NbaElemDelay || in.op == Op::NbaBitsDelay;
        const std::optional<std::uint64_t> delay =
            delayedTarget ? ticksOf(ops.back()) : std::optional<std::uint64_t>(0);
        if (!delay) {
            designError(f, in, "the delay takes the time past the largest time");
            return false;
        }
        if (info.wide) return executeWide(f, p, in, info, *delay);
        if (!info.integralOnly) {
            if (!ops.empty() &&
                (rt.kind == sir::TypeKind::String || t(0).kind == sir::TypeKind::String)) {
                // Strings (VALUE_SEMANTICS.md 7.3, 7.6): handles of the
                // context's interned strings.
                const auto str = [&](std::size_t i) { return strings_.get(v(i).a); };
                const auto put = [&](std::string_view text) {
                    temp(in.result) = {strings_.intern(text), 0};
                };
                const auto cmp = [&](bool b) { temp(in.result) = {b ? 1U : 0U, 0}; };
                switch (in.op) {
                    case Op::Itos:
                        put(kernel::wide::toText(chunks(ops[0]).data(), t(0).width));
                        return true;
                    case Op::Stoi:
                        if (chunksOf(rt) > 1) {
                            std::vector<W4> r(chunksOf(rt));
                            kernel::wide::fromText(r.data(), w, str(0));
                            setWide(in, r);
                        } else {
                            W4 r{0, 0};
                            kernel::wide::fromText(&r, w, str(0));
                            set(r);
                        }
                        return true;
                    case Op::Concat: {
                        std::string text;
                        for (std::size_t i = 0; i < ops.size(); ++i)
                            text += str(i);
                        put(text);
                        return true;
                    }
                    case Op::Repl: {
                        // A negative, x or z count gives the empty string, with
                        // one warning per run (VALUE_SEMANTICS.md 7.3).
                        const std::optional<std::int64_t> n = indexOf(ops[0]);
                        if ((!n || *n < 0) && diagnostics_.firstReplication()) {
                            std::string line =
                                in.loc.file < d_.sources.size() ? d_.sources[in.loc.file] : "?";
                            line += ":" + std::to_string(in.loc.line) + ":" +
                                    std::to_string(in.loc.column);
                            line += ": warning: string replication count is negative, x or z; the "
                                    "result is "
                                    "the empty string";
                            output_.message(line);
                        }
                        put(kernel::replicateString(str(1), n));
                        return true;
                    }
                    case Op::Select: {
                        // An unknown condition with unequal strings gives the
                        // empty string (VALUE_SEMANTICS.md 3.9, table 7-1).
                        temp(in.result) = kernel::selectString(strings_, v(0), v(1), v(2));
                        return true;
                    }
                    case Op::Eq: cmp(str(0) == str(1)); return true;
                    case Op::Ne: cmp(str(0) != str(1)); return true;
                    case Op::Lt: cmp(str(0) < str(1)); return true;
                    case Op::Le: cmp(str(0) <= str(1)); return true;
                    case Op::Gt: cmp(str(0) > str(1)); return true;
                    case Op::Ge: cmp(str(0) >= str(1)); return true;
                    case Op::StrGet:
                        temp(in.result) = {kernel::stringByte(str(0), indexOf(ops[1])), 0};
                        return true;
                    default: break;  // loads, stores and moves copy the handle
                }
            }
            if (!ops.empty() && (isRealType(rt) || isRealType(t(0)))) {
                // Real operations (VALUE_SEMANTICS.md 7.5): real in double,
                // shortreal in float.
                const auto r = [&](std::size_t i) { return toReal(v(i), t(i)); };
                const bool single = rt.kind == sir::TypeKind::ShortReal;
                const auto put = [&](double d) {
                    temp(in.result) = fromReal(single ? static_cast<float>(d) : d, rt);
                };
                const auto cmp = [&](bool b) { temp(in.result) = {b ? 1U : 0U, 0}; };
                const bool fl = t(0).kind == sir::TypeKind::ShortReal;
                const auto a2 = [&](std::size_t i) {
                    return fl ? static_cast<double>(static_cast<float>(r(i))) : r(i);
                };
                switch (in.op) {
                    case Op::Add:
                        put(single ? double(float(r(0)) + float(r(1))) : r(0) + r(1));
                        return true;
                    case Op::Sub:
                        put(single ? double(float(r(0)) - float(r(1))) : r(0) - r(1));
                        return true;
                    case Op::Mul:
                        put(single ? double(float(r(0)) * float(r(1))) : r(0) * r(1));
                        return true;
                    case Op::Div:
                        put(single ? double(float(r(0)) / float(r(1))) : r(0) / r(1));
                        return true;
                    case Op::Pow: put(std::pow(r(0), r(1))); return true;
                    case Op::Neg: put(-r(0)); return true;
                    case Op::Lt: cmp(a2(0) < a2(1)); return true;
                    case Op::Le: cmp(a2(0) <= a2(1)); return true;
                    case Op::Gt: cmp(a2(0) > a2(1)); return true;
                    case Op::Ge: cmp(a2(0) >= a2(1)); return true;
                    case Op::Eq: cmp(a2(0) == a2(1)); return true;
                    case Op::Ne: cmp(a2(0) != a2(1)); return true;
                    case Op::Truth: temp(in.result) = truthOf(v(0), t(0)); return true;
                    case Op::Lnot:
                        temp(in.result) = kernel::lnot4(truthOf(v(0), t(0)));
                        return true;
                    case Op::Itor:
                        if (single)
                            temp(in.result) = {
                                std::bit_cast<std::uint32_t>(kernel::integerToFloating<float>(
                                    v(0), t(0).width, sir::isSigned(t(0)))),
                                0};
                        else
                            put(kernel::integerToFloating<double>(v(0), t(0).width,
                                                                  sir::isSigned(t(0))));
                        return true;
                    case Op::Rconv: put(r(0)); return true;
                    case Op::Rtoi: {
                        // VALUE_SEMANTICS.md 7.4, at any width.
                        W4 x{0, 0};
                        kernel::wide::fromReal(&x, w, r(0), sir::isFourState(rt));
                        set(x);
                        return true;
                    }
                    case Op::Select: {
                        // An unknown condition gives the value both sides share,
                        // or 0.0 (VALUE_SEMANTICS.md 3.9, table 7-1).
                        temp(in.result) = kernel::selectReal(v(0), v(1), v(2), single);
                        return true;
                    }
                    default: break;  // loads, stores and moves copy the bits as they are
                }
            }
            switch (in.op) {
                case Op::Land:
                case Op::Lor:
                case Op::Limp:
                case Op::Leqv:
                    if (isRealType(t(0)) || isRealType(t(1))) {
                        const W4 x = truthOf(v(0), t(0));
                        const W4 y = truthOf(v(1), t(1));
                        set(logicalResult(in.op, x, y));
                        return true;
                    }
                    break;
                default: break;
            }
        }
        switch (in.op) {
            case Op::Load: {
                const Operand& o = ops[0];
                set(readSlot(o.asSlot(), o.firstElem, o.lsb, o.width));
                return true;
            }
            case Op::Store:
            case Op::Nba: {
                const Operand& o = ops[0];
                W4 x = v(1);
                if (in.op == Op::Store)
                    writeSlot(o.asSlot(), o.firstElem, o.lsb, o.width, x);
                else if (keepsDefault(o.asSlot()) && !nbaArray(f, in, o.asSlot(), o.firstElem, x))
                    return false;
                else
                    nbaSlot(f, o.asSlot(), o.firstElem, o.lsb, o.width, x);
                return true;
            }
            case Op::NbaDelay: {
                // The update in the NBA region of the time slot `delay` ticks
                // ahead (SCHEDULER_SPEC.md 13); x or z ticks are 0 (9.4.1).
                const Operand& o = ops[0];
                const std::optional<std::uint64_t> d = ticksOf(ops[2]);
                if (!d) {
                    designError(f, in, "the delay takes the time past the largest time");
                    return false;
                }
                W4 x = v(1);
                if (keepsDefault(o.asSlot()) && !nbaArray(f, in, o.asSlot(), o.firstElem, x))
                    return false;
                nbaSlot(f, o.asSlot(), o.firstElem, o.lsb, o.width, x, *d);
                return true;
            }
            case Op::LoadElem: {
                if (options_.boundsCheck) checkBounds(in);
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::optional<std::uint32_t> e =
                    elementOf(frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                                    : d_.slot(ops[0].asSlot()).dims,
                              ops, 1);
                // An invalid index reads the element type's default
                // (VALUE_SEMANTICS.md 3.11).
                if (!e)
                    set(defaultValue(rt));
                else
                    set(frame ? frameElem(ops[0].asFrame(), *e)
                              : readSlot(ops[0].asSlot(), *e, 0, 0));
                return true;
            }
            case Op::StoreElem:
            case Op::NbaElem:
            case Op::NbaElemDelay: {
                if (options_.boundsCheck) checkBounds(in);
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::optional<std::uint32_t> e =
                    elementOf(frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                                    : d_.slot(ops[0].asSlot()).dims,
                              ops, 1);
                if (!e) return true;  // an invalid index writes nothing
                W4 x = v(ops.size() - (delayedTarget ? 2 : 1));
                if (frame)
                    writeFrame(ops[0].asFrame(), x, *e);
                else if (in.op == Op::StoreElem)
                    writeSlot(ops[0].asSlot(), *e, 0, 0, x);
                else if (keepsDefault(ops[0].asSlot()) && !nbaArray(f, in, ops[0].asSlot(), *e, x))
                    return false;
                else
                    nbaSlot(f, ops[0].asSlot(), *e, 0, 0, x, *delay);
                return true;
            }
            case Op::StoreBits:
            case Op::NbaBits:
            case Op::NbaBitsDelay: {
                if (options_.boundsCheck) checkBounds(in);
                const bool frame = ops[0].kind == Operand::Kind::Frame;
                const std::vector<sir::ArrayDim>& dims =
                    frame ? bodyFrame(act_.body)[ops[0].asFrame().index()].dims
                          : d_.slot(ops[0].asSlot()).dims;
                std::uint32_t e = 0;
                if (!dims.empty()) {
                    const std::optional<std::uint32_t> el = elementOf(dims, ops, 1);
                    if (!el) return true;
                    e = *el;
                }
                const std::size_t n = dims.size();
                if (frame) {
                    const W4 x = v(n + 2);
                    writeFrameBits(framePlace(ops[0].asFrame(), e),
                                   bodyFrame(act_.body)[ops[0].asFrame().index()].type.width,
                                   indexOf(ops[n + 1]), {&x, 1}, t(n + 2).width, ops[0].lsb,
                                   ops[0].width);
                    return true;
                }
                storeBits(f, ops[0].asSlot(), e, indexOf(ops[n + 1]), v(n + 2), t(n + 2).width,
                          in.op != Op::StoreBits, *delay, ops[0].lsb, ops[0].width);
                return true;
            }
            case Op::Udp:
            case Op::UdpSeq: {
                // A value of a UDP: 0, 1, or x for x and z.
                const auto code = [](W4 x) -> std::uint8_t {
                    return (x.b & 1U) != 0 ? kernel::kUdpX : static_cast<std::uint8_t>(x.a & 1U);
                };
                const kernel::UdpTable& table = udpTables_[ops[0].id];
                const unsigned n = table.inputs;
                constexpr unsigned inlineInputs = 32;
                std::uint8_t prev[inlineInputs];
                std::uint8_t cur[inlineInputs];
                std::uint8_t r = kernel::kUdpX;
                if (n > inlineInputs && in.op == Op::Udp) {
                    r = kernel::udpOutputRead(table, [&](unsigned i) { return code(v(1ULL + i)); });
                } else if (n > inlineInputs) {
                    r = kernel::udpStepRead(
                        table, code(v(1)), [&](unsigned i) { return code(v(2ULL + i)); },
                        [&](unsigned i) { return code(v(2ULL + n + i)); });
                } else if (in.op == Op::Udp) {
                    for (unsigned i = 0; i < n; ++i)
                        cur[i] = code(v(1 + i));
                    r = kernel::udpOutput(table, cur);
                } else {
                    for (unsigned i = 0; i < n; ++i) {
                        prev[i] = code(v(2 + i));
                        cur[i] = code(v(2 + n + i));
                    }
                    r = kernel::udpStep(table, code(v(1)), prev, cur);
                }
                set(r == kernel::kUdpX ? W4{1, 1} : W4{r, 0});
                return true;
            }
            case Op::RefMake: {
                const auto all = std::span(in.operands);
                const bool marked = all.back().kind == Operand::Kind::Text;
                const bool foreign = marked && all.back().text == "foreign";
                // An array that is a constant variable (SIR_SPEC.md 5.8).
                const auto give = [&](W4 r) {
                    if (marked && !foreign) r.b |= readonlyRefFlag;
                    set(r);
                };
                const auto ops = all.first(all.size() - (marked ? 1 : 0));
                const Operand& o = ops[0];
                const sir::Type target = o.kind == Operand::Kind::Slot
                                             ? d_.slot(o.asSlot()).type
                                             : bodyFrame(act_.body)[o.asFrame().index()].type;
                if (sir::isContainer(target) && !prepareHeap(f, in)) return false;
                if (o.kind == Operand::Kind::Slot) {
                    std::uint32_t e = 0;
                    if (ops.size() > 1) {
                        const std::optional<std::uint32_t> el =
                            elementOf(d_.slot(o.asSlot()).dims, ops, 1);
                        if (!el) {
                            set(foreign ? W4{0, UINT64_MAX} : missingElement(in, target));
                            return true;
                        }
                        e = *el;
                    }
                    give(typedRef(slotRef(o.asSlot(), e), target));
                    return true;
                }
                const sir::FrameVar& fv = bodyFrame(act_.body)[o.asFrame().index()];
                if (fv.type.kind == sir::TypeKind::Ref) {
                    // A ref argument passed on, or an element of the array
                    // it refers to.
                    W4 r = frameVar(o.asFrame());
                    if (ops.size() > 1) {
                        const std::optional<std::uint32_t> el = elementOf(fv.dims, ops, 1);
                        if (isHeapRef(r)) {
                            if (!selectCellElement(f, in, r, fv, el)) return false;
                            set(r);
                            return true;
                        }
                        if (!el) {
                            set(foreign ? W4{0, UINT64_MAX} : missingElement(in, fv.target));
                            return true;
                        }
                        if (isFrameRef(r)) {
                            const std::optional<W4> moved =
                                refStep(r, std::uint64_t{*el} * chunksOf(fv.target));
                            if (!moved) {
                                fail(p, "ref past the words of its frame");
                                return false;
                            }
                            r = *moved;
                        } else {
                            r.b += std::uint64_t{*el} << 1;
                        }
                    }
                    set(r);
                    return true;
                }
                // A ref steps through the words of a value's chunks; from
                // one leaf of a structure to the next one word at a time
                // (front keeps wider members out of those).
                if (fv.home != sir::FrameHome::Ordinary) {
                    auto* environment = environmentOf(act_.varsId);
                    if (environment == nullptr) {
                        frameStatus(kernel::ActivationError::InvalidBinding);
                        return false;
                    }
                    const auto origin = environment->origin(o.asFrame());
                    if (!origin) {
                        frameStatus(origin.error);
                        return false;
                    }
                    std::uint32_t element = 0;
                    if (!fv.dims.empty() && ops.size() > 1) {
                        const auto selected = elementOf(fv.dims, ops, 1);
                        if (!selected) {
                            set(foreign ? W4{0, UINT64_MAX} : missingElement(in, target));
                            return true;
                        }
                        element = *selected;
                    }
                    const auto declaringBody =
                        static_cast<std::size_t>(&origin.value.plan() - plans_.data());
                    const auto ref =
                        references_.make(referenceShapes_[declaringBody], origin.value, element,
                                         act_.varsId.index(), activationDepth(act_.varsId));
                    if (!ref) {
                        frameStatus(ref.error);
                        return false;
                    }
                    W4 result{ref.value, scopedRefFlag | 1};
                    if (origin.value.binding().readonly()) result.b |= readonlyRefFlag;
                    give(typedRef(result, target));
                    return true;
                }
                std::size_t at = layouts_[act_.body.index()].wordOf(o.asFrame());
                if (!fv.dims.empty()) {
                    if (ops.size() > 1) {
                        const std::optional<std::uint32_t> el = elementOf(fv.dims, ops, 1);
                        if (!el) {
                            set(foreign ? W4{0, UINT64_MAX} : missingElement(in, target));
                            return true;
                        }
                        at += std::size_t{*el} * chunksOf(fv.type);
                    }
                }
                const std::optional<W4> ref = frameRef(act_.varsId, at);
                if (!ref) {
                    fail(p, "ref past the words of its frame");
                    return false;
                }
                give(typedRef(*ref, target));
                return true;
            }
            case Op::LoadRef:
            case Op::StoreRef:
            case Op::NbaRef: {
                if (refWide(f, p, in)) return true;
                // The leaf of a structure: the next slots or frame words.
                const W4 r = v(0);
                const std::size_t n = ops.size() - (in.op == Op::LoadRef ? 0 : 1);
                const std::uint64_t k = n == 2 ? v(1).a : 0;
                if (in.op == Op::LoadRef) {
                    set(isFrameRef(r)
                            ? refWord(r, k)
                            : readSlot(leafSlot(refSlot(r), static_cast<std::uint32_t>(k)),
                                       refElem(r), 0, 0));
                    return true;
                }
                W4 x = v(ops.size() - 1);
                if (isFrameRef(r)) {
                    if (in.op == Op::NbaRef) {
                        fail(p, "nonblocking assignment to an automatic variable through a ref");
                        return false;
                    }
                    writeRefWord(r, k, x);
                } else if (in.op == Op::StoreRef) {
                    writeSlot(leafSlot(refSlot(r), static_cast<std::uint32_t>(k)), refElem(r), 0, 0,
                              x);
                } else {
                    const auto slot = leafSlot(refSlot(r), static_cast<std::uint32_t>(k));
                    if (keepsDefault(slot) && !nbaArray(f, in, slot, refElem(r), x)) return false;
                    nbaSlot(f, slot, refElem(r), 0, 0, x);
                }
                return true;
            }
            case Op::LoadRefElem:
            case Op::StoreRefElem:
            case Op::StoreRefBits: {
                if (options_.boundsCheck) checkBounds(in);
                if (refWide(f, p, in)) return true;
                const sir::FrameVar& fv = bodyFrame(act_.body)[ops[0].asFrame().index()];
                const W4 r = frameVar(ops[0].asFrame());
                std::uint32_t e = 0;
                if (!fv.dims.empty()) {
                    const std::optional<std::uint32_t> el = elementOf(fv.dims, ops, 1);
                    if (!el) {
                        // An invalid index reads the default and writes
                        // nothing (VALUE_SEMANTICS.md 3.11).
                        if (in.op == Op::LoadRefElem) set(defaultValue(rt));
                        return true;
                    }
                    e = *el;
                }
                const std::size_t n = fv.dims.size();
                if (in.op == Op::LoadRefElem) {
                    set(isFrameRef(r) ? refWord(r, e) : readSlot(refSlot(r), refElem(r) + e, 0, 0));
                } else if (in.op == Op::StoreRefElem) {
                    if (isFrameRef(r))
                        writeRefWord(r, e, v(n + 1));
                    else
                        writeSlot(refSlot(r), refElem(r) + e, 0, 0, v(n + 1));
                } else if (isFrameRef(r)) {
                    const W4 x = v(n + 2);
                    writeFrameBits(refPlace(r, e, fv.target.width), fv.target.width,
                                   indexOf(ops[n + 1]), {&x, 1}, t(n + 2).width, ops[0].lsb,
                                   ops[0].width);
                } else {
                    storeBits(f, refSlot(r), refElem(r) + e, indexOf(ops[n + 1]), v(n + 2),
                              t(n + 2).width, false, 0, ops[0].lsb, ops[0].width);
                }
                return true;
            }
            case Op::ReportCancel: return sched_.cancelDeferredAssertions(ops[0].id);
            case Op::ReportCall:
            case Op::ReportCallNamed: {
                // The kernel runs or drops it (SCHEDULER_SPEC.md 15.2).
                Deferred d;
                // An optional constant site follows the timing (SIR_SPEC.md 5.12).
                const bool hasSite = ops.size() > 1 && ops[1].kind == Operand::Kind::Const;
                const auto site =
                    hasSite ? static_cast<std::uint32_t>(value(ops[1]).a) : UINT32_MAX;
                const std::size_t callee = (in.op == Op::ReportCallNamed ? 2 : 1) + hasSite;
                d.subroutine = ops[callee].asSubroutine();
                d.site = &in;
                for (std::size_t i = callee + 1; i < ops.size(); ++i) {
                    std::vector<W4> a(chunksOf(t(i)));
                    readOperand(ops[i], a.data(), static_cast<std::uint32_t>(a.size()));
                    d.args.push_back(std::move(a));
                }
                std::uint32_t token = 0;
                if (!freeDeferred_.empty()) {
                    token = freeDeferred_.back();
                    freeDeferred_.pop_back();
                    deferred_[token] = std::move(d);
                } else {
                    token = static_cast<std::uint32_t>(deferred_.size());
                    deferred_.push_back(std::move(d));
                }
                ++f.reports;
                sched_.deferCall(f.kernelId, info.textFlag, &deferredCall, &f, token,
                                 in.op == Op::ReportCallNamed ? ops[callee - 1].id : kernel::kNone,
                                 site);
                return true;
            }
            case Op::ReportDefer: {
                queueViolation(f.kernelId, in);
                if (nativeCheck_)
                    nativeCheck_->violation(static_cast<std::uint32_t>(
                        std::ranges::find(violationSites_, &in) - violationSites_.begin()));
                return true;
            }
            case Op::Fload: set(frameVar(ops[0].asFrame())); return true;
            case Op::Fstore: writeFrame(ops[0].asFrame(), v(1)); return true;
            case Op::Add: set(kernel::add4(v(0), v(1), w)); return true;
            case Op::Sub: set(kernel::sub4(v(0), v(1), w)); return true;
            case Op::Mul: set(kernel::mul4(v(0), v(1), w)); return true;
            case Op::Div: set(kernel::div4(v(0), v(1), w, sir::isSigned(rt))); return true;
            case Op::Mod: set(kernel::mod4(v(0), v(1), w, sir::isSigned(rt))); return true;
            case Op::Pow:
                set(kernel::pow4(v(0), v(1), w, sir::isSigned(rt), t(1).width,
                                 sir::isSigned(t(1))));
                return true;
            case Op::Neg: set(kernel::neg4(v(0), w)); return true;
            case Op::Lt: set(kernel::lt4(v(0), v(1), t(0).width, sir::isSigned(t(0)))); return true;
            case Op::Le: set(kernel::le4(v(0), v(1), t(0).width, sir::isSigned(t(0)))); return true;
            case Op::Gt: set(kernel::gt4(v(0), v(1), t(0).width, sir::isSigned(t(0)))); return true;
            case Op::Ge: set(kernel::ge4(v(0), v(1), t(0).width, sir::isSigned(t(0)))); return true;
            case Op::Eq: set(kernel::eq4(v(0), v(1))); return true;
            case Op::Ne: set(kernel::ne4(v(0), v(1))); return true;
            case Op::Ceq: set(kernel::ceq4(sought(0), sought(1))); return true;
            case Op::Cne: set(kernel::cne4(sought(0), sought(1))); return true;
            case Op::Weq: set(kernel::weq4(v(0), sought(1))); return true;
            case Op::Wne: set(kernel::wne4(v(0), sought(1))); return true;
            case Op::MatchMask:
                set(kernel::caseMatch4(v(0), sought(1), info.textFlag));  // casex
                return true;
            case Op::Lnot: set(kernel::lnot4(v(0))); return true;
            case Op::Truth: set(kernel::truth4(v(0))); return true;
            case Op::Land:
            case Op::Lor:
            case Op::Limp:
            case Op::Leqv: set(logicalResult(in.op, v(0), v(1))); return true;
            case Op::And: set(kernel::and4(v(0), v(1))); return true;
            case Op::Or: set(kernel::or4(v(0), v(1))); return true;
            case Op::Xor: set(kernel::xor4(v(0), v(1))); return true;
            case Op::Xnor: set(kernel::xnor4(v(0), v(1), w)); return true;
            case Op::Not: set(kernel::not4(v(0), w)); return true;
            case Op::Rand: set(kernel::redAnd4(v(0), t(0).width)); return true;
            case Op::Rnand: set(kernel::redNand4(v(0), t(0).width)); return true;
            case Op::Ror: set(kernel::redOr4(v(0))); return true;
            case Op::Rnor: set(kernel::redNor4(v(0))); return true;
            case Op::Rxor: set(kernel::redXor4(v(0))); return true;
            case Op::Rxnor: set(kernel::redXnor4(v(0))); return true;
            case Op::Shl: set(kernel::shl4(v(0), v(1), w)); return true;
            case Op::Shr: set(kernel::shr4(v(0), v(1), w)); return true;
            case Op::Ashr: set(kernel::ashr4(v(0), v(1), w, sir::isSigned(rt))); return true;
            case Op::Select: set(kernel::select4(v(0), v(1), v(2), w)); return true;
            // Selects, concatenation and replication (VALUE_SEMANTICS.md
            // 3.11, 7.1, 7.2); X for no position, which to2 makes 0 for a
            // two-state result.
            case Op::Bitsel: {
                if (options_.boundsCheck) checkBounds(in);
                const std::optional<std::int64_t> pos = indexOf(ops[1]);
                set(pos ? kernel::bits4(v(0), t(0).width, *pos, 1) : kernel::kW4X);
                return true;
            }
            case Op::Partsel:
                if (options_.boundsCheck) checkBounds(in);
                set(kernel::bits4(v(0), t(0).width, static_cast<std::int64_t>(v(1).a), w));
                return true;
            case Op::IdxPartsel: {
                if (options_.boundsCheck) checkBounds(in);
                const std::optional<std::int64_t> pos = indexOf(ops[1]);
                set(pos ? kernel::bits4(v(0), t(0).width, *pos, w) : kernel::allX(w));
                return true;
            }
            case Op::Concat: {
                W4 r{0, 0};
                for (std::size_t i = 0; i < ops.size(); ++i)
                    r = kernel::concat4(r, v(i), t(i).width);
                set(r);
                return true;
            }
            case Op::Repl: set(kernel::repl4(v(1), t(1).width, v(0).a)); return true;
            case Op::Zext:
            case Op::To2:
            case Op::To4: set(v(0)); return true;
            case Op::Sext: set(kernel::sext4(v(0), t(0).width, w)); return true;
            case Op::Trunc: set(kernel::trunc4(v(0), w)); return true;
            default: break;
        }
        fail(p,
             std::string("instruction ") + sir::opName(in.op) + " is not supported by the VM yet");
        return false;
    }

    /// The format of a scan: constant text or a value evaluated by front.
    /// Unknown integral bits give EOF without reading (SYSTEM_TASKS.md 6.3).
    std::optional<std::string> scanFormat(const Operand& o) const {
        if (o.kind == Operand::Kind::Text) return o.text;
        const sir::Type type = typeOf(o);
        if (type.kind == sir::TypeKind::String) return std::string(strings_.get(value(o).a));
        const std::vector<W4> words = chunks(o);
        return kernel::packedScanFormat(words.data(), type.width);
    }

    /// Maps the tier's output type to the shared format checker's type.
    kernel::ScanTarget scanTarget(sir::Type type) const {
        return sir::isIntegral(type)                ? kernel::ScanTarget::Integral
               : isRealType(type)                   ? kernel::ScanTarget::Real
               : type.kind == sir::TypeKind::String ? kernel::ScanTarget::String
                                                    : kernel::ScanTarget::Other;
    }

    /// The operands of a scan: what it reads, its format and its outputs, after
    /// the scope and the scale of the form that knows its caller.
    struct ScanOperands {
        const Operand& input;
        const Operand& format;
        std::span<const Operand> outputs;
        kernel::ScanCaller caller;
    };
    ScanOperands scanOperands(const sir::Instr& in, bool knowsCaller) const {
        const auto ops = std::span(in.operands).subspan(knowsCaller ? 3 : 1);
        kernel::ScanCaller caller;
        if (knowsCaller)
            caller = {.scope = in.operands[1].text,
                      .ticksPerUnit = value(in.operands[2]).a,
                      .precision = d_.timePrecision,
                      .timeFormat = &timeFormat_};
        return {ops[0], ops[1], ops.subspan(2), caller};
    }

    /// Resolves the tier's types for the shared scan-format checker.
    kernel::ScanPlan scanPlan(const ScanOperands& scan, std::string_view format) const {
        if (scan.format.kind == Operand::Kind::Text) return {std::string(format), {}, false};
        std::vector<kernel::ScanTarget> targets;
        for (const auto& output : scan.outputs)
            targets.push_back(scanTarget(typeOf(output)));
        return kernel::prepareScanFormat(format, targets);
    }

    /// Output widths supplied by SIR; the kernel decides transfer sizes.
    std::vector<std::uint32_t> scanWidths(const ScanOperands& scan) const {
        std::vector<std::uint32_t> widths;
        for (const auto& output : scan.outputs)
            widths.push_back(typeOf(output).width);
        return widths;
    }

    /// The values of a scan into its outputs, in order.
    void scanOutputs(const ScanOperands& scan) {
        for (std::size_t i = 0; i < scanValues_.size() && i < scan.outputs.size(); ++i)
            scanFrame(scanValues_[i], scan.outputs[i]);
    }

    void scanFrame(const kernel::ScanValue& value, const Operand& target) {
        const sir::Type t = typeOf(target);
        W4 narrow{};
        std::vector<W4> wide;
        const auto c = chunksOf(t);
        W4* out = c == 1 ? &narrow : (wide.resize(c), wide.data());
        if (t.kind == sir::TypeKind::String)
            *out = {strings_.internRead(value.text), 0};
        else if (isRealType(t))
            *out = fromReal(value.real, t);
        else
            kernel::assignScannedIntegral(out, t.width, sir::isFourState(t), value);
        writeFrame(target.asFrame(), 0, {out, c});
    }
    void writeFrameText(sir::FrameVarId target, sir::Type type, std::string_view text) {
        if (type.kind == sir::TypeKind::String) {
            writeFrame(target, {strings_.internRead(text), 0});
            return;
        }
        W4 narrow{};
        std::vector<W4> wide;
        const auto count = chunksOf(type);
        W4* value = count == 1 ? &narrow : (wide.resize(count), wide.data());
        kernel::wide::fromText(value, type.width, text);
        writeFrame(target, 0, {value, count});
    }
    kernel::EventValue eventValue(const sir::Operand& operand) const {
        return {operand.kind == Operand::Kind::Slot
                    ? readSlot(operand.asSlot(), operand.firstElem, 0, 0).a
                    : value(operand).a};
    }
    bool eventStatus(Frame& f, const sir::Instr& in, kernel::ManagedEventError status) {
        using E = kernel::ManagedEventError;
        if (status == E::None) return true;
        if (status == E::Null)
            designError(f, in, "wait on a null event");
        else if (status == E::ResourceLimit)
            limitAt(instanceOf(d_.process(f.process)), in.loc, "event resource limit");
        else
            fail(d_.process(f.process), "invalid typed event value or operation");
        return false;
    }

    void builtin(Frame& f, const sir::Instr& in, const InstrInfo& info) {
        const auto& ops = in.operands;
        const auto v = [&](std::size_t i) { return value(ops[i]); };
        const auto t = [&](std::size_t i) { return typeOf(ops[i]); };
        if (info.method == Method::Triggered) {
            const auto result = sched_.triggeredValue({v(1).a});
            if (eventStatus(f, in, result.error)) temp(in.result) = {result.value ? 1U : 0U, 0};
            return;
        }
        const std::string_view self = strings_.get(v(1).a);
        const sir::Type rt = in.type;
        const auto put = [&](std::string_view text) {
            temp(in.result) = {strings_.intern(text), 0};
        };
        const auto num = [&](std::uint64_t n) {
            W4 r{n & kernel::mask(rt.width), 0};
            temp(in.result) = r;
        };
        const auto index = [&](std::size_t i) { return indexOf(ops[i]); };
        if (!info.method) return;  // load stops a design with another method
        switch (*info.method) {
            case Method::Len: num(self.size()); return;
            case Method::Getc: num(kernel::stringByte(self, index(2))); return;
            case Method::Putc: {
                // Outside the string, or the character 0: no change (6.16.2).
                put(kernel::putChar(self, index(2),
                                    static_cast<std::uint8_t>(v(3).a & ~v(3).b & 0xffU)));
                return;
            }
            case Method::ToUpper:
            case Method::ToLower:
                put(kernel::stringCase(self, info.method == Method::ToUpper));
                return;
            case Method::Compare:
            case Method::ICompare:
                num(static_cast<std::uint64_t>(kernel::compareStrings(
                    self, strings_.get(v(2).a), info.method == Method::ICompare)));
                return;
            case Method::Substr: put(kernel::substring(self, index(2), index(3))); return;
            case Method::AtoI: num(kernel::stringToInteger(self, 10)); return;
            case Method::AtoHex: num(kernel::stringToInteger(self, 16)); return;
            case Method::AtoOct: num(kernel::stringToInteger(self, 8)); return;
            case Method::AtoBin: num(kernel::stringToInteger(self, 2)); return;
            case Method::AtoReal: {
                const auto number = kernel::stringToReal(self);
                if (!number) {
                    sched_.resourceLimit();
                    return;
                }
                temp(in.result) = fromReal(*number, rt);
                return;
            }
            case Method::ItoA:
            case Method::HexToA:
            case Method::OctToA:
            case Method::BinToA: {
                // Like $sformatf with %0d, %0h, %0o and %0b (6.16.11 to 6.16.14).
                const char conv = info.method == Method::ItoA     ? 'd'
                                  : info.method == Method::HexToA ? 'h'
                                  : info.method == Method::OctToA ? 'o'
                                                                  : 'b';
                const sir::Type at = t(2);
                const std::vector<std::uint64_t> words = formatWords(ops[2]);
                const kernel::IntValue iv{words.data(), at.width, sir::isFourState(at),
                                          sir::isSigned(at)};
                put(kernel::formatInt(iv, kernel::FormatSpec{conv, 0, {}}));
                return;
            }
            case Method::RealToA:  // like %g (VALUE_SEMANTICS.md 7.6)
                put(kernel::formatReal(toReal(v(2), t(2)), kernel::FormatSpec{}));
                return;
            case Method::Triggered: return;  // handled above
        }
    }

    /// Translate explicit SIR presentation layouts into borrowed kernel views.
    /// Values are captured by the instruction's typed operands, not AST names.
    bool executePattern(Frame& f, const sir::Process& p, const sir::Instr& in) {
        using Kind = sir::PatternLayout::Kind;
        using View = kernel::PatternValue;
        struct Node {
            explicit Node(std::pmr::memory_resource* memory)
                : children(memory), keys(memory), names(memory), enumerators(memory),
                  enumWords(memory), words(memory), raw(memory), name(memory) {}
            View view;
            std::pmr::vector<View> children, keys;
            std::pmr::vector<kernel::PatternName> names;
            std::pmr::vector<kernel::PatternEnumName> enumerators;
            std::pmr::vector<std::pmr::vector<std::uint64_t>> enumWords;
            std::pmr::vector<std::uint64_t> words;
            std::pmr::vector<W4> raw;
            std::pmr::string name;
        };
        // A container of records reads each record's leaves from its member
        // containers, one per leaf in leaf order (SIR_SPEC.md 5.9).
        struct Member {
            kernel::HeapTypeId heapType = kernel::kNone;
            kernel::ContainerToken token;
            sir::Type cell;
        };
        struct Row {
            const std::pmr::vector<Member>* members;
            std::int64_t index;
            std::size_t keyWords = 0;
            std::size_t leaf = 0;
        };
        /// The key of an associative entry: its single values in turn (5.8).
        struct Key {
            std::pmr::vector<W4> words;
            std::size_t next = 0;
        };
        struct Work {
            Node* node;
            sir::PatternId layout;
            std::size_t next = 0;
            bool opened = false;
            kernel::HeapTypeId heapType = kernel::kNone;
            kernel::ContainerToken token;
            const std::pmr::vector<Member>* members = nullptr;  ///< A container of records.
            Row* row = nullptr;  ///< A record, or a record inside one, of such a container.
            Key* key = nullptr;  ///< A structure or a fixed array inside such a key.
            std::size_t keyWords = 0;
            bool keyReady = false;
        };
        const auto readKey = [&](Key& key, const sir::Type type, std::pmr::vector<W4>& raw) {
            const std::size_t count = chunksOf(type);
            if (count > key.words.size() - key.next)
                return heapStatus(f, in, {kernel::HeapError::InvalidType});
            const auto first = key.words.begin() + static_cast<std::ptrdiff_t>(key.next);
            raw.assign(first, first + static_cast<std::ptrdiff_t>(count));
            key.next += count;
            return objectWords(f, in, type, raw, false);
        };
        const auto hasParts = [&](sir::PatternId id) {
            const auto kind = d_.patterns[id.index()].kind;
            return kind == Kind::Record || kind == Kind::Array;
        };
        // A leaf: the element of its member container at the row.
        const auto readColumn = [&](Row& row, std::pmr::vector<W4>& raw) {
            const auto& member = (*row.members)[row.leaf++];
            const auto type = member.cell;
            raw.resize(row.keyWords + chunksOf(type));
            if (!heapStatus(f, in, heap_.read(member.heapType, member.token, row.index, raw)))
                return false;
            raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(row.keyWords));
            return objectWords(f, in, type, raw, false);
        };
        // A tagged union shows the member that its tag names, or the tag
        // itself when it names none (SYSTEM_TASKS.md 3.9).
        const auto selectMember = [](Node& node, const sir::PatternLayout& layout) {
            const auto width = sir::patternTagWidth(layout);
            W4 tag{0, 0};
            if (layout.kind == Kind::Tagged)
                tag = node.raw.front();
            else if (width != 0)
                kernel::wide::bits(&tag, width, node.raw.data(), layout.value.width,
                                   layout.value.width - width);
            node.view.names = {};  // Only the member that the tag names is shown.
            if (tag.b != 0 || tag.a >= layout.members.size()) {
                node.view.children = {};
                node.words.assign({tag.a, tag.b});
                node.view.kind = View::Kind::Integral;
                node.view.integral = {node.words.data(), std::max(width, 1U), true, false};
                return;
            }
            const auto& member = layout.members[tag.a];
            node.view.kind = View::Kind::TaggedUnion;
            node.view.tag = {member.name, member.escaped};
            node.view.children =
                std::span(node.children).subspan(tag.a, member.layout == sir::kNone ? 0U : 1U);
        };
        try {
            auto* memory = heap_.memoryResource();
            std::pmr::deque<Node> nodes(memory);
            std::pmr::deque<std::pmr::vector<Member>> sources(memory);
            std::pmr::deque<Row> rows(memory);
            std::pmr::deque<Key> keys(memory);
            std::pmr::vector<Work> work(memory);
            nodes.emplace_back(memory);
            work.push_back({&nodes.back(), sir::PatternId{in.operands[0].id}});
            std::size_t input = 2;
            while (!work.empty()) {
                auto& at = work.back();
                Node& node = *at.node;
                const auto& layout = d_.patterns[at.layout.index()];
                const auto projection = sir::projectPattern(layout);
                if (!at.opened) {
                    at.opened = true;
                    const bool ofRecords =
                        layout.kind == Kind::Container && sir::patternOfColumns(d_, layout.element);
                    if (at.row != nullptr && (layout.kind == Kind::Tagged || ofRecords)) {
                        if (!readColumn(*at.row, node.raw)) return false;
                    } else if (projection.operand && node.raw.empty()) {
                        const auto data = chunks(in.operands[input++]);
                        node.raw.assign(data.begin(), data.end());
                    }
                    if (projection.fixedChildren > node.children.max_size()) throw std::bad_alloc{};
                    auto count = static_cast<std::size_t>(projection.fixedChildren);
                    switch (layout.kind) {
                        case Kind::Integral: node.view.kind = View::Kind::Integral; break;
                        case Kind::Real:
                            node.view.kind = View::Kind::Real;
                            node.view.real = toReal(node.raw.front(), layout.value);
                            break;
                        case Kind::String:
                            node.view.kind = View::Kind::String;
                            node.view.text = strings_.get(node.raw.front().a);
                            break;
                        case Kind::Enumeration: node.view.kind = View::Kind::Enumeration; break;
                        case Kind::Tagged:
                        case Kind::PackedTagged:  // Until its tag is looked at.
                        case Kind::PackedRecord:
                        case Kind::Record: node.view.kind = View::Kind::Record; break;
                        case Kind::PackedUnion:
                        case Kind::Union: node.view.kind = View::Kind::Union; break;
                        case Kind::Overlay: {
                            // The member's single values follow each other
                            // from bit 0 (SIR_SPEC.md 4.5); it takes them as
                            // a structure in a key takes its own.
                            node.view.kind = View::Kind::Union;
                            auto& key = keys.emplace_back(Key{std::pmr::vector<W4>(memory)});
                            std::uint32_t lsb = 0;
                            for (const auto part : sir::patternOverlaidParts(d_, layout)) {
                                const auto width = sir::overlaidWidth(part);
                                std::pmr::vector<W4> cell((width + 63) / 64, W4{}, memory);
                                kernel::wide::bits(cell.data(), width, node.raw.data(),
                                                   layout.value.width, lsb);
                                if (!sir::isFourState(part))
                                    kernel::wide::to2(cell.data(), cell.data(), width);
                                key.words.insert(key.words.end(), cell.begin(), cell.end());
                                lsb += width;
                            }
                            at.key = &key;
                            break;
                        }
                        case Kind::Array: node.view.kind = View::Kind::Array; break;
                        case Kind::TaggedUnion:
                            node.view.kind = View::Kind::TaggedUnion;
                            node.view.tag = {layout.tag, layout.tagEscaped};
                            break;
                        case Kind::Handle: {
                            // The object's class and its ordinal among the
                            // objects of that class (SYSTEM_TASKS.md 3.9).
                            node.view.kind = View::Kind::Handle;
                            if (layout.value.kind == sir::TypeKind::VirtualInterface) {
                                // A virtual interface: the interface and the
                                // instance's place among its instances.
                                const auto& iface = d_.interfaces[layout.value.detail.index()];
                                const auto identity = node.raw.front().a;
                                for (std::size_t i = 0; i < iface.instances.size(); ++i)
                                    if (std::uint64_t{iface.instances[i].index()} + 1 == identity) {
                                        node.name = iface.definition;
                                        node.view.ordinal = i + 1;
                                    }
                                node.view.text = node.name;
                                break;
                            }
                            const auto token =
                                detail::localObject(heap_, layout.value, node.raw.front());
                            if (!objectStatus(f, in, token.error)) return false;
                            if (token.value.bits != 0) {
                                const auto info = heap_.objectInfo(token.value);
                                if (!objectStatus(f, in, info.error)) return false;
                                node.name = d_.classes[info.value.dynamicClass.index()].name;
                                node.view.ordinal = info.value.ordinal;
                            }
                            node.view.text = node.name;
                            break;
                        }
                        case Kind::Container: {
                            node.view.kind = View::Kind::Array;
                            if (layout.value.kind == sir::TypeKind::Assoc) {
                                node.view.kind = View::Kind::Associative;
                                for (const auto part : d_.typeEntry(layout.value.detail).keyParts)
                                    at.keyWords += chunksOf(part);
                            }
                            if (!prepareHeap(f, in)) return false;
                            at.token = kernel::ContainerToken{node.raw.front().a};
                            const auto actual = valueHeapType(layout.value, at.token);
                            if (!heapStatus(f, in, actual.status)) return false;
                            at.heapType = actual.value;
                            if (ofRecords) {
                                // The other member containers follow the first, as
                                // operands or in the columns around this container.
                                auto& members = sources.emplace_back();
                                members.push_back({at.heapType, at.token,
                                                   d_.typeEntry(layout.value.detail).value});
                                const auto leaves = sir::patternColumns(d_, layout.element);
                                std::pmr::vector<W4> cell(memory);
                                for (std::size_t k = 1; k < leaves; ++k) {
                                    sir::Type column;
                                    if (at.row != nullptr) {
                                        column = (*at.row->members)[at.row->leaf].cell;
                                        if (!readColumn(*at.row, cell)) return false;
                                    } else {
                                        const auto& operand = in.operands[input++];
                                        column = typeOf(operand);
                                        cell.assign(1, chunks(operand).front());
                                    }
                                    const kernel::ContainerToken token{cell.front().a};
                                    const auto type = valueHeapType(column, token);
                                    if (!heapStatus(f, in, type.status)) return false;
                                    members.push_back(
                                        {type.value, token, d_.typeEntry(column.detail).value});
                                }
                                at.members = &members;
                            }
                            const auto size = heap_.size(at.heapType, at.token);
                            if (!heapStatus(f, in, size.status)) return false;
                            if (size.value > node.children.max_size() ||
                                size.value > static_cast<std::uint64_t>(
                                                 std::numeric_limits<std::int64_t>::max()))
                                throw std::bad_alloc{};
                            count = static_cast<std::size_t>(size.value);
                            break;
                        }
                    }
                    if (layout.kind == Kind::Integral || layout.kind == Kind::Enumeration) {
                        for (const auto& word : node.raw) {
                            node.words.push_back(sir::isFourState(layout.value) ? word.a
                                                                                : word.a & ~word.b);
                            if (sir::isFourState(layout.value)) node.words.push_back(word.b);
                        }
                        node.view.integral = {node.words.data(), layout.value.width,
                                              sir::isFourState(layout.value),
                                              sir::isSigned(layout.value)};
                    }
                    if (layout.kind == Kind::Enumeration) {
                        node.enumWords.resize(layout.enumerators.size());
                        node.enumerators.resize(layout.enumerators.size());
                        for (std::size_t i = 0; i < layout.enumerators.size(); ++i) {
                            const auto& item = layout.enumerators[i];
                            const auto& constant = d_.constant(item.value);
                            for (std::size_t j = 0; j < constant.aWords.size(); ++j) {
                                node.enumWords[i].push_back(constant.aWords[j]);
                                if (sir::isFourState(layout.value))
                                    node.enumWords[i].push_back(constant.bWords[j]);
                            }
                            node.enumerators[i] = {{node.enumWords[i].data(), layout.value.width,
                                                    sir::isFourState(layout.value),
                                                    sir::isSigned(layout.value)},
                                                   {item.name, item.escaped}};
                        }
                        node.view.enumerators = node.enumerators;
                    }
                    node.children.resize(count);
                    node.view.children = node.children;
                    if (node.view.kind == View::Kind::Associative) {
                        node.keys.resize(count);
                        node.view.keys = node.keys;
                    }
                    if (projection.members) {
                        for (std::size_t i = 0; i < count; ++i)
                            node.names.push_back(
                                {layout.members[i].name, layout.members[i].escaped});
                        node.view.names = node.names;
                    }
                }
                if (at.next == node.children.size()) {
                    if (layout.kind == Kind::Tagged || layout.kind == Kind::PackedTagged)
                        selectMember(node, layout);
                    const View completed = node.view;
                    work.pop_back();
                    if (!work.empty()) {
                        auto& parent = work.back();
                        if (parent.keyReady)
                            parent.node->keys[parent.next] = completed;
                        else
                            parent.node->children[parent.next - 1] = completed;
                    }
                    continue;
                }
                // The heap keeps each column in the same language key order.
                // Read the key from the first column before its record.
                if (at.keyWords && !at.keyReady) {
                    const auto& desc = d_.typeEntry(layout.value.detail);
                    auto& shown = nodes.emplace_back(memory);
                    auto& key = keys.emplace_back(Key{std::pmr::vector<W4>(memory)});
                    key.words.resize(at.keyWords + chunksOf(desc.value));
                    if (!heapStatus(f, in,
                                    heap_.read(at.heapType, at.token,
                                               static_cast<std::int64_t>(at.next), key.words)))
                        return false;
                    key.words.resize(at.keyWords);
                    at.keyReady = true;
                    const bool parts = hasParts(desc.keyLayout);
                    if (!parts && !readKey(key, desc.keyParts.front(), shown.raw)) return false;
                    Work next{&shown, desc.keyLayout};
                    if (parts) next.key = &key;
                    work.push_back(next);
                    continue;
                }
                at.keyReady = false;
                const auto index = at.next++;
                const auto childLayout =
                    projection.members ? layout.members[index].layout : layout.element;
                if (childLayout == sir::kNone) continue;  // A void member.
                nodes.emplace_back(memory);
                Node& child = nodes.back();
                if (at.key != nullptr) {
                    auto& key = *at.key;
                    const bool parts = hasParts(childLayout);
                    if (!parts && !readKey(key, d_.patterns[childLayout.index()].value, child.raw))
                        return false;
                    Work next{&child, childLayout};
                    if (parts) next.key = &key;
                    work.push_back(next);
                    continue;
                }
                Row* row = nullptr;
                if (at.members != nullptr) {
                    // The record at this index of a container of records.
                    rows.push_back({at.members, static_cast<std::int64_t>(index), at.keyWords});
                    row = &rows.back();
                } else if (at.row != nullptr && sir::patternOfColumns(d_, childLayout)) {
                    row = at.row;  // A record inside the record: the same row.
                } else if (at.row != nullptr) {
                    if (!readColumn(*at.row, child.raw)) return false;
                }
                if (row != nullptr || at.row != nullptr) {
                    work.push_back(
                        {&child, childLayout, 0, false, kernel::kNone, {}, nullptr, row});
                    continue;
                }
                // A fixed array inside a record column arrives as a single
                // cell. Its leftmost element occupies the high bits. An
                // ordinary array instead reads individual operands.
                const bool fixedRow = layout.kind == Kind::Array && !node.raw.empty();
                if (projection.packed || fixedRow) {
                    const auto type = sir::patternCellType(d_, childLayout);
                    child.raw.resize(chunksOf(type));
                    const auto width = fixedRow
                                           ? static_cast<std::uint32_t>(layout.count * type.width)
                                           : layout.value.width;
                    const auto lsb =
                        fixedRow
                            ? static_cast<std::uint32_t>((layout.count - index - 1) * type.width)
                            : layout.members[index].lsb;
                    kernel::wide::bits(child.raw.data(), type.width, node.raw.data(), width, lsb);
                    if (!sir::isFourState(type))
                        kernel::wide::to2(child.raw.data(), child.raw.data(), type.width);
                } else if (layout.kind == Kind::Container) {
                    const auto type = sir::patternCellType(d_, childLayout);
                    child.raw.resize(at.keyWords + chunksOf(type));
                    if (!heapStatus(f, in,
                                    heap_.read(at.heapType, at.token,
                                               static_cast<std::int64_t>(index), child.raw)))
                        return false;
                    child.raw.erase(child.raw.begin(),
                                    child.raw.begin() + static_cast<std::ptrdiff_t>(at.keyWords));
                    // A handle element is read in the heap's form.
                    if (!objectWords(f, in, type, child.raw, false)) return false;
                }
                work.push_back({&child, childLayout});
            }
            const auto result = kernel::formatPattern(nodes.front().view,
                                                      in.operands[1].text == "positional", memory);
            if (result.error == kernel::PatternError::ResourceLimit) throw std::bad_alloc{};
            if (!result || input != in.operands.size()) {
                fail(p, "invalid pattern formatting value");
                return false;
            }
            formattedResult(in, result.text);
            return true;
        } catch (const std::bad_alloc&) {
            limitAt(instanceOf(p), in.loc, "pattern formatting allocation limit reached");
        } catch (const std::length_error&) {
            limitAt(instanceOf(p), in.loc, "pattern formatting size limit reached");
        }
        return false;
    }

    /// An integral operand's words laid out like a slot element, as
    /// kernel::IntValue takes them: a and b words in turn when four-state.
    std::vector<std::uint64_t> formatWords(const Operand& o) const {
        const sir::Type t = typeOf(o);
        const bool four = sir::isFourState(t);
        std::vector<std::uint64_t> words;
        for (const W4& c : chunks(o)) {
            words.push_back(c.a);
            words.push_back(four ? c.b : 0);
        }
        if (!four) {
            // Two-state: the a words only.
            for (std::size_t k = 0; k * 2 < words.size(); ++k)
                words[k] = words[k * 2];
            words.resize((words.size() + 1) / 2);
        }
        return words;
    }

    /// An operand as a real: a real's value, an integral one converted
    /// (VALUE_SEMANTICS.md 1.5) at any width.
    double realOf(const Operand& o) const {
        const sir::Type t = typeOf(o);
        if (sir::isIntegral(t) && chunksOf(t) > 1)
            return kernel::wide::toReal(chunks(o).data(), t.width, sir::isSigned(t));
        return toReal(value(o), t);
    }

    std::string formatValue(const Operand& o, const kernel::FormatSpec& spec) const {
        // A name fills the %s that front writes for %m (SIR_SPEC.md 2).
        if (o.kind == Operand::Kind::Name) return o.text;
        const sir::Type t = typeOf(o);
        kernel::FormatValue captured;
        std::vector<std::uint64_t> words;
        if (t.kind == sir::TypeKind::String) {
            captured.kind = kernel::FormatValue::Kind::String;
            captured.text = strings_.get(value(o).a);
        } else if (isRealType(t)) {
            captured.kind = kernel::FormatValue::Kind::Real;
            captured.real = toReal(value(o), t);
        } else {
            words = formatWords(o);
            captured.integral = {words.data(), t.width, sir::isFourState(t), sir::isSigned(t)};
        }
        return kernel::formatStaticValue(captured, spec, d_.timePrecision, timeFormat_);
    }

    /// Marshal formatted bytes into the result type supplied by front.
    void formattedResult(const sir::Instr& in, std::string bytes) {
        if (in.type.kind == sir::TypeKind::String) {
            temp(in.result) = {strings_.intern(kernel::formattedString(std::move(bytes))), 0};
            return;
        }
        std::vector<W4> words(chunksOf(in.type));
        kernel::wide::fromText(words.data(), in.type.width, bytes);
        setWide(in, words);
    }

    /// The text of the format operands from `i` on: a text operand is a
    /// format; the values after it fill its specifiers, and values left
    /// over print in decimal (SYSTEM_TASKS.md 3.1).
    std::optional<std::string> formatOperands(const sir::Process& p, const sir::Instr& in,
                                              const InstrInfo& info, std::size_t i) {
        const auto& ops = in.operands;
        auto text = kernel::formatDisplayOperands(
            i, ops.size(), info.radix,
            [&](std::size_t j) {
                return ops[j].kind == Operand::Kind::Text ? &info.formats[j] : nullptr;
            },
            [&](std::size_t j, const kernel::FormatSpec& spec) {
                return formatValue(ops[j], spec);
            });
        if (!text) fail(p, "a format specifier has no argument");
        return text;
    }

    /// The timing checks of the design, bound before the run (P6 M3).
    /// Whether a delayed write takes its delays now: always, but for a gate
    /// written without a delay whose table has not been written (P6 M6
    /// step 3, SIR_SPEC.md "gate-delay").
    bool gateDelayed(const InstrInfo& info) const {
        return info.gate == UINT32_MAX || sched_.gateDelayed(info.gate);
    }

    bool initializeTimingChecks() {
        // P6 M6 step 3: the gate tables, for SDF's DEVICE.
        std::vector<kernel::GateDelaySpec> gates;
        gates.reserve(d_.gateDelays.size());
        for (const auto& gate : d_.gateDelays)
            gates.push_back({kernelSlot(gate.table), gate.delayed});
        if (!gates.empty() && !sched_.configureGateDelays(gates)) return false;
        if (d_.timingChecks.empty()) return true;
        const auto event = [&](const sir::TimingCheckEvent& e) {
            kernel::TimingCheckEventSpec spec;
            const auto& at = e.terminal;
            spec.terminal = {kernelSlot(at.slot), at.firstElem, at.lsb, at.width};
            spec.edges = e.edges;
            if (e.condition != sir::kNone) {
                spec.condition = e.condition.index();
                spec.enable = e.enable;
            }
            return spec;
        };
        std::vector<kernel::TimingCheckSpec> checks;
        checks.reserve(d_.timingChecks.size());
        for (const auto& check : d_.timingChecks) {
            kernel::TimingCheckSpec spec;
            spec.kind = static_cast<kernel::TimingCheckKind>(check.kind);
            spec.reference = event(check.reference);
            if (check.data.terminal.slot != sir::kNone) spec.data = event(check.data);
            spec.limits[0] = check.limits[0];
            spec.limits[1] = check.limits[1];
            spec.threshold = check.threshold;
            spec.eventBased = check.eventBased;
            spec.remainActive = check.remainActive;
            if (check.timestampCondition != sir::kNone) {
                spec.timestampCondition = check.timestampCondition.index();
                spec.timestampEnable = check.timestampEnable;
            }
            if (check.timecheckCondition != sir::kNone) {
                spec.timecheckCondition = check.timecheckCondition.index();
                spec.timecheckEnable = check.timecheckEnable;
            }
            if (check.notifier.slot != sir::kNone) {
                const auto& n = check.notifier;
                spec.hasNotifier = true;
                spec.notifier = {kernelSlot(n.slot), n.firstElem, n.lsb, 1};
            }
            // P6 M6 step 2b: the checks on delay lines of one instance are
            // solved together.
            spec.referenceLine = check.referenceLine;
            spec.dataLine = check.dataLine;
            if (check.referenceLine != UINT32_MAX || check.dataLine != UINT32_MAX)
                spec.group = check.instance.index();
            checks.push_back(spec);
        }
        std::vector<kernel::DelayLineSpec> lines;
        lines.reserve(d_.delayLines.size());
        for (const auto& line : d_.delayLines)
            lines.push_back({kernelSlot(line.original), kernelSlot(line.queue),
                             kernelSlot(line.delays), kernelSlot(line.mask),
                             kernelSlot(line.delayed)});
        return sched_.configureTimingChecks(
            checks, {&evalStaticCondition, this, static_cast<std::uint32_t>(d_.subroutines.size())},
            {&reportTimingViolation, this}, lines, {&reportNegativeTiming, this});
    }

    /// A warning of O14's solve (UNSPECIFIED_BEHAVIOR.md O14), at the
    /// limit it uses as 0. At the start of the run, once per position, as
    /// when the front solved; after a write of limits (SDF, VPI), each time,
    /// with the instance and the time.
    static void reportNegativeTiming(void* frame, const kernel::NegativeTimingWarning& w) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        try {
            const auto& check = vm.d_.timingChecks[w.check];
            const auto& loc =
                w.limit < check.limitLocs.size() ? check.limitLocs[w.limit] : check.loc;
            if (!vm.negativeTimingStarted_ &&
                !vm.negativeTimingWarned_.emplace(loc.file, loc.line, loc.column).second)
                return;
            std::string line = loc.file < vm.d_.sources.size() ? vm.d_.sources[loc.file] : "?";
            line +=
                ":" + std::to_string(loc.line) + ":" + std::to_string(loc.column) + ": warning: " +
                kernel::negativeTimingWarningText(static_cast<kernel::TimingCheckKind>(check.kind),
                                                  w);
            if (vm.negativeTimingStarted_)
                line += " [" + vm.d_.instance(check.instance).scopeName + " @ " +
                        sir::diagnosticTime(vm.sched_.time(), vm.d_.timePrecision) + "]";
            vm.output_.message(line);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        } catch (...) {
            if (!vm.sched_.ending()) {
                vm.callbackError_ = "unexpected exception in a negative timing-check warning";
                vm.sched_.requestEnd(kernel::EndReason::Internal, 1);
            }
        }
    }

    /// One line per violation, at the check's position (CLI.md 2.2,
    /// --timing-violations; UNSPECIFIED_BEHAVIOR.md O9).
    static void reportTimingViolation(void* frame, const kernel::TimingViolation& v) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        try {
            vm.output_.message(vm.timingViolationText(v));
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        } catch (...) {
            if (!vm.sched_.ending()) {
                vm.callbackError_ = "unexpected exception in timing-violation report";
                vm.sched_.requestEnd(kernel::EndReason::Internal, 1);
            }
        }
    }

    std::string timingViolationText(const kernel::TimingViolation& v) const {
        const auto& check = d_.timingChecks[v.check];
        const auto time = [&](std::int64_t ticks) {
            return ticks < 0 ? "-" + sir::timeText(0 - static_cast<std::uint64_t>(ticks),
                                                   d_.timePrecision)
                             : sir::timeText(static_cast<std::uint64_t>(ticks), d_.timePrecision);
        };
        const auto at = [&](std::uint64_t ticks) { return sir::timeText(ticks, d_.timePrecision); };
        const auto& loc = check.loc;
        std::string line = loc.file < d_.sources.size() ? d_.sources[loc.file] : "?";
        line += ":" + std::to_string(loc.line) + ":" + std::to_string(loc.column) + ": ";
        line += options_.timingViolationsFail ? "error" : "warning";
        line += ": timing violation in " + d_.instance(check.instance).scopeName + ": ";
        line += sir::timingCheckName(check.kind);
        switch (v.part) {
            case kernel::TimingPart::Whole: break;
            case kernel::TimingPart::Setup: line += " setup"; break;
            case kernel::TimingPart::Hold: line += " hold"; break;
            case kernel::TimingPart::Removal: line += " removal"; break;
            case kernel::TimingPart::Recovery: line += " recovery"; break;
        }
        const auto& ref = check.reference.text;
        const auto& data = check.data.text;
        switch (check.kind) {
            case sir::TimingCheckKind::Width:
                line += ", reference " + ref + " at " + at(v.referenceTime) +
                        ", opposite edge at " + at(v.dataTime) + ", limit " + time(v.limit);
                if (check.threshold != 0) line += ", threshold " + at(check.threshold);
                break;
            case sir::TimingCheckKind::Period:
                line += ", reference " + ref + " at " + at(v.referenceTime) + ", next edge at " +
                        at(v.dataTime) + ", limit " + time(v.limit);
                break;
            case sir::TimingCheckKind::NoChange:
                // The offsets in force, in the original terms (31.9.1;
                // TimingViolation), also after VPI wrote them (P6 M7).
                line += ", reference " + ref + " at " + at(v.referenceTime) + ", data " + data +
                        " at " + at(v.dataTime) + ", start " + time(v.limit) + ", end " +
                        time(v.end);
                break;
            default:
                if (!v.expired)
                    line += ", reference " + ref + " at " + at(v.referenceTime) + ", data " + data +
                            " at " + at(v.dataTime);
                else if (v.dataFirst)
                    line += ", data " + data + " at " + at(v.dataTime) + ", no reference " + ref +
                            " by " + at(v.referenceTime);
                else
                    line += ", reference " + ref + " at " + at(v.referenceTime) + ", no data " +
                            data + " by " + at(v.dataTime);
                line += ", limit " + time(v.limit);
                break;
        }
        return line + " [kirima-timing-violation]";
    }

    static void capturePulse(void* frame, kernel::PulseKind kind, std::uint32_t,
                             std::uint64_t time) noexcept {
        auto& vm = *static_cast<Interpreter*>(frame);
        // Other delays give one note for each instruction, as before M2.
        const auto pathOutcome = [](kernel::PulseKind k) {
            return k == kernel::PulseKind::ModulePathRejected ||
                   k == kernel::PulseKind::ModulePathCancelled ||
                   k == kernel::PulseKind::ModulePathFiltered ||
                   k == kernel::PulseKind::ModulePathShown;
        };
        if (!pathOutcome(kind))
            for (auto& note : vm.pulseNotes_)
                if (!pathOutcome(note.first)) {
                    note = {kind, time};
                    return;
                }
        try {
            vm.pulseNotes_.emplace_back(kind, time);
        } catch (const std::bad_alloc&) {
            vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            vm.sched_.outOfMemory();
        }
    }

    void reportPulse(const sir::Instr& in) {
        if (pulseNotes_.empty()) return;
        std::string at = in.loc.file < d_.sources.size() ? d_.sources[in.loc.file] : "?";
        at += ":" + std::to_string(in.loc.line) + ":" + std::to_string(in.loc.column);
        for (const auto& [kind, time] : pulseNotes_) {
            // P6 M2 (proposal section 6): the outcomes at a module path
            // output have names of their own.
            const char* what = kind == kernel::PulseKind::ModulePathRejected
                                   ? "module path rejected a pulse at "
                               : kind == kernel::PulseKind::ModulePathCancelled
                                   ? "module path cancelled a pulse at "
                               : kind == kernel::PulseKind::ModulePathFiltered
                                   ? "module path filtered a pulse to x at "
                               : kind == kernel::PulseKind::ModulePathShown
                                   ? "module path showed a cancelled pulse as x at "
                                   : "inertial delay removed a pulse at ";
            output_.message(at + ": note: " + what + sir::timeText(time, d_.timePrecision) +
                            " (--report-pulses)");
        }
        pulseNotes_.clear();
    }

    /// A run-time warning at in's place, given once for each place
    /// (UNSPECIFIED_BEHAVIOR.md 4).
    void warnOnce(const sir::Instr& in, std::string_view text) {
        if (context_.requested()) return;
        if (!diagnostics_.firstInstruction(reinterpret_cast<std::uintptr_t>(&in))) return;
        std::string line = in.loc.file < d_.sources.size() ? d_.sources[in.loc.file] : "?";
        line += ":" + std::to_string(in.loc.line) + ":" + std::to_string(in.loc.column);
        line += ": warning: ";
        line += text;
        output_.message(line);
    }

    /// The generator a process draws from (SYSTEM_TASKS.md 13.2): its own,
    /// for a procedure or a fork branch, or else its instance's
    /// initialization generator.
    kernel::Rng& rngOf(Frame& f) {
        return f.ownRng ? f.rng : initRngs_[d_.process(f.process).instance.index()];
    }

    /// $urandom([seed]) and $urandom_range(maxval, minval) (SYSTEM_TASKS.md
    /// 13.3): a seed starts the generator again from its low 32 bits.
    void urandom(Frame& f, const sir::Instr& in, bool range) {
        kernel::Rng& g = rngOf(f);
        const auto& ops = in.operands;
        if (range) {
            const auto maxval = static_cast<std::uint32_t>(value(ops[1]).a);
            const auto minval = static_cast<std::uint32_t>(value(ops[2]).a);
            temp(in.result) = {kernel::urandomRange(g, maxval, minval), 0};
            return;
        }
        const auto seed = ops.size() > 1
                              ? std::optional{static_cast<std::uint32_t>(value(ops[1]).a)}
                              : std::nullopt;
        temp(in.result) = {kernel::urandom(g, seed), 0};
    }

    /// $stacktrace (SYSTEM_TASKS.md 10.3): where it is called, with the
    /// scope front gives, then each call that led there, innermost first:
    /// the task or function, or the module instance of the procedure, and
    /// the place of the call. A task prints the lines; a function returns
    /// them, with no newline after the last.
    void stacktrace(const Frame& f, const sir::Instr& in) {
        const auto where = [&](const sir::SourceLoc& l) {
            return (l.file < d_.sources.size() ? d_.sources[l.file] : std::string("?")) + ":" +
                   std::to_string(l.line);
        };
        const auto scopeOf = [&](BodyId body) {
            return isSubBody(body) ? subOf(body).name
                                   : d_.instance(processOf(body).instance).scopeName;
        };
        // The bodies from the process in, each with the call that entered it.
        std::vector<std::pair<BodyId, const sir::Instr*>> chain{
            {bodyOfProcess(f.process), nullptr}};
        for (const Frame::TaskCall& c : f.calls)
            chain.emplace_back(c.body, c.site);
        for (const Frame::SyncCall& c : f.syncCalls)
            if (!c.internal) chain.emplace_back(c.body, c.site);
        const auto text = kernel::formatStackTrace(
            in.operands[1].text, where(in.loc), chain.size() - 1, [&](std::size_t k) {
                const auto* site = chain[k + 1].second;
                return std::pair{scopeOf(chain[k].first),
                                 site ? where(site->loc) : std::string("?")};
            });
        if (in.result != sir::kNone) {
            temp(in.result) = {strings_.intern(text), 0};
            return;
        }
        output_.write(text + "\n");
    }

    /// What the waveform needs from the design and the run (WAVEFORM.md):
    /// the dump table, made for the kernel, and the options.
    kernel::DumpSetup dumpSetup() const {
        kernel::DumpSetup s;
        for (const sir::DumpScope& r : d_.dumpScopes) {
            kernel::DumpScopeKind k = kernel::DumpScopeKind::Module;
            switch (r.kind) {
                case sir::DumpScopeKind::Module: k = kernel::DumpScopeKind::Module; break;
                case sir::DumpScopeKind::Begin: k = kernel::DumpScopeKind::Begin; break;
                case sir::DumpScopeKind::Fork: k = kernel::DumpScopeKind::Fork; break;
                case sir::DumpScopeKind::Task: k = kernel::DumpScopeKind::Task; break;
                case sir::DumpScopeKind::Function: k = kernel::DumpScopeKind::Function; break;
            }
            s.scopes.push_back({r.name, r.path, k, r.parent == sir::kNone ? UINT32_MAX : r.parent});
        }
        for (const sir::DumpVar& v : d_.dumpVars) {
            kernel::DumpType t = kernel::DumpType::Reg;
            switch (v.type) {
                case sir::DumpType::Reg: t = kernel::DumpType::Reg; break;
                case sir::DumpType::Integer: t = kernel::DumpType::Integer; break;
                case sir::DumpType::Time: t = kernel::DumpType::Time; break;
                case sir::DumpType::Real: t = kernel::DumpType::Real; break;
                case sir::DumpType::Realtime: t = kernel::DumpType::Realtime; break;
                case sir::DumpType::Event: t = kernel::DumpType::Event; break;
                case sir::DumpType::Wire: t = kernel::DumpType::Wire; break;
                case sir::DumpType::Tri: t = kernel::DumpType::Tri; break;
                case sir::DumpType::Wand: t = kernel::DumpType::Wand; break;
                case sir::DumpType::Triand: t = kernel::DumpType::Triand; break;
                case sir::DumpType::Wor: t = kernel::DumpType::Wor; break;
                case sir::DumpType::Trior: t = kernel::DumpType::Trior; break;
                case sir::DumpType::Tri0: t = kernel::DumpType::Tri0; break;
                case sir::DumpType::Tri1: t = kernel::DumpType::Tri1; break;
                case sir::DumpType::Supply0: t = kernel::DumpType::Supply0; break;
                case sir::DumpType::Supply1: t = kernel::DumpType::Supply1; break;
            }
            s.vars.push_back({v.scope, v.name, v.range, t, v.width, kernelSlot(v.slot),
                              d_.slot(v.slot).type.kind == sir::TypeKind::ShortReal});
        }
        s.date = options_.date;
        s.version = options_.version;
        s.timescale = sir::timeText(1, d_.timePrecision);
        s.waveFile = options_.waveFile;
        s.scopePatterns = options_.waveScopes;
        s.glitches = options_.waveGlitches;
        s.instance = options_.dumpInstance;
        return s;
    }

    /// The ports that $dumpports can write (WAVEFORM.md 9).
    std::vector<kernel::DumpPort> dumpedPorts() const {
        std::vector<kernel::DumpPort> ports;
        ports.reserve(d_.dumpPorts.size());
        for (const sir::DumpPort& row : d_.dumpPorts) {
            kernel::DumpPort port;
            port.scope = row.scope;
            port.name = row.name;
            port.range = row.range;
            port.direction = row.direction == sir::Direction::Input ? kernel::PortDirection::Input
                             : row.direction == sir::Direction::Output
                                 ? kernel::PortDirection::Output
                                 : kernel::PortDirection::Inout;
            const auto& slot = d_.slot(row.at.front().slot);
            port.shortReal = slot.type.kind == sir::TypeKind::ShortReal;
            port.real = port.shortReal || slot.type.kind == sir::TypeKind::Real;
            if (slot.kind == sir::SlotKind::Wand || slot.kind == sir::SlotKind::Triand)
                port.kind = kernel::NetKind::Wand;
            else if (slot.kind == sir::SlotKind::Wor || slot.kind == sir::SlotKind::Trior)
                port.kind = kernel::NetKind::Wor;
            for (const auto& at : row.at)
                port.at.push_back({kernelSlot(at.slot), at.firstElem, at.lsb, at.width});
            for (const auto& driver : row.drivers)
                port.drivers.push_back({driver.bit, driver.origin.index(), driver.inside});
            ports.push_back(std::move(port));
        }
        return ports;
    }

    /// The extended VCD tasks (WAVEFORM.md 9).
    [[gnu::noinline]] void portDump(const sir::Instr& in, sir::SysTaskKind task) {
        const auto& ops = in.operands;
        const auto name = [&](std::size_t i) {
            return i < ops.size()
                       ? std::optional<std::string>(std::string(strings_.get(value(ops[i]).a)))
                       : std::nullopt;
        };
        switch (task) {
            case sir::SysTaskKind::DumpPorts: {
                std::vector<std::uint32_t> scopes;
                for (std::size_t i = 4; i < ops.size(); i += 2)
                    if (const auto row = static_cast<std::uint32_t>(value(ops[i]).a);
                        row != sir::kNone)
                        scopes.push_back(row);
                const auto done = portDumps_.start(sched_.time(), name(2).value_or(std::string{}),
                                                   ops[1].text, scopes);
                if (done != kernel::PortDumpCall::Done)
                    warnOnce(in, "$dumpports: " + kernel::portDumpWarning(done));
                return;
            }
            case sir::SysTaskKind::DumpPortsOff: portDumps_.off(name(1)); return;
            case sir::SysTaskKind::DumpPortsOn: portDumps_.on(name(1)); return;
            case sir::SysTaskKind::DumpPortsAll: portDumps_.all(name(1)); return;
            case sir::SysTaskKind::DumpPortsLimit:
                portDumps_.limit(value(ops[1]).a, name(2));
                return;
            default: portDumps_.flush(name(1)); return;
        }
    }

    /// The warnings of a $dumpfile or $dumpvars that is ignored
    /// (UNSPECIFIED_BEHAVIOR.md D3, WAVEFORM.md 4, 5).
    void dumpWarning(const sir::Instr& in, std::string_view task, kernel::DumpCall r) {
        if (const auto warning = kernel::dumpCallWarning(r, task); !warning.empty())
            warnOnce(in, warning);
    }

    /// The files d names, with a warning when some of it is not open
    /// (SYSTEM_TASKS.md 6.1).
    kernel::FileTargets fileTargets(const sir::Instr& in, W4 d, std::string_view task) {
        kernel::FileTargets to = files_.targets(d);
        if (to.notOpen)
            warnOnce(in, std::string(task) + ": " + kernel::notOpenText(d) +
                             "; nothing is written there");
        return to;
    }

    /// The tasks and the function of the stochastic queues (SYSTEM_TASKS.md
    /// 17). The status is the result, but for $q_full, whose result says
    /// whether the queue is full; the other outputs are frame variables.
    [[gnu::noinline]] void jobQueue(const sir::Instr& in, sir::SysTaskKind task) {
        const auto& ops = in.operands;
        const auto word = [&](std::size_t i) {
            const W4 v = value(ops[i]);
            return kernel::QueueWord{static_cast<std::uint32_t>(v.a),
                                     static_cast<std::uint32_t>(v.b)};
        };
        const auto give = [&](std::size_t i, kernel::QueueWord v) {
            writeFrame(ops[i].asFrame(), {v.a, v.b});
        };
        kernel::QueueWord first, second;
        auto status = kernel::QueueStatus::Ok;
        switch (task) {
            case SysTask::QInitialize: status = jobQueues_.create(word(1), word(2), word(3)); break;
            case SysTask::QAdd:
                status = jobQueues_.add(word(1), word(2), word(3), sched_.time());
                break;
            case SysTask::QRemove:
                status = jobQueues_.remove(word(1), first, second, sched_.time());
                give(2, first);
                give(3, second);
                break;
            case SysTask::QFull: {
                bool full = false;
                status = jobQueues_.full(word(1), full);
                give(2, {static_cast<std::uint32_t>(status), 0});
                temp(in.result) = {full ? 1U : 0U, 0};
                return;
            }
            default: {
                const auto code = word(2);
                status = jobQueues_.exam(word(1), code, value(ops[3]).a, sched_.time(), first);
                give(4, first);
                const auto known = code.number();
                if (!known || *known < 1 || *known > 6)
                    warnOnce(in, "$q_exam: no statistic has this code (1800-2023 Table 20-10); "
                                 "the value is x");
                break;
            }
        }
        temp(in.result) = {static_cast<std::uint32_t>(status), 0};
    }

#include "dpi_interpreter.inc"
#include "memory_interpreter.inc"
#include "sdf_interpreter.inc"
#include "vpi_interpreter.inc"

#include "element_modes.inc"
#include "object_interpreter.inc"
#include "thread_interpreter.inc"

#include "assertion_interpreter.inc"
#include "coverage_interpreter.inc"

    bool syscall(Frame& f, const sir::Process& p, const sir::Instr& in, const InstrInfo& info,
                 std::uint64_t& steps) {
        const auto& ops = in.operands;
        if (!info.task) {
            fail(p, "system task " + ops[0].text + " is not supported by the VM yet");
            return false;
        }
        const SysTask task = *info.task;
        switch (task) {
            case SysTask::AssertProperty:
                fail(p, "concurrent property descriptor executed outside setup");
                return false;
            case SysTask::CheckerFree:
                fail(p, "descriptor of free variables executed outside setup");
                return false;
            case SysTask::AssertQueue: return queueProperty(f, p, in);
            case SysTask::AssertSite:
                temp(in.result) = {
                    sched_.assertionSite(static_cast<std::uint32_t>(value(ops[1]).a)), 0};
                return true;
            case SysTask::AssertResult: {
                const bool named = ops[3].kind == Operand::Kind::Scope;
                sched_.assertionResult(f.kernelId, static_cast<std::uint32_t>(value(ops[1]).a),
                                       (value(ops[named ? 4 : 3]).a & 1) != 0,
                                       ops[2].text != "simple", ops[2].text == "final",
                                       named ? ops[3].id : kernel::kNone);
                return !sched_.ending();
            }
            case SysTask::AssertControl: return assertControl(in);
            case SysTask::CoverageNew:
            case SysTask::CoverageMembers:
            case SysTask::CoverageTuples:
            case SysTask::CoverageOwner:
            case SysTask::CoverageActive:
            case SysTask::CoverageEnable:
            case SysTask::CoverageWatch:
            case SysTask::CoverageSampler:
            case SysTask::CoverageSelf:
            case SysTask::CoverageStrobe:
            case SysTask::CoverageStrobed:
            case SysTask::CoverageBind:
            case SysTask::CoverageArgument:
            case SysTask::CoverageOption:
            case SysTask::CoverageSetOption:
            case SysTask::CoverageTypeOption:
            case SysTask::CoverageSetTypeOption:
            case SysTask::CoverageItemEnable:
            case SysTask::CoverageSample:
            case SysTask::CoveragePercent:
            case SysTask::CoverageCount:
            case SysTask::CoverageTypePercent:
            case SysTask::CoverageTypeCount:
            case SysTask::CoverageOverall:
            case SysTask::CoverageDatabase:
            case SysTask::CoverageLoad:
            case SysTask::CoverageControl:
            case SysTask::CoverageItems:
            case SysTask::CoverageSave:
            case SysTask::CoverageMerge: return coverageCall(f, p, in, task);
            case SysTask::ForeignCall: {
                const auto site = static_cast<std::uint32_t>(value(ops[3]).a);
                ArgumentEvaluation call{f, act_.varsId, steps};
                foreignCalls_.push_back(++lastForeignCall_);
                auto arguments = foreignArguments(in, call);
                const At at(*this, here(f, in));
                const auto result = vpi_.call(site, arguments);
                foreignCalls_.pop_back();
                if (call.failed) return false;
                if (in.result != sir::kNone) {
                    if (in.type.width > 64)
                        setWide(in, result.words);
                    else
                        temp(in.result) = result.words.empty() ? W4{} : result.words[0];
                }
                // As for $finish and $stop, the instruction loop observes
                // the end request and propagates Exit::Stop through callers.
                return true;
            }

            case SysTask::Fatal:
            case SysTask::Error:
            case SysTask::Warning:
            case SysTask::Info: {
                // <file>:<line>: <severity>: <message> [<scope> @ <time>]
                // among the messages (SYSTEM_TASKS.md 10.1); $fatal then ends the
                // run like $finish with its level (20.10).
                const std::optional<std::string> message =
                    formatOperands(p, in, info, info.formatStart);
                if (!message) return false;
                const auto kind = task == SysTask::Fatal ? KIRIMA_REPORT_FATAL
                                  : task == SysTask::Error
                                      ? (in.errorOrigin == sir::ErrorOrigin::DefaultAssertion
                                             ? KIRIMA_REPORT_DEFAULT_ASSERT_ERROR
                                             : KIRIMA_REPORT_ERROR)
                                  : task == SysTask::Warning ? KIRIMA_REPORT_WARNING
                                                             : KIRIMA_REPORT_INFO;
                const auto level =
                    task == SysTask::Fatal ? static_cast<unsigned>(value(ops[2]).a) : 0;
                context_.report(kind, level, reportSite(in.loc, ops[1].text), *message,
                                in.errorOrigin != sir::ErrorOrigin::Unknown);
                return task != SysTask::Fatal || !context_.requested();
            }
            case SysTask::CountBits: {
                // $countbits (20.9): the values to count are those of the
                // control bits.
                bool zeros = false, ones = false, zs = false, xs = false;
                for (std::size_t i = 2; i < ops.size(); ++i) {
                    const W4 c = soughtValue(ops[i]);
                    const bool a = (c.a & 1U) != 0;
                    const bool b = (c.b & 1U) != 0;
                    zeros = zeros || (!a && !b);
                    ones = ones || (a && !b);
                    zs = zs || (!a && b);
                    xs = xs || (a && b);
                }
                const sir::Type ct = typeOf(ops[1]);
                temp(in.result) = {
                    chunksOf(ct) > 1
                        ? kernel::wide::countBits(chunks(ops[1]).data(), ct.width, zeros, ones, zs,
                                                  xs)
                        : kernel::countBits4(value(ops[1]), ct.width, zeros, ones, zs, xs),
                    0};
                return true;
            }
            case SysTask::TimeFormat: {
                // The unit, digits, suffix and minimum width of every %t
                // after it; with no arguments, the defaults (SYSTEM_TASKS.md
                // 5.4).
                kernel::TimeFormat tf;
                tf.unit = d_.timePrecision;
                if (ops.size() == 5) {
                    const auto sint = [&](std::size_t i) {
                        const W4 w = value(ops[i]);
                        const unsigned bits = typeOf(ops[i]).width;
                        std::uint64_t a = w.a;
                        if (bits < 64 && ((a >> (bits - 1)) & 1U) != 0)
                            a |= ~std::uint64_t{0} << bits;
                        return static_cast<std::int64_t>(a);
                    };
                    tf.unit = static_cast<int>(sint(1));
                    tf.decimals = static_cast<int>(sint(2));
                    tf.suffix = std::string(strings_.get(value(ops[3]).a));
                    tf.minWidth = static_cast<int>(sint(4));
                    if (const auto reason = kernel::timeFormatError(tf); !reason.empty()) {
                        designErrorIn(p, in, std::string(reason));
                        return true;
                    }
                }
                vpi_.timeFormatCall(tf, ops.size() == 5);
                timeFormat_ = std::move(tf);
                return true;
            }
            case SysTask::MonitorOn:
                // The monitor shows its values once more, changed or not
                // (SYSTEM_TASKS.md 4): it starts again from a fresh frame.
                if (monitor_ != nullptr) freshVars(*monitor_);
                sched_.setMonitoring(true);
                return true;
            case SysTask::MonitorOff: sched_.setMonitoring(false); return true;
            case SysTask::DumpFile:
                // (call as written[, name]): dump.vcd when no name is given
                // (WAVEFORM.md 4).
                dumpWarning(in, "$dumpfile",
                            dump_.file(ops.size() > 2 ? std::string(strings_.get(value(ops[2]).a))
                                                      : std::string("dump.vcd"),
                                       ops[1].text));
                return true;
            case SysTask::DumpVars: {
                // ([levels[, "scope" | "var", row]...]): rows of the dump
                // table (SIR_SPEC.md 2), kNone for something not dumped.
                std::vector<std::uint32_t> scopes;
                std::vector<std::uint32_t> vars;
                for (std::size_t i = 2; i + 1 < ops.size(); i += 2) {
                    const auto row = static_cast<std::uint32_t>(value(ops[i + 1]).a);
                    if (row != sir::kNone) (ops[i].text == "scope" ? scopes : vars).push_back(row);
                }
                const auto levels =
                    ops.size() > 1 ? static_cast<std::uint32_t>(value(ops[1]).a) : 0U;
                dumpWarning(in, "$dumpvars",
                            dump_.vars(sched_.time(), levels, scopes, vars, ops.size() <= 2));
                return true;
            }
            case SysTask::DumpOff: dump_.off(); return true;
            case SysTask::DumpOn: dump_.on(); return true;
            case SysTask::DumpAll: dump_.all(); return true;
            case SysTask::DumpLimit: dump_.limit(value(ops[1]).a); return true;
            case SysTask::DumpFlush: dump_.flush(); return true;
            case SysTask::DumpPorts:
            case SysTask::DumpPortsOff:
            case SysTask::DumpPortsOn:
            case SysTask::DumpPortsAll:
            case SysTask::DumpPortsLimit:
            case SysTask::DumpPortsFlush: portDump(in, *info.task); return true;
            case SysTask::SdfAnnotate: return sdfAnnotate(p, in);
            case SysTask::StrengthFormat: {
                const auto ranges = chunks(ops[1]);
                const auto rendered = kernel::formatStrength(ranges, typeOf(ops[1]).width,
                                                             kernel::FormatSpec{'v', 0, {}});
                if (!rendered.error.empty()) {
                    fail(p, rendered.error);
                    return false;
                }
                formattedResult(in, rendered.text);
                return true;
            }
            case SysTask::SFormatRuntime:
            case SysTask::SFormatRuntimePattern:
            case SysTask::SFormatRuntimeStrength: {
                // front supplies scope, cell, tick scale, format, raw values.
                const std::optional<std::string> format = scanFormat(ops[4]);
                if (!format) {
                    designErrorIn(p, in,
                                  "string format: unsupported: format with X/Z bits "
                                  "(not implemented yet)");
                    return false;
                }
                const bool strength = info.task == SysTask::SFormatRuntimeStrength;
                const bool patterns = info.task == SysTask::SFormatRuntimePattern || strength;
                const std::size_t stride = strength ? 5 : patterns ? 4 : 1;
                const std::size_t count = (ops.size() - 5) / stride;
                std::vector<std::vector<std::uint64_t>> storage(count);
                std::vector<kernel::FormatValue> values;
                std::vector<std::vector<W4>> strengthStorage(count);
                values.reserve(storage.size());
                for (std::size_t index = 0; index < count; ++index) {
                    const std::size_t first = 5 + index * stride;
                    const std::size_t i = first + (patterns ? 1 : 0);
                    kernel::FormatValue arg;
                    if (ops[first].kind == Operand::Kind::Text) {
                        arg.kind = kernel::FormatValue::Kind::Empty;
                    } else if (patterns && ops[i].kind == Operand::Kind::Text) {
                        arg.kind = kernel::FormatValue::Kind::Pattern;
                    } else {
                        const sir::Type type = typeOf(ops[i]);
                        if (type.kind == sir::TypeKind::String) {
                            arg.kind = kernel::FormatValue::Kind::String;
                            arg.text = strings_.get(value(ops[i]).a);
                        } else if (isRealType(type)) {
                            arg.kind = kernel::FormatValue::Kind::Real;
                            arg.real = toReal(value(ops[i]), type);
                        } else {
                            storage[index] = formatWords(ops[i]);
                            arg.integral = {storage[index].data(), type.width,
                                            sir::isFourState(type), sir::isSigned(type)};
                        }
                    }
                    if (patterns && arg.kind != kernel::FormatValue::Kind::Empty) {
                        arg.hasPattern = true;
                        arg.namedPattern = strings_.get(value(ops[first + 2]).a);
                        arg.positionalPattern = strings_.get(value(ops[first + 3]).a);
                    }
                    if (strength && ops[first + 4].kind != Operand::Kind::Text) {
                        strengthStorage[index] = chunks(ops[first + 4]);
                        arg.strength = strengthStorage[index];
                        arg.strengthWidth = typeOf(ops[first + 4]).width;
                    }
                    values.push_back(arg);
                }
                const kernel::StringFormatResult result =
                    kernel::formatStringCall(*format, values, ops[1].text, ops[2].text,
                                             value(ops[3]).a, d_.timePrecision, timeFormat_);
                if (!result.error.empty()) {
                    designErrorIn(p, in,
                                  "string format: unsupported: " + result.error +
                                      " (not implemented yet)");
                    return false;
                }
                if (result.argumentMismatch)
                    warnOnce(in,
                             "string format has a different number of arguments than conversions");
                formattedResult(in, result.text);
                return true;
            }
            case SysTask::Display:
            case SysTask::Write:
            case SysTask::SFormatF: {
                const std::optional<std::string> formatted =
                    formatOperands(p, in, info, info.formatStart);
                if (!formatted) return false;
                std::string text = *formatted;
                if (info.task == SysTask::SFormatF) {
                    formattedResult(in, std::move(text));
                    return true;
                }
                sched_.writeDisplay(std::move(text), info.task == SysTask::Display);
                return true;
            }
            case SysTask::FDisplay:
            case SysTask::FWrite: {
                const std::optional<std::string> formatted =
                    formatOperands(p, in, info, info.formatStart);
                if (!formatted) return false;
                std::string text = *formatted;
                const auto to = fileTargets(in, value(ops[1]), ops[0].text);
                sched_.writeDisplay(std::move(text), info.task == SysTask::FDisplay, &to);
                return true;
            }
            case SysTask::FOpen: {
                // An mcd with one argument, an fd with a type (SYSTEM_TASKS.md 6.1).
                const std::string name(strings_.get(value(ops[1]).a));
                std::uint32_t d = 0;
                if (ops.size() > 2) {
                    const std::string_view type = strings_.get(value(ops[2]).a);
                    bool badType = false;
                    d = files_.openFd(name, type, badType);
                    if (badType)
                        warnOnce(in, "$fopen: \"" + std::string(type) +
                                         "\" is not a type of Table 21-6; nothing is opened");
                } else {
                    d = files_.openMcd(name);
                }
                temp(in.result) = {d, 0};
                return true;
            }
            case SysTask::FGets: {
                // The line goes to the frame variable, which front assigns
                // to the target when the count is above 0 (SIR_SPEC.md 8). An
                // integral target holds width / 8 characters, placed as a
                // string literal is (SYSTEM_TASKS.md 6.3).
                const sir::Type t = typeOf(ops[1]);
                const bool text = t.kind == sir::TypeKind::String;
                std::string line;
                bool notOpen = false;
                if (text || t.width >= 8)
                    files_.readLine(value(ops[2]), text ? 0 : t.width / 8, line, notOpen);
                if (notOpen) warnOnce(in, "$fgets: " + kernel::notReadableText(value(ops[2])));
                if (!line.empty()) {
                    writeFrameText(ops[1].asFrame(), t, line);
                }
                temp(in.result) = {line.size(), 0};
                return true;
            }
            case SysTask::FGetc: {
                bool notOpen = false;
                const int c = files_.getChar(value(ops[1]), notOpen);
                if (notOpen) warnOnce(in, "$fgetc: " + kernel::notReadableText(value(ops[1])));
                temp(in.result) = {static_cast<std::uint32_t>(c), 0};
                return true;
            }
            case SysTask::Ungetc: {
                bool notOpen = false;
                const int r = files_.ungetChar(static_cast<int>(value(ops[1]).a & 0xffU),
                                               value(ops[2]), notOpen);
                if (notOpen) warnOnce(in, "$ungetc: " + kernel::notReadableText(value(ops[2])));
                temp(in.result) = {static_cast<std::uint32_t>(r), 0};
                return true;
            }
            case SysTask::FScanf:
            case SysTask::FScanfCaller: {
                // $fscanf(fd, format, frame variables...): as $sscanf, from
                // the file (SYSTEM_TASKS.md 6.3).
                const auto scan = scanOperands(in, info.task == SysTask::FScanfCaller);
                const std::optional<std::string> format = scanFormat(scan.format);
                if (!format) {
                    temp(in.result) = {0xffffffffU, 0};
                    return true;
                }
                const kernel::ScanPlan plan = scanPlan(scan, *format);
                if (!plan.error.empty()) {
                    designErrorIn(p, in,
                                  "$fscanf: unsupported: " + plan.error + " (not implemented yet)");
                    return false;
                }
                if (plan.missingTargets)
                    warnOnce(in, "$fscanf has fewer arguments than its format has conversions");
                bool notOpen = false;
                scanValues_.clear();
                const int n = files_.scan(value(scan.input), plan.format, scanValues_, notOpen,
                                          scanWidths(scan), scan.caller);
                if (notOpen) warnOnce(in, "$fscanf: " + kernel::notReadableText(value(scan.input)));
                scanOutputs(scan);
                temp(in.result) = {static_cast<std::uint32_t>(n), 0};
                return true;
            }
            case SysTask::FRead: {
                // $fread(frame variable, fd): the frame variable holds the
                // target's value; the bytes read replace its bits from the
                // most significant byte of ceil(width / 8) on, as 2-state
                // values, and the rest keep theirs (SYSTEM_TASKS.md 6.3).
                const sir::Type t = typeOf(ops[1]);
                const unsigned nbytes = kernel::bytesFor(t.width);
                std::string bytes;
                bool notOpen = false;
                files_.readBytes(value(ops[2]), nbytes, bytes, notOpen);
                if (notOpen) warnOnce(in, "$fread: " + kernel::notReadableText(value(ops[2])));
                if (!bytes.empty()) {
                    const auto lsb = static_cast<unsigned>((nbytes - bytes.size()) * 8);
                    const auto width = t.width - lsb;
                    W4 narrow{};
                    std::vector<W4> wide;
                    const auto count = kernel::wide::chunks(width);
                    W4* data = count == 1 ? &narrow : (wide.resize(count), wide.data());
                    for (std::size_t k = 0; k < bytes.size(); ++k) {
                        const W4 byte{static_cast<unsigned char>(bytes[k]), 0};
                        const auto low = static_cast<unsigned>((bytes.size() - 1 - k) * 8);
                        kernel::wide::put(data, low, &byte, std::min(8U, width - low));
                    }
                    frameStatus(framePlace(ops[1].asFrame()).write({data, count}, lsb, width));
                }
                temp(in.result) = {bytes.size(), 0};
                return true;
            }
            case SysTask::FTell: {
                bool notOpen = false;
                const std::int64_t p = files_.tell(value(ops[1]), notOpen);
                if (notOpen) warnOnce(in, "$ftell: " + kernel::notReadableText(value(ops[1])));
                temp(in.result) = {static_cast<std::uint32_t>(p), 0};
                return true;
            }
            case SysTask::FSeek:
            case SysTask::Rewind: {
                // $rewind is $fseek(fd, 0, 0) (21.3.5); an offset or an
                // operation with x or z bits is an error.
                bool notOpen = false;
                std::int64_t offset = 0;
                std::int64_t from = 0;
                bool known = true;
                if (info.task == SysTask::FSeek) {
                    const W4 o = value(ops[2]);
                    const W4 f = value(ops[3]);
                    known = o.b == 0 && f.b == 0;
                    offset = static_cast<std::int32_t>(o.a);
                    from = static_cast<std::int32_t>(f.a);
                }
                const int r = files_.seek(value(ops[1]), offset, known ? from : -1, notOpen);
                if (notOpen)
                    warnOnce(in, ops[0].text + ": " + kernel::notReadableText(value(ops[1])));
                temp(in.result) = {static_cast<std::uint32_t>(r), 0};
                return true;
            }
            case SysTask::FEof: {
                bool notOpen = false;
                const int e = files_.atEnd(value(ops[1]), notOpen);
                if (notOpen) warnOnce(in, "$feof: " + kernel::notReadableText(value(ops[1])));
                temp(in.result) = {static_cast<std::uint32_t>(e), 0};
                return true;
            }
            case SysTask::FError: {
                // $ferror(fd, frame variable): the text goes to the frame
                // variable, which front assigns to the target; no warning,
                // as it is how a design asks (SYSTEM_TASKS.md 6.4).
                std::string text;
                const int e = files_.error(value(ops[1]), text);
                const sir::Type t = typeOf(ops[2]);
                writeFrameText(ops[2].asFrame(), t, text);
                temp(in.result) = {static_cast<std::uint32_t>(e), 0};
                return true;
            }
            case SysTask::ReadMem:
            case SysTask::WriteMem: return memoryFile(f, p, in, info.task == SysTask::ReadMem);
            case SysTask::Random:
            case SysTask::Dist: {
                // (frame variable of the seed, arguments...): the seed is
                // the frame variable's low 32 bits, which the function
                // updates; $random alone uses the Context's seed (SYSTEM_TASKS.md 12).
                const bool own = ops.size() > 1;
                std::int32_t local =
                    own ? static_cast<std::int32_t>(frameVar(ops[1].asFrame()).a) : randomSeed_;
                const auto arg = [&](std::size_t i) {
                    return static_cast<std::int32_t>(value(ops[i]).a);
                };
                const std::string_view name = ops[0].text;
                const auto kind = kernel::distributionOf(name);
                if (!kind) {
                    fail(p, "unknown random distribution");
                    return false;
                }
                const auto r = kernel::drawDistribution(*kind, local, ops.size() > 2 ? arg(2) : 0,
                                                        ops.size() > 3 ? arg(3) : 0);
                if (r.bad != kernel::DistArgument::None)
                    warnOnce(in, std::string(name) + ": " +
                                     std::string(kernel::argumentName(r.bad)) +
                                     " is 0 or less; the result is 0");
                if (own)
                    writeFrame(ops[1].asFrame(), {static_cast<std::uint32_t>(local), 0});
                else
                    randomSeed_ = local;
                temp(in.result) = {static_cast<std::uint32_t>(r.value), 0};
                return true;
            }
            case SysTask::PlaTerm:
                temp(in.result) = kernel::logicArrayTerm(
                    kernel::logicArrayOf(ops[1].text).value_or(kernel::LogicArray{}),
                    chunks(ops[2]), chunks(ops[3]), typeOf(ops[2]).width);
                return true;
            case SysTask::QInitialize:
            case SysTask::QAdd:
            case SysTask::QRemove:
            case SysTask::QFull:
            case SysTask::QExam: jobQueue(in, *info.task); return true;
            case SysTask::FClose:
                if (!files_.close(value(ops[1])))
                    warnOnce(in, "$fclose: " + kernel::notOpenText(value(ops[1])));
                return true;
            case SysTask::FFlush:
                if (ops.size() < 2)
                    files_.flushAll();
                else if (!files_.flush(value(ops[1])))
                    warnOnce(in, "$fflush: " + kernel::notOpenText(value(ops[1])));
                return true;
            case SysTask::HostCommand: {
                std::optional<std::string> text;
                if (ops.size() > 1) text.emplace(strings_.get(value(ops[1]).a));
                const auto status = files_.command(text);
                if (!status) {
                    designErrorIn(
                        p, in, "$system runs a command of the host; the run needs --allow-system");
                    return false;
                }
                temp(in.result) = {static_cast<std::uint32_t>(*status), 0};
                return true;
            }
            case SysTask::Exit: sched_.exitProgram(f.kernelId); return true;
            case SysTask::Finish:
            case SysTask::Stop: {
                // 1 and 2 report the time and the place of the call, at the
                // call; 2 also the statistics, which come at the end of the
                // run (SYSTEM_TASKS.md 10.2).
                const auto level = static_cast<int>(value(ops[1]).a);
                if (level >= 1) {
                    std::string line =
                        in.loc.file < d_.sources.size() ? d_.sources[in.loc.file] : "?";
                    line += ":" + std::to_string(in.loc.line) + ": ";
                    line += info.task == SysTask::Finish ? "$finish" : "$stop";
                    line += " at " + sir::timeText(sched_.time(), d_.timePrecision);
                    output_.message(line);
                }
                sched_.requestEnd(info.task == SysTask::Finish ? kernel::EndReason::Finish
                                                               : kernel::EndReason::Stop,
                                  level);
                return true;
            }
            case SysTask::Time: {
                // The time in the caller's unit, rounded half away from zero
                // (SYSTEM_TASKS.md 5.1); the operand is 10^(unit - precision).
                const std::uint64_t div = value(ops[1]).a;
                const std::uint64_t now = sched_.time();
                const std::uint64_t q = now / div;
                const std::uint64_t r = now % div;
                temp(in.result) = {q + (div > 1 && r >= div - r ? 1 : 0), 0};
                return true;
            }
            case SysTask::Sscanf:
            case SysTask::SscanfCaller: {
                // $sscanf(input, format, frame variables...): the values read
                // go to the frame variables, which the front copies to the
                // targets (SIR_SPEC.md 8, SYSTEM_TASKS.md 6.3). An input with
                // x or z bits gives -1.
                const auto scan = scanOperands(in, info.task == SysTask::SscanfCaller);
                const std::optional<std::string> format = scanFormat(scan.format);
                if (!format) {
                    temp(in.result) = {0xffffffffU, 0};
                    return true;
                }
                const kernel::ScanPlan plan = scanPlan(scan, *format);
                if (!plan.error.empty()) {
                    designErrorIn(p, in,
                                  "$sscanf: unsupported: " + plan.error + " (not implemented yet)");
                    return false;
                }
                if (plan.missingTargets)
                    warnOnce(in, "$sscanf has fewer arguments than its format has conversions");
                std::string input;
                const sir::Type it = typeOf(scan.input);
                const std::vector<W4> iv = chunks(scan.input);
                int n = -1;
                if (it.kind == sir::TypeKind::String) {
                    input = strings_.get(iv[0].a);
                } else if (!kernel::wide::hasUnknown(iv.data(), it.width)) {
                    // The bytes from the most significant one, NULs kept.
                    for (unsigned k = kernel::bytesFor(it.width); k-- > 0;)
                        input.push_back(static_cast<char>((iv[k / 8].a >> (k % 8 * 8)) & 0xffU));
                } else {
                    temp(in.result) = {0xffffffffU, 0};
                    return true;
                }
                scanValues_.clear();
                n = kernel::scanString(input, plan.format, scanValues_, scanWidths(scan),
                                       scan.caller);
                scanOutputs(scan);
                temp(in.result) = {static_cast<std::uint32_t>(n), 0};
                return true;
            }
            case SysTask::ValuePlusargs: {
                // The first plusarg that starts with the name before the %:
                // the rest by the one conversion (SYSTEM_TASKS.md 9).
                const std::optional<std::string> fmt = scanFormat(ops[1]);
                if (!fmt) {
                    designErrorIn(p, in,
                                  "$value$plusargs: unsupported: format with X/Z bits "
                                  "(not implemented yet)");
                    return false;
                }
                const kernel::PlusargPlan plan =
                    kernel::preparePlusargFormat(*fmt, scanTarget(typeOf(ops[2])));
                if (!plan.error.empty()) {
                    designErrorIn(p, in,
                                  "$value$plusargs: unsupported: " + plan.error +
                                      " (not implemented yet)");
                    return false;
                }
                temp(in.result) = {0, 0};
                if (const auto suffix = kernel::plusargSuffix(options_.plusargs, plan.prefix)) {
                    scanFrame(kernel::plusargValue(*suffix, plan.conv), ops[2]);
                    temp(in.result) = {1, 0};
                }
                return true;
            }
            case SysTask::TestPlusargs: {
                // 1 if some plusarg starts with the string (SYSTEM_TASKS.md 9).
                const std::string_view prefix = strings_.get(value(ops[1]).a);
                const bool found = kernel::plusargSuffix(options_.plusargs, prefix).has_value();
                temp(in.result) = {found ? 1U : 0U, 0};
                return true;
            }
            case SysTask::Realtime: {
                const auto div = static_cast<double>(value(ops[1]).a);
                temp(in.result) = fromReal(static_cast<double>(sched_.time()) / div, in.type);
                return true;
            }
            case SysTask::Rtoi:
            case SysTask::RealToBits:
            case SysTask::BitsToReal:
            case SysTask::ShortRealToBits:
            case SysTask::BitsToShortReal:
            case SysTask::Math1:
            case SysTask::Math2:
            case SysTask::Clog2: {
                const sir::Type rt = in.type;
                const auto arg = [&](std::size_t i) { return value(ops[i]); };
                const auto argType = [&](std::size_t i) { return typeOf(ops[i]); };
                W4 r{0, 0};
                switch (task) {
                    case SysTask::Rtoi:
                        // Truncated, then as a conversion (SYSTEM_TASKS.md 8).
                        kernel::wide::fromReal(&r, rt.width, toReal(arg(1), argType(1)),
                                               sir::isFourState(rt), true);
                        break;
                    case SysTask::RealToBits:
                    case SysTask::ShortRealToBits:
                    case SysTask::BitsToReal:
                    case SysTask::BitsToShortReal: r = {arg(1).a & ~arg(1).b, 0}; break;
                    case SysTask::Math1: r = fromReal(info.fn1(realOf(ops[1])), rt); break;
                    case SysTask::Math2:
                        r = fromReal(info.fn2(realOf(ops[1]), realOf(ops[2])), rt);
                        break;
                    case SysTask::Clog2: {
                        // ceil(log2(n)), and 0 for 0 and 1 (20.8.1); x for an
                        // unknown argument.
                        const std::vector<W4> n = chunks(ops[1]);
                        if (kernel::wide::hasUnknown(n.data(), argType(1).width)) {
                            r = kernel::allX(rt.width);
                        } else {
                            // The highest 1 and whether any 1 is below it.
                            std::uint64_t top = 0;
                            bool found = false;
                            bool below = false;
                            for (std::size_t c = n.size(); c-- > 0;) {
                                if (n[c].a == 0) continue;
                                if (!found) {
                                    top = 64 * c + 63 -
                                          static_cast<std::uint64_t>(std::countl_zero(n[c].a));
                                    found = true;
                                    below = (n[c].a & (n[c].a - 1)) != 0;
                                } else {
                                    below = true;
                                }
                            }
                            r = {!found ? 0 : top + (below ? 1 : 0), 0};
                        }
                        break;
                    }
                    default: break;
                }
                if (sir::isIntegral(rt) && !sir::isFourState(rt)) r = kernel::to2(r);
                temp(in.result) = r;
                return true;
            }
            case SysTask::DpiCall:
            case SysTask::Stacktrace:  // runBody, which has the frame
            case SysTask::Urandom:
            case SysTask::UrandomRange: break;
        }
        fail(p, "system task " + ops[0].text + " is not supported by the VM yet");
        return false;
    }
    std::optional<detail::LevelCheck> levelCheck_;
};

template <typename F> RunResult guardedRun(F&& execute) {
    try {
        return execute();
    } catch (const StorageFailure& failure) {
        return {failure.error == kernel::ActivationError::ResourceLimit
                    ? kernel::EndReason::ResourceLimit
                    : kernel::EndReason::Internal,
                "automatic storage construction failed"};
    } catch (const std::bad_alloc&) {
        return {kernel::EndReason::ResourceLimit, {}};
    } catch (const std::length_error&) {
        return {kernel::EndReason::ResourceLimit, {}};
    }
}

}  // namespace

RunResult run(const sir::VerifiedDesign& design, kernel::Context& context,
              const RunOptions& options) {
    return guardedRun([&] { return Interpreter(design.design(), context, options).run(); });
}

struct Model::Impl {
    Impl(const sir::VerifiedDesign& verified, const RunOptions& options,
         std::unique_ptr<kernel::Context> owned)
        : design(verified.design()), context(std::move(owned)), vm(design, *context, options) {}
    ~Impl() { context->scheduler().abandon(); }
    const sir::Design& design;
    std::unique_ptr<kernel::Context> context;
    Interpreter vm;
    RunResult result;
    bool closed = false;
    /// The design ended in a call of the host (`$finish`, `$stop`, `$fatal`, a
    /// run-time error or a limit): it takes no more calls, and its held
    /// Postponed region and final procedures wait for finish(), which the
    /// wrapper's final block calls (LIB_EXPORT_SPEC.md 4, rule 10).
    bool endPending = false;

    /// The stack of the thread that calls (RUNTIME_ABI.md 5). A host may
    /// call from any thread, so each call gives the Context the caller's
    /// range. Reading it costs a read of /proc/self/maps on Linux (glibc
    /// builds the main thread's range anew each time), so the range read
    /// last stays while the same thread calls with its frame inside it.
    kernel::StackRange stack;
    std::thread::id stackThread;
    void useCallersStack() {
        const auto self = std::this_thread::get_id();
        if (self != stackThread || !stack.holdsThisFrame()) {
            stack = kernel::StackRange::ofThisThread();
            stackThread = self;
        }
        context->stack() = stack;
    }

    RunResult stop() {
        closed = true;
        endPending = true;
        // A host may end without final procedures (LIB_EXPORT_SPEC.md 6,
        // M14): the dump keeps what the model wrote up to its end, as
        // $dumpflush writes it (WAVEFORM.md 8).
        context->dump().flush();
        context->portDumps().flush(std::nullopt);
        return vm.endResult();
    }
    RunResult close() {
        auto& scheduler = context->scheduler();
        scheduler.closeEmbedded();
        if (!scheduler.ending()) scheduler.requestEnd(kernel::EndReason::Quiescent, 0);
        scheduler.run();
        closed = true;
        return vm.finalize();
    }
};

Model::Model(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Model::~Model() = default;

std::unique_ptr<Model> Model::create(const sir::VerifiedDesign& design, RunResult& result,
                                     const RunOptions& options,
                                     std::unique_ptr<kernel::Context> context) {
    std::unique_ptr<Model> model;
    result = guardedRun([&]() -> RunResult {
        if (!context) context = std::make_unique<kernel::Context>();
        auto state = std::make_unique<Impl>(design, options, std::move(context));
        auto started = state->vm.initialize();
        if (!state->vm.initialized()) return started;
        model.reset(new Model(std::move(state)));
        return {};
    });
    return model;
}
std::optional<sir::SlotId> Model::bind(std::string_view name) const {
    for (const auto& entry : impl_->design.names)
        if (entry.path == name) return entry.slot;
    return {};
}
bool Model::drive(sir::SlotId slot, std::span<const std::uint64_t> words, std::uint32_t elem) {
    if (impl_->closed) return false;
    const auto id = impl_->vm.integralSlot(slot, elem, words.size());
    if (!id) return false;
    const auto& port = impl_->design.slot(slot);
    if (port.driverOf != sir::kNone || port.flags & (sir::kMultiDriver | sir::kNeedsStrength) ||
        sir::isStrengthNet(impl_->design, slot))
        return false;
    auto& scheduler = impl_->context->scheduler();
    const auto status = guardedRun([&]() -> RunResult {
        scheduler.write({*id, elem}, words.data());
        return {};
    });
    if (status.reason != kernel::EndReason::Quiescent) scheduler.requestEnd(status.reason, 1);
    if (scheduler.ending()) finish();
    return status.reason == kernel::EndReason::Quiescent;
}
bool Model::read(sir::SlotId slot, std::span<std::uint64_t> words, std::uint32_t elem) const {
    const auto id = impl_->vm.integralSlot(slot, elem, words.size());
    if (!id) return false;
    std::copy_n(impl_->context->store().element(*id, elem), words.size(), words.begin());
    return true;
}
std::size_t Model::words(sir::SlotId slot) const { return impl_->vm.integralWords(slot); }
std::uint64_t Model::time() const { return impl_->context->scheduler().time(); }
bool Model::enter(std::uint64_t ticks) {
    if (impl_->closed || ticks < time()) return false;
    auto& scheduler = impl_->context->scheduler();
    impl_->result = guardedRun([&]() -> RunResult {
        impl_->useCallersStack();
        if (!scheduler.enterEmbedded(ticks)) return impl_->stop();
        return {};
    });
    if (impl_->result.reason != kernel::EndReason::Quiescent) impl_->closed = true;
    return !impl_->closed;
}
bool Model::settle(kernel::SafePointHook firstNba) {
    if (impl_->closed) return false;
    auto& scheduler = impl_->context->scheduler();
    impl_->result = guardedRun([&]() -> RunResult {
        impl_->useCallersStack();
        if (!scheduler.settleEmbedded(firstNba)) return impl_->stop();
        return {};
    });
    if (impl_->result.reason != kernel::EndReason::Quiescent) impl_->closed = true;
    return !impl_->closed;
}
bool Model::laterEvents() const { return impl_->context->scheduler().futureEvents(); }
bool Model::advanceTo(std::uint64_t ticks) {
    if (impl_->closed || ticks < time() || impl_->context->scheduler().embeddedOpen()) return false;
    auto& scheduler = impl_->context->scheduler();
    impl_->result = guardedRun([&]() -> RunResult {
        impl_->useCallersStack();
        if (!scheduler.runThrough(ticks)) return impl_->close();
        return {};
    });
    if (impl_->result.reason != kernel::EndReason::Quiescent) impl_->closed = true;
    return !impl_->closed;
}
RunResult Model::finish() {
    if (!impl_->closed || std::exchange(impl_->endPending, false)) {
        impl_->closed = true;
        impl_->result = guardedRun([&] { return impl_->close(); });
    }
    return impl_->result;
}
const RunResult& Model::result() const { return impl_->result; }

}  // namespace kirimasim::vm
