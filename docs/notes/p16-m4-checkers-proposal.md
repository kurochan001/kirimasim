# P16 M4: checkers

[日本語](p16-m4-checkers-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved on 2026-12-24** with the recommended answer to each question, under the maintainer's approval of recommended options of that day. It is M4 of [P16](p16-assertions-language-plan.md) and uses the [procedural assertions of M3](p16-m3-procedural-assertions-proposal.md). Clauses are those of IEEE 1800-2023.

## What stops today

Every checker instance is reported as unsupported, in a module and in a procedure. It is the first blocker of 104 kirimasim-tests tests, more than any other form of P16. About 20 of them have free variables (`rand`).

## Result of steps 1 and 2 (2026-12-24)

Checkers run in every place of the matrix, with the design below. Two points came out of the work:

- A typed formal in an event control is a cast of its actual. A cast that keeps every value has the changes of its operand, so an event control looks through it, in modules too (`Lowerer::keptValue`). One from a 4-state type to a 2-state type does not keep them, and its own changes count.
- slang gives each element of an array of checker instances the whole actual. Whether 17.3 asks for a slice, as with modules, is not confirmed.

## Result of step 3 (2026-12-24)

Free variables run as "Free variables" below says, with two parts left out:

- **The constraint solver above 12 bits** (step 3 of the search). Up to 1,024 draws take its place, so that a value that few of the possible ones satisfy is seldom found. Its predicates read sampled values, which the constraints of `std::randomize` cannot name yet.
- **Enumerations.** Whether a free variable of an enumeration can take a value without a name is not confirmed. They are reported as unsupported.

Three rules were made exact while the tests were written: the first time step keeps the initial values (17.7), an assumption with a `const'` cast or an automatic variable is in no set, and the sets that share an assumption are solved together.

## What a checker is made of

| Part | Rule | What runs it already |
| --- | --- | --- |
| Input arguments | The actual replaces the formal (17.3, F.4.2) | slang binds the body with the actuals |
| Output arguments | A variable of the checker, and a continuous assignment to the actual, in Reactive (17.3) | Output ports |
| Variables, functions, generate blocks | One copy for each instance, also for an instance in a procedure (17.3) | Module members |
| `initial`, `always_comb`, `always_latch`, `always_ff`, `final`, `assign` | Run in Reactive; nonblocking assignments update in Re-NBA (17.7.3) | Programs |
| Expressions of `always_ff`, except those of its event control | Sampled (17.5) | `$sampled` |
| Static assertions of a static instance | As if they stood at the instance (17.3) | Assertions of a module |
| Static assertions of an instance in a procedure | Queued when the procedure reaches the instance (17.3) | `$assert.queue` of M3, and deferred assertions |
| Inferred arguments | Clock and disable condition of the place of the instance (17.4) | M3 |
| `rand` variables | Random values that keep the `assume` properties true (17.7.2) | Nothing; step 3 |

```text
        Active                Observed              Reactive               Re-NBA
design  clk rises ─────────▶  properties step  ──▶  checker always_ff  ──▶ checker
        module always_ff      s.triggered is set    reads s.triggered      variables change
```

## Design

- **An instance of its own.** A checker instance becomes a row of the SIR instance table with the new kind `Checker`, below the instance that holds it. Its processes run in the Reactive region set because of the kind, as those of a program do. A program ends the simulation when its `initial` procedures end; a checker does not.
- **One walk.** `declareScope` and `lowerScope` walk the body of a checker as they walk the body of a module. No statement or declaration gets a second implementation.
- **Sampled bodies.** In `always_ff` of a checker, a read of a static variable that the event control does not name goes to the sampled input of `$sampled`. The choice is made where a name is read, in one place, so that it holds for every expression.
- **An instance in a procedure.** Its variables and procedures are lowered once, as those of a static instance. Where the statement stands, the front end emits what it emits for each static assertion written there: an instance on the queue, with the values of automatic variables, or a deferred assertion. Instances inside the checker follow.
- **Names.** `%m`, hierarchical names, `$assertoff(0, top.c1)` and waveforms show the instance as a scope.

## Free variables

- **Start.** Every `rand` variable without an initializer gets a random value before time 0, drawn from the initialization generator of the checker instance (SYSTEM_TASKS 13.2). `rand const` keeps it.
- **Active.** A `rand` variable that nothing assigns, element by element for unpacked arrays and structures.
- **When.** In a time step with a clock event of the assume set, before Observed. With an empty assume set, once in each time step that reaches Observed.
- **How.** The solver looks for values with which no assumption fails in this time step, given the sampled values of everything else and the state of the pending attempts:

| Step | Rule |
| --- | --- |
| 1 | Draw values for all active variables. Keep them if no assumption fails |
| 2 | With at most 12 active bits, try every value, from a random one on |
| 3 | With more, find which truth values of the predicates let every attempt go on, and give the predicates with these truth values to the constraint solver, as `std::randomize` does |
| 4 | If nothing is found, keep the values of step 1. The assumption then fails, as 17.7.2 says |

The standard does not ask for a solution that exists to be found, nor for dead ends to be avoided (17.7.2).

## Amendments

SIR_SPEC (the instance kind, the assume set), SCHEDULER_SPEC (checkers in Reactive, when free variables change), ASSERTION_COVERAGE_SPEC (a new section), SYSTEM_TASKS 13 and UNSPECIFIED_BEHAVIOR K (the draws of free variables).

## Tests

- `tools/gen_checker_matrix.py`: place of the instance (module, interface, generate block, package checker, procedure, loop) × formal (value, sequence, property, event, untyped, default, inferred) × body (concurrent and deferred assertion, `always_ff`, `always_comb`, `assign`, output, nested checker). The expected output comes from the model of M3 for assertions, and from a model of sampled reads and Re-NBA updates for procedures.
- Free variables: the values are checked against the assumptions, not against a fixed output.
- Mutants of the region, the sampled reads, the queue of a procedural instance and the assume set.

## Order of the steps

1. Static instances: the kind, the walk, outputs, sampled bodies, inferred arguments.
2. Instances in procedures.
3. Free variables.

## What stays outside

- Free variables that are not integral, and an assume set whose predicates call functions that the constraint solver cannot read. They are reported as unsupported.
- Code coverage and VPI objects of checkers.

## Questions

1. **A kind of instance, or a scope of the instance around it.** Recommended: **a kind of instance.** The region of a process, the draws and the static initialization follow the instance already.
2. **Where a deferred assertion of a static instance runs.** 17.3 treats it as if it stood at the instance, and 17.7.3 puts what is sensitive to changes in Reactive. Recommended: **at the instance**, in Active for a module, as 17.3 is the rule about assertions.
3. **Search before the solver.** Recommended: **yes.** Most free variables are a few bits, and builds without a solver can run them.
4. **Free variables of a set without a solver and with more than 12 bits.** Recommended: **draw 1,024 values**, then keep the last. No error, as the standard allows an attempt without a solution.
