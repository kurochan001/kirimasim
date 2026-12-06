# Embedding M4: execution record

[日本語](p6-embedding-m4-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. This note records the implementation of the [approved M4 proposal](p6-embedding-m4-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 8).

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. Proposals 1 to 5 | The commit of this note | Each instance dumps to a file of its own, with the scopes around its top, the date and the version in its header, and `lib-create`'s `--wave` options; a model that ends itself writes out its dump (WAVEFORM 8) |
| 2. The waveform matrix | The commit that adds `run_wave_matrix.py` | `embed/wave_matrix`: 72 files, each the same as the direct run's dump of its instance, under both tiers of kirimasim and Verilator 5.054 on macOS (2026-12-07); CI runs it without Verilator |
| 3. 6b's reserved name | The commit of this note | LIB_EXPORT_SPEC 1 reserves `<dir>/<name>.kdb`. `cli/lib_create` already checks that the output directory holds exactly the four products, so a file written there fails it |
| 4. The Ibex record | The commit that adds `embed-ibex.json` | Ibex CoreMark runs directly, embedded in kirimasim and embedded in Verilator 5.054, with the same CRCs and cycle count; the medians are below (2026-12-07) |

## Step 1: proposals 1 to 5

### Where each rule is

- **The file and the scopes** are the kernel's dump (`kernel::Dump`): `instanceFileName` names the file, and the header writes the components of the wrapper's name (`nameComponents`) around the top. They act only when the setup carries the wrapper's name (`DumpSetup::instance`), which the library's core gives as the root of rule 8. A direct run gives none and is unchanged.
- **The header.** The library's core reads the time when it makes M, as a driver reads the start of its run; RUNTIME_ABI 9.3.8 now says so, and `check_banned` sees the one function that reads it (`madeAt`) through its waivers. The version that made the library, and the waveform options of `lib-create`, travel in the library's binding, the text that carries what a direct run gives its VM; it gains four records, each before the islands.
- **The end.** When M ends itself in a call, `vm::Model` flushes its dump as `$dumpflush` does, before it returns. The end of rule 10 then writes and closes the file as before.

### Readings

- **A probe after the change.** The two instances of the proposal's probe now write `dut.tb.u1.vcd` and `dut.tb.u2.vcd`, under `$scope module tb` and `$scope module u1` (or `u2`), with the date and `kirimasim 0.6.0`. A library made with `--wave=w.vcd`, in a testbench that ends in a time slot of its own, wrote for `tb.u1` the same scopes and values as the direct run's `$dumpvars(0, tb.u1)`. With `--wave=w.fst`, the test decoder read the same lines from the FST files. An escaped instance in a generate block, `tb.g[0].\u.1 `, wrote `w.tb.g[0].%5Cu.1%20.vcd`, with `g[0]` as a module scope, as the rule says.
- **The unit tests.**
  - The kernel's tests cover the file names and the components of a name.
  - The binding's tests cover the round trip of the new records with any bytes, and their order.
  - The core's tests make two instances of one library, check their files, their scopes and their dates, and check the file of a model that stops itself before the host's end.
  - Without the flush, the last of these fails: the dump is still in the stream's buffer when the call returns.

## Step 2: the waveform matrix

### What it runs

`tests/embed/run_wave_matrix.py` runs one design as two instances of one testbench H. The instances are `tb.u1` and an escaped instance in a generate block, `tb.g[0].\u.2 `. Each runs once directly with the design's sources, and once as a library under W.

- **The design.** A sub-instance, a named block, an `int`, a `real`, a net, and a variable that changes twice in one time slot.
- **The modes.**
  - the design's own `$dumpfile` and `$dumpvars`;
  - `lib-create --wave=w.vcd`, and `--wave=w.fst`;
  - `--wave-glitches`, and `--wave-scope=*.leaf`;
  - a model that stops itself with `$stop`.
- **The hosts.** Each mode runs with both tiers inside the library, under both tiers of kirimasim and, where CMake finds it, under Verilator 5.054.

Each file of the model is compared with the file of a direct run that dumps only its instance (`--wave-scope`), with three things set aside:

- `$date` and `$version`;
- the scopes above the instance, which the model writes as modules named by W's name;
- FST files, which are read through the test decoder.

H ends in a time slot of its own, after its last change has reached both models (M8).

### Readings

- **Verilator's `%m`.** Verilator 5.054 writes the escaped instance as `tb.g[0].u.2`, without its backslash and its space. W passes that name, so the file is `w.tb.g[0].u.2.vcd`, and the scopes around the top are `tb`, `g[0]`, `u` and `2`. This follows the rule, which takes the name as the host's `%m` writes it; WAVEFORM 8 now says so. M's other names on Verilator follow the same `%m` (rule 8).
- **The other instance's last time slot.** When the model in `tb.u1` stops, W ends H in that time slot. W of the other instance may not have passed it that time slot's clock edge, so its file can lack the last time that the direct run's has (M8). The matrix therefore stops only `tb.u1`, and accepts the other file when it is the direct run's up to the end of a time slot.
- **The flush on Verilator.** On Verilator, `$stop` and `$fatal` end without final procedures. The file of the model that stopped ends with the last time slot before the stop, as WAVEFORM 8 says. A run without the flush of step 1 left the same file on 2026-12-07: Verilator's program writes C's streams out when it ends, so this matrix cannot see the flush. The unit test of step 1 sees it, by reading the file before the host ends.
- **`lib-create` writes no dump.** The matrix also checks that `lib-create` with the waveform options writes no dump and no database into its output directory.
- **Time.** About 13 seconds on the maintainer's Mac with 6 jobs.

## Step 4: the Ibex record

The record is [embed-ibex.json](../measurements/2026-12-07/embed-ibex.json), made by [embed-ibex.py](../measurements/2026-12-07/embed-ibex.py) as proposal 7 says.

- **The inputs.** The Ibex RTL of the earlier records (37 files), the bench's testbench unchanged, and the CoreMark image of BENCHMARKS. They stay outside the repository; the record gives their hashes.
- **The library.** `lib-create` made it with `ibex_core` as its top, once with the VM inside and once with native code inside.
- **The machine.** An Apple M5 Max (6 performance and 12 efficiency cores, 128 GiB) on macOS 27.2.1.
- **The builds.** kirimasim 0.6.0 at 11984850 in the release configuration, and Verilator 5.054 with one thread and the options of the earlier records. kirimasim's runs are four-state, with `--timescale=1us/1us`.
- **The runs.** Each of 5 blocks ran every arm at the full workload and at one cycle, in rotated order. All 5 blocks were accepted: the one-minute load stayed at 2.13 or below, under the limit of 9. Every full run had the CRCs and 433,198 cycles. The time of a run is the median of the full runs less the median of the one-cycle runs.

| Run | Inside | Median (s) | Against the direct run |
| --- | --- | ---: | --- |
| kirimasim directly, VM | — | 22.54 | — |
| kirimasim directly, native | — | 9.49 | — |
| Library in kirimasim, VM host | VM | 25.50 | +2.96 s (+13.1%) |
| Library in kirimasim, native host | VM | 25.48 | +2.94 s (+13.1%) |
| Library in kirimasim, VM host | native | 12.72 | +3.23 s (+34.0%) |
| Library in kirimasim, native host | native | 12.64 | +3.15 s (+33.1%) |
| Library in Verilator 5.054 | VM | 22.18 | −0.36 s (−1.6%) |
| Library in Verilator 5.054 | native | 9.59 | +0.10 s (+1.0%) |
| Verilator 5.054 directly | — | 0.09 | — |

### Readings

- **Under Verilator, the boundary costs little.** The library inside Verilator takes about the time of kirimasim's direct run of the same tier: within 0.4 s over 433,198 cycles. The core's buses cross the boundary at each clock edge.
- **Under kirimasim, about 3 s more.** As the host, kirimasim adds about 3 s, about 7 µs a cycle, whichever tier the host or the library runs. That is 13% over the direct VM run and 34% over the direct native run. The cost does not change with the host's tier, and the profile below places it in the host, outside the model.
- **Where the 3 s go.** Two looks at the run with native code on both sides, made after the record:
  - **A sample.** macOS's `sample` took 6 s of it. Of the samples of the thread that runs the simulation, 77% are inside the model's call (`kirima_embed_eval`), 2% in the call itself (the host's DPI-C call through libffi), and about 20% in the host's own scheduler and interpreter.
  - **The host's counts.** `--stats=json` over 10,000 cycles: the host executes 4,855,184 VM instructions, against 476,082 for the whole direct run, about 485 a cycle against 48.
  - **Why the VM.** W's process calls the library's imports, and CODEGEN_SPEC ("DPI-C calls and observation") keeps a process that calls an import on the VM in both tiers. So W runs on the VM even when the host is native, and builds its 40 or so arguments and its 20 output tests each time it wakes.
  - **What would help.** The cost of a VM process that calls DPI-C, or a native tier that calls imports, would lower it for every design that calls DPI-C; neither is part of M4. Under Verilator, W is compiled, which matches its small cost there.
- **The same results.** Each kirimasim arm wrote the same standard output in every run. Verilator's programs differ from run to run only in their closing report of time and memory.
- **The builds.** Timed once each:
  - `lib-create`: 1.1 s with the VM inside, 3.1 s with native code inside, for libraries of 8.0 MB and 8.9 MB;
  - Verilator's programs: about 3.2 to 3.4 s each.
- **Linux.** Proposal 7 leaves Linux out of the exit. A Linux record needs the maintainer's Linux machine, and is not made.
