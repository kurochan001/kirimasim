# P17 M3: assignment patterns as targets — proposal

[日本語](p17-m3-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `4e519aa0d`. Status: **approved on 2026-12-20**, with the recommended answer to each question. It covers milestone M3 of P17 in the [plan to reduce the Unsupported results](unsupported-reduction-plan.md). M3 is done; see "Result". Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim at the base, for today's behaviour.
- **A prototype of this proposal**, on the same base, with all of kirimasim-tests and kirimasim's own tests. It is not in the repository.
- Verilator 5.054, Icarus Verilog 13.0 and 14.0 (devel), by running them only.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **`'{a, b, c} = arr` works**, and so does `t'{a, b, c} = arr`. Each element of the array or structure on the right goes to the variable at its position.
- **Where:** blocking, nonblocking, delayed and continuous assignments, `output` and `inout` arguments, and output ports.
- **Elements that are not of a bit-stream type**, such as `real`, become an error, as 10.9 says. slang accepts them (question 1).
- **No new SIR instruction, no kernel or VM change.** The SIR of kirimasim's own tests does not change.
- **Tests:** with the prototype, 152 more tests of kirimasim-tests pass, and no test that passed fails. Unsupported goes from 1,572 to 1,420.

## 1. What the standard says

- **Form (10.9):** a pattern on the left side lists its elements by position. Names, `default` and replication are not allowed there.
- **Elements (10.9):** each one has a bit-stream type that is assignment compatible with the element on the right, and the same number of bits.
- **With a type (10.9):** `t'{...}` has the type `t` of its own. Without one, the pattern takes its type from the other side.
- **What an element may be (A.8.5):** whatever can be assigned to there: a variable or net, a select, a concatenation, or another pattern. In a continuous assignment to nets, the elements are nets.
- **Where (10.8):** assignments, output and inout arguments of subroutines, and output ports.
- **Not with `force` or the procedural `assign`:** 10.6 lists what they take, and a pattern is not in the list.

slang already checks the positions, the number of elements, the number of bits, and that each element can be assigned to.

## 2. Today

| Form | Today | Tests of kirimasim-tests that stop there |
| --- | --- | ---: |
| A pattern whose type is an unpacked array or structure, as the target of an assignment | refused | 150 |
| A pattern whose type is packed, in any place | refused | 2 |
| A pattern whose type is unpacked, as an output or inout argument or on an output port | refused | the same 2 |
| A pattern of nets in an `alias` statement or on an inout port | works | 0 |

One generated family of kirimasim-tests has 144 of these tests. The plan counted 153. Three of those assign a whole array to a class property (`obj.arr = '{...}`), which is in M5 as decided for M1 and M2. Two others, for arguments and ports, belong here.

**Other simulators** on our own small programs:

| Program | Verilator 5.054 | Icarus Verilog 13.0 and 14.0 (devel) |
| --- | --- | --- |
| `'{a, b, c} = arr` | refused as unsupported | syntax error |
| `t'{a, b, c} = arr`, blocking and nonblocking | works | syntax error |
| `s_t'{a, x} = s`, an unpacked structure with the values 7 and 8 | compiles, and prints `0 0` | unpacked structures are not supported |
| `assign t'{u, v} = s` | syntax error | syntax error |
| `t'{a, b, c} = '{b, c, a}` for `1 2 3` | `2 3 2` | syntax error |
| `t'{u, v} = s` with `real` elements | accepted | syntax error |

By VALUE_SEMANTICS 3.13 the fifth row gives `2 3 1`, since every value is read before any is written.

## 3. The rules

- **Order:** the values of the right side are computed first. Then the selects in the pattern are evaluated once each, from the left. Then the elements are written, from the left.
- **The same variable twice:** the last element that names it wins, as a result of that order.
- **An index outside its array:** that element is not written, as for any other assignment, and the others are.
- **Delays and events:** as for a whole array today. `'{...} = #d x` takes the values now and evaluates the selects after the delay. `'{...} <= #d x` does both now.
- **Packed patterns:** they work like a concatenation of their elements.
- **A source whose size is known only at run time:** `t'{a, b, c} = q` follows the rule of M2. When the size differs, nothing is assigned.
- **`inout` arguments:** the selects are evaluated at the call and again on return, as for every other actual (SIR_SPEC 8).
- **Not a bit-stream type:** `error: an element of an assignment pattern that is assigned to must have a bit-stream type`. This holds for `real`, events and `chandle`. Strings, queues and classes are bit-stream types (6.24.3).

## 4. Where the meaning is decided

| Function in `front` | What it decides | Who uses it |
| --- | --- | --- |
| `targetPlaces` | the single variables behind a target, in order: those of each element of a pattern, or those of an array or structure | every user below |
| `targetStores` | the writes that give a target the values of a variable | delayed assignments, output and inout arguments, output ports |
| `patternTargets` | the elements of a pattern that is a target, with the check of their types | `targetPlaces`, and the place of a packed pattern |

- Arguments and ports had their own code for the target. They use `targetStores` instead, so a pattern needs no branch there. An output port can then also be connected to a slice, which is refused today.
- `alias` statements and inout ports of nets already take patterns apart, through `netLvalueParts`. That stays.
- slang wraps each element of such a pattern. `patternElements` takes the wrapping off, so that the values of an `inout` pattern are read by the code that reads any other pattern.

## 5. What works with the prototype

106 small programs gave the expected output, on the VM and with `--tier=native`. 25 illegal programs stay errors. They cover:

- **Elements:** variables that are static, automatic, hierarchical, in a class or behind a virtual interface; elements and slices of arrays, also with an index known at run time; elements of queues and associative arrays; members; bits and parts; concatenations; nested patterns; whole arrays and structures.
- **Types:** 2-state and 4-state, signed and unsigned, enumerations, strings, queues, and packed and unpacked structures.
- **Places:** blocking and nonblocking assignments, each with delays and events; `assign` to variables and nets, with delays and strengths; `always_comb`, whose sensitivity includes the index of a select in the pattern; `always_ff`; a `for` initialization; arguments of functions, tasks, methods and constructors; ports, by position and by name.
- **Illegal programs:** a wrong number of elements or bits, names, replication, a literal, a constant, a net in a procedure, types that are not compatible, two continuous drivers of one variable, and `force`.

## 6. Speed

User time in seconds, the least of 5 runs of 3 million assignments; Apple M5 Max, nothing else running. "By hand" assigns the elements one by one.

| Program | By hand | Pattern | Ratio |
| --- | ---: | ---: | ---: |
| `'{a, b, c} = arr` | 0.262 | 0.259 | 0.99 |
| `'{v0, ..., v7} = w` | 0.407 | 0.416 | 1.02 |
| `s_t'{a, x, c} = s` | 0.261 | 0.259 | 0.99 |
| `t'{a, b, c} = '{b, c, a}`, by hand with three more variables | 0.399 | 0.289 | 0.72 |
| `p_t'{x, y} = p`, by hand `{x, y} = p` | 0.252 | 0.247 | 0.98 |

The ratios with `--tier=native` are the same within 0.02. The SIR of existing designs does not change, so neither does their speed.

## Proposed specification text

### VALUE_SEMANTICS 3.13

A new item, after the one on sources whose size is known only at run time:

> - **Assignment patterns as targets (10.9, A.8.5; P17 M3).** The elements of the pattern are matched with those of the value by position, an array's from its left bound and a structure's in declaration order. Every value is computed first. Then the selects in the elements are evaluated once each, from the left, and then the elements are written, from the left (rule of this document; the standard does not set the order). So the last of two elements that name the same variable wins. An element whose select is invalid is not written, and the others are. A pattern of a packed type is assigned like the concatenation of its elements. Delayed forms evaluate the selects when they do for any other target. The same holds for output and inout arguments, whose copy on return is such an assignment, and for output ports. An element whose type is not a bit-stream type (6.24.3) is an error, which kirimasim reports, as slang accepts it.

### Other documents

> **TEST_SUITE**, a new section "P17 M3 matrix": the generator of "Tests" below.
>
> **SIR_SPEC, SCHEDULER_SPEC:** no change.

## Tests

`tools/gen_pattern_target_matrix.py`, with these axes:

- **Element of the pattern** and **type**: those of section 5, with widths around 32, 64 and 128 bits.
- **Type of the pattern:** fixed arrays that count up and down, arrays of arrays, unpacked and packed structures, and nested ones; with and without a type in front.
- **Source:** a variable, a pattern, a function call, a conditional, a concatenation, and a queue of the right and of a wrong size.
- **Place:** those of section 5.
- **Order and aliases:** targets among the sources, one variable twice, selects with side effects, and invalid indices.
- **Illegal neighbours:** those of section 5, and elements that are not of a bit-stream type.

Pairs of axes are covered, not every combination. The oracle is a Python model of 10.9 and 3.13. Every cell runs in the VM, natively and from saved SIR. Mutants cover each rule of section 3.

The prototype breaks no existing expectation. Of kirimasim's own 24,739 tests, only the two that check the mutant tables fail: five rows of those tables name source lines that change, and need their new text. The SIR of the 20,615 test programs that compile is the same as before.

## Steps

1. The specification commit, with the text above.
2. The functions of section 4, with today's targets on them. The SIR of existing designs does not change.
3. Patterns as targets of assignments, with the check of their types, and the matrix.
4. Arguments and ports.
5. The counts of kirimasim-tests before and after, the reference manual and P1_SUPPORT.

Each step is a commit that passes the matrix as far as it has grown.

## Result (2026-12-20)

- kirimasim-tests on macOS: 20,711 tests pass where 20,559 did, and 1,420 stay Unsupported where 1,572 did. No other test changes.
- The [matrix](../../tools/gen_pattern_target_matrix.py) has 183 tests, 37 of them illegal neighbours. The others pass on the VM, in native execution and from saved SIR.
- **The SIR of existing designs does not change.** It was compared for every test of kirimasim's own suite that gave SIR before.
- **Steps 2 to 4 are one commit.** Assignments, arguments and ports share the functions of section 4.
- **More than the prototype did:** an error names the innermost element that is wrong, and a nonblocking assignment to an automatic variable inside a pattern is the same error as outside one. slang checks every other target, but not the elements of a pattern.
- The times of section 6 also hold for the final code: the SIR of those ten programs is the same.
- **Still refused, with the position:** what "Not proposed now" lists, and `output` and `inout` arguments that are fixed-size arrays of queues or dynamic arrays (M5).

## Questions for the maintainer

1. **Elements that are not of a bit-stream type**, such as `'{r, i} = s` with a `real` variable `r`.
   - (a) Report an error in kirimasim. **Recommended.**
   - (b) Accept them, as slang and Verilator do.
   - (c) Report the error in slang, with a patch on the fork.

   Grounds: 10.9 asks for bit-stream types, and kirimasim rejects illegal input by default. Two tests of kirimasim-tests expect the error. (c) needs a new pin for a check that fits in one function here.
2. **Two elements that name the same variable**, as in `'{a, a} = arr`.
   - (a) Accept it; the last element wins. **Recommended.**
   - (b) Report an error.

   Grounds: the standard does not forbid it, and slang accepts it. With an index known only at run time it could not be found at compile time.
3. **Arguments and ports in M3.**
   - (a) In M3. **Recommended.**
   - (b) In M5, with the single forms that are left.

   Grounds: 10.8 names them together with assignments, and the same function serves them.

## Not proposed now

- Whole fixed-size arrays in a class property, as targets, sources, arguments and in comparisons: M5, as decided for M1 and M2. Three tests of kirimasim-tests stop there.
- Nonblocking and delayed assignments to class properties. They are refused for every source.
- `'{a, b, c} = q` without a type, where `q` is a queue or dynamic array. slang refuses it, as the pattern takes its type from the right side and the number of elements is not known there.

## Not confirmed

- The results on Linux, and with the sanitizers.
- How often designs use these forms. The counts are of tests only.

## Approvals this proposal needs

The specification text above, with the answers to the questions.
