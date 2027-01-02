# kirimasim

We use AI to assist development. People decide specifications and acceptance. [AI policy](AI_POLICY.md)

[日本語](README.ja.md)

[User manual](docs/USER_MANUAL.md) · [Reference manual](docs/REFERENCE_MANUAL.md) · [Documentation guide](docs/README.md) · [Glossary](docs/GLOSSARY.md) · [FAQ](docs/FAQ.md)

[![CI](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml?query=branch%3Amain)
[![Nightly](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml?query=branch%3Amain)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](#building)
[![Linux](https://img.shields.io/badge/OS-Linux-FCC624?logo=linux&logoColor=black)](#building)
[![macOS](https://img.shields.io/badge/OS-macOS-000000?logo=apple&logoColor=white)](#building)
[![License: Apache-2.0 WITH LLVM-exception](https://img.shields.io/badge/license-Apache--2.0%20WITH%20LLVM--exception-blue)](LICENSE)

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

## Project overview

kirimasim is an open-source SystemVerilog simulator in early development.
It aims to preserve four-state values (0, 1, X, Z) by default and the full
IEEE 1800-2023 time-slot scheduling algorithm, while pursuing practical speed.
AI assists implementation; people approve specifications, test expectations
and reviews under the [AI policy](docs/spec/AI_POLICY.md).

[Latest release 0.7.6](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.6) · [P15 and P16 complete](#current-status) · [Related repositories and kirima-meta](#related-repositories)

**Release 0.7.6 (2027-01-01)** groups simulation errors by location, includes a [coverage merge tool](docs/USER_MANUAL.md#merge-coverage) and supports random variables wider than 64 bits. [Binary archives and installation](docs/USER_MANUAL.md#build-and-version)

[P7 exit record](docs/notes/p7-exit.md) · [Changelog](CHANGELOG.md) · [Test results](#test-results) · [Simulation speed](#simulation-speed)

[![P0–P7, P15 and P16 are complete. Version 0.7.6 adds coverage merging, error reports grouped by location, wider random variables and library maps. External UVM timing remains pending.](docs/diagrams/development-progress.svg)](#current-status)

<details>
<summary>P2–P6 milestones through 0.6.1</summary>

**P2 is complete on `main` (2026-11-22, commit `c8eb34ee`).**
You can save a verified design in SIR format 1 and simulate it again without reading the SystemVerilog source.
All 1,466 designs in the fixed test population met the same expectations when run from source and from saved SIR.
All 23 local CI checks passed at P2 exit.
[Save and run an example](#usage) · [P2 exit results](docs/notes/p2-runtime-review.md#p2-exit-checks)

**P3 is complete in 0.3.0.** Native Ibex/CoreMark reached **5.73×** Icarus speed in four-state mode and **1.018%** of single-threaded Verilator speed in two-state mode. Normal simulation uses the four-state VM with static islands enabled. Use `--tier=native` to compile eligible RTL to C++ or `--disable-pass=islands` to disable islands. [P3 exit measurements](docs/BENCHMARKS.md#p3-performance-targets)

**P4 is complete in 0.4.0 (judged on 2026-12-01 at `d7700a67`).** In native mode, generated C++ and the VM call each other across delays and event waits, and each entry of a body that waits runs on the tier that supports it. An eligible static island runs as one fused generated batch; observers, forces and VPI keep the ordinary path. Native Ibex/CoreMark took **0.978×** the P4 entry build's time in four-state mode, within the 1.05× limit, and reached **1.083%** of single-threaded Verilator speed in two-state mode, below the 1.40% target, which [0.7.3 reached](docs/BENCHMARKS.md#ibex-2026-12-26). [P4 exit record](docs/notes/p4-exit.md)

**P5 is complete in 0.5.0 (judged on 2026-12-05 at `7ce341c4`).** kirimasim runs testbenches: the Accellera UVM 2020.3.1 library, whose 31 short-set tests of kirimasim-uvm-tests match at seeds 1 and 73 on both tiers on macOS and Linux arm64; DPI-C imports and exports, with import tasks that wait; constrained randomization, solved by Z3; concurrent assertions on one clock; clocking blocks and virtual interfaces; functional coverage with a coverage file that merges; and the VPI that cocotb 2.1.0 uses. [P5 exit record](docs/notes/p5-exit.md) · [P5 plan](docs/notes/p5-plan.md)

**P6 is complete in 0.6.0 (judged on 2026-12-06, after M8, the last milestone of its timing plan).** kirimasim runs `trireg` nets and `alias`, module paths of every form with pulse control, the twelve timing checks with negative limits, VPI for module paths and timing checks, and `$sdf_annotate`. A netlist of 358 IHP sg13g2 cells, with an SDF file from OpenSTA and its timing checks, matches its RTL for 20,000 cycles on both tiers, with the same checksum as Icarus 13.0. The parallel execution part of P6 moved to P7; its embedding plan moved with it and returned to P6 on 2026-12-07. [Acceptance record](docs/notes/p6-acceptance-execution.md) · [P6 timing plan](docs/notes/p6-timing-plan.md)

**P6's embedding plan is complete in 0.6.1 (its five milestones met their exits by 2026-12-07).** `kirimasim lib-create` makes a DPI-C library of a design: a header, a shared and a static library, and a wrapper module that a SystemVerilog host compiles in place of the design's top. kirimasim and Verilator 5.054 run the library as hosts, and each instance writes its waveforms to a file of its own. On Ibex CoreMark, the library inside Verilator takes within 0.4 s of kirimasim's direct run of the same tier. [Embedding plan](docs/notes/p6-embedding-plan.md) · [M4 record with Ibex](docs/notes/p6-embedding-m4-execution.md)

</details>

The front end uses the [slang](https://github.com/MikePopoloski/slang) parser and elaborator.
The [patch ledger](docs/notes/slang-patches.md) lists the 88 fixes in the pinned fork and the status of each upstream report.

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

[kirima-meta](https://github.com/kurochan001/kirima-meta) tracks revisions across 22 repositories, including kirimasim.
To use kirimasim on its own, follow the [build instructions](#building) in this repository.

To reproduce the recorded revisions locally, run `python3 scripts/meta.py sync --locked --ref kirimasim-riscv-soc=origin/main` from the root of kirima-meta.
[Baseline `2027.01.0`](https://github.com/kurochan001/kirima-meta/blob/4bb1ab3535e875f4c36bc4b27648167046c77111/manifest.lock.json) records 21 of them and awaits integration testing. kirimasim-riscv-soc, added on 2027-01-02, will join the next baseline, so `--ref` fetches its latest `main`.
The [kirima-meta overview](https://github.com/kurochan001/kirima-meta/blob/main/docs/repositories.en.md) lists the stage of each repository and the file formats they exchange.
[Revisions run together](docs/COMPATIBILITY.md) lists the combinations we have tested.

![The teal outline contains the 22 repositories managed by kirima-meta. kirimasim, in the center, uses the slang fork as its front end, and kirima-lint checks RTL and testbenches with the same fork. The tests, RTL examples and benchmarks, and kirimasim-regress, run kirimasim, and kirima-uvm is compared with the official library through kirimasim-uvm-tests. On the right, kirimasim-formal-tests checks the two formal checkers against shared expectations and replays counterexamples in kirimasim, and kirimasim-unr uses both checkers and reads the result and coverage files of kirimasim. kirima-db stores the results of runs, regressions, formal checks and kirimasim-unr. Below, kirimasim loads kirimasim-ams through VPI, which calls the C API of kirimaspice; FMI integration is planned. kirimasim-vscode and kirimasim-uvm-builder create projects from kirimasim-uvm-template, and kirimasim-uvm-ddr was made from it. Beside it, kirimasim-riscv-soc runs FreeRTOS, xv6 and Linux on RISC-V SoCs in kirimasim, without the template. Upstream slang and InFormal are outside the outline.](docs/diagrams/related-repositories.svg)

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

`kirima-meta` also manages these eleven repositories for static checks, formal verification, stored results, VS Code, UVM and RISC-V SoCs.

| Repository | Role |
| --- | --- |
| [kirima-lint](https://github.com/kurochan001/kirima-lint) | Finds code in RTL and testbenches that may not do what its author meant, before any simulation. It is built on the slang fork. |
| [kirimasim-formal](https://github.com/kurochan001/kirimasim-formal) | An InFormal fork that checks `assert` and `cover` on synchronous RTL up to a specified depth. |
| [kirimasim-formal-native](https://github.com/kurochan001/kirimasim-formal-native) | An independent bounded model checker using slang and Z3. |
| [kirimasim-formal-tests](https://github.com/kurochan001/kirimasim-formal-tests) | Checks both tools against shared expectations and replays counterexamples in kirimasim. |
| [kirima-db](https://github.com/kurochan001/kirima-db) | Collects the saved results of runs, regressions, formal checks and kirimasim-unr in `.ksdb` databases, for the investigation of failures. |
| [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) | A VS Code extension whose stages V0 to V2 are accepted. It runs simulations and formal checks, displays saved simulation, formal, coverage, UNR and regression results, and opens waveforms in Surfer. It draws [schematics of single modules](docs/notes/p14-m1-measurements.md), the first part of the integrated debugger (P14). |
| [kirimasim-uvm-template](https://github.com/kurochan001/kirimasim-uvm-template) | A template of a UVM verification environment for blocks of an SoC, from the verification plan to sign-off, using kirimasim and the tools around it. The environment of its example design, a small DMA engine, runs on the pinned kirimasim 0.7.4. The current version is the 0.0.0 prerelease. |
| [kirimasim-uvm-builder](https://github.com/kurochan001/kirimasim-uvm-builder) | An offline page that builds a UVM project kit in the browser alone: a ZIP with example RTL, a self-checking UVM test, VS Code tasks and a run guide. It creates projects from kirimasim-uvm-template, and its CI uses the kirimasim 0.7.1 release. |
| [kirimasim-uvm-ddr](https://github.com/kurochan001/kirimasim-uvm-ddr) | A UVM environment for a DDR4 memory controller with an AXI4 port. It was made from kirimasim-uvm-template to find what the kirimasim tools lack in realistic work, and is in progress on the pinned kirimasim 0.7.5. |
| [kirimasim-riscv-soc](https://github.com/kurochan001/kirimasim-riscv-soc) | An example that runs operating systems on RISC-V SoCs in kirimasim, to exercise the tools at CPU and OS scale: FreeRTOS on Ibex (RV32), and xv6 and Linux on CVA6 (RV64). FreeRTOS runs its tasks, the xv6 kernel prints its boot banner, and Linux has reached its first kernel instruction. The shells of xv6 and Linux are not yet confirmed. |
| [kirima-uvm](https://github.com/kurochan001/kirima-uvm) | A SystemVerilog UVM library based on Accellera UVM 2020.3.2 that aims to improve IEEE 1800.2-2020 conformance and simulation speed. A compatible mode behaves like the official library, and a fix mode follows the standard more closely. Fixes are in progress, and there is no release yet. |

## Phases

A phase groups development goals, while an execution tier describes how a design runs;
the [glossary](docs/GLOSSARY.md#execution-tier) explains why P1 uses tier 1 and P3 implements
tier 2.

<a id="p1-exit-scope-and-later-work"></a>
<a id="p1-exit-criteria"></a>
<a id="progress-against-the-exit-criteria"></a>

| Phase | Purpose | Status |
| --- | --- | --- |
| P0 | Build, CI, specifications and test groundwork | Complete |
| P1 | Front end, shared kernel and first execution tier. [Scope and exit criteria](docs/spec/P1_SCOPE.md) | Completed on 2026-11-15 at `241e6aaf`. [Icarus 13.0 comparison and exit results](docs/notes/p1-m8-report.md) |
| P2 | Finalize SIR v1 and the runtime boundary | Complete on 2026-11-22. [Exit results](docs/notes/p2-runtime-review.md#p2-exit-checks) |
| P3 | Tier 2 C++ generation and practical RTL performance targets | Complete in 0.3.0. [Exit measurements](docs/BENCHMARKS.md#p3-performance-targets) |
| P4 | Suspending VM/native calls, intermediate-signal observation, and fused static-island evaluation with direct slot access | Complete in 0.4.0. [Exit record](docs/notes/p4-exit.md). The two-state Ibex target was reached in 0.7.3, during [P15](docs/notes/p15-exit.md). P8 preparation proposed ([4a, 4b](docs/notes/p8-preparation.md#p4)) |
| P5 | Testbench milestones from minimal UVM through DPI-C, constrained randomization, concurrent SVA, functional coverage and remaining VPI | Complete in 0.5.0. [Exit record](docs/notes/p5-exit.md), with the forms left for later. The 145 human checks in [TEST_SUITE](docs/spec/TEST_SUITE.md) are scheduled for P7 or later. P8 preparation proposed ([5a–5e](docs/notes/p8-preparation.md#p5), including cocotb) |
| P6 | Switch-level modeling, timing and embedding | [Timing and SDF](docs/notes/p6-timing-plan.md) completed in 0.6.0. [Netlist acceptance](docs/notes/p6-acceptance-execution.md) passed on both tiers. [Embedding](docs/notes/p6-embedding-plan.md) shipped in 0.6.1 with `lib-create` and [per-instance waveforms](docs/notes/p6-embedding-m4-execution.md). |
| P7 | Testbench speed, RTL performance checks and parallel scaling | Complete in 0.7.0. [UVM W1–W5](docs/notes/p7-uvm-baseline.md), [parallel execution M0–M5](docs/notes/p6-parallel-execution-plan.md#implementation) and [exit results](docs/notes/p7-exit.md). External UVM timing is pending. |
| P8 | Design introspection: the design hierarchy and information about any instance, read without simulating, through `kirimasim inspect` JSON, a saved design database, VPI static objects and a Python library | [Plan](docs/notes/p8-design-introspection-plan.md) approved. M1 implements [`kirimasim inspect`](docs/spec/INTROSPECTION_SPEC.md). Saving a design database is planned for M1b |
| P9 | Simulation control from Python: pause and resume, run to a time, read and write values, force and release, and breakpoints, through a control protocol on a socket with a Python library made for scripts and for Python's interactive mode; no embedded interpreter | Proposed, not yet approved ([plan](docs/notes/p9-simulation-control-plan.md)). Takes over P8's access during simulation |
| P10 | Stable machine-readable outputs for regression tools: a result file per run, the JSON of coverage with a merge rule, and the design fingerprint. Running verification plans in parallel and writing Excel reports is the sister project [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | M1 has been in the releases since 0.4.0: `--result=<file>` and `--fail-on-error` ([result schema](docs/spec/CLI.md#28-the-result-file-approved-2026-11-29)). M2a adds code points to `kirimasim.coverage/1`. M2b came with P5.5. M3 remains a proposal ([plan](docs/notes/p10-regression-outputs-plan.md)) |
| P11 | Checkpoints for regression triage: save and restore a simulation, fast in-process snapshots, branches from one state with different forces, plusargs or seeds, and a per-slot state digest that finds where two runs first differ. The triage workflows are in [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | Proposed, not yet approved ([plan](docs/notes/p11-checkpoint-triage-plan.md)). Builds on P9's pause points |
| P12 | Code coverage of the design: lines and branches, toggles, expressions, and FSM states and transitions, counted for each instance with the same counts on every tier for a given schedule, and written to the coverage file of functional coverage (P5.5, P10 M2). Goals, exclusions, merging and reports are in [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | 0.6.2 includes [M1–M3](docs/notes/p12-code-coverage-plan.md). Line and branch counts passed [98 comparisons](docs/measurements/2026-12-13/p12-m2/summary.md). Toggle coverage counts bit transitions between settled time slots. 0.7.1 also counts [logical expression terms (M4) and FSM states and transitions (M5)](docs/USER_MANUAL.md#code-coverage). |
| P13 | Working with the Surfer waveform viewer: VCD and FST checked with the reader that Surfer uses, a Python client of its control protocol (WCP) that opens a waveform at a chosen time and signals, a viewer that follows a run paused through P9, and a live view through a bridge to the CXXRTL debug server protocol. kirimasim links nothing of Surfer and needs no viewer. [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) opens failures in Surfer for triage | Approved on 2026-11-30, not started ([plan](docs/notes/p13-waveform-viewer-plan.md)). Order: M1 right after P8 M1, M2 after P8 M3, M3 after P9 M5, M4 after M3 |
| P14 | Schematics, tracing and an integrated debug view in VS Code: schematics made from SIR, laid out by elkjs and drawn in a VS Code extension; drivers and loads, and cones of fan-in and fan-out; values from the waveform or a paused run annotated on the schematic and the source; cross-probing among the editor, the schematic and Surfer through WCP | Approved on 2026-12-23 ([plan](docs/notes/p14-integrated-debug-plan.md)). M0, a prototype, is measured ([results](docs/notes/p14-m0-measurements.md)). M1, schematics of single modules, is complete since 2026-12-26 ([results](docs/notes/p14-m1-measurements.md)) |
| P15 | Synchronous RTL with less event work: wider fused regions with clocked members and NBA runs across them, one kernel entry per clock edge where nothing outside can run or observe in between, compact generated bodies, and whole active ranges, each with results equal to the reference algorithm and the event path as fallback; aims to narrow the gap to Verilator on Ibex | **Complete** in 0.7.4 (judged on 2026-12-26; [exit record](docs/notes/p15-exit.md), [plan](docs/notes/p15-fewer-events-plan.md)). Native execution takes 74% fewer host instructions than 0.7.3 on Ibex, 79% fewer on CVA6 and 56% fewer over 28 small circuits. [How kirimasim became faster](docs/SPEEDUPS.md) explains the steps |
| P16 | Assertions on several clocks and the rest of the language: concurrent properties and sample histories on any clocking event, with the gating of `$past`; assertions in procedures, `expect` and the inferred clocking functions; `let` in every scope, events used as values and `wait_order`; checkers; sequences and properties on several clocks, with global clocking; asynchronous aborts and recursive properties; the remaining `randsequence` forms and `shuffle` | **Complete** in 0.7.4 (judged on 2026-12-24; [exit record](docs/notes/p16-exit.md) with the counts and the cost, [plan](docs/notes/p16-assertions-language-plan.md)). 0.7.1 and 0.7.2 have [M2](docs/notes/p16-m2-proposal.md), [M7](docs/notes/p16-m7-proposal.md) and a part of M1. 0.7.4 adds properties on [any clocking event](docs/P1_FEATURES.md#clocks-of-concurrent-properties) and on [several clocks](docs/P1_FEATURES.md#several-clocks), [assertions in procedures and `expect`](docs/P1_FEATURES.md#assertions-started-by-procedures), [checkers](docs/P1_FEATURES.md#checkers), and [`accept_on` and recursive properties](docs/P1_FEATURES.md#aborts-between-clock-edges-recursion-and-results-of-sequences) |
| P17 | Whole arrays and structures, and array methods: `map`, `item.index` in every `with` clause and the locators of associative arrays; unpacked array concatenation; assignment patterns as targets; bit-stream casts of unpacked structures and dynamic arrays; comparison of whole arrays | Approved on 2026-12-19 ([plan](docs/notes/unsupported-reduction-plan.md)). M1, the array methods ([result](docs/notes/p17-m1-proposal.md#result-2026-12-20)), M2, unpacked array concatenation ([result](docs/notes/p17-m2-proposal.md#result-2026-12-20)), M3, assignment patterns as targets ([result](docs/notes/p17-m3-proposal.md#result-2026-12-20)), M4, bit-stream casts ([result](docs/notes/p17-m4-proposal.md#result-2026-12-20)), and M5, whole arrays and structures wherever they are held ([result](docs/notes/p17-m5-proposal.md#result-2026-12-20)), are done. They followed P16 M2 and M7 and came before the rest of P16. When P17 was approved, 1,083 tests of kirimasim-tests stopped first at these forms. No exit record has been written yet |
| P18 | Test benches in native code: the busy methods, functions and tasks of a class-based test bench run as generated C++, with the results of the VM ([proposal](docs/notes/native-testbench-proposal.md)) | M0, the measurement of five long test benches, is done (2026-12-27): the interpreter took less than half of the time in each, so the kernel and the interpreter were made faster first: 1.8 times for test benches made of classes, up to 30 times for covergroups. [The results](docs/notes/native-testbench-m0-measurements.md) recommend more of this before generated code, and the maintainer decided on 2026-12-28 not to start M1 yet. M1 and the later milestones are not approved |
| P19 | [SIMD acceleration](docs/notes/p19-simd-plan.md) for operations and change detection within one signal, independent of C++26 | Proposed. M0 measures the VM and native code separately. Evaluation across instances needs a separate proposal |

The implemented virtual-interface subset is documented in [SIR_SPEC](docs/spec/SIR_SPEC.md).
The forms that P5 leaves for later are listed in its [exit record](docs/notes/p5-exit.md#left-for-later). The plans for Surfer integration (P13) and integrated debugging in VS Code (P14) are approved. VHDL and analog/mixed-signal
simulation are outside the current language targets.

DPI-C function imports accept scalar values, packed arguments and fixed-size arrays on both tiers. DPI-C imports pass fixed-size unpacked formals by a pointer to the first element and open formals by `svOpenArrayHandle`. On macOS and Linux, 20 open-array designs (ranks 1 to 4, five element kinds) each run on both tiers, from source and from saved SIR. For new checks, use UVM 2020.3.2. Set `--uvm-dpi` for command-line access, regular expressions and HDL reads, writes, force and release. [Reference manual](docs/REFERENCE_MANUAL.md#dpi-scalar-imports)

DPI-C tasks that return without suspending can pass packed data and open arrays and copy their outputs back to SV. With cocotb 2.1.0, all 60 runs per system agreed with Icarus 13.0 on clock, reset, memory, parameters and force/release values and times. [Verification record](docs/notes/p5-uvm-bringup.md#foreign-integration)

C can call an exported SystemVerilog function in the selected scope and receive scalar and packed outputs. Randomization applies `solve before` from active constraint blocks and diagnoses circular ordering. [Verification record](docs/notes/p5-uvm-bringup.md#exports-and-ordering)

A C `context` import task can call an exported SV task. On macOS arm64 and Linux x86-64 and arm64, the SV task can suspend on a delay, event control or `wait`. The C caller resumes when the SV task returns. [DPI-C support](docs/REFERENCE_MANUAL.md#dpi-scalar-imports)

Functional coverage supports `wildcard bins`, `ignore_bins` and `illegal_bins` and excludes empty bins from the coverage denominator. [Verification record](docs/notes/p5-uvm-bringup.md#coverage-and-export-tasks)

## Current status

<a id="status-2026-11-01"></a>

**P7 is complete in 0.7.0.** On 2026-12-14 the maintainer marked the [five UVM optimization tasks](docs/notes/p7-uvm-baseline.md) complete. W1 added timing by stage. W2 changed when the VM collects the heap. W3 skips the design digest for tables used only within a single VM run, and W4 speeds up analysis of subroutine writes. W5 raised the saved-SIR text and list storage limits to 256 MiB each. All five `spi_avip` tests now [run from saved SIR](#simulation-speed) with the same standard output as from source.

In the [exit measurements](docs/measurements/2026-12-19/p7-exit/README.md), all ten SPI timings met the limit with UVM 2020.3.2. The [name-table test](tests/context/run_name_table.py) found all 1,872 declarations across the fixed 25 workloads and Ibex in both modes. Two issues labelled `bug` were open at the start of the series, [#286](https://github.com/kurochan001/kirimasim/issues/286) and [#287](https://github.com/kurochan001/kirimasim/issues/287). Both are fixed in 0.7.1.

[External UVM timing](docs/measurements/2026-12-19/p7-exit/README.md#external-comparison-pending) is pending. Verilator 5.054 rejected two SPI sequence references. Xezim 0.11.7 dev matched the scoreboard but transferred different data at all four widths.

**Changes in 0.7.6** ([changelog](CHANGELOG.md))

- Use `error_places` in the simulation result file to find the first message, time and report count for each of up to 100 locations.
- [Merge coverage](docs/USER_MANUAL.md#merge-coverage) from several runs of the same design. Both archives include `merge_coverage.py`.
- Use arrays, queues, unpacked structures and class handles with `std::randomize`. See [test bench speedups](docs/SPEEDUPS.md#from-075-to-076).
- **When upgrading**, check for duplicate header names. `` `include "file" `` searches the working directory first, then `+incdir+` and `-I` paths in order, then the including file’s directory. A modport importing a method defined in another module needs a full prototype such as `modport m(import task send(input int n));`.

**Changes in 0.7.5**

- **Randomization.** `randomize()` with more than 16 random bits under constraints takes [100 to 1,600 times fewer instructions](docs/SPEEDUPS.md#random-values) for usual constraints, with the same values for a seed. Constraints can call functions and use arrays, and arrays and structures can be random.
- **Assertions.** Any event control can be the [clock of a property](docs/P1_FEATURES.md#clocks-of-concurrent-properties). Properties read elements of queues and associative arrays, select at run time and call functions that keep no state.
- **Language.** `ref` ports, `extern` tasks of interfaces, `process::suspend()`, objects in streams, class handles in event controls, associative arrays of arrays, and `@*` before statements that wait.
- **Covergroups and DPI-C.** Covergroups can extend one of a base class and sample at block events. DPI-C takes structures and arrays of strings.
- **VPI.** Attributes of every object, definitions of user-defined primitives, `ref` ports, how DPI-C routines are declared, and the default net type and configuration of an instance.
- **When upgrading,** check code that relied on these: an enumeration has the bounds of its base type in waveforms and VPI, a shallow copy has null for its embedded covergroup, a null covergroup handle ends the run with exit code 2, and a constraint with signed and unsigned operands of different widths follows the rules of expressions, so some seeds give other values.

**Changes in 0.7.4**

- **Speed.** With `--tier=native`, Ibex takes 74% fewer host instructions than in 0.7.3, CVA6 79% fewer and 28 small circuits 56% fewer in the geometric mean. [What was done, and whether your design gains](docs/SPEEDUPS.md). The first native build of a design takes longer. Netlists with path delays run much faster on both tiers.
- **Assertions.** Properties run on [any clocking event](docs/P1_FEATURES.md#clocks-of-concurrent-properties) and on [several clocks](docs/P1_FEATURES.md#several-clocks), in procedures, in `expect` and in [checkers](docs/P1_FEATURES.md#checkers), with `accept_on`, recursion and the global clock.
- **Language.** Tagged unions with pattern matching, unpacked unions, ports made of several signals, user-defined nettypes, `interconnect`, `std::weak_reference`, mailboxes without a type, and streaming of array ranges.
- **System tasks.** `$dumpports` and its relatives, the PLA tasks, the stochastic queues, and `$coverage_control` with the functions that read, save and merge code coverage.
- **VPI.** Applications can walk the statements, types, classes, constraints, assertions, connections and threads of a design, and get callbacks on statements and assertions.
- **When upgrading,** check VPI applications: an instance of an interface is a `vpiInterface` and not a `vpiModule`, a packed structure is a `vpiStructVar`, and the `obj` of a `cbForce` callback is the statement. Reading a member that the tag of a packed tagged union does not name ends the run. A violated `unique` or `priority` can be reported once where it was reported twice in one time step.

**Changes in 0.7.3**

- The macOS archive holds an executable built with [ThinLTO and a recorded profile](docs/notes/release-pgo-proposal.md). It takes 7% to 24% fewer host instructions on 28 benchmark circuits, and on Ibex CoreMark 9% fewer with `--tier=native` and 14% fewer on the VM.
- `-G<name>=<value>` overrides a parameter of the top modules from the command line.
- `obj.randomize(a, b)` randomizes only the properties it names, and `randc` properties can have up to 16 bits.
- Associative arrays take assignment patterns with a `default` and print with `%p`.
- With `--state=2`, `$isunknown`, `===` and `case` no longer take known values for x or z.

**Changes in 0.7.2**

- With `--tier=native`, `always_comb`, `always @*` and continuous assignments of a static island run in shared generated functions. [Ibex CoreMark](#simulation-speed) takes 35% fewer host instructions than in 0.7.1. The first native build of a design takes longer, 24.0 s instead of 16.7 s for CVA6.
- When upgrading, check designs with races. `always @*` now runs inside static islands, so intermediate values within one time step can differ.
- VPI applications can read and write arrays, inspect callbacks and system task registrations, and share multichannel files with `$fopen`.
- DPI-C imports accept fixed-size unpacked formals, also from dynamic arrays and queues.
- Concurrent assertions can sample run-time selects and fixed arrays and call pure integral functions.
- The archives add `unr-targets`, which writes tables for [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr).

**Changes in 0.7.1** ([changelog](CHANGELOG.md))

- Measure [logical terms and FSM states and transitions](docs/USER_MANUAL.md#code-coverage) with `--code-coverage=expression,fsm`. Use `--coverage-root` to set the base directory for source paths.
- Use a gate on `$past`, lists of clocking events and clocking inputs that sample integral expressions. Concurrent properties still require one clock.
- Use nonblocking assignments to numeric object properties and pass elements of fixed rows in queues and dynamic arrays by reference.
- Check [DPI time queries](docs/REFERENCE_MANUAL.md#dpi-scalar-imports) and [VPI object identity](docs/REFERENCE_MANUAL.md#traversing-vpi-scopes).
- When upgrading, check calls to `std::randomize`. A nonstandard argument now produces an error by default.

**Changes in 0.7.0** ([changelog](CHANGELOG.md))

- A class property can hold a fixed array of containers. A call such as `obj.pool[port].push_back(pkt)` updates the selected queue ([#227](https://github.com/kurochan001/kirimasim/issues/227)).
- Designs with class objects can use `force` and `release` on ordinary signals and procedural `assign` and `deassign` on variables when the override and its callees are independent of object state ([#229](https://github.com/kurochan001/kirimasim/issues/229)).
- With `--result` and `--coverage`, the [result file](docs/spec/CLI.md#28-the-result-file-approved-2026-11-29) lists the SHA-256 of each successful coverage output in `files.coverage_sha256`, in the same order as `files.coverage`. Readers can detect files overwritten by later runs. Columns in coverage and `first_error` are one-based byte positions.
- [VPI](docs/spec/VPI_SPEC.md) evaluates expression arguments in the caller on each value request. Unused arguments have no side effects. DPI-C no longer copies cancelled task outputs when `disable` or `process::kill()` terminates the caller.
- The native scheduler can run small batches serially even when `--sim-threads` allows more workers. [CVA6 measurements](docs/measurements/2026-12-19/p7-exit/README.md)

The default VM interprets SIR directly. With `--tier=native`, eligible processes run as generated C++ and the rest run on the VM. The simulator is still in development and is not ready for production projects.

The slang pin is [`9ab65473`](cmake/Dependencies.cmake), based on upstream `93c005b9`
with [eighty-eight fixes](docs/notes/slang-patches.md).
The maintainer holds 85 reports and keeps patches 4 and 48 after upstream closed the issues without changes. Upstream now handles ordinary member selection on virtual interface expressions. Patch 49 remains only for paths through a clocking block, such as `get().cb.sig`.
Accepted syntax can still lack executable
lowering; unsupported forms generally stop with a source-position diagnostic.
The [dependency update record](docs/notes/slang-93c005b9-update.md) covers the
selected fixes, compatibility checks and remaining gaps.

See the [changelog](CHANGELOG.md) and [status history](docs/STATUS_HISTORY.md) for earlier releases and milestones.

<a id="p1-implementation-progress"></a>

### What works

The [support inventory](docs/P1_SUPPORT.md) lists limits by type and execution context.
See also the [runnable examples](docs/P1_FEATURES.md) and the [reference manual](docs/REFERENCE_MANUAL.md).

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
  properties and call methods, and an `always @(...)` can wait for a property.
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

<a id="remaining-p1-functionality-2026-10-26"></a>
<a id="remaining-p1-functionality"></a>

### What does not work yet

- Nonblocking assignments to a [class instance property](docs/P1_SUPPORT.md#class-static-properties-and-remaining-object-boundary) that is an event, a queue, or a dynamic or associative array.
- `always_ff` and `iff` that wait on a property of an object, and `always @*` and continuous assignments that read one.
- Edge skews of clocking blocks, and `$fread` into dynamic arrays and queues.

See [remaining work and scope](docs/P1_SUPPORT.md#remaining-work-and-scope) for other limits.

### Test results

CTest entries, fixed populations and feature probes count different units, so read the
[counting FAQ](docs/FAQ.md#why-do-probe-ctest-and-population-counts-differ) before
comparing their totals.

<!-- counts:begin -->
<!-- Written by tools/readme_counts.py from docs/counts.json; do not edit by hand. -->

The recorded dev run has **32,596 / 32,596 tests passing**, 0 skipped and 0 failed. It contains 1,967 unit tests, 29,694 suite cases (564 generators), 543 tool tests, 35 SIR-dump tests, 28 Context tests and 329 CLI/event-count tests. People have completed 0 of the 145 human checks scheduled for P7 or later (TEST_SUITE.md, "Sampling by people").
<!-- counts:end -->

See the [December 21 checks on `main`](docs/VALIDATION.md#main-2026-12-21) and [open issues](docs/notes/composition-proposal.md#follow-up-work). External suites have separate totals.

- [sv-tests](docs/VALIDATION_COUNTS.md) passed 313 of 344 tests on both Linux and macOS (2026-12-28).
- The [nightly run of kirimasim-tests](https://github.com/kurochan001/kirimasim-tests/tree/90687317447feb368224b81b82c3db3d04853a34), the project's own IEEE 1800-2023 suite, passed **22,857 of 22,951 tests (99.6%)** on 2027-01-01. Of the others, 67 are unsupported, 26 failed and one is a known difference. The run used suite `ecfba78` and kirimasim `cca53658`, which differs from 0.7.6 only in the version number.
- The [UVM 2020.3.2 nightly run](https://github.com/kurochan001/kirimasim-uvm-tests/blob/891c2f16d9dfebe103d3ee8f56681afae3fb5b9d/README.md) on 2026-12-31 (kirimasim `60bc8211`, suite `cc07bf6`, DPI disabled) matched **2,376 of 2,829 expectations (84.0%)**, including 2,277 matching runs and 99 expected rejections. The suite attributed 325 mismatches to the library implementation and 67 to differences in interpretation. The 61 unsupported cases all require DPI. See the [latest nightly results](https://github.com/kurochan001/kirimasim-uvm-tests/blob/results/README.md) for classifications and run settings.

Release has one additional default event-limit test. `tools/local_ci.py`
runs dev/release/ASan/UBSan plus static rules, formatting and clang-tidy (LLVM 23)
on macOS before a push to `main`. GitHub checks pushes and pull requests in one
Ubuntu 24.04 job. It runs the dev suite with Clang 23 unless only the
documentation paths in `ci.yml` change. Full manual CI adds macOS and
the oldest supported compilers. [Recorded validation counts](docs/VALIDATION_COUNTS.md) keeps
dated runs on each machine. The suite has no skip entries.
These results are distinct from dated external
comparisons. [Validation](docs/VALIDATION.md) explains reproduction and limits;
it also covers original/mixed fuzz seeds and corpus carry-over with current-binary replay.
[Benchmarks](docs/BENCHMARKS.md) holds dated speed/memory results and conditions.
[How kirimasim became faster](docs/SPEEDUPS.md) lists each step for speed and its gain.
[Project size](docs/PROJECT_SIZE.md) records the lines of code, tests and documents at a dated commit.

## Building

Requirements: CMake 3.28+, Ninja, Python 3.12+, `make` for libffi, and a C++23 compiler:
GCC 13+; Clang 18+ with libc++ 18+, or Clang 19+ with libstdc++ 13+;
or Apple clang 17+ (Xcode 26). Clang 17/18 with libstdc++ cannot build slang
as C++23. Linux and macOS are supported build platforms.

The first configure downloads pinned versions of slang, GoogleTest, standalone libfst, Z3 and libffi 3.8.3 (for DPI-C).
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
([User Manual](docs/USER_MANUAL.md#use-a-release-in-ci)). Archives from 0.7.2 on also
hold `bin/unr-targets`, which writes tables for
[kirimasim-unr](https://github.com/kurochan001/kirimasim-unr).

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

**Simulator comparison on Ibex / CoreMark (2027-01-02)**

For one CoreMark iteration on Ibex, kirimasim 0.7.6 native took **1.5618 s** in four-state mode and **1.4313 s** in two-state mode. We measured the 0.7.6 and 0.7.5 release binaries in the same rounds on an Apple M5 Max.

[![Ibex / CoreMark runtime · 2027-01-02 · One iteration · 433,198 cycles · Median of 7 runs · Shorter is faster. Four-state kirimasim 0.7.6 native 1.5618 s, kirimasim 0.7.5 native 1.5471 s, kirimasim 0.7.4 native † 1.6240 s, kirimasim 0.7.3 native † 5.1791 s, Xezim 0.11.8 standard † 5.2387 s, Xezim 0.11.8 JIT † 4.6405 s, Xezim 0.11.8 AOT † 4.6741 s, Xezim 0.11.8 PGO + AOT † 4.1635 s. Two-state kirimasim 0.7.6 native 1.4313 s, kirimasim 0.7.5 native 1.4646 s, kirimasim 0.7.4 native † 1.4594 s, kirimasim 0.7.3 native † 5.0465 s, Verilator 5.054 † 0.1075 s. † December 29–30, 2026 measurements](docs/diagrams/ibex-coremark-0.7.6.svg)](docs/BENCHMARKS.md#ibex-0-7-6)

The bars show median wall time over 7 runs per setting, including startup and excluding builds. Both kirimasim releases were remeasured after local tests. † marks earlier measurements with a load limit.

**Simulator comparison on CVA6 / CoreMark (2027-01-01 – 2027-01-02)**

For one CoreMark iteration on CVA6, kirimasim 0.7.6 native took **43.512 s** in four-state mode and **43.438 s** in two-state mode. The four-state panel includes Xezim 0.12.0 in standard, JIT, AOT and PGO + AOT modes. The two panels use different scales.

[![CVA6 / CoreMark runtime · 2027-01-01 – 2027-01-02 · One iteration · 1,051,805 cycles · Median of 5 runs · Shorter is faster. Each panel has its own scale. Four-state kirimasim 0.7.6 native 43.512 s, kirimasim 0.7.5 native 43.163 s, kirimasim 0.7.4 native † 44.994 s, Xezim 0.12.0 standard 2170.71 s, Xezim 0.12.0 JIT 1679.67 s, Xezim 0.12.0 AOT 1768.79 s, Xezim 0.12.0 PGO + AOT 1593.88 s. Two-state kirimasim 0.7.6 native 43.438 s, kirimasim 0.7.5 native 43.253 s, kirimasim 0.7.4 native † 44.713 s, Verilator 5.054 † 0.8631 s. † December 29–30, 2026 measurements](docs/diagrams/cva6-coremark-0.7.6.svg)](docs/BENCHMARKS.md#cva6-0-7-6)

The bars show median wall time over 5 runs per setting, including startup and excluding builds. Both kirimasim releases were remeasured after local tests. † marks earlier measurements with a load limit.

**CoreMark runtimes on Ibex and CVA6 (2026-12-26)**

CVA6 is a larger processor, which runs Linux. The table shows median times on the same computer, seven runs per configuration for Ibex and five for CVA6. Verilator used one thread.

| Design | Mode | kirimasim 0.7.4 native | kirimasim 0.7.3 native | Reference | Reference time |
| --- | --- | ---: | ---: | --- | ---: |
| Ibex | Four-state | 1.541 s | 5.001 s | Icarus Verilog 14.0 devel | 48.976 s |
| Ibex | Two-state | 1.419 s | 4.932 s | Verilator 5.054 | 0.104 s |
| CVA6 | Two-state | 42.253 s | 198.460 s | Verilator 5.054 | 0.860 s |

[Method and ranges](docs/BENCHMARKS.md#cva6-0-7-4) · [Several threads on CVA6 (2026-12-19)](docs/measurements/2026-12-19/p7-exit/README.md)

<details>
<summary>Comparison on 25 fixed workloads and other measurements</summary>

**25 fixed workloads (four-state, 2026-12-26).** We used the difference between the median times at the full iteration count and at one iteration, with five runs each. Speeds of kirimasim 0.7.4 native are geometric means relative to the reference in each row. Xezim did not match the expected output on `gate_udp`, so we excluded that workload.

| Four-state reference | Matched workloads | kirimasim native faster | Native speed |
| --- | ---: | ---: | ---: |
| Xezim 0.11.8 | 24 | 22 | 12.01× |
| Xezim 0.11.8, PGO + AOT | 24 | 22 | 9.23× |

[Per-workload chart and times](docs/BENCHMARKS.md#daily-0-7-4) · [The same with 0.7.3](docs/BENCHMARKS.md#daily-2026-12-26) · [Comparison with the VM, Icarus and Verilator (2026-12-12)](docs/BENCHMARKS.md#p7-daily-2026-12-12) · [Earlier results for the 25 workloads](docs/BENCHMARKS.md#v030-native-vm) · [Linux comparison with Lyra](docs/BENCHMARKS.md#ibex-coremark-linux-lyra-single-unit)

[SPI UVM regression](docs/BENCHMARKS.md#p7-g6) · [Parallel execution on CVA6](docs/BENCHMARKS.md#p7-exit) · [CoreMark before and after optimization](docs/BENCHMARKS.md#p15-coremark-2026-12-13)

</details>

## Contributions

The project currently accepts **specification proposals and issues**, with
questions/early ideas in [Discussions](https://github.com/kurochan001/kirimasim/discussions).
Pull requests are disabled. See [CONTRIBUTING](CONTRIBUTING.md),
[Code of Conduct](CODE_OF_CONDUCT.md) and [Security](SECURITY.md).
Commercial simulator results are not used or accepted; see the
[comparison policy](docs/FAQ.md#do-you-check-against-commercial-simulators).

## Documentation

[Open-source tools and approved uses](docs/OPEN_SOURCE_TOOLS.md)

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
