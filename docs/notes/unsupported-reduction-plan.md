# Plan to reduce the Unsupported results

[日本語](unsupported-reduction-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-19. Base: 0.7.0 (`2171f3d25`). The maintainer asked on 2026-12-19 to lower the number of tests of [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) that end as Unsupported, early in P8 or later, and approved the order of the steps and the new phase P17 (step 3) the same day. This note changes no specification, test or code. Clauses are those of IEEE 1800-2023.

## Where the number stands

| Run | kirimasim | Passed | Unsupported | Failed | Known difference |
| --- | --- | ---: | ---: | ---: | ---: |
| Nightly of 2026-12-17 | `00e538d1` | — | 3,678 | — | — |
| Nightly of 2026-12-19 | `039052772` | 19,698 | 2,431 | 733 | 1 |
| With P16 M2 and M7, 2026-12-19, macOS | after 0.7.0 | 19,891 | 2,240 | 731 | 1 |
| With P17 M1, 2026-12-20, macOS | after 0.7.0 | 20,370 | 1,761 | 731 | 1 |
| With P17 M2, 2026-12-20, macOS | after 0.7.0 | 20,559 | 1,572 | 731 | 1 |
| With P17 M3, 2026-12-20, macOS | after 0.7.0 | 20,711 | 1,420 | 731 | 1 |
| With P17 M4, 2026-12-20, macOS | after 0.7.0 | 20,957 | 1,173 | 732 | 1 |
| With P17 M5, 2026-12-20, macOS | after 0.7.0 | 21,043 | 1,087 | 732 | 1 |
| Before history gates, 2026-12-21, macOS | `b46e1897f` | 20,982 | 1,077 | 803 | 1 |
| With P16 M1 history gates, 2026-12-21, macOS | `6ccf3a309` | 21,049 | 1,010 | 803 | 1 |
| With P16 M1 guarded clocking blocks, 2026-12-21, macOS | `5bc906073` | 21,063 | 996 | 803 | 1 |
| With P16 M1 history event lists and default clocks, 2026-12-21, macOS | `488255974` | 21,064 | 995 | 803 | 1 |
| With P16 M1 clocking input expressions, 2026-12-21, macOS | `68bae47c6` | 21,066 | 993 | 803 | 1 |
| With hierarchical clocking inputs, 2026-12-21, macOS | `fe56c6bcb` | 21,067 | 992 | 803 | 1 |
| With packed DPI access and header declarations, 2026-12-21, macOS | `67d643672` | 21,212 | 992 | 658 | 1 |
| With VPI object comparison and multi-index selection, 2026-12-21, macOS | `0b21244ed` | 21,229 | 992 | 641 | 1 |
| With DPI scope time queries, 2026-12-21, macOS | `18291cd39` | 21,234 | 992 | 636 | 1 |
| Final local check, 2026-12-21, macOS | `22d04dedf` | 21,234 | 992 | 636 | 1 |

At `22d04dedf` the input hashes matched for all 22,863 tests. Each result and diagnostic matched `18291cd39`.

**DPI time.** Five cases covering scope time, units, precision and header declarations went from C build failures to passes. All other results held. From `e8ee0347b` to `18291cd39`, 252 more of the same 22,863 inputs passed (166 former failures and 86 formerly unsupported cases). Every previous pass held. Of the 636 remaining failures, 495 stopped at the C build. Track the other 141 separately from those build errors.

**VPI object comparison.** Of 65 changed cases previously blocked by a C build error, 17 passed, 43 stopped at another C build error and five reached an output comparison. All previous passes held. For the five differences, check internal scopes, specify relations, program and interface relations, initialization expressions and variable enumeration. The [identity tests](../../tests/cli/run_vpi_identity_tests.py) compare a single lookup with successive selections and check live references.

**Packed DPI access.** All 123 cases previously blocked at `SV_CANONICAL_SIZE` now pass, including the 120 related selections. Across the unchanged 22,863 inputs, 144 failures and one unsupported case became passes. One C build failure reached an unsupported import. All previously passing tests still pass. The [bitwise model](../../tests/unit/dpi_packed_test.cpp) checks both planes for every start and legal width in 160 bits, with a nonzero destination to catch unintended clearing on a read. Two remaining checks compare the expansion text of `SV_MASK` and `SV_GET_SIGNED_BITS`. The header uses unsigned arithmetic to avoid invalid shifts. Track those text differences separately from value mismatches.

**Hierarchical clocking inputs.** One further test passed on the same 22,863 inputs. All other results and diagnostics matched `68bae47c6`. The [clocking matrix](../../tools/gen_clocking_condition_matrix.py) includes separate instances for the selected data and the index.

**P16 M1 clocking input expressions.** On the same 22,863 inputs, two more tests passed. One unsupported case with a hierarchical expression reported a different diagnostic. All other results and diagnostics matched `8223706b4`. The [clocking tests](../../tools/gen_clocking_condition_matrix.py) compare input values at four skews, including times before the first event and gaps between events.

<a id="history-clocks"></a>

**P16 M1 history clocks.** Both runs used [the same revision of kirimasim-tests](https://github.com/kurochan001/kirimasim-tests/tree/ebb2dbee850f549b911123d7347de44bf72eff00). All 22,863 input hashes matched. Of the previously unsupported tests, 67 passed. There were no new failures. At this point one procedural clock inference test stayed unsupported with a different diagnostic.

**P16 M1 clocking blocks.** With those same 22,863 inputs, 14 more tests passed, all previously unsupported. No other result or diagnostic changed. The [event matrix](../../tools/gen_clocking_condition_matrix.py) checks the timing of the condition, input publication and pending drives. Clocks of concurrent properties are a separate step. See the [argument width follow-up](composition-proposal.md#follow-up-work).

**P16 M1 history event lists.** The procedural inference case now passes. Against `e8ee0347b`, all 22,863 inputs had the same hashes. The only changes in results or diagnostics were 82 previously unsupported tests that passed. The [history matrix](../../tools/gen_sampled_history_matrix.py) compares the selected samples against a model that filters the time slots independently for each clock.

- A run of 0.7.0 on macOS gave the same four numbers as the nightly of 2026-12-19, which ran on Linux.
- **1,306 of the 3,678 were tests with C code.** The runner of kirimasim-tests recorded them as Unsupported without starting kirimasim. Since its `073df3790` it builds and loads their C code: 521 pass, 730 fail and 55 stop at a form that is not supported.
- **So most of the 733 failures are missing features too.** In 667 tests the C code does not compile, because `svdpi.h` or `vpi_user.h` lacks a name. These are not wrong results. See "The C tests that fail".

## How the tests are counted

Each test is counted once, under the first form that kirimasim reports as unsupported. Two limits follow:

- **A test can stop again at a later form.** The numbers below are the tests that a step lets go on, not a promise that they pass.
- **Generated matrices weigh much.** One missing mechanism can stop a hundred tests that differ only in width or container. The number of tests says how much the count falls, not how often designs use the form.

| Group | Before P16 M2 and M7 | After P17 M5 | Clauses |
| --- | ---: | ---: | --- |
| Forms of [P16](p16-assertions-language-plan.md) | 522 | 335 | 7.12.2, 9.4.2, 11.12, 14, 15.5, 16, 17, 18.17 |
| Whole unpacked arrays and structures: as a value, as a target, compared | 632 | 0 | 6.24.3, 7.6, 10.9, 10.10, 11.2.2 |
| Array methods: `map`, `item.index`, locators of associative arrays | 379 | 1 | 7.12.1, 7.12.4, 7.12.5 |
| Other values and keys of containers | 182 | 61 | 7.5 to 7.10 |
| Unions, tagged unions and patterns | 113 | 113 | 7.3, 12.6 |
| Ports: concatenations, `ref`, methods of a modport | 86 | 86 | 23.2.2, 25.7 |
| Streaming with a `with` clause and other streams | 77 | 78 | 11.4.14 |
| Constraints and randomization | 70 | 72 | 18 |
| Functional coverage | 70 | 70 | 19 |
| System tasks, with `$dumpports` at 24 | 52 | 52 | 20, 21 |
| Nets: `interconnect`, user-defined nettypes | 46 | 46 | 6.6.7, 6.6.8 |
| Processes, mailboxes, events and timing controls | 40 | 38 | 9, 15 |
| Classes and weak references | 40 | 38 | 8 |
| Types as values, `$bits` | 39 | 14 | 6.23, 20.6 |
| DPI-C | 38 | 38 | 35 |
| Timing checks, specify and SDF | 17 | 17 | 30 to 32 |
| Not grouped | 5 | 5 | — |
| Setup that the runner does not give, with ordered library maps at 16 | 23 | 23 | — |
| **Total** | **2,431** | **1,087** | |

## Steps

The last column is arithmetic on first forms: it is what remains if no test stops again at a later form. The measured count will be higher.

| Step | Content | Tests let go on | Left |
| --- | --- | ---: | ---: |
| 1 | The runner builds and loads the C code of tests. **Done in kirimasim-tests on 2026-12-19** | 1,251 | 2,431 |
| 2 | P16 M2 (`let`, events as values, `wait_order`) and P16 M7 (`randsequence`, `shuffle`), right after 0.7.0. **Done on 2026-12-19: 2,240 left as measured** | 188 | 2,243 |
| 3 | **P17:** whole arrays and structures, and array methods | 1,083 | 1,160 |
| T | The seven missing targets of assignments, in one step, before step 4 ([proposal](composition-proposal.md), C; approved 2026-12-20) | 9, which steps 4 and 5 count too | — |
| 4 | The rest of P16, from M1 | 334 | 826 |
| 5 | The other groups, mechanism by mechanism, in the [order](stream-ranges-proposal.md#the-order) approved on 2026-12-25 | 803 | 23 |

- **Step 1:** 1,306 tests less the 55 that still stop. The test suite also changed between the two nightly runs, so 3,678 less 1,251 is not exactly 2,431.
- **Step 2 changes the order of P16.** Its M2 and M7 no longer wait for P12 M4 and M5. Neither depends on the other milestones of P16, and neither touches the assertion engine. Each still begins with a proposal of its own.
- **Before step 4 (approved 2026-12-24):** the forms that stop UVM, ports made of several signals, and tagged unions with patterns come first, in the [order](feature-gaps.md#order-of-work) of the comparison with other simulators. VPI follows step 4.
- **Step 4 counts 131 tests for P16 M1 today.** The [plan of P16](p16-assertions-language-plan.md) has 128, from its survey at `84430350`.

## The C tests that fail

**Update on 2026-12-21.** Of the 667 cases that stopped at a C build error at `e8ee0347b`, 165 passed at `18291cd39`, 495 still stopped during the build, six reached a comparison and differed, and one reached an unsupported DPI import with a fixed-size array. All 123 cases blocked by `SV_CANONICAL_SIZE` passed. Of the 60 blocked by `vpi_compare_objects`, 12 passed, 43 reached another build error and five showed the reflection differences listed above.

To check next, group the remaining C errors by the first name the compiler reports. These include `s_vpi_arrayvalue` (21), `p_vpi_attempt_info` (20), `vpiPort` (17) and `vpiGateArray` (15). Rerun each group through execution after the first diagnostic clears.

### Original breakdown on 2026-12-19

At the time, 730 C tests counted as failures. The table records the first obstacle in each case and links to the relevant issues.

| What is missing | Tests | Issue |
| --- | ---: | --- |
| `SV_CANONICAL_SIZE` and, behind it, the SV 3.1a functions of `svdpi.h` (H.14). 120 of the tests come from one matrix | 123 | [#283](https://github.com/kurochan001/kirimasim/issues/283), [#271](https://github.com/kurochan001/kirimasim/issues/271) |
| `vpi_compare_objects` | 60 | [#265](https://github.com/kurochan001/kirimasim/issues/265) |
| The array value structure | 21 | [#283](https://github.com/kurochan001/kirimasim/issues/283) |
| Other names of VPI objects, properties, routines, assertions and coverage | 463 | [#265](https://github.com/kurochan001/kirimasim/issues/265) to [#274](https://github.com/kurochan001/kirimasim/issues/274) |
| The C code compiles, and the result differs | 63 | the issues above |

The 123 cases in the first row were the largest group with one shared cause.

## P17: whole arrays and structures, and array methods

P17 comes after P16 M2 and M7 and before the rest of P16 (approved 2026-12-19; the other choice was to add the milestones to P16). It covers 1,083 tests: the 632 and 379 of the table, and 72 of "other values and keys of containers" that need the same bit-stream cast.

| Milestone | Content | Clauses | Tests |
| --- | --- | --- | ---: |
| M1, done on 2026-12-20 ([result](p17-m1-proposal.md#result-2026-12-20)) | `item.index` in every `with` clause, the method `map` of fixed, dynamic and associative arrays and queues, and the locators of associative arrays | 7.12.1, 7.12.4, 7.12.5 | 475 |
| M2, done on 2026-12-20 ([result](p17-m2-proposal.md#result-2026-12-20)) | Unpacked array concatenation with whole arrays among its items, and into every kind of array; queues and dynamic arrays assigned to fixed-size arrays | 7.6, 10.10 | 180 |
| M3, done on 2026-12-20 ([result](p17-m3-proposal.md#result-2026-12-20)) | Assignment patterns as targets | 10.9 | 153 |
| M4, done on 2026-12-20 ([result](p17-m4-proposal.md#result-2026-12-20)) | Bit-stream casts from and to unpacked structures and dynamic arrays | 6.24.3 | 216 |
| M5, done on 2026-12-20 ([result](p17-m5-proposal.md#result-2026-12-20)) | Comparison of whole arrays and the single forms that are left | 7.6, 11.2.2 | 59 |

- **Why a phase of its own:** P16 is about assertions and the language around them. These forms share other code: what a whole array or structure is when it is read, written or passed on.
- **Why before the rest of P16:** five milestones reach three times as many tests as the rest of P16, and none of them waits for another phase.
- **One place for the meaning:** the front end now decides in several functions which expressions can be the source or the target of a whole-array assignment. M1's proposal first says where that is decided once, so that M2 to M4 add a source or a target there and not in each statement (CLAUDE.md, "Decide meaning in one place").

### What each milestone delivers

1. A proposal with the text of any amendment in `docs/spec/`, approved before the work starts.
2. A matrix test of the mechanism, made by a generator: place, way of reading or writing, container, and element type.
3. The same results on the VM, in native execution and from saved SIR.
4. The nightly's count of Unsupported before and after it, in the commit that closes the milestone.

## How the count is followed

- The nightly of kirimasim-tests gives the count each day.
- After each milestone the tests are grouped again by their first form, as a test that goes on may stop at another one. The table of this note is updated with the date.
- A test that goes on and then fails is a defect of kirimasim or of the test, and gets an issue in the repository it belongs to. It is not set back to Unsupported.

## Not confirmed

- How many tests stop again at a later form. No count was made beyond the first one.
- The effort of each milestone. Nothing was prototyped.
- Whether the 16 tests of ordered library maps need work in kirimasim or in the runner.
- How often designs use the forms of P17. The counts are of tests only.
