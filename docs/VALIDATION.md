# Validation and Reproduction Guide

[日本語](VALIDATION.ja.md) · The English version is authoritative when the versions differ.

<a id="main-2026-12-21"></a>

## Checks on main (2026-12-21 JST)

At [`22d04dedf`](https://github.com/kurochan001/kirimasim/commit/22d04dedf2b6b61b417bb1998ba4cd99243d709a), `python3 tools/local_ci.py` passed all 24 checks on macOS arm64. CTest passed 26,275 tests each in dev, ASan and UBSan and 26,276 in Release, with no skips.

The [GitHub Actions build with GCC 13](https://github.com/kurochan001/kirimasim/actions/runs/50794261195/job/156755417663) failed before running the tests. GCC treated `-Wdangling-else` as an error at lines 63–64 of `tests/unit/dpi_packed_test.cpp`. See the [follow-up work](notes/composition-proposal.md#follow-up-work).

The [combination test](../tests/cli/run_composition_tests.py) ran with collection at every safe point in all 16 combinations of the four builds, two state modes and VM or native execution. Each run checked 7,943 values and 1,807 expected diagnostics. No case failed or was refused. To repeat the four-state dev VM run, use

```sh
python3 tests/cli/run_composition_tests.py --kirimasim build/dev/src/driver/kirimasim -- --tier=vm --state=4 --collect=every-safe-point
```

The targeted tests passed before fault injection and detected all 103 faults tried individually on temporary copies (92 new and 11 revised). For the full set of 2,560 entries, `python3 tools/mutants.py --check` only checked the replacement sites.

## P7 exit (2026-12-19 JST)

At `039052772` [CI](https://github.com/kurochan001/kirimasim/actions/runs/50404294388) passed on Linux and macOS. Local CI passed all 24 checks. CTest passed 23,993 tests each in dev, ASan and UBSan and 23,994 in Release. The [exit record](notes/p7-exit.md) separates the nightly checks from the release criteria.

<a id="p7-checks"></a>

## P7 checks and 0.6.2 distribution (2026-12-17 JST)

- **Local CI on `main`.** At `8ebbc67a0c9c` all 24 checks passed on macOS arm64. CTest passed 23,991 tests in each of dev, ASan and UBSan. Release passed 23,992. These runs include the bundled name-table cases.
- **G9 with external inputs.** The [name-table check](../tests/context/run_name_table.py) found all 1,872 static declarations on both the VM and native paths with islands enabled. Of 26 circuits, 15 loaded a native module and 11 used the VM fallback. For this check set both CMake cache paths, `KIRIMASIM_G9_SUITE` for kirimasim-tests and `KIRIMASIM_G9_IBEX` for the directory containing `tb.sv` and `verilog/`. Build and run `ctest --preset dev -R '^context_name_table$' -V`. The script checks the input hashes.
- **External judge.** Rechecking 727 previously nonpassing cases from kirimasim-tests `08796c261` gave 56 passes, 31 skips and 640 failures. Each verdict agreed between source and saved SIR. This selected population is separate from CTest and the frozen 1,466-case P1 population. [Judging rules](spec/TEST_SUITE.md#external-kirimasim-tests-cases)
- **G12.** After the fixes for #249–#263 and #276–#278, the repository had no open issues labelled `bug` at this check. Recheck the [live list](https://github.com/kurochan001/kirimasim/issues?q=is%3Aissue+is%3Aopen+label%3Abug) at P7 exit.
- **Release.** The [seven distribution jobs](https://github.com/kurochan001/kirimasim/actions/runs/49833020767) passed for tag `v0.6.2` (`e5be7a7c9d8d`). The Linux x86-64 and macOS arm64 jobs checked the archives and ran the bundled counter on both tiers, directly and through the setup action. The macOS archive targets 14.0. Tests ran on `macos-26` and locally on macOS 27.2.1. Execution on macOS 14 itself is unconfirmed.

[Local SPI measurements](BENCHMARKS.md#p7-g6) cover G6. [P7 exit](notes/p7-exit-proposal.md) also requires Linux and macOS CI on the exit commit.

## Earlier validation


Release 0.3.0 (`f0abaff2`) passed all 23 local CI checks on macOS arm64 and all 14 hosted CI jobs. [Release CI](https://github.com/kurochan001/kirimasim/actions/runs/45891579647)

| Check | 0.3.0 result |
| --- | --- |
| Local dev, ASan and UBSan | 14,040 tests passed per preset |
| Local Release | 14,041 tests passed, with three execution modes enabled for the 12,175 suite cases |
| Hosted Linux Release | The full suite agreed across VM, VM with islands disabled, and native |
| Ibex/CoreMark on the release candidate | `--tier-check` passed in both state modes with matching CRCs and 433,198 cycles |

See the [P3 exit measurements](BENCHMARKS.md#p3-performance-targets) for elapsed speed and the [island-default rollout](STATUS_HISTORY.md#island-default-rollout) for the earlier default-switch checks.

The November 19 dev run against Icarus 13.0 evaluated 187 of 188 fixed probes. It recorded zero required gaps, zero independent failures and 25 reference mismatches. `dense_udp_coverage` passed with slang `e81bcd25`. The sole exclusion was the optional `wire real` input, `real_net`. [Probe comparison](measurements/2026-11-19/slang-e81bcd25-probes.json)

This guide explains what each check establishes and how to reproduce it; it adds
no acceptance criteria. The agreed conditions are in [Test Suite](spec/TEST_SUITE.md)
and [P1 Scope](spec/P1_SCOPE.md). Earlier guide checkpoints are in
[status history](STATUS_HISTORY.md#guide-checkpoints-before-2026-11-04).
The documented smoke commands were checked against `91139559`; fuzz, mutation
execution and external-measurement commands describe workflows, not new results.
For one failure use [Debugging](DEBUGGING.md); for implementation work use
[Development](DEVELOPMENT.md).

## Keep the kinds of evidence separate

A [test count](GLOSSARY.md#test-count) describes a particular test population rather
than a percentage of the SystemVerilog language implemented.

| Evidence | Question answered | Limit of the conclusion |
| --- | --- | --- |
| CTest / local CI | Do repository unit, source, CLI, Context, counter and tooling tests, builds and static policies pass? | Does not establish complete language coverage or external gates |
| `valsem` / scheduler references | Does fast behavior match independent models for the tested values and scripts? | A fixed-seed local run does not replace the required consecutive nightly runs |
| sv-tests simulation comparison | How many fixed handwritten simulation tests pass on Linux and macOS, separately? | Applies to that fixed population and the recorded tool versions |
| Fixed P1 population | Does at least 90% of the approved frozen list pass the own-suite harness? | Unsupported entries stay in the denominator; the broader coverage target still applies |
| Feature probes | Do the finite mechanism cases match their written expectations? | A clean report does not establish full parity |
| Mutation tests | Do tests detect deliberately compiled mistakes? | An applicability check alone does not test detection |
| PerfCount | Have operation counts regressed? | Elapsed time and memory need separate [benchmarks](BENCHMARKS.md) |

A CTest entry may run a matrix of many designs. Counts may differ between
build presets. Do not interpret summed test counts as a unique language
feature count. The wider Icarus-required coverage target still applies even
when a frozen numerical population excludes a mechanism.

## Record enough information to repeat the run

Run from the repository root after a [development build](USER_MANUAL.md#build-and-version).
Use a fresh output directory when retaining several attempts:

```sh
mkdir -p build/validation-guide
git rev-parse HEAD > build/validation-guide/source-revision.txt
git status --short > build/validation-guide/worktree.txt
build/dev/src/driver/kirimasim --version > build/validation-guide/version.txt
```

The binary can be older than the checkout, so retain both identifiers.
Also record the preset, compiler and OS, ordered inputs, working directory,
options, seeds, test selection and the compared tool/corpus versions.
Keep stdout, stderr and the runner's exit code. A pipeline ending in `tee`
can obscure an earlier failure unless the shell preserves pipeline failures.
Review paths and input contents before sharing logs publicly.

## Run local tests and CI

Confirm that a focused selection actually contains tests, then run it:

```sh
ctest --preset dev -N \
  -R '^(W4Ops[.]CountBits|suite/values/aggregate_bit_query_record_fork_two_65)$'
ctest --preset dev --output-on-failure \
  -R '^(W4Ops[.]CountBits|suite/values/aggregate_bit_query_record_fork_two_65)$'
```

This selection contains two tests at the checked revision. For the full
pre-push checks required by the repository:

```sh
CTEST_PARALLEL_LEVEL=4 python3 tools/local_ci.py
```

Choose parallelism to fit the machine. The default run configures/builds/tests
dev, release, ASan and UBSan, then checks release flags, project policies,
unpushed commits, README counts, clang-format and clang-tidy. The release preset
compares the [execution modes](#compare-execution-modes) on the whole suite, as
in CI. Read the summary
and the logs in `build/local-ci/`; the dev JUnit file is `ctest-dev.xml`.
The summary's `compiler:` lines name the C++ and C compilers that each
preset's build tree records in its `CMakeCache.txt`. A tree keeps the
compilers it was first configured with, so `CC` and `CXX` take effect only on
a new tree: set them before the first run, or remove the tree.
Report any deliberately selected presets or omitted checks. Minimum-compiler,
nightly and external-comparison jobs need their own results.

<a id="compare-execution-modes"></a>

### Reproduce the Linux Release execution-mode check

```sh
cmake --preset release -DKIRIMASIM_SUITE_COMPARE_EXECUTION=ON
cmake --build --preset release
ctest --preset release -L '^Suite$' --output-on-failure
```

The suite runner compares stdout, stderr and exit codes across VM with islands,
VM with islands disabled, and native with islands. It compares the diagnostics
and end reason after removing the echoed arguments from the version banner.
Successful native-mode runs can include VM fallback. Use `--report-tier` for
actual generated calls and `--tier-check` for generated effects, and keep both
out of a timing run. [Test-suite contract](spec/TEST_SUITE.md)

### Read pass, failure, unsupported and skip correctly

For own-suite tests, [run_suite_test.py](../tools/run_suite_test.py) is the
judge. A source expected to be rejected can pass the test with design exit 2
and the required diagnostic. Conversely, design exit 0 alone may not satisfy
the expected stdout, stderr or other metadata. One suite source is judged as
follows (where the diagram differs from this guide and the tool, those hold;
the runner first builds the C sources that `:dpi_c:` and `:vpi_c:` name. A test
with `:dpi_c:` follows the unsupported branch in a build without DPI calls):

```mermaid
flowchart TD
    src["one tests/suite/ source<br/>with its metadata header"]
    parse["the judge runs<br/>kirimasim parse first"]
    sf{"header has<br/>:should_fail_because:?"}
    wantfail["expect a rejection: exit 2 with the diagnostic<br/>at the :expected_error: position<br/>(if parse accepts, the design is run too, so<br/>errors kirimasim finds after slang count)"]
    wantok{"rejected<br/>as expected?"}
    okparse{"parse exits 0?"}
    sim{":type: includes<br/>simulation?"}
    fpass(["pass (the frontend check is the test)"])
    run["run the design"]
    match{"matches the header:<br/>:expected_stdout: , :expected_exit: when given,<br/>:expected_stderr: / :expected_stderr_regex:,<br/>:timeout: , and under the 16 MiB output stop?"}
    unsup{"exit 2 with an<br/>unsupported error?"}
    listed{"listed in<br/>tests/suite/skips.txt?"}
    skip(["skip: harness exit 77,<br/>recorded as skipped, not passed"])
    fail(["fail"])
    pass(["pass"])
    src --> parse --> sf
    sf -- "yes" --> wantfail --> wantok
    wantok -- "yes" --> pass
    wantok -- "no" --> unsup
    sf -- "no" --> okparse
    okparse -- "no" --> fail
    okparse -- "yes" --> sim
    sim -- "no" --> fpass
    sim -- "yes" --> run --> match
    match -- "yes" --> pass
    match -- "no" --> unsup
    unsup -- "no" --> fail
    unsup -- "yes" --> listed
    listed -- "yes" --> skip
    listed -- "no" --> fail
```

Nightly's `slang-main` job explicitly configures
`-DKIRIMASIM_SUITE_DIAGNOSTICS=slang-main`. This passes
`--diagnostic-profile=slang-main` to the suite judge and selects the upstream
diagnostic for `proc/random_seed_not_a_variable` (slang
[PR #2076](https://github.com/MikePopoloski/slang/pull/2076)). It still requires
exit 2 and the exact file, line, column and diagnostic text. Every other test
uses its header unchanged. Since the slang pin moved to d02b7cda, which has that
change, the default `pinned` configuration judges this one test by the same
upstream diagnostic (`tests/suite/CMakeLists.txt`); its header still states the
earlier one and is kept as the registered oracle. Every other expectation of the
default profile is unchanged. This upstream compatibility check does not replace
the fixed-version P1 gates.

An unsupported construct is not a successful execution. In `tests/suite/`,
unsupported exit 2 is a permitted skip only when the test is listed in the
approved [skip list](../tests/suite/skips.txt); otherwise it fails. The
harness uses exit 77 for a skip. A listed test that starts passing must be
reviewed and removed from that list. External own-suite tests can be reported
as unsupported under the harness's separate population rules.

Inspect the actual assertions and metadata too: a test without an expected
output or a meaningful self-check provides less evidence about values.
Do not add skips, change a test body or weaken expected output to obtain a
pass. Follow [expectation-change rules](../CONTRIBUTING.md#changing-expected-results).

## Reproduce reference-model and ordering tests

The unit-test controls in [fuzz.h](../tests/unit/fuzz.h) are separate from
the simulator's `--seed`. A small reproducible example is:

```sh
KIRIMA_FUZZ_SCALE=1 KIRIMA_FUZZ_SEED=20261030 \
  build/dev/tests/unit/kirimasim_unit_tests --gtest_filter=W4Ops.CountBits
```

Record the original environment value as well as the per-test seed printed
on failure. The implementation mixes the supplied seed with a test-specific
constant; feeding the printed mixed seed back as the environment value
generates different cases. `KIRIMA_FUZZ_SCALE=0` does not disable testing;
the helper uses at least scale 1.

The [nightly workflow](../.github/workflows/nightly.yml) sets scale 100 for
the reference fuzzers using a UTC-date seed. To reproduce a selected date's
two reference groups after a release build:

```sh
KIRIMA_FUZZ_SCALE=100 KIRIMA_FUZZ_SEED=20261030 \
  build/release/tests/unit/kirimasim_unit_tests \
  --gtest_filter='W4Ops.*:Valsem.*:Scheduler.*:Heap.*'
KIRIMA_FUZZ_SCALE=100 KIRIMA_FUZZ_SEED=20261030 \
  build/release/tests/unit/kirimasim_unit_tests --gtest_filter='Wide.*'
```

Use the recorded date/seed and revision for the run being investigated.
One local success does not establish seven consecutive successful nightly
runs. Retain each dated result and its actual selection at the P1 judgment.
Unit-test shuffle/repeat jobs check state retained across tests in one
process. After the dev build, a three-repeat ordering recipe is:

```sh
build/dev/tests/unit/kirimasim_unit_tests \
  --gtest_shuffle --gtest_repeat=3 --gtest_random_seed=30
```

Replace 30 and the selection with the job's recorded values when reproducing
a failure. The GoogleTest random seed controls test order, not value-fuzzer
inputs or SystemVerilog random streams. See the workflow's sanitizer jobs.

## Preserve libFuzzer inputs across builds

The failure trace from `fuzzSetting()` now labels `mixed_seed` separately from
the original `KIRIMA_FUZZ_SEED` string, reports parsed scale, and prints a
shell-quoted replay command with the current unit-test binary and exact test
filter. An unset variable is replayed as unset; zero and permissively parsed
strings retain their original meaning. The seed mixing, fixed CI stream,
date seed / scale-100 Nightly and seven-night P1 condition are unchanged.
Record the binary hash and checkout revision alongside the trace.

Nightly restores **input files**, not verdicts, into `build/fuzz-new`, across
revisions of the existing `kirimasim_fuzz_compile` target. It first executes
each restored file once with the freshly built binary, then retains the
existing 30-minute mutation run. Replay findings remain report-only, as does
that mutation run; fixed-suite CTest still runs every input in batches of 64 to avoid OS argument-length limits. Each batch's exact argv is in
`fuzz-corpus-replay.log`. The before/after snapshots record every corpus hash,
current binary hash, revision and source-dirty flag. `fuzz-corpus` and the
separate original `fuzz-findings` artifact preserve observations even if a
subsequent build passes. The cache is a best-effort transport and can be
evicted; keep/download artifacts needed for an investigation.

For a downloaded corpus on Linux, after building the current fuzz preset:

```sh
mkdir -p build/fuzz-findings
python3 tools/fuzz_corpus_snapshot.py \
  --binary build/fuzz/tests/fuzz/kirimasim_fuzz_compile \
  --corpus build/fuzz-new --output build/corpus-replay-before.json -- \
  find build/fuzz-new -type f -print0
find build/fuzz-new -type f -print0 | \
  xargs -0 -r -n 128 -t build/fuzz/tests/fuzz/kirimasim_fuzz_compile \
    -timeout=30 -rss_limit_mb=4096 -artifact_prefix=build/fuzz-findings/ \
    > build/corpus-replay.log 2>&1
```

The `-r` option is GNU xargs; on macOS, invoke the binary with explicitly
selected file arguments (and avoid an empty list). A directory argument starts
mutation; positional file arguments replay once each. On code changes, rerun
using the current binary rather than accepting old results. Keep an original
crash input/log unchanged; triage specification, frontend/reference, runner and
implementation faults before adding a confirmed mechanism regression to unit
tests or the existing matrix. Do not weaken an expectation to obtain a pass.

External SystemVerilog input exploration and same-stimulus cross-simulator
checks belong to [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests),
using its existing bounded random runner and manifests. Its random evidence is
separate from the fixed P1 population and qualified interaction coverage. This
repository retains internal valsem/scheduler comparisons and libFuzzer; no
external job-admission cache is applied to these gates.

## Run external-corpus comparisons

The following recipes require already prepared checkouts and executables.
Example `checkouts/...` paths are locations to replace with your own prepared
paths. Check the adopted revisions before running; ask before installing
tools or adding dependencies. Do not inspect Icarus/Verilator implementation
sources or import generated external test populations.

### sv-tests

Use the corpus and Icarus revision adopted by
[Test Suite](spec/TEST_SUITE.md#simulators-compared-against-fixed-versions).
The corpus pin is also `PINNED` in [svtests.py](../tools/svtests.py).

```sh
SVTESTS_CHECKOUT=checkouts/sv-tests
SVTESTS_IVERILOG=checkouts/icarus/bin/iverilog
git -C "$SVTESTS_CHECKOUT" rev-parse HEAD
"$SVTESTS_IVERILOG" -V
python3 tools/svtests.py --sv-tests "$SVTESTS_CHECKOUT" \
  --kirimasim build/release/src/driver/kirimasim \
  --iverilog "$SVTESTS_IVERILOG" --jobs 4 \
  --out build/validation-guide/svtests --gate
```

This creates `results.json` and `summary.md`. Check that both engines ran
on the whole intended population: `--gate` compares counts only when both
kirimasim and Icarus were supplied. A pin mismatch currently produces a
warning rather than enforcing the pin. A filtered or mismatched-corpus run
is an investigation, not the formal gate. Repeat the required measurement
on each supported CI OS; a result on one OS does not prove the other.

sv-tests uses its own expected-failure and `:assert:` rules, not the own-suite
stdout oracle. In particular, unsupported rejection does not satisfy a
kirimasim test expected to fail. Generated external populations are excluded.
`--parse-only --baseline tests/gates/svtests_parse.txt` measures another
population and warns on a drop; it is not the simulation gate and that
baseline warning does not make the runner fail.

### Frozen own-suite P1 population

Use the corpus revision recorded in the first line of
[p1_population.txt](../tests/gates/p1_population.txt), including its approved
expectations. The runner does not itself enforce the checkout revision.

```sh
P1_TESTS_CHECKOUT=checkouts/kirimasim-tests
git -C "$P1_TESTS_CHECKOUT" rev-parse HEAD
python3 tools/p1_population.py run --tests-repo "$P1_TESTS_CHECKOUT" \
  --kirimasim build/release/src/driver/kirimasim \
  --list tests/gates/p1_population.txt --jobs 4 \
  > build/validation-guide/p1-population.out
```

Read passed, failed and unsupported counts separately. The rate is passed
divided by the complete frozen list; unsupported entries are not removed.
The runner returns 1 below 90%, so exit 0 does not mean every entry passed.
The `select` command generates a proposed population; do not use it to
overwrite the approved list during validation. Changes to the list or its
expectations require the agreed review procedure.

## Compare a finite feature probe

With already installed Icarus compiler/runtime executables, this small run
selects one original probe and records both versions and judged output:

```sh
python3 tools/icarus_feature_probe.py \
  --kirimasim build/dev/src/driver/kirimasim --iverilog iverilog --vvp vvp \
  --only wide_integral --require-parity \
  --output build/validation-guide/wide-integral.json
```

Check raw `probes`, `gaps` and `reference_mismatches` alongside `p1_scope`,
`p1_out_of_scope`, `p1_required_gaps` and `independent_failures`. `gaps` preserves
all raw passing-reference gaps. The P1 gate uses required-scope gaps and
independent kirimasim faults: `--require-parity` returns 1 for either. Without
that flag, the tool can return 0 with gaps. `reference_failures` records reference
crashes/limits separately; these are not kirimasim defects or proof of parity.

Only the reviewed name **and source hash** can select the `wire real` exception.
Report total, evaluated and excluded counts, names and reasons separately. An
unsupported optional case stays failed/unsupported, never PASS. For its exit 2,
a separate compile-only `--dump-sir` check must confirm an ordinary positioned
compile error with no stdout; runtime errors, crashes, timeouts, output limits
and internal errors remain failures. Standard real variables, arithmetic, legal
single continuous assignments and `nettype real` keep their existing scope.

`--extended` adds finite mechanisms, not all combinations. The gate does not
establish that Icarus matches every written expectation or that P1 is complete.
See [the exception audit](notes/p1-wire-real-exception.md).

## Check negative controls and operation counts

A [negative control](GLOSSARY.md#negative-control) deliberately introduces a mistake to
check that a test detects it, whereas [PerfCount](GLOSSARY.md#perfcount) checks changes
in operation counts.

The read-only mutation applicability check is:

```sh
python3 tools/mutants.py --check
```

It checks replacement anchors without compiling or injecting a mistake.
The current `--check` path checks the full catalogue even with `--only`.
Actual mutation runs rebuild and temporarily rewrite `src/`; run them in
a dedicated clean checkout, following CONTRIBUTING and the nightly recipe.
After configuring its dev preset, a selected mutation recipe there is:

```sh
python3 tools/mutants.py --preset dev --only countbits
```

`--only` is a case-sensitive name substring. `--shard 1/32` selects just one
catalogue partition; all partitions need results for whole-catalogue evidence.
Nightly uses 32 partitions after all eight previous jobs reached the six-hour
limit with 1,126 mutations (at most 36 per new partition). This changes scheduling,
not the catalogue or detection rules; hosted completion must still be checked.
The runner requires a passing unchanged baseline and restores each source.
A compiled mutation is caught by a failing test or a newly unsupported skip.
`DOES NOT APPLY`, `DOES NOT BUILD` and `SURVIVED` are problems, not successful
negative controls. Ensure the selected set is nonempty.

With 2,088 mutations (66 per partition) every partition reached the limit again
(2026-12-11): one mutation took 10.5 minutes, most of it the whole suite. Each
line now gives the seconds of the build and the tests and the test that caught
it. `--memory <file>` runs the test that caught a mutation last time first,
alone, and the whole suite only if it passes; `--learned <file>` writes what a
run found, `--merge` pools those files, and `--stop-after <minutes>` starts no
new mutation after the limit and counts the rest as problems. Nightly keeps the
pooled map and the Z3 build in the Actions cache between nights. A remembered
test changes the order, not the rule: the unchanged baseline still passes the
whole suite first.

For operation counts:

```sh
ctest --preset dev -L PerfCount --output-on-failure
```

The checker rejects counts at least 10% above an existing budget, missing
or unexpected counter keys, and differing text counters. Read
[PerfCount maintenance](../tests/perf_counts/README.md) before proposing a
budget change. Do not raise expectations to conceal a regression. Counter
changes, timing measurements and correctness results are separate findings.

## Publish a scoped validation result

State the question, source/binary and corpus identifiers, commands, environment,
selection, seeds, pass/fail/unsupported/skip totals, exit status and artifact
locations. Separate reproduced facts, inferred causes and unconfirmed work.
Attach the local CI summary when pushing; do not describe checks that were
not run as successful.

This guide's local smoke selections, mutation applicability check and single
feature probe are command checks. It does not report new full external-gate,
mutation-execution or seven-nightly measurements. Use the dated
[P1 audit](history/P1_CRITERIA_GAPS_2026-10-28.md) and underlying records with their
original scopes; a current completion judgment needs the required fresh evidence.
For generated README counts and [dated validation records](VALIDATION_COUNTS.md), follow CONTRIBUTING and [readme_counts.py](../tools/readme_counts.py)
after reviewing the complete, unfiltered measurement artifacts.
