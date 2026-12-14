# P10 plan: stable outputs for regression tools

[日本語](p10-regression-outputs-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `6cf05546`. Status: M1 was approved on 2026-11-29 through its [proposal](p10-m1-proposal.md), which amended CLI.md, SCHEDULER_SPEC.md and SYSTEM_TASKS.md. M1, M2a and M2b are implemented on main (M2b with P5.5, corrected on 2026-12-14 with the approval of the [P12 M4 proposal](p12-m4-proposal.md#corrected-p10-m2b)). M2a adds [code points](../spec/ASSERTION_COVERAGE_SPEC.md) to the coverage file with P12 M1. M3 remains a proposal.

## Purpose

Running a verification plan's tests in parallel and writing an Excel verification report from the results is the job of a separate tool, [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress), whose [plan](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/PLAN.md) holds everything about plans, scheduling and reports. It is kept out of this repository because it should drive other simulators too, which this repository does not run (`CLAUDE.md`, "What must not go in the public repository"), and because the simulator must hold no knowledge of tests (`CLAUDE.md`, "Do not put knowledge of the test suite in the simulator").

P10 in kirimasim is small: it makes kirimasim's outputs stable and machine-readable, so that such a tool reads documented files instead of parsing messages written for people.

![Every stage of a run, from the command line to the simulation, ends with the same result file, which kirimasim-regress reads.](../diagrams/p10-result-file.svg)

## What exists

- Exit codes and reasons for ending are fixed (CLI.md 5, SCHEDULER_SPEC 16.2).
- `--stats=json` writes the event counters, with the reason for ending, as JSON at the end of standard output, after what the design printed (CLI.md 2.2). A tool must then separate it from the design's own output.
- `--seed` fixes the seed, and the version line names it (CLI.md 2.2, 4).
- `--fail-on-error` changes a successful exit to 1 if the run reported `$error`. It is off by default.
- ASSERTION_COVERAGE_SPEC had a section for the JSON format of coverage, not written yet. P5.5 wrote it (2026-12-14: the base of this plan is older).

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | `--result=<file>`: one JSON file per run, schema `kirimasim.result/1`. It holds the reason for ending and the exit code, the final simulation time, the seed, kirimasim's version and slang's pin, the command line, the numbers of `$info`, `$warning`, `$error` and `$fatal` reports and of assertion failures, the first error (its message, simulation time, source position and scope), wall-clock and CPU time, and the files the run wrote (waveforms, coverage). A run that ends before the simulation starts writes the file too (see below). Use `--fail-on-error` to count `$error` towards exit code 1 | For every reason of SCHEDULER_SPEC 16.2, a test ends with that reason and the file names it with the right code; for each exit code of CLI.md 5 that can end a run before the simulation starts, a test ends there and the file names the stage and the first diagnostic; the file is written also when a limit or SIGINT ends the run; apart from the echoed command line and the timing object, the file's content does not depend on the tier |
| M2a | The JSON format of coverage in ASSERTION_COVERAGE_SPEC, with a schema number, the rule for merging the coverage of several runs (several seeds), and the kinds of code coverage of [P12](p12-code-coverage-plan.md), with room kept for the functional kinds (added 2026-11-30) | Written together with P12 M1; merging the files of two runs gives the sums of their counts, on P12 M1's matrix |
| M2b | The functional kinds in the same file: covergroups and the concurrent `cover` statements of assertions, without raising the schema number (added 2026-11-30) | **Delivered by P5.5 in 0.5.0, before M2a.** ASSERTION_COVERAGE_SPEC "The JSON format of coverage", "Merging functional coverage" and "Cover statements in the file"; `tools/merge_coverage.py`; `tests/cli/run_coverage_file_tests.py` (merging two runs equals one run that covers both) and `tests/cli/run_coverage_results_tests.py` (directive rows add). Immediate `cover` statements have no rows (P5.5 decision) |
| M3 | The design's fingerprint in the result file, from P8 M1b | The fingerprint equals the one in the saved design database for the same inputs |

M2 is split in two (2026-11-30, when the maintainer chose the order of P12): M2a is written with [P12](p12-code-coverage-plan.md) M1, after P4's exit, and M2b with P5's coverage. M3 needs P8 M1b. M1 has its own [proposal](p10-m1-proposal.md) (approved 2026-11-29), with the schema, the stages and the text for the specifications.

## Runs that end before the simulation starts

Added on 2026-11-29 by the [review of the way forward from P4](p4-onward-review-2026-11-29.md).

The reasons of SCHEDULER_SPEC 16.2 are reasons for a simulation to end. A run can also end before the simulation starts: with exit code 2 for an error in the command line or the input, unsupported constructs included, and with code 3 for an internal error (CLI.md 5). For a regression tool these are the commonest failures, so M1 writes the result file for them too, wherever the process can still write it:

- a field names the stage that ended the run: the command line, parsing and elaboration, making SIR, building the native model, or the simulation;
- the numbers of errors and warnings of that stage, and the first error with its message and source position, are given; the fields about the simulation (final time, reason for ending) are absent;
- an error in the command line that leaves the path of `--result` unknown writes no file.

## Rules for these outputs

- Each file has a schema number. Fields are only added under the same number; removing a field or changing its meaning raises it. Readers ignore fields they do not know.
- Nothing in the files depends on the test suite, on file names or on paths given to the run beyond echoing the command line.
- Values are written the same way as in P8's JSON, so that one tool reads both with one set of rules.
- Writing the file never changes what the design prints, the waveforms or the exit code.
- The fields that differ between two runs of the same input, options and seed (wall-clock and CPU time, and any later field of that kind) are kept in one object of their own, so that the rest of the file can be compared as it is (added 2026-11-29).
- The file is written under a temporary name in the same directory and renamed when it is complete, so a reader never sees part of a file. When the process ends without a file (killed by a signal, or a fault before the write), the regression tool reports that from the process's exit status; kirimasim cannot (added 2026-11-29).
- kirimasim adds no host name and no user name to the file. Paths appear only as they were given on the command line (added 2026-11-29), and the source names of the coverage file relative to the coverage root (P12 K1, approved 2026-12-14).

## Approvals this plan needs

1. This plan, the P10 row of the README's phase table, and the mention of kirimasim-regress as a sister project.
2. `--result=<file>` and the name and default of the option that counts `$error`, in CLI.md (M1). Approved on 2026-11-29: the option is `--fail-on-error`, off by default.
3. The JSON format of coverage and its merge rule, in ASSERTION_COVERAGE_SPEC (M2a; M2b adds the functional kinds).
4. The design fingerprint in the result file (M3).
