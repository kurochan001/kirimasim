# P6 embedding M4: proposal

[日本語](p6-embedding-m4-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Status: approved the same day under the maintainer's standing approval of the recommended options, recorded with the commit that adds this note. [Execution record](p6-embedding-m4-execution.md). M4 of the [embedding plan](p6-embedding-plan.md) (in P7) covers three things:

- the waveforms that an embedded model writes, which the host cannot see into, with a file per instance;
- the place of the saved database of item 6b of [P8 preparation](p8-preparation.md);
- a record of the time of a large block.

Its exit, by the plan, is a waveform matrix that passes and a record that follows PERFORMANCE 5.3, with no speed target.

## What the code and a probe show

- **What runs today.** An embedded model runs its design's `$dumpfile` and `$dumpvars` as a direct run does (WAVEFORM 4). `lib-create` takes no `--wave`.
- **A probe.** On 2026-12-07, a design that calls `$dumpfile("dut.vcd"); $dumpvars;` ran as two instances, `tb.u1` and `tb.u2`, with kirimasim as the host. It showed three faults:
  1. Both instances write `dut.vcd`. The second overwrites the first without a warning. FST is the same.
  2. The root scope is written with the top's own name, `dut`. Rule 8 of LIB_EXPORT_SPEC 4 puts W's hierarchical name there (`tb.u1`), and the dump scopes' paths in the SIR are already renamed (`sir::renameRoot`). Only the written name is not.
  3. `$date` and `$version` are empty. A driver gives the Context the start date and kirimasim's version (WAVEFORM 3); the library's core gives neither.

  It also showed a difference that M8 allows. At time 40, H changes an input and calls `$finish` in one time slot, before W passes the change to M. The direct run's file has that time and the embedded one does not.
- **Reading FST.** `tests/tools/kirimasim_fst_dependency`, the test-only FST decoder of the CLI tests, can read the files of a matrix.
- **The Ibex bench.** The testbench `top` of the Ibex CoreMark bench of [BENCHMARKS](../BENCHMARKS.md) (433,198 cycles, with recorded CRCs) holds the clock and the memory and instantiates `ibex_core` directly. Its inputs (the testbench, the firmware and the RTL) stay outside the repository, as for the other Ibex records. On 2026-12-07, `lib-create --timescale=1us/1us --top=ibex_core` accepted the core of that RTL snapshot. Run once with kirimasim as the host, the VM on both sides, the testbench with W printed the same lines as the direct run, with the CRCs and the 433,198 cycles. The times of that run are not a record, as another build was running on the machine.

## Proposal 1: a dump file per instance

An embedded model's dump file is named as follows:

- **The name.** Take the name a direct run would use: the design's `$dumpfile`, `dump.vcd`, or `lib-create`'s `--wave` (proposal 4). Insert W's hierarchical name and a dot before its suffix, that is, before the last `.` of its base name, or at the end of the base name when it has none. For example, `dut.vcd` of the instance `tb.u1` becomes `dut.tb.u1.vcd`.
- **The inserted name.** Every byte of it other than ASCII letters, digits, `_`, `.`, `[`, `]`, `$` and `-` is written as `%` and two hexadecimal digits. So the backslash and the space of an escaped identifier, and a `/`, never change the directory.
- **The directory.** A relative name is taken from H's working directory, as a direct run takes it from its own (WAVEFORM 4).

Two instances never write one file. A direct run is unchanged.

## Proposal 2: the root of the scopes

An embedded model writes the components of W's hierarchical name, as `%m` writes them, as nested scopes of type `module`. The last component is the model's top scope. Its scopes and names then read as the subtree of a direct run of H's design that dumps that instance (`$dumpvars(0, tb.u1)`), so a viewer can open the files of several instances side by side.

H's own scopes above W may be named or generate blocks. The model cannot see them, so the dump calls them modules. This is a rule of the document.

## Proposal 3: the header

- **`$date`** is the time M was created, in the form of WAVEFORM 3.
- **`$version`** names the version of kirimasim that made the library, then the `$dumpfile` call as written or `--wave=<file>` as given to `lib-create`, as for a direct run.

The library's core gives the Context both, as a driver does. A library has no driver, so RUNTIME_ABI 9.3.8, under which only the driver reads outside inputs, gains that the library's core reads the time of day once, when it makes M.

## Proposal 4: `--wave` at `lib-create`

`lib-create` takes `--wave=<file>.fst|.vcd`, `--wave-scope` and `--wave-glitches` with their meanings in CLI.md 2.2, and the library holds them. Each instance dumps as a direct run with those options would, to its own file (proposal 1). Patterns of `--wave-scope` match the names of rule 8, which begin with W's hierarchical name.

## Proposal 5: the end of a dump

- **At the end of rule 10.** The dump is written out and closed at the end of rule 10, in W's `final` block, as a direct run's is at its end (WAVEFORM 4). It includes what changed in the last time slot and in M's final procedures.
- **When M ends itself.** When M ends itself in a call (rule 6), it also writes out what it has buffered, as `$dumpflush` does. A host that ends without final procedures (Verilator's `$stop` and `$fatal`, M14) then leaves a VCD complete up to M's end.
- **FST without a close.** An FST file is complete only when closed. What a reader makes of one that was never closed is not confirmed.

## Proposal 6: the place of 6b's database

`lib-create` reserves `<dir>/<name>.kdb` in its output directory for the saved database of item 6b. In P7 it writes nothing there, and no other product takes that name. P8 sets the contents, and identifies the database by the same inputs as the native model's identity, as 6b says.

## Proposal 7: the record

The record runs the Ibex CoreMark workload of BENCHMARKS, on macOS, by PERFORMANCE 5.3: a median of at least 5 runs after preparation, with the CRCs and the cycle count checked first, and the load and the machine recorded. It times four kinds of run:

1. kirimasim directly, VM and native;
2. the library inside kirimasim as the host, each tier inside under each tier of the host;
3. the library inside Verilator 5.054;
4. Verilator 5.054 directly, for reference.

**The library's top.** The library is made from the RTL with `ibex_core` as its top. H is the bench's testbench unchanged, compiled with W in place of the RTL. The core's buses then cross the boundary at each clock edge, as for an IP block embedded in a larger design. No file of the bench changes, and the record gives the hashes of its inputs. The testbench sets a time scale and the RTL does not, which 3.14.2.3 makes an error, so kirimasim's runs and `lib-create` take `--timescale=1us/1us`; W sets none either and takes that default in H. Verilator takes the options of the earlier records. Linux needs the maintainer's Linux machine and is not part of the exit.

## Proposal 8: M4's steps

1. Proposals 1 to 5, in the kernel's dump and the library's core, with unit tests. The specifications gain them:
   - WAVEFORM gains a section on embedded models;
   - CLI.md gains `lib-create`'s `--wave` options;
   - LIB_EXPORT_SPEC 1 gains the reserved name.
2. The waveform matrix, which has three parts:
   - **What runs.** Two instances of a library with VCD and with FST, each under kirimasim as the host on both tiers and under Verilator.
   - **The comparison.** Each instance's file against the direct run's dump of that instance, with `$date` and the version set aside; FST is compared through the test decoder.
   - **The rest.** The name rule of proposal 1 on escaped and generate names, and the end of proposal 5 under `$stop` on Verilator.
3. 6b's reserved name: the documents, and a test that `lib-create` writes nothing there.
4. The Ibex record.

## Not confirmed

- **FST readers.** What readers make of an FST file that was never closed (proposal 5).
- **The last time slot.** How the matrix compares a dump whose last time slot differs by M8, as in the probe. Step 2 either ends H's runs in a time slot of their own or sets that slot aside, and the record says which.

## Approvals this note needs

1. Proposal 1: a file per instance, named by inserting W's hierarchical name before the suffix (recommended).
2. Proposal 2: the root of the scopes, with H's scopes written as modules (recommended).
3. Proposal 3: the header (recommended).
4. Proposal 4: `--wave`, `--wave-scope` and `--wave-glitches` at `lib-create` (recommended).
5. Proposal 5: the end, with the flush when M ends itself (recommended).
6. Proposal 6: `<dir>/<name>.kdb` reserved for 6b (recommended).
7. Proposal 7: the record, its runs and its top (recommended).
8. Proposal 8: the steps. The plan keeps one milestone in work at a time unless the maintainer chooses otherwise. M4 starts while M3's steps 2 and 3 wait: one for a Linux machine, the other for runners that the release CI of 0.6.0 frees. M4 changes nothing that M3 checks except the dumps, which M3's matrix does not write (recommended).
