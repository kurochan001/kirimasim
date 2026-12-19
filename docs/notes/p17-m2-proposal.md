# P17 M2: unpacked array concatenation, and sources whose size is known at run time — proposal

[日本語](p17-m2-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `5ae681487`. Status: **approved on 2026-12-20**, with the recommended answer to each question. It covers milestone M2 of P17 in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md). M2 is done; see "Result". Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, on the same base, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository.
- Verilator 5.054, Icarus Verilog 13.0 and 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **`{a, b, 1}` can be assigned to a fixed-size array**, wherever an array value can be assigned: variables, rows, slices, members, arguments, returned values, ports and continuous assignments.
- **More kinds of items:** slices of fixed and dynamic arrays, typed patterns, conditionals and associative arrays.
- **A queue or dynamic array can be assigned to a fixed-size array** (`f = q`, 7.6). It needs the same check of the size at run time.
- **When the sizes differ at run time,** kirimasim reports an error, leaves the target as it was, and the run goes on (question 1).
- **No new SIR instruction, no kernel or VM change.**
- **Tests:** with the prototype, 189 more tests of kirimasim-tests pass, and no test that passed fails. Unsupported goes from 1,761 to 1,572.

## 1. What the standard says

- **Where it may stand (10.10):** only as the source of an assignment or of something that works like one. The target is an array whose first dimension has a fixed size or is a queue or dynamic dimension. An associative target is illegal.
- **Items (10.10):** an item whose type can be assigned to the element type is one element. An item that is an unpacked array of such elements gives all its elements, from the left. `null` is an item for handles and events. Anything else is illegal, and `{}` has no elements.
- **Sizes (10.10):** a size other than that of a fixed target is an error. Elements beyond the bound of a bounded queue are dropped with a warning.
- **What it is not (10.10.1 to 10.10.3):** it has no replication, no `default` and no type prefix, and it cannot be an item of another one. Inner braces are a vector or string concatenation.
- **Copies from a queue or dynamic array into a fixed-size array (7.6):** the size is known only at run time. If it differs, that is a run-time error and nothing is assigned.

slang already checks the items, and the sizes when all of them are constant.

## 2. Today

| Form | Today | Tests of kirimasim-tests that stop there |
| --- | --- | ---: |
| A concatenation into a queue or dynamic array, with single values, whole arrays and queue slices | works | 0 |
| The same with a slice of a fixed or dynamic array, a typed pattern, a conditional or an associative array as an item | refused | 73 |
| A concatenation into a fixed-size array | refused | 111 |
| A queue or dynamic array into a fixed-size array | refused | 4 |
| A concatenation into a queue or dynamic array of structures | refused | 1 |

The plan counted 180 tests for M2. The others are hand-written tests that use one of these forms on the way.

**Other simulators** on our own small programs:

| Program | Verilator 5.054 | Icarus Verilog 14.0 (devel) |
| --- | --- | --- |
| A fixed target with queues among the items | refused, naming 10.10 | prints internal errors while compiling, still runs, and leaves the target unchanged |
| `f = q` with the same size | works | refused |
| `f = q` with another size | the run ends with an error that names 7.6 | refused |
| An associative array as an item | accepted, but the C++ code does not compile | internal error |
| `f = {f[2:3], f[0:1]}` for `1 2 3 4` | `3 4 3 4` | refused |

Icarus Verilog 13.0 gives the same results as 14.0. By VALUE_SEMANTICS 3.13 the last row gives `3 4 1 2`, since every value is read before any is written.

## 3. The rules

- **Order:** the items are evaluated once each, from the left. The values of an item are taken before the next item is evaluated, and all of them before anything is written. So the target may be among the items.
- **One element or many:** slang decides it by the types, as 10.10 says, and kirimasim follows its decision.
- **Associative arrays:** they give their values in the order of their keys, the order of `foreach` and of the array methods (UNSPECIFIED_BEHAVIOR J12; question 3).
- **Slices:** an element of a slice outside its array reads the default value, as 3.13 already says for fixed-size arrays. The same holds for a slice of a dynamic array.
- **Bounded queues:** as today, the elements beyond the bound are dropped with the warning.

### A size that differs at run time

- kirimasim writes one line, as `$error` does: `<file>:<line>: error: the source array has not as many elements as its fixed-size target [<hierarchical name> @ <time>]`.
- **The whole assignment is skipped**, also when only one part of it has the wrong size, such as one row of `'{{a}, {q}}`. A nonblocking or delayed assignment checks the size when the statement runs, and then schedules nothing.
- **A variable that is being made gets its default value:** an argument, an automatic variable with an initial value, and a function's returned value. Such a variable has no earlier value to keep.
- The run goes on, and `--fail-on-error` counts the error.

This is the existing rule of SCHEDULER_SPEC 16.2 for errors whose result the standard gives: 7.6 says that nothing is assigned.

## 4. Where the meaning is decided

A concatenation has no type of its own; it takes its meaning from the target. So it does not go into `storageAt`, as the table of the [M1 proposal](p17-m1-proposal.md#4-where-the-meaning-is-decided) said, but where a source meets its target.

**One function says what an item gives:** a single element, the elements of a fixed-size array or slice, or those of a queue, dynamic or associative array. Two users call it:

| Target | What happens |
| --- | --- |
| Fixed size, and the number of elements is known | each element goes straight to its place |
| Fixed size, and the number is known only at run time | the elements go into a queue, whose size is checked, and then to their places; a single queue or dynamic array is read where it is |
| A queue or dynamic array, also of structures | the elements go into a queue |

- `f = q` is the case of one item, so it needs no rule of its own.
- `assignArray` and `assignAggregate` are two functions that assign a fixed-size array today. The first keeps only the patterns and passes everything else to the second.
- **Whether the sizes agreed** is kept with the collected writes of an assignment. The assignment statement, the delayed forms, continuous assignments and ports ask it in one place before they write.
- SIR does not change.

## 5. What works with the prototype

171 small programs ran. 151 gave the expected output. The same output came with `--tier=native` and from saved SIR. They cover:

- **Targets:** fixed arrays that count up and down, rows, slices, members of structures, arrays of structures, of queues and of rows, hierarchical names, queues, dynamic arrays and bounded queues.
- **Places:** blocking, nonblocking, delayed and continuous assignments, `always_comb`, initial values, arguments, returned values, ports, patterns, conditionals, casts, functions and forked processes.
- **Elements:** 2-state and 4-state, more than 64 bits, real, string, enumeration, packed and unpacked structures, class handles and events.
- **Sizes that differ,** in each of the places above.

Of the other 20, 8 are illegal programs, which stay errors, and 12 use the forms of "Not proposed now".

## 6. Speed

User time in seconds, the least of 5 runs; Apple M5 Max, nothing else running.

| Program, 64 elements of `int` | Loop by hand | New form | Ratio |
| --- | ---: | ---: | ---: |
| `f = {a, b}`, fixed arrays | 0.239 | 0.079 | 0.33 |
| `f = {a[16:31], b, a[0:15]}` | 0.309 | 0.079 | 0.26 |
| `f = q` | 0.518 | 0.315 | 0.61 |
| `f = {qa, qb}`, queues | 0.637 | 1.139 | 1.79 |

The ratios with `--tier=native` are the same within 0.01. The last row builds a queue first. Reading each queue where it is would need an index computed at run time for every element; that is left for later.

The forms that work today keep their speed: six programs with queue concatenations, a queue rotation, a pattern and a slice took 0.98 to 1.02 of the base.

## Proposed specification text

### VALUE_SEMANTICS 3.13

New items, after the one on slices:

> - **Unpacked array concatenation (10.10; P17 M2).** Its items are evaluated once each, from the left, and the values of an item are taken before the next item is evaluated. An item is one element, or an unpacked array that gives its elements from the left: a fixed-size array or a slice from its left end, a queue or dynamic array from index 0, an associative array in the order of its keys. An element of a slice outside its array, fixed-size or dynamic, reads the default value of its type. The elements are matched with those of a fixed-size target by position from the left end; a queue or dynamic array takes their number as its size, up to its bound.
> - **A source whose size is known only at run time (7.6, 10.10; P17 M2).** A queue or dynamic array, or a concatenation with a queue, dynamic or associative array among its items, can be assigned to a fixed-size array. The size is checked when the source is evaluated. When it differs, kirimasim reports an error (SCHEDULER_SPEC.md 16.2) and the whole assignment is skipped, whatever part of it the array is; a nonblocking or delayed assignment schedules nothing. An argument, a returned value and a variable with an initial value, which have no earlier value, get the default value of each element of that array.

### Other documents

> **SCHEDULER_SPEC 16.2**, "Run-time errors with a result the standard gives": the list also has "an assignment of an array whose size differs from that of its fixed-size target, which assigns nothing (7.6, 10.10; VALUE_SEMANTICS.md 3.13)".
>
> **UNSPECIFIED_BEHAVIOR J12** also names the items of an unpacked array concatenation; clause 10.10 is added.
>
> **TEST_SUITE**, a new section "P17 M2 matrix": the generator of "Tests" below.
>
> **SIR_SPEC:** no change.

## Tests

`tools/gen_array_concat_matrix.py`, with these axes:

- **Target:** those of section 5.
- **Item:** a single value, a whole array of each kind, each kind of slice, a call, a method result, a typed pattern, a conditional, `null`, and arrays with no elements.
- **Position of the array item:** first, in the middle, last, and several of them.
- **Element type and place:** those of section 5.
- **Size:** equal, too small, too large and zero, known at compile time or only at run time.
- **Aliases and side effects:** the target among the items, and items that write to an earlier item.
- **Illegal neighbours:** those that 10.10 to 10.10.3 name.

Pairs of axes are covered, not every combination. The oracle is a Python model of 10.10 and 7.6. Every cell runs in the VM, natively and from saved SIR. Mutants cover each rule of section 3.

The prototype breaks no existing expectation: of kirimasim's own 24,502 tests, only the two that check the mutant tables fail. Three rows of those tables name source lines that change and need their new text.

## Steps

1. The specification commit, with the text above.
2. The function that says what an item gives, with today's targets on it. SIR of existing designs does not change.
3. Fixed-size targets with a known number of elements, and the new items.
4. Sizes known at run time, with `f = q` and the skipped assignment.
5. Queues and dynamic arrays of structures as targets of an assignment.
6. The counts of kirimasim-tests before and after, the reference manual and P1_SUPPORT.

Each step is a commit that passes the matrix as far as it has grown.

## Result (2026-12-20)

- kirimasim-tests on macOS: 20,559 tests pass where 20,370 did, and 1,572 stay Unsupported where 1,761 did. No test that passed before fails.
- The [matrix](../../tools/gen_array_concat_matrix.py) has 164 tests, 20 of them illegal neighbours. The others pass on the VM, in native execution and from saved SIR.
- **The SIR of existing designs does not change.** It was compared for the 20,402 tests of kirimasim's own suite that gave SIR before.
- **Section 4 is done with one change.** Whether the sizes agreed is kept in a variable of the assignment, not with its collected writes. So it also holds across branches and waits, and for a queue whose items include a cast to a fixed size.
- **Steps 2 to 5 are one commit.** Both kinds of target share the function that says what an item gives.
- **More than the prototype did:** rows, slices and returned values of fixed size can also be assigned to a queue or dynamic array without braces (`q = a[0:1]`).
- With `--tier=native` the ratios to a loop are the same within 0.02.
- The user time, the least of five runs (macOS arm64, release build, 64 elements of `int`):

| Program | Compared with | Ratio |
| --- | --- | ---: |
| `f = {a, b}`, fixed arrays | a loop by hand | 0.33 |
| `f = {a[16:31], b, a[0:15]}` | a loop by hand | 0.26 |
| `f = q` | a loop by hand | 0.43 |
| `f = {qa, qb}`, queues | a loop by hand | 1.76 |
| Six programs with the forms that worked before | before M2 | 0.99 to 1.00 |

- **Defects found on the way,** all in 0.7.0: a slice of a fixed-size array with an index of 64 or more bits wrapped around into the array (#303). It is fixed. A bit-stream cast of an unpacked type can give a wrong value (#301; M4), and a cast to a bounded queue keeps the elements beyond the bound (#302). These two are open.
- **Still refused, with the position:** what "Not proposed now" lists, and an indexed slice of a queue (`q[i +: 2]`).

## Questions for the maintainer

1. **A size that differs at run time.**
   - (a) Report the error, assign nothing, and go on. **Recommended.**
   - (b) Report the error and end the run, as Verilator does.

   Grounds: 7.6 gives the result, and 16.2 already lets the run go on in that case. Two tests of kirimasim-tests expect (a).
2. **`f = q` (7.6) in M2.**
   - (a) In M2. **Recommended.**
   - (b) In M5, with the single forms that are left.

   Grounds: it is a concatenation of one item, and needs the same check. Four tests of kirimasim-tests stop at it.
3. **Associative arrays as items.**
   - (a) Accept them, in the order of their keys. **Recommended.**
   - (b) Refuse them.

   Grounds: 10.10 takes any unpacked array as an item, and slang accepts it. The standard gives no order there; ours is the order that the array methods already use.
4. **Queues and dynamic arrays of structures.**
   - (a) As the target of an assignment in M2; as arguments and in initial values in M5. **Recommended.**
   - (b) All of it in M5.

   Grounds: the function of section 4 already gives the elements. Arguments and initial values are refused for every source today, not only for concatenations.

## Not proposed now

- Fixed-size arrays in a class property or behind a virtual interface, as targets and as items: M5, as decided for M1.
- Queues, dynamic and associative arrays whose elements are fixed-size arrays. They are refused at their declaration.
- `force` of a whole unpacked array. It is refused for every source.
- Items that are associative arrays of structures, or slices of a dynamic array of structures.
- Containers of structures that have array members.

## Not confirmed

- The results on Linux, and with the sanitizers.
- How often designs use these forms. The counts are of tests only.

## Approvals this proposal needs

The specification text above, with the answers to the questions.
