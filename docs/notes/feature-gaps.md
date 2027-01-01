# Features where other simulators are ahead

[日本語](feature-gaps.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. kirimasim 0.7.2 (`67fd1147f`). This is a survey, with an [update for 0.7.6](#update-0-7-6) first. The sections from the [summary](#summary) on keep the state of 2026-12-24. The [order of work](#order-of-work) at the end was **approved on 2026-12-24**.

<a id="update-0-7-6"></a>

## Update for 0.7.6 (2027-01-01)

**36 tests** pass on another simulator and not on kirimasim, against 786 in the survey of 0.7.2. kirimasim now also matches the most expectations of the UVM suite.

| Simulator | Passes, of 22,951 | Passes where kirimasim does not: survey → now | kirimasim passes where it does not |
| --- | ---: | ---: | ---: |
| kirimasim | 22,857 | — | — |
| Lyra `83528170` | 20,162 | 521 → 16 | 2,711 |
| Xezim 0.12.0 `aeb82d38` | 18,551 | 440 → 24 | 4,330 |
| Icarus Verilog 14.0 devel `3d9bdcc` | 13,103 | 115 → 6 | 9,760 |
| Verilator 5.055 devel `fbe7eba7` | 11,898 | 223 → 14 | 10,973 |

These are the results of the [nightly run of 2027-01-01](https://github.com/kurochan001/kirimasim-tests/tree/90687317447feb368224b81b82c3db3d04853a34) on Linux, with suite `ecfba78`. It ran kirimasim `cca53658`, which differs from 0.7.6 only in the version number. The suite has 49 more tests than in the survey, and the other simulators are newer too.

### The 36 tests

| Topic | Tests | Passed by |
| --- | ---: | --- |
| VPI: data that an application keeps in the files of `$save` and `$restart` | 6 | Xezim |
| `always_comb` and `always_latch` that depend on queues and dynamic arrays | 4 | Verilator, Lyra, Xezim |
| Library map files and the order of libraries. kirimasim has `--libmap` and `-L` since 0.7.6, but the suite's runner does not pass them yet | 4 | Verilator, Xezim |
| Macros and declarations of `svdpi.h` and `vpi_user.h` | 4 | Verilator, Lyra |
| Covergroups: some functions and set expressions in bins, and one illegal call to reject | 3 | Each of the four, one or two |
| `real` random variables | 2 | Xezim |
| `iff` with a function that has side effects | 2 | Icarus Verilog, Lyra, Xezim |
| Selects of `vectored` nets | 2 | Icarus Verilog, Verilator, Xezim |
| One test each: names joined by `alias`, `force` through a `ref static` argument, extra conditions of `$setuphold`, an empty SDF configuration file, qualifiers of class items, event controls on handles, a DPI-C function that acknowledges `disable`, `$fread` into a dynamic selection, and `$simtime` of Icarus Verilog | 9 | One to three of them |

### UVM results of 0.7.6

| Simulator | Measured | Matches | Share |
| --- | --- | ---: | ---: |
| kirimasim `60bc8211` | 2026-12-31 | 2,376 | 84.0% |
| Lyra `3bdf49ae` | 2026-12-31 | 2,367 | 83.7% |
| Verilator 5.054 | 2026-12-31 | 2,351 | 83.3% |
| Xezim 0.12.0 `aeb82d38` | 2026-12-31 | 2,296 | 81.2% |
| iverilog-uvm `d199cc16` | 2026-12-31 | 2,254 | 79.7% |

The [results](https://github.com/kurochan001/kirimasim-uvm-tests/blob/891c2f16d9dfebe103d3ee8f56681afae3fb5b9d/README.md) use UVM 2020.3.2 without DPI. The suite commits differ, so small differences mean little. None of the [three forms](#uvm) stops a test of kirimasim any more: its 61 unsupported tests all need DPI.

### Tool features of 0.7.6

| Feature | State |
| --- | --- |
| Override a top-level parameter | `-GW=5`, since 0.7.3 |
| Extended VCD | `$dumpports`, since 0.7.4 |
| Read files under older keywords | `--keywords=1364-2005+*.v`, since 0.7.6 |
| Stop a run, look at it and go on | In part, since 0.7.6: `--stop=suspend` stops at `$stop` and goes on with `continue`, but shows no values |
| Save and restore, UPF, SAIF, a standalone executable, SystemC, `$deposit` | Not available |

One CoreMark iteration on Ibex took 1.44 s with native two-state kirimasim 0.7.5 and 0.11 s with Verilator 5.054 ([results](../BENCHMARKS.md#ibex-0-7-5)).

## Summary

- **Language and VPI.** kirimasim passes more tests of [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) than Icarus Verilog, Verilator, Lyra or Xezim. Still, **786 tests pass on at least one of them and not on kirimasim**. Most need assertions, tagged unions, ports made of several signals, checkers or constraints.
- **UVM.** Lyra (2,359) and Verilator (2,351) pass slightly more tests than kirimasim (2,316). 57 of the 58 unsupported tests that Verilator or Xezim passes stop first at one of two missing forms.
- **Tool features.** Others override a top-level parameter from the command line, save and restore a run, stop a run and inspect it, read power intent (UPF), write SAIF, or make a standalone executable. kirimasim does none of these today.

## Test results

| Simulator | Passes, of 22,902 | Passes where kirimasim does not | kirimasim passes where it does not |
| --- | ---: | ---: | ---: |
| kirimasim 0.7.2 | 21,511 | — | — |
| Lyra `bf6ca2bb` | 19,807 | 521 | 2,225 |
| Xezim 0.11.8 `a3a3ff9e` | 17,545 | 440 | 4,406 |
| Icarus Verilog 14.0 devel `eb2f75a2` | 12,834 | 115 | 8,792 |
| Verilator 5.055 devel `f838e6bb` | 11,875 | 223 | 9,859 |

The suite belongs to this project, so it may favour kirimasim. [How it was counted](#how-it-was-counted) gives the other limits.

## Missing language features and VPI

![Tests that kirimasim does not pass, by feature: how many of them at least one other simulator passes.](../diagrams/feature-gaps-2026-12-24.svg)

The four columns in the middle give how many of these tests each simulator passes.

| Feature | Tests | Icarus | Verilator | Lyra | Xezim | Plan |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| VPI: objects, constants and routines | 407 | 12 | 15 | 0 | 37 | [#265](https://github.com/kurochan001/kirimasim/issues/265) to [#273](https://github.com/kurochan001/kirimasim/issues/273) |
| Concurrent assertions: other clock forms, several clocks, asynchronous aborts | 144 | 2 | 42 | 78 | 50 | [P16](p16-assertions-language-plan.md) M1, M3, M5, M6 |
| Checkers | 104 | 0 | 51 | 0 | 52 | P16 M4 |
| Tagged unions and pattern matching | 98 | 1 | 1 | 95 | 16 | Step 5 |
| Streaming with a `with` clause, and other streams | 78 | 1 | 1 | 5 | 3 | Step 5 |
| Ports made of several signals, such as `.p({a, b})` (67), and methods of a modport (9) | 76 | 66 | 1 | 74 | 70 | Step 5 |
| Constraints: `sum` and `product`, `disable soft`, function calls and others | 73 | 3 | 25 | 62 | 45 | Step 5 |
| Associative arrays: `[*]`, patterns with a default, keys that are structures | 59 | 10 | 23 | 57 | 24 | Step 5 |
| Mailboxes without a type, weak references, unpacked unions and others | 55 | 0 | 8 | 45 | 34 | Step 5 |
| User-defined nettypes and `interconnect` | 45 | 1 | 2 | 2 | 24 | [#274](https://github.com/kurochan001/kirimasim/issues/274) |
| Covergroups: `real` coverpoints, inheritance, block events and others | 36 | 3 | 1 | 27 | 8 | Step 5 |
| `$coverage_control` and the other coverage functions | 28 | 0 | 1 | 1 | 17 | [#269](https://github.com/kurochan001/kirimasim/issues/269) |
| Extended VCD (`$dumpports`) | 24 | 0 | 0 | 17 | 6 | [Done 2026-12-25](../spec/WAVEFORM.md) |
| DPI-C: more argument types | 18 | 0 | 10 | 15 | 3 | Step 5 |
| Eight smaller groups | 146 | 16 | 42 | 43 | 51 | Step 5, in part |

"Step 5" is the step of the [plan to reduce the Unsupported results](unsupported-reduction-plan.md#steps) that takes these groups one by one. Its order is not decided.

- **VPI is the largest group, but the others pass few of these tests too.** In 346 tests, the C code does not compile because kirimasim's `vpi_user.h` or `sv_vpi_user.h` lacks a name.
- **Streaming with a `with` clause is weak everywhere.** Another simulator passes only 7 of the 78 tests.

## UVM

Results of [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests). The dates and the versions of the suite differ, so small differences say little.

| Simulator | Date | Passes | Tests |
| --- | --- | ---: | ---: |
| Lyra | 2026-12-05 | 2,359 | 2,826 |
| Verilator 5.054 | 2026-12-20 | 2,351 | 2,821 |
| kirimasim 0.7.1 | 2026-12-22 | 2,316 | 2,829 |
| Xezim 0.11.8 | 2026-12-22 | 2,256 | 2,829 |
| iverilog-uvm, a fork of Icarus Verilog | 2026-12-22 | 2,251 | 2,829 |

Verilator or Xezim passes 58 of the 132 tests that kirimasim reports as unsupported. Run again on 0.7.2 with UVM 2020.3.2, all 58 still stop:

| Tests | What stops them | Example |
| ---: | --- | --- |
| 33 | A default in the pattern of an associative array. `uvm_sequence_library` uses it. | `int m[string] = '{default: 0};` |
| 24 | `super.pre_randomize()` when no base class defines `pre_randomize` | — |
| 1 | A `rand` variable wider than 64 bits | `UVM_REG_DATA_WIDTH=96` |

## Tool features

| Feature | Who has it | kirimasim |
| --- | --- | --- |
| Override a top-level parameter from the command line | Icarus Verilog (`-Pt.W=5`), Verilator (`-GW=5`), Xezim (`-gW=5`) | No option in 0.7.2; [approved](parameter-override-proposal.md) for the next version |
| Read a file with an older set of keywords, so that `bit` can be a name | Icarus Verilog (`-g2005`), Verilator (`--default-language 1364-2005`), Xezim (`.v` files, `--keywords`) | Only with `` `begin_keywords `` in the source |
| Save a run and restore it later | Xezim ([checkpoints](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/user-guide.md#checkpoints)), Verilator ([`--savable`](https://verilator.org/guide/latest/simulating.html)) | [P11](p11-checkpoint-triage-plan.md), proposed. `$save` is unsupported |
| Stop a run and inspect values | Icarus Verilog (a prompt: [`$stop`, `vvp -s`](https://steveicarus.github.io/iverilog/usage/vvp_debug.html)), Xezim (a socket: [`--control`](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/command-line.md)) | [P9](p9-simulation-control-plan.md), proposed: control from Python |
| Power intent (IEEE 1801 UPF) | Xezim ([guide](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/upf-guide.md)) | No plan |
| SAIF output for power estimates | Verilator (`--trace-saif`) | No plan |
| Windows | Icarus Verilog ([MSYS2 or Cygwin](https://steveicarus.github.io/iverilog/usage/installation.html)) | [Not confirmed](../FAQ.md) |
| A standalone executable of a design | Verilator (`--binary`), Lyra ([`lyra build`](https://github.com/hankhsu1996/lyra/blob/f793ad72451bc82e4d5f6c15b1daeae874e8e499/README.md)) | No plan. `lib-create` makes a DPI-C library |
| SystemC model, protected library | Verilator (`--sc`, `--protect-lib`) | No plan |
| `$deposit`, which is not in the standard | Icarus Verilog, Xezim | No plan. Reported as unsupported |

**Speed** is not a feature, but it matters for the choice. In two-state mode, Verilator runs one CoreMark iteration on Ibex in 0.10 s and kirimasim native in 5.96 s ([results](../BENCHMARKS.md#ibex-2026-12-23)). `--sim-threads` moved almost no work to other threads on [Ibex and CVA6](../measurements/2026-12-23/native-parallel/README.md).

## Order of work

1. **The two forms that stop UVM.** 57 UVM tests go on. Later on 2026-12-24 a closer look showed that `uvm_sequence_library` needs three more forms ([proposal](uvm-library-forms-proposal.md)).
2. **Ports made of several signals** (67 tests). Icarus Verilog, Lyra and Xezim have them. Done on 2026-12-24 ([proposal and result](multi-signal-ports-proposal.md)).
3. **Tagged unions and pattern matching** (98 tests), one mechanism. Done on 2026-12-24 ([proposal and result](tagged-unions-proposal.md)).
4. **The rest of P16:** assertions and checkers (248 tests). Done on 2026-12-24 ([exit record](p16-exit.md)).
5. **VPI,** split along #265 to #273, with the [object model](vpi-object-model-proposal.md) as its base. Its first two parts were done on 2026-12-24.
6. **User-defined nettypes and `interconnect`** (45). Nettypes, with nets of structures, were done on 2026-12-25 ([proposal and choices](nettypes-proposal.md)), and `interconnect` nets after them ([record](interconnect-proposal.md)).

The option to override a parameter is small and depends on none of these, so it can go in at any time. It needs an amendment of [CLI.md](../spec/CLI.md) ([proposal](parameter-override-proposal.md)).

This order puts 1 to 3 before P16, which the [plan](unsupported-reduction-plan.md#steps) had first. Streaming with a `with` clause and UPF can wait until somebody needs them. Each step begins with a proposal of its own.

A test that goes on may stop again at a later form, so these numbers are not a promise that the tests pass.

## How it was counted

- **Tests:** the [nightly of 2026-12-23](https://github.com/kurochan001/kirimasim-tests/tree/b4b3a8e863ed623170922027c16803a1751ea014), suite `bf2a0a8`, on Linux. All five simulators ran the same 22,902 tests.
- **kirimasim 0.7.2:** the nightly ran 0.7.1 (`053feadaa`). Its 1,391 tests that did not pass were run again with 0.7.2 on macOS (arm64), and none passes. Its passes were not run again on Linux. A separate run of the suite on macOS found no changed result between `cc321c7e0` and 0.7.2.
- **Groups:** each test counts once, under the first form that kirimasim reports. Generated tests differ only in width or container, so the number of tests does not say how often designs use a form.
- **Illegal input:** 14 of the 786 tests check that a tool rejects illegal input.
- **Tool features:** from the official documents, read on 2026-12-24. Icarus Verilog 14.0 devel and Verilator 5.054 were also run on this machine: `$deposit`, `$save`, `$dumpports`, the parameter options, the older keywords, the prompt of `vvp` and the option list of Verilator.
- **Clean room:** no source code of Icarus Verilog, Verilator or Xezim was read.

## Not confirmed

- Lyra and Xezim were not run on this machine. Their columns rest on the nightly and on their documents.
- The Verilator documents describe 5.055 devel, not a release.
- Tool features of Lyra beyond its README, such as waveforms, SDF and parameter options.
- Whether Verilator or Xezim runs on Windows. The pages that were read do not say so; Xezim's DPI guide covers only libraries there. Lyra builds on x86-64 Linux only.
