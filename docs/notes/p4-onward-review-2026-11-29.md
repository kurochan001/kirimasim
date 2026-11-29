# Review of the way forward from P4 (P4–P11)

[日本語](p4-onward-review-2026-11-29.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `effd87cb`. Status: **approved on 2026-11-29** (the ten items of [section 7](#approvals)). The approval is recorded in the [roadmap](p3-p7-roadmap-revision.md#amendments-2026-11-29), in PERFORMANCE 2 and in TEST_SUITE; `CLAUDE.md` and the code do not change. C1, C2 and C3 are not approved: each needs its own proposal after its census. The plans of P8 to P11 stay proposed; of them, only the edits of section 5 and the order of section 2 are approved. The text below is kept as it was reviewed, so it still speaks of proposals.

The review read the [P3–P7 roadmap](p3-p7-roadmap-revision.md), the [P4 performance proposal](p4-performance-proposal.md) with its [profile](p4-performance-profile.md), the [Ibex island plan](p4-ibex-island-plan.md), the [fixed-store results](p4-fixed-variable-w.md), the plans of [P8](p8-design-introspection-plan.md), [P9](p9-simulation-control-plan.md), [P10](p10-regression-outputs-plan.md) and [P11](p11-checkpoint-triage-plan.md), [Preparing P4–P7 for P8](p8-preparation.md), PERFORMANCE, CODEGEN_SPEC ("Static islands" and the P4 sections), TEST_SUITE (the P4 and P5 criteria), and the 51 commits from 0.3.0 to the base.

What it did not do: it ran no simulation and made no new measurement. Every number below is taken from the note named beside it; sums and ratios computed from those numbers are marked as arithmetic. It did not read the sister repositories (kirimasim-tests, kirimasim-uvm-tests, kirimasim-regress), the papers that the P4 proposal cites, or the source of any simulator.

## Summary

| # | Finding | Proposal | Section |
| --- | --- | --- | --- |
| 1 | The roadmap has a gate at 1.40% of Verilator and long-term candidates at 50–100%, with nothing between them. By arithmetic on the recorded attribution, removing every kernel-side instruction of the three large scopes brings Ibex to about 3.7% by instruction count, and removing everything outside the generated bodies to about 7.2% | Track a ladder of host instructions per simulated cycle, each rung tied to the change it depends on, and put the body-side items (F4, F5, F6) on it | [1.1–1.3](#speed) |
| 2 | Three approved rules decide how far the fused path can go, and none has a point at which it is looked at again | Decide them from four censuses that need no change of specification | [1.4–1.5](#rules) |
| 3 | The gate's reference run lasts about 0.10 s. Its recorded median moved between 0.1019 and 0.1097 s, which moves the time kirimasim must reach between 7.28 and 7.84 s | Report T(N) − T(1) for both engines beside the approved ratio | [1.6](#reference) |
| 4 | The gate and every experiment since 0.3.0 use Ibex, where all island member evaluations already reach generated code. On the CVA6 synthesis view 4.16% do | Track eligibility as a number, and bring the proposal on the whole-island fallback forward | [1.7](#beyond-ibex) |
| 5 | No rule says what happens if the planned experiments do not reach 1.40%. Work on pillars 1 and 2, which P5, P9 and P11 wait for, is not visible in the commits since 0.3.0 | Write the rule before the island 4 experiments, and let pillars 1 and 2 proceed beside them | [1.8](#gate-rule) |
| 6 | P8–P11 were proposed on one day. Their plans and the preparation note list 28 approval items, beside P4's six separate decisions, for one maintainer | An order of approvals, and one side milestone at a time | [2](#order) |
| 7 | P5.1 (minimal UVM) is the largest single step of the roadmap, comes before DPI-C, and has no inventory of what uvm-core needs | A P5.0 inventory, three checkpoints inside P5.1, and the long-lead decisions started during P4 | [3](#p5) |
| 8 | The 145 human checks moved three times and stood at 0 of 145 at P1 exit | Attach a share of them to each P5 milestone | [3.3](#human-checks) |
| 9 | P6 plans parallel execution while the kernel-side path, which one thread owns, holds about two thirds of Ibex's instructions | An entry criterion for the parallel part of P6 | [4](#p6) |
| 10 | Gaps in the P10 and P11 plans and in the roadmap's preparation section | Fixed with this review | [5](#side-plans) |

<a id="speed"></a>

## 1. Speed: where the remaining factor is

### 1.1 What the recorded attribution says

The [Ibex island plan](p4-ibex-island-plan.md) attributes estimated exclusive host instructions per complete Ibex cycle at `a07f2d66` (two-state native, 509,354 instructions per cycle without instrumentation). Its three rows are repeated here; the last column and the last three rows are arithmetic of this review.

| Scope | Generated body and slot access | Write and notification | Wake and enqueue | Dispatch and wait re-arm | NBA issue | Sum |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Island 4 | 18,172 | 60,218 | 20,156 | 69,374 | 0 | 167,920 |
| Island 0 | 7,179 | 30,355 | 8,545 | 35,914 | 5,960 | 87,953 |
| All 77 ordinary CombAt | 65,248 | 87,201 | 2,834 | 13,852 | 0 | 169,135 |
| Three scopes | 90,599 | 177,774 | 31,535 | 119,140 | 5,960 | 425,008 |
| Share of 509,354 | 17.8% | 34.9% | 6.2% | 23.4% | 1.2% | 83.4% |
| Outside the three scopes | | | | | | 84,346 (16.6%) |

The four columns to the right of the generated bodies are the kernel-side path of these scopes: 334,409 instructions per cycle, 65.7% of the total. "Outside the three scopes" is everything else: the other islands, the testbench and memory, the progression of regions, and what the probe did not attribute.

Single-thread Verilator 5.054 retired 6,491 to 6,492 instructions per cycle on the same input ([profile](p4-performance-profile.md), [fixed-store results](p4-fixed-variable-w.md)). The scenarios below are arithmetic on these numbers. They are not measurements and not predictions of time: the columns are estimates from sampled probes, necessary work is included in every column, and at the P4 entry pair the ratio by time (1.033%) was 0.80 of the ratio by instruction count (1.290%).

| Scenario | Instructions per cycle | Verilator's count divided by it |
| --- | ---: | ---: |
| P4 plan baseline (`a07f2d66`) | 509,354 | 1.27% |
| With service 20 v1 (W on, `34ed53e8`) | 472,319 | 1.37% |
| The 1.40% gate, if time per instruction stays as with W on | about 362,000 to 372,000 | about 1.75% to 1.79% |
| Every kernel-side instruction of the three scopes removed, the rest unchanged | 174,945 | 3.71% |
| Everything outside the generated bodies of the three scopes removed | 90,599 | 7.17% |
| 25% of Verilator by instruction count | 25,968 | 25% |
| 50% of Verilator by instruction count | 12,984 | 50% |

### 1.2 What follows from it

- **The direction of P4 is right.** Two thirds of the instructions are on the kernel-side path, and W, S, the fused region at the size of island 4 and the ordered NBA runs all aim there.
- **The kernel-side path alone does not reach the long-term candidates.** With all of it gone, and with everything else outside the bodies gone too, Ibex stands near 7% by instruction count. The remaining factor of about 7 to reach 50%, or 14 to reach 100%, is inside the generated bodies and their slot access. The items that work there are F4 (scalar locals), F5 (one-plane storage for `--state=2`), F6 (local intermediates) and backlog item A4 (optimization across members). F5 and F6 are "separate decisions" with no place in the order. A4 is listed for P3 in the [backlog](verilator-optimization-ideas.md); this review found no result for it under `docs/`.
- **Of the 65,248 instructions of the ordinary CombAt bodies, about 27,224 were counted in module code itself** ([variable-site note](p4-variable-write-sites.md)); the rest are services called from the bodies. The same split is not recorded for islands 4 and 0. It decides how much of the 90,599 is arithmetic and how much is access, so it is worth recording before choosing among F4, F5 and F6.
- **The roadmap names no number between 1.40% and 50%.** PERFORMANCE 2 says the formal P7 ratios are decided after P5 and P6 measurements. Until then nothing shows whether P5 and P6 keep the RTL path moving, or how far the approved model can go.

<a id="ladder"></a>

### 1.3 A ladder to track

The proposal is to track rungs in host instructions per simulated Ibex cycle (two-state native, the P4 gate's inputs and host), beside the approved gate. They are tracked numbers, not gates: the approved gate stays the ratio of elapsed times, and "a host-instruction regression threshold" stays the separate decision that the P4 proposal lists. Each rung names what it depends on, so that a rung that is not reached says which change is missing.

| Rung | Instructions per cycle | Depends on | Evidence before starting |
| --- | ---: | --- | --- |
| R0, today | 472,319 | Service 20 v1 (done) | Recorded |
| R1, the P4 gate | about 365,000 | Island 4 in the 00/W/S/WS experiments, island 0, ordered NBA runs (F1 to F3 at the size of the large islands, service 19 in a new version) | The plan's four-arm comparison |
| R2, one kernel entry per proven region and edge | 175,000 down to 90,000 | Ordinary CombAt processes admitted to regions (a change of the eligibility specification, already identified), the region kept across the NBA boundary where nothing can interleave (C1 below), remaining boundary writes | The closed-slot census of 1.5 |
| R3, compact bodies | 90,000 down to 26,000 | F4, F5, F6, optimization across the members of a region, pure copies that share storage (C3 below) | The split of body and access per scope; the pure-copy census of 1.5 |
| R4, the long-term candidate | 13,000 or fewer | Evaluating a whole active range without a test per member (C2 below), and what R3's profile shows | The dirty-density histogram that F7 already asks for |

The numbers of R2 to R4 come from the scenario table and are bounds of arithmetic, not targets a person has set. Approving the ladder means approving that these five numbers are recorded with every Ibex series and that the rung's dependencies are reviewed when a rung is missed.

<a id="rules"></a>

### 1.4 Three rules to decide on evidence

Each of these is a rule that the approved documents state today. The review does not ask to change them now. It asks to name the evidence that would reopen each, so that the decision is made on purpose and not by default.

- **C1, a region that ends at the NBA boundary.** F1 admits a batch "whose propagation would stay in the same Active queue entry", and F3 leaves the application of NBAs to the kernel at their logical positions. A clocked island therefore returns to the kernel between evaluating its members, applying its NBAs and settling the combinational members that those NBAs wake. Where the kernel can prove, in a given time slot, that nothing else can interleave (no other Active or Inactive event when the batch ends, an NBA queue that holds only the region's run, and no armed subscriber outside the region on a slot the run writes), one generated call could carry the region through commit and settle. This would amend SCHEDULER_SPEC and needs its own proposal. Whether it is worth writing depends on how often the condition holds, which the closed-slot census measures.
- **C2, the members visited inside an active range.** F7 keeps member-level decisions inside an active range ("no change to the members visited"), CODEGEN_SPEC's P4 item 3 asks to reproduce the evaluation order and the per-member counts, and PERFORMANCE 3 keeps `island.member_evals` and `slot.writes` equal to the logical events. Evaluating a member whose inputs did not change is invisible in values when the member has no side effect, its sensitivity covers everything it reads, a form without an evaluation at time zero has been triggered once, and an equal write notifies nobody; but it changes those counters. So today's rules give F7 the saving of skipping empty ranges only. Two ways exist if the density of dirty members is high: keep the counters exact by computing the logical dirty set beside the wider physical evaluation, or define the counters of such a range as counts of one tier, as PERFORMANCE 3.2 already does for `vm.instrs`. Which of the two, or neither, is a person's decision on the performance budget (AI_POLICY, "What humans hold"). What the papers cited for F7 do inside an active partition was not re-read for this review and is not confirmed here.
- **C3, every slot keeps its storage.** "No slot is removed or merged" (CODEGEN_SPEC, "Dependency graph, islands and level order"). Of the 833 island members of this SIR, 187 are singletons, all continuous assignments, 65 of them port connections ([Ibex island plan](p4-ibex-island-plan.md)). How many members are pure copies (the right side is one whole signal of the same type), and what share of evaluations and writes they have, is not recorded. P8 preparation 4a already lets a name share a slot with other names. If the share is large, letting an unobserved pure copy share its source's storage removes the member, its write and its notification at once, under the same observation rules as F6.

### 1.5 Four censuses before more Ibex-specific experiments

They count in diagnostic runs with the existing replay inputs, as the earlier probes did, and ship nothing. None needs a change of specification. Running them on Ibex, the CVA6 synthesis view and the fixed 25 keeps the answers from being about Ibex alone.

1. **Closed slots.** For each clock-edge time slot and each region: whether Active and Inactive hold only the region's members when its batch ends, whether the NBA queue holds only the region's run, and whether a subscriber outside the region is armed on a slot the run writes. Report the share of time slots and of member evaluations for which all three hold, and the reasons where they do not.
2. **Dirty density.** The histogram F7 asks for: per activation of a region or range, the share of members that are dirty.
3. **Pure members.** Per member: no side effect, sensitivity equal to its reads, the form of its first evaluation. Report the share of evaluations by members that meet all three.
4. **Pure copies.** Members that only copy one whole signal, with their evaluations, writes and changes per cycle, split by port connection and ordinary continuous assignment, and by whether an observer or a retain reason holds the destination.

<a id="reference"></a>

### 1.6 The gate's reference is a run of 0.10 s

One CoreMark iteration takes single-thread Verilator about 0.10 s. The recorded medians of that reference are 0.1097 s (P4 entry), 0.1029 s (`4fa11d58` series), 0.1061 s and 0.1019 s (the two fixed-store series) and 0.1045 s (2026-11-29). At 1.40% these ask kirimasim for 7.84, 7.35, 7.58, 7.28 and 7.46 s: a spread of 7.7% in the target that comes from the reference alone. A separate fresh paired build recorded in the profile gave 0.1448 s, and the profile notes that at this run length the times moved more between sessions than between option sets. On 2026-11-29 the first run of the reference took 0.3076 s against a median of 0.1045 s afterwards. How much of a warm 0.10 s run is start-up, which does not scale with cycles, is not confirmed.

The proposal keeps the approved gate and its protocol as they are, and adds one reported number: the difference T(N) − T(1) between the medians of the full run and of a run bounded to one cycle, for both engines, which the P4 proposal already uses for short daily inputs. If the two ratios differ by more than the spread between series, the P4 exit report shows both, and a person decides which the gate reads. A longer run (more CoreMark iterations for both engines) answers the same question at the cost of measuring time.

<a id="beyond-ibex"></a>

### 1.7 Beyond Ibex

- On the CVA6 synthesis view, 4.16% of island member evaluations reached generated code and the interpreter had 59.2% of self samples; the ratio to Verilator was 0.250% ([P4 proposal](p4-performance-proposal.md)). At `+n=200`, 14 of the 28 daily inputs made no generated call. The tracked CVA6 target is 0.30%, a factor of 1.2.
- On Ibex, where every member is eligible, two-state native ran at 2.38 times the VM on 2026-11-29 (README, "Simulation speed"). That eligibility on CVA6 would bring a factor of that order is an inference of this review, not a measurement.
- CODEGEN_SPEC's reason `codegen-unsupported` sends a whole island to tier 1 when one of its instructions cannot be generated. The P4 proposal asks for a separate specification proposal before that rule changes, and for the investigation of the rejecting forms "in parallel as a scoped problem".

The proposal is to track two numbers with every series, beside the times: the share of island member evaluations that reach generated code on CVA6, and the number of daily inputs with no generated call; and to write the specification proposal for a fallback narrower than the whole island before the island 0 work, since it is the one known rule that keeps a real design on the interpreter.

<a id="gate-rule"></a>

### 1.8 If the gate is not reached

The [fixed-store results](p4-fixed-variable-w.md) project 93,212 to 177,422 instructions per cycle saved by W, island 4 and island 0 together, against a budget of about 123,704. The range spans the budget, so not reaching 1.40% with the planned experiments is a real possibility, and the roadmap has no rule for it.

Of the 51 commits from 0.3.0 to the base, the implementation commits are on pillar 3 (fusion of bounded islands, service 20) and none names pillar 1 (suspending calls, generated continuations); one adds a test for observers of equal writes. Pillars 1 and 2 are what the later phases wait for: P5's sampling, coverage, VPI and DPI-C use the observation and commit boundaries, P9's pause needs pillar 1's frames, and P11's checkpoints need them too.

The proposal has two parts.

- **A rule written before the island 4 experiments.** After the four-arm comparison on island 4 and the island 0 step, add up the measured savings on one build. If they are below the budget, no further Ibex-specific experiment starts inside P4 by default. A person then chooses between the census of C1 with a proposal for R2, and an amendment that turns the 1.40% gate into a tracked number so that P4 exits on pillars 1 and 2 and on pillar 3's acceptance cases, with the speed work continuing beside P5.
- **Pillars 1 and 2 proceed beside the speed experiments.** Their acceptance cases (1a to 1c, 2a and 2b) do not depend on the speed gate. Starting them now shortens the wait of P5.1, P9 M1 and P11 M1. The bounded bytecode pilot is the item to defer if time is short: its measurement list includes the directed UVM workload, which exists only after P5.1.

<a id="order"></a>

## 2. Order of work and dependencies

```text
P4 pillar 1 (frames) ──► P9 M1 (pause) ──► P11 M1 (checkpoint, tier 1) ──► P11 M2, M3
        │                    │
        │                    └──► P9 M2 ──► P9 M5
P4 pillar 2 (observation) ──► P5.4 SVA, P5.5 coverage, P5.6 VPI
P5.5 coverage ──► P10 M2 (coverage JSON and merge rule)
P4 4a (name table) ──► P8 M2, P9 M3
P8 M1 (model) ──► P8 M1b (database) ──► P10 M3 (fingerprint)
              └──► P8 M3 (Python) ──► P9 M5
P5 (class heap, RNG, DPI-C rule) ──► P11 M1 on testbenches, P11 M5
P10 M1 (result file): needs nothing
```

- **What can start today without waiting for P4:** P10 M1 and P8 M1. Both are small next to the phases, and neither touches the kernel's hot path.
- **One side milestone at a time.** P8 to P11 hold seventeen milestones outside the separate proposals (P8: 4, P9: 5, P10: 3, P11: 5). With P4 and P5 as the main line, the proposal is to keep one of them in work at a time, in this order: P10 M1 (the regression tool has no documented file to read without it), P8 M1, P8 M1b, P8 M3, then P9 once pillar 1's frames exist. The plan of kirimasim-regress was not read for this review, so the first place of P10 M1 is to be confirmed against it.
- **An order of approvals.** The four plans and the preparation note list 28 numbered approval items (P8: 9, P9: 7, P10: 4, P11: 6, preparation: 2), and the P4 proposal leaves six separate decisions open. The proposal is to take them in the order in which they unblock work: (1) the censuses of 1.5 and the rule of 1.8, which cost no specification; (2) P10 M1's CLI amendment; (3) P8 M1's specification, command and dependency table; (4) P5's long-lead decisions of 3.2; (5) the specification proposal on the whole-island fallback. CONTROL_SPEC and CHECKPOINT_SPEC can wait until pillar 1 has landed, since both depend on frames that do not exist yet.

<a id="p5"></a>

## 3. P5

### 3.1 An inventory before the order is fixed (P5.0)

P5.1 asks for a directed UVM test through build, connect and run phases with an objection and a FIFO or analysis port. The FAQ says the development front end reads the UVM package and that executing it needs broader class, constraint and synchronization support. This review found no document in this repository that lists what uvm-core needs by mechanism, as P5.4 plans to do for the 59 SVA diagnostics of CVA6. Two questions decide the order of P5.1 to P5.6 and are not answered here:

- **DPI-C before or after minimal UVM.** P5.1 comes before P5.2 (DPI-C). Whether the pinned uvm-core can be compiled with its use of DPI-C switched off by its own macros is not confirmed. If it cannot, the import side of DPI-C comes before P5.1.
- **Unsupported constructs that the test never reaches.** CLI.md 5 ends a run with code 2 when making SIR meets an unsupported construct, and never ignores one silently. A library holds much that a minimal test does not use (its register layer, for example). Whether kirimasim makes SIR for a class or method that nothing reaches was not confirmed in this review. If it does, either everything the package contains is supported before the first test runs, or a specified rule lets such a construct end the run only when it is executed. The second is a change of CLI.md and SIR_SPEC and a person's decision; it does not loosen any diagnostic of illegal input.

The proposal is a step P5.0 before P5.1: pin uvm-core with the reviewed licence, run it through the front end, and record every diagnostic by mechanism with counts, the two answers above, and the order of P5.1 to P5.6 that follows. If kirimasim-uvm-tests already holds such an inventory, P5.0 links it from the roadmap.

P5.1 is also the largest single step. By what the UVM library is generally known to rely on (parameterized classes with static members, the built-in synchronization classes, process control, string-keyed containers), much must work before one transaction passes; the inventory confirms or corrects that list. Three checkpoints inside it would show progress earlier: static initialization reaches `run_test`; the phases run and an objection ends the test; one transaction passes through a FIFO or an analysis port with a stable trace.

### 3.2 Decisions with a long lead

Each needs a person, and some need checks outside the repository, so they are cheaper to start during P4 than at the milestone that uses them:

- the uvm-core revision and its licence review (P5.1);
- the fiber library for DPI-C tasks that wait, which `fiber_backend` isolates (P5.2);
- the constraint solver behind `solver_adapter`, already listed as a separate decision (P5.3);
- cocotb in CI as a new tool (P8 preparation 5e);
- which of P5 and P8 M2 implements the static VPI objects (P8 preparation 5a).

<a id="human-checks"></a>

### 3.3 The 145 human checks

TEST_SUITE records that the deadline of the 145 checks moved from P1 to P2 on 2026-11-14, to the old P4 on 2026-11-22 and to P5 on 2026-11-26; the README records 0 of 145 at P1 exit. A criterion that sits at the exit of the longest phase and has moved three times is a risk to that exit.

The proposal is to attach a share of the checks to each P5 milestone, chosen by the mechanisms the milestone touches, and to record the completed count in `docs/counts.json` and the README as other counts are. This would amend TEST_SUITE and needs approval; the total and the rule that a person does the checks stay as they are.

<a id="p6"></a>

## 4. P6

P6 holds switch-level work, embedding (`lib-create`) and parallel execution. The P4 proposal already requires disjoint writers and a deterministic commit before a fused region becomes a parallel task. One thing is missing: when the parallel part is worth starting. On Ibex the kernel-side path of the three scopes, which one thread owns, holds about 65.7% of the instructions (1.1). While that share is large, parallel regions have little to divide.

The proposal is an entry criterion for the parallel part of P6: the share of the kernel-owned serial path on the workload chosen for the scaling measurement is below a threshold that a person sets when R2 has been measured. Switch-level work and embedding do not depend on it and can go first.

<a id="side-plans"></a>

## 5. P8–P11: changes made with this review

These are edits to notes that are themselves proposed and not yet approved.

- **[P10 plan](p10-regression-outputs-plan.md).** M1's exit criteria covered the reasons of SCHEDULER_SPEC 16.2, which are reasons for a simulation to end. A run that ends before the simulation starts (exit code 2 for the command line or the input, unsupported constructs included; code 3 for an internal error) was not covered by that text, and it is the commonest way a regression fails. M1 now writes the file in those cases with the stage that ended the run and the first diagnostic, puts the fields that differ from run to run in one object, writes the file under a temporary name and renames it, and states what a missing file means.
- **[P11 plan](p11-checkpoint-triage-plan.md).** The per-slot digest was a hash of the saved form of the Context, to compare a passing and a failing run, two versions of the RTL, or tier 1 and tier 2. The saved form holds frames, whose layout differs by tier, and every slot, so two versions of the RTL differ from time 0. The plan now defines the digest over the logical state in an order independent of tier and addresses, adds a scope by hierarchical name for comparing designs, leaves the treatment of signals without storage to the M4 proposal, and asks M4 to measure the cost. It also states that derived state (analysis tables, the bindings of services 19 and 20, observation generations, the native module) is rebuilt on restore and not saved, and that an in-process snapshot under P6's threads needs the workers parked where they hold no lock the child needs.
- **[Roadmap](p3-p7-roadmap-revision.md).** Its preparation section listed P8, P9 and P11 but not P10. It now names P10's items: the option that counts `$error`, the coverage JSON written with P5.5, and the fingerprint from P8 M1b.

Not changed: the P8 and P9 plans. One remark on P9 for its M1 proposal: R2 of 1.3 reduces the number of kernel entries, and with them the stop check points that P9 lists ("before each event"). The exit criterion of P9 M1 (pausing at chosen time-slot boundaries) does not depend on them, but the latency of a pause request during a long fused call is worth stating in CONTROL_SPEC.

## 6. Small items found on the way

- `CHANGELOG.md` says "No changes yet" under Unreleased, while `main` has, since 0.3.0, `--report-fusion` (CLI.md 2.3), fused evaluation of bounded islands, the equal-store bypass of service 20 and a new slang pin. Earlier releases wrote their section at the release commit, so this may be the practice; it is noted so that the next release does not miss them.
- The fixed-store note leaves "per-site invalidation or safe rebind" open before P5. P11's restore now relies on bindings that can be made again (section 5), which gives that item a second user.

<a id="approvals"></a>

## 7. Approvals this note needs

All ten items were approved on 2026-11-29.

1. This note, and the lines that point to it in the roadmap and the documentation guide.
2. The ladder of 1.3 as tracked numbers, recorded with every Ibex series.
3. The four censuses of 1.5 as diagnostic runs.
4. The reported difference T(N) − T(1) of 1.6.
5. The two tracked eligibility numbers of 1.7, and the order of the whole-island fallback proposal.
6. The rule of 1.8, and starting pillars 1 and 2 beside the speed experiments.
7. The order of side milestones and of approvals of section 2.
8. P5.0, the three checkpoints of P5.1 and the share of the 145 checks per milestone (the last amends TEST_SUITE).
9. The entry criterion for the parallel part of P6.
10. The edits to the P10 and P11 plans and to the roadmap's preparation section (section 5).

C1, C2 and C3 are not proposed for approval here. Each needs its own proposal after its census.

## 8. First requests to Claude Code

```text
Write the proposal for the four censuses of
docs/notes/p4-onward-review-2026-11-29.md section 1.5; do not implement.
Create docs/notes/p4-region-censuses-proposal.md (English, main) and .ja.md:
- for each census, the exact counters, where they are read in the kernel or
  the generated module, and the report's format;
- how the diagnostic build is kept out of the shipped simulator (no runtime
  option, no environment variable, as in the island 4 experiment rules);
- the inputs (Ibex, the CVA6 synthesis view, the fixed 25) and the
  measurement conditions to record;
- for each census, the result that would justify writing a proposal for
  C1, C2 or C3, and the result that would close the question.
Change nothing under docs/spec/. Stop and wait for a person's approval.
```

```text
Write the P5.0 inventory proposal; do not implement.
Read docs/notes/p4-onward-review-2026-11-29.md section 3.1 first.
Create docs/notes/p5-uvm-inventory-proposal.md (English, main) and .ja.md:
- how uvm-core is pinned and how its licence is recorded for a person's
  review (do not add the dependency);
- a tool that runs the pinned package through `kirimasim parse` and through
  making SIR, and groups every diagnostic by mechanism with counts;
- how the two open questions are answered by running, not by guessing:
  whether the package compiles with its DPI-C use switched off by its own
  macros, and whether kirimasim makes SIR for code that nothing reaches;
- the three checkpoints of P5.1 as tests written anew for kirimasim.
Mark what was not checked as "not confirmed". Stop and wait for approval.
```

```text
Write the proposal for P10 M1 only; do not implement.
Read docs/notes/p10-regression-outputs-plan.md first.
Create docs/notes/p10-m1-proposal.md (English, main) and .ja.md with the
schema kirimasim.result/1, the CLI.md amendment for --result=<file> and for
the option that counts $error, the stages named for a run that ends before
the simulation starts, the atomic write, and a test for each exit code of
CLI.md 5. Stop and wait for a person's approval.
```

## 9. Follow-up (2026-11-29)

The three requests of section 8 were written as proposals. All three were approved on 2026-11-29 with the recommended choices: a patch on a pinned base for the census build, the proposed thresholds, `--fail-on-error` off by default, and P5.1 exiting at its third checkpoint.

- [Four censuses of regions](p4-region-censuses-proposal.md).
- [P5.0, the inventory before minimal UVM](p5-uvm-inventory-proposal.md). It corrects section 3.1: the sister repository kirimasim-uvm-tests, which this review had not read, already holds the pinned library, bring-up stages with short sets, and the language features per stage. It also answers the two questions of 3.1 from runs: the pinned library runs with its use of DPI-C switched off by its own macro, and kirimasim 0.3.0 makes SIR on demand except for static storage.
- [P10 M1, the result file](p10-m1-proposal.md). The plan of kirimasim-regress, read for it, has its kirimasim adapter read this file, which confirms the first place of P10 M1 in section 2.
