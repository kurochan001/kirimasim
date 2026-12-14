# P3–P7 Roadmap Revision

[日本語](p3-p7-roadmap-revision.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-26. Follows the earlier [phase renumbering (2026-10-24)](phase-renumbering.md) without altering historical approval records, release-time notes or execution tier numbers (Tier 1 = VM, Tier 2 = generated C++, Tier 3 = optional JIT).

The P4 performance amendment was approved on 2026-11-27. [Approval scope and design](p4-performance-proposal.md)

Amendments from the review of the way forward from P4 were approved on 2026-11-29. [Approved items](#amendments-2026-11-29) · [Next tasks and decisions](#next-work)

A plan for code coverage of the design, P12, was proposed on 2026-11-30 and is not yet approved; the maintainer chose its place in the order the same day. Functional coverage stays in P5.5. [P12 plan](p12-code-coverage-plan.md)

A plan for working with the Surfer waveform viewer, P13, was proposed and approved on 2026-11-30, with its order: M1 right after P8 M1, M2 after P8 M3, M3 after P9 M5, M4 after M3. [P13 plan](p13-waveform-viewer-plan.md)

A plan for schematics, tracing and an integrated debug view in VS Code, P14, was proposed on 2026-12-01 and is not yet approved; its place in the order is not chosen. [P14 plan](p14-integrated-debug-plan.md)

The [P15 plan](p15-fewer-events-plan.md#order-and-dependencies) for synchronous RTL with less event work was proposed on 2026-12-02 and approved on 2026-12-12. It keeps P7's speed targets. The [M0 measurements](p15-m0-measurements.md) are published. The order chosen on 2026-12-02 places M1 and M3's F4 and F6 after P12 M2, F5 after P5.2, M2 after the design of the observers for P5.4–P5.6, and M4 before P7's final RTL tuning.

The [parallel execution plan](p6-parallel-execution-plan.md) was proposed on 2026-12-02, moved from P6 to P7 on 2026-12-06 and approved on 2026-12-07. Its study starts after P15 M2. Whether implementation follows depends on the entry criterion approved on 2026-11-29.

A plan for switch-level modeling, module paths and timing checks, the part of P6 that does not wait, was written and approved on 2026-12-05. It adds `trireg`, net delays, SDF back-annotation and VPI for paths and checks to P6. [P6 plan: switch-level modeling, module paths and timing checks](p6-timing-plan.md)

A plan for embedding (`lib-create`), the part of P6 that compiles a part of a design into a library that another simulator calls through DPI-C, was written and approved on 2026-12-06. [P6 plan: embedding (`lib-create`)](p6-embedding-plan.md)

The maintainer judged P6 complete on 2026-12-06 with its timing plan, released as 0.6.0. Its parallel execution and embedding parts move to P7, with the P8 preparation items 6a and 6b and what the P9 and P11 plans ask of P6 (a barrier before a pause in parallel execution, and snapshots only after it). [P6 timing plan](p6-timing-plan.md)

On 2026-12-07 the maintainer returned the embedding part to P6, with the P8 preparation items 6a and 6b: it was written for P6, and its five milestones met their exits and were released in 0.6.1, a patch release of 0.6. P7 keeps UVM and testbench performance, the final tuning of RTL speed, and parallel execution with what the P9 and P11 plans ask of it. [P6 embedding plan](p6-embedding-plan.md)

The embedding plan, the first of those parts to finish, met the exits of its five milestones by 2026-12-07 and was released as 0.6.1, a patch release of 0.6, as it was written for P6. [Embedding plan](p6-embedding-plan.md)

The maintainer judged P4 complete on 2026-12-01, at `d7700a67`. [Exit record](p4-exit.md)

The maintainer started P5 on 2026-12-02. A plan that breaks P5 into work items, with the decisions it needs, was written and approved the same day (items 1 and 3 to 16 of its decisions, as recommended; the licence review stays with the maintainer); the approved scope below does not change. [P5 plan](p5-plan.md)

The five [P7 UVM work items](p7-uvm-baseline.md) are implemented on `main`. The [SPI measurements](../BENCHMARKS.md#p7-spi-avip) compare source and saved SIR within kirimasim. Timing against another simulator still requires equivalent runs. The conditions for judging P7 complete are in the [P7 exit proposal](p7-exit-proposal.md), approved on 2026-12-15: P7 closes on its own gates (PERFORMANCE 2), with no open bug issue, without waiting for P15 M2 to M4 or P12 M4 and M5.

## Phase mapping

| Previous | New | Scope and exit criteria |
| --- | --- | --- |
| P0–P2 | P0–P2 | Unchanged; inherit existing completion judgments. |
| P3 | P3 | Establish Tier 2 C++ compiled execution and meet practical RTL speed targets on Ibex/CoreMark. |
| — | P4 | Deliver suspending calls, intermediate-signal observation and fused static-island evaluation, with eight acceptance cases and a four-state Ibex runtime limit. |
| P4 | P5 | Deliver the testbench milestones below. |
| P5 | P6 | Broader switch-level modeling, module paths, timing checks and embedding (`lib-create`). |
| — | P7 | Optimize practical UVM and testbench workloads, evaluate parallel execution and finish RTL tuning. |

## P3 speed targets and measurement protocol

Speed ratios are defined uniformly as `(reference simulator runtime) / (kirimasim runtime)` (larger is faster).

- **P3 exit criterion 1:** Ibex/CoreMark 4-state native >= **3.0x** Icarus Verilog (`vvp` runtime).
- **P3 exit criterion 2:** Ibex/CoreMark 2-state native >= **1%** (0.01x) single-threaded Verilator (runtime within 100x Verilator).
- **CVA6 synthesis view:** tracked continuously with **0.2%** of single-threaded Verilator as the next improvement target (not a P3 pass/fail gate).
- **P3 measurement protocol.** Match CRC and final cycle count on the same host with identical RTL, testbench, firmware and iterations. Compare at least five warm runs per engine after compilation and cache preparation, and record versions, revisions, compilers and effective options.

Release 0.3.0 met the two P3 thresholds. The [exit measurements](../BENCHMARKS.md#p3-performance-targets) give the results and the [validation record](../VALIDATION.md) links the release CI.

## New P4 scope and acceptance tests

Starting from SIR v1, the kernel ABI, P3 static islands and `--tier-check`, deliver three pillars through the normal execution path and verify the eight acceptance cases below. Full AOT coverage of SIR and full UVM execution remain later work.

1. **Suspending VM/native calls:**
   - **1a (Basic suspend/resume + NBA):** an `automatic` task preserving local values across `#delay` or an event wait and issuing an NBA upon resume, including at least one path called from generated C++ into a VM waiting task, checked against VM reference execution (resume time, preserved values, caller return point, NBA order/result) and confirming native path execution.
   - **1b (Concurrent multi-frame wait via `fork`):** two concurrent invocations of the same `automatic` task suspending with distinct local values and resuming in reverse order to verify call-frame isolation.
   - **1c (Mid-wait `disable` / `disable fork`):** aborting a suspended call chain spanning generated C++ and VM frames to verify clean unwinding, wait cancellation and zero leaks.
2. **Combinational intermediate-signal observability:**
   - **2a (Static observer present vs. absent):** the same combinational circuit tested with and without an observer on an intermediate signal; verified for 4-state transitions and event order against VM reference when observed, batched evaluation when unobserved, and fallback to the conventional path whenever equivalence cannot be statically proven (usable by VPI and future SVA).
   - **2b (Dynamic `force`/`release` or VPI intervention):** runtime `force`/`release` or existing VPI access on an intermediate signal inside a candidate combinational region, verifying safe fallback and exact agreement with VM reference execution.

3. **Fused static-island evaluation and direct slot access**
   - **3a** exercises an acyclic region that takes the fused path. Compare member and write traces against VM for an external input in the middle, fanout, unchanged values, X/Z and time zero.
   - **3b** checks synchronous observation and runtime attachment and termination. A fallback must retain the already-published effect prefix.
   - **3c** compares grouped NBA issue and apply order and observation points, including overlapping slices and NBAs issued by a process outside the island.

Check existing counters and `--tier-check` in each case. Also exercise
SCC iteration, independent Contexts and native cache reuse.

Pillar 1 also demonstrates generated continuations for both a delay
loop and a simple event wait in ordinary `initial` or `always` bodies.
Verify fewer VM SIR instructions in the selected processes. Report
actual resumptions, SIR instructions and runtime for fixed `proc_wait`
and `comb_chain` inputs, with `fork_join` and `func_call` as controls.
Unsupported frames, waits and calls retain the ordinary path.

P4 exit requires the three pillars and their acceptance checks above, plus
an Ibex/CoreMark four-state native runtime within **1.05×** the pinned P4
entry build on the same host. Report two-state native speed against the
**1.40%** target for single-threaded Verilator 5.054 with P3 options.
P4 can exit below this target. RTL speed work continues alongside P5.
Track the CVA6
synthesis view toward **0.30%** and the native/VM geometric mean of
the fixed 25 toward **1.05×** a new quiet-host baseline.

## P5–P7 scope and performance tracking

Set P5 milestones in order for minimal UVM, DPI-C, constrained
randomization, concurrent SVA, coverage and remaining VPI. Record
correctness, enabled/disabled time, and per-transaction time or the
matching throughput at each milestone. The 145-item human review moves to P6 or later. Consider an earlier, narrow SVA subset for
features blocking practical RTL.

Improve RTL performance from P4 onward. P5 sampling, coverage, VPI
and DPI-C use the P4 observation and commit boundaries. Pilot VM
bytecode before P5 and decide on replacing the interpreter after
profiling P5. P7 covers practical UVM and testbench optimization,
parallel scaling and final RTL tuning. The earlier RTL
targets (10× Icarus in 4-state, 0.5×–1× Verilator in 2-state) and
UVM target (100× the CIRCT-based reference) remain long-term candidates.

[Design and milestone checks](p4-performance-proposal.md) · [P5 plan: work items, specifications, decisions (approved 2026-12-02)](p5-plan.md)

## Proposed preparation for P8 (2026-11-29, not yet approved)

The [P8 plan](p8-design-introspection-plan.md) needs a few things from the earlier phases. They are proposed in [Preparing P4–P7 for P8](p8-preparation.md) and become part of a phase only when its own proposal is approved; nothing above changes.

- P4: keep SIR's name table complete under island fusion and direct slot access, with a check against slang's declarations (4a); measure the front end's time on Ibex and CVA6 (4b).
- P5: divide static VPI objects with P8 M2 and give the VPI host objects without storage (5a); one elaboration for SIR, VPI reflection and introspection (5b); `cbEndOfCompile` (5c); parameter values through `vpi_get_value` with P8's value text rules (5d); cocotb as an acceptance target of the remaining VPI (5e).
- P6: decide whether `lib-create` exposes the introspection model (6a); reserve the saved database in the compiled model's directory (6b).
- P7: keep the name-table check as a regression gate (7a); measure the saved database on the UVM environments (7b).

The [P9 plan](p9-simulation-control-plan.md) (simulation control from Python) adds a few more items for P4–P7 in its section "Preparation in earlier phases": listing suspended tasks during a pause (P4), one meaning of `vpiStop` and `$stop` (P5), a barrier before a pause in parallel execution (P6), and no cost for pause checks without a control connection (P7).

The [P10 plan](p10-regression-outputs-plan.md) (stable outputs for regression tools) adds: the name and default of the option that makes `$error` count towards exit code 1, settled with P10 M1 before P5's testbench milestones rely on it (P5); the JSON format of coverage and its merge rule, written in two parts, with P12 M1 for the kinds of code coverage and with P5's coverage milestone for the functional kinds (P5; split on 2026-11-30); and the design fingerprint in the result file, which waits for P8 M1b.

The [P11 plan](p11-checkpoint-triage-plan.md) (checkpoints for regression triage) adds: frames that can be written out and read back (P4), a class heap, synchronization objects and RNGs that can be saved, with a rule for DPI-C state (P5), snapshots only after the parallel barrier (P6), and checkpoint measurements on the UVM environments (P7).

The [P12 plan](p12-code-coverage-plan.md) (code coverage of the design: lines and branches, toggles, expressions and FSMs; proposed on 2026-11-30 at the maintainer's request, not yet approved) adds: exit criteria that are measured with coverage off, and a record of observed signals that toggle coverage can join as one more observer (P4); the functional kinds, added by P5.5 and P10 M2b under the same schema number to the coverage file that P10 M2a writes with P12 M1 (P5); counts that do not depend on the number of threads (P6); and the cost of coverage measured on the UVM environments, with P12 finished before the final tuning (P7). Functional coverage (covergroups and the `cover` statements of assertions) is in the roadmap already, as P5.5. **Order, chosen by the maintainer on 2026-11-30:** P12 M1 comes after P4's exit and P8 M1, with P10 M2a; M2 right after it; M3 to M5 beside P5, finished before P7's final tuning. Not during P4, as P12 changes `vm`, `codegen` and the fused regions that P4's speed work changes; not after P5.5, as M1 needs only the file from P5.

The [P13 plan](p13-waveform-viewer-plan.md) (working with the Surfer waveform viewer; proposed at the maintainer's request and approved on 2026-11-30) adds: watches added at run time on fused islands, which its live view uses, as P9 already asks (P4); and the cost of a connected viewer or bridge measured on the performance gates, with no cost when none is connected (P7). It also asks P9 for a dump flushed at a pause and for value-change events of watched signals, now planned items of P9 M4 and M3. **Order, chosen by the maintainer on 2026-11-30:** M1 right after P8 M1, M2 after P8 M3, M3 after P9 M5, M4 after M3, one side milestone at a time; M1 comes before P8 M1b because it needs nothing beyond main.

The [P14 plan](p14-integrated-debug-plan.md) (schematics, tracing and an integrated debug view in VS Code; proposed on 2026-12-01 at the maintainer's request, not yet approved) adds nothing to P4 to P7: its schematic graphs are built outside `kernel`, in the layer of P8's `introspect`, and its views cost nothing while no viewer is connected, as P13's. It asks P8 for drivers, loads and schematic graphs in the saved database, and for `introspect` to depend on `sir`. Its place in the order is not chosen; its M0 needs nothing beyond main.

<a id="amendments-2026-11-29"></a>

## Amendments approved on 2026-11-29

The [review of the way forward from P4](p4-onward-review-2026-11-29.md) was approved on 2026-11-29 (the ten items of its section 7). At that time the two-state target was a gate. The current exit criteria appear above. The review holds the reasons and the details.

- **P4, tracking.** Every Ibex series records host instructions per simulated cycle beside the [rungs R0 to R4](p4-onward-review-2026-11-29.md#ladder), the difference T(N) − T(1) for both engines beside the approved ratio, the share of island member evaluations that reach generated code on the CVA6 synthesis view, and the number of daily inputs with no generated call (PERFORMANCE 2).
- **P4, censuses.** Before further Ibex-specific experiments, four censuses (closed slots, dirty density, pure members, pure copies) run as diagnostic builds on Ibex, the CVA6 synthesis view and the fixed 25. They ship nothing and change no specification. C1, C2 and C3 of the review are not approved; each needs its own proposal after its census.
- **P4, if the gate is not reached.** After the four-arm comparison on island 4 and the island 0 step, the measured savings on one build are added up. Below the budget, no further Ibex-specific experiment starts inside P4 by default, and a person chooses between a proposal for R2 and an amendment that turns the 1.40% gate into a tracked number.
- **P4, pillars 1 and 2.** They start beside the speed experiments. The bounded bytecode pilot is the item to defer if time is short.
- **P4, eligibility.** The specification proposal for a fallback narrower than the whole island is written before the island 0 work.
- **P5.** A step P5.0 comes before P5.1. It pins uvm-core with the reviewed licence, records its diagnostics by mechanism, and answers whether DPI-C must come before minimal UVM and how unsupported constructs that a test never reaches are treated. The order of P5.1 to P5.6 is confirmed from its result. P5.1 has three checkpoints: static initialization reaches `run_test`; the phases run and an objection ends the test; one transaction passes through a FIFO or an analysis port with a stable trace. The 2026-12-03 amendment moved the 145 human checks to P6 or later (TEST_SUITE).
- **P6.** The parallel part starts when the share of the kernel-owned serial path, on the workload chosen for the scaling measurement, is below a threshold that a person sets once R2 has been measured. Switch-level work and embedding do not wait for it.
- **Side milestones and approvals.** One milestone of P8 to P11 is in work at a time, in the order P10 M1, P8 M1, P8 M1b, P8 M3, then P9 once pillar 1's frames exist. Approvals are taken in the order of section 2 of the review. This fixes an order only: the plans of P8 to P11 stay proposed until each is approved.

Three proposals that followed from the review were approved on the same day:

- [Four censuses of regions](p4-region-censuses-proposal.md). The diagnostic build is a patch on a pinned base, so `main` ships nothing, and the thresholds for C1, C2 and C3 are those proposed.
- [P5.0](p5-uvm-inventory-proposal.md): the link and pin of the UVM library, a ledger of blockers by stage, and a matrix for what static storage reaches. P5.1's three checkpoints are defined by tests of kirimasim-uvm-tests, and P5.1 exits at the third, one transaction through a FIFO or an analysis port.
- [P10 M1](p10-m1-proposal.md): `--result=<file>` and `--fail-on-error` (CLI.md 2.2, 2.3 and 2.8). Its implementation is the first side milestone.

<a id="next-work"></a>

## Next work from the November 29 handoff

The maintainer chooses the next task. The recommended order starts with P10 M1, the P5.0 inventory and the P4 censuses. T4 applies to every new measurement series. T5 produces proposals for review, and T6 follows the dependencies below. The handoff gives the commands, test cases and decisions for each task. [Work order](../../HANDOFF.md)

**Starting baseline.** Update `main`, check that it contains `4c1f6610`, and check GitHub CI for a successful run that covers both `4da5bd3b` and `effd87cb`. Report any gap. Run `python3 tools/local_ci.py` on the starting revision and record its summary before implementation.

1. **T1 · P10 M1 result file.** First submit the RUNTIME_ABI diff for reporting severity from all execution tiers and wait for the maintainer’s approval. The maintainer also reviews CLI §2.8. Then implement the first front-end error, kernel severity counts and the driver's atomic result file and exit policy. Check `--result=<file>` and `--fail-on-error` against the acceptance matrix on VM and native. The result files must agree apart from `timing` and `args`. Test the writer's exit-code-3 case and verify that existing expected values and PerfCount values are preserved. Update the manuals, changelogs and milestone status, then run full local CI. [P10 M1 acceptance cases](p10-m1-proposal.md)
2. **T2 · P5.0 UVM inventory, items 1–3.** Repeat the ten probes and stage 0 on the starting build. Deliver the pinned-library bring-up note in both languages, a blocker ledger by stage, and a generated regression matrix with mutants for declarations reached through static storage. The maintainer reviews the pinned licence and decides when to request the first blocker proposal (an associative array indexed by a class handle). Multi-error reporting and nightly fetching still require separate decisions. [P5.0 scope and P5.1 checkpoints](p5-uvm-inventory-proposal.md)
3. **T3 · P4 region censuses.** Prepare `tools/census/region-census.patch` on a named revision, including a test for each counter. Verify parity with the unpatched build on the fixed 25. Run the four censuses on Ibex and the CVA6 synthesis view, save the data and report which C1–C3 thresholds they meet. Stop after the report. Each change to a simulation rule needs its own proposal. [Censuses and thresholds](p4-region-censuses-proposal.md)
4. **T4 · Performance tracking.** With every Ibex series, record host instructions per simulated cycle against R0–R4. For both engines report the full-run medians, the differences T(N) − T(1) and the ratio of those differences alongside the approved speed ratio. Also record the share of CVA6 member evaluations that reach generated code and the number of daily inputs with zero generated calls. Use full-run medians for the two-state target and the four-state exit limit. [Measurement protocol](../spec/PERFORMANCE.md)
5. **T5 · Proposals awaiting review.** Review the separate CODEGEN_SPEC proposal for selecting fallback within an island. Also submit the human-review count for `docs/counts.json` and its checker, and the outstanding bilingual Unreleased entries for `--report-fusion`, bounded island fusion, the service 20 equal-store bypass and the slang pin.

   For two-state optimization, plan measurements by island **and execution path**. On Ibex, island 0 exercises both explicit two-state and the guarded known version in four-state. In the four-state replay at `effd87cb`, island 4 accounted for 57.18% of member evaluations and never selected the known version. Measure this island in explicit two-state. Compare F4 (width-matched integer temporaries) against the current emitter on each of those paths using the same saved SIR, layout and scheduler. Count body and slot-access instructions separately, including ordinary `CombAt` processes. Check each mode against its VM and time warm runs separately from diagnostics. Use a full CVA6 replay to rank its work.

   Evaluate F5 (one-plane storage) independently with the same arithmetic and scheduler, checking bytes transferred, cache behavior, time, waveform/VPI values, saved SIR and ABI/cache compatibility. Review the plan before implementation. F5 requires separate approval. [Two-state diagnostics and controls](../../HANDOFF.md#two-state-measurements)
6. **T6 · P4 experiments and acceptance tests.** The island 4 and island 0 changes reached 1.023% of the reference together, compared with 1.063% on main at `5e41c1d1`. The combined four-state runtime was 0.998× the pinned entry build. The two-state result is recorded against the 1.40% target. Alongside the speed work, review the short pillar 1 plan and agree with the maintainer when to start pillars 1 and 2 (cases 1a–1c and 2a–2b). [Island experiments](p4-ibex-island-plan.md) · [Approved decisions](#amendments-2026-11-29)

Work on one P8–P11 side milestone at a time. After P10 M1, the order is P8 M1, P8 M1b, P8 M3, then P9 once pillar 1 provides suspendable frames. Each proposed milestone goes to the maintainer for its own approval. The one-at-a-time rule extends to the milestones of [P12](p12-code-coverage-plan.md) (2026-11-30): P12 M1 comes after P4's exit and P8 M1, M2 right after it, and M3 to M5 beside P5. They start only once the P12 plan is approved.
