# P16 M2: `let` in every scope, events as values, `wait_order` — proposal

[日本語](p16-m2-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-19. Base `d7873163a`. Status: **approved on 2026-12-19**, with the recommended answer to each question. It covers milestone M2 of the [P16 plan](p16-assertions-language-plan.md), which the [plan to reduce the Unsupported results](unsupported-reduction-plan.md) moved to right after 0.7.0. This note leaves `docs/spec/`, the code and the tests unchanged. The wording proposed below goes into `docs/spec/` with the specification commit of M2, before its code. Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim 0.7.0 (`2171f3d25`) for today's behaviour.
- A prototype: the base with about 25 changed lines in `front` and the SIR verifier, and slang with three local corrections. It is not committed. It served to find out what the work is and is not the implementation.
- The 155 tests of kirimasim-tests (`c4e6f66d7`) that stop first on a form of M2, and small probes written for this note.
- Icarus Verilog 14.0 (devel) and Verilator 5.054, by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

| Part | Today | With the prototype | What is left to do |
| --- | --- | --- | --- |
| `let` | Runs in packages, the compilation unit and blocks; refused in modules, interfaces and generate blocks | 92 of 93 tests pass | One line in the front end, three corrections of slang, and the declaration inside a clocking block. The last test needs checkers (M4) |
| Events as values | Class properties take an assignment; everything else is refused | 57 of 57 tests pass | The rule below in one place, the few forms the prototype left, and the matrix |
| `wait_order` | Refused | not prototyped (5 tests) | A wait instruction of SIR and a record in the kernel |

- **`let` equals the expression written in place**, after four substitutions that 11.12 asks for. The plan left this open; section 1 answers it.
- **An event variable holds a reference to an event**, as a class variable holds a handle. Assignment, comparison, arguments and returned values need no new SIR instruction.
- **`wait_order` cannot be rewritten as a loop of `@`.** Two triggers in one time slot would be lost. It needs an instruction that counts each trigger at the moment it happens.

## 1. `let`

### What the standard says (11.12)

- A `let` is a template: each use is replaced by its body, with the actual arguments in place of the formals. The result stands in parentheses, so the width of the context still reaches into it.
- Names in the body that are not formals are looked up from where the `let` is declared. Names in the actuals are looked up from where it is used.
- A typed formal first casts its actual to that type. The type is `event` or one that 16.6 allows.
- Sampled-value functions in the body take their clock from the place of use.
- A `let` may be declared in a module, interface, program, checker, clocking block, package, compilation unit, generate block, block or subroutine. It may not be recursive, and cannot be used through a hierarchical name.

### Is it equal to the expression written in place?

**Yes, in every cell tried**, when the expression in place is written with the four rules above: parentheses, a cast for each typed formal, the names of the declaration's scope, and the clock of the place of use. slang makes that expression itself, so kirimasim never sees a `let` in a use. The examples covered packages, the compilation unit, modules, interfaces, generate blocks, blocks, fork branches and programs. They gave equal results in the VM and natively.

The front end refuses only the **declaration**, in the list of a scope's members. Passing over it is enough: a declaration has no effect of its own.

### What the tests found in slang

Once declarations pass, 5 of the 93 tests stop on three defects of slang. Both the pin and its upstream base have them. Each is filed, and each was corrected locally in a few lines for the prototype:

| Issue | Defect | Tests |
| --- | --- | ---: |
| [#292](https://github.com/kurochan001/kirimasim/issues/292) | A formal inside an argument of an argument (`dbl(inc(y))` in the body of another `let`) is lost without a diagnostic | 4 |
| [#293](https://github.com/kurochan001/kirimasim/issues/293) | A `let` in a class method cannot read the class's properties or `this` | 0 |
| [#294](https://github.com/kurochan001/kirimasim/issues/294) | A `chandle` formal is accepted, which 16.6 does not allow | 1 |

For #293 the local correction covers a property read by its name; `this.k` in the body still needs its own.

### The rule proposed

- `front` passes over a `let` declaration in every scope, and lowers a use as the expression that slang gives.
- The three corrections enter the slang pin as patches of the fork, each with a kirimasim test (CLAUDE.md, "Patches to slang"). Their reports to slang are held, as for the other patches.
- A `let` declared in a clocking block (14.3) is accepted in the same way; today "this clocking block member" is refused.

## 2. Events as values

### What the standard says (6.17, 15.5.3, 15.5.5)

- Assigning one event variable to another makes both name the same event. A trigger through either wakes the processes waiting through either.
- An assignment affects later waits only. A process already waiting stays with the event it waited for.
- Assigning `null` ends the variable's link to its event. Triggering a null event does nothing, waiting for one is undefined, and its `triggered` is false.
- Events are compared with `==`, `!=`, `===` and `!==`, with each other and with `null`. As a condition, an event is 0 when null and 1 otherwise.

### Today

Class properties of type `event` already follow the first rule, as UVM needs. The same assignment in a module is refused. This is the container dependency that the [survey](p16-survey.md) found and CLAUDE.md forbids.

### The rule proposed

An event variable holds a reference to an event or null. The reference is read when an expression reads the variable, and replaced when the variable is written. Everything follows from this:

| Operation | Meaning |
| --- | --- |
| Read, assign, `output`/`inout`/`ref` arguments, returned value, `?:`, member of a structure, element of a fixed array | The reference is copied. The event itself is never copied |
| Nonblocking and delayed assignment | The reference is taken when the statement runs, and written in the NBA region or after the delay |
| `==`, `!=`, `===`, `!==`, `case`, `inside`, whole structures and arrays with events in them | Whether both refer to the same event, or both are null |
| `if`, `while`, `?:`, `!` | Whether the reference is not null |
| `->`, `->>`, `@`, `wait_order` | Act on the event referred to when the statement runs |
| `triggered` | That of the event referred to at each evaluation. `wait (e.triggered)` is evaluated again when `e` is triggered and when `e` is assigned (15.5.3) |
| A read in `always_comb`, `@*`, a continuous assignment or `wait` | Makes the variable one of the inputs. Assigning it evaluates the process again; triggering its event does not |

- **`@(e)` stays the wait for a trigger of `e`**, and is not a wait for a change of the variable.
- **A null event:** `@` on one ends the run with the error of today, "wait on a null event". The standard leaves the outcome undefined and allows a warning; an error names the place, where a silent wait for ever would not.
- **One place:** the front end reads an event in one function and writes it through the same places as any other variable. The special branch for class properties goes away. No other tier changes: SIR's `load`, `store`, `eq`, `ne` and the like take the type `event`, and the verifier learns that.

The prototype ran 45 combinations of place and operation, each as a small module. 36 gave the expected result in the VM and natively. The other 9 stopped with a diagnostic; the table says where each one goes:

| Form | Proposed place |
| --- | --- |
| `!e`; an event as the subject of `case`; a function that returns a structure containing events; arrays of events in a class | M2 |
| Dynamic arrays, queues and associative arrays with events as elements or keys (25 tests of kirimasim-tests) | With the other values and keys of containers, in step 5 of the [reduction plan](unsupported-reduction-plan.md) (question 2) |
| `%p` of an event | Not proposed: the standard gives no form for it |

## 3. `wait_order`

### What the standard says (15.5.4)

- The process waits until the events trigger in the written order. It fails when one of the events still to come is triggered too early.
- An event that had its turn may trigger again without harm.
- Only the first event may be satisfied by having been triggered earlier in the same time slot.
- On a failure the `else` statement runs; without one, `$error` is called.

### Why it is not a loop of `@`

Suppose a process runs `->a; ->b; ->c;` without a pause. A process in `@a` is made ready by the first trigger and runs only later, when `b` and `c` have passed. The probe `->a; ->b; ->c;` woke only `@a` in a chain of three waits, in kirimasim and in Icarus Verilog. `wait_order(a, b, c)` must succeed there: the events did trigger in order.

UNSPECIFIED_BEHAVIOR D9 already decides that several events at one time follow the order in which they were triggered. So the position has to move at each trigger, inside the kernel, and not when the process runs.

### The rule proposed

When the statement runs, the kernel takes the events that the list refers to, in order. A later assignment to an event variable changes nothing for this wait. It then keeps one position, starting at the first event:

| What happens | Effect |
| --- | --- |
| The first event was already triggered in this time slot | The position moves to the second event at once |
| The event at the position triggers | The position moves by one. One trigger moves it once, also when two entries of the list refer to one event |
| An event that had its turn triggers | Nothing, also when it stands again later in the list |
| Another event of the list triggers | The wait fails |
| The position passes the last event | The wait succeeds |

- **Going on:** on success or failure the process is made ready as `@` would make it, in the same time slot. The statement of the action block then runs as part of the process.
- **No suspension** when the list holds one event and it was already triggered.
- **Failure without `else`:** calls `$error` at the place of the statement, with the message `wait_order failed`. The text is a rule of this project, as `Assertion failed` is for assertions (SYSTEM_TASKS 10.1).
- **A null event in the list:** the same error as `@` on a null event.
- **`disable` and killing the process** end the wait like any other.

Two points here are readings of ours, as the standard is silent: an event listed twice, and two entries that refer to one event after an assignment. Question 3 asks for them.

Neither Icarus Verilog nor Verilator supports `wait_order`, so the matrix's model of 15.5.4 is the only reference.

### The instruction

A new terminator of SIR, beside the other waits of SIR_SPEC 7.2:

```text
wait.order e1, e2, …, en, done, failed
```

`done` and `failed` are the blocks that follow a success and a failure. SIR format 1 allows a new instruction when no existing document changes (approved 2026-12-02). Processes that contain it run in the VM at first, as those that store into event variables do today. The runtime ABI then needs no new entry.

## Proposed specification text

### SCHEDULER_SPEC 9.4: in place of the last bullet

> - **Event variables (15.5.5; P16 M2):** an event variable holds a reference to an event, or null. Assignment, arguments, returned values and members copy the reference. `==`, `!=`, `===` and `!==` compare references, and an event used as a condition is 0 only when null. A wait keeps the event it was registered with; a later assignment to the variable does not move it. `->>` takes its event when the statement runs. Reading an event variable in an expression makes the variable, not its event, an input of `always_comb`, `@*`, a continuous assignment and `wait`; `triggered` depends on both.
> - **Null events:** `->` and `->>` have no effect and `triggered` is 0. `@` and `wait_order` on a null event end the run with a run-time error of the design (the standard leaves the outcome undefined; rule of this document).
> - **`wait_order` (15.5.4; P16 M2):** the events of the list are taken once, when the statement runs. The wait keeps a position in the list, and each trigger moves it at the moment of the trigger, before any process runs. The first event is satisfied also by a trigger earlier in the same time slot. The trigger of the event at the position moves the position by one; the trigger of an event already passed has no effect, also when the list names it again; the trigger of any other event of the list makes the wait fail. Success or failure makes the process ready as `@` does. A failure without `else` calls `$error` with the message `wait_order failed` (rule of this document).

### SIR_SPEC

> **3.2.1**, replacing the last sentence of the first item: They become null when null is assigned (15.5.5) and when a null reference is copied into them. Reading an element of an array that does not exist gives null (Table 7-1).
>
> **5, "Events" row**, added: `eq` and `ne` take operands of type `event` and compare references.
>
> **7.2**, new row: `wait.order events, done, failed` | `wait_order`. One or more operands of type `event`, taken when the instruction runs. Goes to `done` when they trigger in order and to `failed` otherwise (SCHEDULER_SPEC 9.4). Neither block has arguments.

`sir-v1-contract.txt` gains the line of `wait.order`.

### UNSPECIFIED_BEHAVIOR

> **D9**, `wait_order` row: phase P16, "in force (SCHEDULER_SPEC.md 9.4)".
>
> **D9**, new row: an event named twice in a `wait_order`, or two entries that refer to one event: one trigger moves the position once, and a trigger of an event already passed is ignored | — | 15.5.4 | P16.
>
> **D9**, new row: `@` and `wait_order` on a null event are a run-time error | — | 15.5.5.2 | P16.

### CODEGEN_SPEC and TEST_SUITE

> **CODEGEN_SPEC:** a body that contains `wait.order` or stores into an event variable runs in the VM (P16 M2).
>
> **TEST_SUITE**, new section "P16 M2 matrices": the three generators of "Tests" below, with their axes and oracles.

RUNTIME_ABI: no change. The plan had named service 9; its entries already take event references.

## Tests

Three generators, each with `--check` in CTest. Every cell runs in the VM, with `--tier=native` and from saved SIR, and the three outputs must equal the oracle's.

- **`gen_let_matrix.py`:** place of the declaration (package, compilation unit, module, interface, program, generate block, block, subroutine, class method, clocking block) × use (continuous assignment, procedure, assertion, function) × arguments (none, untyped, typed, default, a call with a side effect, another `let` two levels deep) × body (names of the declaration's scope hidden at the use, width from the context, `$past` and `$rose`). Oracle: the same module with the expression in place, written by the generator with the four rules of section 1.
- **`gen_event_value_matrix.py`:** place (module, interface, package, class property, static property, automatic, structure member, array element with constant and run-time index, element that does not exist) × operation (the table of section 2) × waiter (`@` before and after, `triggered`, `always_comb`) × null. Oracle: a small model of references and waiters in the generator.
- **`gen_wait_order_matrix.py`:** lists of 1 to 4 events, with repeats and merged variables × every order of triggers up to length 5 × triggers in one time slot or in several × the first event triggered before the statement × with and without `else` × `disable` during the wait. Oracle: a model of 15.5.4.

Two lines of `tests/cli/unsupported_matrix.stderr` expect today's refusals of `let` and `wait_order`. They change in a commit of their own that needs `Approved-by`.

## Speed

- No design without these forms may slow down: the counts of PerfCount stay as they are, and the benchmarks of PERFORMANCE 5 keep their gates. A trigger of an event with no `wait_order` on it must do no more work than now.
- Recorded for this milestone: a `wait_order` of 4 events against the same order checked by hand with a counter, and an event read through a merged variable against a direct one.

## Steps

1. The specification commit, with the text above.
2. The three slang patches and the new pin. The maintainer approves the pin update, as each time.
3. `let`, with its matrix.
4. Events as values, with their matrix. The old branch for class properties goes away in the same commit.
5. `wait_order`, with its matrix.
6. The count of kirimasim-tests before and after, the reference manual and P1_SUPPORT. P1_SUPPORT 116 already says wrongly that `randsequence` is not implemented, and is corrected with M7.

## Result (2026-12-19)

- Of the 155 tests that stopped first on a form of M2, 154 pass.
- With M2 and M7 together, kirimasim-tests (`c4e6f66d7`, 22,863 tests) went from 19,700 to 19,891 passing and from 2,431 to 2,240 Unsupported. 731 fail.
- The median user time of seven runs (macOS arm64, release build, VM):

| Program | With the form | By hand |
| --- | ---: | ---: |
| 200,000 times `wait_order` of 4 events; by hand, `@` on each event in turn | 0.089 s | 0.095 s |
| 1,000,000 triggers seen through a merged variable; by hand, the event itself | 0.148 s | 0.150 s |

- The programs of `bench/` take 0.992 to 1.014 times the user time of 0.7.0, which is the noise of the measurement. The counts of PerfCount did not change.
- The [record of the pin](slang-93c005b9-update.md) describes the three patches of slang.

## Questions for the maintainer

**Answered on 2026-12-19:** (a) to all five.

1. **The slang patches for #292, #293 and #294.**
   - (a) Correct all three on the fork and update the pin as the first step of M2. **Recommended.**
   - (b) Leave them out. `let` then runs everywhere, and 5 tests stay open.

   Grounds: #292 drops part of an expression and only kirimasim's own check stops the run. All three were tried and are a few lines each.
2. **Events in dynamic arrays, queues and associative arrays.**
   - (a) Leave them to the work on container elements and keys. **Recommended.**
   - (b) Include them in M2.

   Grounds: the missing part is in the containers and not in the events. The same work serves other element types, and the 25 tests are counted there.
3. **`wait_order` with a repeated event.**
   - (a) A trigger of an event already passed is ignored, also when the list names it again; one trigger moves the position once. **Recommended.**
   - (b) Such a trigger fails the wait when the event also stands later in the list.
   - (c) Refuse a list that names an event twice.

   Grounds: 15.5.4 says that an event that occurred in order may occur again. (b) makes that false for such lists. (c) cannot see variables merged at run time.
4. **`@` on a null event.**
   - (a) Keep the run-time error, for `wait_order` too. **Recommended.**
   - (b) Warn and wait for ever.

   Grounds: (a) is what class properties do today, and it shows the mistake where it happens.
5. **The message of a failure without `else`.**
   - (a) `wait_order failed`. **Recommended.**
   - (b) A text that names the event that came too early. The instruction would have to carry that result.

## Not proposed now

- A concurrent assertion clocked by a named event, `@(e)`: P16 M1.
- `let` in a checker: P16 M4.
- `wait.order` in native bodies. It can follow if a design needs the speed.
- `e && x`. slang refuses a logical operator on an event. 15.5.5.3 lists the operators for events and `&&` is not among them, though it speaks of a Boolean test. Verilator accepts it.

## Not confirmed

- That `this` inside a `let` of a class method can be corrected in slang without a change of its API.
- Whether a process that stores into an event variable and now runs in the VM slows any design of the benchmarks. None of them was searched for such stores.
- How the waveform shows an event after a merge, beyond reading the code: each variable follows the event it refers to at the end of the time slot.
- The results on Linux.

## Approvals this proposal needs

1. The specification text above, with the answers to the questions.
2. The slang patches and the pin update, when they are ready (question 1).
3. The change of the two expected lines of `unsupported_matrix.stderr`.
