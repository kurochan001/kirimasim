# Work order for Claude Code, 2026-11-29

[日本語](HANDOFF.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Status on 2026-12-24.** The dated notes and original November 29 task list below give the background.

- **P7 is complete.** The [exit record](docs/notes/p7-exit.md) gives the result of each gate and the work that continues.
- **0.7.2 is the latest release.** See the [changelog](CHANGELOG.md) for the fixes and the [follow-up work](docs/notes/composition-proposal.md#follow-up-work) for pending checks.
- **P15 is in progress.** The [remaining unclassified instructions](docs/notes/p15-m0-measurements.md#second-pass) account for 0.33% of the generated bodies on Ibex and 0.20% on CVA6. M1 supports mixed feedback loops. M2 handles closed copy chains. [Clock ordering](docs/measurements/2026-12-14/p7-parallel-m0/summary.md) still prevents both CPUs from using the single entry. [M3](docs/notes/p15-fewer-events-plan.md#implementation) starts with integer locals in two-state code. F5 and F6 are undecided. R1–R4 remain tracking metrics.

Written on 2026-11-29 at the maintainer's request, at commit `4c1f6610`, by the session that wrote the review and the three proposals named below (Claude Fable 5.2, working in a cloud workspace without the measurement inputs). It tells the Claude Code session that continues on the maintainer's machine what is approved, what to do next and where to stop. It names no private paths, machines or people.

When this file and a rule differ, the rule holds: [CLAUDE.md](CLAUDE.md), [AI_POLICY](docs/spec/AI_POLICY.md) and the specifications in `docs/spec/`. The maintainer's standing instructions in section 1 of the [handoff of 2026-11-14](docs/notes/claude-code-handoff-2026-11-14.md) still apply; three of them matter most here:

- Stage files by name, and push only when the maintainer says so, after the full `python3 tools/local_ci.py` has passed on the commits to push. Attach its summary and read `gh run list`.
- "おすすめで" approves the proposal it answers and nothing else. Never take it as approval of text for `docs/spec/`, of expected values or of anything you did not put to the maintainer.
- A change under `docs/spec/`, or of an existing expected value, needs the maintainer's approval first and an `Approved-by` trailer; never infer one.

**2026-12-01:** the maintainer judged P4 complete. T6 and T4's report at P4 exit are in the [exit record](docs/notes/p4-exit.md); the rest of this work order is unchanged.

**2026-12-02:** the maintainer started P5. The [P5 plan](docs/notes/p5-plan.md) (approved on 2026-12-02: items 1 and 3 to 16 of its decisions as recommended, with item 2 approved for external testing the next day) breaks P5 into work items and lists the first tasks in its [section 9](docs/notes/p5-plan.md#work-order); T2 below is its step P5.0 and comes first. T1 is done (P10 M1 is on `main`), T6 is done (P4's exit), and T5's CHANGELOG lines are in 0.4.0. The rules of this file still hold.

**2026-12-02:** the maintainer approved patching slang through a fork while fixes wait for upstream ([proposal](docs/notes/slang-fork-proposal.md), all decisions as recommended). CLAUDE.md, "Patches to slang", holds the rules; the [ledger](docs/notes/slang-patches.md) is empty. Stop and ask before the first patch, before a patch enters the pin, and before each pin update.

**2026-12-05:** the maintainer judged P5 complete, for 0.5.0 ([exit record](docs/notes/p5-exit.md)), and approved the [P6 plan for switch-level modeling, module paths and timing checks](docs/notes/p6-timing-plan.md) with all four additions to P6's scope (`trireg` and net delays, SDF, VPI for paths and checks). Its M0 comes next: the 2023 check of the specify contracts, the survey of open cell libraries and the proposals. The plan's items 3 to 5 come back for approval with M0. Later that day M0 was done ([survey](docs/notes/p6-cell-library-survey.md), [2023 check](docs/notes/p6-specify-2023-check.md)), its [first proposal](docs/notes/p6-checks-off-proposal.md) was approved, and M3a and M1a were implemented ([record](docs/notes/p6-checks-off-execution.md)). M3, the checks themselves, came next by the amended order; its [proposal](docs/notes/p6-timing-checks-proposal.md) was approved the same day, amended with the conditions of 31.9.2, and implemented ([record](docs/notes/p6-timing-checks-execution.md)). The [proposal for the rest of M1](docs/notes/p6-module-paths-proposal.md) was approved the same day, all eight items, and its six steps were implemented by 2026-12-06 ([record](docs/notes/p6-module-paths-execution.md)), with one amendment of O13 for ports. By the amended order, M4 (negative limits and the delayed signals) comes next. Its [proposal](docs/notes/p6-negative-limits-proposal.md) was approved on 2026-12-06 under the standing approval of the recommended choices, and it was implemented the same day ([record](docs/notes/p6-negative-limits-execution.md)). By the amended order, M2 (pulse control) came next: its [proposal](docs/notes/p6-pulse-control-proposal.md) was approved on 2026-12-06 under the standing approval of the recommended choices, and it was implemented the same day ([record](docs/notes/p6-pulse-control-execution.md)). By the amended order, M5 (charge storage and the rest of switch-level modeling) comes next: its [proposal](docs/notes/p6-charge-storage-proposal.md) was approved on 2026-12-06 under the standing approval of the recommended choices, and its implementation is next, in five steps. Step 1, `trireg` nets alone, was done the same day ([record](docs/notes/p6-charge-storage-execution.md)); step 2, the matrix of capacitive networks, passed the same day with no change to the implementation (same record). Steps 3 and 4, `alias` of parts with the errors of switch terminals and `inout` connections that are not collapsed, were done the same day (same record). Step 5, nets with a delay in a network, was done the same day (same record); it ends the five steps, and the maintainer judged M5 complete on 2026-12-06. M6 (SDF back-annotation) and M7 (VPI for paths, checks and delays) come next, each with its proposal first. M6 waits for the SDF standard, IEEE 1497-2001, which the private materials did not hold; the maintainer added it on 2026-12-06, so M6 starts with its proposal. M7's [proposal](docs/notes/p6-vpi-delays-proposal.md) was approved on 2026-12-06 under the standing approval of the recommended choices, to be implemented in four steps. Step 1, the objects of paths and checks, and step 2, reading their delays, were done the same day ([record](docs/notes/p6-vpi-delays-execution.md)); step 3, writing the delays of paths, was done the same day (same record); step 4, writing the limits of checks, with the Icarus comparison and the matrices on both tiers, was done the same day, which ends M7 (same record). Of the timing plan, M6 (SDF back-annotation) is next: its [proposal](docs/notes/p6-sdf-proposal.md) was approved on 2026-12-06 under the standing approval, and its five steps follow. Step 1, the reader and the annotation of module paths, was done the same day ([record](docs/notes/p6-sdf-execution.md)); the first part of step 2, timing checks other than those whose delayed signals O14 solved, was done the same day (same record), and so was the second part, O14's solve in the kernel (same record); step 3, `DEVICE` and gate delays, was done the same day (same record); step 4, the load points of `PORT`, `INTERCONNECT` and `NETDELAY`, was done the same day (same record); step 5, `INTERCONNECT` on nets with several sources, with the Icarus comparison over a cell library, was done the same day (same record), which ends M6's steps. M8, the acceptance, comes next and last: its netlist is synthesized with Yosys, a new tool that the maintainer approved on 2026-12-06, and its [proposal](docs/notes/p6-acceptance-proposal.md) was approved the same day, with OpenSTA and CUDD, built from source, to write the SDF file. Its four steps follow; the first two are what a synthesized netlist needs and kirimasim did not yet run: path destinations joined to other nets, and load points on selects. Step 1 was done the same day ([record](docs/notes/p6-acceptance-execution.md)): the prototype netlist now runs with its vector ports as Yosys writes them. Step 2 was done the same day too: SDF's `PORT` and `INTERCONNECT` now reach input pins connected to bits of vector nets, as a synthesized netlist connects them. Step 3 was done the same day: the design and the flow are in the repository (`bench/acceptance/`, `tools/acceptance_flow.py`, run by hand), and the netlist of 358 cells that Yosys makes runs beside its RTL on both tiers for 20,000 cycles with no mismatch and the same checksum as Icarus 13.0 (13.1 s against Icarus's 1.8 s on a release build). Preparing step 4, an SDF file from OpenSTA showed that step 2 took the drivers of other bits of a vector as the net's; this was corrected (`3910ddfc`). Step 4 was done the same day (same record), which ends M8's steps and so the steps of every milestone of the timing plan. With an SDF file from OpenSTA (its negative hold and removal limits joined to their partners, as IEEE 1497 asks) and the timing checks with negative limits on, the netlist runs on both tiers with no mismatch and the same checksum as Icarus 13.0, 19.5 s against Icarus's 2.15 s, and a setup violation caused on purpose is reported once, where expected. The times of the output changes differ from Icarus's only where Icarus uses the `ifnone` delay instead of a `COND` item's. The maintainer judged M8 complete on 2026-12-06. For the rest of P6, the [embedding plan](docs/notes/p6-embedding-plan.md) (`lib-create`) was written and approved the same day, with items 2, 3 (for 6a) and 5 as recommended. Release 0.6.0 (2026-12-06) holds the timing plan. The embedding plan's [M0](docs/notes/p6-embedding-m0.md) was approved the same day: Verilator 5.054 and kirimasim host a DPI-C library and Icarus 13.0 cannot, a call costs a few nanoseconds on Verilator, and LIB_EXPORT_SPEC, RUNTIME_ABI 7, CLI.md and UNSPECIFIED_BEHAVIOR M8 to M12 now hold its texts. M1, a library that runs on its own, was [approved](docs/notes/p6-embedding-m1-proposal.md) the same day: a library `embed`, a time slot that stays open across the host's calls, and how `lib-create` links the libraries. Its step 1, the core over the split time slot, is in work.

**2026-12-06 (documentation review):** a review of the documents changed since `0444094d` corrected them and, with the maintainer's approval, the specifications. What it left is in its [handoff note](docs/notes/doc-review-handoff-2026-12-06.md): seven places where the specifications and the code disagree, each waiting for the maintainer's choice of side (three of them end with exit code 3), and a missing test of `detect_overlap`.

**2026-12-06 (P6 complete):** the maintainer judged P6 complete with its timing plan, for 0.6.0, and moved its parallel execution and embedding parts to P7 ([roadmap](docs/notes/p3-p7-roadmap-revision.md)). Embedding M1 goes on as P7 work; the notes keep their P6 names.

**2026-12-07 (series review):** a review of the repositories of the series added [COMPATIBILITY.md](docs/COMPATIBILITY.md). The work it left for kirimasim (binaries in releases, a container image, a setup action, a runner for sv-tests and a check of COMPATIBILITY.md) is in [its handoff](docs/notes/claude-code-handoff-2026-12-07.md). It does not change this work order; each item starts with a proposal.

**2026-12-07 (0.6.1):** the maintainer judged the embedding plan complete, its five milestones M0 to M4 having met their exits, and released it as 0.6.1, a patch release of 0.6, as it was written for P6. The other parts of P7 are unchanged.

**2026-12-07 (embedding back in P6):** the maintainer returned the embedding plan, with the P8 preparation items 6a and 6b, to P6, as it was written for P6 and released in 0.6.1 ([roadmap](docs/notes/p3-p7-roadmap-revision.md)). P7 is now UVM and testbench performance, parallel execution and the final tuning of RTL speed; its next step is the maintainer's two UVM questions ([note](docs/notes/p7-uvm-workloads.md)).

**2026-12-11 (P7 baseline):** both questions were decided (2026-12-07 and 2026-12-08) and `spi_avip`'s transfer test runs. The first timed series of `spi_avip` by stage, on a cloud host, is in the [baseline note](docs/notes/p7-uvm-baseline.md), with five work items (W1 to W5) and their recommended order. The maintainer approved them on 2026-12-12, all as recommended; each still comes back as its own proposal before any code, starting with W1, the timing tool ([proposal](docs/notes/p7-uvm-timing-tool-proposal.md), approved on 2026-12-12 with its three questions answered (a); implemented the same day as `tools/uvm_workload_timing.py` with `bench/uvm/spi_avip.json`). W2, collecting less often, was approved on 2026-12-12 with its three questions answered (a), and its amendments are in RUNTIME_ABI 6, UNSPECIFIED_BEHAVIOR J10 and CLI.md 2.2 ([proposal](docs/notes/p7-w2-collection-pressure-proposal.md)). It was implemented the same day (`--collect`, `Interpreter::collectSafePoint`). W3, the design digest of the island tables, was approved on 2026-12-12 with its three questions answered (a), and its amendment is in CODEGEN_SPEC ([proposal](docs/notes/p7-w3-design-digest-proposal.md)). It was implemented the same day (`sir::write1`, `analysis::designDigest`, the optional `TableKey::design`). The W4 proposal, making write propagation faster with the same SIR, was approved on 2026-12-12 with the numbered ranges ([proposal](docs/notes/p7-w4-write-propagation-proposal.md)) and implemented the same day. The maintainer approved [W5](docs/notes/p7-w5-saved-sir-limit-proposal.md#implementation) on 2026-12-12 with (a) for both questions. Text and list storage now each allow 256 MiB. A refusal identifies the limit and the actual size. On the [maintainer’s host](docs/measurements/2026-12-12/p7-w5-implemented/summary.md), all five `spi_avip` tests produced the same standard output from saved SIR as from source. This completes the five items from the UVM baseline.

**2026-12-16 (0.6.2):** the maintainer released the P7 work so far as 0.6.2, a patch release of 0.6, to use it from other repositories; it is the first release with binary archives. P7 goes on.

**2026-12-19 (P7 complete).** P7 is complete in 0.7.0. [Exit record](docs/notes/p7-exit.md) · [Measurements](docs/measurements/2026-12-19/p7-exit/README.md) Continue the saved design database in P8 M1b, expression and FSM coverage in P12, and RTL optimization in P15. The external UVM comparison needs equivalent runs.

**2026-12-14 (practical verification):** a review of the series for what practical SoC verification needs left two items here, and each starts with a proposal: a phase for assertions on several clocks and the rest of the language (P16, approved on 2026-12-14 with its [plan](docs/notes/p16-assertions-language-plan.md)), and the proposals of P12 M4 and M5 (expressions and FSMs). They are in the [handoff of 2026-12-14](docs/notes/claude-code-handoff-2026-12-14.md). Nothing else in this work order changes.

## 1. What changed on 2026-11-29

Thirteen commits, `a8b9205d` to `4c1f6610`. All are documents; no file under `src/`, `tests/` or `tools/` changed.

| What | Where | State |
| --- | --- | --- |
| Review of P4 to P11 | [docs/notes/p4-onward-review-2026-11-29.md](docs/notes/p4-onward-review-2026-11-29.md) | Approved (its ten items). C1, C2 and C3 are not approved |
| What the approval changed | [Roadmap, "Amendments approved on 2026-11-29"](docs/notes/p3-p7-roadmap-revision.md#amendments-2026-11-29), PERFORMANCE 2, TEST_SUITE (the 145 human checks) | Approved |
| Four censuses of regions | [docs/notes/p4-region-censuses-proposal.md](docs/notes/p4-region-censuses-proposal.md) | Approved. [Results published with P15 M0](docs/notes/p15-m0-measurements.md). |
| P5.0, the inventory before minimal UVM | [docs/notes/p5-uvm-inventory-proposal.md](docs/notes/p5-uvm-inventory-proposal.md), [record of the runs](docs/measurements/2026-11-29/uvm-static-reach-probes.json) | Approved: items 1 to 3 and P5.1's three checkpoints. Not implemented |
| P10 M1, the result file | [docs/notes/p10-m1-proposal.md](docs/notes/p10-m1-proposal.md); CLI.md 2.2, 2.3, 2.8, 5; SCHEDULER_SPEC 16.2; SYSTEM_TASKS 10.4 | Implemented on main. VM, native and saved-SIR acceptance cases are in `tests/cli/run_result_tests.py` |
| P10 and P11 plans | Result file for runs that end early; the state digest over logical state | Edited; the plans stay proposed, except P10 M1 |

**What that session did not verify.** Take these as open until you have checked them.

- Only the static steps of local CI ran (`check_banned`, `sir_schema_drift`, `sir_op_inventory`, `check_spdx`, `check_suite_files`, `check_global_state`, `check_expected_change`). No preset was built and no test ran.
- The CI runs of `4da5bd3b` and `effd87cb`, the last commits that change `src/`, were replaced in the queue by later pushes. Whether a green run covers them is not confirmed.
- The runs behind the P5.0 proposal used a build of the 0.3.0 release commit `b1ad0cb96a40`, not the head.
- CLI.md 2.8 was written out in full from the tables of the P10 M1 proposal in the approval commit. The maintainer was asked to read it; if the implementation finds it unclear or wrong, propose an amendment and do not work around it.
- The sister repositories were read, not changed.

## 2. Before anything else

1. Pull `main` and confirm that the head contains `4c1f6610`.
2. Read `gh run list` for the head. If no green run covers `4da5bd3b` and `effd87cb`, say so before building on them.
3. Run the full `python3 tools/local_ci.py` once on the head and report its summary. It is the baseline for everything below.
4. Read the review, the roadmap's section of amendments, and the proposal of the task you start.

## 3. Tasks

Work on one task at a time. The order below is the recommended one; the maintainer chooses. At every **Stop**, report and wait. [Tasks in the roadmap](docs/notes/p3-p7-roadmap-revision.md#next-work)

### T1. Implement P10 M1 (`--result`, `--fail-on-error`)

- **Read:** the [proposal](docs/notes/p10-m1-proposal.md), CLI.md 2.2, 2.3, 2.8 and 5, SCHEDULER_SPEC 16.2, SYSTEM_TASKS 10.1 and 10.4.
- **Stop first:** the kernel's call for a severity report is part of the kernel's boundary. Write its RUNTIME_ABI entry as a review diff and wait for approval before committing anything under `docs/spec/`.
- **Do:**
  1. `front` returns the first error as fields beside the text it returns today.
  2. `kernel` gets the one place every tier calls for a severity report: it counts by severity and keeps the first error. The VM calls it; the lines on standard error stay as SYSTEM_TASKS 10.1 says.
  3. `driver`: the two options, the stages, the writer with the atomic write, and the `--help` text.
  4. `tests/cli/run_result_tests.py` with the cases of the proposal's table, and a unit test of the writer for code 3.
  5. One CHANGELOG line in English and Japanese; the user and reference manuals; the P10 plan and the README's P10 row say "implemented".
- **Done when:** every case of the table passes with the VM and with `--tier=native`; the files of the two tiers are equal apart from `timing` and `args`; no existing expected value and no PerfCount value changed; the full local CI passes.
- **Not in scope:** M2 and M3 of the P10 plan, and counting a failing assertion that has an else.

### T2. P5.0, items 1 to 3

- **Read:** the [proposal](docs/notes/p5-uvm-inventory-proposal.md) and its [record](docs/measurements/2026-11-29/uvm-static-reach-probes.json); in kirimasim-uvm-tests, `docs/kirimasim-stages.md`, `third_party/uvm.lock` and `tools/run_kirimasim.py`.
- **Do:**
  1. Repeat the ten probes and the stage 0 run on a build of the head, and record the results beside the first record.
  2. Write `docs/notes/p5-uvm-bringup.md` with its Japanese version: the pin by the fields of the lock file, links to the stages and short sets, how the suite is run against a local build, and the ledger of blockers by stage with its first row.
  3. Turn the probes into a generated matrix in `tests/suite/` (place of the construct × what reaches it × kind of static member), with its generator in `tools/`, written anew, by the rules of TEST_SUITE for generators and with mutants.
- The maintainer approved the pinned library for external testing on 2026-12-03. [Approval record](docs/notes/p5-uvm-bringup.md#the-pinned-library)
- **Not approved, do not start:** reporting several unsupported declarations in one run (item 4 of the proposal), and fetching the library in the nightly workflow.
- **Next, only when the maintainer says:** the first blocker is an associative array indexed by a class handle (1800-2023 7.8.3), at `src/base/uvm_policy.svh:51:19` of the pinned library. Write a proposal first (the rule, the one place that implements it, the matrix), then stop.

### T3. The census patch

The [measurement record](docs/notes/p15-m0-measurements.md) covers the runs below. The diagnostic patch itself is absent from `main`. These are the original instructions from November 29.

- **Read:** the [proposal](docs/notes/p4-region-censuses-proposal.md) and section 1.5 of the review.
- **Do:** `tools/census/region-census.patch` against one named base commit, with a unit test per counter inside the patch; the equality checks against the unpatched build on the fixed 25; the runs on Ibex and the CVA6 synthesis view; the files under `docs/measurements/<date>/` and a note with the tables.
- **Needs the maintainer's machine:** the saved SIR, the firmware and the reference binary for the two-state Ibex measurement are prepared artifacts that are not in the repository ([P4 profile](docs/notes/p4-performance-profile.md)).
- **Stop:** after the note. Read the results against the approved thresholds and report which of C1, C2 and C3 they call for; each rule changes only through its own proposal.
- **Must hold:** nothing of the census reaches `main` except the patch file, the measurements and the note. A census whose run differs from the unpatched build is discarded.

### T4. The tracked numbers of PERFORMANCE 2

With the next Ibex series, and every one after it:

- host instructions per simulated cycle beside the rungs R0 to R4 of the [review](docs/notes/p4-onward-review-2026-11-29.md#ladder);
- for both engines, T(N) − T(1) and the ratio of the two differences, beside the approved ratio (the tools under `tools/` that time CoreMark need a run bounded to one cycle);
- the share of island member evaluations that reach generated code on the CVA6 synthesis view, and the number of daily inputs with no generated call.

At P4 exit, report progress toward 1.40% of pinned single-threaded Verilator in two-state native. The required four-state runtime limit is 1.05× the pinned P4 entry build. Continue two-state performance work alongside P5. [Measurement protocol](docs/spec/PERFORMANCE.md)

### T5. Proposals to write, then stop

- Review the separate CODEGEN_SPEC proposal for selecting VM fallback within an island (`codegen-unsupported`).
- A key in `docs/counts.json` and support in `tools/readme_counts.py` for the number of human checks completed (TEST_SUITE, "Sampling by people").
- CHANGELOG lines for what users can see on `main` since 0.3.0 and is not listed under Unreleased: `--report-fusion`, fused evaluation of bounded islands, the equal-store bypass of service 20 and the slang pin.

<a id="two-state-measurements"></a>

#### Where two-state optimization belongs on the ladder

At P4 entry, Ibex retired 1.2% fewer host instructions per simulated cycle in two-state native than in four-state native. After the fixed-range equal-store change, the medians were 472,326 and 479,135 respectively (1.42% fewer). Both builds used two planes for signals declared four-state. [P4 entry profile](docs/notes/p4-performance-profile.md) · [Fixed-range write measurements, `final_build_summary`](docs/measurements/2026-11-28/ibex-fixed-variable-w.json)

Write the measurement plan below and submit it for review.

1. **Measure which bodies run.** In a four-state native diagnostic replay, use `--report-state-opt` for each island's known-version selection rate and `--report-tier=<file>` for member calls to generated code and VM entries. In `--stats=json`, the global fraction `island.evals2 / (island.evals2 + island.evals4)` counts island batches. Their sizes and execution costs vary. On `effd87cb`, Ibex finished at cycle 433,198 with all five CRCs matching. The global fraction was 53.23%, yet island 4 accounted for 57.18% of all member evaluations and selected the known version in 0 of 19,386,893 batches. Island 0 selected it in 1,732,718 of 1,732,797. In the first 2,000 cycles of the CVA6 synthesis view, 28.61% of batches selected the known version and 4.15% of member evaluations reached generated code. Measure the full run before using those shares to rank CVA6 work.
2. **Isolate F4 (width-matched integer temporaries).** Use island 0 for both explicit two-state and the guarded known version in four-state. Use island 4 for explicit two-state. For each path, compare the existing emitter with integer locals on the same saved SIR, storage layout and scheduler. Attribute executed host instructions per cycle to the body and to slot access separately for each island and for ordinary `CombAt` processes outside the islands. An earlier control replaced 76 `CombAt` temporary arrays with individual `W4` locals and produced identical machine code. Check which instructions the integer types eliminate. Time warm runs separately from diagnostics. Check each mode against its VM, including division by zero and out-of-range selects. [Generated-body control](docs/notes/p4-variable-write-sites.md)
3. **Evaluate F5 (one-plane storage) separately.** For `--state=2`, compare physical layouts with the same arithmetic and scheduler. Measure slot bytes read and written, cache behavior and elapsed time. Check saved SIR replay, waveform and VPI values, and compatibility at the runtime ABI and native-cache boundaries. Use these results and the T6 measurements to propose a rung for each optimization. Stop for review before implementation. F5 requires separate approval. [F4 and F5 design](docs/notes/p4-performance-proposal.md)

### T6. The P4 work that was already planned

- The combined island 4 and island 0 prototype reached 1.023% of Verilator in two-state mode. With the planned experiment complete, take the three pillars through the eight acceptance cases. [Roadmap](docs/notes/p3-p7-roadmap-revision.md)
- Pillars 1 and 2 (acceptance cases 1a to 1c, 2a and 2b) start beside the speed experiments. Begin with a short plan for pillar 1 and stop for the maintainer's go.

## 4. What only the maintainer can do

- Read CLI.md 2.8 as it was written out.
- Approve the RUNTIME_ABI diff of T1, and each proposal of T2 and T5.
- Decide when the first UVM blocker and pillars 1 and 2 start.
- [P12](docs/notes/p12-code-coverage-plan.md) M1, P10 M2a and [P12 M2](docs/measurements/2026-12-13/p12-m2/summary.md) are implemented. P12 M3 counts toggles. The [M4 rule for expressions](docs/notes/p12-m4-proposal.md) was approved on 2026-12-14; K1 of kirimasim-unr comes first as its own proposal.
- Decide the open approvals of the [P14 plan](docs/notes/p14-integrated-debug-plan.md#approvals) with the milestones that need them: the additions to P8's database for M2, slang-netlist for tests (M2), and pywellen for the Python service (M3). The plan and its [M0 proposal](docs/notes/p14-m0-proposal.md) were approved on 2026-12-23.
- Review the [P15](docs/notes/p15-fewer-events-plan.md) specification changes separately as they are proposed. The first M1 and M2 amendments are in place. Separate decisions remain for M3 storage and M4 counters.
- Measure [parallel execution M5](docs/notes/p6-parallel-execution-plan.md) with one to eight threads on the M0 workloads, including regression throughput.
- In the sister repositories: kirimasim-regress still lists the result file and the option that counts `$error` as proposed and not decided; kirimasim-uvm-tests lists associative arrays indexed by class handles under stage 2, while static storage makes them a need of stage 0.

## 5. Side milestones and approvals still open

Work on one side milestone at a time. Within P8–P11 the order remains P10 M1, P8 M1, P8 M1b, P8 M3 and then P9 when pillar 1 frames exist. On 2026-12-13 the maintainer approved the [P8 plan](docs/notes/p8-design-introspection-plan.md) and items 1–4 for M1, and item 1 of the [P12 plan](docs/notes/p12-code-coverage-plan.md). [P8 M1](docs/notes/p8-m1-proposal.md#implementation) is implemented. P8 M1b and M3, P9, P11, the remaining P10 items and the specifications for P12 M3–M5 need separate approval.

The [P13 plan](docs/notes/p13-waveform-viewer-plan.md) for working with the Surfer waveform viewer was approved by the maintainer on 2026-11-30, with its order: M1 right after P8 M1, M2 after P8 M3, M3 after P9 M5, M4 after M3, one side milestone at a time. Each milestone starts with its own proposal. pywellen 0.25.7 is approved for a check tool under `tools/` only, and Surfer's source may be read, but no code of it is copied into kirimasim. The [P14 plan](docs/notes/p14-integrated-debug-plan.md) for schematics, tracing and an integrated debug view in VS Code was approved by the maintainer on 2026-12-23, with M0 before P13 M1. The [M0 proposal](docs/notes/p14-m0-proposal.md) was approved the same day: a prototype on the branch `p14-m0` of kirimasim-vscode, with only the notes here. Its [results](docs/notes/p14-m0-measurements.md) meet the targets for layout and drawing and miss the one for source lines, because ports have no position in SIR or `inspect`. The layout times on WSL2 are still to come. The [proposal of M1](docs/notes/p14-m1-proposal.md) was approved on 2026-12-24, so M1 starts now, without waiting for P8 M1b, P8 M3 or P13. Each of its steps begins with the specification text for the maintainer to approve. elkjs is approved under the EPL-2.0 for the extension only, and Yosys and netlistsvg only as tools run in M0.

The [P15 plan](docs/notes/p15-fewer-events-plan.md) was approved on 2026-12-12. P12 M3 is implemented. P15 M3 still depends on the M0 instruction breakdown. The [parallel execution plan](docs/notes/p6-parallel-execution-plan.md), approved on 2026-12-07, belongs to P7. The [M0 study](docs/measurements/2026-12-14/p7-parallel-m0/summary.md) put the serial kernel share of two-state CVA6 at 37.54%, below the 50% threshold for M1.
