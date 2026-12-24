# P16 exit

[日本語](p16-exit.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**P16 is complete.** Its milestones M1 to M7 are implemented, and M8 measured them on December 24, 2026, at [`e364f633f`](https://github.com/kurochan001/kirimasim/commit/e364f633f). The measured build says `8f2bb21a8`: that is the same commit before the fix of [#362](https://github.com/kurochan001/kirimasim/issues/362), which only VPI applications reach, went in below it. The maintainer approved each proposal, and closed the phase under the standing approval of recommended options of that day. The [plan](p16-assertions-language-plan.md) gives the scope, and the [survey](p16-survey.md) the state before it.

## What runs now

| Milestone | Content | Proposal |
| --- | --- | --- |
| M1 | Concurrent properties and sample histories on any clocking event: `negedge`, `edge`, a value change, `iff`, `or`, a named event, a clocking block. Clocks inferred from procedures, and the gate of `$past` | [M1](p16-m1-property-clocks-proposal.md) |
| M2 | `let` in every scope, events used as values, `wait_order` | [M2](p16-m2-proposal.md) |
| M3 | Assertions in procedures, `expect`, sequences in event controls, `triggered`, `$inferred_clock` and `$inferred_disable` | [M3](p16-m3-procedural-assertions-proposal.md) |
| M4 | Checkers, with free variables | [M4](p16-m4-checkers-proposal.md) |
| M5 | Sequences and properties on several clocks, `matched`, global clocking with its past and future functions | [M5](p16-m5-several-clocks-proposal.md) |
| M6 | Asynchronous `accept_on` and `reject_on`, recursive properties, `local output` and `local inout` | [M6](p16-m6-aborts-recursion-proposal.md) |
| M7 | The rest of `randsequence`, and `shuffle` | [M7](p16-m7-proposal.md) |

Each form gives the same result in the VM, with native code and from saved SIR. The [feature list](../P1_FEATURES.md#clocks-of-concurrent-properties) describes them with examples.

## Results

**[kirimasim-tests](https://github.com/kurochan001/kirimasim-tests), 22,902 tests.** No test that passed before fails now.

| | [Nightly run](https://github.com/kurochan001/kirimasim-tests/actions/runs/51202196112) of 0.7.1, 2026-12-23 | `e364f633f`, 2026-12-24 | Change |
| --- | ---: | ---: | ---: |
| Match the expected result | 21,511 | 21,927 | +416 |
| Unsupported | 969 | 548 | −421 |
| Differ | 421 | 426 | +5 |
| Known difference | 1 | 1 | 0 |

The change also holds the UVM forms, ports made of several signals and tagged unions, which were done between the two runs. The five tests that differ now were unsupported before:

- Three expect something else than the standard asks for: issues 164, 165 and 166 of kirimasim-tests.
- One checks a rule that the front end does not apply to declarations in a clocking block ([#356](https://github.com/kurochan001/kirimasim/issues/356)).
- One asks VPI for the properties of a constraint, part V5 of the [VPI proposal](vpi-object-model-proposal.md).

Of the 426 tests, about 400 ask for VPI objects, callbacks and values.

**sv-tests at the pinned commit:** 274 of 344 simulation tests pass, 269 before this phase's last milestones. Of the 70 others, 37 need the UVM invocation that P5 left out, and about 27 stop at slang's demand for an explicit `static`, which the standard makes too. The rest are three tests that ask an assertion to fail the simulation, `$coverage_control`, `$dumpports`, an unpacked union without a tag, `$isunbounded`, and one test whose check is not a valid expression.

**The multiclock examples** ran in the VM, with native code and from saved SIR, with the same results:

| Example | Tests that pass | Injected bugs that are detected |
| --- | ---: | ---: |
| Asynchronous FIFO | 8 | 16 |
| CDC bridge | 4 | 8 |
| CDC handshake | 4 | 8 |
| Clock switch | 4 | 8 |
| Interrupt CDC | 32 | 5 |
| UVM testbench on two clocks, uvm-core 2020.3.2 | 68 of 68 cases as expected, with and without injected bugs | |

## Cost

Host instructions per clock cycle of a small design with one of the forms, in the VM. Native execution is within 1,200 of these, since the property engine is the same code. "The form alone" is the cost less that of the design without an assertion.

| Form | 0.7.3 | `e364f633f` | The form alone |
| --- | ---: | ---: | ---: |
| No assertion | 14,387 | 14,522 (+0.9%) | |
| `@(posedge clk) a \|-> ##[1:3] b` | 24,045 | 24,791 (+3.1%) | 10,269 |
| `$past` | 24,733 | 25,454 (+2.9%) | 10,932 |
| `sync_accept_on` | 25,580 | 26,470 (+3.5%) | 11,949 |
| `s_eventually` | 23,119 | 23,896 (+3.4%) | 9,374 |
| `randcase` | 17,689 | 17,807 (+0.7%) | 3,286 |
| `randsequence` | 16,893 | 17,006 (+0.7%) | 2,484 |
| Clock with `iff` | | 22,303 | 7,781 |
| A clocking block as the clock | | 21,344 | 6,822 |
| `negedge` | | 25,370 | 10,848 |
| A value change (twice the ticks) | | 32,629 | 18,107 |
| Gated `$past` | | 25,854 | 11,332 |
| In an `always` procedure | | 26,684 | 12,162 |
| In a checker | | 24,819 | 10,297 |
| Two clocks | | 32,479 | 17,957 |
| `$future_gclk` | | 26,356 | 11,834 |
| `accept_on` | | 28,215 | 13,693 |
| Recursive property | | 23,076 | 8,554 |
| `local output` argument | | 41,789 | 27,267 |

**The forms that ran before cost up to 3.5% more.** A design without assertions pays almost nothing: Ibex running CoreMark takes 0.07 to 0.23% more instructions in the four combinations of tier and state, with the same output. About 10,000 instructions for one property and cycle are many. P15 or a later speed phase can reduce them. No limit was set for these forms, so none is broken.

[Design](../measurements/2026-12-24/p16_speed.sv), [script](../measurements/2026-12-24/p16_speed.py) and [values](../measurements/2026-12-24/p16-speed.json).

## What stays unsupported

Each of these stops with a diagnostic at its place. None gives a wrong result that we know of.

| Area | Forms |
| --- | --- |
| Clocks | The value of a clockvar as an operand of a history, `@(e iff en)` on a named event, expressions and assigned event variables as clocks, sequences as clocks |
| Operands | Elements of nonintegral containers, a part-select chosen at run time, calls of static functions, `$realtime` |
| Assertions in procedures | Captured values of nonintegral types, an automatic variable in `disable iff` |
| Checkers | Code coverage and VPI objects of checkers, nonintegral free variables, assumptions over more than 12 free bits without a solver |
| Future functions | In `expect`, in a sequence of an event control, with a clockvar or `$time` beside them, in assumptions on free variables |
| Recursion and aborts | More than two forms of the arguments of a recursive property, asynchronous aborts beside future functions |

The unsupported constructs that stop most of the 548 tests lie outside this phase: streaming with a `with` clause (68), some types of variables and nets (117), `$dumpports` (25), sums in constraints (18) and `$coverage_control` (18).
