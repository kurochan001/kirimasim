# TEST_SUITE: the test suite

[日本語](TEST_SUITE.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** A test passes when it satisfies its reviewed oracle, which can
include an expected rejection; the [validation
guide](../VALIDATION.md#read-pass-failure-unsupported-and-skip-correctly) explains pass,
unsupported and skip results.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; new P4 (mixed VM/native execution foundations) and P7 (final performance tuning) are inserted, old P4→P5 and old P5→P6, with tier numbers unchanged ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

**Revision (2026-12-03, approved).** Human sampling moves to P6 or later. This supersedes the P5 milestone deadlines approved on 2026-11-29.

**Phase scope amendment (approved 2026-10-23):** [P1_SCOPE](P1_SCOPE.md)
advances the forms its [closed exit list](P1_SCOPE.md#closed-exit-list-approved-2026-11-07) names, from
later-phase or out-of-scope work, into P1. Existing semantic rules remain; missing details need review before code.
The [P3–P7 roadmap](../notes/p3-p7-roadmap-revision.md) gives the current phase assignments for later work.

Priority: P0. Status: **approved (amendment approved 2026-10-15)**. The points of an independent review and the results of writing tests were applied to the version approved on 2026-10-14. The same day, the rule that tests depending on the unit of time write a timescale was added (approved). The "list of required tests" was fixed on 2026-10-15, after every test in it was written and the clauses of the standard checked. The same day, tests that run in P3 were removed from the P1 passing condition of the list of required tests (approved). Also, the meaning of `spec` was changed to "decided against the clause of the standard", and `:spec_check:`, which says whether an AI or a person did the checking, was added (approved). On 2026-10-16 the items `:expected_exit:` and `:expected_stderr:`, and how the P1 passing conditions are measured, were added (approved). The same day, the rule of comparing without blank lines, `:issue:`, the rules for bug tests and negative controls, and how the control simulators are treated were added (approved). The same day, the gaps in the tests and the plan to fill them, and the rate and procedure of sampling by people, were added (approved). The same day, the item `:generator:` and an update of the list of categories were added (approved). The same day, `:expected_stderr:` was made to compare fatal and info lines too (approved). On 2026-10-18, the category `illegal`, which already held tests, was added to the list of categories (approved). The same day, the rules protecting expected values were made to name `.expected` and `.stderr` files, as the tool now checks them (approved), and CI was made to check pushes to `main` too (approved). The same day, headers that cannot be read as written and the list of allowed skips were added to "What is judged now", and the list to the rules protecting expected values (approved). The same day, the number of UVM tests in the population was corrected (approved). On 2026-10-19, the source of expected values `choice` with its `.choice` files, and the tests and generators of the choices where the standard leaves the result open, were added (approved). The same day, `choice` was made to point to UNSPECIFIED_BEHAVIOR.md (approved). The same day, the commit of kirimasim-tests named in "The present state" and in "90% of our own tests" was given its name after the history was rewritten (approved). The same day, the header items passed to kirimasim were added to "What is judged now" (approved). The same day, features outside the design's scope were left out of the population of "90% of our own tests" (approved). On 2026-10-20, the tests of state and Contexts were added to the list of required tests (RUNTIME_ABI.md 9; approved). The same day, those tests were written, and `front_parallel` was added to the list, not as a P1 condition (approved). The same day, a bound on what a run writes was added to "What is judged now" (approved). The same day, where a test runs was added there too (approved). On 2026-10-21, the empty standard input of a test was added to "What is judged now" (approved). The same day, the items that the test suite repository uses (`:expected_stderr_regex:`, `:args:`, `:dpi_c:`, `:vpi_c:`, `nonzero` of `:expected_exit:`, and its meaning of `:files:`) were added, with how kirimasim is judged by them (approved). The same day, the sv-tests condition was made to hold on each OS that CI runs on (approved). On 2026-10-22, the population's expected values were moved to kirimasim-tests `179c55d`, the names, the count and the gate staying as they are (approved). The same day, the row of `front_parallel` in the list of required tests was brought up to date (approved). On 2026-10-28, the population's expected values were moved to kirimasim-tests `41085fe` in the same way (approved). The same day, the expectations of the command-line matrices (`.warnings`, `.stdout`, `.accepted`) and the gate lists were added to the rule protecting expected values (approved).

This document sets the format, categories, rules of expected values and the simulators compared against for kirimasim's test suite (`tests/suite/`, and in future a conformance test suite published in a separate repository). Unit tests (`tests/unit/`) and PerfCount (`tests/perf_counts/`) share only the rules that protect expected values.

## When checks run

One Linux job checks policy, the commit range, test files and dependency pins on pushes to main and pull requests. If only the Markdown and diagram paths listed in `ci.yml` change, these checks suffice. Otherwise it also runs the dev suite. The full manual CI run before release adds the other platforms, compilers and presets. The scheduled Nightly runs the Linux benchmarks and P1 checks in one release build. Its other groups run separately on request.

## Purpose

- Base correctness on "expected values whose source is recorded".
- Make a conformance test suite that developers of other simulators can use too, not only kirimasim. For that, the format is compatible with sv-tests.
- Make it possible to trace, from the test file alone, when, by whom and on what grounds an expected value was decided.

## Format of a test

### Where files go, and their granularity

- One test is one `.sv` file (and helper files if needed).
- It goes in `tests/suite/<category>/<name>.sv`. The categories now are `sched` (scheduling), `syntax` (syntax), `values` (value semantics), `proc` (process control), `cb` (clocking blocks), `smoke` (minimal checks that things work), `nets` (nets), `hier` (hierarchy and ports), `gen` (generate), `cont` (continuous assignments) (approved 2026-10-16), `illegal` (illegal designs that must be rejected), `arrays` (arrays), `containers` (dynamic containers) and `ports` (array ports). When tests grow, categories are added to this list.
- One test checks one feature only (as sv-tests does). When another feature has to be used, there is a separate test of that feature too.
- The name of a test (`:name:`) is unique within the suite, and equals the file name without its extension.

### Metadata header

In the comment at the top of the file, one item per line in the form `:item: value`.

Items defined by sv-tests (read by sv-tests' tools):

| Item | Required | Meaning |
| --- | --- | --- |
| `:name:` | Required | The test's name |
| `:description:` | Required | A short description of what it checks |
| `:tags:` | Required | The features it checks (separated by spaces) |
| `:type:` | Required (a rule of this suite) | `simulation`, `elaboration`, `parsing` and so on (separated by spaces). sv-tests' default is `parsing elaboration`, so a test that runs always writes `simulation` |
| `:should_fail_because:` | Only when failure is expected | Why it fails. With it, the test passes when the tool fails |
| `:files:`, `:incdirs:`, `:defines:`, `:top_module:` | Optional | Several files, include directories, macros, the top module. In sv-tests, `:files:` is the whole list of files given to the tool, in place of the test's own file (checked in sv-tests' `tools/runner` at the fixed commit on 2026-10-21); this suite reads it as the test suite repository does (the table below) |
| `:timeout:` | Optional | Seconds. sv-tests' default is 30 |

Items this suite adds (sv-tests' tools warn "Unsupported test param" and ignore them; checked in the implementation of sv-tests' `tools/runner`):

| Item | Required | Meaning |
| --- | --- | --- |
| `:lrm:` | Required | The standard and clause numbers it rests on. Example: `1800-2023 4.6`. Several clauses are separated by spaces |
| `:oracle:` | Required | The source of the expected values ("Source of expected values" below) |
| `:fourstate:` | Required | Whether it uses 4-state values (X, Z). `yes` or `no` |
| `:nondeterministic:` | Required | Whether the result may depend on a point whose order the standard does not set. `yes` or `no` |
| `:expected_stdout:` | Required for `simulation` | The expected standard output of the run ("Expected standard output" below) |
| `:expected_error:` | Required with `:should_fail_because:`, unless `:expected_stderr_regex:` is written | The position and text of the intended diagnostic. `<line>:<column>: error: <text>` |
| `:spec_check:` | Required when `:oracle:` has `spec` | Whether an AI or a person checked against the standard. `ai` or `human` ("Source of expected values" below) |
| `:issue:` (approved 2026-10-16) | Optional | The numbers of the issues that led to the test (separated by spaces). The test's name and place are decided by the clause of the standard and the mechanism, not by issue numbers |
| `:expected_exit:` (approved 2026-10-16; `nonzero` added 2026-10-21; judged only when written, 2026-11-07) | Optional | The exit code of the run: a number, or `nonzero` for any code above 0. When it is not written, the exit code is not compared, except that an internal error (code 3) or a crash (a signal, or a code of 126 or more) still fails the test. **This repository's suite (added 2026-11-12, approved):** `tests/suite/` is judged with `--exit-unwritten zero`, under which a test that does not write the item expects code 0; the rule of not comparing stays for the test suite repository, which also judges other simulators. A number other than 0 is one of kirimasim's codes (CLI.md 5), so a test with one is not used to judge other simulators; `0` and `nonzero` hold for any simulator, and the test suite repository uses only these |
| `:generator:` (approved 2026-10-16) | Required only for tests made by a generator | The generator that made it, and the version of its table of rules. `<file name under tools>@<version>` (for example `gen_net_matrix.py@1`). Versions start at 1 and rise when the table of rules changes. Generated tests are not edited by hand; the generator is fixed and they are made again |
| `:expected_stderr:` (approved 2026-10-16; fatal and info lines added the same day) | Optional | In the form `@<name>.stderr`, the complete sequence of these lines kirimasim writes to standard error: lines containing `: warning: ` or `: error: `, and lines starting with a source position (`<file>:<line>`) and containing `: fatal: ` or `: info: ` (`$fatal` and `$info`; SYSTEM_TASKS.md 10.1). kirimasim's own `kirimasim: info:` lines (the version line, the line of the reason for ending) are not compared (the version line changes with each commit). Of a file's path, only the part from the test's file name on is compared. It depends on kirimasim's form, so it is not used to judge other simulators. `.stderr` files too fall under the rules protecting expected values |
| `:expected_stderr_regex:` (added 2026-10-21) | Optional; with `:should_fail_because:`, required unless `:expected_error:` is written | A Python regular expression for the simulator's messages, as the test suite repository defines it; kirimasim's messages are its standard error. With `:should_fail_because:`, a line of them that contains "error" (in any case), or the `: fatal: ` line of an elaboration-time `$fatal` (SYSTEM_TASKS.md 10.1; added 2026-12-15, approved), has to match it, and the tests give the file and line of the error, such as `test_x\.sv:12:`. Otherwise the messages of the run have to match it somewhere (`re.search` with `re.MULTILINE`). Unlike `:expected_error:`, it does not depend on the wording of kirimasim's diagnostics |
| `:args:` (added 2026-10-21) | Optional | Arguments of the run, separated by spaces, given after the test's file: plusargs such as `+count=3` (CLI.md 1) |
| `:dpi_c:`, `:vpi_c:` (added 2026-10-21) | Optional | `@<file>`: C code next to the test, which implements its DPI imports (35) or is a VPI application (36 to 40). The suite runner builds each named C fixture in the test's temporary directory, a VPI fixture before `parse` ("C fixtures" below) |
| `:interaction_model:`, `:interaction_values:`, `:combination_gap:`, `:formal_case:` (added 2026-11-07) | Optional | Items of the test suite repository, for its generators and formal checks. The judge here reads past them. A test of `:type: formal` is only parsed here |
| `:compilation_unit:` (added 2026-11-14) | Optional | `single`, as the test suite repository defines it: the test needs use model a) of 3.12.1, in which all the files of one command line form one compilation unit. No other value is allowed. A test without the item does not depend on the use model |
| `:negative_timing:` (added 2026-12-16) | Optional | `enabled`, as the test suite repository defines it: the test needs `$setuphold` and `$recrem` to take negative limits (31.9), which kirimasim does with `--negative-timing-checks=on` (CLI.md 2.2). No other value is allowed. Without the item, a negative limit is used as 0, kirimasim's default |
| `:files:` as this suite reads it (added 2026-10-21) | Optional | Other files next to the test, separated by spaces, as the test suite repository defines it: sources (`.sv`, `.v`), given before the test's file in the order written, and files that the design includes with `` `include ``, whose directories are given as `+incdir+<dir>` |

Rules:

- Do not copy text of the standard into the header. Write descriptions in your own words.
- `:expected_error:` follows the form of kirimasim's diagnostics (slang's form: `<file>:<line>:<column>: error: <text>`). Other simulators are not required to give the same text. They are judged only on "did it fail", as sv-tests' rules say.
- A `:should_fail_because:` test passes only when kirimasim rejects the design with exit code 2 at the intended place: standard error contains `<file name>:<value of :expected_error:>`, and a line of it containing "error" (or `: fatal: `, as above) matches `:expected_stderr_regex:` (each item that is written is checked). `kirimasim parse` runs first; when it accepts the design, the design is also compiled and run, so that errors kirimasim finds itself after slang count too (amended 2026-10-21). An error there saying that a construct is not supported yet makes the test a skip, under the rule of allowed skips as for other tests. Failing with an unrelated error does not pass (`tools/run_suite_test.py`).
- A test whose output changes with the unit or precision of time (one that prints a nonzero time with `%t`, or uses `$timeformat`, `$printtimescale`, fractional delays or delays with units) writes a `` `timescale `` before its first design element. Without a timescale, the unit and precision of time are up to the implementation (checked: 3.14.2.3), and the default unit of `%t` is the smallest precision in the design (checked: 20.4.3), so without one the expected values depend on the implementation.

### Expected standard output

- A single line is written in `:expected_stdout:`.
- Several lines go in `<name>.expected` next to the test, and the header says `:expected_stdout: @<name>.expected`. The way sv-tests reads headers keeps only the last value of an item written several times, so repeating the item line by line is not used.
- **Blank lines (approved 2026-10-16):** when comparing, blank lines (including lines of only white space) are removed from both the result of the run and the expected values. This matches the rule of the test suite repository's README (`tools/normalize_output.py`). That repository's expected values were made without blank lines, and a comparison that removes only trailing blank lines would fail tests whose output is correct (checked on 2026-10-16 with 4 tests of our own population). The number of blank lines itself is not compared.
- Only standard output is compared. The line of version and options kirimasim gives at the start of a run is removed before comparing (CLI.md decides how).
- A `:nondeterministic: yes` test writes the set of allowed results in `<name>.expected`, the candidates separated by lines of only `---`. The run passes if its result equals any one of them. The set of allowed results is not decided from observed results alone; a person checks it against the standard.
- **`choice` (approved 2026-10-19):** a `:nondeterministic: yes` test may also have `<name>.choice`, next to it and found by its name, holding the one result kirimasim chose among the candidates of `<name>.expected` ("Source of expected values" below). It must equal one of those candidates.
- `<name>.expected` holds expected values, so it falls under the rules protecting expected values (`tools/check_expected_change.py` checks).

### Relation to sv-tests' self-checks

sv-tests judges a `simulation` test by the `:assert: <Python expression>` lines in the simulator's output (checked in sv-tests' `tools/logparser.py`: the test fails if any line's expression is false). So the `simulation` tests of this suite are encouraged to print, apart from the lines compared by `:expected_stdout:`, `:assert:` lines that check the expected values themselves. This is not required. `:assert:` lines are part of standard output too, so when printed they are also included in `:expected_stdout:`. Then the judgment is meaningful when the tests are taken into sv-tests as well.

### What is judged now (approved 2026-10-16)

- A `simulation` test is run, and `:expected_stdout:`, `:expected_exit:`, `:expected_stderr:` and `:expected_stderr_regex:` are compared (`tools/run_suite_test.py`). A test using a construct not supported yet (exit code 2 and an `unsupported` diagnostic) counts as skipped, neither passed nor failed, when it is on the list of allowed skips (below).
- A test expected to fail passes on exit code 2 together with the diagnostic at the intended position (the rule above).
- **Headers that cannot be read as written (added 2026-10-18, approved):** a test fails when the file does not start with its header comment, when an item is not in the tables of "Metadata header" (a misspelled item would otherwise be dropped without a word), when a word of `:type:` is not a kind of test (`preprocessing`, `parsing`, `elaboration`, `simulation`), when a required item is missing, when an item is given more than once (added 2026-11-12, approved; the later one would otherwise replace the earlier without a word), or when `:fourstate:` or `:nondeterministic:` is not `yes` or `no`. An empty candidate among the allowed results of a `:nondeterministic: yes` test (a stray `---`) fails too, since it would pass a run that prints nothing (`tools/suite_header.py`, `tools/run_suite_test.py`).
- **Header items passed to kirimasim (added 2026-10-19, approved):** `:top_module:` is passed to both `kirimasim parse` and the run as `--top=<name>`, one for each name. `:files:` gives its sources before the test's file and the directories of its other files as `+incdir+<dir>`, to both (amended 2026-10-21). `:args:` is given after the test's file, to the run only: plusargs belong to the run (CLI.md 1). `:incdirs:` gives its directories, relative to the test's directory, as `+incdir+<dir>` after those of `:files:`, and `:defines:` gives each `NAME` or `NAME=VALUE` as `-D<item>`, to both, before the test's file (added 2026-11-07, as the test suite repository defines them; `tools/run_suite_test.py`). `:compilation_unit: single` gives `--single-unit` (CLI.md 2.1) to both, before the test's file; without the item, kirimasim's default applies, each file a compilation unit of its own (added 2026-11-14). `:negative_timing: enabled` gives `--negative-timing-checks=on` (CLI.md 2.2) to the run only, before the test's file, as an option of running (added 2026-12-16).
- **C fixtures.** The runner builds the source named by `:dpi_c:` or `:vpi_c:` as a shared library with the configured C11 or C++20 compiler and kirimasim’s public C headers. VPI registration supplies declarations during parsing and elaboration, so the VPI library participates from that stage. A DPI-only library is supplied at execution. The runner supplies the same library to each execution mode, using `-sv_lib` for DPI or `--vpi` for VPI. When both headers are present, the runner builds each fixture once. A missing fixture or failed compilation fails the test. A build configured without DPI call support uses the existing unsupported-test rule for DPI fixtures. Compile-only tests omit the DPI library build.
- **Which files are tests (added 2026-10-21, approved):** in the test suite repository, its tests are the files named `test_*.sv`; its other `.sv` files are sources that tests name in `:files:`. The nightly run of every test of its latest commit takes only `test_*.sv`. In `tests/suite/` every `.sv` is a test, as before.
- **Allowed skips (added 2026-10-18, approved):** the tests that may be skipped as unsupported are listed in `tests/suite/skips.txt`, one per line with its reason. A test not on the list that stops at an unsupported construct fails, and a listed test that runs and passes fails until it is taken off the list, so that a test that passed cannot turn into a skip unseen. Each line must name a test that exists (`tools/check_suite_files.py`).
- **A bound on what a run writes (added 2026-10-20, approved):** kirimasim's standard output and standard error are each kept up to 16 MiB, in `kirimasim parse` and in the run. A run that writes more is stopped, and the test fails. The bound is far above every expected output (the largest in `tests/suite/` is about 160 KB, 2026-10-25). Without it, a design caught in a loop that prints, as a mistake put in by the negative controls can make, used up the memory of the machine and stopped the tests running beside it (#27; `tools/bounded_run.py`).
- **Where a test runs (added 2026-10-20, approved):** kirimasim runs in an empty temporary directory made for each test, and is given the test's file by its absolute path, so that the files a test writes do not meet those of the tests running beside it, and are removed after it. Its standard input is empty (added 2026-10-21, approved; SYSTEM_TASKS.md 6.3), so that a test that reads it does not wait for the terminal (`tools/run_suite_test.py`).

How one test is judged (a summary of the rules above):

```mermaid
flowchart TD
    hdr{"can its header be read as written?"}
    c{"DPI fixture with calls disabled?"}
    sf{"is it expected to fail?"}
    exp2{"exit code 2 with the diagnostic<br/>at the intended position?"}
    run["kirimasim parse, then the run of a simulation test,<br/>in an empty temporary directory, output bounded at 16 MiB"]
    unsup{"stopped at an unsupported construct?"}
    listed{"listed in tests/suite/skips.txt?"}
    cmp{"standard output, exit code and<br/>standard error as expected?"}
    onlist{"listed in tests/suite/skips.txt?"}
    pass(["passes"])
    skip(["skipped"])
    fail(["fails"])
    hdr -- "no" --> fail
    hdr -- "yes" --> c
    c -- "yes" --> listed
    c -- "no" --> sf
    sf -- "yes" --> exp2
    exp2 -- "yes" --> pass
    exp2 -- "no" --> fail
    sf -- "no" --> run --> unsup
    unsup -- "yes" --> listed
    listed -- "yes" --> skip
    listed -- "no" --> fail
    unsup -- "no" --> cmp
    cmp -- "no" --> fail
    cmp -- "yes" --> onlist
    onlist -- "no" --> pass
    onlist -- "yes" --> fail
```

### External kirimasim-tests cases

These rules apply only to the external suite. Keep the checks for
`tests/suite/` unchanged.

- Prefer `:expected_stdout_kirimasim:` over `:expected_stdout:`. Ignore
  other simulator overrides. Skip when only other simulators have an
  expectation. Compare the ordered frame names of the `$stacktrace`
  fixtures, ignoring paths and source positions (20.17.2).
- Map `--compilation-unit=single` to `--single-unit` and `per-file` to
  the default for both parse and simulation. Select the `:fst_file:`
  output with `--wave=`. Compare `:wave_expected:` using the external
  suite's waveform text format. A missing required waveform fails.
- A positioned unsupported diagnostic at parse or execution, or a
  documented refusal of a required vectored select, yields a skip.
  Check exit status only when `:expected_exit:` is present. A diagnostic
  expected at elaboration can satisfy the test there. Check all requested
  output and diagnostics. Unexpected errors, internal failures, signals
  and timeouts still fail.

## Categories

| Category | Content | Treatment |
| --- | --- | --- |
| A | Tests we wrote | Published. Licence Apache-2.0 |
| B | Copies of examples in the standard | Not published. Rewritten with different identifiers, structure and values, and moved to A |
| C | Third-party RTL (CVA6, Ibex, OpenTitan and so on) | Not bundled. Referred to by scripts that fetch them, under their own licences |

Only category A may go in the published suite. When rewriting category B, do not rewrite while looking at the original example; first write down, in your own words, the rule to be checked, then write a new test.

## Source of expected values (`:oracle:`)

| Value | Meaning |
| --- | --- |
| `spec` | Decided against the relevant clause of the standard. `:spec_check:` says whether a person or an AI did the checking |
| `iverilog@<version>` | The result of that version of Icarus Verilog |
| `verilator@<version>` | The result of that version of Verilator (2-state only) |
| `consensus` | Agreement of several simulators, with grounds in a clause of the standard |
| `choice` (approved 2026-10-19) | Where the standard does not set the result, the result kirimasim chose, as a specification of this repository writes it (UNSPECIFIED_BEHAVIOR.md lists them) |

Rules:

- With several grounds, list them separated by spaces. Example: `:oracle: spec iverilog@13.0`.
- A test with neither `spec` nor `consensus` and only one simulator's result is taken as "needs checking". When it is checked in the standard, `spec` is added. The list of tests needing checking can be made mechanically from the headers.
- A test that writes `spec` writes `:spec_check:`. Its value is `ai` when an AI (Claude Code) read the clause of the standard and checked, and `human` when a person checked it in the clause. When a person checks it, `ai` is replaced by `human`. The expected values of `ai` tests are, as AI_POLICY.md says, the AI's proposals, not ones a person checked one by one. The published README says so too.
- Always write the version. Use the release versions fixed under "For the grounds of expected values" in "Simulators compared against" below.
- **Using `choice` (approved 2026-10-19):** it goes with `:nondeterministic: yes`. `<name>.expected` holds, as for any such test, the set of results the standard allows, and `<name>.choice` the one kirimasim chose. kirimasim's run is compared with `.choice`, and other simulators' runs with `.expected`. When the set of allowed results was checked in the standard, the test writes `:oracle: spec choice` and `:spec_check:`.
- Output of commercial simulators is not used for published expected values.
- Results of unpublished simulators are not written in `:oracle:`. Such results are recorded only in a private inventory table. A test with no other grounds stays out of the published suite until a person checks it in the standard or with the published simulators above.
- Results of a simulator known not to follow the standard are not used as grounds. Differences are written in the test's comments with clause numbers.
- **The control simulators are one piece of evidence (approved 2026-10-16):** the results of Icarus Verilog and Verilator are not the correct answer but one piece of evidence. When the controls disagree with each other, or a control does not support the feature (Icarus's classes, Verilator's 4 states and so on), the clause of the standard decides. Examples in the standard that state their results are strong grounds, so they are made into tests by category B's procedure (rewritten in our own words).
- **Expected values are assumed to have errors (approved 2026-10-16):** whether an AI or a person wrote them, expected values can be wrong. `:spec_check: ai` tests are sampled by people and checked against the standard. The rate and procedure are set in "Gaps in the tests and the plan to fill them" (approved 2026-10-16).

## Bug tests, and checking that tests fail (approved 2026-10-16)

- **Mechanism matrix:** when fixing a bug, add not one reproducing example but a matrix test of the mechanism. The matrix's axes are: the place (module variables, variables of static and automatic subroutines, class properties, interface members, generate scopes, package variables, array elements, part-selects, structure members and so on); the way of reading or writing (reads, blocking assignments, NBAs, continuous assignments, force and release, hierarchical references, `ref` arguments, sensitivity of `@` and `wait`, `$monitor`, VPI, waveforms); the spelling of the name (short names, hierarchical names, `C::s` and `obj.s`, through a typedef and so on); the container (module procedures, class methods, automatic tasks, fork branches, interfaces, generate, packages). Matrices are not written by hand but made by generators. Generators and the sources of the expected values of the tests they make are managed together.
- **Mechanisms whose matrices are made first:** hierarchical names (23.6), lifetimes of variables (6.21), NBAs (10.4.2), event controls (9.4.2), bit- and part-selects (11.5.1), process control (9.7), generate loops (27.4), virtual interfaces (25.9), force and release (10.6.2), package references (26.3). All come down to where a variable is placed, what a name binds to, and when a process wakes. Each matrix is made in the stage that implements the feature.
- **Negative controls:** check that the judging tools and the tests really fail on a wrong implementation. The manual `mutations` group of Nightly inserts one chosen error at a time in `valsem`, the kernel's word operations or the scheduler. It checks the oldest results first and fails if any error has gone unchecked for seven days. This check runs only on request. A successful scheduled run makes no claim about mutation coverage. An error that makes no test fail is recorded as a hole in the tests. The judging tools are tested to fail on a copy with one expected value changed.
- **No tests that do not run:** every `.sv` under `tests/suite/` is registered with CTest by glob. A `.expected` or `.stderr` with no matching `.sv` fails CI, and so does a `.choice` (approved 2026-10-19; `tools/check_suite_files.py`). The number of tests skipped as unsupported is always given next to the number passed.
- **Judging rules live in one tool:** only `tools/run_suite_test.py` decides pass or fail for this suite. The sv-tests comparison (`tools/svtests.py`) is a separate tool that judges by sv-tests' rules, and is not used to judge this suite.
- **Agreement of the two tiers (from P3):** once tier 2 exists, every test of this suite runs on both tier 1 and tier 2, and equal output is a required condition of CI. The number of tests that run on only one tier is given.
- **Agreement with and without static islands (from P3; approved 2026-11-14):** once islands exist, every test of this suite runs with and without them (CLI.md 2.3), and equal standard output, exit code and standard error is a required condition. A test that differs is listed for a person with its grounds: an order the standard leaves open (4.7; UNSPECIFIED_BEHAVIOR.md D3) or a bug. Expected values are not rewritten to make it pass. Tests check that the counters that do not depend on the tier (PERFORMANCE.md 3.2) are equal between tier 1's island execution and tier 2. The mechanism matrices of islands (the kind of member, the shape of the dependencies, what sits on an island's boundary, the container) and at least one control test per reason code (CODEGEN_SPEC.md "Static islands") are made by generators.
- **Mixed VM/native execution acceptance tests (from P4):** regression tests covering two pillars with five cases: (1a) an `automatic` task suspending across `#delay` or an event wait while preserving locals and issuing an NBA after resume, including a path called from generated C++ into a VM waiting task, checked against VM reference execution (resume time, preserved values, caller return point, NBA order/result) and native path execution; (1b) concurrent multi-frame suspension of the same `automatic` task via `fork` with distinct local values resuming in reverse order; (1c) `disable` / `disable fork` aborting a mid-wait call chain that crosses generated C++ and VM frames without leaks or stale waits; (2a) a combinational circuit with and without a static observer on an intermediate signal (verifying 4-state transitions and event order against VM reference when observed, batched evaluation when unobserved, and fallback when equivalence cannot be proven); and (2b) dynamic intervention on an intermediate signal via `force`/`release` or existing VPI access triggering safe fallback and matching VM reference execution.

Recorded 0.3.0 implementation: Linux Release CI compares the suite across the
VM with islands, the VM with islands disabled, and native with islands. The
comparison of runtime diagnostics preserves the version and seed and removes
the banner's echoed invocation arguments. [Release evidence and reproduction](../VALIDATION.md#compare-execution-modes)

## Gaps in the tests and the plan to fill them (approved 2026-10-16)

### The present state (counted 2026-10-16)

The test suite repository (kirimasim-tests at `823ef30` (`c983cf7` after the history was rewritten), 1853 `simulation` tests) and `tests/suite/` of the main repository (21 tests) were counted by header items and by words in the source with comments and strings removed. Rows counted by words are rough.

| What was looked at | Count | Gap |
| --- | --- | --- |
| `:spec_check:` | All 1853 `ai`, 0 `human` | No expected value has been checked by a person. If the AI and the control simulator make the same error, it is not found |
| `:oracle:` | `spec iverilog@13.0` 1341, `spec verilator@5.052` 497, both 5, `spec` alone 10 | The 502 based on Verilator are all `:fourstate: no` and check only the 2-state range |
| `:fourstate: yes` | 163 (8.8%) | For a conformance suite of a simulator whose default is 4 states, few tests use X and Z |
| `:nondeterministic: yes` | 0 | No test checks the set of allowed results where the standard does not set the order (4.7) |
| Tests whose first clause is in chapter 4 (scheduling) | 13 | Almost no test checks how the regions proceed (each region of 4.4.2, 4.5). This is also the result of removing tests whose order the standard does not set |
| `$strobe`, `$monitor` (21.2.2, 21.2.3) | 2, 1 | Few tests check that values are read in the Postponed region |
| File I/O (21.3), `$readmem` and `$writemem` (21.4), `$dumpvars` (21.7), DPI-C import (35) | 0 each | No tests of features made in P1 |
| `$test$plusargs`, `$value$plusargs` (21.6) | 6 | Few |
| Net strengths, wand and wor (6.6.3), trireg (6.6.4), tri0 and tri1 (6.6.5), switches | 10, 17 (wand to tri1 together), 5 | Few combinations of net resolution (28.12) and strengths (28.11 to 28.15) |
| `:should_fail_because:` | 0 in the test suite repository, 1 in the main one | Almost no test checks that illegal input is rejected |
| Third-party RTL (category C) | 0 | Not checked whether it runs with the size and style of real designs |

How tests grow: the candidates usable with the way tests were collected so far were used up on 2026-10-15. From now on, tests are added by writing them from clauses of the standard, and by matrices made by generators (the section "Bug tests, and checking that tests fail" above).

### Sampling by people (checking `:spec_check: ai`)

The rate and procedure of the sampling by people in "Expected values are assumed to have errors" above are these:

- **Checked by people in full:** tests whose `:oracle:` is `spec` alone (no simulator backs them), tests whose first clause is in chapter 4, `:nondeterministic: yes` tests, and the tests in the list of required tests. As of 2026-10-16, 23 tests in the test suite repository and the 16 required tests of the main one, 39 in all.
- **Of the rest, 5% at random:** chosen with a fixed seed; the list of chosen tests and the seed are recorded. As of 2026-10-16, 92 of the other 1830 tests in the test suite repository.
- **When an error is found:** the sampling of that chapter rises to 20%, and every test of the same mechanism is reviewed. Corrections of expected values go, by the rules protecting expected values, in PRs separate from implementation.
- **Rules of generators:** for tests made by a generator, a person checks the generator's table of rules (truth tables, tables of order and so on) against the clauses of the standard. One check covers every test it makes.
- **Record:** tests checked by a person are changed to `:spec_check: human`. The results of the sampling (how many were checked, how many errors were found) are reported when the review is complete. The material used for checking copies text of the standard, so it is not published.
- **Tests added after the list of 2026-10-16 (amended 2026-11-07):** the 131 tests of that list stay the list for people. Of the generators of both repositories, 5% are drawn with a fixed seed, weighted by the number of tests each makes, and a person checks each one's table of rules. Hand-written tests added since are not drawn. The M8 report states how many tests stay unchecked.
- **Scope and timing (amended 2026-12-03).** Human reviewers will carry out all 145 checks in P6 or later. The completion deadline is open. The sample consists of the 131 tests listed on 2026-10-16 and the rule tables of the 14 generators selected on 2026-11-07. The [P1 M8 report](../notes/p1-m8-report.md) records how many checks were outstanding at P1 exit. The deadline moved from P1 to P2 on 2026-11-14, from P2 to old P4 on 2026-11-22, and to P5 with the P3–P7 roadmap revision on 2026-11-26.
- **Progress.** Record completed human checks in `docs/counts.json` and the README. The P5 feature groups identify which tests and generator tables cover each mechanism. P5 and its milestones can close with checks outstanding.

### What is added during P1

Each is added in the stage that implements the feature, in the same PR as the implementation (they are new tests, so this does not break the rules protecting expected values).

1. **Scheduling matrix:** forms whose order the standard sets (the order of statements in one process; the order Active, Inactive, NBA, Observed, Postponed; moving to Inactive by `#0`; evaluations after NBA updates; `$strobe` and `$monitor` reading in Postponed; the point of final) are combined by a generator. Forms whose order the standard does not set (4.7) are written with `:nondeterministic: yes` and the set of allowed results. A person checks the set in the standard (the rule of "Expected standard output" above). Each section of SCHEDULER_SPEC.md gets at least one test.
2. **4-state matrix:** for operators (11.4), conditions (12.4), case matching (12.5), edges (9.4.2) and net resolution (6.6, 28.12), a generator makes matrices whose axes are the positions of X and Z, widths and signedness. The generator computes the expected values from the tables of the standard, and they are checked against Icarus 13.0's results. Differences are decided by the clause of the standard and written in the test's comments. Expected values are not made from kirimasim's `valsem` (that would make the answer from what is being judged).
3. **Tests of P1's features:** file I/O (21.3), `$readmem` and `$writemem` (21.4), plusargs (21.6), DPI-C import (35), waveforms. Whether sv-tests' format has items for the C source of DPI-C and for passing plusargs to a test is not confirmed (check by reading sv-tests' `tools/runner`). If not, a proposal for items of this suite is made in the stage that implements the feature. Waveform tests are written after the format of waveform summaries in "Not confirmed, to be decided later" below is set.
4. **Tests expected to fail:** for each feature implemented, add at least one form the standard makes illegal (`:should_fail_because:` and `:expected_error:`). Diagnostics of unsupported constructs are kirimasim's own rule, so they are checked in `tests/cli/`, not in this suite.
5. **Net matrix:** in the stage that implements instances, ports and nets, make a matrix whose axes are the kinds of net (6.6.1 to 6.6.6), the number of drivers, and strengths (28.11 to 28.15).
6. **Counting tool:** put the tool that makes the table above in `tools/`, and have a nightly job produce the table. The table also goes in the report at the end of P1 (M8).
7. **The choices where the standard leaves the result open (approved 2026-10-19):** their test groups are made as mechanism matrices by generators.
   - New: `gen_time0_order_matrix.py` (the order at time 0, SCHEDULER_SPEC.md 6.1: each kind of procedure written in either order), `gen_region_order_matrix.py` (orders within a region and of NBAs, SCHEDULER_SPEC.md 4.3 and 13, and the forms of `#0`), `gen_eval_order_matrix.py` (left-to-right evaluation, VALUE_SEMANTICS.md 3.1). The limits of CLI.md 2.7 are checked by `tests/cli/run_cli_tests.py`, `run_process_limit_tests.py`, `run_wall_time_tests.py`, `gen_zero_time_loop_matrix.py` and `gen_call_depth_matrix.py`; `--init-values`, `--cond-x`, `--bounds-check` and `--stop` by `run_init_values_tests.py`, `run_cond_x_tests.py`, `gen_bounds_check_matrix.py` and `run_stop_tests.py`.
   - Existing ones that cover groups already: `gen_zero_time_loop_matrix.py` and `gen_call_depth_matrix.py` (runs that do not advance time), `gen_delay_matrix.py` and `gen_delay_value_matrix.py` (delays), `gen_logic_matrix.py`, `gen_select_matrix.py` and `gen_cond_op_matrix.py` (x), `gen_disable_matrix.py`, `gen_fork_matrix.py` and `gen_process_lifetime_matrix.py` (lifetimes), `gen_format_flag_matrix.py` and `gen_format_source_matrix.py` (output).
   - Limits and diagnostics are checked with `:expected_exit:` and `:expected_stderr:`; no item such as `:expected_diag:` is added. Groups of P3 and later are made in their phase.

Recent implementation coverage (2026-10-23):

- [Enum stepping](../../tools/gen_enum_step_matrix.py): 70 suite files covering runtime counts, enum base types, storage locations, process/subroutine contexts and evaluation side effects.
- [Wide streaming targets](../../tools/gen_wide_unpack_matrix.py): 80 suite files covering word boundaries, stream directions and slice sizes, two/four-state values, automatic/ref targets and nonblocking assignments.
- [Runtime scan formats](../../tools/gen_runtime_scan_matrix.py): 50 suite files covering string/packed formats, string/file input, partial assignments and evaluation order. An additional [CLI test runner](../../tests/cli/run_runtime_scan_tests.py) checks 23 diagnostic and input/copyback cases; three unit tests cover the kernel's format preparation.
- [Runtime plusarg formats](../../tools/gen_runtime_plusargs_matrix.py): 50 suite files covering five format representations in ten contexts, repeated format changes, first-match selection, wide values and copyback indices. An additional [CLI test runner](../../tests/cli/run_runtime_plusargs_tests.py) checks 27 diagnostic/copyback cases; three unit tests cover prefix/conversion parsing and output-type validation.

- [Runtime string formats](../../tools/gen_runtime_string_format_matrix.py): 50 suite files covering both `$sformat` and `$sformatf`, five format representations in ten contexts, wide/real/string values, time-unit scaling, scope text and evaluation order. An additional [CLI runner](../../tests/cli/run_runtime_string_format_tests.py) checks 26 diagnostic/evaluation cases; six unit tests cover the shared kernel formatter.

- [Bounds-check matrix](../../tools/gen_bounds_check_matrix.py): 72 CLI designs across two/four states, widths 8/65/129 and twelve contexts, including automatic/ref storage and NBAs. The [runner](../../tests/cli/run_bounds_check_tests.py) compares default/off/warn output and counters, exact warning positions/order, repetition and end counts, plus four invalid options. A kernel unit test checks complete ranges against an independent interval predicate.

These are additions within the existing suite, not new P1 passing conditions.

[Runnable examples and limits](../P1_FEATURES.md) accompany them.

Where they go and how their expected values are treated:

- Generators go in `tools/` of the main repository, and the tests they make are committed too. When changing a generator changes the expected values of existing tests, it goes, by the rules protecting expected values, in a PR separate from implementation.
- The header of a generated test writes the generator's name and the version of its table of rules in `:generator:` (the table of "Metadata header" above (approved 2026-10-16)). A generator can check with `--check` that the committed tests equal its output, and that check is registered with CTest.

### What is left for P3 and later

- Third-party RTL (category C): run Ibex, CVA6 and OpenTitan, referred to by scripts that fetch them, after checking their licences. This is the "real designs" layer (weekly) of the design specification.

### Relation to the passing conditions

- The numbers and populations of the P1 passing conditions (the section "How the P1 passing conditions are measured") do not change. The list of the population is fixed, so newly added tests do not enter the denominator of the 90%.
- The P1 M8 report records items 1 to 6 above as progress measures only. The human review follows the schedule in “Sampling by people” above.

## P4 fusion and suspension acceptance tests

Cover [roadmap cases 1a–3c](../notes/p3-p7-roadmap-revision.md) and the
[mechanism matrix](../notes/p4-performance-proposal.md). Demonstrate
generated resume, fused dispatch, direct stores and grouped NBA issue.
Test matching controls that must take the ordinary path. Cross waiting
mechanism, caller/callee tier, fork, disable and nesting, as well as
observer kind, location and activation time. Include dynamic observation,
synchronous `iff`, overlapping NBA targets, X/Z, time zero, SCC limits,
termination and two independent Contexts.

Compare VM, native and tier check in the same state mode. Check final
values and ordered writes, wakes, NBAs and synchronous observations.
Compare existing PerfCount between like island paths. Use VM with
islands disabled as an independent semantic reference. Preserve all
existing expected values. Confirm execution paths in separate diagnostic
runs and leave diagnostics off during performance timing.

## Random programs (approved 2026-12-20)

[`tools/random_programs.py`](../../tools/random_programs.py) compares what random programs print. It looks for faults between mechanisms, which the matrix of one mechanism does not reach ([proposal](../notes/composition-proposal.md), A). It takes the place of the differential fuzzing that P3 was to decide on.

- **Programs.** A seed gives one program, the same on every machine. It has no race, so the standard gives it one answer, and it uses only what kirimasim has.
- **Between our own runs.** A program prints the same on the VM, with `--tier=native` and from its saved SIR. A crash, an internal error and "unsupported" are failures. `cli/random_programs` runs 30 fixed seeds in CI, without Icarus.
- **Against Icarus 13.0.** The nightly job runs 300 seeds that begin at the date. Icarus is only run. Where it refuses a form or is known to differ from the standard, it gets another spelling of the same meaning. kirimasim runs that spelling too and must print the same. The tool lists the spellings, and what it leaves out, with their clauses.
- **A difference** fails the job, which keeps the seed and the program. The clause of the standard decides which side is right, as for any expected value. A fault of kirimasim gets an issue and a place in a matrix. Where Icarus differs from the standard, the generator gets another spelling or leaves the form out. The random program itself is no regression test.
- **A program that Icarus refuses** is counted and is no failure. The job fails when Icarus refuses more programs than it runs.
- `cli/random_programs_judge` puts mistakes into stand-ins for both simulators and checks that the tool reports each.

## Random constraints (added 2026-12-28 under the maintainer's standing approval)

[`tools/random_constraints.py`](../../tools/random_constraints.py) checks `randomize()` on random sets of constraints. A seed gives one class with random variables, constraints and a function that evaluates the same expressions as ordinary ones (11.4), and the design judges its own run:

- **Values.** Those of a call that returns 1 meet every hard constraint (18.5).
- **Failures.** A call returns 0 only when no values meet the constraints (18.6.1). A set of up to 12 random bits is searched in full, one of up to 48 bits at 30,000 random places.
- **Solutions.** When a small set without a soft constraint has at most 12 solutions, 200 calls give each of them.

`cli/random_constraints` runs 100 fixed seeds in CI, and the nightly job 2,000 that begin at the date. A failure is handled as one of the random programs above. `cli/random_constraints_judge` gives the simulator other constraints than the design checks and expects the tool to report each mistake. The tests need the external solver, so a build without it leaves them out.

## Rules protecting expected values

- A change that changes, removes or loosens the expected values of existing tests goes in a PR separate from changes of the implementation in `src/`. This covers:
  - existing items of `tests/perf_counts/expected.json`
  - existing lines of `tests/**/expected*`, `tests/**/*.expected` and `tests/**/*.stderr`, and of `tests/**/*.choice` (approved 2026-10-19; `tools/check_expected_change.py`)
  - existing lines of `tests/**/*.warnings`, `tests/**/*.stdout` and `tests/**/*.accepted` (the expected warning positions, the expected output and the accepted constructs of the command-line matrices), and of the gate lists `tests/gates/*.txt` (approved 2026-10-28; `tools/check_expected_change.py`)
  - `:expected_stdout:` in `.sv` files, and the bodies of existing tests
  - removing or renaming existing test files
  - adding a test to `tests/suite/skips.txt` (added 2026-10-18, approved): allowing a skip loosens what the test expects, while taking one off the list does not
- Adding new tests and their expected values may be in the same PR as the implementation. A person checks the grounds.
- A PR that changes expected values states the reason and the clause numbers of the standard, and a person approves it.
- CI's `tools/check_expected_change.py` checks the diff from the merge-base of base and head to head for a pull request, and each pushed commit on its own for a push to `main`. Unit tests in `tests/unit/` may be fixed together with the implementation; then the changed assertions are shown as warnings, and a person looks at them in review.

## Simulators compared against (fixed versions)

There are two purposes of comparing, and each uses its own versions (checked 2026-10-14). Both are fixed by commit SHA, not by branch name. A version is raised by a PR that changes this section, after checking the effect on expected values and passing conditions.

### For passing conditions (sv-tests pass rate)

Passing conditions such as "as many as Icarus or more on sv-tests' simulation tags" and "as many as Verilator or more" are compared against the development commits sv-tests fixes as submodules, so that the conditions are the same as sv-tests' published results. Fixing the sv-tests commit fixes the Icarus Verilog and Verilator commits too. The three are always raised together.

| Simulator | Version | Commit | How checked |
| --- | --- | --- | --- |
| sv-tests | master as of 2026-10-14 | `15490e95fd978ada1c1dc59b7c4b53a7edb23b78` | The GitHub API. Licence ISC |
| Icarus Verilog | development (master, 2026-10-10) | `04cc493506bd4d75c861cfc9961e2a56517d7cc6` | `third_party/tools/icarus` at the sv-tests commit above |
| Verilator | development (master, 2026-10-05) | `cb3a916d0c8972a6011ecea386202604c593e0ea` | `third_party/tools/verilator` at the sv-tests commit above |

### For the grounds of expected values (`:oracle:`)

A test's `:oracle: iverilog@<version>` and `verilator@<version>` use release versions, so that people using the published suite can install the same version from a package and reproduce the results, and so that bugs in the middle of development are not taken into expected values.

| Simulator | Version | Commit | Value written in `:oracle:` |
| --- | --- | --- | --- |
| Icarus Verilog | 13.0 (tag `v13_0`, 2026-03-02) | `dfeee909ed9f20b4870dd93423156c0170c0e1ff` | `iverilog@13.0` |
| Verilator | 5.052 (tag `v5.052`, 2026-09-05) | `ea338be98e1e838d3518809ce8899f85a009963c` | `verilator@5.052` |

### Notes on use

- Icarus Verilog and Verilator are only run as external commands. Their source is not read (clean room). Development versions too are only built into executables from the fixed commit.
- A test whose result differs between the release and the development version may be one where either fixed or introduced a bug. Check it in the standard and write it in the test's comments with clause numbers. Neither result is used as grounds of expected values until it is checked.
- Icarus Verilog is started as `iverilog -g2012`, then `vvp -n`. When Homebrew has both 13.0 and a development version, the link may point to the development version. When making expected values, name 13.0's executable explicitly (for example `$(brew --cellar icarus-verilog)/13.0/bin/iverilog`).
- Icarus Verilog from apt on Ubuntu 24.04 is 12.0 (the version used in the design survey). For comparisons in CI, build it from the development commit in the table above with `tools/build_icarus.sh` (approved 2026-10-16; the section "How the P1 passing conditions are measured").
- Verilator is used only for comparisons in the 2-state range. It is not used as grounds of expected values for tests that use 4 states (`:fourstate: yes`).
- Checked example: `sched/nba_order_same_proc.sv` printed `q=2` on both Icarus Verilog 13.0 and Verilator 5.052 (`--binary`) (macOS arm64). Not confirmed at the development commits.

## List of required tests

Apart from pass rates, tests that must not fail are included in the passing conditions. The list below was made from the items named in the design and fixed on 2026-10-15 (approved). The P1 passing condition includes "every test in this list passes, except the later-phase test `cb/input_sample_1step`" (approved 2026-10-15). The P5 passing condition includes that every test in the list passes. Adding or removing items or replacing tests is done by a PR that changes this section, and a person approves it.

| Group | Test | What it checks | Clause | State |
| --- | --- | --- | --- | --- |
| Scheduling | `sched/nba_order_same_proc` | NBAs of one process take effect in statement order | 4.6 | Exists |
| Scheduling | `sched/comb_order` | The order of statements in always_comb, and that it does not wake again on its own writes | 9.2.2.2, 9.2.2.2.1 (checked) | Exists |
| Scheduling | `sched/pulse_history` | A process waiting on a 0→1→0 in the middle of always_comb wakes | 4.3, 4.7, 9.4.2 (checked) | Exists |
| Scheduling | `sched/zero_delay_forever` | `forever #0` stops at the limit without advancing time, with a diagnostic | 12.7.6, 9.2.3 (checked; the limit is a rule of SCHEDULER_SPEC 16.2) | Exists (exit code and diagnostic checked in P1) |
| Scheduling | `sched/empty_forever` | An empty `forever` stops at the limit, with a diagnostic | 12.7.6, 9.2.3 (checked; the limit is a rule of SCHEDULER_SPEC 16.2) | Exists (exit code and diagnostic checked in P1) |
| 4-state | `values/cond_truth` | Conversion of a condition to true or false (with no 1 and some X or Z it is unknown, and `if` takes unknown as false) | 12.4, 11.4.5, 11.4.7 (checked; how truth is decided is the interpretation of VALUE_SEMANTICS 3.5) | Exists |
| 4-state | `values/known_inputs_x` | Division by 0 and out-of-range reads make X even with known inputs | 11.4.3, 7.4.5 (checked) | Exists |
| 4-state | `values/and_or_truth` | 4-state truth tables of the bitwise operators | 11.4.8 (checked) | Exists |
| 4-state | `values/cond_op_ambiguous` | How bits are combined when the condition is unknown (a bit z on both sides is x) | 11.4.11 (checked) | Exists |
| 4-state | `values/casez_expr_dontcare` | `casez` and `casex` also ignore z and x on the expression's side | 12.5.1 (checked) | Exists |
| 4-state | `values/edge_table` | The decision of posedge and negedge (between x and z is not an edge) | 9.4.2 (checked) | Exists |
| case | `values/unique_case_violation` | When a violation of unique case is reported | 12.5.3, 12.5.3.1, 12.4.2.1 (checked) | Exists (the report on standard error checked in P1) |
| Process control | `proc/fork_join_any`, `proc/disable_fork` | The three kinds of fork, and disable fork | 9.3.2, 9.6.3 (checked) | Exists |
| Clocking blocks | `cb/input_sample_1step` | Sampling of inputs with `#1step` | 14.4, 14.10, 14.13 (checked) | Exists and passes in the VM |
| Syntax | `syntax/missing_semicolon` | A syntax error is reported at the intended position | 6.8 | Exists |
| Contexts | `context_sequential` | Designs A, B and A run one after another in one process give the output, the end reason (which gives the exit code) and the PerfCount of each run alone | — (RUNTIME_ABI.md 9.1, 9.3) | Exists; a P1 condition (approved 2026-10-20) |
| Contexts | `context_parallel` | 2 to 8 Contexts run at the same time on separate threads, their designs compiled before, give the results of each run alone, with no report of ThreadSanitizer | — (RUNTIME_ABI.md 9.1, 9.3) | Exists; a P1 condition (approved 2026-10-20) |
| Contexts | `context_churn` | Making, running and destroying a Context 100 times leaks nothing under AddressSanitizer | — (RUNTIME_ABI.md 9.3) | Exists; a P1 condition (approved 2026-10-20) |
| Contexts | the unit tests, shuffled | The unit tests run in one process in shuffled orders, three times over, every night | — (RUNTIME_ABI.md 9.3) | Exists (the nightly Linux release build); a P1 condition (approved 2026-10-20) |
| Contexts | `front_parallel` | front and 2 to 8 Contexts run at the same time on separate threads give the results of each run alone, with no report of ThreadSanitizer | — (RUNTIME_ABI.md 9.7) | Exists; runs in the manual ThreadSanitizer jobs of CI and Nightly, with no report since slang's colour flags became atomic (#32); not a P1 condition (approved 2026-10-20) |
| Contexts | `context_resume_thread` | An import task suspended and resumed on another thread sees the right "current Context" | — (RUNTIME_ABI.md 9.6) | Exists (P5.2, 2026-12-04): `tests/context/dpi_resume_thread.cpp` resumes a C import that waits in a timed export on a second OS thread, with two host Contexts; built on the fiber targets of RUNTIME_ABI 9.6 |

The clauses marked "checked" were checked in the standard while writing VALUE_SEMANTICS.md or the tests.

## How the P1 passing conditions are measured (approved 2026-10-16)

The design specification sets the P1 passing conditions as "as many as Icarus or more on sv-tests' simulation tags", "90% or more of our own RTL tests pass" and "no differences in the cross-check with `valsem`". The list of required tests (the section above) is also part of the passing conditions. This section sets the populations of the first three and how they are judged.

### Optional-extension classification

**Approved 2026-11-01:** [P1_SCOPE](P1_SCOPE.md#optional-icarus-wire-real-extension-approved-2026-11-01)
excludes confirmed dependencies on Icarus `wire real` from mandatory P1
functionality. This qualifies the fixed probe list below.
Standard real variables/arithmetic, legal single continuous assignments to
real variables and `nettype real` retain their existing treatment; this
amendment does not newly require user-defined real net types.

The finite inventory keeps `gaps` as raw passing-reference differences and
per-engine results unchanged. P1 decisions use `p1_required_gaps`,
`p1_out_of_scope` (case, source hash and reason), `p1_scope` (total, evaluated,
out-of-scope) and `independent_failures`. `--require-parity` fails for an
in-scope passing-reference gap or an independent kirimasim failure, even if
the latter occurs in an excluded case. Icarus failures are recorded separately
and are not automatically kirimasim defects. A mismatch in optional-extension
output remains a mismatch, not an invented PASS or a standard coverage gap.

For the combined compile/run driver, the optional case's exit 2 is accepted as
an ordinary unsupported outcome only after a compile-only `--dump-sir` check
also rejects it with an ordinary positioned error. Crashes, time/output limits,
internal errors and runtime failures are not covered by the exception. The fixed
probe list below names the one allowance for a time limit.
Only the reviewed `real_net` source hash is excluded; changed/mixed sources
remain evaluated until their dependency is checked. Standard real tests stay
intact, including implicit real input ports whose names contain `real_net`
but whose sources do not declare this extension.

The fixed 1,466-entry own-suite list is unchanged: its pinned sources have no
explicit `wire real` declaration. Other frozen populations change only for
specifically confirmed cases, with names/reasons and evaluated/excluded totals
reported separately; do not remove all unsupported cases from a denominator.
Historical measurement files keep their original outcomes and populations.

### Fixed probe list (approved 2026-11-07)

- **List:** `tests/gates/p1_probes.txt`, 188 lines of a name and the SHA-256 of its source. Changing it is done by a commit a person approves, like the population list.
- **Pass:** `tools/icarus_feature_probe.py --extended --gate tests/gates/p1_probes.txt --require-parity`, against Icarus 13.0. `--gate` fails when the selected probes or their sources differ from the list.
- **Allowance:** `dense_udp_coverage` by source hash, only when its run and `kirimasim parse` alone both reach the time limit ([P1_SCOPE](P1_SCOPE.md#closed-exit-list-approved-2026-11-07)). It then counts as out of scope, beside `real_net`.
- **Check without Icarus:** a tool test compares the list with the probes in the tool, on every CI run.

### As many as Icarus or more on sv-tests

- **Population:** the handwritten tests under `tests/` of the fixed sv-tests commit (the table of "Simulators compared against") whose `:type:` contains `simulation`. Counted on 2026-10-16: 344 (of which 53 expected to fail, 40 with a UVM tag; the UVM count corrected on 2026-10-18 by counting again at the pinned commit 15490e9: 37 tagged `uvm` and 3 `uvm-random`, the same 40 that include `uvm_pkg`).
- **Left out:** tests that `generators/` makes from external repositories that are submodules (core RTL, UVM examples, ivtest of the Icarus repository and so on). They need fetching external repositories, and ivtest is part of the Icarus repository, so leaving it out keeps the line with the clean-room rule (do not read Icarus's source) clear. sv-tests' published results include them, so the counts do not match those results.
- **Judgment:** the same rules as sv-tests' `tools/runner` (checked at the fixed commit on 2026-10-16). An exit code of 126 or more fails (a crash). A test with `:should_fail_because:` passes when the exit code is not 0; one without it passes when it is 0. A `simulation` test further needs no false `:assert:` line in standard output and standard error together. The time limit is `:timeout:` seconds (default 30); exceeding it fails.
- **Condition added for kirimasim only:** a test expected to fail that kirimasim fails with an unsupported construct (an `unsupported` diagnostic) does not count as passed, since it cannot be said to fail for the intended reason.
- **Invocation:** kirimasim is `kirimasim [+incdir+<dir>]... [+define+<name>]... [--top=<name>] <file>...`. Icarus is run after `iverilog -g2012 -o <output> ...`, as sv-tests' Icarus runner does. kirimasim also gets `+define+UVM_NO_DPI`, as sv-tests' Verilator runner gives that macro: the UVM library defines it for use without its C functions, and sv-tests names no C file that defines them (added 2026-12-28 under the maintainer's standing approval; `tools/svtests.py`).
- **Icarus executable:** the one built with `tools/build_icarus.sh` from the development commit in the table of "Simulators compared against" (the source is only fetched and built, not read). The autoconf, bison, flex and gperf used for the build were checked to suffice as installed on the local macOS (2026-10-16). CI builds it by the same procedure and caches the result.
- **Pass:** over the whole population, kirimasim's passes are at least Icarus's on each OS that CI runs on, Linux (`ubuntu-24.04`) and macOS (`macos-26`), each against an Icarus built there by the same procedure (amended 2026-10-21, approved; a person's decision). The two can differ, as some tests depend on the C library: for example `$ungetc` on a file opened for writing (SYSTEM_TASKS.md 6.3). Counts per chapter (the first number of `:tags:`) are also tabled and reported, but not used to pass or fail.
- The tool is `tools/svtests.py` (it selects the population, runs both and makes the table).

### 90% of our own tests

- **Population:** the `simulation` tests at the fixed commit of the test suite repository (kirimasim-tests) selected by the original later-phase and out-of-scope exclusions below. "RTL tests" is read as tests written only with features within P1 of the design specification (the direction approved 2026-10-15).
- **Original later-phase exclusions:** `tools/p1_population.py` searches the source, with comments and strings removed, for these words, and leaves out of the population any test with one of them: classes (`class`), constrained random (`rand`, `randc`, `randomize`, `constraint`), coverage (`covergroup`, `coverpoint`), concurrent assertions (`property`, `sequence`, `expect`), clocking blocks and cycle delays (`clocking`, `##`), `program`, `mailbox`, `semaphore`, the `process` class, dynamic data (`[$]`, `[]`, `new[`, index types of associative arrays), DPI-C export, `checker`, `let`.
- **Features outside the design's scope (added 2026-10-19, approved):** a test is left out too when it uses a feature that the design specification leaves out of its scope for now: SDF annotation (`$sdf_annotate`), `randsequence`, or a specify block with a module path (`=>`, `*>`), a timing check (`$setup`, `$hold` and the others of 31) or a pulse-style or `showcancelled` declaration. A specify block with only specparams stays in (SIR_SPEC.md 6), and so do configs in the sources (CLI.md 2.1). For the frozen population this remains a historical selection rule. The [approved scalar specify subset](../notes/specify-execution.md) now executes and is covered by native timing/context tests; this frozen exclusion is not a P1 scope exception or a reason to defer required specify functionality. Population reselection/expected-list changes need their own reviewed migration. The list kept now was made before this rule: at `c983cf7` the rule leaves out one more test, `ch18/test_randsequence`, which stops at an unsupported construct. The rule takes effect when the list next moves, together with the counts below.
- As of 2026-10-16 (kirimasim-tests at `823ef30`; `c983cf7` after the history was rewritten), 1466 of 1853 tests are in the population. The expected values come from `179c55d` (approved 2026-10-22): there `ch20/test_atan2_corner_cases` stopped printing a difference whose sign the C library decides (20.8.2), and `ch10/test_assignment_forms` was renamed `test_assignment_kinds`. Since 2026-10-28 they come from `41085fe` (approved): there six string tests accept either reading of a leading minus in `atoi` (6.16.9; VALUE_SEMANTICS.md 7.6), and four tests changed only in their `:lrm:` lines.
- For both P1 runs, check out only `tests/ch20/test_system_isunbounded.sv` and its `.expected` file from kirimasim-tests `750f6ef49f85014d6e10b37d82ed89131e96b6cc` over the fixed checkout. The literal argument to `$isunbounded` was invalid. Keep all 1,466 names, the other fixtures, the parse requirement and the passing threshold unchanged.
- **Fixed:** the list of the population (the sequence of test names) and the test suite commit it came from are kept in `tests/gates/p1_population.txt`. Changing the list is done by a PR that changes this section, and a person approves it. When the expected values of tests are corrected, the list stays as it is; the commit then moves to the correction, which is also a PR that changes this section, and a person approves it.
- **Judgment:** the same as "What is judged now" above (`:expected_stdout:`, `:expected_exit:`, `:expected_stderr:`, `:expected_stderr_regex:`). Tests skipped as unsupported count as failed.
- **Pass:** 90% or more of the population (1320 or more of 1466).

### Cross-check with `valsem`

- **Every CI run:** the fuzzer comparing `valsem` with the kernel's word operations (`W4Ops.*`), the example tests of `valsem` (`Valsem.*`), and the cross-check with the scheduler's reference model (`Scheduler.*`) pass with fixed seeds.
- **Nightly:** the same fuzzer and cross-check with the reference model run with seeds made from the date, 100 times as many iterations.
- **Pass:** no difference at all in 7 consecutive nightly runs before the judgment at the end of P1. When a difference appears, its seed is recorded, it is fixed, and the count starts again.

### When it is measured

- At the judgment at the end of P1 (M8), the three are measured and put together in a report. In intermediate stages too, a nightly job makes the same tables to watch progress.

## How to run

```sh
ctest --preset dev -L Suite      # the test suite only
```

Each `.sv` is one CTest test (`suite/<category>/<name>`). `tools/run_suite_test.py` judges.

## Not confirmed, to be decided later

- When to split the test suite into a separate repository.
- How to provide Verilator's development version in CI (decided before the P5 passing condition "as many as Verilator or more").
- The format of expected values for waveform summaries and sequences of observed events (added in P1; once added, they fall under the rules protecting expected values).

### P12 M1 coverage matrix

Generate statement and decision tests across containers, instance arrays,
parameter overrides, both state modes and sequence endings (normal return,
wait and resume, disable, break and finish). Derive counts from fixed
stimulus. Include zero counts, multiple statements per line, macros,
includes, implicit alternatives, unknown conditions and interrupted runs.
Check source and saved designs, overlap of selected roots, disabled-mode
byte and PerfCount identity, input rejection and compatible and incompatible
merges. Mutants remove, duplicate, misdirect or move a hit past a wait.

### P12 M2 tier comparisons

For the same instrumented design, settings, stimulus and seed, compare
output and coverage files across the ordinary VM, islands, generated code
and fused regions on the M1 matrix, the fixed 25, Ibex/CoreMark and the
CVA6 synthesis view. State the applicable state modes. Record generated
calls, executed fused members and fallbacks. A fallback-only run does
not verify a generated path. Test double counting during checking,
missing, duplicate, reordered and misdirected hits, incompatible services,
stale caches, waits and interrupted runs. Measure time and peak RSS under
PERFORMANCE 5.

For these comparisons hold the island setting fixed. Run the VM, native
and tier check with islands both enabled and disabled. Within each
setting require identical design output and byte-identical coverage
files. Check actual visits against the VM for that setting. An explicit
request for native execution that falls back to the VM verifies only
the fallback.

Also compare the two schedules. Check design output and point identities.
Report differences in counts, including points visited only on one
schedule. Attribute differences to actual evaluations with an independent
control, such as process entry counts with probes off. An unexplained
difference fails the comparison. Never suppress a visit or add one to
make two schedules agree. Include a reconverging combinational path that
can visit a branch during settlement.

### P12 M3 toggle matrix

Check all 16 ordered bit pairs, both state modes, widths 1, 63, 64, 65
and 129, both packed directions, ports, internal signals, resolved nets,
views, storage sharing, unmeasured declarations and scope selection.
Check zero counts, glitches, NBAs, first and interrupted slots, final
procedures and saturation. Compare source and saved SIR and all M2
tiers under each fixed schedule. Reject malformed bindings. Check stale
caches, separate Contexts and unchanged disabled-mode bytes and counts.
Include mutants that bridge an unknown, count a glitch, exchange the
directions, omit a bit or count tier checking twice.

### P12 M4 expression matrix

Generate the matrix of operators and shapes, term values 0, 1, x and z,
widths 1, 2, 63, 64, 65 and 129, two-state, real and handle terms,
short-circuit evaluation with and without side effects, the containers
and exclusions of ASSERTION_COVERAGE_SPEC "Expression points", constants
and instances. Derive expected counts from a model in the generator and
cross-check the model with `valsem`. Compare source and saved SIR, every
tier of "P12 M2 tier comparisons" under each fixed schedule, a fused
region and `--sim-threads=2`, in both state modes. Include merging,
saturation and mutants that exchange decided and masked arms, report
skipped as false, run a skipped side effect or count tier checking
twice.

### P12 M5 FSM matrix

Generate the coding styles that ASSERTION_COVERAGE_SPEC "FSM points"
recognizes, one shape for each reason it refuses, and variables that are
not candidates. Cover widths 1, 2, 32 and 65, two- and four-state types,
states named by enumerations and parameters, values that are not states,
x and z, two edges in one time slot, the first sample, interrupted
slots, saturation, containers, instances and scope selection. Derive
expected counts from the end-of-slot sequences the generator drives and
cross-check its model with `valsem`. Compare source and saved SIR, every
tier of "P12 M2 tier comparisons" under each fixed schedule, a register
beside a fused region and `--sim-threads=2`, in both state modes, and
compare the two schedules. Include merging and mutants that count a
self-arc, drop the first sample, bridge an unknown sample, misroute a
named arc to `arc@other`, recognize a refused shape or count tier
checking twice.

### P12 K1 source names

Generate runs over relative and absolute arguments, `-f`, `-I` and
includes found next to the including file, macro expansions, `` `line ``
directives and symbolic links. Run them from the root, from a
subdirectory and from a directory outside the sources, with no root, the
sources' root, an ancestor and an unrelated directory. Check every row
kind against the table, and that no name is absolute or has a `.` or
`..` component. On every tier, from source and saved SIR, compare the
design digest and all coverage bytes outside `sources` with a run without
the option. Check the version line and `args` against the command line and
`files.coverage_sha256` against each file's bytes. Check
merges of equal tables, different tables and a file without a table, in
both orders, and input errors of the option. Include mutants that write
the design's name unchanged, shift the table by one, put names in the
digest, or keep a table that differs.

### P16 M1 history clock conditions

Filter a driven edge sequence by its conditions and compute history
from the samples at qualifying times. Vary polarity, inferred and
explicit procedural clocks, properties, depth, X and Z conditions,
several edges at one time, skipped calls, distinct and absent gates and
instances. Compare source and saved SIR on each tier. Distinguish the
live value of a condition from the value sampled for history.

### P16 M2 matrices

Three generators (approved 2026-12-19). Run every cell in the VM, with
`--tier=native` and from saved SIR, and compare each output with the
oracle's.

- **`gen_let_matrix.py`:** the place of the declaration, the use, the kind
  of arguments and the body. The oracle is the same module with the
  expression in place: in parentheses, with a cast for each typed formal,
  with the names of the declaration's scope and the clock of the use.
- **`gen_event_value_matrix.py`:** the place of the event variable, the
  operation of SCHEDULER_SPEC 9.4, the waiter and null. The oracle is a
  model of references and waiters.
- **`gen_wait_order_matrix.py`:** lists of 1 to 4 events, with repeats and
  merged variables; every order of triggers up to length 5, in one time
  slot and in several; the first event triggered before the statement;
  `else`; and `disable` during the wait. The oracle is a model of 15.5.4.

### P16 M7 matrix

`gen_randsequence_matrix.py` (approved 2026-12-19) covers the items of a
rule, the weights, arguments and return values, recursion, the containers
of the statement, `shuffle` on each kind of array and size, and the values
that are not allowed. Run every cell in the VM, with `--tier=native` and
from saved SIR. The oracle is a model of 18.17 and 7.12.2 that has its own
generator of SYSTEM_TASKS 13 and gives the exact output for a seed. Count
the orders of `rand join` over many seeds against the probabilities that
SYSTEM_TASKS 13.3 gives for biases of 0.0, 0.5 and 1.0.

### P17 M1 matrix

`gen_array_map_index_matrix.py` (approved 2026-12-20) covers the array
methods of 7.12: `map`, the reductions, `min`, `max`, the eight locators,
`sort` and `rsort`, each with and without `index`. Its other axes are the
container with its range or key type, also empty; the element type; the
place of the call; the use of the result; clauses that write an element, the
size or the whole array; and the illegal neighbours. It covers pairs of
axes, not every combination. Run every cell in the VM, with `--tier=native`
and from saved SIR. The oracle is a model of 7.12 and VALUE_SEMANTICS 7.9.

### P17 M2 matrix

`gen_array_concat_matrix.py` (approved 2026-12-20) covers the unpacked array
concatenation of 10.10 and the copy of a queue or dynamic array into a
fixed-size array (7.6). Its axes are the target; the kind of item and its
position; the element type; the place; sizes that are equal, too small, too
large and zero, known at compile time or only at run time; the target among
the items, and items that write to an earlier one; and the illegal neighbours
of 10.10 to 10.10.3. It covers pairs of axes, not every combination. Run
every cell in the VM, with `--tier=native` and from saved SIR. The oracle is a
model of 10.10, 7.6 and VALUE_SEMANTICS 3.13.

### P17 M3 matrix

`gen_pattern_target_matrix.py` (approved 2026-12-20) covers assignment patterns
as targets (10.9, A.8.5). Its axes are the kind of element in the pattern and
its type, with widths around 32, 64 and 128 bits; the type of the pattern, with
and without a type in front; the source; the place; targets among the sources,
one variable twice, selects with side effects and invalid indices; and the
illegal neighbours, with elements that are not of a bit-stream type. It covers
pairs of axes, not every combination. Run every cell in the VM, with
`--tier=native` and from saved SIR. The oracle is a model of 10.9 and
VALUE_SEMANTICS 3.13.

### P17 M4 matrix

`gen_bitstream_cast_matrix.py` (approved 2026-12-20) covers the casts between
bit-stream types of 6.24.3. Its axes are the type of the source and of the
target, with widths around 8, 32, 64 and 128 bits, 2-state and 4-state; the
place; values with X and Z, and dynamic parts that are empty, of one element
and of more than 64; sizes that do not fit, at run time in each place and at
compile time; `$bits` of the same values; and the illegal neighbours:
associative arrays and classes as targets, and classes with local members as
sources. It covers pairs of axes, not every combination. Run every cell in the
VM, with `--tier=native` and from saved SIR. The oracle is a model of 6.24.3
and VALUE_SEMANTICS 7.4.

### P17 M5 matrix

`gen_whole_value_matrix.py` (approved 2026-12-20) covers whole arrays,
structures and containers as values (7.4.6, 7.6, 11.4.11, 25.9). Its axes are
the type; the place that holds the value: variables, class properties, members
of virtual interfaces, parameters, and elements of arrays of every kind; and
the operation: copies in both directions, comparison, `?:`, initial values,
arguments, nonblocking assignments and `%p`. It adds X and Z in comparisons
and conditions; arrays of bytes as text, with texts and literals that are
shorter, equal and longer, ascending and descending, and with zero bytes; how
often the operands are evaluated; the illegal neighbours; and the neighbours
that are refused, with their positions. It covers pairs of axes, not every
combination. Run every cell in the VM, with `--tier=native` and from saved
SIR. The oracle is a model of the types, not the same program with a plain
variable.

### Clocking block events (P16 M1)

Cross all four event forms with 0, 1, X and Z, a condition changed
before or after the clock, blocking and nonblocking writes, whole and
selected clocks, input skews and cycle-counted outputs. Check VM,
native, tier checks and saved SIR against an independent event trace.
Reject malformed condition bindings and preserve unguarded SIR.

### Captured clockvar indices (P16 M1, 14.15)

Exercise bit and indexed part selects in event-controlled nonblocking
assignments. Change the index after issue, then change the newly selected
bits before changing the original ones. Include two pending controls,
an issuer that returns, a skipped or repeated control, live guards,
unknown and wide indices, malformed SIR and source-free replay.
