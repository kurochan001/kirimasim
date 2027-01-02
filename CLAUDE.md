# CLAUDE.md: rules for Claude Code working on kirimasim

[日本語](CLAUDE.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](docs/notes/phase-renumbering.md)).

## Purpose of the project

kirimasim is an open-source SystemVerilog simulator. It takes 4 states (0, 1, X, Z) as the default and, while keeping scheduling exactly as IEEE 1800-2023 says (every region of the time slot and the reference algorithm), aims at practical speed. The front end uses slang at a pinned version, upstream's or upstream's with the bug-fix patches that wait for upstream ("Patches to slang" below); through the intermediate representation SIR, an interpreter (tier 1) and C++ generation (tier 2) run sharing one execution kernel. P1 (the first execution tier) was judged complete on 2026-11-15 at `241e6aaf`: `front` lowers a broad subset of SystemVerilog to SIR, the kernel holds a scheduler with every region, and tier 1 runs designs by interpreting SIR directly. P2 fixed SIR v1 and the runtime boundary. P3 completed tier 2 C++ generation for eligible RTL in 0.3.0. P4, complete in 0.4.0, lets generated code and the VM call each other across waits and evaluates eligible static islands fused. P5, complete in 0.5.0, adds the testbench features: UVM, DPI-C, constrained randomization, concurrent assertions, functional coverage and the VPI that cocotb uses. P6, complete in 0.6.0, adds switch-level modeling, module paths, timing checks and SDF annotation; its parallel execution part moved to P7. Its embedding plan, complete in 0.6.1, adds `lib-create`, which makes a DPI-C library of a design for SystemVerilog hosts. The README gives the status.

## Rules of library dependencies

Dependencies go only in the directions of the table below. Do not add to `target_link_libraries` a dependency not in the table.

| Library | Content | May depend on | State |
| --- | --- | --- | --- |
| `front` | Calling slang, and lowering to SIR | slang, `sir` | Lowers the constructs of the P1 range to SIR, and reports the others as unsupported |
| `sir` | SIR's definition, verifier, text form | Nothing | Definitions, type table, verifier, text form (`--dump-sir`) |
| `analysis` | X-reachability analysis, static islands, levelization, observability | `sir` | Selects static islands and computes dependency order and feedback components |
| `vm` | Tier 1 (making and running bytecode) | `sir`, `kernel`, the interface of `solver_adapter` | Interprets SIR directly (bytecode comes later) |
| `codegen` | Tier 2 (generating and building C++) | `sir`, `analysis` | Emits C++20 for eligible RTL bodies |
| `kernel` | Execution kernel (scheduler, value operations, GC, VPI, DPI-C, waveforms and so on) | libfstapi (private native FST backend). Optional dependencies are isolated in `solver_adapter` and `fiber_backend`, and `kernel` sees only their C++ interfaces | Scheduler with every region, slot storage, 4-state word operations, net resolution, UDP tables, formatting and scanning, strings, VCD/FST, typed container/object heap API, supported VPI host and net writes, event counters, Context |
| `solver_adapter` | The replaceable port for constraint solvers | `sir`, the external solver adopted | An interface that names no solver, built in every configuration, which the VM sees; Z3 behind it by default (`-DKIRIMASIM_WITH_Z3=OFF` disables it) |
| `fiber_backend` | Fibers that stop and resume time-consuming DPI-C tasks | Only the library adopted | Made in P5 |
| `valsem` | Reference implementation of value semantics (slow but plainly correct) | Nothing | Value instructions, edges, net resolution with strengths, UDP tables, integral-container cell model |
| `embed` | The library that `lib-create` makes: its C entries over the model, and their generator | `sir`, `kernel`, `vm` | Made in P6 (embedding M1, approved 2026-12-06) |
| `introspect` | Static elaboration model, its builder and the schematic graphs made from SIR | slang, `sir` | P8 M1 static inspection, P14 M1 schematics |
| `targets` | The conditions of the line and branch points, for kirimasim-unr | slang, `analysis` (SHA-256) | The separate executable `unr-targets` |
| `driver` | The executable `kirimasim` | Everything | Compile and run, `parse`, `--version`, and the options of CLI.md 2 implemented so far (`--dump-sir`, `--stats=json`, the run limits and others) |

- `kernel` is linked together with the user's design, so it must not depend on slang or LLVM.
- `kernel`'s public headers (`src/kernel/include/kirimasim/kernel/`) must compile as C++20. When adding a new header, add it to `tests/unit/kernel_headers_cxx20.cpp` too.
- Namespaces are `kirimasim::<library name>`.

## C++ versions and prohibitions

- The main body is C++23 and uses no C++26 features. It moves to C++26 once the compilers it supports (README, "Building") all have C++26; until then the manual `compilers` group of Nightly builds and tests it as C++26.
- `kernel`'s public headers and generated code are C++20. Generated code uses no exceptions or RTTI.
- kirimasim's own code (`src/`, `tests/`) and future generated code are built with `-ffp-contract=off`, and without `-ffast-math`, `-Ofast` or `-funsafe-math-optimizations`, so that real arithmetic gives the same bits on every OS and tier. Dependencies (slang and the others) are not held to this. `CMakeLists.txt` gives the flag, and `tools/check_release_flags.py` checks it in the release build. The grounds and the measurements are in CODEGEN_SPEC.md "Floating point" (approved 2026-10-19).
- Forbidden in `src/kernel/` and `src/vm/` (and in future generated code): `std::shared_ptr`, `dynamic_cast`, `std::function`, `getenv`, `typeid`. `tools/check_banned.py` checks this. Words inside comments are detected too, so explanations use other wordings.
- In all of `src/`, `std::unordered_map` and `std::unordered_set` may be used only with `// kirimasim: unordered-ok <reason>` on the same line or the line before. Do not iterate over them where it affects results.
- No mutable global variables, static variables or singletons. State belongs to the Context. The one exception is the flag that the driver's SIGINT handler sets, a single `volatile std::sig_atomic_t` in `src/driver/`, as a signal handler can reach nothing else; the driver gives the Context a pointer to it, and the kernel and the VM read it only through the Context (approved 2026-10-18).
- Do not read environment variables during execution. Settings are read once at startup (`driver` too reads no environment variables now).
- Do not look up signals by string during execution (name tables are only for VPI, waveforms and diagnostics).
- Do not throw exceptions across the boundary of the execution kernel. Errors are returned as values.
- The meaning of operations, edge detection and case matching is set in one place, the reference implementation `valsem`, and fast versions have tests that cross-check them with it.

## Build and test commands

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
cmake --preset release && cmake --build --preset release && ctest --preset release
python3 tools/check_release_flags.py      # after configuring release
cmake --preset asan  && cmake --build --preset asan  && ctest --preset asan
cmake --preset ubsan && cmake --build --preset ubsan && ctest --preset ubsan
python3 tools/check_banned.py
ctest --preset dev -L PerfCount           # only the count regressions
python3 tools/local_ci.py                 # all of the above plus clang-format, clang-tidy and check_expected_change on unpushed commits
```

- Before pushing, run `python3 tools/local_ci.py` and attach its summary to the report. For `main`, run the full checks on macOS at the exact commit to be pushed. Pushes to `main` and pull requests use one Ubuntu 24.04 job to check policy and the commit range. It runs the dev suite with Clang 23 unless only the documentation paths in `ci.yml` change. The full manual run adds macOS and the oldest supported compilers. Run it on the release candidate before publishing a release. Select `cxx26_only` only for a separate check of the four proposed C++26 minimum compilers. CI (`ci.yml`) runs on GitHub's standard runners, Linux (x86-64, `ubuntu-24.04`) and macOS (`macos-26`), which are free for this public repository. Workflows do not use self-hosted runners: the public logs of a job name the machine that ran it.

- The test suite (`tests/suite/`) has headers compatible with sv-tests. Each test first goes through `kirimasim parse`; `simulation` tests are then run, and their standard output, exit code and standard error compared (`tools/run_suite_test.py`; TEST_SUITE.md "What is judged now"). Tests expected to fail write `:should_fail_because:` and `:expected_error:` (`<line>:<column>: error: <text>`), and both exit code 2 and the diagnostic at that position are checked.
- PerfCount's expected values are in `tests/perf_counts/expected.json`. How to update them is in `tests/perf_counts/README.md`.

## Decide meaning in one place, and do not fix by the shape of the symptom (approved 2026-10-16)

Fixing a bug with a branch for the shape of the symptom leaves the neighbouring shapes broken, and the interactions between branches bring back bugs that were fixed. These rules prevent that.

- **Where meaning is decided:** the meaning of constructs is decided in `front` (when making SIR) and `kernel`, and the meaning of values in `valsem`. `vm` and `codegen` only execute and translate SIR's instructions mechanically, and hold no judgment of the form "special case for this shape".
- **The container does not change meaning:** in a module's `initial` or `always`, a class method, an automatic task, a fork branch, an interface, generate or a package, the same statement becomes the same SIR. Only the place (slot or frame) may differ.
- **Do not make the shape of a symptom a condition:** do not put issue numbers or the shapes of particular tests in `if` conditions. A commit that fixes a bug states these three things:
  1. The rule it broke (the clause of the standard, and which item of `docs/spec/`)
  2. The one place that implements that rule (the function's name)
  3. The other entries through the same rule (an explanation that, coming from other constructs or containers, they pass through that one place)
- **Signals to stop (approved 2026-12-20):** leave the fix at hand and go back to the one place when the change would
  - hold one value in two places, or add a function that brings copies back in step;
  - add an `if` on a combination of a place and a statement;
  - compare names while a design runs;
  - fill in what cannot be lowered from the text of the source;
  - take what is only possible (one of several instances, overrides or objects) as certain.
- **New places, selections and statements** go into the tables of `tests/cli/run_composition_tests.py` in the commit that adds them. A mechanism that is done takes its row out of the table of what is missing.
- **Do not rewrite the user's source as strings:** work only on slang's syntax tree and semantic model.
- **Do not treat libraries specially:** do not make branches on the C++ side that recognize class names of UVM and the like. uvm-core runs as SystemVerilog as it is. When part of it is replaced for performance, the execution of the original SystemVerilog is kept as the reference, with tests that cross-check them.
- **No hidden knobs:** behaviour is switched only by options listed in CLI.md.
- **Do not put knowledge of the test suite in the simulator:** the main body prints no pass/fail strings (PASS, FAIL). It does not change behaviour by file names or paths. It does not read test metadata (`:should_fail_because:` and the like). Pass or fail is decided only by the judging tools in `tools/`. `tools/check_banned.py` checks this.
- **Reject illegal input by default:** do not loosen slang's diagnostics. When loosening for compatibility, keep strict as the default, and list the loosening option and what it covers in CLI.md.
- **Add bug tests as a matrix of the mechanism:** add not one reproducing example but a matrix test of the mechanism (place × way of reading or writing × spelling of the name × container), made by a generator (TEST_SUITE.md). Name tests by the clause of the standard and the mechanism, not by issue numbers (numbers go in the header's `:issue:`).
- **Fix mechanism by mechanism:** when 3 bugs of the same mechanism (the same clause) have gathered, stop fixing them one by one; make the mechanism's matrix first, then fix.
- **When to close an issue:** only when the number of symptoms the issue lists equals the number of check points of the tests, and the closing comment states the result of checking the neighbouring shapes with the matrix. Do not close with "the rest later" (if something remains, make it a separate issue).

## How to write commits

- One commit per purpose. Messages in English, the first line at most 72 characters.
- When an AI helped, add the trailer `Assisted-by: Claude Code:<model name and version>`. Do not add `Co-Authored-By`.
- Do not add `Signed-off-by`: the project does not use the DCO.
- A commit that records a person's approval of a specification or a change to one carries `Approved-by: <name> <noreply address>`; one a person read before it was pushed carries `Reviewed-by:` the same way (AI_POLICY.md, "Record of human contributions"). `tools/check_expected_change.py --require-approval` checks, in `tools/local_ci.py` and in CI on each pushed commit, that a commit which changes a file under `docs/spec/` or an existing expected value carries `Approved-by` (added 2026-11-12).
- The author email of commits is the GitHub noreply address.

## Changes of expected values go in separate PRs

Changes that change, remove or loosen existing expected values (existing items of `tests/perf_counts/expected.json`, existing lines of `tests/**/expected*`, `tests/**/*.expected`, `tests/**/*.stderr`, `tests/**/*.choice`, `tests/**/*.warnings`, `tests/**/*.stdout`, `tests/**/*.accepted` and `tests/gates/*.txt`, `:expected_stdout:` lines, the bodies of existing tests in `tests/suite/`), and removing or renaming existing test files, do not go in the same PR as changes of `src/`. Unit tests in `tests/unit/` may be fixed in the same PR as the implementation to follow a renamed function and the like, but `EXPECT_*` and `ASSERT_*` must not be weakened (CI shows changed assertions as warnings, and a person looks at them in review). Make a separate PR stating the reason and the clause number of the standard. Adding new tests and new expected values may be in the same PR as the implementation. Do not rewrite expected values or tests to make tests pass. When they disagree, first show a person which of the implementation and the expected value follows the standard. `tools/check_expected_change.py` checks this in CI.

## What must not go in the public repository

- Private design material (the originals of design specifications, figures, reports). Documents in the repository are summaries rewritten from them.
- The name, code or internal information of the private predecessor project.
- Copies of the text, figures or example code of IEEE 1800 (giving clause numbers and summarizing in your own words is fine).
- Absolute paths of home directories, user names, email addresses (except GitHub noreply addresses, the contact in `CODE_OF_CONDUCT.md`, and those in the copyright notices of third-party licences, which `THIRD_PARTY_NOTICES.md` reproduces as they are), machine identifiers.
- Information about workplaces or work.
- Output of commercial simulators (the project does not run, compare with or reverse engineer them; see "Clean room" in `docs/spec/AI_POLICY.md` and `docs/FAQ.md`).

## Code under the GPL or LGPL, and where ideas may come from (approved 2026-10-21, amended 2026-12-14)

- Do not read the source code of Icarus Verilog and Verilator (clean room), or any other source code under the GPL or LGPL (any version), and do not port it. Learn the behaviour of tools from the standard and from the results of running them. slang is a dependency under the MIT licence, so it may be read.
- Take only ideas from elsewhere, and only from papers, official documentation, the discussion in issues, and design notes written by people that contain no code. Code quoted in any of these is not taken. The next item is the only exception.
- **Source research for P15, kept apart from the implementation (approved 2026-12-14, #237):** for P15's speed of synchronous RTL only, a research session that does not implement may read the source of Xezim (Apache-2.0), within a scope that the maintainer approves and records first (purpose, repository, commit, files, licences; no third-party code or tests of that repository). It hands over only a design note (principles, conditions, cost, cases that do not apply, checkable hypotheses, sources): no code, no pseudocode that follows the source line by line, no translation, no tests or expected values of Xezim. A person approves a specification of kirimasim's own from the note, and a separate implementing session works from that specification alone, without the source, the research workspace or its conversation. A session that implements does not read Xezim's source. Verilator stays excluded; whether it gets an exception limited in scope is decided after the Xezim trial is reviewed. The details are in AI_POLICY.md, "Clean room".
- When an idea from such a source is used, the design note says where it came from: the section of `docs/spec/` that the idea goes into names the source (as SYSTEM_TASKS.md 13 names the publication of SplitMix64), and a longer note goes in `docs/notes/` as `<topic>.md` and `<topic>.ja.md`.
- Tests are treated the same way: do not copy the reproducing code of other projects' issues, or their test suites. Write the test anew from what the bug is.

## Patches to slang (approved 2026-12-02)

slang is built at a pinned commit: upstream's, or upstream's with the patches of the [ledger](docs/notes/slang-patches.md) while they wait for upstream. The grounds and the details are in the [proposal](docs/notes/slang-fork-proposal.md).

- **What a patch may be:** a bug fix of slang, with its ground (a clause of the standard, or a crash or hang) and a kirimasim test that fails without it. It makes slang accept input only when the standard makes that input legal, and never makes slang accept illegal input: loosening for compatibility stays in kirimasim's options listed in CLI.md. It changes no API: kirimasim's code builds against the unpatched upstream base.
- **Upstream:** a patch enters the pin with an upstream issue, or with its report held when the maintainer decides to hold it: its commit then says `Upstream: held`, the ledger marks it held, and its 90 days start when the issue is posted (amended 2026-12-15). A pull request goes upstream only after the maintainer has read the patch, under the maintainer's name, with the use of AI stated, as slang's CONTRIBUTING.md asks. Claude Code prepares patches and pull-request texts and does not send them.
- **Where patches live:** the fork `kurochan001/slang`, with one branch `kirimasim/<base>` and one tag `kirimasim-<base>-<n>` per pin, never moved or deleted. Each patch is one commit with `Assisted-by:`, an `Upstream:` line naming the issue or pull request, and `Reviewed-by:` once the maintainer has read it. With no patch left, the pin returns to upstream.
- **When upstream answers:** a fix that upstream merges or makes another way drops the patch at the next pin update. A patch that upstream declines, or that has no answer within 90 days of its report, stays only if the maintainer decides so; at most 5 patches may stay that way, and a sixth reopens this policy first.
- **Stop and ask the maintainer** before adding the first patch, before any patch enters the pin, and before each pin update.

## Write "not confirmed" for what is not known

Do not fill in by guessing what has not been checked: version numbers, licences, interpretations of the standard, the behaviour of tools and so on. Documents and reports say "not confirmed", with a way to check it. Version numbers use values actually looked up.

## Changes that disagree with the specification

When a change that disagrees with the detailed specifications in `docs/spec/` is needed, propose it to a person as an amendment of the specification before implementing, and implement after it is approved. Documents with official wording (licences, codes of conduct and so on) are not written from memory but fetched from the official source. When adding a new dependency, or when a new tool needs to be installed, stop and ask a person.

@AGENTS.md
