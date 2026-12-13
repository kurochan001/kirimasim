# P10 M1 proposal: the result file

[日本語](p10-m1-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `33930e7d`. Status: **approved on 2026-11-29**, with the ten decisions as proposed. The text proposed for CLI.md, SCHEDULER_SPEC.md and SYSTEM_TASKS.md was applied with the approval. The maintainer subsequently approved the severity-reporting boundary in commit `28b82e15`. [RUNTIME_ABI §4.2](../spec/RUNTIME_ABI.md#run-time-severity-reports-service-21-version-1) It is the proposal for milestone M1 of the [P10 plan](p10-regression-outputs-plan.md). M2a was subsequently implemented with P12 M1. M2b and M3 remain proposals. The texts proposed for the specifications are written out in full under "Proposed specification text", so that what is approved is the wording itself.

## Purpose

`--result=<file>` writes one JSON file about a run, so that a regression tool reads a documented file instead of messages written for people. [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) is the first reader: its plan (read at commit `a35ecac`) has its kirimasim adapter read this file, classifies a run as pass, fail, error, timeout or not run, and puts the first failure message with its time and source position into its report. It also lists "the option that makes `$error` fail a run" as something it needs; M1 settles that option.

## What exists at the base

Read in `src/driver/main.cpp`, `src/front/` and `src/vm/vm.cpp`.

- The driver's `run` calls, in order: `parseArgs`; `loadVpi`; then `runParse` or `runDesign`. `runDesign` writes the version line, calls `prepareDesign` (which reads a saved SIR with `readDesign`, or calls `front::compile`), builds the native module when the tier asks for it, runs, and maps the reason for ending to the exit code in `exitCode`. `--stats=json` is written last, in `run`.
- `front::CompileResult` carries `unsupported`, `numErrors`, `numWarnings` and the diagnostics as one text. Nothing gives the first error as fields.
- The severity tasks are formatted in the VM (`SysTask::Fatal`, `Error`, `Warning`, `Info`) and written with the Context's output. Nothing counts them, and nothing remembers the first.
- The other report files (`--report-islands`, `--report-tier`, `--report-fusion`) are written directly to their path; when one cannot be written, the run ends with `cannot write ... report` and code 2.
- `src/json_string.h` writes JSON strings. No JSON reader is needed for M1.

## Decisions proposed

1. **One file, written once, at the end.** The driver writes the file as the last thing `run` does, after `--stats=json`, on every path that returns through `run`. Nothing is written while the run goes on.
2. **Stages.** The file names the last stage that ran. The stages are those the driver already has:

   | `stage` | Where in the driver | Can end with |
   | --- | --- | --- |
   | `command_line` | `parseArgs` | 2 |
   | `vpi_load` | `loadVpi` | 2, 6 |
   | `sir_load` | `readDesign`, with `--load-sir` | 2 |
   | `elaboration` | slang, inside `front::compile` or `parseAndElaborate` | 2 |
   | `lowering` | making SIR and verifying it, inside `front::compile` | 2 for an unsupported construct, 3 for a verifier error |
   | `native_build` | building or loading the native module | 2 |
   | `simulation` | the run | every code of CLI.md 5 |

   A run that ends where it was asked to (`parse`, `--dump-sir`) names the stage it reached, with exit code 0.
3. **Counting belongs to the kernel.** The meaning of constructs is decided in `front` and `kernel`, and the VM only executes (`CLAUDE.md`). The kernel gets one place that every tier calls for a severity report: it counts the report by severity and keeps the first `$error`, `$fatal` or run-time error of the design, with its message, source position, scope and time. The VM's formatting moves behind that call unchanged, so the lines on standard error stay as SYSTEM_TASKS 10.1 says.
4. **The counts are not event counters.** They are results of the design, not work of the simulator, so they do not go into `--stats=json`: PerfCount fails on a counter that is not in its expected values (PERFORMANCE 4.1), and every expected file would change.
5. **The first error of the input comes from `front`.** `front` returns the first error as fields (file, line, column, text, and whether it is slang's or an unsupported construct) beside the text it returns today. The driver does not parse diagnostics.
6. **Assertion failures.** An `assert` or `assume` with no else calls `$error` with the message `Assertion failed` (SYSTEM_TASKS 10.1); `front` marks that call, and the kernel counts it both as an `$error` and as an assertion failure. A failing assertion that has an else runs the user's statements and is not counted in M1. The field is named so that P5's assertion work can widen it without a new schema number.
7. **The option that counts `$error`: `--fail-on-error`, off by default.** With it, a run in which `$error` was reported at least once ends with code 1 when it would have ended with 0. The run is not cut short, `final` runs as usual, and the reason for ending stays what it was, as `--stop=error` keeps the reason stop. Off by default, so the standard's behaviour and every existing expected value stay as they are. Reports of unique, unique0 and priority violations are warnings and are not counted, as SYSTEM_TASKS 10.4 already says.
8. **Atomic write.** The file is written as `<file>.tmp` in the same directory and renamed to `<file>` when complete. A path whose directory does not exist or cannot be written is an error of the command line, found before the run starts.
9. **When the file cannot be written at the end.** As for the other reports, the run prints `kirimasim: error: cannot write result file <file>` and ends with code 2. When the run's own code is not 0, that code is kept, so that a failure of the design is not hidden. The plan's rule that writing the file never changes the exit code is about a file that is written.
10. **No file** when the command line is wrong before `--result` has been read, on the second SIGINT (which ends at once, SCHEDULER_SPEC 16.2), and when the process is killed or crashes. A reader treats a missing file as "kirimasim did not finish" and reports it from the process's exit status.

## The file

Schema `kirimasim.result/1`. Keys shared with P8's JSON keep P8's names (`schema`, `tool`, `args`).

```json
{
  "schema": "kirimasim.result/1",
  "tool": {"name": "kirimasim", "version": "0.3.0", "commit": "0123456789ab", "slang": "8970e0b1"},
  "args": ["--top=tb", "--seed=7", "--result=out/r.json", "core.sv", "tb.sv", "+mode=3"],
  "seed": 7,
  "stage": "simulation",
  "exit_code": 1,
  "end": {"reason": "fatal", "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}},
  "reports": {"info": 0, "warning": 2, "error": 1, "fatal": 1, "assertion_failures": 0},
  "diagnostics": {"errors": 0, "warnings": 3},
  "first_error": {
    "kind": "fatal", "message": "checksum mismatch",
    "file": "tb.sv", "line": 42, "scope": "tb.u_chk",
    "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}
  },
  "files": {"waveforms": ["out/w.fst"], "coverage": []},
  "timing": {"wall_s": 1.25, "cpu_s": 1.21}
}
```

| Field | Content | Present |
| --- | --- | --- |
| `tool` | The version and commit of the version line (CLI.md 4), and slang's pin | Always |
| `args` | The command line as given, in order, as the version line echoes it | Always |
| `seed` | The value of `--seed`, 0 when not given | Always |
| `stage` | The last stage that ran (table above) | Always |
| `exit_code` | The code the process ends with | Always |
| `end.reason` | A name of SCHEDULER_SPEC 16.2, the same as `sim.end_reason` | When `stage` is `simulation` |
| `end.time` | The final simulation time: the steps of the design's precision as a decimal string, the precision, and the text of CLI.md 4 | When `stage` is `simulation` |
| `reports` | Severity reports of the run, by severity, and assertion failures (decision 6) | When `stage` is `simulation` |
| `diagnostics` | Errors and warnings of elaboration and of making SIR, as `front` counts them | When elaboration ran |
| `first_error` | The first error: `kind` is `error` or `fatal` for a severity task, `runtime` for a run-time error of the design, `input` for a diagnostic of slang, `unsupported` for an unsupported construct, `command_line`, `native_build`, `limit` for a limit that ended the run, or `internal`. `message`; `file`, `line` and `column` when there is a position; `scope` and `time` for errors of the run | When there was an error |
| `files` | The waveform files of `--wave` and of `$dumpfile`, as the paths were given; coverage files from M2 on | Always, possibly empty |
| `timing` | Wall-clock and CPU time of the process in seconds | Always |

Rules, beside those of the [plan](p10-regression-outputs-plan.md):

- `timing` is the only object that differs between two runs of the same input, options and seed. Apart from `timing` and `args`, the file is the same on tier 1 and tier 2.
- The steps of a time are a string, because a time can exceed what a JSON number holds exactly.
- Keys are written in the order of the table. Readers ignore keys they do not know; a key is never removed or changed under the same schema number.
- kirimasim adds no host name and no user name. Paths appear as they were given.

## Proposed specification text

These are the amendments that approving this proposal approves. They were applied in the approval commit of 2026-11-29; section 2.8 of CLI.md holds the tables and rules in full.

**CLI.md 2.2, a new row:**

> | `--fail-on-error` | A run in which `$error` was reported at least once ends with code 1 when it would have ended with code 0. The run is not cut short, `final` runs, and the reason for ending does not change. An `assert` or `assume` with no else that fails counts, as it calls `$error` (SYSTEM_TASKS.md 10.1); reports of unique, unique0 and priority violations do not (SYSTEM_TASKS.md 10.4). Off by default | P10 |

**CLI.md 2.3, a new row:**

> | `--result=<file>` | Write one JSON file about the run when it ends, schema `kirimasim.result/1` (2.8). The file is written also when the run ends before the simulation starts or at a limit. It does not change what the design prints, the waveforms or, once written, the exit code | P10 |

**CLI.md, a new section 2.8, "The result file":** the table of stages, the table of fields and the rules of "The file" above, and decisions 8 to 10.

**CLI.md 5, row of code 1:**

> | 1 | fatal | `$fatal`. With `--fail-on-error`, one or more `$error` in a run that would have ended with code 0 (the reason stays what it was). `$stop` with `--stop=error` is also 1 (the reason stays stop; approved 2026-10-19) |

**CLI.md 6:** the first item, "The name and default of the option that counts `$error`", is removed.

**SCHEDULER_SPEC.md 16.2, row of fatal:** "With the option that counts `$error` enabled, one or more `$error`" is replaced by a sentence under the table:

> With `--fail-on-error` (CLI.md 2.2), a run in which `$error` was reported ends with code 1 when its code would have been 0. Its reason for ending does not change, as with `--stop=error`.

**SYSTEM_TASKS.md 10.4:** "The option that counts `$error` (CLI.md 6)" becomes "`--fail-on-error` (CLI.md 2.2)".

**RUNTIME_ABI.md:** the kernel's call for a severity report (decision 3) is part of the kernel's boundary. Its entry is written with the implementation and shown in the review diff before the approval commit; it is not approved by this note.

## Tests

One new CLI test, `tests/cli/run_result_tests.py`, in the form of the existing ones (`run_stop_tests.py`, `run_wall_time_tests.py`). Its designs are small and written for it.

| Case | Expected in the file |
| --- | --- |
| `$finish`; events run out; `$stop` | `simulation`, code 0, reason `finish`, `quiescent`, `stop` |
| `$fatal`; `$stop` with `--stop=error` | Code 1; reason `fatal`; reason `stop` |
| `$error` without and with `--fail-on-error` | Code 0 and code 1, reason `finish` both times, `reports.error` 1, `first_error.kind` `error` |
| A failing `assert` with no else | `reports.assertion_failures` 1 and `reports.error` 1 |
| A wrong option after `--result` | `command_line`, code 2 |
| A syntax error; an unsupported construct | `elaboration` and `lowering`, code 2, `first_error` with file, line and column |
| A saved SIR that does not verify | `sir_load`, code 2 |
| `--tier=native` with a compiler that does not exist | `native_build`, code 2 |
| A run-time error of the design | `simulation`, code 2, reason `error`, `first_error.kind` `runtime` with scope and time |
| `--max-time`; `--max-wall-time` | Code 4, reasons `time_limit` and `wall_time_limit` |
| A zero-delay loop; `--max-procs` | Codes 5 and 6, `first_error.kind` `limit` |
| The first SIGINT | Code 130, reason `interrupted`, file written |
| `parse`; `--dump-sir` | `elaboration` and `lowering`, code 0, no `end` |
| The same run on `--tier=vm` and `--tier=native`; the same run twice | Equal apart from `timing` and `args`; equal apart from `timing` |
| A directory that does not exist | `command_line`, code 2 before the run, no file |
| A result file that cannot be written at the end | The error line; code 2 when the run's code was 0, the run's code otherwise; no `.tmp` file left |

Code 3 cannot be provoked from the command line without a fault of kirimasim. A unit test of the writer covers it with an internal status given directly.

The existing expected values do not change: without the two options nothing differs.

## Work

1. `front`: the first error as fields.
2. `kernel`: the severity report call with its counts and first error; the VM calls it.
3. `driver`: `--result`, `--fail-on-error`, the stages, the writer and the atomic write.
4. The CLI test and the unit test.
5. The RUNTIME_ABI entry, in a review diff with the implementation. The other amendments above were applied with the approval.

## Approvals this proposal needs

1. This proposal, and with it M1 of the P10 plan.
2. The ten decisions, in particular: the name and default of `--fail-on-error` and that it does not end the run (7); what counts as an assertion failure in M1 (6); the exit code when the file cannot be written (9).
3. The proposed specification text for CLI.md, SCHEDULER_SPEC.md and SYSTEM_TASKS.md.
4. The RUNTIME_ABI entry, by its review diff.
