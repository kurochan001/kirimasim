# P10 plan: stable outputs for regression tools

[日本語](p10-regression-outputs-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `6cf05546`. Status: proposed, not yet approved. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note.

## Purpose

Running a verification plan's tests in parallel and writing an Excel verification report from the results is the job of a separate tool, [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress), whose [plan](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/PLAN.md) holds everything about plans, scheduling and reports. It is kept out of this repository because it should drive other simulators too, which this repository does not run (`CLAUDE.md`, "What must not go in the public repository"), and because the simulator must hold no knowledge of tests (`CLAUDE.md`, "Do not put knowledge of the test suite in the simulator").

P10 in kirimasim is small: it makes kirimasim's outputs stable and machine-readable, so that such a tool reads documented files instead of parsing messages written for people.

## What exists

- Exit codes and reasons for ending are fixed (CLI.md 5, SCHEDULER_SPEC 16.2).
- `--stats=json` writes the event counters, with the reason for ending, as JSON at the end of standard output, after what the design printed (CLI.md 2.2). A tool must then separate it from the design's own output.
- `--seed` fixes the seed, and the version line names it (CLI.md 2.2, 4).
- The option that makes `$error` count towards exit code 1 is named in CLI.md 5, but its name and default are listed as not decided yet.
- ASSERTION_COVERAGE_SPEC has a section for the JSON format of coverage, not written yet.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | `--result=<file>`: one JSON file per run, schema `kirimasim.result/1`. It holds the reason for ending and the exit code, the final simulation time, the seed, kirimasim's version and slang's pin, the command line, the numbers of `$info`, `$warning`, `$error` and `$fatal` reports and of assertion failures, the first error (its message, simulation time, source position and scope), wall-clock and CPU time, and the files the run wrote (waveforms, coverage). Settle the name and default of the option that counts `$error` | For every reason of SCHEDULER_SPEC 16.2, a test ends with that reason and the file names it with the right code; the file is written also when a limit or SIGINT ends the run; the file's content does not depend on the tier |
| M2 | The JSON format of coverage in ASSERTION_COVERAGE_SPEC, with a schema number, and the rule for merging the coverage of several runs (several seeds) | Written together with P5's coverage; merging the files of two runs gives the same result as one run that covers both, on a matrix of covergroups and assertions |
| M3 | The design's fingerprint in the result file, from P8 M1b | The fingerprint equals the one in the saved design database for the same inputs |

M1 depends on nothing else and can come early. M2 is written with P5's coverage. M3 needs P8 M1b.

## Rules for these outputs

- Each file has a schema number. Fields are only added under the same number; removing a field or changing its meaning raises it. Readers ignore fields they do not know.
- Nothing in the files depends on the test suite, on file names or on paths given to the run beyond echoing the command line.
- Values are written the same way as in P8's JSON, so that one tool reads both with one set of rules.
- Writing the file never changes what the design prints, the waveforms or the exit code.

## Approvals this plan needs

1. This plan, the P10 row of the README's phase table, and the mention of kirimasim-regress as a sister project.
2. `--result=<file>` and the name and default of the option that counts `$error`, in CLI.md (M1).
3. The JSON format of coverage and its merge rule, in ASSERTION_COVERAGE_SPEC (M2).
4. The design fingerprint in the result file (M3).
