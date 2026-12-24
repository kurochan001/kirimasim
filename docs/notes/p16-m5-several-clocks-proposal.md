# P16 M5: properties on several clocks

[日本語](p16-m5-several-clocks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved on 2026-12-24** with the recommended answer to each question, under the maintainer's approval of recommended options of that day. It is M5 of [P16](p16-assertions-language-plan.md). Clauses are those of IEEE 1800-2023.

## Result of step 1 (2026-12-24)

Properties on several clocks run as "One engine, more than one clock" below says. Four rules were made exact while the tests were written:

- **`and` and `or` of sequences on different clocks** are the operators of properties. slang gives both the same form, so front looks at the clocks of the operands.
- **The clock flows out of an antecedent** (16.13.3). slang's tree gives the consequent the clock around the implication, so front finds the flowing clock itself.
- **A variable declared around several leading clocks** has a copy for each, initialized at the first tick of its clock (16.10).
- **A clocking block among the clocks** publishes its event in Observed. The property waits for it, so that the tick belongs to the same instant.

The matrix has 208 tests: 104 properties, over the operators, named declarations, forms of the clock, methods, sampled value functions and local variables, each with clocks that tick apart and with clocks that also tick together.

## Result of step 2 (2026-12-24)

The functions of the next global tick run as "The future functions" below says, and M5 is complete. Details that the tests made exact:

- **The next tick is in a later time step.** With the clock of the property and the global clock in one time step, whichever ticks first there, the functions read the global tick after it.
- **An attempt ends at its last clock event.** The global tick that tells the result comes later, and a disable condition or a kill between the two does not reach the attempt.
- **All operands of such a property are kept**, also those of the other clocks and the histories of `$past`, so that the predicates need no second form.

`tools/gen_sva_future_matrix.py` makes 144 tests: 17 forms of the functions and 24 places in a property, on the global clock itself, on a clock that ticks with some of its ticks and on a clock of its own. They found no difference. Two tests by hand cover the assertion control between the ticks, and procedures, checkers and instances with a global clocking of their own.

Five uses are reported as unsupported: `expect`, the sequence of an event, assumptions on free variables, inputs of clocking blocks beside these functions, and a sampled-value function as the argument.

## What stops today

| Form | Report | Tests of kirimasim-tests it stops first |
| --- | --- | --- |
| A sequence or property on more than one clock (16.13) | `a multiply clocked property` | 13 |
| `$future_gclk`, `$rising_gclk`, `$falling_gclk`, `$steady_gclk`, `$changing_gclk` (16.9.4) | `sampled operand of this form` | 7 |

slang already refuses what 16.13 makes illegal: operators other than `##0` and `##1` between clocks, sequences with an empty match beside another clock, `triggered` on another clock, and an assertion without a unique leading clock (16.16). The global clocking itself and the past functions run since M1.

## One engine, more than one clock

The engine takes a step at each clock event of a property. With several clocks it takes a step at each **instant**: a time step in which at least one of the clocks ticks. Each part of the program knows its clock and waits while that clock does not tick. This is the rewriting of F.5.1, carried out as the property runs:

| Part, on clock `c` | At an instant without a tick of `c` | At a tick of `c` |
| --- | --- | --- |
| Boolean, match item, `if`, `case`, a synchronous abort | Stays as it is | As today |
| `nexttime`, `always`, `s_eventually`, `until` | Stays as it is | As today |
| `##0` to a part on another clock | — | The part begins at this instant, and waits for its own tick (16.13.1) |
| `##1`, `\|=>`, `#=#` | — | The next part begins at the next instant, whatever clock ticks (F.3.4.3.3) |
| `and`, `or`, `not`, `implies`, `iff` | Each operand by itself | Each operand by itself |

```text
              @(posedge c) a ##1 @(posedge d) b
 instants     1     2     3     4     5
 c ticks      ▲           ▲           ▲
 d ticks            ▲     ▲     ▲
              a ──▶ b                          an attempt of instant 1: b at 2
                          a ────▶ b            an attempt of instant 3: b at 4, not at 3
```

An attempt begins at each tick of the leading clock (16.16.1), and queued and `expect` attempts as in M3. With one clock, every instant is a tick, so that nothing changes for a property of today.

- **Clocks that tick in one time step are simultaneous.** The step in the Observed region takes all ticks since the last one.
- **`matched`** keeps the matches of its sequence until the first tick of the reading clock after them (16.13.5). `triggered` is the match of the same instant.
- **Sampled value functions** without a clock take the clock of the part they stand in (16.9.3, 16.14.7).

## The future functions

`$future_gclk(e)` is the sampled value of `e` at the next tick of the global clock (16.9.4). A property that uses such a function takes its step later:

```text
 clock of the property   ▲ t                                         ▲
 global clock            ▲ t                  ▲ t'                   ▲
 Observed at t           keep the sampled values, the disable condition and the new attempts
 between t and t'        a disable or a kill reaches only what did not end at t
 Observed at t'          the step of t: kept values, and the samples of t' for $future_gclk
 Reactive at t'          the actions
```

`$rising_gclk(e)` and the others are the comparisons of 16.9.4 on these two values.

## SIR

- The program of `$assert.property` gets the form `(clk N p)`: `p` is on clock `N`. Clock 0 is the leading clock, that of operands 1 and 2. The others are pairs of a clock and an event at the end of the operands, as operands 1 and 2.
- A property with future functions gets the operand `future`, the event of the global clock, and pairs of a sampled slot and the slot that keeps its value.

Both are added to format 1 by the rule of SIR_SPEC section 1. A design without these forms has the same SIR as before.

## Amendments

ASSERTION_COVERAGE_SPEC (a section "Several clocks", and the future functions in "Global clocking"), SIR_SPEC 5.12, SCHEDULER_SPEC (instants), and UNSPECIFIED_BEHAVIOR L (clocks that tick more than once in a time step).

## Tests

- `tools/gen_sva_multiclock_matrix.py`: pair of clocks (unrelated, one a multiple of the other, edges in one time step) × operator that crosses the clocks × form of the clocks (written, flowing, named) × `matched` and sampled value functions. The expected output comes from the rewriting of F.5.1 over the instants in `tools/sva_oracle.py`, which shares no code with the engine.
- The future functions: form × clock of the property × `disable iff` and `$assertkill` between the two ticks.
- Mutants of the wait, the instant after `|=>`, `matched`, the leading clock and the kept values.

## What stays outside

- Several clocks in a property whose clock is not given by static storage, as today for one clock.
- Asynchronous `accept_on` and `reject_on`, recursive properties, and `output` and `inout` local variable arguments (M6).

## Questions

1. **Rewrite the program, or give the parts a clock.** F.5.1 adds `!c[*0:$]` before every Boolean. Recommended: **give the parts a clock.** The residuals stay as small as those of one clock.
2. **`if (b) p else q` where `q` is on another clock.** F.3.4.3.4 lets `q` begin before `b` is read, and 16.13.2 says that it begins at or after that tick. Recommended: **16.13.2.** The two differ only after another clock.
3. **Clocks that tick at different moments of one time step.** Recommended: **simultaneous**, if the ticks come before the same Observed region. Assertions see one sampled value for the whole time step.
