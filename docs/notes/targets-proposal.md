# Step T, part 1: casts, parts of elements, and references into objects — proposal

[日本語](targets-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `e1a0c4bc5`. Status: **approved (2026-12-20)**. It covers five of the seven missing targets of step T in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md). Clauses are those of IEEE 1800-2023, in our own words.

On 2026-12-22, [#335](https://github.com/kurochan001/kirimasim/issues/335) revised the enum membership rule in this proposal. The current rule in [VALUE_SEMANTICS 7.4](../spec/VALUE_SEMANTICS.md) accepts an exact match to a declared item, including its X and Z bits.

**Follow-up (2026-12-21).** [Step T, part 2](composition-proposal.md#follow-up-work) now covers the remaining 752 combinations. At `22d04dedf`, none of the [9,750 cases](../VALIDATION.md#main-2026-12-21) were refused. The figures below describe the original part 1 proposal.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository.
- Verilator 5.054 and Icarus Verilog 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **`$cast` takes every type as its destination**, as a function and as a task. Today it takes class handles, and enumerations as a function.
- **A part of a member of an element** of a queue, dynamic array or associative array can be assigned: `q[0].m[3:0] = 5`.
- **A nonblocking assignment through a virtual interface** can be part of a concatenation and can wait for an event.
- **A property of an object can be a `ref` argument** with each of its elements and members, and also for a task that waits.
- **`std::randomize` of a member, an element or a property is an error by default**, as the standard does not allow it (question 3).
- The [composition test](composition-proposal.md) refuses 1,784 of its 9,750 combinations today, and 976 with the prototype. None gives a wrong result.
- Two targets are left for part 2: nonblocking assignments to class properties, which need a new kind of update in the kernel, and containers of structures that have array members.

## 1. What the standard says

- **`$cast` (6.24.2)** assigns a source to a destination of any data type. A function gives 1 or 0 and never reports an error, also not while compiling. A task that fails is a run-time error and leaves its destination as it was.
- **Which casts are valid:** for class handles, the three cases of 8.16. For other types, those that a static cast allows (6.22.4, 6.24.1), and for an enumeration only a value that is one of its items.
- **Selects (7.4.5, 7.5, 7.8, 7.10)** can name a part of any element, whatever array holds it.
- **Virtual interfaces (25.9):** nonblocking assignments and their timing controls reach the members as those of the interface itself.
- **References (13.5.2)** can name a variable, a class property, a member of an unpacked structure or an element of an unpacked array. Nothing excludes a task that waits.
- **`std::randomize` (18.12)** takes the names of variables. A select or a member access is not one.

## 2. Today

| Form | Today | Combinations refused | Tests of kirimasim-tests that stop |
| --- | --- | ---: | ---: |
| `$cast` to other types, and to an enumeration as a task | refused | 362 | 7 |
| A part of a member of an element | refused | 392 | 0 |
| A nonblocking concatenation, or `<= @(event)`, through a virtual interface | refused | 15 | 0 |
| An element of a property as a `ref` argument; any property for a task that waits | refused | 39 | 2 |
| `std::randomize` of a member, an element or a property | refused | 203 | 0 |

**Other simulators** on our own small programs:

| Program | kirimasim, prototype | Verilator 5.054 | Icarus Verilog 14.0 (devel) |
| --- | --- | --- | --- |
| `$cast` between integral types, reals and strings, and to an enumeration | works | the same results | no `$cast` |
| `$cast(e, 2.6)` with an item of value 3 | 1, and `e` is 3 | the same result | no `$cast` |
| `$cast` as a task that fails | a run-time error, and the run goes on | a run-time error that ends the run with code 1; with `+verilator+error+limit+10` it goes on | no `$cast` |
| `$cast` to an array, a queue or a structure | works | refused | no `$cast` |
| a part of a member of an element of a queue | works | the same results | refused |
| a nonblocking concatenation through a virtual interface | works | the same results | refused |
| `v.d <= @(ev) x`, and `v` changes before the event | writes the old instance | writes the new instance | refused |
| an element of a property as a `ref` argument of a task that waits | works | the same results | refused |
| the same, and the handle changes while the task waits | writes the old object | the same result | refused |

The standard decides the target of a nonblocking assignment when the statement runs (10.4.2), so the old instance is right.

## 3. The rules

- **`$cast` looks at the types first.** When the destination cannot take the type of the source, the cast fails. Both are still evaluated, once each, the destination's indices first.
- **A failed `$cast` as a task is reported, and the run goes on** with the destination as it was. This is the rule that SCHEDULER_SPEC 16.2 has for errors whose result the standard gives. Today a failed cast to a class handle ends the run (question 5).
- **A valid `$cast` assigns as the static cast does:** a real is rounded to the nearest integer, a wide value is cut, an integer becomes the characters of a string.
- **To an enumeration**, the value must be that of an item. A real is rounded first, so `2.0` is valid for an item of value 2, and `2.6` is compared as 3 (question 1).
- **Whole arrays and structures** are cast when they can be assigned (7.6). A fixed-size array cannot take a queue of another size: this is found at run time, with the error that an assignment gives.
- **A part of an element** follows the rules of a part of a variable. The index of the element and the position are evaluated once, and a position outside writes nothing.
- **Through a virtual interface**, the instance, the indices and the value are those of the moment when the statement runs. A later change of the handle does not move the update.
- **A reference into an object keeps the object.** It names the object that the handle held when the call began, also when the handle changes while the task waits.
- **A reference to an element that does not exist** writes nothing and reads the default value, as for other arrays.

## 4. Where the meaning is decided

| Function | What it decides | Who uses it |
| --- | --- | --- |
| `impossibleCast`, `failedCast` | whether the types alone make a cast fail, and what a failure does | every `$cast` |
| `captureTarget`, `storeTarget` | the target of a call that may write nothing ([#332](https://github.com/kurochan001/kirimasim/issues/332)) | `$cast`, `first`, `last`, `next`, `prev` |
| `placeOf` | what a target names, parts of elements included | every write |
| `storePlace` | the update of a place, through a handle and with a delay or an event | every assignment |
| `objectReference` | the reference to a property | `ref` arguments, mailbox methods, container methods, `std::randomize` |

One rule goes away in SIR. The verifier lists the instructions that may use the result of `object.ref`. With the prototype it is an ordinary reference. The VM already keeps what the references of a waiting task name, as it does for elements of queues. `codegen` and the kernel do not change.

## 5. What works with the prototype

| | Right | Refused, with a position | Not legal | Wrong |
| --- | ---: | ---: | ---: | ---: |
| Base | 6,383 | 1,784 | 1,583 | 0 |
| Prototype | 7,191 | 976 | 1,583 | 0 |

- The counts are the same on the VM and with `--tier=native`.
- With the answer to question 3, 203 of the refused combinations become "not legal".
- **References across waits:** a task waits twice while the handle changes, 20,000 objects are made, and only the reference keeps the first one. It writes the first object, and processes that wait for its properties wake.
- **kirimasim-tests:** 21,053 tests pass where 21,044 did, and 1,078 stay Unsupported where 1,087 did. No other test changes its result.
- **kirimasim's own tests:** 25,558 of 25,644 pass. The other 86 record what is refused today or that a failed cast ends the run; section "Tests" lists them.

## 6. Speed

User time in seconds on the VM, the least of 5 runs of 1,000,000 iterations; Apple M5 Max, with no other simulation running. "By hand" does the same work without the new form, on the base.

| Program | By hand | New form | Ratio |
| --- | ---: | ---: | ---: |
| write 8 bits of a member of a queue element | 0.210 | 0.190 | 0.91 |
| `$cast` of a real to an `int` (by hand: `int'(r)`) | 0.144 | 0.149 | 1.04 |
| `$cast` to an enumeration as a task (by hand: as a function) | 0.122 | 0.116 | 0.95 |
| an element of a property as a `ref` argument (by hand: a copy in and out) | 0.417 | 0.280 | 0.67 |
| a member of a structure property as a `ref` argument (the same) | 0.349 | 0.239 | 0.68 |

**Existing designs keep their SIR**, except those with `$cast`.

## Proposed specification text

### VALUE_SEMANTICS 7.4

The item on dynamic casts to enumerated types becomes:

> - **Dynamic casts (`$cast`, 6.24.2; for enumerations approved 2026-12-02, for other types step T, [proposal](../notes/targets-proposal.md)):** the types decide first. Between class handles the object decides (8.16). For any other destination the cast fails when its type is not cast compatible with that of the source (6.22.4); for an unpacked structure or array, when it is not assignment compatible. To an enumeration the cast is valid when the source's value equals the value of one of the items, compared as numbers (both extended by their own signedness to one bit more than the wider); a real source is first converted to the base type, and a value with X or Z is never valid. A valid cast assigns the value that `T'(e)` gives. The function form returns 1 then, and otherwise returns 0 and leaves the destination unchanged. The task form then reports a run-time error and leaves the destination unchanged, and the run goes on (SCHEDULER_SPEC 16.2). The indices and handles of the destination, and then the source, are evaluated once in every case.

### SIR_SPEC 5.8

In the paragraph on `object.ref`, the first item ends:

> For an integral, `real`, `shortreal` or `string` field the result type is `ref`, with one integral index per fixed dimension. An index outside the dimension gives a reference through which writes are ignored and reads give the element's default.

The items on its uses, and "These are the only uses. …", become:

> - The result is an ordinary reference (section 8). It may be an argument of a task that waits, and be held in a frame variable of type `ref`. It names the object that the receiver held when the instruction ran, and keeps that object while it is held (step T).

### SCHEDULER_SPEC 16.2 (question 5)

In the item on run-time errors with a result the standard gives, the list of such calls gets one more:

> `$cast` as a task that fails, which leaves its destination unchanged (6.24.2, 8.16; step T).

### SYSTEM_TASKS 6.3 (question 2)

> - **The target of a function that may write nothing (step T):** the indices and handles of a target of `$fgets`, `$fread`, `$fscanf`, `$sscanf` and `$value$plusargs` are evaluated once, before the function reads, whether or not the target gets a value (rule of this document; the standard does not say it).

### CLI 2.1 (question 3)

In the paragraph on slang's warnings that are errors:

> Likewise `nonstandard-randomize` (18.12: the arguments of `std::randomize` are names of variables, and an element select or a member access is not one; step T).

## Tests

- The [composition test](../../tests/cli/run_composition_tests.py) loses the rows of these targets, so each combination must give the right value from then on.
- `tools/gen_dynamic_cast_matrix.py`: the type of the destination × the type of the source × the function and the task × the place of the destination. The expected values come from a Python model of the conversions.
- `tools/gen_property_reference_matrix.py`: the type of the property × property, element, member and element of a member × function, task, task that waits, method and mailbox × how the object is reached. Designs with waits change the handle and make the collector run.
- `tools/gen_virtual_interface_nba_matrix.py`: one target and a concatenation × no delay, a delay, an event and `repeat` × what changes before the update.
- Illegal neighbours: `ref static` with a property of an object (13.5.2), and `std::randomize` of a select.
- Mutants cover each rule of section 3.

Existing expectations change in a commit of their own:

- The [table of refused forms](../../tools/gen_unsupported_matrix.py) loses the forms that work, and the unit test `ClassSir.ObjectRefNamesAContainerFieldOnlyAsAReceiver` two of its checks.
- With question 5, 83 tests of failed casts (72 of `class_task_cast`, 11 of `impossible_cast_task`) and one unit test expect the line after the cast, and exit code 0.

## Steps

1. The specification commit, with the text above.
2. `$cast`, with its matrix.
3. Parts of elements, and updates through virtual interfaces.
4. References into objects, with the change of the verifier.
5. `std::randomize`, the diagnostics and the documents.

## Not proposed now

- **Part 2 of step T**, with a proposal of its own: nonblocking assignments to class properties (234 combinations), and containers of structures with array members (539 combinations), which are containers of fixed-size arrays in SIR.
- A reference to a class handle, an event or a chandle that a property holds.
- A reference to an element of a fixed-size array that a queue or dynamic array holds.

## Questions

1. **A real as the source of a `$cast` to an enumeration** is rounded and then compared: `$cast(e, 2.6)` asks for the item of value 3. *Recommended:* yes, since the static cast `color'(2.6)` gives that value too. The other choice is that only a whole number is valid.
2. **The index of a target that gets no value.** `$sscanf`, `$fscanf`, `$value$plusargs` and `$fgets` do not evaluate it today when they convert nothing, while `$fread`, `$cast` and the traversal methods do. The standard settles neither. *Recommended:* evaluate it once, before the call, in all of them, so that a side effect in an index does not depend on the data. The text is under "SYSTEM_TASKS 6.3".
3. **`std::randomize` of a member, an element or a property** is not in the syntax of 18.12, and slang accepts it as an extension with a warning. *Recommended:* an error by default, as for other input that the standard does not allow, and `-Wno-error=nonstandard-randomize` to get the warning back. kirimasim then reports the call as not supported, as today. The other choice is to implement it as an extension.
4. **The split:** this part now, and the two other targets with a proposal of their own. *Recommended:* yes.
5. **What a failed `$cast` as a task does.** The standard makes it a run-time error and says that the destination stays as it was. *Recommended:* report it and go on, for every type of destination. Two tests of kirimasim-tests expect this, and `try_get` and `randomize` already do it. Verilator ends the run by default, as it does for every `$error`, and goes on when its error limit is raised. This changes class handles, for which a failed cast ends the run with code 2 today. The other choice is to end the run in every case. `--fail-on-error` still gives code 1 to a run with such an error.
