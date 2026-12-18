# Embedding M3: execution record

[日本語](p6-embedding-m3-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. This note records the implementation of the [approved M3 proposal](p6-embedding-m3-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 3).

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. The matrix on Verilator | The commit of this note | `embed/wrapper_matrix_verilator` runs the matrix of M2 with Verilator as the host: 38 rows, each the same as Verilator's direct run on macOS with Verilator 5.054 (2026-12-07) |
| 2. Linux | — | On the maintainer's Linux machine (2026-12-07, Verilator 5.054): the 32 embedding tests pass, with 38 rows of `embed/wrapper_matrix_verilator` and 72 files of `embed/wave_matrix` |
| 3. CI | The commit that adds `verilator-install.yml`, and the commit that changes `ci.yml` | The workflow `Verilator install time` installed Verilator 5.054 from Homebrew on a macOS runner in 7 s (run 47711806857, 2026-12-07). Under the maintainer's standing approval of 2026-12-07, CI's macOS dev job installs it, so the embedding tests run with Verilator as the host on every push; the Linux runner has none new enough |

## Step 1: the matrix on Verilator

### What it runs

`tests/embed/run_wrapper_matrix.py --host=verilator` builds each testbench H with Verilator 5.054, once with the design's sources and once with W and the shared library of each tier inside, and runs both programs. The designs, the testbenches and the libraries are those of M2's matrix: four clock forms, each in both state modes, the ends, and the parameters. A row passes when it meets four conditions:

- the lines that H and M print, in order, and the exit code are those of the direct run;
- Verilator's own lines of an end (`$finish`, `$stop`, `%Fatal`, `Aborting`) are the same kinds in the same order (their text names W's position, M14);
- after `$fatal` in M, both M's message and W's are there;
- for the parameters, W refuses, by a failed build with its message, exactly the overrides with which the direct run shows the top other parameters than with none.

The rule for parameters is the same on kirimasim, where it must also agree with M2's table. The design now prints the width and signedness of N beside its value.

### Readings

- **Verilator's build.** Verilator 5.054 runs with `--binary --timing --build-jobs 1 -Wno-lint -Wno-style`, and links the library with `-LDFLAGS "<library> -Wl,-rpath,<its directory>"`. Warnings other than lint and style stay fatal, so the checks of W's parameters (`USERFATAL`) stop the build. Verilator does not create the parents of its `-Mdir`; the runner does.
- **Four-state libraries on a two-state host.** The rows of four-state libraries are equal too. Verilator gives `x` and `z` inputs its own values, and M sees the same values in both runs.
- **The width override.** On Verilator 5.054, `#(.N(3'd4))` leaves N with the type of its default (32 bits, signed) in the direct run. The rule above therefore expects W to accept it there, and W does. On kirimasim it is refused, as M2's table says.
- **The matrix sees a broken wrapper on Verilator too.** These wrappers, changed by hand on 2026-12-07, fail it:
  - with the group *now* written by nonblocking assignments;
  - with the group *after NBA* written by blocking assignments (in the clocked designs; the combinational design has no output in that group);
  - with W's ports unsigned.

  The kirimasim of `d0930245`, whose model ran its final procedures in the call in which it ended, fails its six rows of the ends.
- **Builds with sanitizers.** The test runs there too. On macOS the libraries of such a build carry the sanitizers' runtimes: a Verilator program built without sanitizers loaded an ASan library of the counter of `tests/embed` and printed what the library of the dev build gives (2026-12-07). On Linux with Clang 23.1.6 they leave the runtimes to the program that loads them (2026-12-19). With ASan such a program does not start, as the library refers to data of the runtime. With UBSan it starts, as the library refers only to functions, but an error in the library ends it with an undefined symbol in place of the report. So in a build with sanitizers the host is built with the build's compiler and links its runtimes (`tests/embed/verilator_host.py`). With it, `embed/wrapper_matrix_verilator` and `embed/wave_matrix` pass on Linux in the ASan and UBSan builds of Clang 23.1.6 and in the UBSan build of GCC 13.3.0.
- **Time.** The 38 rows take about 21 seconds on the maintainer's Mac with 18 jobs; nearly all of it is Verilator's C++ builds.

### Tests

- `embed/wrapper_matrix_verilator` (CTest, label `Cli`): skipped where CMake finds no `verilator`.
- `embed/wrapper_matrix`: the same runner on kirimasim, now with the rule for parameters checked against M2's table.

## Step 2: Linux

The maintainer's Linux machine ran the embedding tests on 2026-12-07: Ubuntu 24.04 on WSL2, an AMD Ryzen 9 7950X, kirimasim at 91eec165 built with Clang 23.1.6, and Verilator 5.054 (the release, built there; the maintainer had also accepted 5.055 devel). All 32 pass: `embed/wrapper_matrix` with its 76 rows, `embed/wrapper_matrix_verilator` with its 38 rows, `embed/wave_matrix` with its 72 files and the Verilator host among them, `embed/exit`, `embed/names`, `cli/lib_create` and the 26 unit tests of `embed`. With step 3, M3's exit is met: the matrix passes on Verilator on macOS and Linux, and CI is decided.

## Step 3: CI

- **The measurement.** The workflow `Verilator install time` ran once by hand on 2026-12-07 (run 47711806857, image `macos-26-arm64` 20261130, Homebrew 7.0.17). `brew install verilator` downloaded and poured the bottle of Verilator 5.054 in 7 s.
- **The decision.** M0's approval item 5 left CI to be decided from that time; the maintainer approved every recommendation on 2026-12-07. CI's macOS dev job installs Verilator from Homebrew before it configures, so `embed/wrapper_matrix_verilator` and the Verilator hosts of `embed/wave_matrix` run on every push. The other macOS jobs and the Linux jobs install nothing: Ubuntu 24.04 has Verilator 5.020 (M0), and building 5.054 there is not measured. On Linux, `embed/wrapper_matrix_verilator` is skipped, and the maintainer's Linux machine runs it (step 2).
- **The counts.** The README's counts now come from the macOS dev job, where no test is skipped, as on the maintainer's Mac where `tools/local_ci.py` checks them. The Linux dev job had found one skipped test against the counts (run 47702213350).

## Not confirmed

- Verilator versions other than 5.054.
- The matrix on Verilator in an ASan build of GCC on Linux.
