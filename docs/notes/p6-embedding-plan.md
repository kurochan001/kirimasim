# P6 plan: embedding (`lib-create`)

[日本語](p6-embedding-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `1b868054`. Status: **approved on 2026-12-06** ([approvals](#approvals-this-plan-needs)): the plan (item 1), and items 2, 3 (for 6a) and 5 as recommended. Item 4 was approved with [M0](p6-embedding-m0.md) on the same day, and 6b comes back with M4. Written after every milestone of the [timing plan](p6-timing-plan.md) had its steps done, for the part of P6 that has no plan yet ([P6 plan: parallel execution, "The rest of P6"](p6-parallel-execution-plan.md#the-rest-of-p6)). Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note. The amendments it needs are listed in "Approvals this plan needs", and are made only after a person approves them.

**Moved to P7 (2026-12-06) and back to P6 (2026-12-07).** The maintainer judged P6 complete with its timing plan, and this part moved to P7; it returned to P6 on 2026-12-07, as it was written for P6, and it is complete in 0.6.1.

**Released in 0.6.1 (2026-12-07).** Its five milestones met their exits by 2026-12-07, and the maintainer released the plan as 0.6.1, a patch release of 0.6, as it was written for P6.

## Purpose

Compile a part of a design into a library that another simulator calls through DPI-C, with a generated wrapper module of the same name and ports. A testbench on another simulator can then run that part on kirimasim, with four-state ports. The uses are speed (a large block under a testbench that stays where it is), handing over a compiled block without its RTL, and trying kirimasim without replacing a simulator.

Today `lib-create` is a planned subcommand, not a current one (REFERENCE_MANUAL.md, "Unimplemented interfaces"), and LIB_EXPORT_SPEC.md has headings only.

## What is decided already

**Scope.**

- The roadmap gives P6 embedding (`lib-create`) ([roadmap revision](p3-p7-roadmap-revision.md)). CLI.md 1 lists `lib-create`, which makes a DPI library, for P6.
- RUNTIME_ABI 7: such a library is the boundary of RUNTIME_ABI with DPI-C entries and wrappers added. Only the DPI entries are visible symbols, and the rest are hidden. The details belong to LIB_EXPORT_SPEC.
- RUNTIME_ABI 9: a library embedded in another simulator has no exit code (9.3.9). Output and standard input go where the Context says (9.3.10). The current Context is set around each call into C (9.6).
- Embedding does not wait for the parallel part (approved 2026-11-29). The [parallel plan](p6-parallel-execution-plan.md) (approved on 2026-12-07) adds that an embedded model runs on its host's thread and starts no workers unless the host asks.
- [Preparing P4–P7 for P8](p8-preparation.md) (proposed) asks LIB_EXPORT_SPEC to decide whether the library exposes the introspection model (6a), and to reserve the place of the saved design database in a compiled model's directory (6b).
- The design specification's chapter on external interfaces (private; summarized here) gives:
  - the products: a wrapper module, a shared library (and a static one) and a header;
  - four-state ports by `svLogicVecVal`, with a two-state variant;
  - calling rules to be set in LIB_EXPORT_SPEC: an instance per wrapper instance, made at the start; sequential outputs written with a nonblocking assignment after a clock edge; combinational outputs written at once when an input changes; a call at the end;
  - the scope: synthesizable RTL, without delays, hierarchical references, `bind` or `inout` at first;
  - the host's time passed in, for `$display` and `$time`, and `$finish` returned to the host;
  - libraries of different kirimasim versions loaded in one process;
  - waveforms written by the model itself;
  - kirimasim and Verilator as the hosts that check it.

**What exists today.**

- **`vm::Model`** (`src/vm/include/kirimasim/vm/vm.h`): an independently clocked model with its own Context. It is created from a verified design, binds a public name once, drives an input, reads a value, advances to a time, and finishes, running the final procedures once. `tests/context/emitted_island.cpp` runs two in one process. It is the natural core of the library.
- **Contexts.** The only global state is the SIGINT flag and the thread-local current VPI Context (`tools/global_state_allowlist.txt`). `tests/context/` runs Contexts one after another, on threads at once, and created and destroyed many times. A Context takes its output and input streams.
- **Saved SIR.** `--dump-sir=1` writes a design that `--load-sir` reads and runs on either tier.
- **The native tier.** The generated bodies are compiled in a separate process into `model.so` in the cache. It exports one entry, `kirima_get_module_table`, and reaches the kernel only through `kirima_kernel_api`. It holds only the generated bodies: the VM, the kernel and the verified design live in the program that loads it (`src/driver/native_model.cpp`), so it is not a library that runs on its own.
- **Hidden symbols.** The DPI export adapter is already built with hidden visibility, with only the design's C names visible (`src/driver/dpi_export_adapter.cpp`).
- **DPI-C.** kirimasim has its own `svdpi.h`, with `svLogicVecVal` and `svBitVecVal`. `tests/cli/run_dpi_packed_tests.py` passes packed values of 1, 31, 32, 33, 63, 64, 65, 127, 128 and 129 bits on both tiers, in two and four states.
- **Archives.** `kirimasim_kernel`, `kirimasim_vm`, `kirimasim_sir` and `kirimasim_valsem` are static libraries.
- **Not there:** `build` and `run <model>` (CLI.md 1 gave them to P3) are not implemented, so there is no compiled-model directory yet.

**Other tools** (observed 2026-12-06):

- Verilator 5.054 is installed. Its documentation gives `--lib-create <name>`: C++, Verilog wrappers and a Makefile that builds `lib<name>.a` and `lib<name>.so`. It needs one top module, and cannot be used with delays under `--timing`. `--protect-lib` also hides the internal names. The documentation does not say how its wrapper calls the library, or which values cross the boundary.
- kirimasim's library does not need Verilator's `--lib-create`, and this plan does not run it. Verilator is run only as a host: it compiles kirimasim's wrapper and calls kirimasim's library.

## Rules every milestone keeps

- **Meaning in one place.** The library runs the same verified SIR on the same kernel and VM, and the same generated bodies, as a direct run. The wrapper and the C entries only move values and calls across the boundary; they decide nothing that a direct run does not.
- **The reference is the direct run.** Each test runs a design directly on kirimasim, and the same design as a library under a wrapper, and compares the two. Where the boundary makes them differ (below), the difference is a documented rule of LIB_EXPORT_SPEC, and the test checks that rule.
- **Both tiers.** The library holds the VM and the generated bodies, so its tier is chosen when it is made. Each matrix runs with each tier inside the library, and with kirimasim's VM and native tiers as the host.
- **Nothing ignored in silence.** A construct that the library cannot run is an error at `lib-create`, never dropped.
- **State belongs to the Context.** Each instance of the wrapper owns one model and one Context. Two libraries made from different designs, or by different kirimasim versions, coexist in one process.
- **Only the DPI entries are visible** (RUNTIME_ABI 7). C++ never crosses the boundary: no exceptions, no types of the standard library.
- **No cost when unused.** A run without `lib-create` keeps its PerfCount values and its times on the fixed 25.
- **Clean room.** Verilator is only run, and its documentation read. No output of a commercial simulator is used; a user may run the library on one, and such results are not published unless the terms of use allow it.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Evidence and proposals. (1) Which hosts load a DPI-C library and its wrapper: kirimasim (VM and native), Verilator 5.054, and Icarus 13.0, if it has DPI-C at all. (2) The cost of a DPI-C call on each host, per input change and per clock edge, to choose the calling rules. (3) The proposals: LIB_EXPORT_SPEC (which designs are accepted, the wrapper, the calling rules and the limits at the boundary), RUNTIME_ABI 7, CLI.md (`lib-create` and its options), UNSPECIFIED_BEHAVIOR (what may differ from a direct run), and 6a and 6b | The report, and the proposals listed in "Approvals this plan needs" |
| M1 | A library that runs on its own. The kernel, the VM, the SIR loader and verifier, the design's saved SIR and its generated bodies, linked into one library. A C interface over `vm::Model` to create, drive, settle, read, finish and destroy. Only the listed entries are visible (an export list on each platform) | A C program loads two instances of one library and one instance of a library made from another design, in one process, on Linux and macOS. The symbol table shows only the listed entries. Each instance's outputs equal those of a direct run |
| M2 | `lib-create` and the wrapper. The subcommand writes the wrapper module, the header, and the shared and static libraries. Ports are four-state through `svLogicVecVal`, with a two-state option. The calling rules of LIB_EXPORT_SPEC cover several clocks, asynchronous resets, inputs that change at the same time, the host's time, `$display`, `$finish` and the end | A matrix passes with kirimasim as the host, comparing direct and embedded runs: port shape × width (1 to 129) × state mode × clocks and resets × timing of the inputs × tier inside × tier of the host |
| M3 | Another host. The same matrix with Verilator 5.054 as the host, and with Icarus 13.0 if M0 finds that it can be one | The matrix passes on Verilator. Whether CI runs it is decided with M0's approvals, as it installs a tool on the runners |
| M4 | Waveforms and the record. FST written from inside the model, which the host cannot see into, with a file per instance. The place of 6b's database. A record of the time of a large block (Ibex at least) run directly, embedded in kirimasim, and embedded in Verilator | A waveform matrix passes. The record follows PERFORMANCE 5.3; no speed target |

## Order and dependencies

- M0 comes first and changes no code. M1 needs M0's approved LIB_EXPORT_SPEC, as the entries are named there. M2 needs M1. M3 and M4 need M2.
- **`build` and `run`.** Recommended: `lib-create` does not wait for them. Its library is a format of its own; `build` and `run` can later reuse M1's library that runs on its own (approval item 2).
- **P8.** 6a is decided in M0. Recommended: in P6 the library exposes no introspection model, and its visible symbols are the DPI entries only; a later phase may add one (approval item 3).
- **P12** ([coverage plan](p12-code-coverage-plan.md), proposed) expects an embedded model to write the same coverage file. Whichever lands second adapts.
- **The parallel part.** An embedded model starts no workers unless the host asks; the parallel plan sets how.
- One milestone is in work at a time unless the maintainer chooses otherwise.

## What this plan does not promise

- **Commercial hosts.** A user may try them; the project does not run them or publish their results.
- **Delays inside the model, hierarchical references across the boundary, `bind` into it, and `inout` ports.** They are errors at `lib-create` in P6.
- **The same order as a direct run in every case.** The host and the model have separate schedulers. A combinational loop through the boundary, or the order of events within one time slot, may differ from a direct run. LIB_EXPORT_SPEC writes the rules that keep ordinary synchronous designs the same, and UNSPECIFIED_BEHAVIOR the rest.
- **Hiding the internal names** (as Verilator's `--protect-lib` does).
- **Windows.** RUNTIME_ABI 8 leaves it to MSVC, outside this plan.
- **A speed target.** M4 records times only.

## Not confirmed

- Whether Icarus 13.0 can host a DPI-C library. M0 checks by running it.
- Whether Verilator 5.054 passes `svLogicVecVal` for wide ports as kirimasim's `svdpi.h` lays it out (Annex H gives the layout). M0 checks by running it.
- The cost of a DPI-C call on each host, and so whether combinational outputs written at once on every input change are affordable. M0 measures it.
- The size of a library holding the kernel, the VM and the SIR loader. M1 measures it.
- Whether hidden visibility and an export list are enough for two versions in one process: on macOS with its two-level namespace, and on Linux with `RTLD_LOCAL`, when both libraries use the same C++ runtime. M1 checks both.
- How Verilator's own `--lib-create` crosses the boundary. Its documentation does not say, and this plan does not need it.

## Approvals this plan needs

**Approved on 2026-12-06:** items 1, 2 and 5 as recommended, and item 3 for 6a as recommended. Item 4 was approved with [M0](p6-embedding-m0.md) on the same day, and 6b comes back with M4.

1. This plan, and its mention in the README's P6 row, the roadmap, the documentation guide and the work order.
2. `lib-create` does not wait for `build` and `run` (recommended), or they come first.
3. 6a: no introspection model in the library in P6 (recommended). 6b: the place of the database in the library's directory, as M4 sets it.
4. The proposals of M0: LIB_EXPORT_SPEC, RUNTIME_ABI 7, CLI.md and UNSPECIFIED_BEHAVIOR.
5. Verilator as a host in CI, which installs it on the runners, or as a host on the maintainer's machine only. Recommended: locally in M3, with CI decided at M0 from the time it takes to install.
