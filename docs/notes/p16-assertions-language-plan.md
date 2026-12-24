# P16 plan: assertions on several clocks and the rest of the language

[日本語](p16-assertions-language-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-14. Base `84430350`. Status: **complete on 2026-12-24** ([exit record](p16-exit.md)); approved on 2026-12-14, with the recommended answer to each question. It was written at the maintainer's request: item A3 of the [handoff of 2026-12-14](claude-code-handoff-2026-12-14.md), step 2. The number P16 was approved with it (question 1). Nothing in `docs/spec/`, `CLAUDE.md`, the tests or the code changes with this note; the README's phase table gained the line below. The amendments it needs are listed in "Places of the specifications" and in "Approvals this plan needs". Clauses are those of IEEE 1800-2023.

## Purpose

A design with many clock domains, and its testbench, use forms of assertions and of the language at which kirimasim stops with an "unsupported" diagnostic. The [P5 exit record](p5-exit.md#left-for-later) left them for later. This phase runs them, with the same results in the VM, in native execution and from saved SIR. It checks them against references written from the standard, and it measures what they cost.

## What the survey found

The [M0 survey](p16-survey.md) gives the details and how to reproduce them.

- **No wrong results in the P16 forms.** Each form either runs with the result the standard asks for, or is diagnosed at its source position.
- **Three wrong results elsewhere.** Three wrong results in forms that already run have open issues: [#166](https://github.com/kurochan001/kirimasim/issues/166), an event control on a clockvar slice with a dynamic index; [#190](https://github.com/kurochan001/kirimasim/issues/190); and [#191](https://github.com/kurochan001/kirimasim/issues/191).
- **Real code uses almost none of the forms.** The code counted was CVA6, the three AVIPs of P7, uvm-core 2020.3.1 and the six multiclock examples of the handbook:
  - It has no multiply clocked property.
  - `$global_clock` appears once, in a file for formal tools only.
  - The handbook's two-clock UVM example runs today, as each of its properties has one clock.
- **The weight is in the tests:**
  - In kirimasim-tests, 521 tests stop first on a P16 form. Checkers lead with 104, then `let` with 93, the gating expression of `$past` with 67, events used as values with 57, and property clocks other than one `posedge` with 40. Several clocks come first in only 14.
  - In sv-tests, 13 simulation tests stop on a P16 form. Nine of them are `randsequence` tests.
- **The property clock is narrower than the clocking event.** A clocking block runs on `negedge` and on a value change. The clock of a concurrent property must be `posedge` of a one-bit slot.
- **`let` and events used as values depend on their container.** CLAUDE.md forbids that.

## M1 progress on 2026-12-21

- [M1 changes](unsupported-reduction-plan.md#history-clocks) added 85 passes on fixed inputs from `b46e1897f` to `fe56c6bcb`. History gates and guarded clocking blocks added 81, event lists and default clocks added one, and input expressions including hierarchical reads added three.
- [Clock inference](../../tools/gen_sampled_history_matrix.py) follows the unique eligible edge among asynchronous reset events. [Clockvar indices](../../tests/cli/run_clocking_nba_tests.py) are captured once for event-controlled NBAs too. A nested index had been evaluated twice in an ordinary wait.
- Clocking blocks accept `or` and comma-separated events and a `#1step` output skew. Sample histories can use `@(cb)`.
- Edge skews, more clocking block members and additional clocks for concurrent properties remain open. Before expanding property clocks, check the [typed argument width issue](composition-proposal.md#follow-up-work).

## Milestones

The survey reorders the milestones of the handoff note. The reasons are in "Order and dependencies". The last two columns give the tests whose first unsupported diagnostic the milestone removes: kirimasim-tests (all of the nightly run's non-passing tests) and sv-tests (the simulation tests at the pin).

| Milestone | Content | Clauses | kirimasim-tests | sv-tests |
| --- | --- | --- | ---: | ---: |
| M0 | The [survey](p16-survey.md) | — | — | — |
| M1 | **One clock of any form.** Covers:<ul><li>properties, sequences, `default clocking` and sample histories on any clocking event: `negedge`, `edge`, `iff`, `or`, a value change, a clocking block, a select or a member;</li><li>the clock inferred in a procedure (16.14.6), including `always_ff @(posedge clk or negedge rst_n)`;</li><li>the gating expression of `$past`;</li><li>clocking events with `iff`, `or` and `edge`;</li><li>edge skews and the `#1step` output skew;</li><li>clockvars of nonintegral types, and sequences, properties and `let` declared in a clocking block.</li></ul> | 9.4.2, 14.3, 14.4, 14.12, 14.13, 16.9.3, 16.14.6, 16.16 | 128 | 0 |
| M2 | **`let` in every scope; events used as values; `wait_order`** ([proposal](p16-m2-proposal.md), approved 2026-12-19) | 11.12, 15.5.4, 15.5.5 | 155 | 0 |
| M3 | **Assertions started by procedures.** Covers:<ul><li>concurrent assertions in procedures, with their queue and flush points;</li><li>`expect`;</li><li>the inferred clocking functions;</li><li>a sequence as an event control, and `triggered` in a procedure.</li></ul> | 9.4.2.4, 16.13.6, 16.14.6, 16.14.7, 16.17 | 36 | 1 (+1 UVM) |
| M4 | **Checkers.** Covers:<ul><li>declarations, and instances in modules, interfaces, generate blocks and procedures;</li><li>formal arguments with inferred defaults;</li><li>checker variables, free variables and checker procedures.</li></ul> | 17 | 104 | 0 |
| M5 | **Several clocks.** Covers:<ul><li>multiply clocked sequences and properties, the flow of clocks and the leading clocks;</li><li>`matched` across clocks;</li><li>global clocking, `$global_clock` and the global clocking functions.</li></ul> | 14.14, 16.9.4, 16.13, 16.16, F.5 | 26 | 0 (+1 UVM) |
| M6 | **Asynchronous `accept_on` and `reject_on`; recursive properties; `local output` and `local inout` arguments** | 16.8.2, 16.12.14, 16.12.17 | 19 | 0 |
| M7 | **`randsequence` beyond the first subset; `shuffle`** ([proposal](p16-m7-proposal.md), approved 2026-12-19) | 7.12.2, 18.17 | 33 | 10 |
| M8 | **Acceptance.** Covers:<ul><li>the six multiclock examples of the handbook, with their stimulus, on every tier;</li><li>the counts of sv-tests and kirimasim-tests;</li><li>the speed records.</li></ul> | — | — | — |

- **The counts:** the kirimasim-tests counts are first blockers, so a test may stop on a later form after its milestone. Each count is the sum of rows of [the survey's table](p16-survey.md#kirimasim-tests-counts):
  - M1: 40 property clocks, 67 gating expressions, 14 clocking events, 6 clocking-block members and 1 sample history.
  - M2: 93 `let`, 57 events and 5 `wait_order`.
  - M3: 10 procedural assertions, 12 `expect` and 14 sequence events.
  - M5: 14 several clocks and 12 global clocking.
  - M6: 11 aborts, 3 recursions and 5 local arguments.
  - M7: 18 `randsequence` and 15 `shuffle`.
- **The UVM tests:** the two sv-tests marked "+1 UVM" also need the UVM invocation of P5 decision 12.
- **Sampled operands:** 20 kirimasim-tests tests stop on a sampled operand of an unsupported form: a nonintegral operand, one without static packed storage, or a selection made at run time. The handoff note does not list these. M1's proposal decides whether they join M1, as M1 changes the record of sample histories, or stay out of P16.

### What each milestone delivers

Each milestone begins with its own proposal, which carries the text of its amendments. After that proposal is approved, the milestone delivers:

- the implementation in `front`, `sir`, `kernel`, `vm` and `codegen`, with meaning decided only in `front`, `kernel` and `valsem` (CLAUDE.md);
- a generator matrix test ("Matrix tests");
- a speed record ("Speed");
- the updated reference manual and, after a separate approval, the updated README line.

## Order and dependencies

**Amended on 2026-12-19, approved:** M2 and M7 come first, right after 0.7.0, and do not wait for P12 M4 and M5. The maintainer asked to lower the Unsupported results of kirimasim-tests early ([plan](unsupported-reduction-plan.md)). The other milestones keep the order below, and M1 still follows P12 M4 and M5.

The note recommends several clocks first. The survey supports clocks first, but with **one clock of any form** first. Several clocks come later. The reasons:

1. **M1 first.**
   - It removes the most first blockers among the assertion milestones (128).
   - Every later assertion milestone stands on it:
     - procedural assertions infer clocks with `iff` and asynchronous resets;
     - checkers take their clocks by inference;
     - a multiply clocked property is built from clocks of any form.
   - The `always_ff @(posedge clk or negedge rst_n)` of 16.14.6 c) is the usual shape of RTL with an asynchronous reset.
   - The handbook's three property clocks with `iff` also need M1.
   - #166 should be fixed in or before M1, as M1 changes the same code: the clocking event and its waits.
2. **M2 second.**
   - It removes the most first blockers of all (155).
   - It does not touch the assertion engine. `let` is front-end work, and events use the event values that RUNTIME_ABI service 9 already has.
   - It ends two container dependencies that break CLAUDE.md's rule.
3. **M3 after M1.** It needs the general clock and the inference of M1.
4. **M4 after M2 and M3.** A checker's body uses `let`, `always` procedures with concurrent assertions, and the defaults `$inferred_clock` and `$inferred_disable`.
5. **M5 after M1 and M3.**
   - It builds the flow of clocks (16.13, F.5) on clocks of any form.
   - The real code counted does not use it, and it blocks 26 tests first.
   - Global clocking goes here, as the future functions of 16.9.4 decide at the next global tick, which is the same machinery. If M1's proposal finds that the declaration and `$global_clock` as a plain clock cost nothing more, that part moves to M1.
6. **M6 after M5.** Asynchronous aborts and recursion extend the residual graph that M5 reworks.
7. **M7 has no dependency on M1 to M6.** It touches the front end and the random number rules only, and it moves 10 of the 13 sv-tests. Its place is free. It is last only because the phase is about assertions, and the maintainer may move it earlier.
8. **M8 last.**

## Matrix tests

These rules hold for every milestone:

- A generator in `tools/` writes the matrix. A CTest test checks that the files are up to date (`--check`), as `tools/gen_sva_operator_matrix.py` does.
- Each cell runs in the VM, natively (`--tier=native`) and from saved SIR (`--dump-sir=1`, then `--load-sir=<file>`). The three outputs must be equal to each other and to the oracle's.
- The oracle is written from the standard, by another method than the implementation, as `tools/sva_oracle.py` is written from Annex F.
- Cells include clocks and operands with x and z. Tests are named by clause and mechanism, not by issue.

The matrices:

| Milestone | Generator (proposed name) | Axes | Oracle |
| --- | --- | --- | --- |
| M1 | `gen_sva_clock_matrix.py` | Clock form (`posedge`, `negedge`, `edge`, `iff`, `or`, a value change, `@(cb)`, `default clocking`, a select, a member, edges from x) × the operators of the P5.4 matrix × directive × container (module, interface, generate) × `disable iff` | The ticks of each clock form computed from the trace, then the evaluator of `sva_oracle.py` on those ticks. That this equals the rewriting of F.5.1 for one clock is to be shown in M1's proposal |
| M1 | `gen_sampled_history_matrix.py` | Function (`$past` with a count and a gate, `$rose`, `$fell`, `$stable`, `$changed`, `$sampled`) × the procedure's event control (`posedge`, `negedge`, `iff`, an asynchronous reset read in the body, two events) × an explicit clock argument | A model of 16.9.3 on the ticks, the gate acting as `iff` |
| M1 | `tools/gen_clocking_matrix.py`, extended | Clocking events with `iff`, `or`, `edge`; edge skews; `#1step` outputs; event controls on a slice with a dynamic index (#166) | Its existing model, extended |
| M2 | `gen_let_matrix.py` | Place of the declaration (package, compilation unit, module, interface, generate, block, checker) × use (continuous assignment, procedure, assertion, function) × arguments (none, typed, untyped, default, sampled-value functions inside) | The same expression written in place. Whether 11.12 makes them equal in every cell is to be checked in M2's proposal |
| M2 | `gen_event_value_matrix.py` | Place (module, interface, class member, automatic local, package, array element) × operation (assignment, `==`, `!=`, `null`, argument, return value) × waiter (before or after the assignment, `triggered`) | A model of 15.5.5 |
| M2 | `gen_wait_order_matrix.py` | Order × events in one time slot (D9) × `else` × the action of a failure | A model of 15.5.4 |
| M3 | `gen_procedural_assertion_matrix.py` | Procedure (`always`, `always_ff`, `iff`, asynchronous reset, `initial`) × enabling condition (`if`, `case`, a loop with a constant index, 16.14.6.1) × directive × a glitch of the condition within a time step (16.14.6.2) | The module-scope property that 16.14.6 makes equal, for cells without glitches; a model of the queue for the others |
| M3 | `gen_expect_matrix.py` | Place (task, class method, fork branch) × the operators of the P5.4 matrix × the pass and fail branches; sequences as events and `triggered` in procedures | The evaluator of `sva_oracle.py` from the next tick |
| M4 | `gen_checker_matrix.py` | Place of the instance (module, interface, generate, procedure) × kind of formal (sequence, property, event, untyped, defaults with the inferred functions) × body (assertion, `always_ff`, checker variable, free variable) | The same body written in place, where 17 makes them equal. The free variables need a rule (not confirmed) |
| M5 | `gen_sva_multiclock_matrix.py` | Clock pair (unrelated, one a multiple of the other, coincident edges, edges from x) × the operator that crosses clocks (`##1`, `\|=>`, `\|->`, `and`, `or`, `not`, `implies`, `if`) × the form of the leading clock (16.16) × `matched` across clocks × global clocking | The rewriting of F.5.1.1 and F.5.1.2 added to `sva_oracle.py`. It is checked against the evaluator of kirimasim-tests once a proposal there widens it ([survey 6](p16-survey.md#reference-evaluator)) |
| M6 | `tools/gen_sva_operator_matrix.py`, extended | Asynchronous aborts (the condition changing between and at ticks, nested aborts); recursive properties of growing depth; `local output` and `local inout` | The rules of Annex F in `sva_oracle.py` |
| M7 | `gen_randsequence_matrix.py` | Kind of item (production, code block, `if`, `case`, `repeat`, `rand join` with and without its expression, `break`, `return`) × weights (constant, zero, run time) × arguments and return values × depth of recursion × container (module, class method, task); `shuffle` on fixed and dynamic arrays and queues of sizes 0, 1 and n | A model of 18.17 and 7.12.2 that uses the draws of SYSTEM_TASKS 13, equal for fixed seeds, with the distributions checked by counts |

## Speed

- **Method:** each milestone measures as P5 did ([P5.4 record](../measurements/2026-12-05/p5-sva-throughput.json)). One design runs with and without its properties, in long and short runs, with interleaved samples, in the VM and natively. The cost of the assertions is the difference.
- **What each milestone measures:**
  - M1: properties on `negedge`, `iff`, value-change and clocking-block clocks, and `$past` with a gate.
  - M3: the same properties in an `always_ff` and at module scope. They should cost about the same.
  - M4: a checker, and the same properties written in place. They should cost the same.
  - M5: a property that crosses two clocks.
  - M7: `randsequence` with n draws, against `randcase`.
- **Designs without the forms must not slow down.** The counts of PerfCount stay as they are, and the benchmarks of PERFORMANCE 5 keep their gates.
- **The clock of a property is an observation boundary for fused code** (SCHEDULER_SPEC, "Approved module-scope concurrent properties"). Clocks of any form widen these boundaries, and P15 merges work between clock edges. M1 and M5 therefore also record Ibex/CoreMark without assertions, to show that nothing changes there.

## Places of the specifications

[Survey section 5](p16-survey.md#spec-places) lists them with what each says now. By milestone:

- **M1:**
  - ASSERTION_COVERAGE_SPEC, "Procedural sampled-value functions in P2", "Module-scope single-clock properties" and "Sequences and properties (P5.4)";
  - SCHEDULER_SPEC 9.1, 19, "Approved module-scope concurrent properties" and "Approved clocking blocks";
  - SIR_SPEC 5.12, 5.13, the `$assert.property` descriptor, and format 1 (`clockingBlocks`, sample histories) with `sir-v1-contract.txt`;
  - UNSPECIFIED_BEHAVIOR L1, L2 and L5.
- **M2:** SCHEDULER_SPEC 9.4; SIR_SPEC 3.2.1 and 4.1; RUNTIME_ABI service 9; UNSPECIFIED_BEHAVIOR D9.
- **M3:**
  - ASSERTION_COVERAGE_SPEC, "Sequences and properties" and "Assertion control";
  - SCHEDULER_SPEC 9.1 and 15;
  - SIR_SPEC 5.12 and 7;
  - RUNTIME_ABI, the flush of a process's pending assertions;
  - CLI.md 2.3 (`--assert-incomplete` for `expect`);
  - a new row of UNSPECIFIED_BEHAVIOR L.
- **M4:** a new section of ASSERTION_COVERAGE_SPEC for checkers; SIR_SPEC 5.12 and 7; UNSPECIFIED_BEHAVIOR K for the free variables.
- **M5:**
  - ASSERTION_COVERAGE_SPEC, the engine;
  - SIR_SPEC, the program grammar of `$assert.property`;
  - SCHEDULER_SPEC 19 and "Approved clocking blocks" (global clocking);
  - UNSPECIFIED_BEHAVIOR L4 and L7;
  - PERFORMANCE 3.2 (`assertion.residuals_peak`);
  - CLI.md 2.3.
- **M6:** ASSERTION_COVERAGE_SPEC and the SIR program grammar (abort and recursion nodes); a new row of UNSPECIFIED_BEHAVIOR L for when an asynchronous abort condition is read (16.12.14 says at the granularity of the time step, with sampled values).
- **M7:** SYSTEM_TASKS 13.3; RANDOMIZE_SPEC, "The constraints supported"; UNSPECIFIED_BEHAVIOR K for the order of draws of `shuffle` and `rand join`; TEST_SUITE, "90% of our own tests".
- **M8:** TEST_SUITE, the UVM invocation of sv-tests (P5 decision 12), if the maintainer wants the two UVM tests counted.
- **Documents that are not specifications:** the reference manual and P1_SUPPORT change with each milestone. P1_SUPPORT already misstates `randsequence` (survey 2.4).

## Place among the phases

- **P16 is not a side phase.** Like P5, it widens the language that kirimasim runs, and it touches `front`, `sir`, `kernel`, `vm` and `codegen`.
- **Whether the rule "one side milestone at a time" covers P16:** by its text it covers P8 to P11 ([roadmap revision](p3-p7-roadmap-revision.md), [review of 2026-11-29](p4-onward-review-2026-11-29.md#order)). It was extended to P12, and the plans of P13 and P14 cite it. So it does not cover P16. The proposal follows.
- **The proposal:**
  1. P16 starts after P12 M4 and M5. This agrees with the note: P12 M5 comes before P7's final tuning, and coverage helps sooner with what runs today.
  2. P16 has one milestone in work at a time.
  3. Its kernel-side milestones (M1, M3, M5, M6) take turns with those of P15, one at a time, as P5 and P15 did ([P5 plan, section 7](p5-plan.md#beside)).
  4. Its front-side milestones (M2, M7, and the front-end part of M4) may proceed while a kernel-side milestone of P15 or P16 waits for review.
  5. Side milestones of P8 to P14 keep their own rule. For one maintainer, approvals of P16 take their turn among them.
- **P7.**
  - P7's workloads (the three AVIPs) use no P16 form. The events of `uvm_event` already run.
  - So P16 does not wait for P7 to close, and P7 does not wait for P16.
  - P7's final RTL tuning follows P15 M4, which P16's turn-taking with P15 respects.

### The line of the README's phase table

The README took this line on the approval, with links relative to the README; `README.ja.md` took its translation.

```text
| P16 | Assertions on several clocks and the rest of the language: concurrent properties and sample histories on any clocking event, with the gating of `$past`; assertions in procedures, `expect` and the inferred clocking functions; `let` in every scope, events used as values and `wait_order`; checkers; sequences and properties on several clocks, with global clocking; asynchronous aborts and recursive properties; the remaining `randsequence` forms and `shuffle` | Approved on 2026-12-14, not started ([plan](docs/notes/p16-assertions-language-plan.md), [survey](docs/notes/p16-survey.md) at `84430350`). M1 follows P12 M4 and M5; kernel-side milestones take turns with P15 |
```

## Questions for the maintainer

**Answered on 2026-12-14:** the maintainer approved the recommendation of each question: 1 the number P16; 2 one clock of any form first, then M2 to M8 in the order above; 3 `randsequence` and `shuffle` in this phase; 4 M1 after P12 M4 and M5, with kernel-side milestones taking turns with P15. Items 1, 2 and 4 of "Approvals this plan needs" are approved with them; each milestone's proposal (item 3) and the evaluator of kirimasim-tests (item 5) still need their own.

1. **The number of the phase.** Recommended: **P16**. No phase holds the number. The [P6 parallel execution plan](p6-parallel-execution-plan.md) names P16 only as a new phase that the maintainer asked about for parallel execution, which stayed in P6 instead (survey 2.4). No line of the README uses P16 or a later number.
2. **The order of the milestones.** Recommended: **one clock of any form first (M1), then M2 to M7 by counts and dependencies**, as in "Order and dependencies". This takes neither choice of the note as it stands:
   - "Several clocks first" would come before the work that several clocks are built from. The real code that was counted does not use several clocks.
   - The order of the counts alone would put checkers before the clocks that they infer.
3. **Where `randsequence` and `shuffle` go.** Recommended: **this phase**, as the note recommends.
   - P7's workloads and uvm-core use neither form.
   - They are 10 of the 13 sv-tests that stop on P16 forms.
   - They share the random number rules of SYSTEM_TASKS 13 with no P7 work.
   - M7 may move earlier, as it depends on nothing in P16.
4. **The order among phases.** Recommended: **M1 after P12 M4 and M5**, as the note recommends, with the turn-taking of kernel-side milestones with P15 described in "Place among the phases". Running in parallel would put two kernel-side changes in review at once: P12's counting in generated code and M1's clocks.

## Not confirmed

- That the oracle of M1, on ticks, equals the rewriting of F.5.1 for every operator with one clock.
- Whether the free variables of checkers (17.7) need a rule of this project, and which one.
- Whether 11.12 makes `let` equal to the expression written in place in every cell of M2's matrix.
- Which reading of 17.5 holds for the two checker tests that slang rejects (survey 2.2).
- Whether kirimasim-tests' evaluator can be widened to several clocks with local variables (survey 6).
- Whether generated code needs a new runtime service for clocks other than `posedge`.
- The costs. Nothing in this plan was measured beyond the survey.
- All the survey's runs were on macOS. Linux was not run.

## Approvals this plan needs

1. This plan, the number P16 and the README line (questions 1 and 3).
2. The order of the milestones and the place among the phases (questions 2 and 4).
3. For each milestone, its proposal with the amendments of "Places of the specifications".
4. The fix of #166 in or before M1.
5. In kirimasim-tests, a proposal of its own that widens the SVA reference evaluator for M5. It is made there, not here.
