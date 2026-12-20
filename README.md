# kirimasim

[日本語](README.ja.md)

[User manual](docs/USER_MANUAL.md) · [Reference manual](docs/REFERENCE_MANUAL.md) · [Documentation guide](docs/README.md) · [Glossary](docs/GLOSSARY.md) · [FAQ](docs/FAQ.md)

[![CI](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml?query=branch%3Amain)
[![Nightly](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml?query=branch%3Amain)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](#building)
[![Linux](https://img.shields.io/badge/OS-Linux-FCC624?logo=linux&logoColor=black)](#building)
[![macOS](https://img.shields.io/badge/OS-macOS-000000?logo=apple&logoColor=white)](#building)
[![License: Apache-2.0 WITH LLVM-exception](https://img.shields.io/badge/license-Apache--2.0%20WITH%20LLVM--exception-blue)](LICENSE)

kirimasim is an open-source SystemVerilog simulator in early development.
It aims to preserve four-state values (0, 1, X, Z) by default and the full
IEEE 1800-2023 time-slot scheduling algorithm, while pursuing practical speed.
AI assists implementation; people approve specifications, test expectations
and reviews under the [AI policy](docs/spec/AI_POLICY.md).

[Latest release 0.7.0](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.0) · [P7 complete](#current-status) · [Related repositories and kirima-meta](#related-repositories)

**Release 0.7.0 (2026-12-19)** completes P7. The native scheduler adjusts how many workers it uses for each batch. `--result` records SHA-256 hashes for coverage files. [Binary archives and installation](docs/USER_MANUAL.md#build-and-version)

[P7 exit record](docs/notes/p7-exit.md) · [Changelog](CHANGELOG.md) · [Test results](#test-results) · [Simulation speed](#simulation-speed)

[![P0–P7 are complete. Version 0.7.0 includes adaptive native execution and coverage hashes. SPI passed all ten timing checks. External UVM timing remains pending. P8 M1 and P12 M1–M3 are available.](docs/diagrams/development-progress.svg)](#current-status)

<details>
<summary>P2–P6 milestones through 0.6.1</summary>

**P2 is complete on `main` (2026-11-22, commit `c8eb34ee`).**
You can save a verified design in SIR format 1 and simulate it again without reading the SystemVerilog source.
All 1,466 designs in the fixed test population met the same expectations when run from source and from saved SIR.
All 23 local CI checks passed at P2 exit.
[Save and run an example](#usage) · [P2 exit results](docs/notes/p2-runtime-review.md#p2-exit-checks)

**P3 is complete in 0.3.0.** Native Ibex/CoreMark reached **5.73×** Icarus speed in four-state mode and **1.018%** of single-threaded Verilator speed in two-state mode. Normal simulation uses the four-state VM with static islands enabled. Use `--tier=native` to compile eligible RTL to C++ or `--disable-pass=islands` to disable islands. [P3 exit measurements](docs/BENCHMARKS.md#p3-performance-targets)

**P4 is complete in 0.4.0 (judged on 2026-12-01 at `d7700a67`).** In native mode, generated C++ and the VM call each other across delays and event waits, and each entry of a body that waits runs on the tier that supports it. An eligible static island runs as one fused generated batch; observers, forces and VPI keep the ordinary path. Native Ibex/CoreMark took **0.978×** the P4 entry build's time in four-state mode, within the 1.05× limit, and reached **1.083%** of single-threaded Verilator speed in two-state mode, below the 1.40% target now tracked in P15. [P4 exit record](docs/notes/p4-exit.md)

**P5 is complete in 0.5.0 (judged on 2026-12-05 at `7ce341c4`).** kirimasim runs testbenches: the Accellera UVM 2020.3.1 library, whose 31 short-set tests of kirimasim-uvm-tests match at seeds 1 and 73 on both tiers on macOS and Linux arm64; DPI-C imports and exports, with import tasks that wait; constrained randomization, solved by Z3; concurrent assertions on one clock; clocking blocks and virtual interfaces; functional coverage with a coverage file that merges; and the VPI that cocotb 2.1.0 uses. [P5 exit record](docs/notes/p5-exit.md) · [P5 plan](docs/notes/p5-plan.md)

**P6 is complete in 0.6.0 (judged on 2026-12-06, after M8, the last milestone of its timing plan).** kirimasim runs `trireg` nets and `alias`, module paths of every form with pulse control, the twelve timing checks with negative limits, VPI for module paths and timing checks, and `$sdf_annotate`. A netlist of 358 IHP sg13g2 cells, with an SDF file from OpenSTA and its timing checks, matches its RTL for 20,000 cycles on both tiers, with the same checksum as Icarus 13.0. The parallel execution part of P6 moved to P7; its embedding plan moved with it and returned to P6 on 2026-12-07. [Acceptance record](docs/notes/p6-acceptance-execution.md) · [P6 timing plan](docs/notes/p6-timing-plan.md)

**P6's embedding plan is complete in 0.6.1 (its five milestones met their exits by 2026-12-07).** `kirimasim lib-create` makes a DPI-C library of a design: a header, a shared and a static library, and a wrapper module that a SystemVerilog host compiles in place of the design's top. kirimasim and Verilator 5.054 run the library as hosts, and each instance writes its waveforms to a file of its own. On Ibex CoreMark, the library inside Verilator takes within 0.4 s of kirimasim's direct run of the same tier. [Embedding plan](docs/notes/p6-embedding-plan.md) · [M4 record with Ibex](docs/notes/p6-embedding-m4-execution.md)

</details>

The front end uses the [slang](https://github.com/MikePopoloski/slang) parser and elaborator.
The [patch ledger](docs/notes/slang-patches.md) lists the 56 fixes in the pinned fork and the status of each upstream report.

X denotes an unknown value and Z denotes high impedance; the
[value glossary](docs/GLOSSARY.md#four-state) distinguishes four-state `logic`
from two-state `bit`.

Development began in October 2026 out of a personal interest: to see how far AI
can go in developing a simulator for a language defined by a rigorous standard.
Its goals are to support the UVM reference implementation, achieve practical
simulation speed, and verify language mechanisms systematically.
The [development background (Qiita, Japanese)](https://qiita.com/sukimaengineer/items/c7c3db97258b201fb169)
describes the motivation and approach to AI-assisted development.

## Related repositories

[kirima-meta](https://github.com/kurochan001/kirima-meta) tracks revisions across eleven repositories, including kirimasim.
To use kirimasim on its own, follow the [build instructions](#building) in this repository.

To reproduce the recorded revisions locally, run `python3 scripts/meta.py sync --locked` from the root of kirima-meta.
[Baseline `2026.12.1`](https://github.com/kurochan001/kirima-meta/blob/b0da79695d9199122cf5a9d8840fe8ccd28cb1c6/manifest.lock.json) awaits integration testing.
[Revisions run together](docs/COMPATIBILITY.md) lists the combinations we have tested.

![The teal outline contains the 11 repositories tracked by kirima-meta. kirimasim uses a slang fork, runs tests and RTL examples, and loads kirimasim-ams through VPI to connect to kirimaspice. FMI integration is planned. Regression and benchmark tools run kirimasim, and UNR reads its results. Upstream slang, three formal verification projects, the VS Code extension and the UVM environment template are outside the outline.](docs/diagrams/related-repositories.svg)

| Repository | What it is | How it relates to kirimasim |
| --- | --- | --- |
| [kirima-meta](https://github.com/kurochan001/kirima-meta) | Synchronizes the [listed repositories](https://github.com/kurochan001/kirima-meta/blob/main/manifest.toml) and builds them in dependency order | Supports read-only reviews of code and documentation across kirimasim and related projects |
| [kurochan001/slang](https://github.com/kurochan001/slang) | A fork of [slang](https://github.com/MikePopoloski/slang), the SystemVerilog compiler | kirimasim builds its front end from a pinned tag of the fork. The project tracks each fix and its upstream status ([ledger](docs/notes/slang-patches.md)) |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | Conformance tests of IEEE 1800-2023 for simulators | The tests of the basic language. The nightly job runs a pinned commit of it |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | Conformance tests of IEEE 1800.2-2020 (UVM) for simulators | Its short set supplied the P5 exit results with UVM 2020.3.1. The suite now pins [2020.3.2](docs/COMPATIBILITY.md). |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | A handbook of LSI verification, from specification to sign-off, with runnable RTL examples | Its examples check kirimasim on more practical verification |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | Runs regression tests from a verification plan and creates Excel reports | Reads the [JSON result file](docs/spec/CLI.md#28-the-result-file-approved-2026-11-29) that kirimasim writes with `--result=<file>` (P10 M1) |
| [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) | Finds and replays witnesses for missed named `cover property` points and checks proofs of unreachability. Analysis of lines, branches and register toggles uses a manual mapping | Reads `--result` and `--coverage` output and replays witnesses on the original design. Undetermined points stay distinct. Exclusions require review |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | A VPI bridge for mixed-signal simulation between a digital simulator and a kirimaspice transient session. A SystemVerilog signal drives each D/A input, and a variable receives each A/D result | kirimasim loads it with `--vpi`, and it is built with kirimasim's VPI headers. The same plugin runs in Icarus Verilog 13.0 |
| [kirimaspice](https://github.com/kurochan001/kirimaspice) | The sister project: an open-source SPICE circuit simulator | kirimasim-ams calls its C API |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | An FMI 3 co-simulation master in Python: it steps FMI 3 Co-Simulation FMUs together, with early return and rollback for events. At its M0 it drives only a mock backend | Not directly: it is to run the FMUs that kirimasim-ams is planned to make (kirimasim-ams M14–M16), with FMUs made by other tools |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | Measures simulator speed and memory use on the same designs | In Ubuntu CI, kirimasim, Icarus Verilog and Verilator produced matching Ibex output. See [performance measurements](docs/BENCHMARKS.md) for existing speed comparisons |

**Formal verification, result viewing and UVM environments** also use five repositories outside the `kirima-meta` manifest.

| Repository | Role |
| --- | --- |
| [kirimasim-formal](https://github.com/kurochan001/kirimasim-formal) | An InFormal fork that checks `assert` and `cover` on synchronous RTL up to a specified depth. |
| [kirimasim-formal-native](https://github.com/kurochan001/kirimasim-formal-native) | An independent bounded model checker using slang and Z3. |
| [kirimasim-formal-tests](https://github.com/kurochan001/kirimasim-formal-tests) | Checks both tools against shared expectations and replays counterexamples in kirimasim. |
| [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) | The V0 extension under development displays saved simulation, formal and UNR U0 results. The integrated debugger in P14 is still a proposal. |
| [kirimasim-uvm-template](https://github.com/kurochan001/kirimasim-uvm-template) | A template of a UVM verification environment for blocks of an SoC, from the verification plan to sign-off, using kirimasim and the tools around it. It is under development: the specification of its example design, a small DMA engine, is written, and the environment itself is not there yet. |

## Phases

A phase groups development goals, while an execution tier describes how a design runs;
the [glossary](docs/GLOSSARY.md#execution-tier) explains why P1 uses tier 1 and P3 implements
tier 2.

| Phase | Purpose | Status |
| --- | --- | --- |
| P0 | Build, CI, specifications and test groundwork | Complete |
| P1 | Front end, shared kernel and first execution tier; runs the listed scope and compares it with Icarus 13.0 on 188 probes | Complete (judged on 2026-11-15 at `241e6aaf`) |
| P2 | Finalize SIR v1 and the runtime boundary | Complete on 2026-11-22. [Exit results](docs/notes/p2-runtime-review.md#p2-exit-checks) |
| P3 | Tier 2 C++ generation and practical RTL performance targets | Complete in 0.3.0. [Exit measurements](docs/BENCHMARKS.md#p3-performance-targets) |
| P4 | Suspending VM/native calls, intermediate-signal observation, and fused static-island evaluation with direct slot access | Complete in 0.4.0. [Exit record](docs/notes/p4-exit.md). The two-state Ibex target carries forward to [P15](docs/notes/p15-fewer-events-plan.md). P8 preparation proposed ([4a, 4b](docs/notes/p8-preparation.md#p4)) |
| P5 | Testbench milestones from minimal UVM through DPI-C, constrained randomization, concurrent SVA, functional coverage and remaining VPI | Complete in 0.5.0. [Exit record](docs/notes/p5-exit.md), with the forms left for later. The 145 human checks in [TEST_SUITE](docs/spec/TEST_SUITE.md) are scheduled for P7 or later. P8 preparation proposed ([5a–5e](docs/notes/p8-preparation.md#p5), including cocotb) |
| P6 | Switch-level modeling, timing and embedding | [Timing and SDF](docs/notes/p6-timing-plan.md) completed in 0.6.0. [Netlist acceptance](docs/notes/p6-acceptance-execution.md) passed on both tiers. [Embedding](docs/notes/p6-embedding-plan.md) shipped in 0.6.1 with `lib-create` and [per-instance waveforms](docs/notes/p6-embedding-m4-execution.md). |
| P7 | Testbench speed, RTL performance checks and parallel scaling | Complete in 0.7.0. [UVM W1–W5](docs/notes/p7-uvm-baseline.md), [parallel execution M0–M5](docs/notes/p6-parallel-execution-plan.md#implementation) and [exit results](docs/notes/p7-exit.md). External UVM timing is pending. |
| P8 | Design introspection: the design hierarchy and information about any instance, read without simulating, through `kirimasim inspect` JSON, a saved design database, VPI static objects and a Python library | [Plan](docs/notes/p8-design-introspection-plan.md) approved. M1 implements [`kirimasim inspect`](docs/spec/INTROSPECTION_SPEC.md). Saving a design database is planned for M1b |
| P9 | Simulation control from Python: pause and resume, run to a time, read and write values, force and release, and breakpoints, through a control protocol on a socket with a Python library made for scripts and for Python's interactive mode; no embedded interpreter | Proposed, not yet approved ([plan](docs/notes/p9-simulation-control-plan.md)). Takes over P8's access during simulation |
| P10 | Stable machine-readable outputs for regression tools: a result file per run, the JSON of coverage with a merge rule, and the design fingerprint. Running verification plans in parallel and writing Excel reports is the sister project [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | M1 implemented on main. Use `--result=<file>` and `--fail-on-error` ([result schema](docs/spec/CLI.md#28-the-result-file-approved-2026-11-29)). M2a adds code points to `kirimasim.coverage/1`. M2b came with P5.5. M3 remains a proposal ([plan](docs/notes/p10-regression-outputs-plan.md)) |
| P11 | Checkpoints for regression triage: save and restore a simulation, fast in-process snapshots, branches from one state with different forces, plusargs or seeds, and a per-slot state digest that finds where two runs first differ. The triage workflows are in [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | Proposed, not yet approved ([plan](docs/notes/p11-checkpoint-triage-plan.md)). Builds on P9's pause points |
| P12 | Code coverage of the design: lines and branches, toggles, expressions, and FSM states and transitions, counted for each instance with the same counts on every tier for a given schedule, and written to the coverage file of functional coverage (P5.5, P10 M2). Goals, exclusions, merging and reports are in [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | 0.6.2 includes [M1–M3](docs/notes/p12-code-coverage-plan.md). Line and branch counts passed [98 comparisons](docs/measurements/2026-12-13/p12-m2/summary.md). Toggle coverage counts bit transitions between settled time slots. Expression and FSM coverage (M4 and M5) follow P7. |
| P13 | Working with the Surfer waveform viewer: VCD and FST checked with the reader that Surfer uses, a Python client of its control protocol (WCP) that opens a waveform at a chosen time and signals, a viewer that follows a run paused through P9, and a live view through a bridge to the CXXRTL debug server protocol. kirimasim links nothing of Surfer and needs no viewer. [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) opens failures in Surfer for triage | Approved on 2026-11-30, not started ([plan](docs/notes/p13-waveform-viewer-plan.md)). Order: M1 right after P8 M1, M2 after P8 M3, M3 after P9 M5, M4 after M3 |
| P14 | Schematics, tracing and an integrated debug view in VS Code: schematics made from SIR, laid out by elkjs and drawn in a VS Code extension; drivers and loads, and cones of fan-in and fan-out; values from the waveform or a paused run annotated on the schematic and the source; cross-probing among the editor, the schematic and Surfer through WCP | Proposed, not yet approved ([plan](docs/notes/p14-integrated-debug-plan.md)). M0, a prototype with measurements, needs nothing beyond main; the place in the order is the maintainer's choice |
| P15 | Synchronous RTL with less event work: wider fused regions with clocked members and NBA runs across them, one kernel entry per clock edge where nothing outside can run or observe in between, compact generated bodies, and whole active ranges, each with results equal to the reference algorithm and the event path as fallback; aims to narrow the gap to Verilator on Ibex | [M0 measurements](docs/notes/p15-m0-measurements.md) published. [M1 and M2](docs/notes/p15-fewer-events-plan.md#implementation) are in progress. Eligible members of a feedback loop can now run as generated C++ alongside the VM. A single generated call can handle a closed chain of clocked and combinational copies. M3 now uses integer temporaries in eligible straight-line two-state bodies. [Trials of five speed ideas](docs/notes/p15-fewer-events-plan.md#speed-trials) from public documents of other simulators were approved on 2026-12-19 and have not started. |
| P16 | Assertions on several clocks and the rest of the language: concurrent properties and sample histories on any clocking event, with the gating of `$past`; assertions in procedures, `expect` and the inferred clocking functions; `let` in every scope, events used as values and `wait_order`; checkers; sequences and properties on several clocks, with global clocking; asynchronous aborts and recursive properties; the remaining `randsequence` forms and `shuffle` | Approved on 2026-12-14, in progress ([plan](docs/notes/p16-assertions-language-plan.md), [survey](docs/notes/p16-survey.md) at `84430350`). [M2](docs/notes/p16-m2-proposal.md) and [M7](docs/notes/p16-m7-proposal.md) came first, to [lower the Unsupported results](docs/notes/unsupported-reduction-plan.md) of kirimasim-tests, and are implemented. M1 follows P12 M4 and M5; kernel-side milestones take turns with P15 |
| P17 | Whole arrays and structures, and array methods: `map`, `item.index` in every `with` clause and the locators of associative arrays; unpacked array concatenation; assignment patterns as targets; bit-stream casts of unpacked structures and dynamic arrays; comparison of whole arrays | Approved on 2026-12-19 ([plan](docs/notes/unsupported-reduction-plan.md)). M1, the array methods ([result](docs/notes/p17-m1-proposal.md#result-2026-12-20)), M2, unpacked array concatenation ([result](docs/notes/p17-m2-proposal.md#result-2026-12-20)), M3, assignment patterns as targets ([result](docs/notes/p17-m3-proposal.md#result-2026-12-20)), M4, bit-stream casts ([result](docs/notes/p17-m4-proposal.md#result-2026-12-20)), and M5, whole arrays and structures wherever they are held ([result](docs/notes/p17-m5-proposal.md#result-2026-12-20)), are done. Follows P16 M2 and M7, before the rest of P16. 1,083 tests of kirimasim-tests stop first at these forms |

The implemented virtual-interface subset is documented in [SIR_SPEC](docs/spec/SIR_SPEC.md).
The forms that P5 leaves for later are listed in its [exit record](docs/notes/p5-exit.md#left-for-later). Integrated debugging in VS Code (P14) is proposed. The plans for code coverage (P12), Surfer integration (P13) and reducing event work in synchronous RTL (P15) are approved. VHDL and analog/mixed-signal
simulation are outside the current language targets.

DPI-C function imports accept scalar values, packed arguments and fixed-size arrays on both tiers. On macOS and Linux, 20 open-array designs (ranks 1 to 4, five element kinds) each run on both tiers, from source and from saved SIR. For new checks, use UVM 2020.3.2. Set `--uvm-dpi` for command-line access, regular expressions and HDL reads, writes, force and release. [Reference manual](docs/REFERENCE_MANUAL.md#dpi-scalar-imports)

DPI-C tasks that return without suspending can pass packed data and open arrays and copy their outputs back to SV. With cocotb 2.1.0, all 60 runs per system agreed with Icarus 13.0 on clock, reset, memory, parameters and force/release values and times. [Verification record](docs/notes/p5-uvm-bringup.md#foreign-integration)

C can call an exported SystemVerilog function in the selected scope and receive scalar and packed outputs. Randomization applies `solve before` from active constraint blocks and diagnoses circular ordering. [Verification record](docs/notes/p5-uvm-bringup.md#exports-and-ordering)

A C `context` import task can call an exported SV task. On macOS arm64 and Linux x86-64 and arm64, the SV task can suspend on a delay, event control or `wait`. The C caller resumes when the SV task returns. [DPI-C support](docs/REFERENCE_MANUAL.md#dpi-scalar-imports)

Functional coverage supports `wildcard bins`, `ignore_bins` and `illegal_bins` and excludes empty bins from the coverage denominator. [Verification record](docs/notes/p5-uvm-bringup.md#coverage-and-export-tasks)

## Current status

<a id="status-2026-11-01"></a>

**P7 is complete in 0.7.0.** On 2026-12-14 the maintainer marked the [five UVM optimization tasks](docs/notes/p7-uvm-baseline.md) complete. W1 added timing by stage. W2 changed when the VM collects the heap. W3 skips the design digest for tables used only within a single VM run, and W4 speeds up analysis of subroutine writes. W5 raised the saved-SIR text and list storage limits to 256 MiB each. All five `spi_avip` tests now [run from saved SIR](#simulation-speed) with the same standard output as from source.

In the [exit measurements](docs/measurements/2026-12-19/p7-exit/README.md), all ten SPI timings met the limit with UVM 2020.3.2. The [name-table test](tests/context/run_name_table.py) found all 1,872 declarations across the fixed 25 workloads and Ibex in both modes. Two issues labelled `bug` were open at the start of the series, [#286](https://github.com/kurochan001/kirimasim/issues/286) and [#287](https://github.com/kurochan001/kirimasim/issues/287). Their fixes follow this release.

[External UVM timing](docs/measurements/2026-12-19/p7-exit/README.md#external-comparison-pending) is pending. Verilator 5.054 rejected two SPI sequence references. Xezim 0.11.7 dev matched the scoreboard but transferred different data at all four widths.

**Changes in 0.7.0** ([changelog](CHANGELOG.md))

- A class property can hold a fixed array of containers. A call such as `obj.pool[port].push_back(pkt)` updates the selected queue ([#227](https://github.com/kurochan001/kirimasim/issues/227)).
- Designs with class objects can use `force` and `release` on ordinary signals and procedural `assign` and `deassign` on variables when the override and its callees are independent of object state ([#229](https://github.com/kurochan001/kirimasim/issues/229)).
- With `--result` and `--coverage`, the [result file](docs/spec/CLI.md#28-the-result-file-approved-2026-11-29) lists the SHA-256 of each successful coverage output in `files.coverage_sha256`, in the same order as `files.coverage`. Readers can detect files overwritten by later runs. Columns in coverage and `first_error` are one-based byte positions.
- [VPI](docs/spec/VPI_SPEC.md) evaluates expression arguments in the caller on each value request. Unused arguments have no side effects. DPI-C no longer copies cancelled task outputs when `disable` or `process::kill()` terminates the caller.
- The native scheduler can run small batches serially even when `--sim-threads` allows more workers. [CVA6 measurements](docs/measurements/2026-12-19/p7-exit/README.md)

The default VM interprets SIR directly. With `--tier=native`, eligible processes run as generated C++ and the rest run on the VM. The simulator is still in development and is not ready for production projects.

The slang pin is [`79e5421f`](cmake/Dependencies.cmake), based on upstream `93c005b9`
with [fifty-six fixes](docs/notes/slang-patches.md).
The maintainer holds 53 reports and keeps patches 4 and 48 after upstream closed the issues without changes. Upstream now handles ordinary member selection on virtual interface expressions. Patch 49 remains only for paths through a clocking block, such as `get().cb.sig`.
Accepted syntax can still lack executable
lowering; unsupported forms generally stop with a source-position diagnostic.
The [dependency update record](docs/notes/slang-93c005b9-update.md) covers the
selected fixes, compatibility checks and remaining gaps.

See the [changelog](CHANGELOG.md) and [status history](docs/STATUS_HISTORY.md) for earlier releases and milestones.

### What works

The [P1 support inventory](docs/P1_SUPPORT.md) gives exact type, lifetime,
selection and execution-context limits. [P1 Features](docs/P1_FEATURES.md)
provides runnable examples.

- **RTL and values:** modules, parameters, generate, interfaces/modports,
  packages, arbitrary-width two-/four-state integers, real/string values,
  fixed arrays and structures, and the supported dynamic-array/queue subset.
- **Processes:** initial/always/final, comb/latch/ff procedures, delays,
  guarded signal/expression events, [NBA](docs/GLOSSARY.md#nba)/[event-NBA](docs/GLOSSARY.md#event-nba), automatic captures,
  fork joins and named-fork disable, calls/refs and programs in the reactive set.
- **Classes:** staged construction, typed fields, inheritance, direct/virtual
  methods, waiting tasks, shallow copies and casts within the
  [source subset](docs/notes/class-source-execution.md); non-parameterized
  static properties use shared storage. Objects also coexist with
  [ordinary signal/event observers](docs/notes/class-independent-observers.md).
  [Explicitly clocked bodies](docs/notes/class-clocked-execution.md) can read/write
  properties and call methods while trigger evaluation remains object-free.
  [Task-form class casts](docs/notes/class-task-casts.md) preserve destinations on failure.
  Blocking writes to bits, parts and packed members of properties run.
- **Nets:** strengths, multiple-driver resolution, gates, wide UDPs, aliases,
  all six directed MOS and six passive switch kinds on supported static
  terminals, and whole fixed-array ports. Eligible static input/output
  partial ports preserve physical strength and effective wired/pull/supply
  kinds; integral input/output conversions use directed value
  [carriers](docs/GLOSSARY.md#directed-carrier). Eligible static partial inout ports share
  [identity](docs/GLOSSARY.md#identity-edge) without value carriers.
- **Tasks and output:** typed `%p`/`%0p` formatting for supported values,
  immediate/deferred assertions, display and runtime
  formatting/scanning, file and memory I/O, random functions, plusargs,
  VCD/FST including interface/program scopes, statistics and resource limits.

### P1 implementation progress

This table covers P1 features, additions in later phases and remaining limits. **Partial support does not mean that every form or interaction is
implemented.** The linked inventories define each tested boundary; syntax
accepted by slang alone does not count as execution support.

| Area | Implemented and verified | Remaining work |
| --- | --- | --- |
| Front end and RTL values | Pinned slang ([ledger](docs/notes/slang-patches.md)); [frontend limits](docs/notes/elaboration-limits-execution.md) and [compatibility modes](docs/notes/compatibility-execution.md); modules, hierarchy, packages, generate, integral/real/string values and fixed aggregates | Unsupported lowering forms, user-defined net types and other boundaries in [P1 Support](docs/P1_SUPPORT.md) |
| Scheduling and processes | All time-slot regions; procedures, automatic captures, signal/expression events, NBA/event-NBA, program execution and named-fork disable within their supported subsets | Remaining [managed-event](docs/GLOSSARY.md#managed-event)/control forms, object-dependent observers and broader clocking support |
| Dynamic containers | Shared heap, typed SIR/VM, collection, dynamic arrays, queues, supported runtime array methods, associative arrays with integral, string, class handle or [structure keys](docs/spec/SIR_SPEC.md#p2-associative-arrays-with-structure-keys); [argument-only wildcard function calls](docs/notes/wildcard-function-dependencies.md) and [static integral container observers](docs/notes/implicit-container-execution.md) | Queue slice writes and the sensitivity, element and storage limits in the [container inventory](docs/P1_SUPPORT.md#dynamic-container-foundation) |
| Classes | Construction, typed fields, inheritance, direct/virtual calls, waiting tasks, casts, [explicit clocked object bodies](docs/notes/class-clocked-execution.md), [comb/latch class bodies](docs/notes/class-implicit-execution.md), blocking writes to property selections, static properties per specialization, scalar event fields and supported function `ref` arguments | Property NBA targets, event arrays, object-dependent static observers and other [class boundaries](docs/P1_SUPPORT.md#class-static-properties-and-remaining-object-boundary) |
| Ports and force/release | Fixed-array and eligible static partial input/output/inout ports, effective net kinds, directed integral conversions and registered-net force/release | Broader partial/retained port identities, conversion/force combinations and unsupported targets |
| Nets, gates, UDPs and switches | Strength resolution, wide UDPs, six directed MOS and six passive switch kinds on eligible static terminals | Broader switch and port combinations |
| Formatting and input/output | Source `%p`/`%0p`, [class handle identifiers](docs/spec/SYSTEM_TASKS.md#39-p-and-0p), captured strength `%v`, supported scanning, file/memory I/O and multidimensional integral `$fread` | Remaining storage formatting and input/selection combinations in [P1 Support](docs/P1_SUPPORT.md#formatting-and-input-limits) |
| Specify and timing | [Scalar paths](docs/notes/specify-execution.md), [conditional paths](docs/notes/specify-state-execution.md), vector and edge-sensitive paths, pulse control, timing checks and [SDF annotation](docs/notes/p6-sdf-execution.md) | Passive paths and [SDF forms outside P6](docs/notes/p6-sdf-execution.md) |
| VPI | [Explicit library loading, registered calls and callbacks](docs/notes/vpi-execution.md), static numeric reflection, variable writes and force/release, [whole-net force/release](docs/notes/vpi-net-write-execution.md), [immediate and delayed deposits on eligible nets and bits](docs/spec/VPI_SPEC.md#values-delay-modes-and-scheduled-events-p56-slice-2), [unsigned packed-bit views](docs/notes/vpi-packed-bit-values.md) and [next-time observers](docs/notes/vpi-next-time-callback.md) | Net bit force/release, part-select writes, passive deposits and additional object, API and callback forms. See the [P5 cocotb 2.1.0 results](docs/notes/p5-exit.md) |
| Waveforms | VCD and [native FST](docs/notes/fst-execution.md), including interface/program scopes, aliases, filtering, glitch output and dump controls | Extended strength dumps, class/dynamic data; FST viewer interoperability and performance remain unconfirmed |

[P1_SCOPE](docs/spec/P1_SCOPE.md) defines the P1 exit list. For the current scope, see [P1 Support](docs/P1_SUPPORT.md) and the [reference manual](docs/REFERENCE_MANUAL.md).

### What does not work yet

<a id="remaining-p1-functionality-2026-10-26"></a>

<a id="remaining-p1-functionality"></a>

#### P1 exit scope and later work

P1 **used a fixed set of 188 probes for comparison with Icarus Verilog 13.0**.
It makes no claim of parity with Icarus beyond that list, and it is not a test-count
percentage.

At P1 exit (`241e6aaf`), 186 of the 188 fixed probes were evaluated. The two exclusions were the
`wire real` extension and a frontend timeout on `dense_udp_coverage`.
[Linux results](docs/measurements/2026-11-14-wsl2/icarus13-closed-exit-linux-241e6aaf.json) · [macOS results](docs/measurements/2026-11-14/icarus13-closed-exit-macos-241e6aaf.json)

The November 19 dev run with slang `e81bcd25` passed `dense_udp_coverage`. It evaluated **187 of 188**
probes against Icarus 13.0, with `real_net` excluded, zero required gaps and zero independent failures.
The 25 differences between Icarus output and the recorded expectations were unchanged.
[Pin comparison](docs/measurements/2026-11-19/slang-e81bcd25-probes.json) · [Grounds for the 25 differences](docs/notes/p1-reference-mismatch-grounds.md)

The separate [VPI/queue follow-up](docs/notes/vpi-packed-bit-values.md) fixes
unsigned packed-bit value handling and records two further queue-implicit
execution gaps outside this inventory.

The [first VPI execution subset](docs/notes/vpi-execution.md) now supports explicit
`--vpi=<file>` loading, registered tasks/functions, static numeric reflection,
variable writes/force/release and supported callbacks in tier 1.
[Release result values](docs/notes/vpi-release-results.md) are returned in the requested format.
[Automatic value formats](docs/notes/vpi-object-value-formats.md) now distinguish
declared scalars, integers, reals and packed vectors in reads, callbacks and release.
[Whole automatic integral arguments](docs/notes/vpi-argument-declarations.md) retain
declared bounds and scalar/vector metadata for bit reads. Immediate writes require a writable binding.
Saved views retain their original activation and reject access after it ends.
[VPI deposits](docs/spec/VPI_SPEC.md#values-delay-modes-and-scheduled-events-p56-slice-2) can update a writable net immediately or after a delay.
To update one bit, obtain a `vpiNetBit` with `vpi_handle_by_index`.
Net selects passed as system task arguments are read-only. [Whole-net force and release](docs/notes/vpi-net-write-execution.md)
share ownership with HDL and support callback reentry. The VPI subset used by cocotb 2.1.0 runs since P5.

The [first scalar specify subset](docs/notes/specify-execution.md) executes module
paths with twelve-transition delays, input-time selection, default inertial filtering
and force continuation. [Simple state-dependent `if`/`ifnone` paths](docs/notes/specify-state-execution.md)
now select conditions at functional arrival. Vector and conditional edge-sensitive
paths, pulse control, timing checks and `$sdf_annotate` run since P6; passive paths remain work.

Remaining work includes VPI beyond the documented subsets, the remaining
specify forms, some `%p` storage forms, object-dependent static observers,
property NBA targets, implicit sensitivity and container/event combinations,
and remaining port/force, input and selection combinations documented in
[P1 Support](docs/P1_SUPPORT.md). Eligible static partial inout ports use [physical identity](docs/notes/partial-inout-port-execution.md). [Source pattern formatting](docs/notes/source-pattern-formatting.md) now connects
the [shared renderer](docs/GLOSSARY.md#shared-renderer)/SIR path. [Captured strength `%v` and registered-net force/release](docs/notes/strength-format-execution.md) now use the complete interval and existing per-bit owners. [Native FST output](docs/notes/fst-execution.md) now runs through `--wave=<file>.fst`, sharing VCD selection/timing and dump controls. Its soft compressed-block size limit can exceed the requested final byte size.

Comparison work must map the necessary standard subset, extensions and external
interfaces separately. Deferred extensions and broader `with`/string streaming
targets or event assignment retain their documented decisions.

### P1 exit criteria

[TEST_SUITE](docs/spec/TEST_SUITE.md) and [P1_SCOPE](docs/spec/P1_SCOPE.md)
are authoritative. **Support for Icarus Verilog's `wire real` extension is not a
mandatory P1 condition. Cases with a confirmed dependency on this extension do
not prevent P1 completion when unsupported.** Standard `real` features retain
their existing scope; crashes, hangs and internal errors remain failures. See
the [classification and evidence](docs/notes/p1-wire-real-exception.md).
Recorded pass-rate, mandatory-test and seven-night fuzz
gates have evidence of success. Their dates, populations and reference builds
are in [Recorded validation counts](docs/VALIDATION_COUNTS.md).
The final [M8](docs/GLOSSARY.md#m8) assessment reconciled the target revision's comparisons on both
operating systems, mandatory tests and the preceding seven formal nightly fuzz runs.
The 145 human checks are scheduled for P7 or later.

#### Progress against the exit criteria

**P1 is complete.** Every row was measured at `241e6aaf`, the revision the
maintainer chose, and on 2026-11-15 the maintainer judged the conditions met. Historical gates are recorded in
[counts.json](docs/counts.json) and [Recorded validation counts](docs/VALIDATION_COUNTS.md).
The [M8 report](docs/notes/p1-m8-report.md) gathers the evidence.

| Criterion | Evidence at P1 exit | Status |
| --- | --- | --- |
| At least as many passes as the pinned Icarus build on sv-tests simulation tests, on both Linux and macOS | Of 344 tests: Linux kirimasim 253 / Icarus 211; macOS kirimasim 253 / Icarus 210 (the scheduled nightly of 2026-11-14 UTC at `241e6aaf`). Criterion reference: Icarus 14.0 devel `04cc493` | Met at `241e6aaf` |
| At least 90% of the fixed 1,466-entry own RTL population | 1,456 pass (99.3%); 10 unsupported, at `241e6aaf` on macOS and Linux and in its nightly. The frozen population is unchanged | Met at `241e6aaf` |
| All P1-mandatory tests pass, with the specified later-phase exclusion | The [required list](docs/spec/TEST_SUITE.md#list-of-required-tests) all passes among the 13,858 dev tests at `241e6aaf` on Linux and macOS, and its CI passed every job. `cb/input_sample_1step` passed. P5.2 added the deferred [`context_resume_thread`](tests/context/dpi_resume_thread.cpp) test. | Met at `241e6aaf` |
| No fast-value/reference disagreement in seven consecutive formal nightly fuzz runs at 100 times the rounds | 19 scheduled nights through 2026-11-14 (UTC) without a difference, the last at `241e6aaf`; the latest seven read | Met at `241e6aaf` |
| The fixed list of 188 probes against Icarus Verilog 13.0, with `real_net` and `dense_udp_coverage` out of scope by source hash | Comparisons at `241e6aaf` on [Linux](docs/measurements/2026-11-14-wsl2/icarus13-closed-exit-linux-241e6aaf.json) and [macOS](docs/measurements/2026-11-14/icarus13-closed-exit-macos-241e6aaf.json), with the check of the list: exit 0 on both. The other 186 show no required-scope gap, with the same 25 reference mismatches | Met (judged 2026-11-15) |
| The mechanisms of the closed list pass their matrices and are described in [P1 Support](docs/P1_SUPPORT.md) | The matrices pass in CI; [the evidence is listed](docs/notes/p1-m8-report.md#named-mechanisms) | Met (judged 2026-11-15) |
| A stated ground for each of the 25 reference mismatches | [Written down](docs/notes/p1-reference-mismatch-grounds.md) and approved on 2026-11-07 | Met (judged 2026-11-15) |
| Human review of 145 checks ([TEST_SUITE](docs/spec/TEST_SUITE.md)) | 0 of 145 completed by people at P1 exit. An AI pre-review was prepared for the maintainer. | P7 or later |

These rows are separate conditions, not equally weighted units of language
completion, and they define no P1 completion percentage.
The M8 judgment was made on 2026-11-15, from the measurements at `241e6aaf`
gathered in the [M8 report](docs/notes/p1-m8-report.md). This update does not remeasure the
Icarus 14.0 feature inventory.

### Test results

CTest entries, fixed populations and feature probes count different units, so read the
[counting FAQ](docs/FAQ.md#why-do-probe-ctest-and-population-counts-differ) before
comparing their totals.

<!-- counts:begin -->
<!-- Written by tools/readme_counts.py from docs/counts.json; do not edit by hand. -->

The recorded dev run has **25,786 / 25,786 tests passing**, 0 skipped and 0 failed. It contains 1,738 unit tests, 23,402 suite cases (442 generators), 442 tool tests, 31 SIR-dump tests, 28 Context tests and 145 CLI/event-count tests. People have completed 0 of the 145 human checks scheduled for P7 or later (TEST_SUITE.md, "Sampling by people").
<!-- counts:end -->

The dev count above comes from the [2026-12-17 local checks](docs/VALIDATION.md#p7-checks) at `8ebbc67a0c9c`. External suites have separate totals.

- [sv-tests](docs/VALIDATION_COUNTS.md) on 2026-12-19 passed 269 of 344 tests on each of Linux and macOS.
- The [UVM 2020.3.2 nightly run](https://github.com/kurochan001/kirimasim-uvm-tests/blob/5a58097a7837917db97dfefd4899d87418aa3cdd/README.md) on 2026-12-17 (kirimasim `00e538d1`, suite `6be5a23`, DPI disabled) matched **2,277 of 2,826 expectations (80.6%)**, including 2,178 matching runs and 99 expected rejections. The suite attributed 314 mismatches to the library implementation and 65 to differences in interpretation. The 170 unsupported cases include 61 requiring DPI. See the [latest nightly results](https://github.com/kurochan001/kirimasim-uvm-tests/blob/results/README.md) for classifications and run settings.

Release has one additional default event-limit test. Full local CI checks
dev/release/ASan/UBSan plus static rules, formatting and clang-tidy (LLVM 23)
before every push; [Recorded validation counts](docs/VALIDATION_COUNTS.md) keeps
dated runs on each machine. The suite has no skip entries.
These results are distinct from dated external
comparisons. [Validation](docs/VALIDATION.md) explains reproduction and limits;
it also covers original/mixed fuzz seeds and corpus carry-over with current-binary replay.
[Benchmarks](docs/BENCHMARKS.md) holds dated speed/memory results and conditions.
[Project size](docs/PROJECT_SIZE.md) records the lines of code, tests and documents at a dated commit.

## Building

Requirements: CMake 3.28+, Ninja, Python 3.10+, `make` for libffi, and a C++23 compiler:
GCC 13+; Clang 18+ with libc++ 18+, or Clang 19+ with libstdc++ 13+;
or Apple clang 17+ (Xcode 26). Clang 17/18 with libstdc++ cannot build slang
as C++23. Linux and macOS are supported build platforms.

The first configure downloads pinned versions of slang, GoogleTest, standalone libfst, Z3 and libffi 3.8.2 (for DPI-C).
To omit the constraint solver, configure with `-DKIRIMASIM_WITH_Z3=OFF`; to omit libffi, `-DKIRIMASIM_WITH_DPI=OFF`.
FST dependency preparation also requires zlib/bzip2 development libraries
(`zlib1g-dev libbz2-dev` on Debian/Ubuntu; the Command Line Tools SDK on macOS).
Meson, GTKWave, GLib and separate LZ4 are unnecessary.
See the [User Manual](docs/USER_MANUAL.md#build-and-version) for setup and presets.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Each preset writes to `build/<preset>/`. Other presets are `release`, `asan`,
`ubsan`, `tsan` and `fuzz`; the [Development Guide](docs/DEVELOPMENT.md)
describes their checks and the required pre-push `tools/local_ci.py` run.

Binary archives for Linux x86-64 (glibc 2.38 or later) and macOS 14 or later (arm64) are available from 0.6.2. Each archive includes
`bin/kirimasim`, `include/svdpi.h`, the counter example, `LICENSE` and
`THIRD_PARTY_NOTICES.md` (D1). The VM runs from an archive without a compiler;
`--tier=native` needs a C++20 compiler named `c++`, or one given by `--cxx=`.
`kirimasim lib-create` needs a source build. A GitHub Actions workflow can
install an archive with the setup action in `setup/`
([User Manual](docs/USER_MANUAL.md#use-a-release-in-ci)).

## Usage

```sh
build/dev/src/driver/kirimasim [options] <file>... [+plusarg]...
build/dev/src/driver/kirimasim --load-sir=<file> [simulation options] [+plusarg]...
build/dev/src/driver/kirimasim parse [options] <file>...
build/dev/src/driver/kirimasim inspect [input options] <file>... [--instance=<path>] [--depth=<n>|all] [--format=text|json]
build/dev/src/driver/kirimasim lib-create [options] --top=<name> --out-dir=<dir> <file>...
build/dev/src/driver/kirimasim --help
build/dev/src/driver/kirimasim --version
```

`inspect` displays the top instances without starting simulation. Use `--depth=all --format=json` for ports and parameters throughout the hierarchy. [Example](docs/notes/p8-m1-proposal.md#implementation)

[`lib-create`](docs/spec/CLI.md) builds a DPI-C library and an SV wrapper for one top module. It supports `--tier=vm` and `--tier=native` and requires a source build of kirimasim.

Run the supplied counter testbench from the repository root:

```sh
build/dev/src/driver/kirimasim --top=tb \
  -Idocs/examples/user_manual/include -DCOUNTER_WIDTH=8 \
  -y docs/examples/user_manual docs/examples/user_manual/tb.sv +cycles=6
```

Design stdout starts with `width=8 cycles=6` and ends with `t=70 ns q=6`.
`-I` searches includes, `-y` searches module libraries, `-D` sets a compile-time
macro and `+cycles=6` is read by the design at runtime. Bare `-DNAME` means `1`.
The simulator's own messages go to stderr.

**Generate, compile, and run in one command.** `--tier=native` generates C++ for eligible RTL, compiles it with `c++`, and runs the simulation. Other processes run on the VM.

```sh
build/dev/src/driver/kirimasim --tier=native bench/comb_chain.sv
```

**Choose where to keep the generated files.** The cache location is optional. To keep the counter’s C++ and compiled modules under `build/native-cache`, run

```sh
build/dev/src/driver/kirimasim --tier=native --cache-dir=build/native-cache \
  --top=tb -DCOUNTER_WIDTH=8 -f docs/examples/user_manual/files.f +cycles=6
```

**Read the generated C++.** After the simulation, list its source files and open a `model.cpp` in your editor.

```sh
find build/native-cache -name model.cpp -print
```

For a quick, one-off test, start with the default VM. For longer or repeated simulations, compare native execution with the VM using your own workload. [Choosing an execution tier](docs/USER_MANUAL.md#native-workflow)

You can save the same counter in SIR format 1 and supply `+cycles` when you run it.

```sh
build/dev/src/driver/kirimasim --dump-sir=1 --top=tb -DCOUNTER_WIDTH=8 -f docs/examples/user_manual/files.f > build/counter.sir
build/dev/src/driver/kirimasim --load-sir=build/counter.sir +cycles=6
```

Bare `--dump-sir` prints diagnostic format 0 for inspecting the design.

Common controls include `--top`, `--timescale`, `--single-unit`, `--seed`,
`--max-time`, `--max-wall-time`, `--max-procs`, `--init-values`, `--cond-x`,
`--report-pulses`, `--bounds-check`, `--wave=<file>.vcd`, `--dump-sir` and
`--stats=json`.
For exact defaults, supported forms and exit codes, use the
[Reference Manual](docs/REFERENCE_MANUAL.md); for a failing design, use
[Debugging](docs/DEBUGGING.md).

## How it works

[![Source or saved SIR run through the VM or generated C++ on the same kernel.](docs/diagrams/execution-tiers.svg)](docs/ARCHITECTURE.md#pipeline)

The kernel owns scheduling and value operations; all tiers share it.
`valsem` supplies independent reference value semantics. Mechanism matrices,
compiled negative controls, reference comparisons, fuzzing, sanitizers and static
checks validate the implementation. See [Architecture](docs/ARCHITECTURE.md)
and [Validation](docs/VALIDATION.md).

## Simulation speed

**[P7 exit series](docs/measurements/2026-12-19/p7-exit/README.md) · December 19, 2026.** On an Apple M5 Max, four-state native Ibex ran at **4.98× Icarus**. Two-state native reached **1.0416%** of single-threaded Verilator on Ibex and **0.4010%** on CVA6. The fixed 25 workloads averaged 1.230× the VM speed (geometric mean). SPI with UVM 2020.3.2 took 0.635–0.669 s from source and 0.343–0.398 s from saved SIR per test.

**CVA6 over 1,051,805 cycles.** The number of threads made no difference: the medians for 1 to 8 threads lie between 211.8 and 213.1 s. For a queue of independent tests with four simulation threads available, running four separate processes gave the highest throughput.

[![1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h.](docs/diagrams/p7-cva6-exit.svg)](docs/measurements/2026-12-19/p7-exit/README.md)

<details>
<summary>Earlier measurements and comparisons</summary>

**CoreMark on CVA6 and Ibex (2026-12-13).** On the CVA6 synthesis view, two-state native time fell from **327.69 s to 228.43 s** (30.29% less) when eligible members of feedback loops began running as generated C++. The share of island evaluations in generated code rose from 51.16% to 91.56%.

| Two-state native | Before (`ea3dbd31`) | After (`1dfb0c6b`) | Verilator 5.054, one thread | After, relative to Verilator |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 327.69 s | 228.43 s | 0.8657 s | **0.3790%** |
| Ibex | 9.89 s | 9.60 s | 0.1023 s | **1.0655%** |

These are medians of five warm runs. Ibex already ran every island member in generated code. Its timing ranges overlapped and instructions per cycle barely changed. [Measurements and four-state Ibex results](docs/BENCHMARKS.md#p15-coremark-2026-12-13)

**CVA6 speed by thread count (2026-12-17).** One thread was fastest over the first 20,000 CoreMark cycles in two-state native mode. On an Apple M5 Max, the median of five runs was **4.472 s with one thread** and **4.800 s with eight threads**. All 40 runs produced identical output. [Measurements and data](docs/measurements/2026-12-17/p7-cva6-threads/README.md)

[![CVA6 over 20,000 cycles. With two to eight threads, speed ranged from 0.932× to 0.950× that of one thread.](docs/diagrams/p7-cva6-threads-short.svg)](docs/measurements/2026-12-17/p7-cva6-threads/README.md)

<details>
<summary>Full CoreMark run on CVA6 (1,051,805 cycles, exploratory)</summary>

We ran each thread count once. Host load exceeded the limit at the start of every run, so these times cannot isolate the effect of thread count.

[![Exploratory CVA6 runs under high load. One thread took 298.9 s and eight threads took 366.1 s.](docs/diagrams/p7-cva6-threads.svg)](docs/measurements/2026-12-17/p7-cva6-threads/README.md)

</details>

**SPI UVM regression (2026-12-17).** On an Apple M5 Max, all five `spi_avip` tests produced identical output from source and saved SIR at `8ebbc67a0c9c`. Median times were **0.620–0.652 s from source** and **0.299–0.332 s from saved SIR**. Saving once took 0.569 s. The ten medians were 0.681–0.724× the corresponding [December 12 W5 times](docs/BENCHMARKS.md#p7-spi-avip). [Measurements and coverage costs](docs/BENCHMARKS.md#p7-g6)

**Ibex / CoreMark (2026-12-12).** We tested seven configurations on an Apple M5 Max, including kirimasim [`2e638711`](https://github.com/kurochan001/kirimasim/commit/2e6387111581c5741685d76d24c0697f3fd941fc) and the Xezim 0.11.7 development build [`d79a26a4`](https://github.com/aionhw/xezim/commit/d79a26a4fd0fb48aadbe785d97dae6566129713f). All seven matched the five CRCs and finished at cycle 433,198.

- **Four-state.** Xezim took **4.7916 s** and kirimasim native took **9.6961 s**. Xezim ran at 2.02× native speed. Native ran at 2.35× the speed of the default VM and 4.99× the speed of Icarus Verilog 14.0 devel.
- **Two-state.** kirimasim native reached **1.065%** of single-threaded Verilator 5.054 speed.

[![Median wall time for one CoreMark iteration on Ibex. Four-state results were Xezim 0.11.7 dev 4.7916 s, kirimasim native 9.6961 s, kirimasim VM 22.7817 s, Icarus 14.0 devel 48.4059 s. Two-state results were Verilator 5.054 0.1015 s, kirimasim native 9.5343 s, kirimasim VM 23.0442 s.](docs/diagrams/ibex-coremark-2026-12-12.svg)](docs/BENCHMARKS.md#p7-ibex-2026-12-12)

Times are medians of seven runs per configuration, from process start to exit with the models built in advance. [Method and times for each engine](docs/BENCHMARKS.md#p7-ibex-2026-12-12)

**25 fixed workloads (four-state, 2026-12-12).** We used the difference between the median times at the full iteration count and at one iteration, with five runs each. Speeds are geometric means relative to the reference in each row. Native called generated C++ on 14 of 25 workloads. Xezim did not match the expected output on `gate_udp`, so we excluded that workload from its comparison.

| Four-state reference | Matched workloads | Native faster | Native speed | VM speed |
| --- | ---: | ---: | ---: | ---: |
| kirimasim VM | 25 | 22 | 1.24× | 1.00× |
| Icarus 14.0 devel | 25 | 25 | 2.75× | 2.22× |
| Xezim 0.11.7 dev | 24 | 19 | 3.94× | 3.18× |

[Per-workload chart and times](docs/BENCHMARKS.md#p7-daily-2026-12-12) · [Earlier results for the 25 workloads](docs/BENCHMARKS.md#v030-native-vm) · [Linux comparison with Lyra](docs/BENCHMARKS.md#ibex-coremark-linux-lyra-single-unit)

</details>

## Contributions

The project currently accepts **specification proposals and issues**, with
questions/early ideas in [Discussions](https://github.com/kurochan001/kirimasim/discussions).
Pull requests are disabled. See [CONTRIBUTING](CONTRIBUTING.md),
[Code of Conduct](CODE_OF_CONDUCT.md) and [Security](SECURITY.md).
Commercial simulator results are not used or accepted; see the
[comparison policy](docs/FAQ.md#do-you-check-against-commercial-simulators).

## Documentation

Public prose documents have complete English/Japanese versions, including
CHANGELOG, dated audits and public report drafts. English is authoritative
where versions differ. Code, raw diagnostics, machine-readable evidence and
the canonical license retain their original identifiers/text; bilingual guides
explain them. Private untracked handoffs/drafts are outside the public set.

Start with the [Documentation Guide](docs/README.md),
[Glossary](docs/GLOSSARY.md) or [FAQ](docs/FAQ.md).
The [support inventory](docs/P1_SUPPORT.md) describes current behavior;
[specifications](docs/spec/) define approved contracts;
[CHANGELOG](CHANGELOG.md) and [Status History](docs/STATUS_HISTORY.md) retain
changes and older checkpoints. The [previous README](docs/history/README_2026-11-01.md)
keeps removed chronology, comparison tables and performance evidence.

## License

Apache License 2.0 with LLVM Exceptions (`Apache-2.0 WITH LLVM-exception`):
see [LICENSE](LICENSE), its [bilingual reading copies](LICENSE.md), and [Third-party notices](THIRD_PARTY_NOTICES.md).
Files use this license unless stated otherwise. “The kirimasim Authors” refers
to the contributors recorded in the commit history.
