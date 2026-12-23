# Release binaries built with ThinLTO and a profile — proposal

[日本語](release-pgo-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `866d4aac7`. Status: **approved on 2026-12-24**, all four [questions](#questions) as recommended, and in the release workflow for macOS since then. Linux keeps the plain build until it is measured. It answers the open question of the [Ibex and Xezim analysis](ibex-xezim-analysis.md) on compiler options.

**What ran.** Trial builds with Apple Clang 21 on macOS (arm64). Linux and GCC were not run.

## Summary

- **Today** the release archives hold an executable built with `-O3`, one file at a time.
- **Proposed:** build it with ThinLTO and profile-guided optimization (PGO). A first build records which code runs most while it simulates designs of this repository. A second build uses that record.
- **Gain in time:** Ibex runs about 14% shorter on both tiers. CVA6 native does not run shorter, although it takes 8% fewer instructions.
- **Gain in host instructions:** 8% to 14% on Ibex and CVA6, and 15% on average on 16 circuits. None of these was in the recording. No measured design takes more instructions.
- **For users** nothing changes: no option, no extra step. A build from source stays as it is unless it asks for the profile.
- **Cost:** the release job builds twice and records for about 10 seconds in between.

## 1. Options compared

Host instructions against the base. The output was the same in every row.

| Design | ThinLTO | Profile of Ibex and CVA6, ThinLTO | **Profile of the repository, ThinLTO** | Generated code with `-O3` |
| --- | ---: | ---: | ---: | ---: |
| Ibex native, `--state=4` | −1.6% | −10.8% | **−9.2%** | 0.0% |
| Ibex VM, `--state=4` | −0.7% | −14.4% | **−14.0%** | — |
| CVA6 native, `--state=2` | −1.3% | −7.5% | **−8.1%** | −5.0% |
| CVA6 VM, `--state=2` | −0.7% | −8.5% | **−7.7%** | — |
| 12 circuits of `bench/` (in the repository's profile) | −2.5% | −7.3% | **−16.3%** | 0.0% |
| 16 circuits of kirimasim-tests (in no profile) | −3.1% | −9.4% | **−15.4%** | 0.0% |

- The profile of two processors made `resolved_bus` 8.8% and `dyn_queue` 2.6% worse, because net resolution and queues were not in it. With the repository's designs they take 12.4% and 18.6% fewer instructions.
- A profile of the generated code itself gave −1.2% on Ibex and +0.3% on CVA6, and each user would have to record it. It is not proposed.

**Run times.** Medians of 7 runs each, with the options taking turns. The change of the host cycles is in brackets.

| Design | Base | ThinLTO | **Profile of the repository, ThinLTO** | Generated code with `-O3` | Both |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex native, `--state=4`, 433,198 cycles | 5.72 s | −2.8% (−2.2%) | **−13.8% (−12.6%)** | −0.3% (+0.2%) | −13.6% (−12.6%) |
| Ibex VM, `--state=4`, 80,000 cycles | 3.25 s | −2.5% (−3.5%) | **−14.2% (−14.1%)** | — | — |
| CVA6 native, `--state=2`, 8,000 cycles | 1.90 s | −1.1% (−2.4%) | **+1.6% (−0.7%)** | 0.0% (−1.9%) | +1.6% (+0.3%) |

- The host was not idle: its load was between 3.0 and 7.6. Single runs of one option differed by 11% to 49%, so changes of 1% to 3% in this table are not significant.
- On CVA6 native, fewer instructions did not become less time. The reason was not looked into. The times of CVA6 on the VM and of the other circuits were not measured.
- `-O3` for the generated code saves 5% of the instructions on CVA6 but no time on either design.

The builds of the first, third and fourth columns export the same DPI-C and VPI functions as the base. The build of the second column did not (section 2); it was not measured again.

## 2. DPI-C and VPI functions must be named to the linker

ThinLTO removed all 99 `sv…` functions and most of the 123 `vpi_…` functions, because nothing inside the executable calls them. Every DPI-C library and VPI plugin then failed to load. Naming these functions to the linker (`-exported_symbol` on macOS) brought all 222 back, and the gain stayed. The build with the profile alone kept them.

With the functions exported, all 23,264 files of kirimasim-tests get the same judgement as with the plain build on the VM, and so do the 1,594 files with at least two combinational processes on the native tier. The own test suite has not run with this build.

## 3. The recording

It runs the 12 designs of `bench/` on both tiers, with fewer iterations, and every 40th simulation test of `tests/suite`. That is 573 runs in 9 seconds on an Apple M5 Max. Everything it needs is in the repository, so the release job downloads nothing more.

The profile belongs to one compiler and one state of the sources. It is made in each release build and not committed.

## 4. Changes

1. **CMake:** `KIRIMASIM_PROFILE_GENERATE=ON` for the recording build and `KIRIMASIM_PROFILE_USE=<file>` for the second. Both are off by default.
2. **Link options:** with ThinLTO, export `main`, `sv…` and `vpi_…` by name.
3. **`tools/record_profile.py`** runs the designs above and merges the records. It stops with an error if a run fails or a design is missing.
4. **Release workflow:** record, build again, then stage the second executable. The acceptance runs on the archive as today.
5. **`tools/check_release_flags.py`** keeps its rules: `-ffp-contract=off` and none of the unsafe floating-point options, in both builds.

## 5. What must hold before a release uses it

- The full test suite passes with the optimized executable on each platform. CI today tests the plain build, so the release job runs the suite on the executable that it ships.
- No design of the daily circuits takes more instructions than with the plain build.
- The exported DPI-C and VPI functions are the same as before. The workflow compares them only before and after `strip`, so it would not have seen the loss above. It must also compare them with the plain build.

## 6. Checked with the implementation (2026-12-24)

macOS (arm64), Apple Clang 21, the profile of `tools/record_profile.py`: 24 runs of `bench/` and 548 tests of the suite, 9 seconds.

| Condition of section 5 | Result |
| --- | --- |
| Full test suite on the optimized build | 26,485 of 26,487 passed. The two failures were not of the executable: the README counts of a branch in work, and a control of the test tools that a busy host outran (fixed since) |
| Daily circuits, native, host instructions | All 28 take fewer: −6.7% (`gate_udp`) to −23.9% (`fork_join`) |
| Exported DPI-C and VPI functions | The same 222 in the plain, the recording and the optimized build |

Host instructions a cycle: Ibex `--state=4` −9.0% native and −13.7% on the VM; CVA6 `--state=2` −7.7% native and −7.9% on the VM. The output is the same in every row. Run times were not measured again: the host was busy.

The workflow compares the exports with the recording build, which is linked without ThinLTO, instead of making a third, plain build.

## Not confirmed

- Linux: the release build uses GCC 13, whose options for this are `-flto`, `-fprofile-generate` and `-fprofile-use`. Neither the gain nor the build time was measured. Until they are, Linux keeps the plain build.
- The time of the second build on GitHub's runners.

## Questions

1. **Use ThinLTO and a profile for the macOS archive?** *Recommended:* yes, in the next version.
2. **Record only designs of this repository?** *Recommended:* yes. It was the best profile for designs it had not seen.
3. **Measure Linux with GCC next, and use it there only if it gains?** *Recommended:* yes.
4. **Leave the generated code at its present optimization level?** *Recommended:* yes. `-O3` brought no gain in time.
