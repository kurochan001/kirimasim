# Handoff for Claude Code, 2026-12-14: assertions on several clocks, and coverage of expressions and FSMs

[日本語](claude-code-handoff-2026-12-14.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Written on 2026-12-14 at the maintainer's request, at commit `5ddda733`, by a Claude Fable 5.2 session in a cloud workspace that built nothing. It follows a review of the kirimasim series for what practical SoC verification needs. The maintainer asked that the work be handed to Claude Code. This note lists work that starts with proposals. It changes no specification, no plan and no code. When this note and a rule differ, the rule holds: [CLAUDE.md](../../CLAUDE.md), [AI_POLICY](../spec/AI_POLICY.md) and the specifications in `docs/spec/`.

## What the review found

The review named four items for the series. Two of them have work here.

| Item | Aim | Work in this repository |
| --- | --- | --- |
| A1 | Formal checks of multi-bit blocks, and unbounded proofs, inside what the series has confirmed | None. The formal checkers have their own notes |
| A2 | Equivalence checks as items of the verification plan, in the same report as simulation | None |
| A3 | Assertions on several clocks, and the forms of the language that testbenches of such designs use | Below |
| A4 | Coverage measured by kirimasim in the report of kirimasim-regress, with expressions and FSMs counted | Below |

Each repository of the series that has work carries a note of this date: `docs/notes/claude-code-handoff-2026-12-14` in kirimasim-regress, kirimasim-unr, kirimasim-formal-native and kirimasim-formal-tests, and `kirima/handoff-2026-12-14.ja.md` in kirimasim-formal.

## Rules for both items

- Each item starts with a proposal in `docs/notes/`, as `<name>.md` and `<name>.ja.md`: the choices, the recommended one, what is not confirmed, and what it would change. Write it, stop, and wait for the maintainer.
- `docs/spec/` and the existing expected values stay as they are. The wording that a proposal would put in a specification goes in the proposal.
- Counting how real code uses a form means counting only. Copy no code, and read no source that the clean-room rule of CLAUDE.md excludes.
- The numbers and states below are those of `5ddda733`. Check them again on the current `main` and report what changed.
- A report says what ran and what it printed, what did not run, and what is not confirmed.

## A3: assertions on several clocks and the rest of the language

A design with many clock domains uses assertions and testbench forms that kirimasim stops at today. This item gathers them into one new phase. The number P16 is a proposal: no note and no line of the README uses P16 or a later number.

### State

- The [reference manual](../REFERENCE_MANUAL.md) says that a property with several clocks, an asynchronous abort, a recursive property, and an output or `ref` local argument are diagnosed.
- The control tasks for assertions (1800-2023 20.11) work.
- The two formal checkers of the series leave several clocks out, so simulation is for now the only way in the series to check such assertions.
- Assertions that the [P5 exit record](p5-exit.md#left-for-later) left for later: sequences and properties on several clocks, `expect`, concurrent assertions in procedures, the inferred clocking functions, the global clocking functions, asynchronous `accept_on` and `reject_on`, recursive properties, and the gating expression of `$past`.
- Clocking blocks and virtual interfaces that it left for later: edge skews, global clocking and `$global_clock`, clocking events other than one signal event without `iff`, clocking variables that are not integral or are in dynamic or automatic storage, modport expressions, and `##` on a member select of a clocking variable, which the pinned slang rejects.
- The language: [P1_SUPPORT](../P1_SUPPORT.md) says that checkers and `randsequence` remain unsupported, and lists `let` among the later-phase plans. The P5 exit record also left `randsequence` (18.17), the array method `shuffle` (7.12.2), `wait_order` and events used as values for later.

### Step 1: survey, without writing code

1. For each form above, find on the current `main` whether the pinned slang accepts it and whether kirimasim stops with an "unsupported" diagnostic at a source position. A form that runs and gives a wrong result is reported first.
2. Count the results of the tests of kirimasim-tests (chapters 16 and 17 among others) and of sv-tests that use these forms.
3. Count how often real code uses each form: open-source designs and environments whose licence was checked (P5.4 took the constructs that CVA6 uses as its checkpoint), and the examples of lsi-verification-handbook that have several clocks (`local-uvm-multiclock`, `local-async-fifo`, `local-cdc-bridge`, `local-cdc-handshake`, `local-irq-cdc`, `local-clock-switch`).
4. List the places of the specifications that would need an amendment (ASSERTION_COVERAGE_SPEC, SCHEDULER_SPEC, SIR_SPEC, RANDOMIZE_SPEC and others). Do not write the amendments.
5. Find out whether the SVA reference evaluator of kirimasim-tests (`docs/sva-reference-formal-verification.md` there) can be widened to several clocks, as the ground of expected values. If so, that is a separate proposal in kirimasim-tests.

### Step 2: write the plan

Write `docs/notes/p16-assertions-language-plan.md` and its Japanese version, marked "proposed, not approved". The milestones below are a starting point, and the survey may reorder them.

| Milestone | Content |
| --- | --- |
| M0 | The record of the survey |
| M1 | Sequences and properties on several clocks (16.13), and the wider clocking events |
| M2 | `expect`, concurrent assertions in procedures, the inferred clocking functions |
| M3 | Global clocking, `$global_clock`, the global clocking functions, edge skews |
| M4 | Asynchronous `accept_on` and `reject_on`, recursive properties, the gating expression of `$past` |
| M5 | The `checker` construct and `let` |
| M6 | `randsequence` and `shuffle` |
| M7 | Acceptance: the handbook examples with several clocks, and the counts of sv-tests |

- Each milestone carries a matrix test made by a generator, of the kind of the operator matrix of P5.4 (`tools/gen_sva_operator_matrix.py`), that passes in the VM, in native execution and from saved SIR.
- Each milestone measures speed as P5 did: the throughput with and without the assertions.
- Each milestone names the places of the specifications to amend. The amendments follow the approval.
- The plan proposes where the phase goes among P7, P15 and the rest of P12, and whether the approved rule "one side milestone at a time" of P8 to P12 covers it.
- The plan adds a proposed line for the table of phases of the README. The table changes after the approval.

### Questions for the maintainer

1. The number of the phase: P16 (recommended) or another.
2. The order of the milestones: several clocks first (recommended, as a design with many clock domains meets them first) or the order of the counts of step 1.
3. Where `randsequence` and `shuffle` go: this phase (recommended) or P7.
4. The order among phases: M1 after M4 and M5 of P12 (recommended, as coverage in the report helps sooner with what exists) or in parallel.

## A4: code coverage of expressions and FSMs

Lines, branches and toggles are counted. Expressions and FSMs are the two kinds of the [P12 plan](p12-code-coverage-plan.md) that remain, and the other repositories of the series wait for them.

### State

- The P12 plan was approved on 2026-12-13 (its approval item 1). Each milestone's specification is approved on its own.
- M1 to M3 are in `main`: `--code-coverage=line,branch` and `--code-coverage=toggle` with `--coverage=<file>`. M2 compared 98 conditions with islands on and with islands off. Release 0.6.1 does not have them.
- M4 (expressions), M5 (FSM states and transitions) and M6 (access while running, left to its own proposal) remain. Approval item 7 asks for a dedicated proposal for the rule of expressions and for the rule that recognizes FSMs.
- The order was decided on 2026-11-30: M3, M4, M5, finished before the final tuning of P7, one side milestone at a time.
- The plan's table of kinds says of expressions that the count is not MC/DC unless the proposal says so.
- In the [P10 plan](p10-regression-outputs-plan.md), M1 and M2a are in `main`. M2b (the functional coverage kinds in the same file) and M3 (the fingerprint of the design) are proposed.
- kirimasim-unr sorts missed lines, branches and toggles. Its U4b (expressions and conditions) waits for M4 and its U4c (FSMs) for M5. It asks the coverage file for a source table or a stated rule for file numbers (its request K1), and for the names of points, the version of the definitions, the way of counting and the reasons for points not measured (K4).
- kirimasim-regress reads the coverage of Verilator only. Its note of this date asks for a proposal of an adapter that reads `kirimasim.coverage/1`.

### Step 1: survey for M4, without writing code

1. Set out the choices of the rule: what a point is (each term of a condition, or each term of a right-hand side with logical operators), what is counted (how often the term decided the result, or how often it was true and false), a term that short-circuit evaluation did not examine, and operands with x and z or of wide types.
2. Count the forms and numbers of the expressions that the rule would cover in the Ibex and CVA6 views used for the measurements so far.
3. Find how the counts stay the same in every execution tier, and whether the comparison of M2 (the 98 conditions) can check it.
4. Decide how to measure the cost before the kind is promised, as M3 did for toggles on the same two designs.
5. Check whether the current file answers K1 and K4 of kirimasim-unr. What it does not answer goes in the M4 proposal or in a separate one; say which.
6. Check whether the proposal of M2b of P10 still agrees with the current `main`, after P5 and after M1 to M3 of P12.

### Step 2: write the proposal of M4

Write `docs/notes/p12-m4-proposal.md` and its Japanese version.

- The choices of the rule and the recommended one, with its grounds.
- What the coverage file gains, how the version of the code definitions rises, and what that means for the readers of the file in the series.
- The matrix test: operators, operand widths, x and z, and short-circuit evaluation, passing in every execution tier.
- The places of the specifications to amend, with the proposed wording in the proposal.
- The measured cost, and the number that PERFORMANCE would track.
- A corrected M2b of P10, if step 1 found a difference.

Then stop and wait for the maintainer. M5 follows M4 in the same two steps.

### What M5 adds

- The choices of the rule that recognizes a state register: an enumerated state register, a next state decided by `case`, one-hot encoding and others.
- A register outside the rule is reported as "not recognized". It is never left out silently.
- States and transitions are separate points. U4c of kirimasim-unr tells apart two reachable states that have no direct transition between them.

### Questions for the maintainer

1. The rule of expressions. Step 1 gives the choices and the recommendation; the starting point is the plan's "not MC/DC".
2. When lines, branches and toggles are released: in the next release, or after M5. **Answered on 2026-12-14: after P7.**
3. Whether M2b of P10 is approved before M4. The recommendation follows step 1, item 6.

## Not in this note

- UVM beyond the current state. With UVM 2020.3.1, the nightly run of kirimasim-uvm-tests on 2026-12-13 (`2772e55f`) matched 2,270 of 2,826 inputs. Of the 170 unsupported, 61 need DPI, which that run does not enable. `apb_avip` and `i3c_avip` need a UVM 1.2 library ([P7 workloads](p7-uvm-workloads.md)).
- A table of the verification IP that kirimasim runs, the speed of large designs ([P15](p15-fewer-events-plan.md)), debugging ([P9](p9-simulation-control-plan.md), [P13](p13-waveform-viewer-plan.md)) and Windows. The review ranked them below the four items.
