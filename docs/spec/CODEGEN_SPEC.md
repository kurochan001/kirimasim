# CODEGEN_SPEC: C++ generation

[日本語](CODEGEN_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Tier 2 generates C++ ahead of execution, while the current tier 1
interprets SIR; the [architecture
overview](../ARCHITECTURE.md#three-execution-tiers-one-kernel) describes how both tiers use the shared kernel.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; new P4 adds mixed VM/native execution foundations ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

Priority: P3 (moved from P1 on 2026-10-15; C++ generation is P3 work since the renumbering of 2026-10-24). It covers C++ generation rules, static islands, eligible ordinary combinational processes and floating point.

## Rules of C++ generation

The rest is written in the phase the priority table gives. These rules were approved on 2026-10-19.

- The same SIR gives the same C++, byte for byte (NFR-6). CI generates it twice and compares the two.
- The short-circuiting of `&&`, `||`, `->` and `?:` is kept. SIR expresses it with branches (SIR_SPEC.md 5.2), and generated code turns a logical operation into a bitwise one only where the right side is proved free of side effects and of null references.
- An expression with side effects is evaluated as many times as SIR says. Code is duplicated only where it is proved free of side effects.
- Where the left-to-right order of VALUE_SEMANTICS.md 3.1 meets a C++ construct whose order of evaluation is not set, such as the arguments of a call, the values go through temporaries in that order.

## Static islands

The first rule was approved on 2026-10-19, the rest on 2026-11-14 ([proposal](../notes/static-islands-proposal.md), with its stages). Both tiers now execute eligible islands. Normal simulation enables islands by default from `a4075801`.

- Inside a static island, each process is evaluated once, in the level order that `analysis` decides. Tier 1 uses the same order for the processes of an island, so the values a time slot passes through, glitches included, are the same on both tiers.
- Whether a process enters an island is decided in `analysis` only, from SIR, and recorded in the analysis tables (SIR_SPEC.md 1; the SIR v1 proposal, D6). Island execution changes only when and in what order members are evaluated, never the meaning of an instruction.

### Candidates and reasons

- Candidates are the processes SIR_SPEC.md 7.1 names: of the kinds `cont`, `comb`, `latch`, `ff` and `ff-plain`, with no delay, no event control other than at the start, and no call with side effects.
- A top-level `comb-at` whose triggers are all fixed slot ranges without a guard or an edge is also a candidate. It arms at step 3 of SCHEDULER_SPEC 6.1 and is evaluated in level order. It is not sensitive while it runs, so its own writes make no edge to itself. Leave it out, with the reason `kind`, when it or a subroutine it calls reads a slot outside its sensitivity that another process writes. Use the same decision on all tiers (approved 2026-12-23, [proposal](../notes/comb-at-islands-proposal.md); it replaces the proof of the notification order of P15 M1).
- The first version leaves a process out of islands for any of the reasons below, and the analysis table records, for each process, its island or its reason codes. The codes are stable names. Widening the range later removes a reason; narrowing it would change expected values.

| Code | The process is left out because |
| --- | --- |
| `kind` | its kind is ineligible, a `comb-at` does not meet the conditions above, or its sensitivity has the triggers of an event (SIR_SPEC.md 7.1; added 2026-12-28 under the maintainer's standing approval) |
| `delay` | it has a delay |
| `mid-event-control` | it has an event control other than at its start |
| `side-effect-call` | it calls a subroutine with side effects. An output or inout argument that an automatic subroutine copies back to a local of its caller is not one (changed 2026-12-26) |
| `net-resolver` | it is a `cont` that carries `netResolver` (SIR_SPEC.md 7.1) |
| `heap-value` | it reads or writes a value on the heap: a string, a dynamic array, a queue or an object |
| `system-task` | it calls a system task. Counting bits with `$countbits`, `$countones`, `$onehot`, `$onehot0` or `$isunknown` (20.9) only reads its operands and does not count (changed 2026-12-26) |
| `dpi` | it calls a DPI subroutine |
| `report-queue` | it queues the calls of deferred immediate assertions (SCHEDULER_SPEC.md 15). A report of a unique or priority violation does not count (changed 2026-12-26) |
| `override-target` | it writes a slot that a procedural `assign` or `force` may target |
| `program` | it belongs to a program |
| `scc` | analysis without feedback iteration excludes a strongly connected component. Normal simulation analyzes feedback with iteration enabled. |
| `runtime-index` | a range it writes, or reads as sensitivity, has an index known only at run time (until the iteration of UNSPECIFIED_BEHAVIOR.md A7 is implemented) |
| `unknown-entry` | its entry in the analysis table is missing or stale |
| `codegen-unsupported` | on tier 2 only: a regular generation rejection keeps this member on tier 1 |

### Dependency graph, islands and level order

- The nodes of the dependency graph are the candidates not left out. There is an edge from P to Q when, in the same time slot, Q reads as sensitivity a slot range that P writes. Ranges are compared bit by bit (UNSPECIFIED_BEHAVIOR.md A7). Writes by NBA make no edge.
- An island is made for each connected component of the graph. `ff` and `ff-plain` processes woken by the same trigger (a slot, its bits and an edge) go into one island.
- The level order is a topological order of the graph; ties are broken by SIR process number. The same SIR and the same options give the same table, byte for byte.
- On both tiers, eligible strongly connected components iterate until they settle, up to `--max-scc-iter` (UNSPECIFIED_BEHAVIOR.md A6, CLI.md 2.6).
- No slot is removed or merged: every slot keeps its storage.
- A missing or stale entry of the analysis table means unknown (the SIR v1 proposal, D6), and such a process stays out of islands (`unknown-entry`).

### Island execution on tier 1

- An island is registered with the execution kernel as one process; its members are not registered on their own (SCHEDULER_SPEC.md 11).
- It wakes when a slot range that a member reads as sensitivity, and that is written from outside the island, changes, or when the trigger of an `ff` or `ff-plain` member happens (SCHEDULER_SPEC.md 4.3).
- One wake-up evaluates, once each and in level order, the members whose inputs changed and the downstream members whose inputs those writes changed.
- A member's body runs on tier 1's interpreter as it does outside islands.
- In the first version, writes inside an island go through the kernel's ordinary writes, so processes waiting outside the island, waveforms and VPI callbacks see changes on the same path as without islands.
- NBAs of `ff` and `ff-plain` members are queued in the kernel as usual. Members woken by the same trigger are evaluated in the order they started to wait (SCHEDULER_SPEC.md 4.3), so the order NBAs are issued in does not depend on islands.
- The steps at time 0 do not change (SCHEDULER_SPEC.md 6.1).
- Nothing takes a process out of an island while the design runs; forms that would need it are left out by the reasons above.
- Race exploration mode (`--race-check`) does not perturb the order inside an island (SCHEDULER_SPEC.md 11).
- The stage 3 default switch for `ff` and `ff-plain` islands was approved on 2026-11-23. `--disable-pass=islands` selects execution without islands (CLI.md 2.3).

### Native execution outside the initial island subset

- A top-level ordinary combinational process with a fixed, unguarded sensitivity list may use a generated body. It retains its own process identity, its original first wait and re-arm time, and its place in notification order. The same body runs in the VM when generation is unavailable.
- A generated region may combine multiple RTL bodies only when analysis can establish that no omitted intermediate evaluation is observable. This includes time-zero startup, clock and reset edges, blocking updates, NBA order, the values seen by other processes, host access, and diagnostics and limits. The source SIR and the identity of its named objects remain available. An unknown fact or an observer that invalidates the proof selects the existing execution path.
- Both the testbench and the design come from the supplied input. For a generated region, tier checking must compare its boundary writes and NBAs, their order, and the observable state at each scheduler boundary against the original processes. The throughput comparison uses the same testbench, firmware, state mode, and simulator options as the reference run.

### Counted loop variables in ordinary combinational bodies

- A generated top-level fixed-sensitivity combinational body may keep one
  whole 32-bit four-state counted-loop variable in local storage during one
  execution. The verified loop must be bounded and non-nested. Analysis
  establishes that accesses to the named slot belong only to that body,
  including alias, subroutine and sensitivity uses. Its own wait must be
  disarmed while the body runs. Any other possible access to an intermediate
  value uses the ordinary write path.
- Before taking the optimized path, the runtime verifies eligibility for
  the current execution. Glitch recording configured for the run, including
  startup before the dump opens, race observation, VPI, holds and live
  observers of the slot select ordinary writes.
- The SIR slot and its identity remain available. The final value is
  published through the counted-slot service (RUNTIME_ABI.md 4) before the
  body returns. Branch checkpoints and the order of all other writes and
  NBAs are preserved. PerfCount records the original logical writes and
  value changes, including when the final value equals the initial value.
- In tier check, the optimized local computation is run against the VM
  trace. Each logical counter write is checked at its original position,
  and the final value and logical counts are checked separately at commit.

### Locals, counted loops and wide values (P15 M3)

Approved on 2026-12-26 ([proposal and result](../notes/native-body-locals-proposal.md)).

A generated body that never waits may hold the locals of its process frame
when each is one integral value of at most 64 bits that is neither
read-only nor captured, and when only the body itself reaches it: by loads
and stores of the whole, and by stores of a part, also at a place that is
known only at run time (`store.bits`, VALUE_SEMANTICS.md 3.11). In a level
function the locals belong to the call.
In a body that runs alone they stay in the frame of the activation, and the
tier check compares them after the body.

Such a body may loop. Each cycle of its blocks is then a loop with one
entry, the header, and one edge back to it, from the latch:

- The header tests the counter, and one branch of the test leaves the loop.
- The latch steps the counter, and nothing else in the loop stores it. No
  instruction of the body stores a part of it.
- The generator finds the number of rounds by following header and latch
  from the value that the counter has before the loop. Every other value in
  the test and the step is a constant, a part of one, or an operation over
  such values without an unknown bit; it has the value that `valsem` gives.
  A loop of more than 4,096 rounds stays on the VM.

Loops can be nested, and a statement can leave a loop or a round early: the
number of rounds is an upper limit. The counter can also be a 32-bit
four-state module variable under the conditions of the previous section,
for one loop of the body.

A value above 64 bits may be loaded, stored, assigned and passed to a
block, also as an element or a part at a run-time place. It may be
concatenated, replicated, extended, truncated and converted between the
state domains, selected by the conditional operator, combined bit by bit,
and compared for equality. It may also be added, subtracted, multiplied,
negated, shifted, compared for order, reduced to one bit, used as a truth
value and, up to 4,096 bits, divided. Any other operation on such a value,
such as a power, keeps the body on the VM.

A generated body may count bits (20.9) in a value of any width, also with
a control bit that is known only at run time. Approved on 2026-12-26
([result](../notes/native-functions-proposal.md#division-and-bit-counts)).

### Violations of unique and priority, and the items of casez (P15 M3)

Approved on 2026-12-26 ([proposal and result](../notes/native-violations-proposal.md)).

A process that reports violations of unique, unique0 or priority may join a
static island and may have a generated body, also one that waits. The body
calls service 25 (RUNTIME_ABI.md 4.3) with its process and the number of
the `report.defer`. The VM and the service queue the same report through one
function, with the time, the assertion control and the flush points of
SCHEDULER_SPEC.md 15.3. A generated function that reports violations gets
the process from its caller.

The kernel discards the pending reports of the members that a level
function is about to run. The function of a feedback loop repeats its
members itself, so none of them may report, also not in a function that it
calls. Such a member runs alone.

An island can leave out an evaluation that runs without islands: that of a
process whose inputs changed and changed back. A violation that this
evaluation would report again is then not repeated (UNSPECIFIED_BEHAVIOR.md
A8). Tier 1 and tier 2 give the same reports in the same order.

`--tier-check` compares the violations of a body, by number and order, with
those of the VM, in generated bodies and in level functions.

A generated body matches the items of `casez` and `casex` (`match.mask`) of
any width, with the meaning that `valsem` gives.

### Functions (P15 M3)

Approved on 2026-12-26 ([proposal and result](../notes/native-functions-proposal.md)).

A generated body that never waits may call a function or a task that is
generated too. A subroutine is generated when all of the following hold:

- It is automatic, belongs to no class and never waits. It does not call
  itself, directly or through others.
- Its arguments are `input`, `output` or `inout`. They, its result and its
  locals are integral values of any width, and none is an unpacked array.
- It names no signal. Its values come from its arguments and from
  constants.
- The number of rounds of each loop is known by the rules of "Locals,
  counted loops and wide values". One call takes at most 65,536 SIR steps
  with the functions that it calls, and the subroutine has at most 3,072
  instructions.
- The generator supports each of its operations, and each subroutine that
  it calls is generated.

An `output` or `inout` argument of the call must be a local of the caller.
The function copies such arguments back when it returns, in the order of
the parameters (IEEE 1800-2023 13.5). At each call, a local that is not an
input begins with the default of its type (SIR_SPEC.md 3.2).

When a call passes a constant above 64 bits, or a part of one, to a
parameter that the subroutine only reads, that constant belongs to the
generated function. A loop can then count up to a member of a
configuration. A call with another constant uses another generated
function.

In a body that runs alone, its functions take the interrupt checkpoint at
their branches, as the body does (RUNTIME_ABI.md 4.4). In a level function
they take none.

### Tier 2, first version

- The initial implementation generated only island members. Tier 2 also accepts the fixed-sensitivity processes described above. The remaining processes run on tier 1 with the same execution kernel.
- Generated code follows "Rules of C++ generation" and "Floating point" above.
- Apply the member-level fallback below on rejection and record `codegen-unsupported` for each member kept on the VM. It is not an error.
- In four-state mode, eligible islands can select a generated two-state body when their input guard establishes known values. Explicit `--state=2` selects approximate simulation for the run.
- The order of evaluation inside an island and the number of evaluations of each member are the same as on tier 1's island execution.
- `--tier-check` compares every island evaluation of tier 2 with tier 1's island execution (CLI.md 2.3). The operations of generated code are cross-checked with `valsem` (CLAUDE.md).
- The driver builds each generated translation unit as an independent C++20 shared module with exceptions, RTTI and floating-point contraction disabled. It invokes one compiler executable with an argument vector. The generated module obtains its kernel operations from the model activation's C table. Before registering an entry the driver verifies the ABI version, canonical SIR digest, required services and frame layouts.
- The cache key covers every item in RUNTIME_ABI section 2. A build uses a private temporary directory on the cache filesystem and publishes the finished module atomically. Concurrent runs can reuse a completed entry. A failed build never publishes a module.

The optional P2 analysis tables have schema version 1. Their key contains
the SIR format version, SHA-256 of the exact canonical SIR including its final
LF, schema version, target/layout ID, versioned producer ID and SHA-256 of the
producer's deterministic pass/options bytes. A consumer derives the expected
key from its current run. Within one run, the design digest is computed at most
once, from the canonical text streamed into SHA-256 with no size limit, and
every consumer of that run compares with that value. Tables that one VM run
makes and uses carry no design digest; a table that generated code, the native
cache or a library is checked against carries it (P7 W3, approved 2026-12-12,
[proposal](../notes/p7-w3-design-digest-proposal.md)). Implementation status
(2026-12-12): implemented; `analysis::designDigest` streams the text of
`sir::write1` into SHA-256, and `BoundTables::bind` compares with the run's digest. Unknown versions,
a mismatched key, invalid IDs, widths or dependency order discard the table.

Value rows are strictly ordered by site kind, body kind, row ID, block ID,
instruction ordinal and value position. A site identifies a slot, block
parameter, instruction result or an SSA/constant operand. A row records its
width, no-X evidence and preservation reason. Island rows are ordered by
process ID. Each records its island, level and sorted predecessor IDs. Every
predecessor belongs to the same island at a lower level. Missing tables and
rows mean unknown. Analysis results stay outside SIR. P3 supplies the analyses
and decides eligibility under the static-island rules. The checked in-memory
interface is [tables.h](../../src/analysis/include/kirimasim/analysis/tables.h).

## Two-version switching

Exact 4-state execution builds the regular generated version first.
With VPI inactive, `emitKnownModel` may generate bodies and guards for
eligible islands. It excludes designs with foreign reflection or
objects, strength nodes, net resolvers, module paths or synchronous
wait guards covered by the code generator's exclusion checks. The
scheduler selects the alternate at the start of an evaluation only
when both versions cover every member and all guarded input bits have
zero unknown masks. A failed guard selects ordinary 4-state code. An
island without regular generated entries runs on the existing VM path.

Explicit `--state=2` is a separate approximation for the whole run
and adds no guarded alternate module. Four-state declarations retain
their two-plane storage with X/Z normalized. The alternate guarded body
preserves exact 4-state behavior.

## Floating point

Approved 2026-10-19.

- **Rule:** the execution kernel, the VM, the rest of kirimasim's own code (`src/`, `tests/`) and the C++ that tier 2 generates are built with `-ffp-contract=off`, and without `-ffast-math`, `-Ofast` or `-funsafe-math-optimizations` (CLAUDE.md). Dependencies are not held to this. Math functions (`$sin`, `$exp` and the like) are left to the system's libm, so their last bits may differ between systems; that is the one exception to NFR-2 for reals.
- **Why:** an expression on `real`, an IEEE 754 double (6.12 of the standard), must give the same bits on every tier and OS (NFR-2). A compiler that fuses a multiply and an add into one FMA instruction does not round the product before the addition, so the result can differ in its last bit from the two operations done apart. Whether it fuses depends on the compiler, the target and the flags.
- **Checked 2026-10-19:** `double f(double a, double b, double c) { return a * b + c; }` was compiled with `-std=c++23 -S`, at `-O2` and at `-O3` (the two gave the same), and the output searched for FMA instructions (`fmadd` on arm64, `vfmadd` on x86-64). The machine was an arm64 Mac; the other targets were compiled with `--target`, not run.

| Compiler | Target | Without `-ffp-contract=off` | With it |
| --- | --- | --- | --- |
| Apple clang 21.0.0 | arm64-apple-macos | FMA (`fmadd`) | No FMA (`fmul`, `fadd`) |
| clang 22.1.8 (Homebrew LLVM) | aarch64-linux-gnu | FMA | No FMA |
| clang 22.1.8 (Homebrew LLVM) | x86_64-linux-gnu | No FMA (`mulsd`, `addsd`) | No FMA |
| clang 22.1.8 (Homebrew LLVM) | x86_64-linux-gnu, `-march=haswell` | FMA (`vfmadd213sd`) | No FMA |
| GCC 16 (Homebrew) | arm64-apple-darwin | FMA | No FMA |

- So the presets, which gave neither `-ffp-contract` nor `-march` until 2026-10-28, built for arm64 (macOS, or Linux on arm64) code that fuses where a build for x86-64 does not, and a result on `real` could differ between the two. Apple clang fuses by default (it defines `__FP_FAST_FMA`). Since 2026-10-28, `CMakeLists.txt` gives kirimasim's own code `-ffp-contract=off`, and `tools/check_release_flags.py` checks that every unit of `src/` and `tests/` in the release build has it, and none of `-Ofast`, `-ffast-math` and `-funsafe-math-optimizations`.
- With the flag, none of the 8,170 tests of the dev build changed its result on macOS arm64 with Apple clang 21.0.0 (checked 2026-10-28).
- **Not confirmed:** GCC and clang on x86-64 Linux, the compilers of the Linux CI jobs, with and without `-march` (to check: the same compile in a CI job); whether the macOS runner of CI (`macos-26`) is arm64 (to check: `uname -m` in a CI job).

## Mixed VM/native execution foundations (P4)

Starting from SIR v1, the kernel ABI, P3 static islands and `--tier-check`, verify the three foundations below through the normal execution path.

1. **Suspending calls across VM and native code:** generated C++ callers may invoke VM `automatic` tasks that preserve local values across `#delay` or event waits via the shared two-level call-frame chain, issue NBAs upon resume, and return to the generated caller with resume time, preserved values, return point and NBA order matching VM reference execution. The call-frame chain must also preserve per-activation isolation under concurrent `fork` suspensions and unwind cleanly without leaking frames or stale waits on `disable` / `disable fork`.
2. **Combinational intermediate-signal observability and fallback:** analysis explicitly records what intermediate signals are observed and when (supporting current event monitors, VPI and future SVA). Eligible unobserved segments may be evaluated in batch; whenever an intermediate signal has a static observer, receives runtime `force`/`release` or VPI intervention, or equivalence cannot be statically proven, execution falls back to the conventional path preserving 4-state transitions and event order.

3. **Fused evaluation and direct slot access.** Start with acyclic regions
   of proven order owned by one execution thread. Require live waits
   and propagation inside one Active queue entry. Dispatch dirty
   members inside one generated function. Reproduce the evaluation
   order and per-member counts and preserve the ordered writes and
   their values. Keep the ordinary path available for ineligible
   regions, cycles, unproven dependencies and dynamic observation.
   Retain the existing small combinational group path as a fallback
   through compatibility testing. Preserve time-zero entry and SCC
   iteration and limits.

A write to an observed slot uses the kernel at its original position.
Direct stores require proof that synchronous readers, including readers
of other intermediates or partial updates, see the same values. Group
zero-delay NBA issue from clocked members only in contiguous runs whose
order the kernel can prove (SCHEDULER_SPEC 4.3, 9.5, 13). Explicit 2-state
and known-value bodies may use width-correct integer locals when sign,
mask and width are proven. Move or combine termination, interrupt and
synchronous observation checks only with equivalent boundaries.

In ordinary `initial` and `always` bodies, admit the first generated
continuations across delays and simple event waits with verified frame
and wait targets. Use the existing VM fallback for unsupported cases
and the roadmap's normal entry points for acceptance and timing.

For `--tier-check`, compare fused and VM evaluations from the same
state. Compare member order, ordered logical writes and NBA effects,
transitions, waits, wakes and termination. Publish effects once.
Use the existing verification path if the shadow cannot be isolated.
The physical 2-state layout requires a separate review.

### Member-level fallback in a static island (P15 M1)

When regular generation rejects a member, keep that member on the
VM. Bind each eligible member to its regular generated entry at its
original place in the island. This includes a cyclic component even
when it contains a rejected peer, provided the kernel retains each
member's iteration, level and order. Never fuse such a component.
Retain the first rejection of each body. Keep the
entire affected island on the VM with a positive, nondefault
`--max-steps` limit or if the runtime cannot preserve the boundaries
below. The existing per-body instruction bound still applies at the
default limit.

A mixed island uses the existing kernel loop, with one binding selected
before each member starts. Keep the level order, dirty queue, wait and
wake order, cyclic iteration and its limit, interrupt checks, and NBA
issue and application order. Preserve the order and multiplicity of
writes and coverage hits. Publish each effect once. Keep fusion and
the guarded two-state alternate off for this island. Explicit
`--state=2` still selects two-state execution throughout the run.

In both state modes, compare VM, native and `--tier-check` on the same
saved SIR. Require the same output, ordered transitions including
glitches, termination and logical counters apart from execution-path
counts. With code coverage on, require the same file including zero-hit
points. Verify both generated calls and VM entries in the same island
and compare each member's evaluation count with the VM. Also test a
cyclic component with and without a rejected peer in the component,
a step limit that stops partway through a member, and a cyclic iteration
limit. Check the stopping position, diagnostic and visible prefix.

### Multiple regions, clocked members and CombAt (P15 M1)

A design may bind several fused regions. A process belongs to at most
one region. Record regions by deterministic ID in `--report-fusion`.
Keep the reference queue entry, member order, time-zero start, sensitivity,
re-arming and external notifications of each region. A common evaluator
may serve several disjoint sets of members. At each activation it uses
only the selected set's ready bits, dependencies, effects and trace.
Never combine two ready queue entries into one evaluation. The bounds
on service 19 apply to the whole descriptor. If membership, physical
ranges, order or observation cannot be verified, retain ordinary
execution for the affected region. Keep mixed islands out of fusion.

An ordinary `CombAt` process can take part only with a fixed sensitivity
and a proof that the original first wait, disarm and re-arm points,
including the order of synchronous observations, are preserved.
Retain the process's own identity. A dynamic wait or an unproven
dependency takes the existing scheduler path.

For clocked members, group only contiguous zero-delay NBA issues with
no intervening producer or observable effect (SCHEDULER_SPEC 13).
Capture each value, target and index at the original Active position.
Apply each write, including repeated writes to the same bit, at its
own position in NBA order. On a failed precondition publish the
completed prefix once and use the ordinary path from the first
unissued assignment. Keep ambiguous overlaps, delays, event captures
and region changes on the ordinary path.

Test two independently active regions, an observer of one region,
concurrent and staggered triggers, overlapping NBAs and interruption.
Compare ordered effects and coverage with the VM at the same island
setting. Require actual fused member evaluations in each eligible
region and verify the fallback counts for negative controls.

### Level functions in a static island (P15 M1)

When whole-design fusion does not apply, group the qualifying members of
one island and level, in process order, into generated functions of at
most 64 members. Clocked members and members of feedback loops form
functions of their own. A level runs its plain functions first, then the
clocked ones, then those of feedback loops. A qualifying member is a
`cont`, `comb`, `comb-at` or `ff` that

- has a generated body, which may keep locals and call functions. The
  number of rounds of each loop has a constant bound, and one evaluation
  takes at most 65,536 SIR steps. A clocked member records at most 4,096
  assignments and 16,384 words of values above 64 bits in one evaluation;
- reports no violation of unique or priority, if it belongs to a feedback
  loop;
- waits for fixed ranges without a guard: a clocked member for edges
  only, any other member for changes only. A range marked `twoState`
  (SIR_SPEC.md 7) does not qualify, as the marks compare stored bits;
- names only integral signals of at most 4,096 64-bit words;
- writes no range it waits for, if it is a `cont`.

A clocked member qualifies when it writes only with nonblocking
assignments without a delay, and when at least four such members of the
design wait for one of its trigger slots.

A store in a level function may update the slot and mark the woken
members itself only when all of the following hold. Any other changed
value goes through the kernel at that point.

- The slot has one element of at most 64 bits. It is a variable, or a net
  that verified SIR writes with an ordinary store.
- The Active queue is empty, or the last work in it is a batch of the
  same island and no other batch of the island waits. That batch then
  takes the marks.
- Every wait on the slot belongs to a level function of the same island.
  When another observer registers on a slot, use the kernel for that slot
  from then on.

The kernel may treat a slot of several words or elements in the same way
when a level function or a recorded assignment gives it a value, under
the other two conditions. It takes the members to mark from their
registered waits, by the words and the elements that change. Approved on
2026-12-26 ([proposal and result](../notes/wide-slot-marks-proposal.md)).

The kernel may also mark the members that a change from elsewhere wakes:
from a process or a member outside the functions, an assignment, or a
function of another island. The last condition above holds for the slot,
and the marks go to the batch that the members would join. When Active
holds other work, that batch is a new one or the last work in Active,
and no other batch of the island waits. The present batch takes no such
mark for a member of a feedback loop, and no batch does while a loop is
under way. Wherever a mark is for a later batch, leave out a member that
already waits to run in the present one.
Use the marks for later batches, and those for changes from elsewhere,
only for an island with at least eight members in level functions.
Approved on 2026-12-26
([proposal and result](../notes/later-batch-marks-proposal.md)).

Keep the reference order of members, levels and waits. Evaluate members
outside the functions at their own place. A member does not wait while it
runs, so its own stores do not wake it.

In a feedback loop, keep the rounds of the ordinary path. A round
evaluates the woken members in process order. A store wakes a later
member for the same round and an earlier one for the next. Let a member
that waits for a later round when the functions take over, or that a
kernel write wakes for another round than the current one, run from the
island's queue at its place. Evaluate the last two rounds that
`--max-scc-iter` allows on the ordinary path.

A clocked function changes no slot. It records each nonblocking
assignment, with its value and its place, in the order of the statements.
The kernel does the rest at the positions of the reference algorithm:

- **Wake.** When the clocked members that wait on a slot belong to one
  island and wait for edges of one bit, a change of the slot may wake them
  together. They run in the order of their waits. One call takes only
  members that are consecutive in this order and ascend in the function.
  Another process or island can wait on the slot too. What its wait wakes
  runs after the members that waited before it and before those that
  waited after it, so no call holds members from both sides. The ordinary
  path handles a slot on which a wait with a guard is registered, and a
  further edge of the same kind while a member still waits to run.
- **Issue.** The recorded assignments are issued in the order of the
  calls. Consecutive ones may share an event of the NBA region.
- **Apply.** They are applied in issue order. Each counts as one event,
  for `--max-slot-events` too, and the run can end between two of one
  event. An assignment may mark the members it wakes under the conditions
  of a store, when no other work of the island waits in Active.

Use the ordinary path at time zero and whenever an observer, a held
value, race exploration, parallel evaluation, code coverage or a
wall-clock limit is active. Do the same for a batch that starts while
other Active work waits and fewer than four of the island's members are
awake, none of them by a mark; this choice changes no value, order or
logical counter. Keep
every logical counter. Look at an interrupt before each level function;
its members are complete when the run stops. With `--tier-check`, run
the function on a private copy, compare each write, value and mark in
order with the VM, and publish only the VM's effects. Compare the
assignments of a clocked member in the same way.

### First generated caller of an interpreted waiting task (case 1a)

Version 1 of service 22 (RUNTIME_ABI 4.3) covers a verified ordinary
`initial` caller with a direct `call.task` into a VM `automatic` task.
The first slice admits packed integral value inputs up to 64 bits, a fixed
delay or simple slot edge, and a normal return. Eligibility covers every
reachable caller segment, its live values and its return target. Choose
the VM before any effect for unsupported signatures, caller control flow
or frame lifetimes. Keep task locals and wait registration on the VM side.

In `--tier-check` compare caller segments starting from identical state.
At the call compare ordered writes/NBAs, the call site, converted input
cells, live frame values and return token. Stop the shadow at the transfer.
The committed VM runs the callee and registers its wait once. At return,
compare the generated caller suffix against the VM suffix from the same
post-task state through its next boundary, including status and the ordered
effects. A mismatch fails the check; only the committed run publishes.
Reference tests compare the time, local value and overlapping NBAs across
both waits and state modes. Require real generated entries before and
after suspension in separate normal and comparison runs. Also exercise
wrong service version, invalid site/token or argument count, no-argument
calls, cancellation and independent Contexts.

### Ordinary bodies that wait in generated code (pillar 1)

Changed on 2026-12-26 for P15 M3
([proposal and result](../notes/shared-bodies-proposal.md)).

**Scope.** Generated code and the VM may share a body when its process row
is an `initial`, a top-level `always` (kind `general`) that is not armed
before start, or a fork branch. Each basic block then runs either in
generated code or on the VM. The VM keeps a block that

- has an instruction or an operand that the ordinary generator does not
  support. System tasks, scope markers (disable targets), `disable`,
  `disable fork`, fork, `wait.fork` and task calls are among them;
- ends in a wait that is not admitted. Admitted are `wait.delay` with a
  constant delay that fits in 64 bits after the SIR conversion (X or Z
  gives zero), and `wait.event` with exactly one item: a slot range at a
  fixed position with any edge, without `iff`, expression watch or named
  event. Of several waits with the same continuation block only the first
  is admitted;
- reads or writes a local that is not integral, is read-only, holds a
  captured value or belongs to an activation of its own (SIR_SPEC 5.2);
- hands a temporary or a block argument to a block of the other tier.

A body that calls a waiting task and has only integral scalar locals keeps
the rules of case 1a.

**Entries.** A body has three kinds of entries: its first block, the
continuation of each wait, and the head of each loop that has a round
without a wait and without a block of the VM. A head is the target of an
edge that goes back in a depth-first walk from the other entries in block
order. The blocks an entry reaches without passing a wait or a block of the
VM form its segment. A head is always generated. Another entry is generated
when the VM does not keep its first block and its segment goes on to no
block of the VM. If it does, the entry is generated only when the body comes
back to it and the segment has at least 12 instructions. The VM runs every
other entry. A body with at least one generated entry is generated. Choose
the tier of each block and entry when the model is built, before any effect;
it does not change during the run.

**Execution.** At a wait the body stores one plus the continuation block
as its continuation, registers that wait once through the base table
(`wait_delay` or `wait_event`) and returns `KIRIMA_WAITING`; no effect
follows the registration. On wake the host resumes the same activation in
the same process, thread set and dispatch. A zero delay resumes in the
Inactive region, as on the VM. Kill, `disable` of an enclosing fork group
and `disable fork` cancel the wait and dispose the activation once
(RUNTIME_ABI 4.3).

Where generated code goes on to a block of the VM, it stores one plus that
block as its continuation and returns `KIRIMA_DONE`, and the host lets the
VM run on from there (RUNTIME_ABI 4.3, service 26). The VM runs up to a wait,
the end, the head of a loop that is generated or the return of a task to a
generated entry, and hands the body back there. Both tiers share the frame and the resume position, so every value is
in place. The generated function has no case for an entry that the VM runs
and returns `KIRIMA_ERROR` for its token.

Generated code counts the SIR instructions that it runs, those of the
functions it calls included. At the head of a loop it hands over to the host
when it has run as many as the host allowed, 4,096 or more. The host adds the
count to that of `--max-steps`, looks for an interrupt and goes on. When the
next call could pass the limit, the VM runs the body, so that the error names
the same instruction as without generated code. A shared body and the
functions it calls take no checkpoint at a branch.

**Checking.** Under `--tier-check` compare one generated entry at a time from
identical state. The VM runs up to the first wait, end, head of a loop or
block of the VM, and generated code stops there too, since the host allows it
no instructions. Compare ordered writes and NBAs, frame values, the number of
instructions, the boundary and the continuation. At a wait also compare its
kind, the delay in ticks or the item (slot, elements, bits and edge). Only
the committed VM registers the wait; the shadow records it. A mismatch fails
the check. Entries that run on the VM are not compared and count as VM
entries.

Acceptance replays VM, native and native with `--tier-check` in both state
modes. It covers every form of loop in every place of a test bench, with and
without waits, reports and calls inside; X/Z locals, wide locals and local
arrays handed across a change of tier in both directions; overlapping NBAs
within and across processes; a `#0` resumption; cancellation, and a body that
another process disables while it waits; independent Contexts; the limit of
steps and an interrupt in an endless loop; and random test benches.

### Ordinary generated blocking variable stores (P4)

**Scope.** Decide at each blocking store in the original instruction order.
Admit a packed integral variable whose physical element is at most 64 bits,
with fixed element and whole width or an in-bounds fixed slice. Verify the
alias mapping and exclude nets, driver backing, NBA and dynamic selections.
Multiple outputs, ordinary CombAt dispatch and membership in a cycle do not
affect this per-site decision. Evaluate RHS and address exactly once.

**Equality.** Use the ordinary ABI input *after assignment conversion*. Expand
the whole-element width sentinel first. Let M contain exactly the selected
destination bits; handle a width of 64 without shifting by 64. Align the
right-justified source planes to M, merge them into the old element and keep
all unselected bits. For four-state storage compare both a and b, including
the distinction between X and Z. In approximate `--state=2` on a declared
four-state element, first use `a = a & ~b, b = 0` for the source, then merge
and compare both resulting planes to storage. For a declared two-state
element compare its single plane after conversion. On equality charge exactly
one `slot.writes` with the normal counter semantics. On difference or decline,
hand the original arguments to the canonical write while the old element and
counts are intact. Preserve `slot.changes`, wake and registration counts,
SCC iteration accounting, and the return/stop prefix.

**What v1 can bypass.** For the ordinary path, Scheduler::write first rejects
strength ownership and routes a marked held slot through its backing value
(force or procedural assign). In writeRaw, begin() and catch-up of the slot
tables precede the narrow comparison. Once those prerequisites hold, equality
increments slot.writes and returns false before storage, dirty/SCC accounting,
observer matching, notification, tracing or queue activity. A registered edge,
iff, monitor, VPI callback, waveform/glitch recorder, race inspection, clocking
or module path therefore adds no v1 veto. Registering or removing an observer
does not invalidate v1. An ABI or checker trace of the *attempt* is a separate
contract; it still includes equality.

In addition to the static scope and verified address above, use the canonical
write for uninitialized/undersized tables, marked held storage (even if no
override is currently active), strength ownership or an invalidated binding.
Widths over 64 use the canonical path. V1 leaves all changed writes to that
path at their original position. A later version that stores a *changed*
value directly needs a separate observer policy and observation-generation
review before implementation.

**Acceptance on the existing kernel first.** Call Scheduler::write directly
on a ready, non-held, non-strength-owned integral variable. Snapshot the
element, every counter, armed waits, queues, observer and trace outputs.
For equal full and partial writes require false, exactly slot.writes +1 and
no other difference. Cover both planes, X/Z, approximate two-state collapse,
unselected bits and width 64. Exercise edge/iff, monitor, ordinary and glitch
dumps, VPI, race and SCC diagnostics; a real subsequent transition must still
trigger the expected observations in order. Compare a run with the equal write
to one omitting it at the same time to isolate pre-scheduled output. Negative
controls exercise pre-init/table growth, held-base updates and strength errors.
Repeat with v1 active and verify the admitted/declined paths.

Keep the existing post-write ending test and SIGINT/checkpoints in the W-only
control. Direct RHS reads and a cheaper post-write ending test have independent
experimental controls. Every variant must observe termination at the same point.

In `--tier-check` exercise admitted W on private state. From identical inputs
compare the generated and VM ordered attempts (including equality), element,
slice, RHS, normalized old/new planes, counters, observation/queue order and
stop point. Replay synchronous observer effects needed by a following read or
stop, or use the existing isolated check for that evaluation. Report the actual direct/declined path
separately from semantic agreement. Publish once via the reference path.
Overflow, incomplete traces or a mismatch fail the check. Execute modules
contain no recording code.

### Continuous assignment to an ordinary single-driver wire in a fused region

The first direct-Wire path may replace the storage and local notification of an
immediate continuous assignment only after proving all the conditions below
from verified SIR, the bound physical layout and the current observation state.
If the available records cannot establish a condition, keep the ordinary write
at the same point in the evaluation order. Do not infer eligibility from an RTL
name, the number of writer processes alone or an unset multi-driver flag.

- Admit only a packed integral scalar slot of kind `Wire` (one element, full
  fixed width supported by the evaluator). Preserve width, 0/1/X/Z, initial
  net value and state-mode normalization exactly as on the ordinary path.
  Exclude tri, resolved wired types, pulls, supplies, uwire, charge storage,
  switch networks and user-defined resolution from this first path.
- Resolve every view, port and writer to the physical net and bit range. Prove
  exactly one unconditional, full-width physical driver from the continuous
  assignment and no competing source during its lifetime. Driver slots, net
  resolvers, implicit drivers and dynamic or overlapping destinations must be
  accounted for. Reject multiple drivers even if their bit ranges are disjoint.
  A part-select of a wider net or a dynamic index is ineligible.
  In a level function a part, also one at a run-time position, is eligible
  when verified SIR writes it with an ordinary store.
- Require ordinary default drive strength and no strength observation or
  propagation, strength edge, resistive path, charge or separate resolution
  state. The stored value and the outcome of driving Z must equal ordinary
  single-driver resolution. A value comparison alone cannot establish this
  for a strength-observable net.
- Require immediate Active-region semantics with no source, net, driver,
  gate or module-path delay, pending transition, pulse filtering or scheduled
  delivery. Treat an explicit zero delay with a scheduling boundary as delayed.
  Preserve initialization and logical evaluations at time zero.
- A one-way port connection is eligible only if elaboration and the full
  alias map prove the same physical footprint, a unique driver, ordinary
  conversions and the same propagation and observation points. Preserve the
  port process if it is a separately scheduled step. Inout/ref, bidirectional
  primitives, external drivers or unresolved/collapsed connectivity without
  such proof use the ordinary path.
- Rule out force/release targets, active or pending overrides, deposits and
  foreign writes for the borrowed interval. Validate live observation,
  including dynamic subscriptions, synchronous guards reading other slots,
  strength callbacks, waveform glitches and port/module-path observers at the
  original write position. Fall back before borrowing if an observer, a
  competing wake or a delayed effect could intervene. End any borrow before a
  host callback. Never replay already published writes.
- Preserve every attempted write (including equal values), changed-bit
  notifications, wait order, logical counters and the completed prefix on
  SIGINT. In checking mode compare ordered physical destinations and old/new
  planes against the live VM, with only the VM publishing effects.

Acceptance includes full-width 0/1/X/Z and repeated writes, a proven one-way
port and a late observer. Negative cases cover disjoint and overlapping
drivers, pulls/strength-only changes, delayed pulses and explicit #0, force
and release, a bidirectional alias and a port-width conversion whose timing
is unproven. Check values, visible transition order, counters and which
execution path actually ran in each state mode against the VM.

### DPI-C calls and observation

Processes that call imported C functions use the VM call boundary in both tier selections. Executable context imports can observe or change reflected signals through VPI, so the existing VPI observer rules apply when their library is loaded. Loading an ordinary DPI library for scalar computation or command-line queries preserves eligibility for otherwise independent native processes and islands.

A host adapter for DPI-C exports exposes only the C names declared by the design. The active Context owns dispatch into the SV body. Both VM and native callers reenter the same simulation scheduler.

## Line and branch coverage (P12 M2)

Execute each SIR `code.hit` once at its original position in the ordinary
VM, islands, generated bodies and fused regions. Preserve slot accesses,
sensitivity, waits, time, random streams and evaluation order. A probe
alone does not exclude a body from generation or fusion. Record each
actual visit even when the intermediate value has no storage. For `?:`
use the existing one-bit value. On unknown record true then false.

Generated code uses service 23 of RUNTIME_ABI 4.2. On a missing capability
or failed precondition fall back before any effect. Never replay an
executed prefix. On interruption, wait, disable, error or early finish
keep only the hits reached. Do not repeat an entry on resumption.

With `--tier-check` compare the ordered point indices for each evaluation
against the reference. Use private records for the comparison. Only the
actual execution updates user counts. Detect missing or reordered hits
even after saturation. When disabled, emit no coverage calls, buffers
or service requirements.

## Toggle observation (P12 M3)

Treat each measured binding as a time-slot-end observer. Preserve its
value through generation and fusion or use the existing fallback before
effects. Include bindings in the design digest and cache identity. Only
the kernel samples committed values, once, also during tier checking.
Use no new generated service. With toggles off allocate no previous
values for toggle bindings and sample none of them.

## Expression coverage (P12 M4)

Execute each `code.expr` once at its original position in the VM,
islands, generated bodies and fused regions, with the term values the
program computed. A probe alone does not exclude a body from generation
or fusion. Turning a logical operation into a bitwise one stays allowed;
the kernel derives skipped terms by the language rule. Fall back before
any effect; never replay a prefix. With `--tier-check` compare the
ordered expression indices and term states. When disabled, emit nothing.

## FSM observation (P12 M5)

Treat each FSM binding as a time-slot-end observer, as toggle bindings
are. Preserve its value through generation and fusion or use the
existing fallback before effects. Include bindings in the design digest
and cache identity. Only the kernel samples committed values, once, also
during tier checking. Use no new generated service. With FSM coverage
off allocate no previous values for FSM bindings and sample none of
them. With both off run no sampling pass.

## Event variables and `wait_order` (P16 M2)

A body that contains `wait.order`, or that stores into an event variable,
runs in the VM (approved 2026-12-19). The other bodies of the design keep
their native execution.
