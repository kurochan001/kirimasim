# Contributing to kirimasim

[日本語](CONTRIBUTING.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Thank you for your interest. Release 0.6.0 completed P6:
switch-level modeling, module paths, timing checks and SDF annotation.
Release 0.6.1 added `kirimasim lib-create`, which makes a DPI-C library of a
design for SystemVerilog hosts. Release 0.6.2 introduced binary archives.
Release 0.7.0 completed P7. See the [exit record](docs/notes/p7-exit.md).
[Current status and roadmap](README.md)

Maintainers implementing an agreed change can use the
[Development Guide](docs/DEVELOPMENT.md) for a worked example and validation
workflow. The [Documentation Guide](docs/README.md) maps the related contracts.

## What we accept for now

For now, kirimasim accepts **specification proposals and issues only**.
Pull requests are turned off for this repository, so none can be opened;
collaborators push to `main`. When the project starts accepting more, this
file and the README will say so.

We accept:

- **Specification proposals**: changes or additions to the documents under
  `docs/spec/`, through the "Specification proposal" issue form.
- **Bug reports**, through the "Bug report" issue form.
- **Reports of wrong expected values** in tests, through the "Expected value
  change" issue form.
- **Feature requests**: a feature or a SystemVerilog construct to support,
  through the "Feature request" issue form.
- **Discussion** in GitHub Discussions: questions in the Q&A category, and
  ideas that are not yet a concrete proposal in the Ideas category.

We do not accept:

- **Pull requests**: they are turned off for this repository.

In issues and discussions, do not paste text, figures, or example code from
the IEEE 1800 standard or code written by others, and do not include
confidential information from your employer. Cite section numbers, describe
things in your own words, and write your own minimal examples.

Do not include commercial simulator outputs or diagnostics in issues,
comments or discussions. This covers logs, screenshots, waveforms,
attachments, external links, anonymized excerpts and summaries, including
third-party results. Do not run commercial simulators for a report or ask
others to do so. Use clause references and original examples; any execution
evidence must follow the [FAQ posting policy](docs/FAQ.md#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue).
All four issue forms show this policy and require confirmation before submission.

### When a specification proposal is accepted

kirimasim is implemented from its specifications. When a proposal is
accepted, a maintainer first updates the specification under `docs/spec/`,
and the implementation then follows the updated specification. The
proposal issue is linked from those changes.

The rest of this file describes the rules that collaborators follow when
they change the repository.

## Use of AI tools

AI tools are welcome, and most of kirimasim's code is AI-generated. If an AI
tool helped with a commit, say so with an `Assisted-by` trailer:

```text
Assisted-by: <tool>:<model and version>
```

Do not use `Co-authored-by` for AI tools. You remain responsible for every
line you submit: review it, test it, and be ready to explain it. See
[docs/spec/AI_POLICY.md](docs/spec/AI_POLICY.md).

## Changing expected results

An existing expected result is part of the test’s contract; the [expectation-migration
definition](docs/GLOSSARY.md#expectation-migration) explains why correcting it needs
independent evidence and review.

Test expectations are the project's definition of correct behavior, so
they are protected:

- A change that modifies, removes, or relaxes an **existing** expectation
  (`tests/perf_counts/expected.json` entries, lines of `tests/**/expected*`,
  `tests/**/*.expected`, `tests/**/*.stderr`, `tests/**/*.choice`,
  `tests/**/*.warnings`, `tests/**/*.stdout` and `tests/**/*.accepted`
  files and of the gate lists `tests/gates/*.txt`, `:expected_stdout:`
  lines, or the body of an existing test-suite file under `tests/suite/`)
  must be its **own commit**, separate from implementation changes under
  `src/`. The same applies to deleting or renaming an existing test file,
  and to adding a test to `tests/suite/skips.txt`, the list of tests
  allowed to be skipped. Explain the reason and cite the IEEE 1800
  section number in the commit message: CI checks each commit pushed to
  `main` on its own.
- Unit tests (`tests/unit/`) may be edited together with the code they
  call, for example when a function is renamed. CI lists every changed or
  removed `EXPECT_*`/`ASSERT_*` line as a warning, and reviewers check that
  no assertion was weakened.
- Adding new tests and their expectations in the same commit as the
  implementation is fine. Reviewers check where the expectation comes from.
- CI enforces this with `tools/check_expected_change.py`.

## Rules for the code

- C++23 for kirimasim itself, without C++26 features; the kernel's public
  headers (`src/kernel/include/`) must compile as C++20.
- In `src/kernel/` and `src/vm/`, do not use `std::shared_ptr`,
  `dynamic_cast`, `std::function`, `getenv`, or `typeid`. In all of `src/`,
  `std::unordered_map` and `std::unordered_set` need a
  `// kirimasim: unordered-ok <reason>` comment on the same line or the line
  above, and their iteration order must never affect results (the SIR that
  front makes included). `tools/check_banned.py` checks this.
- No global state: state belongs to the Context (`kernel::Context`). In
  `src/`, a variable of static or thread storage duration is `constexpr` or
  `constinit const`; there are no singletons. The rules and their few
  exceptions are in [RUNTIME_ABI.md 9](docs/spec/RUNTIME_ABI.md).
  clang-tidy (with `--experimental-custom-checks`) and
  `tools/check_global_state.py` check them; a new exception needs a human's
  approval and a line in `tools/global_state_allowlist.txt`.
- Outside `src/driver/`, code does not read environment variables, the
  locale, the time of day or random seeds from outside, does not end the
  process, and does not write to the process's standard output or standard
  error; no code calls `abort`, `std::terminate` or `assert`.
  `tools/check_banned.py` checks this.
- Libraries depend on each other only in the directions listed in
  [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- Do not copy text, figures, or example code from the IEEE 1800 standard.
  Cite section numbers and describe behavior in your own words.
- Do not read, copy or port the source code of other simulators (for
  example, Icarus Verilog or Verilator), or any other source code under the
  GPL or LGPL, and do not give such code to an AI tool to read. Learn the
  behavior of tools from the standard and from their output only.
- Take only ideas from elsewhere, and only from papers, official
  documentation, the discussion in issues, and design notes written by
  people that contain no code; code quoted in any of these is not taken.
  When you use such an idea, write where it came from: the section of
  `docs/spec/` that uses it names the source, and a longer note goes in
  `docs/notes/` (in English and Japanese).
- The one exception to the two items above is the source research for P15
  in [AI_POLICY.md, "Clean room"](docs/spec/AI_POLICY.md#clean-room): within
  a scope that the maintainer approves and records, a research session may
  read the source of Xezim, and it hands over only a design note. The code is
  written in another session, from the specification that a person approves
  from that note.
- Tests too: do not copy reproducing code from other projects' issues, or
  their test suites. Write the test anew from what the bug is.
- Format with `clang-format` (the repository's `.clang-format`).
- Each file of code (C++, CMake, Python, shell and the workflows) starts
  with two comment lines, after a `#!` line if it has one:
  `Copyright (c) <year> The kirimasim Authors`, with the year the file is
  made in, and `SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception`.
  `tools/check_spdx.py` checks this, and `--add` writes them. Test data
  (`.sv`, expected outputs) has none: a line more at the top would move
  the positions that expected diagnostics name. The README's License
  section covers every file.

## Building and testing

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev                 # unit tests, test suite, PerfCount
ctest --preset dev -L PerfCount    # event-count regression check only
python3 tools/check_banned.py
python3 tools/check_global_state.py
```

For release builds, also run `python3 tools/check_release_flags.py` after
`cmake --preset release`. The `asan` and `ubsan` presets run the same tests
with sanitizers; `asan` builds slang without mimalloc, whose allocator the
address sanitizer cannot see into. The `tsan` preset builds and runs only
the tests of state and Contexts (`tests/context/`, RUNTIME_ABI.md 9.8)
under the thread sanitizer, also without mimalloc. The `dev`, `asan`,
`ubsan` and `tsan` presets also turn on the range checks of the C++
standard library (`_GLIBCXX_ASSERTIONS` for libstdc++, the extensive
hardening mode for libc++), for slang too: an index out of range stops the
run at once. The `release` preset does not.

The `fuzz` preset builds `kirimasim_fuzz_compile` (`tests/fuzz/`), a
libFuzzer target that compiles each input as a SystemVerilog file and runs
the design under small limits, with the address and undefined-behaviour
sanitizers. It needs a clang with libFuzzer, from Homebrew's or
apt.llvm.org's LLVM; Apple's clang has none. slang is built there without
its assertions, as in a release: a failed assertion of slang is reported
to slang, not fuzzed past.

```sh
CC=/opt/homebrew/opt/llvm/bin/clang CXX=/opt/homebrew/opt/llvm/bin/clang++ cmake --preset fuzz
cmake --build --preset fuzz
ctest --preset fuzz                # each test of tests/suite/ once
build/fuzz/tests/fuzz/kirimasim_fuzz_compile -max_total_time=600 <corpus dir>...
```

The nightly run fuzzes for 30 minutes, seeded with tests/suite/ and
sv-tests, and keeps what it finds as an artifact.

kirimasim's own code builds with `-Wall -Wextra -Wpedantic`. Configure with
`-DKIRIMASIM_WERROR=ON` to make the warnings errors, as `tools/local_ci.py`
and CI's clang builds do.

To run the checks that CI runs (all four presets, the release flag check,
the banned-feature, SPDX, suite-file and global-state checks, clang-format,
clang-tidy, the check that each commit not pushed yet keeps existing
expectations, and the README counts) in one go:

```sh
python3 tools/local_ci.py
```

Run `tools/local_ci.py` on macOS at the commit you push to `main`.
GitHub checks policy and the commit range in one Ubuntu 24.04 job per
push or pull request. It runs the dev suite with Clang 23 unless only
the documentation paths listed in `ci.yml` change. Before a release,
run the full CI workflow manually on the release candidate. This also
checks macOS and the oldest supported compilers. Select `cxx26_only`
only for a separate check of the four proposed minimum compilers for C++26.

Nightly runs the Linux benchmarks and P1 checks each night. For other
checks, start Nightly manually and choose `sanitizers`, `compilers`
(including C++26), `fuzz` (including macOS sv-tests) or `mutations`.
The seven-day mutation coverage check runs only in `mutations`.

The counts in the READMEs (this repository's tests, sv-tests and the own
suite's P1 population) come from `docs/counts.json`, which
`tools/readme_counts.py` writes current repository test counts into each README
and full dated measurements into both language versions of
[VALIDATION_COUNTS](docs/VALIDATION_COUNTS.md). After adding
or removing tests, run the dev tests with `--output-junit` and then
`python3 tools/readme_counts.py update --build build/dev --junit <file>`;
after measuring sv-tests or the population, give `--svtests` or
`--population` too. sv-tests is counted on each OS that CI runs on, so
`--svtests` takes `--os linux` or `--os macos`, the OS it was measured on.
CI fails when the counts are out of date, and so does the nightly run when
its own measurements differ.

## Changelog

[CHANGELOG.md](CHANGELOG.md) is for people who use kirimasim. It lists what
changed as they see it; the commit history has the details.

- Record, in the Keep a Changelog sections: **Added** (constructs, system
  tasks and options that now work), **Changed** (the same input now gives
  different output, exit code or messages, including changes to a rule of
  the specifications, to the ABI version, and visible changes in speed or
  memory), **Fixed** (results that were wrong), **Removed** and
  **Deprecated**, and **Security** (fixes of reports made through
  SECURITY.md).
- Do not record new tests, CI, internal restructuring, changes to
  documents alone, or changes to PerfCount counts.
- One line per entry, in the user's words, citing the section of the
  specification it rests on, for example `(VALUE_SEMANTICS.md 3.2)`. Keep the full English/Japanese entries synchronized in
  [CHANGELOG.md](CHANGELOG.md) and [CHANGELOG.ja.md](CHANGELOG.ja.md).
- Add the entry under `[Unreleased]` in the same commit as the change.
  Reviewers check it; no tool enforces it, because most changes under
  `src/` are internal.
- The first release, 0.1.0, was made at the end of phase P1, on
  2026-11-15. For each release, `[Unreleased]` becomes `[<version>] - <date>`,
  a new empty `[Unreleased]` goes above it, and the comparison links at
  the end of the file are updated. While the version is 0.x, a new minor version may
  break compatibility, as Semantic Versioning allows.

## Commits

Pull requests are turned off: collaborators push to `main`, and CI checks
every pushed commit. Keep one purpose per commit and write commit messages
in English with a summary line of 72 characters or less.

By participating you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## AI assistance and verification evidence

Follow the [AI policy](AI_POLICY.md). Record AI assistance with `Assisted-by: <tool>:<model and version>`. Do not credit AI as a co-author. Separate changes to existing test expectations from implementation.

### Use of commercial simulators and other commercial EDA tools

Commercial software licenses may restrict reverse engineering, use of a product to develop competing products, and publication of comparisons and evaluation results.

To avoid license violations, keep development independent and make verification reproducible, this project prohibits the following activities regardless of the license terms of any individual product.

- Running commercial simulators or other commercial electronic design automation (EDA) tools for the purpose of development, investigation, comparison, or verification within this project
- Comparing behavior, performance or results with those of these products
- Reverse engineering these products or investigating how they work internally
- Asking a third party to perform any of the above activities
- Using or posting output or diagnostics from these products

This prohibition also covers third-party results, anonymized excerpts and summaries. Sharing this material through file attachments or external links is also prohibited.

Base implementation and verification on published standards and specifications, minimal examples you create to reproduce the behavior, analytical solutions, independent reference models and [open-source tools approved by the project](docs/OPEN_SOURCE_TOOLS.md).

When reporting a problem, cite the relevant clause or specification section and provide your own minimal example.
