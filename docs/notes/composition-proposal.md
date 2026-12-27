# Finding the bugs between mechanisms — proposal

[日本語](composition-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-20. Base `b5b4a62d9`. Status: **approved on 2026-12-20, all three questions with the recommended answer**.

## Why

In a SystemVerilog simulator, most late bugs are not in one construct. They are in a combination: a place of a variable, a way to select a part of it, and a statement that reads or writes it. #324 and #325 were two of them. Each construct had its own matrix, and the pair had none, so the simulator crashed where it had to work or to say "unsupported".

Two things prevent this. The meaning of a target or an operand is decided in one place, which `CLAUDE.md` asks for already. And a test tries the combinations without anybody choosing them.

## Follow-up work

Items tracked from `1e2a3d396` on 2026-12-21. Each completed item links to its evidence.

- [x] **Extend random testing.** [Check classes, dynamic containers and strings against a Python model](#object-program-results).
- [x] **Catch design mistakes early.** [Map all five signals to tests and review questions](#review-examples).
- [x] **Finish [step T](targets-proposal.md), part 2, in the [combination test](../../tests/cli/run_composition_tests.py).** All 752 pending cases now run. They cover nonblocking updates to numeric instance properties (234) and containers of structures with fixed-size array members (518, including 14 element references). The four-state VM, the two-state VM and native execution each gave the expected value in 7,943 cases and the expected error in 1,807. None of the 9,750 cases remain in `REFUSED`. [Reference tests](../../tests/cli/run_struct_array_member_tests.py) also check aliases across waits, queue insertion, deletion and resizing.
- [x] **Preserve the width of one-bit values in constant functions.** [#336](https://github.com/kurochan001/kirimasim/issues/336) is covered by [slang patch 57](slang-patches.md) and [112 checks](../../tests/cli/run_constant_updates_tests.py) per execution mode (11.4.2, 13.4.3). Incrementing 1 stores 0 and decrementing 0 stores 1. The VM, native tier and saved SIR agreed for all seven previously failing seeds, including `20261221002`.
- [x] **Preserve the cast at a typed sequence or property argument.** [#337](https://github.com/kurochan001/kirimasim/issues/337) is covered by [slang patch 58](slang-patches.md) and the [argument matrix](../../tests/cli/run_assertion_formals_tests.py) (16.8.1, 16.12.18, 10.8). The sum of two one-bit ones gives 2 with a two-bit formal and 0 with a one-bit formal. Named, defaulted and forwarded arguments, including untyped controls, pass all 1,560 cases per mode through 129 bits.
- [x] **Resolve enum membership for `$cast`.** [#335](https://github.com/kurochan001/kirimasim/issues/335) updated [value semantics](../spec/VALUE_SEMANTICS.md) 7.4. Compare all bits including X and Z as in an ordinary `case`. At `8ac17f15d` all [external cases](https://github.com/kurochan001/kirimasim-tests/issues/163) matched in the VM, with native execution selected and from saved SIR, with unchanged inputs and expectations (72 with X/Z and 72 with known values). [The local matrix](../../tests/cli/run_enum_membership_tests.py) checks both task and function calls, preservation on failure and argument evaluation order.
- [x] **Index queues of records from the end.** Added `q[$]` and `o.q[$-1]` from [#311](https://github.com/kurochan001/kirimasim/issues/311) to the [composition tests](../../tests/cli/run_composition_tests.py). At `8ac17f15d` each of the four-state VM, two-state VM and native runs checked 10,400 combinations. Values matched in 8,421 and the other 1,979 produced the expected diagnostics for illegal constructs. None were refused.
- [x] **Nest containers of records inside arrays and structures.** Done for [#299](https://github.com/kurochan001/kirimasim/issues/299). The leaves of a type carry the containers and the outer dimensions, and one function says what holds a leaf, so a variable, a property, an argument, a result and a temporary have the same storage ([SIR_SPEC 4.2](../spec/SIR_SPEC.md#42-aggregate-types)). The [matrix of 62 designs](../../tools/gen_enclosed_struct_container_matrix.py) runs six containers in nine enclosing types and nine places, and what programs do with such types besides. The combination test has twelve new places, and the VPI matrix of containers has them too. A fixed-size array between two containers stays refused, with a [diagnostic test](../../tests/cli/run_record_pattern_tests.py).
- [x] **Pass a one-dimensional array member by reference.** At `dcc3db18f` the [matrix](../../tests/cli/run_composition_tests.py) checks `ref` and `const ref` at 32 places. For each of the four-state VM, two-state VM and native runs, 8,485 combinations matched and 1,979 produced the required diagnostics. The [member tests](../../tests/cli/run_struct_array_member_tests.py) check a surviving queue element and the defaults of a missing associative entry across calls and delays ([#338](https://github.com/kurochan001/kirimasim/issues/338)).
- [x] **Capture the selected bits through a virtual interface.** [#340](https://github.com/kurochan001/kirimasim/issues/340) adds [288 cases](../../tests/cli/run_virtual_interface_tests.py) per mode. The scheduled update keeps the original instance, position and value when all three change. The VM, native tier and saved SIR agree for single targets and concatenations.
- [x] **Check multidimensional members and print associative records.** [#338](https://github.com/kurochan001/kirimasim/issues/338) exercises member defaults, subarray references across queue insertions, copies, and both `%p` and `%0p`. The [member tests](../../tests/cli/run_struct_array_member_tests.py) cover integral, string, packed and unpacked keys and both field orders. The VM, native tier and saved SIR preserve the association between each key and its values.
- [x] **Check an explicit default for a missing record.** [#338](https://github.com/kurochan001/kirimasim/issues/338) now covers declarations with only `'{default:PRESET}` for a constant unpacked record. Reading a valid missing key gives the declared value without inserting or warning. Passing a row by reference creates the whole record first. Copying entries and deleting them preserves the destination default (7.8.6, 7.8.7, 7.9.9, 7.9.11). The [tests](../../tests/cli/run_struct_array_member_tests.py) cover automatic declarations, explicit zero, invalid keys, integer and string keys, widths 8, 65 and 129, and saved SIR. Mixed key and default patterns and references to a whole array with an explicit default remain outside this subset.
- [x] **Distinguish argument compatibility from sampling support.** [#341](https://github.com/kurochan001/kirimasim/issues/341) supports a one-element `int` queue passed to an `int` sequence or property argument (6.22.4, 6.24.3, 16.8.1, 16.12.18). On the same [44 external inputs](https://github.com/kurochan001/kirimasim-tests/blob/483b61270/coverage/results/composition-arguments-20261222-kirimasim-efc4dcdb1.json), 41 pass, up from 39. The five type errors and the explicit cast still pass. Three DPI header token checks still differ.
- [x] **Test fixed DPI-C formals separately from open arrays.** [#339](https://github.com/kurochan001/kirimasim/issues/339) covers [32 fixed and 20 open designs](../../tests/cli/run_dpi_array_tests.py), including ranks 1 to 4, negative bounds, both directions, copy-back and saved SIR.
- [x] **Pass dynamic arrays and queues to DPI-C.** [#242](https://github.com/kurochan001/kirimasim/issues/242) adds empty, singleton and larger open arrays and copies through fixed formals. On the same 31 kirimasim-tests inputs, 18 passed and 13 were unsupported in 0.7.1. All 31 passed in that comparison. [#342](https://github.com/kurochan001/kirimasim/issues/342) adds a separate direction check with a C implementation. A dynamic array or queue can supply an open `input` or `inout`. An unsized `output` requires a fixed-size actual (7.7).
- [x] **Check the DPI prototype qualifiers.** [#271](https://github.com/kurochan001/kirimasim/issues/271) supplies the default Annex I.3 definitions of `XXTERN` and `EETERN`. Check caller-defined prototype guards and unrelated names in both C and C++.
- [ ] **Track both DPI macro tokens and values.** On the same [47 external inputs](https://github.com/kurochan001/kirimasim-tests/blob/46859c371/docs/composition.md#open-output), [#342](https://github.com/kurochan001/kirimasim/issues/342) raised the pass count from 42 to 44. Three checks compare replacement lists for `SV_MASK` and `SV_GET_SIGNED_BITS`. All 2,244 numeric combinations matched in a separate check. Keep unsigned arithmetic at the width boundaries and continue reporting both results.
- [x] **Measure the cost of expression and FSM coverage.** The [P12 M4 and M5 results](../measurements/2026-12-22/p12-m4-m5/summary.md) cover both state modes on Ibex and CVA6 at one revision. All 24 complete runs matched the reference CRCs and cycles.
- [x] **Restore the GCC 13 build.** [Added braces](https://github.com/kurochan001/kirimasim/commit/7501148fe353e107591d308a46e02afac82cbc80) around the two conditional `EXPECT_EQ` calls in [the packed DPI test](../../tests/unit/dpi_packed_test.cpp). With the same warnings as the [failed build](../VALIDATION.md#main-2026-12-21), [0.7.1 built and passed all 26,275 tests](https://github.com/kurochan001/kirimasim/actions/runs/50835519604/job/156925052079).
- [ ] **Extend VPI array operations.** [#265](https://github.com/kurochan001/kirimasim/issues/265) covers reads of static variable and net arrays and immediate variable updates. [Array section tests](../../tests/probes/vpi/array_sections.c) check index direction, transfers across rows, X/Z and rejection before changing any element. Check resolution after a driver changes for net array deposits and check that notifications resume on a subsequent write after `vpiPropagateOff`.
- [ ] **Track the macOS ASan runtime of `tools/sir_determinism`.** [An earlier run](https://github.com/kurochan001/kirimasim/actions/runs/50735282236/job/156589134250) timed out after 300.26 s. The test passed in 263.17 s on [GitHub Actions for 0.7.1](https://github.com/kurochan001/kirimasim/actions/runs/50835519604/job/156925051931) and 68.54 s in a parallel local run of the same commit. Keep comparing times because the runner came close to the 300 s limit. The [next hosted ASan run](https://github.com/kurochan001/kirimasim/actions/runs/50915091436/job/157169383318) passed in 217.88 s. [macOS ASan at `482ff4cef`](https://github.com/kurochan001/kirimasim/actions/runs/50946742480/job/157300501583) passed in 280.96 s. Record the runner and revision for each comparison. Retain the sampled designs and the two independent processes per design.
- [x] **Keep the two wide division cases from the [earlier comparison](#random-2026-12-21).** The [external reductions](https://github.com/kurochan001/kirimasim-tests/blob/822620ff8/docs/composition.md#division) cover seeds 20261221040 and 20261221054 and a selected divisor of one from 20300009788 and 20300009857. At `482ff4cef` the four-state VM, two-state VM, native tier, tier check and saved SIR matched the independently checked quotients and remainders in all 15 runs. The [Python checks](https://github.com/kurochan001/kirimasim-tests/blob/822620ff8/tools/test_composition_division.py) compute from the operands in the source. Keep both seeds when rerunning the full comparison.

## Object program results

On 2026-12-21 at `578e7f79e` the [generator](../../tools/random_objects.py) paired each RTL seed with a second program. It changes the order of operations on two objects, including a write through a reference after the caller switches handles. After each operation, a Python model predicts the string, queue, dynamic array and string-indexed associative array in both objects.

For seeds 20261221000 through 20261221299, all 300 object programs matched the model on the VM, in native mode and from saved SIR on macOS arm64. To inspect one, run `python3 tools/random_programs.py --print-objects 20261221054`. The [judge tests](../../tests/cli/check_random_programs.py) inject faults in one mode and in all modes, including when Icarus refuses the RTL program.

The separate RTL comparison with Icarus 14.0 (devel) had 298 matches, one timeout (20261221040) and one difference (20261221054). For the latter, kirimasim and Python agreed on the quotient of two unsigned 128-bit operands. Icarus 13.0 and 14.0 gave a different quotient. Both seeds remain in the comparison.

At `0d61791f9` on macOS arm64, 200 batches of 500 seeds covered 20261231000 through 20261330999 without gaps or repeats. All 100,000 RTL programs agreed across the VM, native execution and saved SIR. An equivalent spelling also agreed on the VM. All 100,000 object programs matched the independent Python model in each mode. This run used no external simulator. To repeat the first batch, run `python3 tools/random_programs.py --kirimasim build/release/src/driver/kirimasim --first 20261231000 --count 500`.

<a id="random-2026-12-21"></a>

### Recheck at `22d04dedf` (2026-12-21)

For the same 100,000 seeds, the VM and saved SIR matched the earlier RTL results and the Python object model. Equivalent RTL spellings also agreed on the VM. The native recheck sampled 10,000 of those seeds, all matching. Native mode can fall back to the VM. With collection at every safe point, ASan and UBSan each matched the Python model on 20,000 object programs.

For seeds 20261221000 through 20261221299, all 300 object programs matched Python. The separate local RTL comparison with Icarus 13.0 had 298 matches. For 20261221040, `vvp` timed out after 120 s. A 192-bit dividend and a 65-bit divisor reproduce the timeout. For 20261221054 the unsigned 128-bit quotient differed. kirimasim agreed with Python on both reduced examples. The original generator at `1e2a3d396` with the `e8ee0347b` simulator reproduced both exceptions.

## Review examples

The [five signals to stop](../../CLAUDE.md) guide review. These tests detect particular consequences of a design mistake. A reviewer still needs to check where the implementation makes each decision.

| Signal | Automated check | Question for review |
| --- | --- | --- |
| Two copies of a value | [Object references](../../tools/gen_property_reference_matrix.py) change a handle while a task waits. | Does a write through an alias reach the original object immediately, including during the wait? |
| A branch for a place and a statement | [Composition tests](../../tests/cli/run_composition_tests.py) vary the place, selection and statement. | Does a bit of a member go through the same selection rule in an assignment and a compound assignment? |
| Looking up a signal by name | [SIR replay](../../tests/cli/run_sir_file_tests.py) removes the name table from a design with two instances. | Does the running task carry a slot number when two signals share the same local name? |
| Recovering meaning from source text | The [same test](../../tests/cli/run_sir_file_tests.py) compares a literal select with a macro expansion and removes the source before replay. | If the text of the call changes, does the bound syntax still determine the target? |
| Treating a possible write as certain | [Virtual writers](../../tools/gen_virtual_writer_matrix.py) switch between a base method and an override. | Can a write made only by the override exclude an independent process or hide a sensitivity? |

## What was checked on 2026-12-20

| Question | Result |
| --- | --- |
| Does every combination of place, selection and statement work, or stop with a position? | 9,750 combinations: 6,383 right, 1,784 refused with a position, 1,583 illegal, **none wrong and no crash**. The same in two states and with generated code |
| Would the test have found #324? | Yes: 24 of 192 combinations crash on 0.7.0 |
| Do random programs give the values of another simulator? | 150 programs: 95 the same as Icarus Verilog 14.0 (devel), 52 that it does not take, 3 different. All differences were examined, and **none is a bug of kirimasim** |
| Do assertions lower their expressions by a path of their own? | No. They use `Lowerer::lowerExpr`, and only the reads are bound to sampled values (`bindSampleReads`) |
| Does VPI keep a second model of the design? | No. Its tables are filled from SIR. The object model is still incomplete (#265, #267) |
| Does anything else take what is only possible as certain? | Yes: virtual methods in `always_comb` (#327), as virtual interfaces did (#326) |

The first row is now a test of every run, `cli/composition`. What is not implemented is a table in it with one row for each mechanism. A combination outside the table has to work, and a row that no combination needs any more is a failure.

## A. Compare random programs every night

TEST_SUITE.md lists differential fuzzing between Icarus, tier 1 and tier 2 under "What is left for P3 and later", to be decided in P3. It was never decided. The nightly job fuzzes `valsem`, the scheduler's model, the compiler and the SDF reader. None of them compares what a whole program prints.

- **The programs.** `tools/random_programs.py` makes one program from one seed. It has variables of up to 128 bits in two and four states, packed structures, arrays, loops, `case`, functions, tasks that take time, `fork` with separate variables, continuous assignments, `always_comb` and clocked registers. It prints every variable after each step. A program has no race by construction, so it has one answer.
- **Between our tiers.** The VM, `--tier=native` and saved SIR print the same. A crash, an internal error or an "unsupported" is a failure too, as the generator uses only what is implemented. Thirty fixed seeds run in each CI run, without Icarus.
- **With Icarus.** The nightly job builds Icarus 13.0 already. It runs 300 programs from a seed made from the date. Icarus is only run. Where it is known to differ from the standard, the generator gives it another spelling with the same meaning, and the list of those spellings names the clause of each.
- **When a program differs,** the job fails and keeps the seed and the program. The standard decides who is right. A bug of kirimasim gets an issue and a row in a matrix; the random program itself is no regression test.
- **Cost.** Measured as processor time on a desktop computer that did other work too: 13 s for 30 programs without Icarus, as in CI, and 28 s for 60 with it. So 300 take about two and a half minutes there.
- **First result (2026-12-20).** 300 programs from seed 20261220000 print the same on the VM, with `--tier=native`, from saved SIR and on Icarus 13.0, which refuses none. Most of the 52 that it refused above select a part of a structure's member at a computed place; it gets a shift and a cast instead. The three differences above had one cause: a 2-state value read at a place that does not exist is 0 (11.5.1), and Icarus gives `x`. The generator leaves such reads out. In 60 programs 90 of the 186 processes that may become generated code did, and 51 programs had at least one.
- **Original scope.** The RTL generator leaves out classes, dynamic containers and strings. The [object programs](#object-program-results) now cover them separately.

The amendment of TEST_SUITE.md moves the item from "What is left for P3 and later" to the cross-checks and states these rules.

## B. Signals to stop, in CLAUDE.md

The rule "Decide meaning in one place" says what to do. It does not say how to notice that a change breaks it. These lines would be added to that section:

> - **Signals to stop:** leave the fix at hand and go back to the one place when the change would
>   - hold one value in two places, or add a function that brings copies back in step;
>   - add an `if` on a combination of a place and a statement;
>   - compare names while a design runs;
>   - fill in what cannot be lowered from the text of the source;
>   - take what is only possible (one of several instances, overrides or objects) as certain.
> - **New places, selections and statements** go into the tables of `tests/cli/run_composition_tests.py` in the commit that adds them. A mechanism that is done takes its row out of the table of what is missing.

## C. The missing targets, as one step before the rest of P16

The table of `cli/composition` has seven rows:

| Mechanism | Clauses | Combinations | kirimasim-tests that stop on it |
| --- | --- | ---: | ---: |
| Containers of structures with array members | 7.10 | 490 | 0 |
| A part of a member of a container's element | 7.10 | 392 | 0 |
| `$cast` to an integral target | 6.24.2, 8.16 | 390 | 7 |
| A nonblocking assignment to a class property | 8.5, 10.4.2 | 234 | 0 |
| `std::randomize` of a member, an element or a property | 18.12 | 224 | 0 |
| A class property as a `ref` argument | 13.5.2 | 39 | 2 |
| A nonblocking concatenation through a virtual interface | 10.4.2, 25.9 | 15 | 0 |

**Proposed:** do the seven as one step T ("targets") before step 4 of the [plan to reduce the Unsupported results](unsupported-reduction-plan.md), the rest of P16.

- **Why together.** All of them are targets, and `Lowerer::placeOf` decides what a target is. Widening it once closes the rows for every statement. Adding the forms one at a time would repeat the bugs that this note is about.
- **Why before the rest of P16.** Checkers (M4) add places for variables, and clocking events on any expression (M1) add statements. Each new place or statement multiplies the gaps that are still open.
- **What it does not do.** It hardly moves the count of Unsupported tests: 9 of 1,087. These forms are in testbenches and not in those tests.
- **The other order** is the rest of P16 first, from M1, with 334 tests, and the targets after it.

Step T begins with its own proposal, with the text of its amendments. Its effort is not confirmed, as nothing was prototyped.

## Questions

1. Is the nightly comparison of random programs adopted as in A, with the amendment of TEST_SUITE.md? Recommended: yes.
2. Are the lines of B added to `CLAUDE.md`? Recommended: yes.
3. Does step T come before the rest of P16? Recommended: yes.

## Not confirmed

- How often designs use the seven mechanisms. The counts are of tests only.
- How much longer the nightly runner takes.
