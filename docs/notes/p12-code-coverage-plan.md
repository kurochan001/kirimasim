# P12 plan: code coverage of the design

[日本語](p12-code-coverage-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-30. Base `4f29ce63`. The plan (item 1) was approved on 2026-12-13. Milestone specifications require separate approval. The maintainer chose P12's place in the order on 2026-11-30 ("Order and dependencies"). Written at the maintainer's request of 2026-11-30, which asks for code coverage in a phase from P4 on, and for functional coverage. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this plan needs" and are made only after a person approves them. On 2026-12-14 the maintainer decided that line, branch and toggle coverage are released after P7.

**Release update (2026-12-16).** [0.6.2](../../CHANGELOG.md) shipped all three kinds earlier than the December 14 schedule. The [P7 measurements](../BENCHMARKS.md#p7-g6) cover M1–M3. M4 and M5 still follow P7.

**Development update (2026-12-21).** On `main`, [`--code-coverage=expression` and `--code-coverage=fsm`](../USER_MANUAL.md#code-coverage) count logical terms (M4) and recognized FSM states and transitions (M5). Use `--coverage-root` for relative source paths. [Cost measurements](../spec/PERFORMANCE.md#p12-m4-expression-cost) on a quiet machine are still due for Ibex/CoreMark and CVA6 in both state modes.

## Purpose

Code coverage shows which parts of a design a set of simulations ran: its statements, the branches of its decisions, the terms of its conditions, the bits that changed, and the states and transitions of its state machines. It is measured on the RTL as it is written. Functional coverage shows something else, which conditions of the specification the tests reached, and a verification uses both.

kirimasim measures and writes a file. Collecting the files of many runs, merging them, applying exclusions, comparing them with goals and writing reports is the work of the sister project [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress). Its [plan](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/PLAN.md) lists what it would read from a code coverage in kirimasim ("What this tool asks of a code coverage in kirimasim", read at `ef9ee79`). This plan starts from that list, as the [P10 plan](p10-regression-outputs-plan.md) took its needs from the same document.

## The two kinds of coverage and their phases

| Kind | What is counted | Phase | State |
| --- | --- | --- | --- |
| Functional coverage | Covergroups with their coverpoints, crosses and bins (IEEE 1800-2023 clause 19), and the `cover` statements of assertions (clause 16) | P5.5; `cover` of concurrent assertions needs P5.4. P5.5 wrote them to the coverage file in 0.5.0, before M2a, which is P10 M2b | Implemented by P5.5 (corrected on 2026-12-14, [P12 M4 proposal](p12-m4-proposal.md#corrected-p10-m2b)). Immediate `cover` statements have no rows |
| Code coverage | Lines and branches, toggles, expressions, and FSM states and transitions of the design | P12, this plan | M1–M3 shipped in 0.6.2. M4 and M5 shipped in 0.7.1 |

P5.5 is named "Coverage" in the [table of P5 milestones](p4-performance-proposal.md), and its evidence is bins, crossing, sampling and reporting, so it is functional coverage. This note does not change what P5.5 checks. It splits P10 M2 into M2a, the file written with P12 M1, and M2b, the functional kinds written with P5.5, as the [P10 plan](p10-regression-outputs-plan.md) now says.

## What exists

- Every SIR instruction carries a source position: file number, line and column (SIR_SPEC 1).
- `front` already marks decisions in SIR: `cond.x` follows the condition of an `if` or a `?:` and the expression of a `case`. The short-circuit operators `&&`, `||` and `->` and the operator `?:` are branches between basic blocks, so a branch of SIR is not always a branch of the source (SIR_SPEC 5.2).
- The event counters are counters of the kind that coverage needs: their table belongs to the Context, and their values are the same on every OS, compiler and kind of build (PERFORMANCE 3.1).
- By default the waveform writer compares values at the end of each time slot and writes those that differ from the value last written (WAVEFORM 4; UNSPECIFIED_BEHAVIOR D3).
- The result file has a place for coverage files, `files.coverage` of `kirimasim.result/1` (CLI.md 2.8), and SCHEDULER_SPEC 16.2 already says that a run ended by SIGINT writes out coverage before it ends.
- slang at the pinned commit `8970e0b1` lists the system functions of the standard: `$coverage_control`, `$coverage_get_max`, `$coverage_get`, `$coverage_merge` and `$coverage_save` for code coverage, and `$get_coverage`, `$set_coverage_db_name` and `$load_coverage_db` for functional coverage (its `scripts/systemnames.txt`). kirimasim's `src/` names none of them.
- Immediate `cover` statements run (P1_SUPPORT, the row "Assertions"). No coverage file is written yet.

## Decisions

1. **A phase of its own.** Code coverage is P12, with one milestone for each kind. P4's exit criteria are approved and do not change. P5 holds the testbench features, and code coverage needs none of UVM, DPI-C, randomization or assertions.
2. **Meaning is decided in one place.** `front` decides the points when it makes SIR, and SIR carries them as a table that says where each is counted. The kernel holds the counts in the Context. `vm` and `codegen` only carry out the counting that SIR states. What counts as a rise or a fall of a bit, with x and z, is defined in `valsem`. This follows "Decide meaning in one place" in `CLAUDE.md`.
3. **Points are named in the terms of the source.** A point comes from slang's syntax tree and semantic model: a statement, a branch of an `if` or a `case`, a term of a condition, a bit of a declared net or variable. It never comes from the text of the source, and never from the shape SIR has after lowering.
4. **The container does not change the rule.** The same statement gets the same points in an `initial` or `always` procedure, a function, a task, a fork branch, an interface or a generate block. An option chooses which scopes are measured; the kind of container does not.
5. **Counts, for each instance.** A point has a count, not a flag, and each instance has its own counts. Every point is in the file, also with a count of 0, so that the denominator comes from kirimasim. What a kind does not measure in a design is listed as not measured, with the reason.
6. **Stable names.** A point is named by its kind, the hierarchical name of its instance as [P8](p8-design-introspection-plan.md) gives it, its source position, and a number within that position. The same design gives the same names in every run, on every OS and on every tier. Merging and exclusions go by this name.
7. **The same counts on every tier for a given schedule.** Hold the input, island setting, other run conditions and seed fixed. Changing only the execution tier must give the same coverage file. Enabling and disabling islands selects two different schedules.
8. **Off unless asked for.** An option names the kinds. Without it SIR has no points, and the output, the event counters and the speed of a run stay as they are today. A model built with coverage is a different model from one built without.
9. **One file with functional coverage.** Code coverage and functional coverage are written to one coverage file, P10 M2's, under one schema: P5.5 defined it with the functional kinds (P10 M2b, in 0.5.0), and M2a added the code kinds without raising its number (corrected on 2026-12-14: the plan had the reverse order). When files are merged, the counts of the same point are added, and files of different designs are not merged.
10. **No goals and no exclusions in the simulator.** kirimasim reports every point. Goals and exclusions belong to a verification plan, and the simulator holds no knowledge of one (`CLAUDE.md`, "Do not put knowledge of the test suite in the simulator"). kirimasim reads no coverage pragmas from comments.
11. **kirimasim's own definitions.** The definition of each metric is written in kirimasim's specification, and the file names the version of the definitions. The standard has a clause on code coverage with system functions and VPI access; what it fixes about the metrics themselves was not checked for this note (see "Not confirmed"). Where the standard fixes nothing, a definition is a rule of the specification. Ideas come only from the sources that `CLAUDE.md` allows, and kirimasim's numbers are not compared with those of another simulator.

![front puts a table of points in SIR, the tiers only count, the Context holds the counts, one coverage file also takes functional coverage, and kirimasim-regress merges and reports.](../diagrams/p12-coverage-flow.svg)

## The kinds (drafts)

The exact rule of each kind is written in the proposal of its milestone and approved there. The table is the starting point. The names of the kinds are drafts that follow the words of kirimasim-regress's plan.

| Kind | Point | Count | Open for the proposal |
| --- | --- | --- | --- |
| `line` | A statement, named by its source position. A line of the source is shown from the statements on it | The times the statement ran | Several statements on one line; statements that come from a macro or an included file; continuous assignments; declarations with initializers |
| `branch` | Each way out of an `if`, of a `case` with its default (written or implied), and of a `?:` | The times that way was taken | A condition that is x or z takes the false way by the rule of the language: whether those times are counted apart; `unique`, `priority` and `case inside`; loops |
| `toggle` | Each bit of a declared net or variable in the measured scopes, in two directions | Rises from 0 to 1 and falls from 1 to 0 | Changes to and from x and z; ports and internal signals; unpacked arrays and memories; reals, strings and class handles are not measured |
| `expression` | Each term of a condition, or of a right-hand side with logical operators | The times the term decided the result, by a rule that the proposal fixes | The rule itself, which is not MC/DC unless the proposal says so; wide operands |
| `fsm` | A recognized state register: its states and its transitions | The times a state was entered and a transition was taken | The rule that recognizes a state register, and how a register outside the rule is reported |

**Toggles compare values at the end of a time slot (draft).** A bit's value at the end of a time slot is compared with its value at the end of the time slot before, as the waveform writer does by default. A change in the middle of a time slot that is gone at its end is not a toggle. The count then does not depend on the order of evaluation inside a time slot, which fused evaluation may change.

## Counts that do not depend on the tier

In the [M2 measurements](../measurements/2026-12-13/p12-m2/summary.md), the VM, generated code and fused execution agreed with islands enabled. Islands group wake-ups and evaluate members in level order. Scheduling processes individually can change which statements or branches run while signals settle.

- **Count actual visits.** Compare against the VM with the same island setting. Preserve evaluation order when adding probes. When changing the setting, also investigate and explain differences including points reached only on one schedule, as required by the [test specification](../spec/TEST_SUITE.md#p12-m2-tier-comparisons).
- **Counts that are always equal.** Statements that always run together need one counter: a straight sequence with no wait, no branch and no call that may fail to return. `front` states this in the table, and the file still gives each point its count. A wait, a call of a task that may wait, a `disable`, a `$finish` and a run-time error can each end a sequence early, so each starts a new counter.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | Lines and branches on tier 1: the table of points in SIR, the counts in the Context, the option that turns the kinds on, the code kinds in the coverage file (written with P10 M2a), and the merge rule for them | A generated matrix passes with counts derived by hand from fixed stimulus (construct × container × how a sequence ends × instances); every point is in the file, also with 0; with coverage on, `--tier=native` and `--enable-pass=islands` are refused with exit code 2; with coverage off, `--dump-sir`, the design's output and the PerfCount values are unchanged; merging the files of two runs gives the sums of their counts |
| M2 | The same counts on tier 1 with islands, on tier 2 and in fused regions | The files of all tiers are equal for each island setting on the matrix, the fixed 25, Ibex and the CVA6 synthesis view. No unexplained count difference remains between settings. `--tier-check`, or a check of its kind, covers the counts; time and memory with coverage on and off are recorded for Ibex/CoreMark and the CVA6 synthesis view |
| M3 | Toggles | The cost is measured on Ibex and the CVA6 synthesis view before the kind is promised; a matrix passes (kind of signal × width × x and z × port or internal signal × state mode); a signal that a fused island keeps without storage of its own is counted or listed as not measured, never dropped without a word |
| M4 | Expressions | The rule is approved (2026-12-14, [proposal](p12-m4-proposal.md): logical operators, six arms per term, points in continuous assignments too); [K1](p12-k1-proposal.md), the source names of the coverage file, lands before its code; a matrix over operators, widths of operands, and x and z passes on every tier |
| M5 | FSM states and transitions | The recognition rule is approved (2026-12-14, [proposal](p12-m5-proposal.md): rule R over enumerated and `case`-selected registers, the arcs the next-state logic names, counted at the end of each time slot, no pragmas); a matrix of the coding styles that the rule names passes, and a register outside the rule is reported as not recognized |
| M6 | Access during a run: the system functions and the VPI access of the standard's clause on code coverage | Decided by a proposal of its own; this plan does not promise it |

**Current behavior (M2).** `--code-coverage=line,branch --coverage=counts.json` works with the VM, native execution and `--tier-check`. The ordinary island and fallback rules apply. Compare counts with the same island setting because the schedule can change which branches run during settlement. [CLI 2.10](../spec/CLI.md#210-code-coverage-p12-m1m5-p10-m2a) · [Verification](../measurements/2026-12-13/p12-m2/summary.md)

Lines and branches come first: they give the most for the least work. Toggles come next, and expressions and FSMs last. This is the order that kirimasim-regress asks for.

### Planned checks with UNR and four-state replay

The simulator records points and counts on the original DUT. [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr/blob/main/docs/development-priorities.ja.md) replays a witness on that DUT to check the first hit of the intended point. Formal tools and exclusions remain outside the simulator. Start with M1–M3 output. K1 still precedes M4, and M4 and M5 follow P7.

- Distinguish statements on one line, separate instances and opposite toggle directions. Match source name, position, hierarchy, kind, `ordinal`, `arm` and measurement definition version. Keep unmeasured points separate from zero counts.
- On the [U4 example](https://github.com/kurochan001/kirimasim-unr/blob/main/docs/example-u4/README.md), compare M4 counts for skipped, false, masked and unknown terms. For M5 compare settled states and direct transitions separately at the end of each time slot. Record differences between each counter and the count derived from the waveform. A named cover hit alone cannot validate a dedicated counter.

## Order and dependencies

The maintainer chose this order on 2026-11-30.

```text
P4 exit (pillars 1 to 3), P8 M1 (hierarchical names) ──► P12 M1 + P10 M2a (the file, with the code kinds)
P12 M1 ──► P12 M2 (the same counts on every tier) ──► M3 (toggles) ──► M4 (expressions) ──► M5 (FSM)
P4 pillar 2 (observation), P8 preparation 4a (name table) ──► P12 M3
P5.5 functional coverage ──► P10 M2b (the functional kinds, in the same file)
P8 M1b, P10 M3 (fingerprint) ──► refusing to merge the files of different designs
P12 M1 to M3 ──► P7's coverage cost on UVM (M4 and M5 after P7)
```

1. **M1 after P4's exit and P8 M1.** The first part of P10 M2, M2a, is written with it: the file, its merge rule and the code kinds, with room kept in the schema for the functional kinds. The names of points use P8 M1's hierarchical names.
2. **M2 right after M1.** The fused regions of P4's pillar 3 exist by then.
3. **M3 to M5 beside P5,** in that order. M3 before P7's exit; M4 and M5 after P7 (amended 2026-12-15, [P7 exit](p7-exit-proposal.md)). P7 measures the cost of the kinds that exist at its exit on the UVM environments.
4. **One at a time.** The approved rule that one side milestone of P8 to P11 is in work at a time extends to P12. The order of P8 M1, P8 M1b, P8 M3 and P9 does not change; P12's milestones take their places by the points above.

Why this order:

- **Not during P4.** P10 M1 and P8 M1 could start beside P4 because neither touches the kernel's hot path ([review, section 2](p4-onward-review-2026-11-29.md#order)). P12 puts counting into `vm`, `codegen` and the fused regions, the code that P4's speed work changes. P4's exit also fixes the observation record of pillar 2 and the fused regions of pillar 3, which M2 and M3 rely on.
- **Not after P5.5.** M1 needs only the file from P5. Waiting for P5.5, the fifth of P5's six milestones, would make code coverage of RTL wait for UVM, DPI-C, randomization and concurrent SVA, which it does not use.
- **The risk.** The file is fixed before covergroups run, so bins and crosses may need fields that M2a did not foresee. Under P10's rules a schema number only gains fields, so M2a is written so that M2b only adds; a change that cannot be an addition raises the number.

## Preparation in other phases

Nothing below is part of a phase until that phase's own proposal is approved.

- **P4.** P4's exit criteria are measured with coverage off and do not change. Pillar 2 has `analysis` record which intermediate signals are observed, and when (CODEGEN_SPEC, "Mixed VM/native execution foundations"); that record is written so that toggle coverage can be one more observer. If M2 chooses the first way above, "counted" becomes one more recorded reason for the conventional path.
- **P5.** P5.5 and P10 M2b add the functional kinds to the file of M2a without raising its schema number, and use its points with a kind, a stable name and a count for each instance, its list of what is not measured, and its merging by adding counts. `cover` of concurrent assertions (P5.4) belongs to functional coverage. P12 M3 to M5 run beside P5.
- **P6.** In parallel execution the counts do not depend on the number of threads. A model embedded with `lib-create` can write the same file.
- **P7.** The cost of each kind, on and off, is measured on the UVM environments with the scopes of the design selected. P7 measures the kinds that exist at its exit, lines, branches and toggles; M4 and M5 follow P7 and measure their own cost (PERFORMANCE, P12 M4 and M5).
- **P8.** The instance names and the fingerprint are P8's (M1, M1b), so that a tool reads the hierarchy and the coverage with one set of names.
- **P9.** Reading counts during a pause is a later command of the control protocol and not part of P12.
- **P10.** M2 is split in two: M2a, the file with the code kinds, is written with P12 M1, and M2b, the functional kinds, with P5.5. The result file already names the coverage files.
- **P11.** The counts belong to the Context, so a checkpoint saves them and a branch goes on from them. Whether they enter the state digest is P11's decision; this plan proposes that they do not, as they are not state of the design.

## Rules that hold for P12

- The table of points belongs to the design and the counts to the Context. There is no global state (`CLAUDE.md`).
- During a run a point is found by its number. Names are only in the table that the file is written from.
- The options are listed in CLI.md. No environment variable and no hidden knob turns coverage on or changes it.
- The file holds no name of a test and no verdict. Paths appear as they were given on the command line, source names relative to the coverage root ([K1](p12-k1-proposal.md), approved 2026-12-14), and kirimasim adds no host name and no user name (the rules of the [P10 plan](p10-regression-outputs-plan.md)).
- Counting never changes what the design prints, the waveforms, the exit code or the order of events.
- The limits on the cost of coverage are a performance budget, which a person sets (AI_POLICY, "What humans hold").

## Test design

- A generator makes the matrix of each kind, by TEST_SUITE's rules for generators and with mutants. Its axes are the construct, the container, how a sequence ends (a wait, `disable`, `return`, `break`, `$finish`), the instances (one, many, an instance array, different parameter values), the tier and the state mode.
- Expected counts are derived from the fixed stimulus by the rule of the specification. They are not taken from another simulator.
- The merge property is checked on the matrix: the merged file of two runs holds the sums of their counts.
- With coverage off, `--dump-sir`, the design's output and the PerfCount values are those of today.
- Tests are named by the kind and the mechanism.

## Out of scope

- Goals, exclusions, merging the files of many runs, and reports. These are kirimasim-regress's.
- Comparing kirimasim's numbers with those of another simulator.
- The coverage of kirimasim's own C++ source by its tests, which is a measurement of development and not this feature.
- Code in classes and packages, which has no instance. M1's proposal decides whether it is counted for each declaration; until then it is listed as not measured.
- Other file formats. Whether kirimasim also writes a format that existing viewers read is not decided, and the terms of such formats were not checked.

## Not confirmed

- ~~The number of the standard's clause on code coverage.~~ Answered on 2026-12-14 by the [P12 M4 proposal](p12-m4-proposal.md#1-the-rule-what-the-standard-fixes-and-the-choices), section 1: clause 40 of IEEE 1800-2023, which defines statement, toggle, FSM and assertion coverage and no expression or branch kind.
- What that clause fixes about the metrics themselves.
- What kirimasim reports today for a call of `$coverage_control` or of the other system functions listed under "What exists". No build was made in the session that wrote this note.
- Every cost. No measurement was made; each statement about cost above is to be measured in the milestone it belongs to.
- Later changes of kirimasim-regress's plan, which was read at `ef9ee79` (2026-11-30).

## Approvals this plan needs

1. This plan and the P12 row of the README's phase table. P12's place was chosen by the maintainer on 2026-11-30 ("Order and dependencies").
2. The coverage model and the JSON format for the code kinds, in ASSERTION_COVERAGE_SPEC or in a specification of their own (M1, with P10 M2a).
3. The table of points in SIR and how counting is stated, in SIR_SPEC (M1). SIR v1 was fixed in P2, so this is an amendment of it.
4. The option that turns coverage on and names the kinds, the option that chooses the scopes, and the name of the file, in CLI.md (M1).
5. The runtime service through which generated code counts, in RUNTIME_ABI; counting in generated and fused regions, and what coverage adds to the identity of the native model, in CODEGEN_SPEC (M2).
6. The rule for a rise and a fall with x and z, in VALUE_SEMANTICS, with its reference implementation in `valsem` (M3).
7. The rule for expressions (M4) and the rule that recognizes FSMs (M5), each in its own proposal.
8. The matrices in TEST_SUITE, and the numbers that PERFORMANCE tracks with coverage on.
