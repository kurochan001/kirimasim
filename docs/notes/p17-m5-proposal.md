# P17 M5: whole arrays everywhere, and the single forms that are left — proposal

[日本語](p17-m5-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `18a2e6152`. Status: **approved on 2026-12-20**, with the recommended answer to each question. It covers milestone M5, the last one of P17 in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md). Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository.
- Verilator 5.054 and Icarus Verilog 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **An array, a structure or a container is one value in every place**: also as a property of a class, as a member reached through a virtual interface, and as a row of a dynamic array. Today each of these places takes fewer forms than a plain variable.
- **Comparison, the conditional operator, initial values and parameters** take the types that they refuse today, such as containers of structures and associative arrays.
- **Arrays of bytes are text where the standard says so**: `%s`, `$sformat`, `$swrite` and `$sscanf`, and string literals (5.9).
- **One small addition to SIR format 1**: a queue can have fixed-size arrays as elements, as a dynamic array can today (question 1). No new instruction, and no kernel or VM change.
- **Tests:** with the prototype, 86 more tests of kirimasim-tests pass, and no test that passed fails. Unsupported goes from 1,173 to 1,087.

## 1. What the standard says

- **Whole arrays (7.6, 7.4.6):** assignment and comparison work on whole unpacked arrays of equivalent types, associative arrays included. No place is left out.
- **Equality (11.2.2, 7.2.2):** `==`, `!=`, `===` and `!==` work on aggregates, member by member and element by element.
- **The conditional operator (11.4.11)** takes unpacked operands of equivalent types. With an unknown condition, arrays of the same size are combined element by element. Associative arrays are left out of this, and take the default value unless both sides are equal.
- **Dynamic arrays and queues (7.5, 7.10)** can have any type as the element, also a fixed-size array.
- **Parameters (6.20)** can be of any data type.
- **Virtual interfaces (25.9):** a member is reached as through the interface itself.
- **Text:** an unpacked array of `byte` can be printed with `%s` (21.2.1.7), and be the target or the source of `$swrite`, `$sformat` and `$sscanf` (21.3.3, 21.3.4.3).
- **String literals (5.9)** can be assigned and cast to an unpacked array of bytes, and are left-justified when the sizes differ.

slang checks the types.

## 2. Today

| Form | Today | Tests of kirimasim-tests that pass with the prototype |
| --- | --- | ---: |
| The conditional operator on containers of structures | refused | 40 |
| Comparison of slices, rows, containers of structures and nested containers | refused | 22 |
| Parameters of an unpacked structure type | refused | 10 |
| Rows: fixed-size arrays in dynamic arrays and queues, as whole values | refused | 2 |
| Arrays of bytes as text | refused | 3 |
| String literals as arrays of bytes of another size | refused since M4 | 2 |
| Initial values of containers of structures | refused | 2 |
| Associative arrays: comparison, and a write to some bits of an element | refused | 2 |
| `$swrite` to an array of bytes, `inside` with rows, a whole array as a class property | refused | 3 |

Whole values in class properties and through virtual interfaces stop only one of these tests. Our own matrix finds them: they are 2,196 of the 2,998 programs that the base refuses in section 5.

**Other simulators** on our own small programs:

| Program | kirimasim, prototype | Verilator 5.054 | Icarus Verilog 14.0 (devel) |
| --- | --- | --- | --- |
| whole array property: copy, compare, argument, output argument | works | the same results | refused |
| member array through a virtual interface | works | the same results | refused |
| `==` of two slices of a dynamic array | works | refused | refused |
| `==` of nested dynamic arrays, arrays of structures, associative arrays | works | the same results | refused |
| `==` of associative arrays with an X element | `x` | `0` (2-state) | refused |
| `?:` with an X condition on dynamic arrays of structures | keeps equal elements, X in the others | takes the third operand | refused |
| whole row of `byte d[][2]` | works | the same results | refused |
| `%s` with an array of bytes | the text | prints it as `%p` | a run-time error |
| `byte a[3:0] = "ab"` | `61 62 00 00` | `00 00 61 62` | `61 62 00 00` |
| `$swrite`, `$sformat`, `$sscanf` with arrays of bytes | works | the build stops | a run-time error |

## 3. The rules

- **The same value everywhere.** A whole array or structure gives and takes the same elements, in the same order, whether a variable, a property, a member of an interface or a row holds it.
- **Once:** the expression in front of a property or an interface member, and each index, are evaluated once, as in [#315](https://github.com/kurochan001/kirimasim/issues/315).
- **Rows.** A fixed-size array in a dynamic array or queue is read, written, compared, passed by value and printed as a whole. `push_back`, `insert` and `pop_back` take and give it. This covers rows with one dimension and integral elements, as today.
- **Equality of containers** compares structures member by member and nested containers by the same rule. The size is compared first.
- **Associative arrays are equal** when they have the same keys and the elements at each key are equal (question 3).
- **`?:` with an unknown condition** combines two arrays of structures element by element. An element stays when all its members are equal, and takes the default value otherwise, with the members' own initial values (7.2.2). Two associative arrays give the first when they are equal, and an empty one otherwise.
- **Text from an array of bytes** starts at the left bound. Bytes of value zero are left out, as in every conversion to `string` (6.16).
- **String literals, and text written to an array of bytes,** are left-justified. Characters that do not fit are dropped, and the rest of the array becomes zero (question 2).

## 4. Where the meaning is decided

All in `front`:

| Function | What it decides | Who uses it |
| --- | --- | --- |
| `storageOf` | which places hold the parts of a whole value: now also for properties, interface members and rows | every read, write, argument and comparison of whole values |
| `compareContainerValues` | equality of containers, with structures, nesting and keys | `==`, `!=`, `===`, `!==`, and `?:` with an unknown condition |
| `conditionalContainers` | which side `?:` evaluates, and how two values are combined | containers of every element type |
| `rowValues`, `rowPlaces` | the elements of a row | reads and writes of rows |
| `bytesAsText`, `storeText` | the characters of an array of bytes, and the reverse | `%s`, formats, `$swrite`, `$sformat`, `$sscanf` |
| `bitsOf` | the bits of a string literal for an array of bytes | assignments, initial values, casts |

`vm`, `kernel` and `codegen` do not change. The verifier admits members of virtual interfaces that are arrays or containers, and rows in queues.

## 5. What works with the prototype

A generator made 4,921 programs from 19 types, 13 places and 20 operations. Each prints the same as the program with a plain variable, so the plain variable is the reference:

| | Same result | Refused, with a position | Different | Internal error |
| --- | ---: | ---: | ---: | ---: |
| Base | 1,853 | 2,998 | 0 | 0 |
| Prototype | 4,084 | 767 | 0 | 0 |

- The other 70 programs are not legal SystemVerilog, and slang rejects them.
- The prototype gives the same counts on the VM, with `--tier=native` and from saved SIR.
- **Types:** arrays of bytes, vectors, reals, strings, structures and class handles, with one and two dimensions and descending bounds; structures with arrays; queues, dynamic and associative arrays, of scalars, structures and arrays.
- **Places:** static and automatic variables, class properties, static properties, members of structures in them, properties of properties, arrays of properties, virtual interfaces, arrays of them, and elements of queues, dynamic arrays and fixed-size arrays.
- **Operations:** copies in both directions, patterns, comparisons, `?:` with a known and an unknown condition, the argument directions, returned values, nonblocking assignments, `%p`, streams, `$bits` and more.

A further program counts evaluations: 30 forms with a counting function in front of the value and in the index.

## 6. Speed

User time in seconds on the VM, the least of 5 runs; Apple M5 Max, with one other simulation running on another core. "By hand" does the same work with loops.

| Program | By hand | Whole | Ratio |
| --- | ---: | ---: | ---: |
| copy a property array of 64 `int` to another object, 100,000 times | 1.883 | 1.259 | 0.67 |
| compare two such arrays, 100,000 times | 1.220 | 0.741 | 0.61 |
| read such an array through a virtual interface, 100,000 times | 0.850 | 0.255 | 0.30 |
| compare two dynamic arrays of 64 structures, 50,000 times | 0.906 | 0.907 | 1.00 |
| compare two associative arrays with 64 entries, 50,000 times | 1.531 | 0.981 | 0.64 |
| read a row of 16 bytes, 500,000 times | 0.929 | 0.237 | 0.25 |
| 16 bytes as text, 100,000 times | 0.214 | 0.049 | 0.23 |
| `?:` on dynamic arrays of 64 structures, 50,000 times | 0.264 | 0.362 | 1.37 |

- "By hand" for `?:` is an `if` with two assignments. `?:` copies the chosen array once more, because its value must not change while the rest of the expression is evaluated.
- **Existing designs keep their SIR**, and so their speed. Of the 22,828 tests of kirimasim's own suite, the SIR of 12 changes, in a mark that says whether a reference is read only. They still pass.

## Proposed specification text

### VALUE_SEMANTICS 3.9

The item "Reals and strings are implemented in P1. …" becomes:

> - Reals and strings are implemented in P1, and arrays, structures and handles since P17 M5. An element that is a structure keeps its value only when all its members are equal. Otherwise each member takes its default value: its own initial value if the structure declares one (7.2.2), and the value of Table 7-1 if not. Associative arrays are not combined: the result is the first operand when the two are equal by 3.14, and an empty array otherwise.

### VALUE_SEMANTICS 3.14

In the item on queues and dynamic arrays, the last sentence becomes:

> Elements that are structures, fixed-size arrays or containers follow the same rule (P17 M5).
>
> - **Associative arrays (P17 M5):** two are equal when they have the same keys and the elements at each key are equal. `==` is 0 when the keys differ, and follows the rule above for the elements otherwise (rule of this document; 7.4.6 allows the comparison and does not say how keys count).

### VALUE_SEMANTICS 7.4

A new item after bit-stream casts:

> - **String literals as unpacked arrays of bytes (5.9; P17 M5).** A literal that is assigned or cast to a fixed-size array of `byte` gives its first character to the element at the left bound. When the array is shorter, the characters that do not fit are dropped. When it is longer, the other elements become zero (the standard says "left justified"; the two fillings are the rule of this document).

### SYSTEM_TASKS 3.13, and the item on `$fscanf` and `$sscanf`

> An unpacked array of `byte` as the target takes the text as it would take a string literal (VALUE_SEMANTICS 7.4). A dynamic array or queue takes the size of the text. As a format, or as the input of `$sscanf`, such an array gives its characters from the left bound, without bytes of value zero (21.3.3, 21.3.4.3; P17 M5).

### SIR_SPEC, "P2 dynamic arrays of fixed unpacked rows"

> Since P17 M5 a queue can have such a row as its element too. Its descriptor then has `fixedRow`, which is written only when it is present, so that files without it keep their text and their digest.

The contract file `sir-v1-contract.txt` gets the field in the line of `TypeEntryKind::Queue`.

### TEST_SUITE

> A new section "P17 M5 matrix": the generator of "Tests" below.

## Tests

`tools/gen_whole_value_matrix.py`, with the axes of section 5. The expected values come from a Python model of the types, not from the plain variable. It adds:

- **Illegal neighbours:** arrays of types that are not equivalent, and a nonblocking assignment to an element of a dynamic array.
- **Refused neighbours:** the forms of "Not proposed now", with their positions.
- **Text:** literals and texts that are shorter, equal and longer than the array, ascending and descending, with zero bytes.
- **X and Z** in comparisons and conditions.

Pairs of axes are covered, not every combination. Every cell runs in the VM, natively and from saved SIR. Mutants cover each rule of section 3.

With the prototype, all of kirimasim's own tests pass except five. They record what is refused today, the text of the mutants, or the contract of SIR format 1:

- `cli/options`: the [table of refused forms](../../tools/gen_unsupported_matrix.py) loses `array_method_property`, `bitstream_cast_literal`, `fixed_rows_display_p`, `fixed_rows_to_other_kind` and `parameter_struct_index`, as they work.
- `StructContainerDefault.ClassPropertyShapesOutsideTheSliceStayDiagnostics`: its two shapes work.
- `tools/sir_schema_drift`: the new field.
- `tools/mutants_apply` and `tools/negative_controls`: 16 mutants whose text has changed.

The first two change existing expectations, so they go in a commit of their own (CLAUDE.md).

## Steps

1. The specification commit, with the text above.
2. Class properties and virtual interfaces as places of whole values, with the matrix.
3. Comparison, `?:`, initial values and parameters.
4. Rows, with the addition to SIR.
5. Arrays of bytes as text, and string literals.
6. The counts of kirimasim-tests before and after, the reference manual and P1_SUPPORT.

Each step is a commit that passes the matrix as far as it has grown.

## Result (2026-12-20)

- kirimasim-tests on macOS: 21,043 tests pass where 20,957 did, and 1,087 stay Unsupported where 1,173 did. No other test changes its result.
- The [matrix](../../tools/gen_whole_value_matrix.py) has 570 tests. All but the illegal neighbours pass on the VM, in native execution and from saved SIR.
- The matrix has three parts that this proposal did not name, for what changes an array where it is held. They found places that wrote the elements of an array without asking where it is, and these are fixed in step 2:
  - the ordering methods, and `$readmem`, `$writemem` and `$fread`, on an array of an object;
  - `$readmem` of an enumerated type through a virtual interface, which took values that the type does not have (21.4.2).
- **The SIR changes in 17 of the 22,828 tests** that kirimasim's own suite had before, and they still pass: in 12, a mark that says whether a reference is read only; in the 5 that use `?:` on associative arrays, the comparison for an unknown condition.
- **Two bugs of the released code were found on the way** and have commits of their own or a line in the change log: a row of an array of class handles as a `ref` argument ended with an internal error ([#322](https://github.com/kurochan001/kirimasim/issues/322)), and `?:` with an unknown condition gave an empty array for two equal associative arrays ([#323](https://github.com/kurochan001/kirimasim/issues/323)).
- The requests [#317](https://github.com/kurochan001/kirimasim/issues/317), [#318](https://github.com/kurochan001/kirimasim/issues/318) and [#319](https://github.com/kurochan001/kirimasim/issues/319) are covered.
- **Still refused, with the position:** what "Not proposed now" lists, and the ordering methods, `$readmem` and `$fread` on a row of a queue or dynamic array.
- **One difference stays.** If `$readmem` ends the run at a word that it cannot take, an array of an object keeps the values from before the task. Any other array has the words that were read before that one.

## Questions for the maintainer

1. **Queues of fixed-size arrays**, as in `byte q[$][2]`, need `fixedRow` in the queue's descriptor.
   - (a) Add it to format 1, written only when present. **Recommended.**
   - (b) Keep refusing such queues until a format 2.

   Grounds: format 1 has this field for dynamic arrays. A file without such a queue stays the same, byte for byte. An older kirimasim rejects a file that has one, with a message.
2. **String literals as arrays of bytes of another size** (5.9).
   - (a) In M5, with the rule above. **Recommended.**
   - (b) Keep refusing them.

   Grounds: the standard says "left justified". Icarus Verilog gives the same result, and Verilator fills from the other side. `$swrite` and `$sformat` use the rule too, as SYSTEM_TASKS 3.13 already says for their first argument.
3. **`==` of associative arrays.**
   - (a) Equal when keys and elements are equal. **Recommended.**
   - (b) Keep refusing it.

   Grounds: 7.4.6 allows equality on whole associative arrays, and does not say how their keys count. Verilator gives the same results.

## Not proposed now

- **References to class properties** (`ref` arguments), and **nonblocking or delayed assignments to them**. Both need a reference to a field of an object that outlives the statement.
- **`ref` to a row**, for the same reason.
- **Rows with more than one dimension**, or with elements that are not integral, and **associative arrays of fixed-size arrays**.
- **Containers of structures that have arrays or containers as members**, also inside other structures ([#299](https://github.com/kurochan001/kirimasim/issues/299)).
- **Functions that return a container of such structures.**
- **`%p` of associative arrays, and patterns for them**: the rest of P16.

## Not confirmed

- The results on Linux, and with the sanitizers.
- How often designs use these forms. The counts are of tests only.

## Approvals this proposal needs

The specification text above, with the answers to the questions, and the removal of the expectations that "Tests" lists.
