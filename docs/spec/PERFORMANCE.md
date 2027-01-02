# PERFORMANCE: performance

[日本語](PERFORMANCE.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Stable operation counts detect added work, while elapsed-time and
memory measurements answer different questions; see the [benchmark
record](../BENCHMARKS.md).

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; new P4 (mixed VM/native execution foundations) and P7 (final performance tuning) are inserted, old P4→P5 and old P5→P6, with tier numbers unchanged ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

**Revision (2026-11-29):** tracked instruction rungs, a differential timing beside the P4 gate's ratio and two eligibility numbers are added to 2 (approved; [review](../notes/p4-onward-review-2026-11-29.md)).

Priority: P1. Status: **approved (2026-10-15)**. The design specification's "performance goals and measurement" was summarized and rewritten, and the points it left open (the names of the counters and how they are written, the form in which PerfCount measures runs, the thresholds of the nightly measurement) were added. On 2026-10-17 the counter `proc.kept_peak` was added to 3.2 (approved). On 2026-10-18, comparing the exit code was added to 4.2 (approved). The same day, the heading of 4.1 was corrected, and 5.1 was marked as not implemented yet (approved). The same day, the premise in 5.1 that macOS runners cannot be had was corrected (approved). On 2026-10-20, 5.1 was implemented on Linux (approved). On 2026-10-30, the counter `nba.slot_peak` was added to 3.2 with the counter, as 3.2 asks.

This document sets kirimasim's performance goals, its event counters, the regression test by counts (PerfCount), and the conditions of wall-clock benchmarks. The reasons for ending follow SCHEDULER_SPEC.md 16, and the form of `--stats=json` follows CLI.md.

## 1. Approach

- **CI passes or fails by counts.** Wall-clock time swings widely with the machine's load, the level of optimization and the CI runner. The number of evaluations and assignments is the same every time for the same input and the same options. A fix of correctness can multiply the number of evaluations while the tests still pass, and measuring wall-clock time now and then hardly notices it (a rule of the design specification).
- **Wall-clock time is recorded and reported, but not used to pass or fail.** Counts do not show the cost of one operation or how memory grows. So wall-clock time, the peak RSS and the build time are measured nightly, and a worsening is reported (5).
- **People set the performance budget.** Changes to PerfCount's expected values and to thresholds need a human's approval (AI_POLICY.md; TEST_SUITE.md's rules on expected values).

## 2. Goals (draft)

The numbers are rough aims. Speed ratios are defined uniformly as `(reference simulator runtime) / (kirimasim runtime)`, so larger ratios mean kirimasim is faster. P3 exit speed targets are fixed below for Ibex/CoreMark; P7's gates are fixed below as well (approved 2026-12-15).

| Measure | Goal (draft) | How measured | Stage measurement starts |
| --- | --- | --- | --- |
| sv-tests | On the simulation tags, as many passes as Verilator or more | The sv-tests harness. The tags are defined by an amendment to TEST_SUITE.md before M6 | P1 (M6) |
| 4-state correctness | The 4-state tests of our own test suite match their expected values; any difference can be explained | The test suite | P1 |
| Speed (2-state RTL, P3 exit) | 1% (0.01x) or more of single-threaded Verilator (within 100x Verilator runtime) | CoreMark on Ibex; median of 5+ runs after compile/cache prep, with CRC and final cycle count verified first | P3 (CVA6 synthesis view tracked toward 0.2% next target; Ibex gates P3) |
| Speed (4-state RTL, P3 exit) | 3.0x or more of Icarus (`vvp` runtime) | CoreMark on Ibex; median of 5+ runs after compile/cache prep, with CRC and final cycle count verified first | Tier 1 baseline in P1, compared in P3 |
| Speed (RTL long-term / P7 candidate) | 4-state: 10x or more Icarus; 2-state: 0.5x to 1x Verilator single-threaded | CoreMark on Ibex, CVA6 (a long-term candidate; P7's gates are below) | P7 |
| Speed (UVM) | 100 times or more a qualified open-source reference simulator as long-term candidate | Same UVM AVIPs; record enabled/disabled overhead and per-transaction time from P5; P7 tries the reference and gates on no regression (below) | P5 (measurement), P7 (gate below) |
| Time to start running | Tier 1 starts right after elaboration. Tier 2 too is faster than Verilator | The same design, from starting to read the files to the first evaluation at time 0 | P1 (tier 1), P3 (tier 2) |

- Preserve the [0.3.0 P3 exit measurements](../BENCHMARKS.md#p3-performance-targets) and their recorded conditions. Continue measuring the fixed daily 25 and Ibex through P4–P6 to detect regressions on existing RTL.
- Speed is compared not only by run time but also by total time. The total is the time of elaboration, plus the build time, plus the number of tests times the run time of one. Tier 2 starts later by its build, but overtakes in regressions with many tests.
- Record the exact simulator build for each timing comparison. Icarus 13.0 is the fixed P1 probe reference. Verilator 5.054 was selected for new comparisons on November 14; retain the original tool versions on earlier measurements and test oracles. [Comparison setup](../notes/maintainer-todo-2026-11-14.md) · [Test oracles](TEST_SUITE.md)
- Pin the UVM reference by repository and revision or release, binary hash, and run options. Normal Computing's CIRCT fork was the initial candidate. If it is unavailable, evaluate an open-source replacement on the same unmodified AVIP and UVM revisions. Before timing, verify the state mode, assertion and coverage settings, the finish, transaction counts, scoreboard outcomes and UVM diagnostics. If no candidate supports an equivalent run, record the comparison as pending. A comparison between kirimasim builds records progress on the workload.
- When comparing with Verilator, kirimasim's 2-state approximation (`--state=2`; P3) and exact 4-state (`--state=4`, the default) are treated as separate conditions.
- The project's [clean-room policy](AI_POLICY.md#clean-room) excludes commercial simulator runs, comparisons and output from its performance measurements.

For P4 exit, the Ibex/CoreMark four-state native runtime must be at most
**1.05×** the pinned P4 entry build’s four-state runtime on the same host.
The two-state native target is **1.40%** of pinned single-threaded Verilator
5.054 with P3 options. Report progress at P4 exit and continue measuring
alongside P5, including when the exit result is below target. Verify CRCs
and final cycle count and report both absolute runtimes and the four-state /
two-state speed ratio.
Track the CVA6 synthesis view toward **0.30%** in 2-state and the fixed
25 native/VM geometric mean toward **1.05×** its new quiet-host
baseline. Include absolute VM and native times and triage any
reproducible per-workload slowdown over 10%.

**P7 gates (approved 2026-12-15, [P7 exit proposal](../notes/p7-exit-proposal.md)).** P7 closes on these, measured on the exit commit on the maintainer's measurement host under 5.3; the reference series are the P15 M1 series of 2026-12-13 (`1dfb0c6b`) for Ibex and CVA6, the daily series of 2026-12-12 for the fixed 25, and the W5 series of 2026-12-12 for `spi_avip`. The proposal also lists the gates that are not about speed (G1 and G7 to G12).

- Ibex/CoreMark four-state native: at least **3.0×** Icarus 14.0 devel, and a full-run median at most **1.05×** the reference series'.
- Ibex/CoreMark two-state native: at least **1.0%** of single-threaded Verilator 5.054, and a full-run median at most **1.05×** the reference series'. The 1.40% target and the rungs R1 to R4 are reported, not gated; they belong to P15 and later phases.
- CVA6 synthesis view two-state native: at least **0.30%** of single-threaded Verilator 5.054.
- The fixed 25: a geometric mean of native speed against the VM at least **0.95×** the reference series'; a workload slower than in the reference series by more than 10% is triaged.
- `spi_avip`: the median of each of the five tests, from source and from saved SIR, at most **1.05×** the reference series'; the time with functional coverage and with line, branch and toggle coverage, each on and off, is recorded.
- The UVM reference: Verilator 5.054 and Xezim 0.11.7 dev are tried on `spi_avip` under the rules above; without a qualified candidate the comparison is recorded as pending.

**Tracking added on 2026-11-29 (approved; [review](../notes/p4-onward-review-2026-11-29.md)).**

- Every Ibex series records the host instructions retired per simulated cycle in 2-state native, beside the [tracked rungs](../notes/p4-onward-review-2026-11-29.md#ladder) R0 to R4. The rungs are tracked numbers, not gates. When a rung is missed, the changes it depends on are reviewed. A threshold on host instructions for regressions stays a separate decision.
- Track the two-state target using the ratio of the full-run medians. For both engines also report T(N) − T(1), the full-run median minus the one-cycle median, and the ratio of these differences. When the ratios differ by more than the spread between series, highlight the discrepancy at P4 exit for human review.
- Record with every series the share of island member evaluations that reach generated code on the CVA6 synthesis view, and the number of daily inputs with no generated call.

## 3. Event counters

### 3.1 Form and output

- A counter is a pair of a name and an unsigned 64-bit value. The name has the form `<area>.<content>` and uses only lower-case letters, digits, `_` and `.` (for example `sched.time_advances`).
- The table of counters belongs to the Context. There are no global counters (CLAUDE.md).
- With `--stats=json`, when the run ends, all counters are written as one JSON object on **the last line of standard output** (CLI.md 3). The items are in the order the counters were added, the same every time.
- The only item that is not a number is the reason for ending, `sim.end_reason` (a string; the names of SCHEDULER_SPEC.md 16.2). PerfCount compares string items for exact equality (4).
- Counters are always counted, in every build including release. Counting is one addition only, inside kernel, VM or front.
- **Determinism:** for the same version of kirimasim, the same input and the same options, the values are the same whatever the OS, the compiler or the kind of build (dev, release, asan, ubsan). So nothing is counted that depends on the workings of the standard library (how many times a `std::vector` allocates, the size of a hash table and so on). Of memory allocation, only the objects the kernel allocates itself are counted (P4).

### 3.2 List of counters

"Stage" is the stage that adds the counter. A counter not in the table is added to this document when it is added (in the same PR is fine).

| Name | What it counts | Stage |
| --- | --- | --- |
| `front.files`, `front.syntax_trees`, `front.errors`, `front.warnings` | Files read, syntax trees, errors and warnings (those there now) | P0 |
| `sir.slots`, `sir.processes`, `sir.subroutines`, `sir.blocks`, `sir.instrs` | The size of the SIR made, to notice when `front`'s lowering adds needless instructions | M4 |
| `sched.time_slots` | Time slots run | M4 |
| `sched.time_advances` | Times the time advanced | M4 |
| `sched.active_loops`, `sched.reactive_loops` | Iterations of the active and reactive sides of the reference algorithm (SCHEDULER_SPEC.md 3) | M4 (reactive in P5) |
| `sched.events.<region>` | Events run in each region. `<region>` is a name of SCHEDULER_SPEC.md 2.1 in lower case with `_`: `active`, `inactive`, `nba`, `observed`, `reactive`, `re_inactive`, `re_nba`, `postponed` and so on. A region with no events is written as 0 | M4 |
| `proc.wakeups` | Times a process was woken to be evaluated (including the start at time 0) | M4 |
| `proc.created`, `proc.finished` | Processes made (children of fork included) and processes that ended | M5 |
| `proc.kept_peak` | The most process records kept at once (live ones, and ended ones not yet freed; SCHEDULER_SPEC.md 10.8) | P1 |
| `slot.writes` | Writes to slots (blocking assignments, continuous assignments, NBA updates) | M4 |
| `slot.changes` | Of those writes, the ones that actually changed the value | M4 |
| `nba.scheduled` | NBA updates scheduled | M4 |
| `nba.slot_peak` | The most updates of NBAs with no delay held at once in a time slot's arena, which is freed as soon as none of them waits (SCHEDULER_SPEC.md 5) | P1 |
| `wait.subscriptions`, `wait.monitor_evals` | Registrations of slot subscriptions, and re-evaluations of the expression of a monitor record (SCHEDULER_SPEC.md 9.5) | M4 |
| `vm.instrs` | Instructions tier 1 ran | M5 |
| `sim.end_time` | The time at the end (in steps of the design's precision) | M4 |
| `sim.end_reason` | The reason for ending (a string) | M4 |
| `island.evals2`, `island.evals4` | Evaluations of static islands (2-state and 4-state versions) | P3 |
| `island.count`, `island.members`, `island.member_evals` | Static islands made by analysis; processes in them; evaluations of their members (approved 2026-11-14; CODEGEN_SPEC.md "Static islands") | P3 |
| `mem.objects`, `gc.runs` | Objects the kernel allocated, and runs of the GC | P5 |
| `assertion.attempts`, `assertion.successes`, `assertion.vacuous`, `assertion.failures`, `assertion.disabled`, `assertion.pending` | For designs with concurrent properties, the attempts started, nonvacuous successes, vacuous successes, failures, disabled attempts and attempts still pending at the end of the run. Counts include assert and cover properties and are independent of the execution tier. | P5 |
| `assertion.concurrent_omitted` | Concurrent assertion sites omitted by request. Report when requested or when saved SIR records omissions. |
| `assertion.residuals_peak` | The most distinct residuals that the live attempts of one property held after one clock event (ASSERTION_COVERAGE_SPEC, "Sequences and properties"), the largest over the properties. Independent of the execution tier. | P5 |

- `vm.instrs` changes when the way tier 1's bytecode is made changes. A change that lowers it is welcome; a change that raises it states the reason in its commit (4.3).
- Only counts that do not depend on the tier (`sched.*`, `proc.*`, `slot.*`, `nba.*`, `wait.*`, `sim.*`, `assertion.*`) may be compared across tiers. `vm.instrs` and `island.*` are counts of one tier.

Fused execution preserves tier-neutral logical counters and PerfCount.
`island.member_evals`, `slot.writes`, `slot.changes`, `nba.scheduled`,
`wait.subscriptions`, `proc.wakeups` and `sched.events.*` count the same
logical events when dispatch, wait re-arm or queue operations are
fused. Accumulation must flush its completed prefix before termination,
verification, observer calls and fallback. Put physical generated-call,
heap and NBA queue run counts in the separate opt-in `--report-fusion`
report. Measure logical counting overhead in separate runs.

## 4. PerfCount (regression test by counts)

### 4.1 The form set in P0

- `tests/perf_counts/expected.json` holds, for each test file, the expected values of the counters. `tools/perfcount_check.py` runs `kirimasim --stats=json parse <file>` and compares (CTest label `PerfCount`).
- What fails: an **increase of 10% or more** over the expected value (any increase from an expected 0), a counter in the expected values that is missing, a counter not in the expected values.
- A decrease does not fail. When a value decreases, the expected value is lowered and fixed in a separate change.

### 4.2 What changes in P1 (M4 to M6)

- **Measuring runs:** a test whose `:type:` contains `simulation` is run (`kirimasim --stats=json <file>`) instead of `parse`, and its counts compared. The JSON is read from the last line of standard output.
- **Tests covered:** the required tests (TEST_SUITE.md) that can run, and the small designs for benchmarks (5.2). Not the whole test suite (every new runnable test would need a change of expected values, and CI would grow heavy).
- **String items:** `sim.end_reason` is compared for exact equality. A difference fails.
- **Exit code (added 2026-10-18, approved):** the exit code of the run is compared too: that of `:expected_exit:` (0 when absent) for a `simulation` test, and for a test that is only parsed 0, or 2 with `:should_fail_because:`. A test whose header cannot be read as written (TEST_SUITE.md, "What is judged now") fails.
- **Threshold:** stays at 10%, with no exceptions per counter (draft). If an exception is needed, it is proposed to a human as an amendment to this document.
- Tests that cannot run because of unsupported constructs (exit code 2 and `error: unsupported:`) are not registered in the expected values.

### 4.3 How expected values change

- Registering new tests and new counters may be in the same PR as the implementation (a human reviews the grounds).
- A change that raises, removes or loosens an existing expected value goes in a PR separate from the implementation, and says why the count grew and why it is accepted (`tools/check_expected_change.py` checks this).
- When a count decreases, the expected value is lowered in a separate PR. The procedure is in `tests/perf_counts/README.md`.

## 5. Wall-clock benchmarks

### 5.1 Nightly measurement (from M6 of P1)

Implemented on 2026-10-20: the `bench` job of the nightly workflow times the release build of kirimasim, runs `tools/bench.py`, and compares with `tools/bench_report.py`, which also writes the night's record. It measures on Linux only; whether to measure on macOS too is not decided yet.

- A scheduled GitHub Actions workflow measures once every night on a Linux (x86-64) runner. Whether it also measures on GitHub's macOS runner, which this public repository can use (checked 2026-10-18), is not decided yet (5.1); until then macOS values are measured on the developer's Mac and attached to reports.
- What is measured: the wall-clock run time of each benchmark, the peak RSS, and the build time of kirimasim itself (release). The peak RSS is taken for each run of a program, with no new tool (changed 2026-10-25, approved): on Linux, `tools/bench.py` reads `VmHWM` in `/proc/<pid>/status` of the program every 10 ms, and on macOS it takes `ru_maxrss` from `wait4` of that program. A peak just before the program exits can come after the last sample, so the Linux value is the highest seen, not a guaranteed peak. `getrusage(RUSAGE_CHILDREN)`, the method before, is not used: on Linux it also counts the Python process the program was started from (about 19 MiB), so a smaller program could not be measured. Linux RSS values taken by `getrusage`, among them the nightly records up to 2026-10-24, are not comparable with the newer ones ([measurement record](../BENCHMARKS.md#development-versions-on-linux-wsl2-2026-10-25)).
- Each benchmark runs 5 times and the median is used. The results are kept as JSON among the workflow's artifacts.
- **When to report (draft):** taking the median of the last 7 nightly results as the baseline, a warning is put in the workflow's summary when wall-clock time or the peak RSS worsens by 15% or more, or the build time by 25% or more. It does not pass or fail anything (the workflow does not fail). Shared runners swing widely, so the width of the swings is checked with the values during P1, and the thresholds reviewed.

### 5.2 Benchmark designs

- P1: small synthetic designs kept in the repository (`bench/`; written by us, as category A). At least these four:
  - A combinational circuit with much 4-state arithmetic and comparison (a chain of `always_comb`)
  - Shift registers and counters with many NBAs (`always_ff`)
  - Many small processes, with waits for events and for time (`initial` with `#` and `@`)
  - fork and join, named events
  - Since 2026-10-25 (approved), seven more, each for a mechanism the four do not stress: wide arithmetic (256-bit addition, 128-bit multiplication, shifts and comparison; `wide_arith`), a 1024-word memory read and written at a changing address every clock (`mem_rw`), tasks with `inout` and `output` arguments and a recursive function (`func_call`), string formatting and methods (`$sformatf`, `substr`, concatenation; `string_fmt`), a queue and a dynamic array changed in a loop (`dyn_queue`), gates and combinational UDPs (`gate_udp`), and `casez` decoding into packed structures (`casez_struct`)
- P3 and later: Ibex (CoreMark), CVA6, OpenTitan IPs, UVM AVIPs, and small synthetic tests with races and combinational loops. Third-party designs are not bundled; scripts that fetch them refer to them (category C of the design specification).

### 5.3 What is recorded

- Recorded: the CPU model, the number of cores, the amount of memory, the OS, the compiler version, kirimasim's commit and options, the versions and options of the simulators compared against, and the load average before measuring.
- Nothing that identifies the machine (host name, serial number, user name, home directory path) is recorded (CLAUDE.md).
- The median of 5 runs is used each time. Comparisons are split into three conditions: total time without a cache, rebuild time with a cache, and run time alone (the cache is P3).

For P4 and later comparisons record CPU, OS, compilers, effective host
and generated flags, simulator versions and revisions, input hashes,
CRC and cycle counts, and load before and after. Alternate the condition
order and take at least five warm measurements per condition.
Short workloads may use `median(T(N)) - median(T(1))`. Remeasure
the fixed 25 on a quiet host for the new baseline. Keep the
high-load 0.3.0 result as a historical measurement.

Keep concurrent CI and other benchmarks off the measurement host for
official timings. If 1-minute load exceeds 50% of logical CPUs at the
start or end of a sample series, label it exploratory and repeat.
Add a pinned Verilator column for comparable daily workloads and mark
unsupported and 4-state-dependent cases separately. Start scheduled
Linux x86-64 profiling and instructions-per-cycle reporting once
replay and tools are approved. Keep those counts distinct from runtime
and PerfCount.

## 6. Not confirmed, to be written later

- The definition of the "simulation tags" of sv-tests (put forward as an amendment to TEST_SUITE.md before M6).
- Reviewing the reporting conditions of 5.1 (after seeing the width of the swings during P1).

### P12 coverage measurements

For the same tier, inputs, options and seed, record wall time, peak RSS,
number of points and output bytes with and without code coverage. Keep
functional coverage identical. Verify design output before reporting
timing. Use section 5 for timed series. At M2 include Ibex/CoreMark and
the CVA6 synthesis view. A human decides any budget separately.

### P12 M3 toggle cost

Before declaring M3 complete, use the P12 measurements above with toggles
off and on for Ibex/CoreMark and the CVA6 synthesis view. Record state
mode, selected scopes, measured bits, unmeasured declarations by reason,
time slots and generated or fallback activity. Report functional output
and count checks separately from timings. No new performance gate is set.

### P12 M4 expression cost

Before the kind is declared complete, use the P12 measurements with
`line,branch` against `line,branch,expression`, and with `expression`
alone against off, for Ibex/CoreMark and the CVA6 synthesis view in both
state modes. Measure a fresh baseline at the same revision. Record
points and unmeasured rows by reason, output bytes, expression
evaluations, generated calls, VM entries, fused members and fallbacks.
Track the ratio of medians with and without expressions for each CPU and
state mode, together with the generated calls with and without. No new
performance gate is set; a human decides any budget.

### P12 M5 FSM cost

Before the kind is declared complete, use the P12 measurements with
`line,branch` against `line,branch,fsm`, and with `fsm` alone against
off, for Ibex/CoreMark and the CVA6 synthesis view in both state modes,
at one revision. Record recognized registers, states, arcs, unmeasured
rows by reason, completed time slots, changed samples, output bytes,
generated calls, VM entries and fallbacks. No new performance gate is
set; a human decides any budget.
