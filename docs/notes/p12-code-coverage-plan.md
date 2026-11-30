# P12 plan: code coverage of the design

[日本語](p12-code-coverage-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-30. Base `4f29ce63`. Status: proposed, not yet approved. Written at the maintainer's request of 2026-11-30, which asks for code coverage in a phase from P4 on, and for functional coverage. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this plan needs" and are made only after a person approves them.

## Purpose

Code coverage shows which parts of a design a set of simulations ran: its statements, the branches of its decisions, the terms of its conditions, the bits that changed, and the states and transitions of its state machines. It is measured on the RTL as it is written. Functional coverage shows something else, which conditions of the specification the tests reached, and a verification uses both.

kirimasim measures and writes a file. Collecting the files of many runs, merging them, applying exclusions, comparing them with goals and writing reports is the work of the sister project [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress). Its [plan](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/PLAN.md) lists what it would read from a code coverage in kirimasim ("What this tool asks of a code coverage in kirimasim", read at `ef9ee79`). This plan starts from that list, as the [P10 plan](p10-regression-outputs-plan.md) took its needs from the same document.

## The two kinds of coverage and their phases

| Kind | What is counted | Phase | State |
| --- | --- | --- | --- |
| Functional coverage | Covergroups with their coverpoints, crosses and bins (IEEE 1800-2023 clause 19), and the `cover` statements of assertions (clause 16) | P5.5; `cover` of concurrent assertions needs P5.4. The file and its merge rule are P10 M2 | In the roadmap. Not implemented: the README lists covergroups as open, and the two coverage sections of ASSERTION_COVERAGE_SPEC are not written |
| Code coverage | Lines and branches, toggles, expressions, and FSM states and transitions of the design | P12, this plan | Proposed. Before this note it was in no phase |

P5.5 is named "Coverage" in the [table of P5 milestones](p4-performance-proposal.md), and its evidence is bins, crossing, sampling and reporting, so it is functional coverage. This note does not change P5.5 or P10 M2. It adds one request to them, under "Preparation in other phases".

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
7. **The same counts on every tier.** For the same input, options and seed, tier 1, tier 1 with islands and tier 2 give the same file, apart from the fields that P10's rules set aside. See "Counts that do not depend on the tier".
8. **Off unless asked for.** An option names the kinds. Without it SIR has no points, and the output, the event counters and the speed of a run stay as they are today. A model built with coverage is a different model from one built without.
9. **One file with functional coverage.** Code coverage is written to the coverage file of P10 M2, as further kinds under the same schema. When files are merged, the counts of the same point are added, and files of different designs are not merged.
10. **No goals and no exclusions in the simulator.** kirimasim reports every point. Goals and exclusions belong to a verification plan, and the simulator holds no knowledge of one (`CLAUDE.md`, "Do not put knowledge of the test suite in the simulator"). kirimasim reads no coverage pragmas from comments.
11. **kirimasim's own definitions.** The definition of each metric is written in kirimasim's specification, and the file names the version of the definitions. The standard has a clause on code coverage with system functions and VPI access; what it fixes about the metrics themselves was not checked for this note (see "Not confirmed"). Where the standard fixes nothing, a definition is a rule of the specification. Ideas come only from the sources that `CLAUDE.md` allows, and kirimasim's numbers are not compared with those of another simulator.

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

The coverage file must be the same on every tier, as the result file is (CLI.md 2.8). Two things make that harder for counts than for values.

- **Combinational bodies.** How often a continuous assignment or an `always_comb` body is evaluated within a time slot can differ between tier 1, tier 1 with islands and a fused region, while the values at the end are the same. A count of executions would then depend on the tier. M2's proposal chooses among three ways, with measurements:
  1. counting makes a body observed, so that it takes the conventional path of P4's pillar 2;
  2. the fused path gives the counts of tier 1, in the way acceptance case 3a compares its member traces with the VM;
  3. the count of a combinational body is defined for each time slot, for example as the number of time slots in which the point was reached, which every tier can give.
- **Counts that are always equal.** Statements that always run together need one counter: a straight sequence with no wait, no branch and no call that may fail to return. `front` states this in the table, and the file still gives each point its count. A wait, a call of a task that may wait, a `disable`, a `$finish` and a run-time error can each end a sequence early, so each starts a new counter.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | Lines and branches on tier 1: the table of points in SIR, the counts in the Context, the option that turns the kinds on, the code kinds in the coverage file, and the merge rule for them | A generated matrix passes with counts derived by hand from fixed stimulus (construct × container × how a sequence ends × instances); every point is in the file, also with 0; with coverage off, `--dump-sir`, the design's output and the PerfCount values are unchanged; merging the files of two runs gives the sums of their counts |
| M2 | The same counts on tier 1 with islands, on tier 2 and in fused regions | The files of all tiers are equal on the matrix, the fixed 25, Ibex and the CVA6 synthesis view; `--tier-check`, or a check of its kind, covers the counts; time and memory with coverage on and off are recorded for Ibex/CoreMark and the CVA6 synthesis view |
| M3 | Toggles | The cost is measured on Ibex and the CVA6 synthesis view before the kind is promised; a matrix passes (kind of signal × width × x and z × port or internal signal × state mode); a signal that a fused island keeps without storage of its own is counted or listed as not measured, never dropped without a word |
| M4 | Expressions | The rule is approved; a matrix over operators, widths of operands, and x and z passes on every tier |
| M5 | FSM states and transitions | The recognition rule is approved; a matrix of the coding styles that the rule names passes, and a register outside the rule is reported as not recognized |
| M6 | Access during a run: the system functions and the VPI access of the standard's clause on code coverage | Decided by a proposal of its own; this plan does not promise it |

Lines and branches come first: they give the most for the least work. Toggles come next, and expressions and FSMs last. This is the order that kirimasim-regress asks for.

## Order and dependencies

```text
P5.5 functional coverage ──► P10 M2 (file and merge rule) ──► P12 M1 (lines and branches, tier 1)
P4 pillar 3 (fused regions) ──► P12 M2 (the same counts on every tier)
P4 pillar 2 (observation), P8 preparation 4a (name table) ──► P12 M3 (toggles)
P8 M1 (hierarchical names) ──► the names of points
P8 M1b, P10 M3 (fingerprint) ──► refusing to merge the files of different designs
P12 M1 ──► M4 (expressions) ──► M5 (FSM)
```

- **Default place.** P12 comes after P5.5 and P10 M2, whose file it shares. The approved order of the side milestones stays as it is (P8 M1, P8 M1b, P8 M3, then P9), and one side milestone is in work at a time. Where P12's milestones join that order is decided when this plan is approved.
- **An earlier start is possible.** M1 needs nothing from P4 or P5 except the file. If code coverage of RTL is wanted before P5.5, P10 M2's format is written together with M1, with the functional kinds reserved in the schema. The maintainer chooses (approval 1).
- M2 needs the fused regions of P4's pillar 3, and M3 needs the observation path of pillar 2.

## Preparation in other phases

Nothing below is part of a phase until that phase's own proposal is approved.

- **P4.** P4's exit criteria are measured with coverage off and do not change. Pillar 2 has `analysis` record which intermediate signals are observed, and when (CODEGEN_SPEC, "Mixed VM/native execution foundations"); that record is written so that toggle coverage can be one more observer. If M2 chooses the first way above, "counted" becomes one more recorded reason for the conventional path.
- **P5.** P5.5 and P10 M2 write the coverage model and the file so that the code kinds can be added under the same schema number: a point with a kind, a stable name and a count for each instance, a list of what is not measured, and merging by adding counts. `cover` of concurrent assertions (P5.4) belongs to functional coverage.
- **P6.** In parallel execution the counts do not depend on the number of threads. A model embedded with `lib-create` can write the same file.
- **P7.** The cost of each kind, on and off, is measured on the UVM environments with the scopes of the design selected.
- **P8.** The instance names and the fingerprint are P8's (M1, M1b), so that a tool reads the hierarchy and the coverage with one set of names.
- **P9.** Reading counts during a pause is a later command of the control protocol and not part of P12.
- **P10.** M2's schema holds both kinds of coverage. The result file already names the coverage files.
- **P11.** The counts belong to the Context, so a checkpoint saves them and a branch goes on from them. Whether they enter the state digest is P11's decision; this plan proposes that they do not, as they are not state of the design.

## Rules that hold for P12

- The table of points belongs to the design and the counts to the Context. There is no global state (`CLAUDE.md`).
- During a run a point is found by its number. Names are only in the table that the file is written from.
- The options are listed in CLI.md. No environment variable and no hidden knob turns coverage on or changes it.
- The file holds no name of a test and no verdict. Paths appear as they were given on the command line, and kirimasim adds no host name and no user name (the rules of the [P10 plan](p10-regression-outputs-plan.md)).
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

- The number of the standard's clause on code coverage and its subclauses. This note takes it to be clause 40 of IEEE 1800-2023 and did not check that against the text. Check the table of contents before a specification cites it.
- What that clause fixes about the metrics themselves.
- What kirimasim reports today for a call of `$coverage_control` or of the other system functions listed under "What exists". No build was made in the session that wrote this note.
- Every cost. No measurement was made; each statement about cost above is to be measured in the milestone it belongs to.
- Later changes of kirimasim-regress's plan, which was read at `ef9ee79` (2026-11-30).

## Approvals this plan needs

1. This plan, the P12 row of the README's phase table, and P12's place: after P5.5 and P10 M2, or M1 earlier together with P10 M2's format.
2. The coverage model and the JSON format for the code kinds, in ASSERTION_COVERAGE_SPEC or in a specification of their own (M1, with P10 M2).
3. The table of points in SIR and how counting is stated, in SIR_SPEC (M1). SIR v1 was fixed in P2, so this is an amendment of it.
4. The option that turns coverage on and names the kinds, the option that chooses the scopes, and the name of the file, in CLI.md (M1).
5. The runtime service through which generated code counts, in RUNTIME_ABI; counting in generated and fused regions, and what coverage adds to the identity of the native model, in CODEGEN_SPEC (M2).
6. The rule for a rise and a fall with x and z, in VALUE_SEMANTICS, with its reference implementation in `valsem` (M3).
7. The rule for expressions (M4) and the rule that recognizes FSMs (M5), each in its own proposal.
8. The matrices in TEST_SUITE, and the numbers that PERFORMANCE tracks with coverage on.
