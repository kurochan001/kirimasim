# P3–P7 Roadmap Revision

[日本語](p3-p7-roadmap-revision.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-26. Follows the earlier [phase renumbering (2026-10-24)](phase-renumbering.md) without altering historical approval records, release-time notes or execution tier numbers (Tier 1 = VM, Tier 2 = generated C++, Tier 3 = optional JIT).

The P4 performance amendment was approved on 2026-11-27. [Approval scope and design](p4-performance-proposal.md)

Amendments from the review of the way forward from P4 were approved on 2026-11-29. [Approved items](#amendments-2026-11-29)

## Phase mapping

| Previous | New | Scope and exit criteria |
| --- | --- | --- |
| P0–P2 | P0–P2 | Unchanged; inherit existing completion judgments. |
| P3 | P3 | Establish Tier 2 C++ compiled execution and meet practical RTL speed targets on Ibex/CoreMark. |
| — | P4 | Deliver suspending calls, intermediate-signal observation and fused static-island evaluation, with correctness checks and an Ibex speed gate. |
| P4 | P5 | Deliver the testbench milestones below and complete the 145-item human review. |
| P5 | P6 | Inherit broader switch-level, parallel execution and embedding (`lib-create`) scope. |
| — | P7 | Optimize practical UVM and finish cross-workload RTL and testbench tuning. |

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

P4 requires Ibex/CoreMark 2-state native to reach **1.40%** of
single-threaded Verilator 5.054 with P3 options on the same host, and
4-state native runtime
to stay within **1.05×** the pinned P4 entry build. Track the CVA6
synthesis view toward **0.30%** and the native/VM geometric mean of
the fixed 25 toward **1.05×** a new quiet-host baseline.

## P5–P7 scope and performance tracking

Set P5 milestones in order for minimal UVM, DPI-C, constrained
randomization, concurrent SVA, coverage and remaining VPI. Record
correctness, enabled/disabled time, and per-transaction time or the
matching throughput at each milestone. The 145-item review is still
required at P5 exit. Consider an earlier, narrow SVA subset for
features blocking practical RTL.

Improve RTL performance from P4 onward. P5 sampling, coverage, VPI
and DPI-C use the P4 observation and commit boundaries. Pilot VM
bytecode before P5 and decide on replacing the interpreter after
profiling P5. P6 measures parallel scaling. P7 focuses on practical
UVM and testbench optimization and final tuning. The earlier RTL
targets (10× Icarus in 4-state, 0.5×–1× Verilator in 2-state) and
UVM target (100× the CIRCT-based reference) remain long-term candidates.

[Design and milestone checks](p4-performance-proposal.md)

## Proposed preparation for P8 (2026-11-29, not yet approved)

The [P8 plan](p8-design-introspection-plan.md) needs a few things from the earlier phases. They are proposed in [Preparing P4–P7 for P8](p8-preparation.md) and become part of a phase only when its own proposal is approved; nothing above changes.

- P4: keep SIR's name table complete under island fusion and direct slot access, with a check against slang's declarations (4a); measure the front end's time on Ibex and CVA6 (4b).
- P5: divide static VPI objects with P8 M2 and give the VPI host objects without storage (5a); one elaboration for SIR, VPI reflection and introspection (5b); `cbEndOfCompile` (5c); parameter values through `vpi_get_value` with P8's value text rules (5d); cocotb as an acceptance target of the remaining VPI (5e).
- P6: decide whether `lib-create` exposes the introspection model (6a); reserve the saved database in the compiled model's directory (6b).
- P7: keep the name-table check as a regression gate (7a); measure the saved database on the UVM environments (7b).

The [P9 plan](p9-simulation-control-plan.md) (simulation control from Python) adds a few more items for P4–P7 in its section "Preparation in earlier phases": listing suspended tasks during a pause (P4), one meaning of `vpiStop` and `$stop` (P5), a barrier before a pause in parallel execution (P6), and no cost for pause checks without a control connection (P7).

The [P10 plan](p10-regression-outputs-plan.md) (stable outputs for regression tools) adds: the name and default of the option that makes `$error` count towards exit code 1, settled with P10 M1 before P5's testbench milestones rely on it (P5); the JSON format of coverage and its merge rule, written together with P5's coverage milestone (P5); and the design fingerprint in the result file, which waits for P8 M1b.

The [P11 plan](p11-checkpoint-triage-plan.md) (checkpoints for regression triage) adds: frames that can be written out and read back (P4), a class heap, synchronization objects and RNGs that can be saved, with a rule for DPI-C state (P5), snapshots only after the parallel barrier (P6), and checkpoint measurements on the UVM environments (P7).

<a id="amendments-2026-11-29"></a>

## Amendments approved on 2026-11-29

The [review of the way forward from P4](p4-onward-review-2026-11-29.md) was approved on 2026-11-29 (the ten items of its section 7). The approved gate, its protocol and the acceptance cases above do not change. The review holds the reasons and the details.

- **P4, tracking.** Every Ibex series records host instructions per simulated cycle beside the [rungs R0 to R4](p4-onward-review-2026-11-29.md#ladder), the difference T(N) − T(1) for both engines beside the approved ratio, the share of island member evaluations that reach generated code on the CVA6 synthesis view, and the number of daily inputs with no generated call (PERFORMANCE 2).
- **P4, censuses.** Before further Ibex-specific experiments, four censuses (closed slots, dirty density, pure members, pure copies) run as diagnostic builds on Ibex, the CVA6 synthesis view and the fixed 25. They ship nothing and change no specification. C1, C2 and C3 of the review are not approved; each needs its own proposal after its census.
- **P4, if the gate is not reached.** After the four-arm comparison on island 4 and the island 0 step, the measured savings on one build are added up. Below the budget, no further Ibex-specific experiment starts inside P4 by default, and a person chooses between a proposal for R2 and an amendment that turns the 1.40% gate into a tracked number.
- **P4, pillars 1 and 2.** They start beside the speed experiments. The bounded bytecode pilot is the item to defer if time is short.
- **P4, eligibility.** The specification proposal for a fallback narrower than the whole island is written before the island 0 work.
- **P5.** A step P5.0 comes before P5.1. It pins uvm-core with the reviewed licence, records its diagnostics by mechanism, and answers whether DPI-C must come before minimal UVM and how unsupported constructs that a test never reaches are treated. The order of P5.1 to P5.6 is confirmed from its result. P5.1 has three checkpoints: static initialization reaches `run_test`; the phases run and an objection ends the test; one transaction passes through a FIFO or an analysis port with a stable trace. A share of the 145 human checks is due with each P5 milestone (TEST_SUITE).
- **P6.** The parallel part starts when the share of the kernel-owned serial path, on the workload chosen for the scaling measurement, is below a threshold that a person sets once R2 has been measured. Switch-level work and embedding do not wait for it.
- **Side milestones and approvals.** One milestone of P8 to P11 is in work at a time, in the order P10 M1, P8 M1, P8 M1b, P8 M3, then P9 once pillar 1's frames exist. Approvals are taken in the order of section 2 of the review. This fixes an order only: the plans of P8 to P11 stay proposed until each is approved.

Three proposals that followed from the review were approved on the same day:

- [Four censuses of regions](p4-region-censuses-proposal.md). The diagnostic build is a patch on a pinned base, so `main` ships nothing, and the thresholds for C1, C2 and C3 are those proposed.
- [P5.0](p5-uvm-inventory-proposal.md): the link and pin of the UVM library, a ledger of blockers by stage, and a matrix for what static storage reaches. P5.1's three checkpoints are defined by tests of kirimasim-uvm-tests, and P5.1 exits at the third, one transaction through a FIFO or an analysis port.
- [P10 M1](p10-m1-proposal.md): `--result=<file>` and `--fail-on-error` (CLI.md 2.2, 2.3 and 2.8). Its implementation is the first side milestone.
