# P16 M3: assertions started by procedures

[日本語](p16-m3-procedural-assertions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved on 2026-12-24** with the recommended answer to each question, under the maintainer's approval of recommended options of that day. It is M3 of [P16](p16-assertions-language-plan.md) and stands on the [clocks of M1](p16-m1-property-clocks-proposal.md). Clauses are those of IEEE 1800-2023.

## What stops today

| Form | Example | Clause | Tests |
| --- | --- | --- | ---: |
| Concurrent assertion in a procedure | `always @(posedge clk) if (en) assert property (a \|=> b);` | 16.14.6 | 21 with `expect` |
| `expect` | `expect (@(posedge clk) ##[1:9] done) ok = 1; else ok = 0;` | 16.17 | |
| A sequence in an event control | `@(handshake) n++;` | 9.4.2.4 | 5 |
| `triggered` of a sequence in a procedure | `wait (handshake.triggered);` | 16.13.6 | 11 |
| `$inferred_clock`, `$inferred_disable` | `property p(event c = $inferred_clock);` | 16.14.7 | Few alone; checkers need them |

The counts are first blockers in kirimasim-tests.

## One idea: who starts an attempt

A static property starts one attempt at each tick of its clock. Every form above uses the same property on the same clock, and only the start or the end differs:

| Form | Starts an attempt | At the end of an attempt |
| --- | --- | --- |
| Static assertion (today) | Each tick | The pass or fail action |
| Procedural assertion | Each **matured instance**, at the next tick or the tick of this time step | The pass or fail action |
| `expect` | One instance, at the next tick | The waiting process goes on with its pass or fail statement |
| Sequence in an event control or `triggered` | Each tick | Each match triggers a hidden event of the sequence |

So the engine gets one new input, the list of instances to start at this tick, and the front end one new kind of property record.

```text
procedure reaches the assertion        Observed                     tick of the clock
  instance {const and automatic  ──▶  matures (or was flushed) ──▶  an attempt starts
            values}                    in the matured list           with these values
```

## The rules

- **Queue.** Each process has a queue of pending instances. It is emptied where the queue of deferred assertion reports is emptied already: the process resumes from an event control or a `wait`, `always_comb` or `always_latch` starts again, or the outermost scope is disabled (16.14.6.2). `disable` of the assertion removes its instances only.
- **Maturing.** Observed first matures what is pending, then evaluates the properties whose clock ticked. An instance that matures later in a time step in which its clock has ticked starts at once, alone.
- **Values.** Automatic variables and `const'(…)` keep the value of the moment the assertion was reached (16.14.6.1). They become variables of the attempt, as local variables of the property are, with a value from the start. Everything else is sampled as in a static assertion. Actions read the same values.
- **Clock.** Written, or inferred from the procedure (16.14.6 a to c), or the default clocking. The inference is the one that sampled-value functions use today.
- **`expect`** matures its instance at once and starts at the next tick, never at the current one. The process waits until the attempt ends, and continues in Reactive for a program and in Active otherwise, after the Observed region.
- **A sequence as an event** is a detector that runs from time 0, one per sequence instance with the same arguments and scope. `@(s)` waits for the hidden event, and `s.triggered` is true from the match to the end of the time step, which is what `triggered` of a named event is (15.5.3).

## Where it is decided

| Part | Place |
| --- | --- |
| The record and its clock | `Lowerer::lowerProperty`, for a static and a procedural assertion, `expect` and a detector |
| Captured values | One function that turns an automatic variable or `const'` in a predicate into a variable of the attempt |
| Queue and maturing | `src/kernel/assertion.cpp`; the flush points stay in the one place that flushes deferred reports |
| Start with values | `PropertyEngine::step`, with a list of starts in place of a flag |

SIR gets the property kinds `queued`, `expect` and `detect`, and the statements `$assert.queue` and `$assert.expect`. Native code calls the VM for a procedure that holds one of them.

**Amendments:** SIR_SPEC 5.12, SCHEDULER_SPEC (the queue and its flush points; when a sequence event resumes a process), ASSERTION_COVERAGE_SPEC ("Assertions started by procedures"), RUNTIME_ABI if a process with a queue runs natively.

## Tests

- `tools/gen_procedural_assertion_matrix.py`: procedure × condition (`if`, `case`, a loop with an automatic index and with `const'`) × directive × clock (inferred, written, default) × a glitch in the time step. Cells without a glitch compare with the static property that 16.14.6 makes equal; the others with a model of the queue.
- `tools/gen_expect_matrix.py`: place (task, class method, `fork` branch, `program`) × property × pass and fail; sequences as events and `triggered`, against `tools/sva_oracle.py` from the next tick.
- Mutants of the queue, the flush points, the captured values and the start.

## Order of the steps

1. The engine's list of starts, `$assert.queue`, and assertions in `always` and `initial` procedures.
2. Captured values and actions that read them.
3. Sequences as events and `triggered`.
4. `expect`.
5. `$inferred_clock` and `$inferred_disable`.

## What stays outside

- Concurrent assertions in class methods, which 16.14.6 leaves to a procedure of a module.
- Captured values of types that are not integral. They are reported as unsupported.
- Checkers, which are M4 and use all five steps.

## Questions

1. **One engine with a list of starts for every form.** Recommended: **yes.** Separate mechanisms for `expect` and for sequence events would repeat the rules of evaluation.
2. **Captured values as variables of the attempt.** Recommended: **yes.** The engine keeps a valuation for each attempt already.
3. **A detector runs only if the design uses the sequence as an event or reads `triggered`.** Recommended: **yes**, so other designs pay nothing.
4. **`disable iff` that reads an automatic variable.** 16.12 reads the condition as it is now, and the variable may be gone. Recommended: **unsupported**, reported at the condition.
