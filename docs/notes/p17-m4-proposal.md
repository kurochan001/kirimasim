# P17 M4: bit-stream casts of unpacked types — proposal

[日本語](p17-m4-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `18b858aad`. Status: **approved on 2026-12-20**, with the recommended answer to each question. It covers milestone M4 of P17 in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md), and [#301](https://github.com/kurochan001/kirimasim/issues/301). M4 is done; see "Result". Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, on the same base, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository.
- Verilator 5.054, Icarus Verilog 13.0 and 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **Casts between any two bit-stream types work**: structures, arrays, queues, dynamic arrays and strings, also inside each other. An example is `bytes_t'(packet)`, and `packet_t'(bytes)` back.
- **#301 is fixed.** Today some of these casts give a wrong value with no message.
- **A size that does not fit at run time ends the run with an error**, as streams do today (question 1).
- **`$bits` of dynamically sized data works**, through the same walk over the value (question 2).
- **No new SIR instruction, no kernel or VM change.**
- **Tests:** with the prototype, 246 more tests of kirimasim-tests pass, and no test that passed fails. Unsupported goes from 1,420 to 1,174.

## 1. What the standard says

- **Bit-stream types (6.24.3):** integral, packed and string types, and unpacked arrays, structures and classes of them, to any depth. Queues, dynamic and associative arrays count as arrays.
- **Two steps:** the source becomes one packed value, 4-state if any part of it is. The target is then filled from the left. A 2-state part of the target turns X and Z into 0.
- **Order:** element 0 of a queue, dynamic array or string comes first, in the most significant bits. An associative array gives its elements in index order.
- **Dynamically sized parts of the target:** the first one takes the bits that the fixed-size parts do not need. Later ones are left empty.
- **Sizes that differ:** a compile-time error when both sizes are fixed. Otherwise an error at compile time or at run time, as soon as the difference is known.
- **Not allowed:** an associative array or a class as the target, and a class handle with local or protected members as the source, except `this`.
- **`$bits` (20.6.2):** the number of bits of an expression as a bit stream, 0 for dynamically sized data that is empty.

slang checks the types, and every size that is known at compile time.

## 2. Today

| Form | Today | Tests of kirimasim-tests that stop there |
| --- | --- | ---: |
| A cast to a structure or array, from packed or dynamic data | refused, or a wrong value (#301) | 145 |
| A cast to a queue or dynamic array | refused, or a wrong value or an internal error (#301) | 72 |
| A cast from unpacked data to a packed type | refused | 5 |
| `$bits` of dynamically sized data | refused | 25 |

**Other simulators** on our own small programs:

| Program | Verilator 5.054 | Icarus Verilog 13.0 and 14.0 (devel) |
| --- | --- | --- |
| structure to another structure of the same size | internal error | unpacked structures are not supported |
| `byte` dynamic array of 4 to `int` | refused as unsupported | `01020304`, as expected |
| the same with 5 elements | refused as unsupported | a run-time error, and the run stops |
| structure with a queue to a dynamic array, and back | refused as unsupported | unpacked structures are not supported |
| string to a dynamic array of `byte` | refused as unsupported | refused as unsupported |

## 3. The rules

- **When a cast regroups bits:** when the two types are not cast compatible (6.22.4). Otherwise it converts element by element, as today. slang decides this and marks the cast.
- **The operand is evaluated once**, whole, before any target is written. `$bits` does not evaluate its operand (20.6.2), so it stays refused for dynamically sized data in an expression with side effects, such as `$bits(q[i++])`.
- **A size that does not fit at run time:** `error: the source of this bit-stream cast has not the size of its type`, at the cast, and the run ends with exit code 2 (question 1).
- **A target whose first dynamic part has elements that are dynamic themselves**, such as a queue of queues: it gets one element, which takes all the bits, or none when no bits are left. The standard is silent on this; slang's constant evaluation does the same.
- **Strings:** a string as the source gives one byte per character. A string as the target leaves out bytes of value zero, as today for streams (VALUE_SEMANTICS 7.6 and 8).
- **Bounded queues:** elements beyond the bound are dropped with a warning, as for any other cast to such a type.
- **Streams as the operand:** `struct_t'({>>{a, b}})` follows the same rules. Casts of streams to the types that work today keep their rules (VALUE_SEMANTICS 8).

## 4. Where the meaning is decided

One new file of `front`, `lower_bitstream.cpp`:

| Function in `front` | What it decides | Who uses it |
| --- | --- | --- |
| `regroupsBits` | whether a conversion regroups bits | every place that looks through a conversion today; #301 is that they did not ask |
| `BitWriter` | the order of the bits of a value | casts, and the operands of streams |
| `BitReader` | how a target takes its bits, and the check of the size | casts |
| `bitCount` | how many bits a value has | `$bits` |

- **Fixed sizes:** the value is one concatenation, and the target takes parts of it. No loop runs.
- **Dynamic sizes:** the bits go through a queue. Its elements are as wide as the greatest common divisor of the parts, so that bytes travel as bytes. A queue or dynamic array that already has such elements is read where it is.
- **Streams** have a walk of their own today. They use `BitWriter` instead, and so also take associative arrays and structures with dynamic members (question 3).

## 5. What works with the prototype

A generator made 9,344 programs, and a Python model of 6.24.3 gives their expected values. On the VM:

- **8,617** gave those values. A smaller set of 1,853 also ran with `--tier=native`: 1,797 gave the values there too, and the other 56 are refused on both.
- **549** are refused for a form that is refused today for every value (see "Not proposed now").
- **174** stop with the internal error of [#307](https://github.com/kurochan001/kirimasim/issues/307), which is there without a cast.
- **4** end with the size error of section 3 where the model expected a value. The error is right: they cast to a string and back, and the string had dropped a zero byte. The model does not count that yet.

They cover:

- **Types:** 29 sources and 27 targets: vectors, arrays of one and two dimensions, structures, arrays of structures, structures with dynamic members, strings, queues, dynamic arrays, queues of structures, queues of queues, arrays of queues, associative arrays as sources.
- **Places:** static and automatic variables, nonblocking assignments, `always_comb`, class methods, returned values, arguments, casts of casts.

Further small programs cover continuous assignments, sizes that do not fit, initial values, parameters, elements of a concatenation, conditional operators, comparisons, `%p`, `case`, side effects of the operand, vectors of 1,024 bits, and the illegal programs of section 1.

## 6. Speed

User time in seconds on the VM, the least of 5 runs; Apple M5 Max, nothing else running. "By hand" does the same work with selects, concatenations and loops. The packets have 68 bytes.

| Program | By hand | Cast | Ratio |
| --- | ---: | ---: | ---: |
| structure of 64 bits to a vector, 1,000,000 times | 0.115 | 0.120 | 1.04 |
| vector to that structure, 1,000,000 times | 0.117 | 0.122 | 1.04 |
| packet with a dynamic array to bytes, 10,000 times | 0.143 | 0.133 | 0.93 |
| bytes to that packet, 10,000 times | 0.138 | 0.132 | 0.96 |
| bytes to `int` elements, 10,000 times | 0.075 | 0.064 | 0.85 |
| bytes to single bits, 2,000 times | 0.238 | 0.179 | 0.75 |

A program that packs queues with `{>>{...}}` and `{<<8{...}}` takes 0.90 s where it took 1.00 s, from the new walk over the operands. Existing designs without such streams keep their SIR, and so their speed.

## Proposed specification text

### VALUE_SEMANTICS 7.4

In place of the item on bit-stream casts:

> - **Bit-stream casts (6.24.3; P17 M4).** Between packed types of equal width the bit pattern stays as it is. A cast that involves an unpacked type or a string, and whose types are not cast compatible (6.22.4), takes the source as one stream of bits and fills the target with it from the left. The bits of a value are in the order of section 8: an array's from its left bound, a structure's in declaration order, those of queues, dynamic arrays and strings from element 0, and those of associative arrays in index order. A 2-state part of the target turns X and Z into 0. The first dynamically sized part of the target takes the bits that the fixed-size parts do not need, and later ones are left empty. If its elements are dynamically sized too, it gets one element with all those bits, or none without them (rule of this document; the standard does not settle it). A string leaves out bytes of value zero, as in 7.6. The operand is evaluated once, before the target. When the size known at run time does not fit the type, the run ends with a design error at the cast (SIR_SPEC 5.10; rule of this document, as the standard asks for an error and does not say what follows it). Class handles as the source are not supported yet.

### VALUE_SEMANTICS 8

The item on what streams do not support yet becomes:

> - Associative arrays and dynamically sized items inside structures and arrays are operands like the others, in the order of 7.4 (P17 M4). As targets of unpacking they are not supported yet, nor are class handles and `with [...]` ranges.

### SYSTEM_TASKS 8

Added to `$bits`:

> Of dynamically sized data it gives the number of bits that a bit-stream cast would take at that moment (20.6.2; P17 M4). As the expression is not evaluated, one with side effects is not supported there yet.

### Other documents

> **TEST_SUITE**, a new section "P17 M4 matrix": the generator of "Tests" below.
>
> **SIR_SPEC, SCHEDULER_SPEC:** no change.

## Tests

`tools/gen_bitstream_cast_matrix.py`, with these axes:

- **Source type** and **target type**: those of section 5, with widths around 8, 32, 64 and 128 bits, 2-state and 4-state.
- **Place:** those of section 5.
- **Values:** with X and Z; dynamic parts that are empty, of one element and of more than 64.
- **Sizes that do not fit:** at run time, in each place, and at compile time.
- **`$bits`** of the same values.
- **Illegal neighbours:** associative arrays and classes as targets, classes with local members as sources.

Pairs of axes are covered, not every combination. The oracle is a Python model of 6.24.3. Every cell runs in the VM, natively and from saved SIR. Mutants cover each rule of section 3.

With the prototype, all but two of kirimasim's own 24,926 tests pass. Those two check the table of mutants, where the text of one mutant has changed. The SIR of the suite changes only in 39 tests that stream dynamic data (`dynamic_stream_*`), and they still pass.

## Steps

1. The specification commit, with the text above.
2. The functions of section 4 and every entry that #301 lists, with the matrix.
3. `$bits` of dynamically sized data.
4. The operands of streams.
5. The counts of kirimasim-tests before and after, the reference manual and P1_SUPPORT.

Each step is a commit that passes the matrix as far as it has grown.

## Result (2026-12-20)

- kirimasim-tests on macOS: 20,957 tests pass where 20,711 did, and 1,173 stay Unsupported where 1,419 did. No other test changes.
- The [matrix](../../tools/gen_bitstream_cast_matrix.py) has 142 tests. All but the illegal neighbours pass on the VM, in native execution and from saved SIR.
- **The SIR of existing designs changes only where they use streams.** Of the 22,657 tests that kirimasim's own suite had before, 122 changed, and they still pass.
- The times of section 6 also hold for the final code: measured again, none of them differs by more than 5%.
- **Still refused, with the position:**
  - what "Not proposed now" lists;
  - `$bits` of dynamically sized data when the expression has side effects, as it must not be evaluated (20.6.2);
  - a string literal as a fixed-size array of bytes when the two sizes differ. 5.9 has a rule of its own for it, which is not the one of 6.24.3, and the text above does not have it.
- #306 and #307 were fixed first, in commits of their own.

## Questions for the maintainer

1. **A size that does not fit at run time**, as in `int'(d)` with five bytes in `d`.
   - (a) Report an error at the cast and end the run. **Recommended.**
   - (b) Report an error, give the default value of the type, and go on.

   Grounds: the standard asks for an error and says no more. (a) is what streams do today, and what Icarus Verilog does for this cast. M2 goes on after such an error, but 7.6 says there that nothing is assigned. A cast can stand in the middle of an expression, where a value is needed.
2. **`$bits` of dynamically sized data in M4.**
   - (a) In M4. **Recommended.**
   - (b) In P16, with the other single forms.

   Grounds: 20.6.2 defines it by the same stream of bits, and 25 tests stop there.
3. **The operands of streams.**
   - (a) In M4, through `BitWriter`. **Recommended.**
   - (b) Keep the walk that streams have.

   Grounds: 11.4.14.1 uses the cast for them, so the order of the bits would otherwise be written twice.

## Not proposed now

- **Class handles as sources.** 6.24.3 does not say what a null handle gives, and objects can form cycles. Two tests of kirimasim-tests stop there.
- **Unpacking a stream into a structure with dynamic members**, and `with [...]` ranges, where 68 tests stop.
- **A faster queue of bits for streams.** Streams keep their queue of single bits.
- **Arrays of arrays that are assigned, not cast**: [#306](https://github.com/kurochan001/kirimasim/issues/306) and M5.
- **What is refused today for every value, not only for casts:** whole arrays in class properties (M5), functions that return a queue or dynamic array of structures, and whole parameters of an unpacked structure type. `$countbits` and its relatives stay without dynamically sized data; two tests stop there.
- **Fixed-size arrays in static variables as arguments of class methods**, which stop with an internal error today: [#307](https://github.com/kurochan001/kirimasim/issues/307).

## Not confirmed

- The results on Linux, and with the sanitizers.
- How often designs use these casts. The counts are of tests only.

## Approvals this proposal needs

The specification text above, with the answers to the questions.
