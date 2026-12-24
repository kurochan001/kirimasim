# P16 M1: clocks of concurrent properties

[日本語](p16-m1-property-clocks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved on 2026-12-24** with the recommended answer to each question, under the maintainer's approval of recommended options of that day. It is the part of [P16](p16-assertions-language-plan.md) M1 that was left after the [work of 2026-12-21](p16-assertions-language-plan.md#m1-progress-on-2026-12-21). Clauses are those of IEEE 1800-2023.

## What stops today

A concurrent property runs only on `posedge` of a whole one-bit signal. In kirimasim-tests, 52 tests have a property on another clock, which is the first obstacle of 41 of them, and 6 stop at a property or a sequence declared in a clocking block:

| Clock of the property | Tests |
| --- | ---: |
| `@(cb)`, the event of a clocking block, with operands such as `cb.data` | 19 |
| `@(negedge clk)` | 20 |
| `@(posedge clk iff en)`, a named event, a list of events, `$global_clock`, a sequence, an inferred clock | 13 |
| A property or a sequence declared in the clocking block itself | 6 |

`$inferred_clock` and a sequence as an event belong to M3.

## The rules

- **The clock is a clocking event** (16.5.2, 16.16), so it takes every form that 9.4.2 gives: an edge or any change, `iff`, and terms joined with `or`. The property is evaluated in Observed of the time step in which the event occurs (16.14.1).
- **The event of a clocking block** occurs in Observed, after the block has updated its inputs (14.10, 14.13).
- **An operand that is an input of a clocking block** has the value that the block sampled. The input must take `#1step`; another skew is an error (16.5.1, 16.18).
- **A property declared in a clocking block** has the event of the block as its clock, and names the clockvars directly (14.3, 16.12).

## One mechanism

The rules for clocking events are already in one place: a clocking block has terms with an edge and an optional condition, publishes once for each matching change, and triggers its event in Observed (SCHEDULER_SPEC, "Clocking events with a condition"). Sample histories on several terms and on the event of a block exist too.

So a property gets one more kind of clock and no new rule about edges:

| Clock | In SIR | In the kernel |
| --- | --- | --- |
| `posedge` of a whole one-bit signal | The slot and `posedge`, as today | As today |
| A named event, or the event of a clocking block | The event slot and `event` | Each trigger of the event schedules the evaluation in Observed |
| Any other clocking event | The event slot of a private clocking block that has the terms and no inputs or outputs, and `event` | As for the line above |

```text
@(negedge clk iff en)          private block                      property
  change of clk  ── edge and condition ──▶  Observed: event  ──▶  Observed: evaluate
                                            (counted once)
```

- **The front end chooses** in one function, `Lowerer::propertyClockOperands`, which every directive and every place of a clock calls: a clock written in the property, in a named property, in `default clocking` or in the clocking block that declares the property.
- **Sampled-value functions** in such a property take the same clock. The terms of the event become the terms of the history, which is what a function with that clock written as an argument has today.
- **An operand `cb.data`** reads the slot of the clockvar when the property is evaluated. The block has updated it by then: a block publishes before the evaluation of the properties on the same change.
- **Global clocking** (14.14) moves here from M5, as the [plan](p16-assertions-language-plan.md#order-and-dependencies) foresaw if it costs nothing more: it is a clocking block without members, and `$global_clock` is one more name of its event. The five functions that read the past (16.9.4) are the usual ones on that clock.

## What stays outside

- A history of a clockvar, such as `$past(cb.data)`. It is reported as unsupported.
- `$inferred_clock` and `$inferred_disable`, sequences as events, properties on several clocks.
- The global clocking functions that read the next tick, such as `$future_gclk`. They stay in M5.

## Tests

- `tools/gen_sva_clock_matrix.py`: the form of the clock (`posedge`, `negedge`, `edge`, any change, a vector, `iff`, two terms, a named event, a clocking block, `default clocking`, a clock from x) × the property (a Boolean, `##1`, `|=>`, `$past`, `$rose`, `disable iff`) × the directive × the container. The oracle computes the ticks of each form from the trace, then uses the evaluator of `tools/sva_oracle.py` on them.
- Hand-written tests of clockvar operands, of a skew other than `#1step`, and of properties declared in a clocking block.

## Questions

1. **A private clocking block for the general form.** Recommended: **yes.** The alternative is a list of terms in the property itself, which would repeat the rules of clocking events in a second place.
2. **A clockvar with a skew other than `#1step`.** Recommended: **an error at the operand**, as 16.5.1 asks.
3. **Keep the direct `posedge` form.** Recommended: **yes.** It is the usual case, and its cost must not change.

## Result

Implemented on 2026-12-24.

| Check | Result |
| --- | --- |
| Tests of the generator, with an oracle of its own | 180 pass |
| Hand-written tests: clockvars and skews, the nearest global clock, operand forms | 7 pass |
| VM, native code and saved SIR | The same output for every test that runs on all three |
| kirimasim-tests that stopped at the clock of a property | 43 of 73 pass |

- The 30 others stop at something else: checkers (9), what the next global tick reads and `$inferred_disable` (9), an expression as a clock (3), assertions in procedures (2) and single forms.
- Work on those tests also added operands: `dist` in an assertion, which means `inside` there (16.14.2), ranges of `inside`, `$signed` and `$unsigned`, and constant strings of a call in a match item.
- slang reports a clockvar with a skew other than `#1step` itself, so question 2 needed no code here.
