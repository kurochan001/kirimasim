# P7 exit · 0.7.0

[日本語](p7-exit.ja.md) · This English text is the main version.

**P7 is complete.** On December 19, 2026, the maintainer authorized release 0.7.0 once the [approved conditions](p7-exit-proposal.md) held, with one exception to G12. The decision uses the measurements of [039052772](https://github.com/kurochan001/kirimasim/commit/0390527726db569f24c7746ca80f28fc96cead37) and [PERFORMANCE section 2](../spec/PERFORMANCE.md). The release changes the version and documentation. No performance limit or test expectation changed.

[Measurements, methods and raw samples](../measurements/2026-12-19/p7-exit/README.md) · [CI](https://github.com/kurochan001/kirimasim/actions/runs/50404294388) · [Release](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.0)

## Results

| Gate | Evidence |
| --- | --- |
| G1 · Correctness | All five CoreMark CRCs and exit cycles matched. All 25 daily outputs matched at both lengths. All five SPI tests matched between source and saved SIR, including the transfer and scoreboard checks. |
| G2 · Ibex four-state | 4.9765× Icarus (floor 3×). Time 0.9963× the December 13 reference (limit 1.05×). |
| G3 · Ibex two-state | 1.0416% of Verilator (floor 1%). Time 1.0026× the reference (limit 1.05×). |
| G4 · CVA6 two-state | 0.4010% of Verilator (floor 0.30%). |
| G5 · Fixed 25 | 1.2299× VM speed, 99.01% of the reference (floor 95%). Largest increase in time was 5.43%, below the 10% investigation threshold. |
| G6 · UVM | The ten medians were 0.707–0.828× W5 (limit 1.05×). We measured functional, line, branch and toggle coverage costs. W5 used UVM 2020.3.1. The exit uses 2020.3.2, with the warning difference documented. |
| G7 · External UVM | Both candidates tried. Verilator rejected two sequence references. Xezim transferred different MOSI and MISO data. The comparison remains pending under the approved rule. |
| G8 · Parallel execution | [M5](../measurements/2026-12-19/p7-exit/README.md) measured 1–8 threads with identical output. 1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h. One thread per independent test gave the best throughput with four simulation threads in total. |
| G9 · Name table | The [registered check](../../tests/context/run_name_table.py) found all 1,872 declarations on both paths (fixed 25 and Ibex). |
| G10 · Verification | Linux and macOS CI passed. All 24 local CI steps passed, with 23,993 CTest cases each in dev, ASan and UBSan and 23,994 in Release. Nightly results follow below. |
| G11 · Publication | The decision and measurements accompany the README, status history, changelog and 0.7.0 release. |
| G12 · Defects | At the freeze (2026-12-19 07:50:10 JST) the query `is:issue is:open label:bug` returned two issues: [#286](https://github.com/kurochan001/kirimasim/issues/286), `force` and `release` of an array element or a structure member, and [#287](https://github.com/kurochan001/kirimasim/issues/287), `==?` and `!=?` on class handles. The maintainer decided to release without their fixes. In both, slang stops legal code with an error. Neither is a regression from 0.6.1, and no measured workload uses these forms. A first series the same day, on `9559fb63b`, met the limits too, but [#284](https://github.com/kurochan001/kirimasim/issues/284), a regression from 0.6.1, was found after it. We fixed it together with [#285](https://github.com/kurochan001/kirimasim/issues/285) and measured again. |

## Nightly checks

The last complete [nightly run](https://github.com/kurochan001/kirimasim/actions/runs/50169391574) before the exit commit tested `59af0d0bf` on December 17, 2026 (UTC). Nineteen of its 52 jobs passed, among them the sanitizers with and without Z3, ThreadSanitizer, fuzzing, GCC 16, C++26, Arm Linux and sv-tests. The other 33 failed for the reasons below. The [next run](https://github.com/kurochan001/kirimasim/actions/runs/50397413235), on `8fa0b9215`, was cancelled before it ended.

- **`slang-main` (1 job)** builds against slang's newest upstream commit instead of the pinned one. 1,357 of 23,991 tests failed there. The pinned build does not use that commit.
- **`mutants` (32 jobs)** put a deliberate mistake into the sources and expect a test to fail. Each job stopped at its limit of 280 minutes. Of 2,224 mistakes, 634 ran, 632 were caught and 1,590 were not reached. The jobs rebuilt too much, as their compiler cache had been evicted. A fix is ready and follows this release.
  - **Two mistakes were not caught.** One, in nets with a delay, is caught since `f18dc8ff1`. The other evaluates the index of a VPI argument twice. It changes no result, as that path admits only arguments without side effects: 13 designs gave the same output with it.
  - **Eight times a test failed on the unchanged sources** and then passed when it ran alone: `cli/lib_create` four times, `tools/fuzz_corpus` three times and `embed/exit` once.

**A second machine** ran the same local checks on the exit commit under Linux (x86-64, Clang 23.1.6). All static checks and the tests in dev, Release and UBSan passed. In ASan 23,991 of 23,993 passed. `embed/wrapper_matrix_verilator` and `embed/wave_matrix` failed because they load a library built with ASan into a Verilator program built without it. The fault is in how the tests build that program. Their correction follows this release.

## Work that continues

Ibex at 1.40% of Verilator and the instruction targets R1–R4 belong to [P15](p15-fewer-events-plan.md). Expression and FSM coverage continue in P12. Measuring the saved design database requires P8 M1b. Pause, checkpoint and viewer costs remain with P9, P11 and P13. The [agreed scope](p7-exit-proposal.md) also leaves UVM breadth, long-term speed goals and the 145 human checks outside this decision.
