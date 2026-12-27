# kirimasim in a web browser: experiment plan for WebAssembly

[日本語](browser-wasm-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `081b8972`; main was at `3776daf6`, after 0.7.3, when this note was added, and the probe was not repeated there. Status: **proposed, waiting for the maintainer's decision**. Written at the maintainer's request of 2026-12-24 for a plan of an experiment that runs kirimasim in a browser. This note changes nothing in the code, `CLAUDE.md` or `docs/spec/`, and gives the work no phase number.

## Purpose

A reader of a web page presses a button, and kirimasim compiles and runs a UVM test on the page, with nothing to install and no server that receives the source. The first user is [kirimasim-uvm-builder](https://github.com/kurochan001/kirimasim-uvm-builder), which makes a small UVM kit in the browser and today leaves the run to an installed simulator.

The experiment answers whether this can be built from the ordinary source tree and kept working at a small cost. It is not a replacement for the installed simulator, and it does not go ahead of the phases in progress.

![A page gives sources to a Web Worker, where one WebAssembly module compiles and runs them and returns the log.](../diagrams/browser-wasm.svg)

## What a probe showed (2026-12-24)

Before this plan, the parts that looked hardest were tried outside the repository. **The whole path worked in Chrome: SystemVerilog source, the UVM library, slang, SIR and tier 1.** The probe used shortcuts that a real build must replace (next section), so it shows that the way is open and not that the work is done.

| Item | Used in the probe |
| --- | --- |
| Source | `sir`, `analysis`, `kernel`, `vm`, `front` at `081b8972`, unmodified; slang at `79e5421f`, the pin of 0.7.1 (main now pins `56f69139`) |
| Compiler | Zig 0.17.1 (clang 22.1.8) from PyPI, target `wasm32-wasi`; `-Os` for slang and `front`, `-O1` for the rest |
| Browser | Chrome 159.0.8154.112, headless, on 2 virtual cores of a Xeon at 2.10 GHz |
| Native reference | 0.7.1 (`e7a1e0c8`) built with GCC 13.3 at `-O1`, on the same machine |
| UVM | 2020.3.1 (`78c06547`) with `UVM_NO_DPI` |

All 321 source files compiled: 183 of kirimasim (`sir` 25, `analysis` 7, `valsem` 11, `kernel` 80, `vm` 9, `front` 51) and 138 of slang.

| Run in Chrome | Result against the native run | Time in Chrome | Native time | Memory of the module |
| --- | --- | ---: | ---: | ---: |
| Counter of the User Manual, from source | Standard output identical | 0.16 s | not measured | 65 MiB |
| UVM counter kit, from source, 96 samples | All `SAMPLE` lines identical | 2.69 s | 1.24 s | 337 MiB |
| The same kit with a wrong RTL | All 192 `SAMPLE` and `CHECK` lines identical, 94 errors reported | 2.82 s | not measured | 337 MiB |
| The same kit from a saved SIR | Whole standard output identical | 1.19 s | 0.55 s | 417 MiB |
| A 32-bit register loop of 1,000,000 cycles, from a saved SIR | Result identical | 1.08 s | 0.85 s | 64 MiB |

Times are medians of three runs, except the first and third rows, which are one run. They leave out the download, and the 0.05 s or less in which Chrome prepared the module.

| Download, with gzip | Size |
| --- | ---: |
| Module with `front` and slang | 3.6 MB (12.2 MB unpacked) |
| Module with `vm` and `kernel` only | 1.3 MB (3.9 MB unpacked) |
| Sources of UVM and the kit | 0.5 MB |
| Saved SIR of the UVM kit | 1.6 MB (42.2 MB unpacked) |

## What the probe worked around

| Point | In the probe | For a real build |
| --- | --- | --- |
| Threads (`kernel/island_pool.*`, `vm/vm.cpp`, slang) | Empty stand-ins for `std::thread`, `std::mutex` and others, put in front of every file | A build option that leaves the island pool out. slang has `SLANG_USE_THREADS=OFF` |
| The 512 MiB thread on which `driver` runs a design | A separate small `main` | An entry of its own; `driver` stays out |
| C++ exceptions, used in `front`, `kernel` and `vm` | WebAssembly exceptions, with the runtime compiled by hand from the LLVM sources that Zig carries | A toolchain that ships this runtime (decision 1) |
| `std::filesystem`, used by slang | Turned on by hand, as Zig leaves it out for WASI | The same toolchain choice |
| FST | Empty functions | Left out at first |
| DPI-C, with libffi and `dlopen` | Off. UVM ran with `UVM_NO_DPI` | Off at first; UVM's own functions could later be bound through `vm::DpiImports` without libffi |
| Z3 | Off. The kit's constraints lie within the bound of K7 and need no solver (RANDOMIZE_SPEC.md) | Off at first. A call that needs the solver ends with `kirima-randomize-no-solver` |

Two limits came out that a user would meet:

- **Depth of calls.** A recursive function ran 1000 calls deep and failed at 2000, with the browser's own `RangeError` instead of kirimasim's `resource_limit`. The default limit is 10000 (SCHEDULER_SPEC.md 16.2), and `StackRange` knows no range outside Linux and macOS, so the browser build needs a lower limit of its own that ends the run properly (RUNTIME_ABI.md 5).
- **`UVM_NO_DPI`.** UVM then loses its regular expressions, HDL backdoor access and its reading of the command line through DPI. `+UVM_TESTNAME` worked, as UVM reads it with `$value$plusargs`.

## Decisions

1. **Toolchain.** Recommended: **wasi-sdk 33 or later**. It is the same kind of target as the probe's, slang's own CI builds and tests with wasi-sdk (without exceptions, which kirimasim needs), and wasi-sdk's documents say that C++ exceptions are supported from version 33. The page then needs a small script for files, output and time; the probe's was about 60 lines. The alternative is Emscripten, which brings that script and supports exceptions with `-fwasm-exceptions`; whether slang and `front` build with it is not confirmed.
2. **What the browser compiles.** Recommended: **source, with slang in the module**. The saved-SIR form looks smaller, 2.9 MB against 4.1 MB in all, but it needs one file for each combination of circuit, names and options, and a user cannot change a line and run again.
3. **One thread.** Threads in a browser need shared memory, which browsers allow only with two HTTP headers (COOP and COEP). The first form uses none, so that any static host will do.
4. **Where it lives.** Recommended: the entry in `src/web/` with a CMake preset `web`, and the page in kirimasim-uvm-builder. `web` may depend on `front`, `sir`, `kernel` and `vm`, which adds a row to the table of `CLAUDE.md`. The builder's single HTML file stays as it is, offline and about 80 KB; the run is a separate page.
5. **Same meaning.** No rule of the language gets a browser branch. What the browser build cannot do is refused with a diagnostic, as other builds without a feature do.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Build with the chosen toolchain, pinned by version and hash, from a script; no stand-ins put in front of files | The counter of the User Manual gives the native standard output in Chrome. The changes needed in `src/` are listed, with their size |
| M1 | The `web` preset and `src/web/`, the option without threads, the depth limit | A fixed set of simulation tests of `tests/suite/`, listed in the proposal of M1, gives the native output and exit reason. Recursion beyond the limit ends with `resource_limit`. The Linux and macOS builds and PerfCount do not change |
| M2 | UVM | The builder's three circuits, each with and without randomization, give the native `SAMPLE` lines for the same seed. A wrong RTL fails in each circuit. The gates below hold |
| M3 | The page in kirimasim-uvm-builder: run in a Web Worker, stop, log, result | A run can be stopped, a second run starts clean, and an error of the source shows its file and line. Checked in Chrome, Firefox and Safari |
| M4 (separate proposal) | UVM's DPI functions, Z3, waveforms, larger examples | Decided after M3, by what users ask for |

M0 is the experiment that was asked for. Each later milestone starts only when the maintainer says so.

## Gates: when to stop

| Measure | Gate | Probe |
| --- | ---: | ---: |
| Download for the UVM kit, gzip | 6 MB or less | 4.1 MB |
| From the button to the result, files already loaded | 5 s or less | 2.7 s |
| Memory of the module | 512 MiB or less | 337 MiB |
| Output against the native tier 1 | identical | identical |

The gates apply to the builder's kit on a desktop browser; M2 records the machine. The work stops, and this note records why, if

- M0 cannot be built without patching the toolchain's own libraries;
- the change needs a branch in `front`, `kernel` or `vm` for the meaning of a construct;
- a gate is missed and no plain cause is found; or
- keeping the build green would take a CI job longer than 20 minutes. The probe's compile took about 17 minutes on 2 cores without a cache, so M1 measures it with one.

## Order

After the milestones in progress. Nothing else waits for this work, and it can stop after any milestone and leave the tree as it was.

## Out of scope

- Tier 2, VPI plugins, cocotb and user DPI-C in the browser.
- Projects of a real size. The memory of a `wasm32` module ends at 4 GiB.
- An editor. The page runs what the builder makes.
- Sending sources to a server.

## Not confirmed

- That the build works with wasi-sdk or Emscripten: the probe used neither.
- That it works in Firefox, in Safari, on phones or inside a Web Worker, and how deep calls may go there. The probe ran on the page's main thread in Chrome.
- That the results hold on main after `081b8972`, and with main's slang pin, `56f69139`.
- VCD output in the browser.
- Running the module in Node.js for tests. In the probe's virtual machine, Node.js 22.24.0 crashed at random, also with a small program that only throws and catches an exception. The cause was not found, so M1 chooses how the tests run.
- UVM 2020.3.2, which kirimasim-uvm-template pins. The probe used 2020.3.1.
- The notices that a published module must carry for slang and the other parts it contains, and for UVM. M3 settles this before anything is published.

## Approvals this note asks for

1. The experiment itself, and its place after the milestones in progress (recommended).
2. Decision 1: wasi-sdk 33 or later as a tool to install, for M0 (recommended).
3. Decisions 2 to 5 (recommended). The row in `CLAUDE.md` comes with the proposal of M1, not now.
4. The gates (recommended).

## Sources

Looked up on 2026-12-24.

- slang at `79e5421f`: `CMakeLists.txt` and `.github/workflows/build.yml` (the WASI build and its tests)
- wasi-sdk, `CppExceptions.md`: <https://github.com/WebAssembly/wasi-sdk/blob/main/CppExceptions.md> (read through a mirror at the tag `wasi-sdk-33`)
- Emscripten, C++ exceptions: <https://emscripten.org/docs/porting/exceptions.html>
- Emscripten, pthreads and the COOP and COEP headers: <https://emscripten.org/docs/porting/pthreads.html>
