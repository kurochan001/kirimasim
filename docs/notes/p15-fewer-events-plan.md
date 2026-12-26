# P15 plan: synchronous RTL with less event work

[日本語](p15-fewer-events-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `8edb3e31`. The maintainer chose the order on 2026-12-02 and approved the plan and publication of the [M0 measurements](p15-m0-measurements.md) on 2026-12-12. Changes to the specifications require separate approval. R1 through R4 remain tracked numbers. Written at the maintainer's request of 2026-12-02 for a plan that reduces the event processing itself, to narrow the gap to Verilator on Ibex. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this plan needs" and are made only after a person approves them.

## Purpose

At the P4 exit, Ibex/CoreMark in two-state native mode ran at **1.083%** of single-threaded Verilator 5.054's speed: Verilator was about 92 times faster ([P4 exit](p4-exit.md#ibexcoremark-exit-measurement)). P4 left the 1.40% target as a tracked number, to be measured beside P5, and the roadmap gives P7 the "final tuning" of the RTL work begun in P4. No phase owns the work in between. P15 is that work: it makes a synchronous design reach the kernel fewer times per clock edge, and makes what remains cheaper, without changing any result.

## Where the time goes

- **Instructions, not compilation.** At the P4 exit kirimasim retired 471,741 host instructions per simulated cycle in two-state native mode and Verilator 6,491: 72.7 times as many (arithmetic on the [exit record](../measurements/2026-12-01/p4-exit-ibex.json)). On Ibex every island member already runs as generated C++; of the self samples of the scheduler thread, the interpreter outside the islands had 2.6% and the generated C++ 16.8% ([P4 proposal](p4-performance-proposal.md#what-the-measurements-support)). Compiling the rest would remove little. On Linux on 2026-12-01, Lyra, which builds the whole design into a program before running it, took 20.878 s with `-O3` against 16.318 s for kirimasim native in four-state mode ([measurements](../BENCHMARKS.md#ibex-coremark-linux-lyra-single-unit)).
- **The kernel-side path.** In the attribution at `a07f2d66`, writes and notifications, wakes and enqueues, dispatch and wait re-arm, and NBA issue of the three largest scopes were 334,409 of 509,354 instructions per cycle, **65.7%** ([review of the way forward](p4-onward-review-2026-11-29.md#speed)). This is the work an event-driven scheduler does at every write and wake.
- **Its limit.** The same review computes that removing every kernel-side instruction of those scopes, and nothing else, leaves 174,945 instructions per cycle, 3.71% of Verilator by instruction count; removing everything outside the generated bodies of those scopes leaves 90,599, 7.17%. Beyond that, the bodies and their slot access themselves have to shrink. These are bounds of arithmetic, not predictions of time.

The [ladder](p4-onward-review-2026-11-29.md#ladder) approved on 2026-11-29 already tracks these steps in instructions per simulated Ibex cycle: R1 about 365,000, R2 175,000 to 90,000, R3 90,000 to 26,000, R4 13,000 or fewer. P15's milestones climb it.

## Rules every milestone keeps

- **Results equal the reference algorithm.** Output, waveforms, exit status and the order of every observable effect equal tier 1's on the same saved SIR (SCHEDULER_SPEC; CLAUDE.md). A faster path is used only where binding proves it equivalent, and the event path stays both the reference and the fallback.
- **Observation keeps the event path.** Wherever a slot has an observer that the proof does not cover (a process outside the region, `iff`, `$monitor`, `$strobe`, VPI, `force`, glitch waveforms, coverage, P9's pause points), the region keeps the ordinary path at that point, as P4's pillar 2 does ([pillars 2 and 3](p4-pillars-2-3-coverage.md)).
- **Counters keep their meaning.** `--stats=json` and PerfCount keep their logical counts (PERFORMANCE 3) unless a person approves another definition (C2 below).
- **Every milestone is checked the same way.** VM, native and native with `--tier-check` in both state modes; the matrix of observers, interventions, time zero, termination, interrupts and independent Contexts that P4 used for 2a to 3c, extended to the new region; mutants for each new decision; Ibex, the CVA6 synthesis view and the fixed 25 measured under PERFORMANCE 5.3 with T(N) − T(1); four-state Ibex time no slower than the previous release.

## Milestones

**M0 progress.** A [second pass](p15-m0-measurements.md#second-pass) over the P4 generated bodies reduced the unclassified share of executed instructions from 26.73% to 0.33% on Ibex and from 19.25% to 0.20% on CVA6. Slot access accounts for more instructions than value operations on both. The first M1 and M2 amendments have been approved.

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Evidence and proposals. Publish the report of the four censuses approved on 2026-11-29 (closed slots, dirty density, pure members, pure copies). See the [published results](p15-m0-measurements.md). Record, on the P4 exit build, the split of the generated bodies' instructions between arithmetic and slot access that the review asked for. Write the specification proposals M1 and M2 need | The report and the split are recorded on Ibex, CVA6 and the fixed 25; the proposals for M1 and M2 are reviewed |
| M1 | Wider fused regions. More than one fused region per design; regions that include clocked members, with NBA runs across members (F3 of the [P4 proposal](p4-performance-proposal.md#f3-nba-runs-at-the-original-positions)); ordinary CombAt processes admitted to regions (the eligibility change R2 depends on); a fallback narrower than the whole island where one instruction cannot be generated ([review 1.7](p4-onward-review-2026-11-29.md#beyond-ibex)) | Rung R1 on Ibex and the 1.40% target that P4 left; the share of CVA6 island evaluations that reach generated code and the number of daily inputs with no generated call, both reported |
| M2 | One kernel entry per clock edge. Where binding proves that nothing outside a clock domain's region can run or observe in between, one generated call evaluates the domain's clocked members, commits their NBAs in issue order, and settles the combinational fan-out in level order (C1 of the review, widened to whole domains). The census found that on Ibex a process outside the region (the clock gate) wakes in every edge slot, so the domain has to take in such processes or the gain is zero | Rung R2 on Ibex; the share of edge slots and of evaluations that take the single entry, with the reasons where they do not |
| M3 | Compact bodies. Width-matched scalar locals (F4), one-plane storage for `--state=2` (F5), local intermediates (F6), optimization across the members of a region, and storage shared by unobserved pure copies (C3) | Rung R3 on Ibex; four-state time reported beside two-state |
| M4 | Whole active ranges. Evaluate a range without a dirty test per member where density makes it pay (C2), with the counter definition a person chooses | Rung R4 on Ibex, or a recorded reason why the remaining factor is outside the event path |

<a id="gemm"></a>

### M3 and M4 work on parallel multiply-accumulate arrays

Use a 16 × 16 integer matrix multiplication circuit that accumulates its results (GEMM) to test when grouping independent RTL processes saves CPU time. Keep the inputs and total work fixed. Compare two circuits that accumulate one or sixteen products per output per clock. Check every output against independent integer arithmetic with 32-bit wraparound. Compare the two circuits at completion and each circuit against its own event trace.

1. **M3, generated code.** Start with one thread. Generate one body for a tile of independent outputs that become ready together. Capture shared inputs once per tile where binding proves their values are stable. Compare scalar code with SIMD across outputs, preserving widths, signedness and X/Z behavior. Measure input copies and checks separately from arithmetic and ordered writeback.
2. **M4, scheduling.** After the counter decision, try assigning whole tiles to workers within one Active entry. Use deterministic estimates of independent work, input copies and synchronization costs to decide when to stay serial. Preserve NBA issue order. If a notification changes the next member, discard the uncommitted suffix and resume in reference order.

For each circuit, compare 1, 2, 4 and 8 threads against its own one-thread baseline under [PERFORMANCE 5.3](../spec/PERFORMANCE.md). Use simple XOR as a light workload and repeated multiplication and remainder operations as a heavy workload. Record the median time, worker wakeups and time spent waiting. Check the existing observer and fallback cases above, including waveforms and logical counters. Report when tiling, SIMD and threading help separately, with regression checks on Ibex, CVA6 and the fixed 25. The existing P15 exit criteria stay in place.

<a id="implementation"></a>

## Implementation on main (2026-12-14)

**M1.** The [generator](../spec/CODEGEN_SPEC.md#member-level-fallback-in-a-static-island-p15-m1) can select a body independently even when another member of the same feedback loop stays on the VM. The scheduler still checks every iteration. Mixed islands stay unfused. Native execution also supports multiple independent regions, [`always @*` under the conditions of `always_comb`](comb-at-islands-proposal.md) and consecutive zero-delay NBA issues across clocked members.

**M1, level functions.** One generated function runs the awake processes of one island and level ([proposal and result](level-functions-proposal.md), 2026-12-23). Since 2026-12-26 the functions also hold the processes of feedback loops, array elements, wide values and calls ([proposal and result](loop-level-functions-proposal.md)). Ibex took 21% and then another 22% fewer host instructions in four-state mode.

**M1 and M2, flip-flops in level functions (2026-12-26).** The kernel finds a clock edge once for all flip-flops of an island, one call evaluates up to 64 of them in the order of their waits, and their NBAs share one event ([proposal and result](clocked-level-functions-proposal.md)). Ibex took another 61.7% fewer host instructions in four-state mode, and CVA6 3.4% fewer. Other processes may wait for the same clock and keep their place in the order ([proposal and result](shared-clock-passes-proposal.md)).

**M3, locals, loops and wide values in generated code (2026-12-26).** Generated bodies hold locals of at most 64 bits, nested loops whose rounds are found when code is generated, and the common operations on values above 64 bits ([proposal and result](native-body-locals-proposal.md)). CVA6 took 39.1% fewer host instructions in four-state mode. Processes with a `unique case` and the items of `casez` followed on the same day ([proposal and result](native-violations-proposal.md)): CVA6 took another 39.6% fewer. Parts of locals took off another 6.1%, and functions with loops, locals, wide arguments and outputs, together with arithmetic on wide values, 11.3% after the next step ([proposal and result](native-functions-proposal.md)).

**M3, loops of the test bench (2026-12-26).** Generated code and the VM run one `initial` or `always` body in turns, so that a `$display` no longer keeps the loops beside it on the VM ([proposal and result](shared-bodies-proposal.md)). Ibex and CVA6 do not change. The 28 daily circuits took 35.3% fewer host instructions in the geometric mean, and eight of them less than half.

**M3, marks for later batches (2026-12-26).** A change that comes from outside the running level functions, or while other work waits, sets the marks of its readers for the batch in which they will run ([proposal and result](later-batch-marks-proposal.md)). Ibex took 11.4% fewer host instructions in four-state mode.

**Results of the steps of 2026-12-26.** Host instructions per simulated cycle in native execution. Each row adds its step to the ones above it, and the output of every row is the same. Ibex runs 433,198 cycles of CoreMark, and CVA6 is measured from cycle 1,000 to 3,000.

[![Ibex falls from 319 to 82 thousand host instructions per cycle, mostly with the step for flip-flops. CVA6 falls from 3,593 to 740 thousand, mostly with the steps for locals and for unique case.](../diagrams/p15-steps-2026-12-26.svg)](../diagrams/p15-steps-2026-12-26.svg)

| After the step | Ibex, 4 states | Ibex, 2 states | CVA6, 4 states | CVA6, 2 states |
| --- | ---: | ---: | ---: | ---: |
| Before (`e4292011d`) | 318,717 | 313,655 | 3,592,805 | 3,805,670 |
| [Feedback loops, arrays and calls](loop-level-functions-proposal.md) | 249,879 | 243,412 | 3,441,030 | 3,651,012 |
| [Flip-flops](clocked-level-functions-proposal.md) | 96,975 | 90,257 | 3,327,993 | 3,539,222 |
| [Clocks that others wait for too](shared-clock-passes-proposal.md) | 96,726 | 90,008 | 3,324,699 | 3,539,789 |
| [Locals, counted loops, wide values](native-body-locals-proposal.md) | 96,729 | 90,080 | 2,031,147 | 2,068,859 |
| [`unique`, `priority` and `casez`](native-violations-proposal.md) | 96,795 | 90,151 | 1,232,243 | 1,273,376 |
| [Parts of locals](native-body-locals-proposal.md#parts-of-locals) | 96,757 | 90,080 | 1,150,515 | 1,191,778 |
| [Wide signals and arrays](wide-slot-marks-proposal.md) | 93,328 | 86,573 | 837,778 | 868,073 |
| [Functions, wide arithmetic](native-functions-proposal.md) | 93,087 | 86,420 | 743,100 | 757,323 |
| [Marks for later batches](later-batch-marks-proposal.md) | 82,446 | 76,907 | 739,559 | 757,262 |
| Change | −74.1% | −75.5% | −79.4% | −80.1% |

**M2.** A [single generated call](../spec/SCHEDULER_SPEC.md#one-generated-entry-for-a-closed-clock-domain-p15-m2) can handle 2–64 clocked copies on the same rising edge and a chain of combinational copies from one NBA target. The limit is 65 members in total and 64 bits per value. If the runtime cannot establish the order of effects or rule out interference, it keeps the event path.

In the [CoreMark checks](../BENCHMARKS.md#p15-coremark-2026-12-13), the M1 change raised the generated share on two-state CVA6 to 91.56%. Ibex already ran every island member in generated code. Neither design took the M2 single entry. The Ibex R1 and 1.40% targets remain open. P7 can close before Ibex reaches 1.40%.

**M3, first part of F4.** The native generator uses 8-, 16-, 32- or 64-bit unsigned locals for scalar loads and expressions in short straight-line bodies under `--state=2`. It widens arithmetic operands before multiplication and masks the result to the SystemVerilog width at each definition. The generated body keeps the kernel table address for that invocation. Each write, NBA issue and end check stays in place. Split bodies, waits and unsupported producers keep the existing temporary array. Slot layout and the saved SIR are unchanged.

The [width test](../../tests/cli/run_scalar_locals.py) checks twelve widths from 1 to 64 bits, signed shifts, wraparound before a comparison and X/Z inputs. It checks results against integer arithmetic, compares waveforms and tier-independent counts with the VM and requires actual fused execution and the fallback for glitch recording. The one-plane slot layout (F5) and local intermediates (F6) remain separate decisions.

**M3, further F4 work.** When all uses of a wide load select fixed slices of at most 64 bits, the generator captures those fields in integer locals at the original load. This includes array elements at constant indices. Dynamic indices keep the existing path. The test covers overlapping fields of a 160-bit value, fields crossing 64-bit boundaries, descending arrays and out-of-range indices.

The [generated code comparison](../measurements/2026-12-14/p15-m3-projections.json) from `b88a32a6` to `affdde1d` found 34,516 integer locals on two-state CVA6, up from 27,477. Machine code in `__text` fell from 4,810,844 to 4,783,920 bytes. On two-state Ibex it fell from 364,868 to 364,812 bytes. Both CPUs kept identical four-state generated source and machine code. We also counted host instructions at one and 2,000 cycles in five alternating pairs. These counts are exploratory because load was high and we did not record boundary loads. The two-state differences were within the observed spread. The effect on speed is unconfirmed.

The [F5 storage check](../measurements/2026-12-14/p15-m3-storage/summary.md) found that arrays account for most X/Z storage on both CPUs. Most calls to the three kernel services we checked target single elements.

### M2 example with two flip-flops

Suppose the kernel encounters `q <= d` before `r <= q` on the same rising
edge. Both read their inputs in Active. The second assignment captures
the old `q`, even though the first updates `q` earlier in the NBA region.
A [single generated entry](../spec/SCHEDULER_SPEC.md#one-generated-entry-for-a-closed-clock-domain-p15-m2)
preserves that order and the subsequent evaluation of `y = q`.

[![With d at 9 and q at 3, the NBA updates set q to 9 and r to 3. The next Active pass sets y to 9.](../diagrams/p15-clock-edge.svg)](../diagrams/p15-clock-edge.svg)

## Order and dependencies

- M0 needs only main. M1 needs M0's proposal for regions with clocked members and CombAt processes. M2 needs M1 and an amendment of SCHEDULER_SPEC for the single entry. M3 depends on M0's split, not on M1 or M2. M4 needs M3 and the counter decision.
- **Order, chosen by the maintainer on 2026-12-02.** P5 stays the main line, and P15 does not wait for all of it. Its milestones go between P5's milestones, one at a time, where they touch different code:

| When | P15 work | Why there |
| --- | --- | --- |
| Now | M0 | It measures and writes proposals, and touches no code that other work changes |
| Beside the first part of P5 (P5.0 to P5.3: minimal UVM, DPI-C, constrained randomization), after P12 M2 | M1; of M3, F4 and F6 | They change code generation and fused binding; the first part of P5 works mostly in classes, the VM and the front end. P12 M1 and M2, placed on 2026-11-30 after P4's exit and P8 M1, change the same fused regions, so M1 follows them and its wider regions count coverage from the start |
| After P5.2 (DPI-C) | Of M3, F5 | It changes the storage layout of two-state values, which DPI-C's value passing reads; its rules come first |
| After the observers of P5.4 to P5.6 (SVA, functional coverage, VPI) are designed | M2 | Its proof that nothing outside a domain observes it then covers those observers from the start, instead of being reworked for each |
| After P7, in P15's own order (amended 2026-12-15, [P7 exit](p7-exit-proposal.md)) | M4 | P7 closes on its own gates; M2 to M4 continue in P15 |

- Not the whole of P15 before P5: P5 is the main line, which P10 M2 and P11's checkpoints of testbenches wait for ([review, section 2](p4-onward-review-2026-11-29.md#2-order-of-work-and-dependencies)), and M2, the step with the largest expected gain, depends on P5's observers. Not the whole of P15 after P5: M0, M1 and part of M3 touch code that P5's first part does not.
- The [P5 plan](p5-plan.md#milestones) (approved on 2026-12-02) numbers P5's milestones as above. Its section "Beside P5" keeps the RTL tracking after each milestone and leaves the two-state measurement plan for F4 and F5 to be written; that plan belongs to P15's M3. M1's narrower fallback is the CODEGEN_SPEC proposal on VM fallback within an island that the work order still lists under T5.
- The [GEMM work in M3 and M4](#gemm) builds on the [parallel execution support implemented in P7](p6-parallel-execution-plan.md#implementation).
- P7 closes on its own gates (PERFORMANCE 2, approved 2026-12-15) without waiting for M2 to M4, which continue in P15 with the 1.40% target and the rungs R1 to R4.

## What P15 asks of other phases

- **P5:** new observers (SVA sampling, functional coverage, the remaining VPI) register as observers that the region proof sees, so that regions fall back for them instead of being disabled for the whole run.
- **P9 and P11:** pause points and checkpoints are taken at kernel entries. With one entry per clock edge, the finest pause inside a fused domain is the edge; a pause asked inside the domain makes it take the ordinary path for that edge.
- **P12:** code coverage counts an evaluation of a member that a fused body skips or merges. Generated coverage counters must count the same evaluations as tier 1, or a region with coverage on takes the ordinary path.

## Source research on Xezim (approved 2026-12-14)

On 2026-12-14 the maintainer approved [#237](https://github.com/kurochan001/kirimasim/issues/237): for P15 only, a research session that does not implement may read the source of Xezim (Apache-2.0) under the procedure of [AI_POLICY.md, "Clean room"](../spec/AI_POLICY.md#clean-room). The research has not started. The maintainer approved its scope on 2026-12-14 ([scope note](p15-xezim-research-scope.md)).

- **The questions.** Under which conditions two-state operations can be used while the four-state meaning is kept, and what can be left out when X or Z appears, in the fan-out of clocks and in nonblocking assignments.
- **Why large synchronous RTL.** On Ibex in four-state mode, Xezim ran at 2.02× the speed of kirimasim native ([2026-12-12](../BENCHMARKS.md#p7-ibex-2026-12-12)). On the 25 fixed workloads of the same day, kirimasim native was faster than Xezim on 19 of the 24 whose output matched, with a geometric mean of 3.94× ([2026-12-12](../BENCHMARKS.md#p7-daily-2026-12-12)).
- **How a result is used.** M1 to M3 and R1 to R4 stay. One hypothesis of the research note is chosen, built as a prototype of kirimasim's own, and judged for M4 and later. The first candidate is to widen, to clock gates, the range whose order of evaluation can be guaranteed; the prototype reports the share that runs as a batch, what stopped the rest, and the kernel calls before and after.
- **The checks.** Those of every milestone: VM, native and `--tier-check` in both state modes, comparing output, waveforms, the order of observable events, the exit status and the existing counters. Where VPI, force or the observation of glitches makes equivalence unprovable, the ordinary path stays. Ibex, CVA6 and the 25 fixed workloads report the median run time, T(N) − T(1) and host instructions per cycle; on the CPUs the CRC and the cycle count are compared, and four-state regressions are checked.
- **Decided after the trial.** Whether Verilator gets an exception limited in scope, and whether the order of M4 and later changes.

<a id="speed-trials"></a>

## Trials of ideas from the public documents of other simulators (approved 2026-12-19)

On 2026-12-19 the maintainer asked for an analysis of how Verilator and Xezim gain speed, and approved five trials in P15. The analysis read only documentation and papers; no source file of either simulator was opened. The milestones M1 to M4 and the rungs R1 to R4 stay. The first candidate of the research on Xezim, above, also stays.

| Trial | Idea | Place | What must hold |
| --- | --- | --- | --- |
| S1 | **Profile-guided builds** of kirimasim itself and of the generated modules | First, after 0.7.0 is released; needs no other milestone | The same output on every tier, with `-ffp-contract=off` kept. The training runs and the measured runs differ |
| S2 | **Two-state evaluation inside four-state mode**: a generated body whose inputs hold no X or Z runs a two-state version, and the four-state version otherwise | M3, beside F4 and F5 | Every operation of the two-state version gives a known result for the values it receives. A division by zero, a select out of range and any other operation that makes X from known operands take the four-state version |
| S3 | **Skipping a clocked member whose inputs did not change** since its last evaluation | A count in M3; the trial in M4, after the counter decision | The member has no side effect, its last result still stands (no other writer, no `force`), and no observer sees the evaluation or the assignment that is left out. The order of the remaining NBAs is unchanged |
| S4 | **One generated body for equal instances**, which receives the places of its slots | M3, beside the [GEMM work](#gemm) | The instances have the same operations and widths; parameters and constants that differ stay separate. Code is shared in pieces that need no result from outside in between, so that the reference order between members stands |
| S5 | **Larger groups**: one activity check for several members, and tasks for worker threads merged until their work exceeds the cost of waking a worker | M4 | Everything the reference order requires between members is kept, as in "Whole active ranges" and the [parallel execution plan](p6-parallel-execution-plan.md) |

**S2 after its count (2026-12-26):** not continued now. `--state=2` never tests an input for X or Z, so it bounds the gain from above. On Ibex, 0.7.3 took 1.3% fewer instructions and 2.6% less time with it ([details](loop-level-functions-proposal.md#8-the-count-for-trial-s2)). CVA6 was not counted.

**S3 to S5 after their counts (2026-12-26):** none is built. S4 is worth a trial: 53% of the SIR instructions of CVA6 are in bodies that repeat with other signals. The work that S3 and S5 could save is at most 7% and 11% of the time on Ibex. The [exit record](p15-exit.md#trials-of-ideas-from-other-simulators) has the counts.

### Why these five

- **S1 changes no meaning**, so it is the cheapest trial. Verilator's guide gives 5–15% as typical for the compiler's profile-guided optimization. Xezim's documents show how much the training matters: 14.6% less time when the profile came from the measured run itself, and 0.3–0.7% fewer instructions on CoreMark (12% on a loop-heavy memory model) with the bundled training. The ESSENT paper gained 2.86–2.99× on one processor, and 1.02–1.13× on two others, mainly by telling the compiler which branches are rare: the code in frequent use then fitted the cache. A profile gives the compiler this information.
- **S2 addresses the largest known difference.** Xezim ran four-state Ibex at 2.02× the speed of kirimasim native on 2026-12-12, without its JIT. Native code alone therefore does not explain the difference. Its README says that most logic runs on two-state executors that fall back where X or Z appear.
- **S3 has a published gain**, 1.13–1.30× on two large processors (C910 and C906), by Xezim's README. It gives no condition on the order of events, so the conditions above are this project's own. The ESSENT paper also places the update of a register inside the part that is skipped, which saves the test for a change as well.
- **S4 reduces machine code, and pays only where a design repeats itself.** Verilator's guide says that the instruction cache often limits large models. The deduplication paper reports up to 1.95× for a single run, on a design with eight large cores, and up to 2.09× for the total throughput of many runs at once. It also reports the price: reaching the signals through pointers took 12.4% more instructions on one design, every two-core design became slower, and single-core designs hardly changed. Ibex and CVA6 are single cores, so little is expected there. The GEMM array, with its many equal elements, is the case to try.
- **S5 follows from measurements of others.** In the ESSENT paper, usually only a few percent of the signals changed in a cycle. Grouping them into parts and skipping the parts without a change gave 1.5–11.5× the speed of Verilator on three processors. Larger parts need fewer checks but evaluate more than necessary, so there is a best size; parts of fewer than eight nodes were merged. For threads, the size of the design decides. In the Parendi paper, three small designs gained nothing on x86-64, as synchronization dominated. The RepCut paper reports 27.1× with 24 threads on a design with four large cores, partly because each thread then runs less code, and far less on its smallest design. Verilator's change log of 5.054 wakes workers only when there is enough work.

The simulators of the ESSENT, RepCut and deduplication papers work in whole clock cycles and do not keep the order of events inside one. Their gains therefore do not carry over to kirimasim as they are.

### How each trial runs

1. **Count first.** S2 to S5 start with a count on Ibex, CVA6 and the fixed 25: the share of evaluations whose inputs are all known, the share of clocked evaluations with unchanged inputs, the share of generated code that belongs to equal instances (on the GEMM circuits too), and the work per group against the cost of a wake. A trial whose share is too small to matter ends there, with the count recorded.
2. **One prototype at a time**, with its own proposal where a specification changes.
3. **The checks of every milestone** ("Rules every milestone keeps"): output, waveforms, order, exit status and counters on every tier in both state modes.
4. **Measure** under PERFORMANCE 5.3, with at least five alternated runs. S1 also reports workloads that were not used for training.
5. **Keep it** only when Ibex or CVA6 gains more than the spread of the runs and neither these two nor the geometric mean of the fixed 25 loses more than that spread. Otherwise the record says why it was dropped. S4 may help only arrays such as GEMM; whether that is enough to keep it is decided with its count.

### What is not taken

- Verilator's `--x-assign fast` and `--x-initial fast`: they replace X by a convenient value.
- Deferring `$display`, `$stop` and `$finish` to the end of an evaluation, as Verilator's multithreaded models do: it changes the order of effects.
- Compiling blocks of the hierarchy as separately scheduled libraries for speed: Verilator's guide says that this is likely slower than a flat model. It saves compile time and memory.
- Computing shared logic once in every thread, as RepCut does so that threads meet only once per cycle. A member would be evaluated several times, and counters and observers would see it. It is not part of S5.

### Sources

Read on 2026-12-19:

- Verilator's guide: [simulating](https://verilator.org/guide/latest/simulating.html), [verilating](https://verilator.org/guide/latest/verilating.html), [arguments](https://verilator.org/guide/latest/exe_verilator.html), [changes](https://verilator.org/guide/latest/changes.html).
- Xezim: [README](https://github.com/aionhw/xezim/blob/main/README.md), [building](https://github.com/aionhw/xezim/blob/main/docs/building.md), [command line](https://github.com/aionhw/xezim/blob/main/docs/command-line.md), [user guide](https://github.com/aionhw/xezim/blob/main/docs/user-guide.md).
- Emami, Bourgeat and Larus, [Parendi: Thousand-Way Parallel RTL Simulation](https://arxiv.org/html/2403.04714v2), ASPLOS 2025.
- Beamer and Donofrio, [Efficiently Exploiting Low Activity Factors to Accelerate RTL Simulation](https://escholarship.org/uc/item/64x147r1) (ESSENT), DAC 2020.
- Wang and Beamer, [RepCut: Superlinear Parallel RTL Simulation with Replication-Aided Partitioning](https://escholarship.org/uc/item/1345b80b), ASPLOS 2023.
- Wang, Nijssen and Beamer, [Don't Repeat Yourself! Coarse-Grained Circuit Deduplication to Accelerate RTL Simulation](https://escholarship.org/uc/item/0t72f27j), ASPLOS 2024.

## What this plan does not promise

- **Verilator's speed.** Even with all of the kernel-side path and everything outside the bodies gone, Ibex stays near 7% of Verilator by instruction count (arithmetic above). M3 and M4 address the rest; whether they reach R3 or R4 is not known. The roadmap names no ratio between 1.40% and the long-term candidates, and P15 does not set one.
- **Verilator's method.** P15 keeps the event-driven reference and its exact order. It does not read or follow Verilator's source (CLAUDE.md, clean room); any idea taken from published papers or documentation names its source in the note that uses it. Whether Verilator gets an exception limited in scope is decided after the research on Xezim above has been reviewed.
- **Gains on every design.** Designs whose RTL mostly stays on the interpreter, such as the CVA6 synthesis view, gain first from M1's wider eligibility, not from M2.

## Not confirmed

- How time per instruction changes as instructions are removed: at the P4 entry pair the ratio by time was 0.80 of the ratio by instruction count ([review 1.1](p4-onward-review-2026-11-29.md#speed)).
- How often M2's proof holds on designs other than Ibex and CVA6.
- The effect of the full M1 rollout on CVA6. The December 13 comparison isolates the change to feedback loops. The earlier 2.4× estimate remains unverified.
- Whether the census results change on the P4 exit build: they were measured at `5e41c1d1`.
- Whether the generated four-state code already avoids part of the work that S2 would leave out, and how often the conditions of S2 and S3 hold on Ibex and CVA6.
- The gain of S1 to S5 on kirimasim. The figures above come from other simulators, designs and machines.

## Approvals this plan needs

1. The plan was approved on 2026-12-12 and is listed in the README. The maintainer chose the order on 2026-12-02.
2. Publication of the M0 measurements was approved on 2026-12-12.
3. The M1 changes to [CODEGEN_SPEC](../spec/CODEGEN_SPEC.md) were approved and applied.
4. The M2 changes to [SCHEDULER_SPEC](../spec/SCHEDULER_SPEC.md) and the optional clock evaluator in [RUNTIME_ABI](../spec/RUNTIME_ABI.md) were approved and applied.
5. For M3, the separate decisions on F5 and F6, and an amendment of CODEGEN_SPEC's rule that no slot is removed or merged (C3).
6. For M4, the definition of the logical counters inside a range (PERFORMANCE 3, C2).
7. R1–R4 remain tracking metrics under the decision of 2026-11-29.
8. The trials S1 to S5 and their places were approved on 2026-12-19. Each change of a specification needs its own approval: CODEGEN_SPEC for S1 (the flags of generated modules), S2 and S4; SCHEDULER_SPEC and PERFORMANCE 3 for S3; SCHEDULER_SPEC and RUNTIME_ABI 8 for S5. Profiles in the release build (S1) change the release workflow and need approval too.
