# P16 M6: asynchronous aborts, recursive properties, output arguments

[日本語](p16-m6-aborts-recursion-proposal.ja.md) · Written 2026-12-24. Approved on 2026-12-24 with every recommendation below. Part of the [P16 plan](p16-assertions-language-plan.md).

## What stops today

| Form | Report | Tests of kirimasim-tests it stops first |
| --- | --- | --- |
| `accept_on`, `reject_on` (16.12.14) | `asynchronous accept_on or reject_on` | 10 |
| An `output` or `inout` local variable argument of a sequence (16.8.2) | `an output or inout local variable argument` | 5 |
| A recursive property (16.12.17, F.7) | `a recursive property` | 3 |

slang already refuses what these clauses make illegal: a recursive instance without an advance in time, under `not` or a strong operator, or with `disable iff`; arguments against restriction 4; local variables and sequence methods in an abort condition.

## Asynchronous aborts

`accept_on(x) p` looks at the sampled value of `x` in every time step, and not only where the clock ticks:

```text
 time    10    13    17    20    30
 clk     ▲                 ▲     ▲
 x       0     0→1   1→0   0     0
 sampled 0     0     1     0     0
 attempt ●───────────✕                  accept_on: the property holds at 17
```

A change is seen in the time step after it, as for every sampled value (16.5.1). A pulse inside one time step is not seen.

- The kernel reads the conditions of a property when a time step opens and its inputs have been sampled, but only while an attempt is live. If one of them is true, the property takes a step in Observed, at which no clock ticks. A tick in the same time step needs no other one.
- In that step only the aborts look at their condition. Everything else waits for its clock, as in a [property on several clocks](p16-m5-several-clocks-proposal.md).
- An operand after `|=>` begins at the next time step, and not at the next tick (F.5.1). An abort around it sees the time steps between the two.
- The outermost condition wins in one time step, and an abort wins over the end of the property in it (16.12.14). An attempt that an abort decides runs its action in that time step.

## Recursive properties

F.7 gives the meaning by unfolding: the property is what all its finite unfoldings have in common. The engine unfolds as the attempt runs:

```text
 property prop_always(p); p and (1'b1 |=> prop_always(p)); endproperty

 (prop 0 (pand (weak (b 0)) (novl true (rec 0))))
     ▲                                    │
     └────────────────────────────────────┘ begins again, one tick later
```

- `(prop N P)` names the property `P`, and `(rec N)` inside it begins `P` again. The verifier demands an advance of at least one tick between them, so that every step ends.
- An attempt keeps only what it still has to check. `prop_always` stays the same residual at every tick, whatever the number of attempts.
- **Arguments.** An instance of the same property with the same arguments becomes `rec`. Restriction 4 lets a recursive instance pass its formals in another order or a value without formals, so that a finite number of versions exists, and each becomes a `prop` of its own.
- **Local variable arguments** get their new values from the old ones all at once: `fib(b, a + b, n - 1)` reads `a` and `b` of the caller.

## Output and inout arguments

In a sequence `s(local inout int v)` the formal is a variable of the instance. It begins with the value of the actual (`inout`) or with none (`output`). At each match, its value goes to the actual, a local variable of the caller, and flows on with that match (16.8.2). The [local variables](../spec/ASSERTION_COVERAGE_SPEC.md) of today already do both parts: the instance is a scope, whose last item assigns the variable of the caller.

## SIR

Format 1 gets four words, by the rule of SIR_SPEC section 1: `(aaccept K P)` and `(areject K P)`, `(prop N P)` and `(rec N)`. A design without these forms has the same SIR as before.

## Amendments

ASSERTION_COVERAGE_SPEC (a section "Asynchronous aborts, recursion and output arguments"), SIR_SPEC 5.12, SCHEDULER_SPEC (the step of a time step without a tick) and UNSPECIFIED_BEHAVIOR L21 (when an abort is decided).

## Tests

- `tools/gen_sva_abort_matrix.py`: `accept_on` and `reject_on` × place in a property × nesting × form of the condition, on one clock and on two, over a trace whose condition changes between ticks, at a tick, and for one time step. The expected output comes from `tools/sva_oracle.py` over the time steps.
- `tools/gen_sva_instance_matrix.py`: recursive forms, which the oracle unfolds to the length of the trace, with arguments that stay, change places and take new local values, mutual recursion, and aborts inside; and `output` and `inout` arguments × form of the sequence.
- By hand: both in procedures, checkers, `expect`, packages, interfaces and generate loops.
- Mutants of the time step without a tick, the order of nested aborts, the restart, the new values and the assignment at the match.

## What stays outside

- An asynchronous abort beside a function of the next global tick, whose steps are taken later, and one in an assumption on free variables.
- A recursive property that takes its arguments in more than two forms, as in a rotation of three. slang expands a recursion once, and the third form is not in its model.
- `local input` arguments of a recursive property whose other arguments change, and a default argument there that reads another argument.

## Questions

1. **When an abort is decided.** Recommended: **in the time step in which the sampled condition is true**, also between ticks, with its action. This is the reading of 16.12.14, "at the granularity of the simulation time step".
2. **Unfold in front or in the engine.** Unfolding in front needs a limit. Recommended: **in the engine**, without one.
