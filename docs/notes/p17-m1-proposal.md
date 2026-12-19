# P17 M1: `index`, `map`, and the array methods of associative arrays — proposal

[日本語](p17-m1-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-19. Base `d22040e45`. Status: **approved on 2026-12-20**, with the recommended answer to each question. It covers milestone M1 of P17 in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md). This note leaves `docs/spec/`, the code and the tests unchanged. The wording proposed below goes into `docs/spec/` with the specification commit of M1, before its code; the second row J12 is J13 there. Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, on the same base, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository. It leaves out the results that are arrays of structures (section 5).
- Verilator 5.054 and Icarus Verilog 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **`index`** works in the `with` clause of every array method, nested ones too.
- **`map`** works on fixed and dynamic arrays, queues and associative arrays, and its result can be used wherever an array of its type can.
- **Associative arrays** get the reductions, `min`, `max` and the locators, in the order of their keys.
- **One place for the meaning:** three functions say what a whole array or structure is as a value. M2 to M4 add their forms there (section 4).
- **One rule for `with` clauses that write:** a method that returns a value sees the array as it was when the call started. This also fixes [#297](https://github.com/kurochan001/kirimasim/issues/297).
- **No new SIR instruction, no kernel or VM change.**
- **Tests:** with the prototype, 477 more tests of kirimasim-tests pass, and no other result changes. Unsupported goes from 2,240 to 1,763.

## 1. What the standard says

- **The `with` clause (7.12):** the iterator argument names the element, `item` by default. The index argument names the index method, `index` by default. What a `with` clause with side effects gives is unpredictable. A method's result is a value, so selects and further methods can follow the clause.
- **Locators (7.12.1):** the `_index` forms give a queue of `int`, or of the index type for an associative array. The first and last forms of an associative array take the entry closest to the index that `first()` or `last()` gives. Otherwise the order of the visit is not specified. An array with a wildcard index has no `_index` forms.
- **`index` (7.12.4):** gives the index of the current element in a dimension, 1 by default, numbered as in 20.7. The type is `int`, or the index type of an associative array. Again there is none for a wildcard index.
- **`map` (7.12.5):** gives an array with the range, or the index set, of its source. Each element is the value of the `with` expression, in the expression's self-determined type. The `with` clause is required.

slang already checks all of this, and evaluates it in constant expressions.

## 2. Today

| Form | Today | Tests of kirimasim-tests that stop there |
| --- | --- | ---: |
| `index` at run time | refused | 163 |
| `map` of a dynamic array or queue | refused | 98 |
| `map` of a fixed array | refused | 98 |
| `map` of an associative array | refused | 60 |
| Locators of an associative array | refused | 57 |
| A select on the result of a fixed array's `map` | refused | 1 |
| Reductions, `min` and `max` of an associative array | refused | 0 |
| A method of a two-dimensional fixed array, whose `item` is a row | refused | 1 |
| A reduction of an array of structures | refused | 0 |

With the prototype all of these tests pass except the one in the row on two-dimensional arrays, which question 2 explains.

**Other simulators** on our own small programs:

- Verilator runs `index` without an argument, `map` of dynamic arrays and queues, and the methods of associative arrays. It orders signed keys as unsigned and counts the indices of a fixed array from 0. It refuses the index argument and `index(1)`, and the C++ code it makes for `map` of an associative array does not compile.
- Icarus Verilog has none of these forms.

## 3. The rules

### `index`

- It is the declared index for a fixed array, the position from 0 for a dynamic array or queue, and the key for an associative array.
- It is computed where the clause reads it, so a clause without `index` costs nothing more.
- In nested `with` clauses each iterator has its own index.
- **The dimension argument:** the iterator walks the first dimension. For a two-dimensional array `item` is a row: the example of 7.12.3 writes a method on `item`, and slang gives it that type. So only dimension 1 has a meaning. `index(1)` works; any other argument stays refused, with a message that says so (question 2).

### `map`

- The clause is evaluated once for each element, from the left bound, from index 0, or from the first key.
- The whole result exists before any of it is assigned, so the target may be the source: `a = a.map with (item + a[0]);`.
- The result of an associative array has the keys of its source, but not its user-defined default value.

### Associative arrays

- The entries are visited from the key that `first()` gives to the one that `last()` gives; `find_last` and `find_last_index` go the other way.
- `min` and `max` keep the first entry among equal ones. `unique` keeps the first entry of each value.

### A `with` clause that writes

The standard leaves the result open. Today kirimasim has three behaviours: `min` and `max` use the array as it was at the start; the locators do so for fixed arrays only, against their own rule ([#297](https://github.com/kurochan001/kirimasim/issues/297)); the reductions see the changes.

The proposal is one rule: **every method that returns a value uses the array as it was when the call started.** The ordering methods keep their own rule of VALUE_SEMANTICS 7.9, since they work in place.

A copy is made only when the clause may write something: it calls a subroutine that writes, assigns, uses `++` or `--`, or calls a method that changes its array. Without this condition the prototype made `find_first` on a queue of 1,000 elements 29 times slower when the first element matches, and `sum` and `find` about 20% slower. With it they are as fast as today (section 7).

## 4. Where the meaning is decided

The plan asks M1 to say first where the front end decides what a whole array or structure is as a value, so that M2 to M4 add a form in one place and not in each statement.

| Value | The place | Today it knows | M1 adds | Later |
| --- | --- | --- | --- | --- |
| A fixed array or a structure | `storageAt`: the storage that an expression names, or a temporary that holds its value | variables, members, elements, slices, calls of functions | `map` | M2 concatenations, M4 casts |
| A queue, dynamic or associative array | `lowerExpr`: one container value | variables, `new[]`, patterns, conversions, concatenations, conditionals, methods | `map`, the methods of associative arrays | M2 and M4 |
| A container of structures, kept as one container for each member | **new:** one function that gives the member containers of an expression | the cases are inside `lowerAssignment` | it takes those cases over; `map` and every locator, `min` and `max` | M4 casts, M5 conditionals |

Assignments, initial values, arguments, returned values, ports, comparisons and formatted output already ask `storageAt` or `lowerExpr`. That is why the results of `map` worked in all of these in the prototype, with no change there. Targets have their own place, `storagePlaces`, where M3 adds patterns.

**The walk over an array is also described once.** One description gives the number of elements, and the element and the index at a position. It has five cases: fixed arrays of single values, fixed arrays of rows or structures, dynamic arrays and queues, associative arrays, and containers of structures. Each method is one loop over it. Today the locators exist twice, once for containers of structures; that copy goes away.

**SIR does not change.** An entry of an associative array is read by the key at its position, with the instructions that `foreach` uses.

## 5. Results that are arrays of structures

Today `find`, `find_first` and `find_last` on a queue or dynamic array of structures can be assigned to a queue of structures. M1 gives the same to the locators of associative arrays and of fixed arrays, to `min`, `max` and `unique`, and to a `map` whose expression is a structure.

Only assignment takes such a result in M1, as today. No test of kirimasim-tests waits for this part, but M4 and M5 need the function of section 4 that it is built on (question 4).

## 6. What works with the prototype

92 small programs gave the same output in the VM, with `--tier=native` and from saved SIR. Besides the forms above they cover:

- **Uses of a `map` result:** blocking, nonblocking and continuous assignment, initial values, arguments, returned values, ports, comparison, the conditional operator, concatenation, patterns, slices, selects, a following method, `foreach` bodies, `always_comb`, streams, and `%p`.
- **Element types:** 2-state and 4-state, more than 64 bits, real, string, enumeration, class handle, event, chandle, rows and structures.
- **Places:** modules, generate blocks, packages, class methods, interfaces, static and automatic functions, `ref` arguments, and `final`.

## 7. Speed

User time in seconds, the least of 5 runs; Apple M5 Max, nothing else running.

| Program | Loop by hand | Method | Ratio |
| --- | ---: | ---: | ---: |
| `map`, dynamic array of 1,000 `int` | 0.506 | 0.553 | 1.09 |
| `map`, fixed array of 64 `int` | 0.744 | 1.031 | 1.39 |
| `map`, associative array of 1,000 entries | 0.443 | 0.376 | 0.85 |
| `sum with (item * item.index)`, 1,000 `int` | 0.738 | 0.574 | 0.78 |
| `find`, associative array of 1,000 entries | 0.296 | 0.175 | 0.59 |

The ratios with `--tier=native` are the same within 0.02 for the three of these programs that were run that way.

The `map` of a fixed array goes through a temporary and is then copied. Writing straight into the target is possible when the clause does not read it; that is left for later.

| Existing method | Base | Prototype | Ratio |
| --- | ---: | ---: | ---: |
| `sum()`, queue | 0.551 | 0.553 | 1.005 |
| `sum with`, queue | 0.569 | 0.571 | 1.004 |
| `find`, queue | 0.593 | 0.594 | 1.003 |
| `find_first`, queue | 0.325 | 0.324 | 0.999 |
| `find`, fixed array | 0.378 | 0.377 | 0.997 |

## Proposed specification text

### VALUE_SEMANTICS 7.9

New paragraphs, after the one on the locator methods:

> **The walk of a method (P17 M1).** A method visits a fixed array from its left bound to its right one, a dynamic array or queue from index 0 upward, and an associative array from the key that `first()` gives to the one that `last()` gives. `find_last` and `find_last_index` go the other way. A method that returns a value (a reduction, `min`, `max`, a locator or `map`) uses the array as it was when the call started, whatever its `with` clause writes; the ordering methods follow the rule above. The standard leaves the results of such clauses unpredictable (7.12).
>
> **`index` (7.12.4; P17 M1).** The index of the element that the iterator stands for: the declared index of a fixed array and the position from 0 of a dynamic array or queue, both as `int`, or the key of an associative array, in its index type. The iterator walks the first dimension, so the only dimension argument supported is the constant 1. In nested `with` clauses each iterator has its own index.
>
> **`map` (7.12.5; P17 M1).** The `with` expression is evaluated once for each element, in the order of the walk. The result is an independent array with the range, size or keys of the source and elements of the expression's self-determined type. It is complete before any of it is stored, so the target may be the source. It has no user-defined default value.

In the existing paragraphs:

> - Reductions, `min`, `max` and the locators also apply to associative arrays. The `_index` forms then give a queue of the index type.
> - In "Locator methods", delete "Associative arrays are not supported yet." The sentence on queues of structures becomes: "The elements of a container or fixed array of unpacked structures that a locator, `min`, `max` or `map` gives are taken by an assignment to a container of structures, member by member; other uses of that result are not supported yet."
> - The sentence "Return the element, not its key, with existing independent-value copy rules." moves back to the paragraph on `min` and `max`, which it belongs to.

### Other documents

> **UNSPECIFIED_BEHAVIOR J**, a new row J12 (P17): array methods visit an associative array in the order of its keys (J8 for a class); among equal entries `min`, `max` and `unique` keep the first; 7.12, 7.12.1; "in force (VALUE_SEMANTICS.md 7.9)". A second row J12: a method that returns a value uses the array as it was when the call started; 7.12; the same.
>
> **TEST_SUITE**, a new section "P17 M1 matrix": the generator of "Tests" below.
>
> **SIR_SPEC:** no change.

## Tests

`tools/gen_array_map_index_matrix.py`, with the axes of the plan:

- **Method:** `map`, the reductions, `min`, `max`, the eight locators, `sort` and `rsort`, each with and without `index`.
- **Container:** fixed arrays with an ascending, a descending and a negative range, two-dimensional ones, dynamic arrays, queues, bounded queues, and associative arrays with signed, unsigned, wide, string, enumeration, class and structure keys; each also empty where it can be.
- **Element type:** those of section 6.
- **Place:** those of section 6.
- **Use of the result:** those of section 6.
- **Clauses that write:** an element, the size, the whole array; for every method.
- **Illegal neighbours:** a wildcard index, `map` without `with`, a wrong number of arguments, `index` outside a clause, and element types that do not match.

Pairs of axes are covered, not every combination. The oracle is a Python model of 7.12. Every cell runs in the VM, natively and from saved SIR. Mutants cover each rule of section 3.

The prototype breaks no existing expectation. Two rows of the mutant tables name source lines that change and need their new text.

## Steps

1. [#297](https://github.com/kurochan001/kirimasim/issues/297): the locators follow the rule they already have. It needs no approval and can go first.
2. The specification commit, with the text above.
3. The one description of the walk, and the reductions on the new rule.
4. `index`.
5. Associative arrays: reductions, `min`, `max` and locators.
6. `map`.
7. The function for containers of structures, and section 5.
8. The counts of kirimasim-tests before and after, the reference manual and P1_SUPPORT.

The matrix grows with each step, and each step is a commit that passes it.

## Result (2026-12-20)

- kirimasim-tests on macOS: 20,370 tests pass where 19,891 did, and 1,761 stay Unsupported where 2,240 did. No test that passed before fails.
- The [matrix](../../tools/gen_array_map_index_matrix.py) has 165 tests. Each passes on the VM, in native execution and from saved SIR.
- **Section 5 is done as proposed.** `min`, `max` and `unique` give containers of structures too, and so do all of these methods on fixed arrays of structures.
- **When a copy is made.** The summary of the effects of subroutines serves: the array is copied only when the clause may write something. A virtual method and a constructor count as writing.
- The user time, the least of five runs (macOS arm64, release build):

| Program | Compared with | Ratio |
| --- | --- | ---: |
| `map` of a dynamic array | a loop by hand | 1.09 |
| `map` of a fixed array | a loop by hand | 1.40 |
| `map` of an associative array | a loop by hand | 0.85 |
| `sum` with `item.index` | a loop by hand | 0.77 |
| `find` on an associative array | a loop by hand | 0.59 |
| `sum`, `find`, `find_first`, `unique` of a dynamic array or queue | before M1 | 0.98 to 1.01 |
| `find` on a fixed array | before M1 | 0.47 |
| `max` of a fixed array | before M1 | 0.34 |

- **A defect found on the way:** two declarations that spell the same index type apart, such as `byte unsigned` twice, gave associative arrays that could not be assigned to each other (#300). It is fixed.
- **An error instead of "not supported":** `unique` and `unique_index` on structures or fixed arrays, without a `with` clause whose value can be compared. 7.12.1 needs the relational operators there.
- **Still refused, with the position:** what "Not proposed now" lists, whole fixed arrays in a class property or behind a virtual interface (M5), and a result of structures anywhere but in an assignment.

## Questions for the maintainer

1. **A `with` clause that writes.**
   - (a) Every method that returns a value uses the array as it was at the start. **Recommended.**
   - (b) Keep today's rules: the reductions see the changes.

   Grounds: one rule instead of two. Only the result of a reduction whose clause changes its own array changes, and the standard calls that result unpredictable.
2. **`index` with a dimension other than 1.**
   - (a) Refuse it with a clear message. **Recommended.**
   - (b) When a clause asks for dimension 2, let `item` stand for each single element of a two-dimensional array.

   Grounds: with (b) the meaning of `item` would depend on another part of the clause. One test of kirimasim-tests, `test_array_ordering_methods_and_index_queries`, expects (b) and stays Unsupported; that repository records its reading as contested.
3. **The order on associative arrays, and equal entries.**
   - (a) The order of the keys, and the first of equal entries. **Recommended.**
   - (b) Leave the order unspecified in our documents.

   Grounds: it is the order of `foreach`, the first and last forms need it, and it makes runs reproducible.
4. **Results that are arrays of structures (section 5).**
   - (a) In M1. **Recommended.**
   - (b) In M4.

   Grounds: the function of section 4 gets its final shape when it has several sources, before M2 to M4 use it.
5. **Whole fixed arrays in a class property or behind a virtual interface.** Today every whole-array use of them is refused: assignment, comparison, methods and `%p`. Element by element they work.
   - (a) In M5, with the single forms that are left. **Recommended.**
   - (b) In M1.

   Grounds: the prototype could not add them at `storageAt` alone. The description of a storage takes array dimensions from slots and frame variables, not from the fields of an object, so reads and writes of every form change. No test of M1 stops there.

## Not proposed now

- Array methods in constraints and in sampled values of assertions. 18 tests of kirimasim-tests stop at `sum` or `product` in a constraint.
- `map` of a fixed array straight into its target (section 7).
- Associative arrays with a wildcard index. They are refused in every form today, at their declaration.
- `_index` forms and `index` on an associative array with structure keys: the result is a structure, or a queue of them. The other methods of such arrays are in M1.
- The locators of a two-dimensional fixed array that give elements: the result is a queue of fixed arrays. The `_index` forms are in M1.

## Not confirmed

- The results on Linux, and with the sanitizers.

## Approvals this proposal needs

The specification text above, with the answers to the questions.
