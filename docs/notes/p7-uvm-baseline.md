# P7: spi_avip by stage, the first timed series

[日本語](p7-uvm-baseline.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-11, measured again on 2026-12-12. Base `8d627413`. Status: **approved on 2026-12-12**, all three questions as recommended (below). The [workloads note](p7-uvm-workloads.md#rerun-2026-12-11) left `spi_avip` ready for the measurements of PERFORMANCE 5.3; on 2026-12-08 the maintainer chose it as the one UVM workload of PERFORMANCE 2 for now. This note records the first timed series of it, split by stage, with where the time goes, and proposes the P7 work it points to. It changes nothing under `src/`, `tests/` or `docs/spec/`; each work item below starts with its own proposal.

## How it ran

- **Host:** a cloud virtual machine, Intel Xeon at 2.10 GHz, 2 logical CPUs, 8 GiB, Ubuntu 24.04.5 (Linux 6.18, x86-64), GCC 13.3.0. It is not the maintainer's measurement host, so these figures are a first series to aim the work, not P7's reference numbers.
- **Build:** the `release` preset at `8d627413`, with Z3, run on the VM tier with seed 0.
- **Workload and library:** `spi_avip` at `04d4c3ad` and Accellera uvm-core 2020.3.1 (`78c06547`) with `UVM_NO_DPI`, as in the [workloads note](p7-uvm-workloads.md), cloned outside the repository. The command is the rerun's: `--compat=vcs --timescale=1ns/1ps`, `-f ../SpiCompile.f` from `sim/synopsysSim`.
- **Tests:** `SpiBaseTest` and the four full-duplex tests `SpiSimpleFd8BitsTest`, `Fd16`, `Fd32` and `Fd64`. Each of the four sends five transfers of its width in each direction.
- **Method:** five iterations of every condition, the order reversed on alternate iterations, wall-clock and CPU time and peak RSS of each process from `wait4`. The one-minute load stayed at or below 1.0 (half the logical CPUs) before and after every sample. Every run of a test printed the same standard output.
- **Host speed:** a first series at `da750929` the evening before took 18 to 48% longer by condition, slang alone included (0.52 s against 0.37 s), whose code did not change; the commits between (`0e6d4da2`, `c6069a43`) left the saved SIR and the event counters byte for byte the same. The host's speed varies between sessions, so only comparisons within one series hold. This note gives the second series; the record keeps the first one's medians.
- **Scratch builds of the same code, not committed:** one put steady-clock timers around the stages and counted and timed the collections; one counted the work of the write propagation (at `da750929`, whose lowering is the same); one raised the 64 MiB limit of saved SIR (below), only to time the saved-SIR conditions. Their numbers are marked as coming from them.
- **Stacks:** sampled by attaching gdb repeatedly to the running process, about one sample per 18 ms, with the release build's function names. No profiler was installed.

[Record](../measurements/2026-12-11/p7-spi-avip-stages.json)

## Results

All five tests end with code 0 at the same times on every run. The three wider tests had not been run before.

| Test | End | Byte comparisons passed, each direction | `UVM_ERROR` | Pending property attempts |
| --- | --- | --- | --- | --- |
| `SpiBaseTest` | 100 ns | 0 | 1 (the scoreboard saw no transfer, as in the rerun) | 0 |
| `SpiSimpleFd8BitsTest` | 2,210 ns | 5 | 0 | 4 |
| `SpiSimpleFd16BitsTest` | 3,810 ns | 10 | 0 | 4 |
| `SpiSimpleFd32BitsTest` | 7,010 ns | 20 | 0 | 4 |
| `SpiSimpleFd64BitsTest` | 13,410 ns | 40 | 0 | 4 |

Time by condition, median of five (range), and median peak RSS:

| Condition | Time (s) | Peak RSS (MiB) |
| --- | --- | --- |
| `kirimasim parse`: slang alone | 0.37 (0.36–0.38) | 186 |
| `--dump-sir=0`: slang, lowering, the verifier and the island tables, no run | 1.77 (1.73–1.82) | 491 |
| From source, `SpiBaseTest` | 2.13 (2.08–2.24) | 490 |
| From source, `Fd8` | 2.39 (2.26–2.49) | 491 |
| From source, `Fd64` | 2.72 (2.65–2.77) | 491 |
| `--dump-sir=1`, scratch build | 2.21 (2.14–2.29) | 491 |
| From saved SIR, `SpiBaseTest`, scratch build | 1.51 (1.50–1.59) | 315 |
| From saved SIR, `Fd8`, scratch build | 1.64 (1.63–1.78) | 315 |
| From saved SIR, `Fd64`, scratch build | 2.04 (2.00–2.26) | 315 |

The stages of `Fd8` from source, by the timers (median of five runs, seconds; the shares are of the 2.53 s that the same runs took, and the rest, 0.11 s, is process start and end, output and waveforms):

| Stage | Time | Share of the run |
| --- | --- | --- |
| slang: parse, elaborate with diagnostics, analysis | 0.34 | 13% |
| Lowering to SIR | 1.01 | 40% |
| of which propagating what subroutines write (`Lowerer::finishDesign`) | 0.47 | 19% |
| The verifier | 0.11 | 4% |
| Island tables (`analysis::analyzeIslands`), which ended with no table | 0.26 (0.20–0.40) | 10% |
| The simulation (`vm::run`) | 0.69 | 27% |

The simulation alone and the collections of the heap, by the same timers (median of five):

| Test | Simulation (s) | Safe points | Collections | Time collecting (s) |
| --- | --- | --- | --- | --- |
| `SpiBaseTest` | 0.51 | 269 | 269 | 0.10 |
| `Fd8` | 0.69 | 1,862 | 1,862 | 0.22 |
| `Fd16` | 0.76 | 3,022 | 3,022 | 0.28 |
| `Fd32` | 0.89 | 5,342 | 5,342 | 0.38 |
| `Fd64` | 1.10 | 9,982 | 9,982 | 0.56 |

**Time per transfer.** Against `SpiBaseTest`, the simulation spends about 36 ms per 8-bit transfer, (0.69 − 0.51) / 5, then 51, 76 and 117 ms per 16-, 32- and 64-bit transfer: about 25 ms plus 1.4 ms per bit. Collecting is 67% of the 8-bit test's added time and 79% of the 64-bit test's. For comparison, P5.1 measured 3.83 µs per analysis-FIFO transaction on the M5 Max; a transfer here passes through the sequences, both BFMs, the monitors and the scoreboard over about 400 ns of simulated time, so the two are not the same measure.

P5.1's 48.3 s for compiling a checkpoint test with the UVM package from source (0.4.0, M5 Max) is not comparable with the 2.1 to 2.7 s here: the design, the build and the host differ. Whether the change comes from work since 0.4.0 is not confirmed.

## Findings

**F1. Saved SIR cannot hold `spi_avip`.** The head refuses `--dump-sir=1` with exit code 2: the design's format-1 text is 69,492,285 bytes, 3.6% above the 64 MiB limit of CLI.md 2.3 (67,108,864 bytes), while its format-0 dump is 13,347,222 bytes. Format 1 writes each type in full where it is used: 312,589 type records of 1,997 distinct values, 29% of the bytes (the void type alone 104,519 times), and the field names with their `=` take 43%. With the limit raised in a scratch build, the saved design ran every test with the same output, and each test took 0.6 to 0.75 s less from saved SIR than from source, though those runs also made the island tables' key (F2).

**F2. The island tables are silently absent for this design, and their key costs time on every run.** CODEGEN_SPEC keys the tables with the SHA-256 of the canonical (format-1) SIR text. `makeTableKey` prints the whole design to compute it; when the text passes 64 MiB, the print returns nothing, `analyzeIslands` returns no table, and the run goes on without islands and without a message. Here that costs 0.26 s, 10% of the run, for no result. With the limit raised, the key is made, and printing and hashing the 69 MB took about a quarter of the samples of the saved-SIR runs (35 of 148), as much as reading the saved design (33). `0e6d4da2` lifted the limit for the coverage format's identity only; the tables' key still uses the limited print. The same holds for any design over 64 MiB, RTL included; which of the project's RTL workloads come near it is not confirmed.

**F3. Propagating what subroutines write is 19% of the run.** The fixpoint in `Lowerer::finishDesign` has 3,727 callers and 165,719 call edges, as a virtual call takes every override of its method in the design. It ran 14 passes and 25,211 caller visits; each visit indexes again all the ranges the caller already holds, 12,881,196 in all, for 2,034,889 ranges at the end. `f603ee1a` and `b91a7117` already index the ranges by slot; the index is still built again on each visit. That code keeps the order in which ranges are found, as the order reaches the SIR.

**F4. The heap is collected at every safe point.** Every safe point of these runs collected: 9,982 times in `Fd64`, 0.56 s of its 1.10 s of simulation (51%), and 41 of the 64 stack samples inside the simulation of that test from saved SIR were in `collectRoots`. The time grows with the number of safe points, so with the length of the test: collecting is two thirds to four fifths of what each transfer adds. The commits of 2026-12-11 and 12 (`f43e934e` to `c6069a43`) already made each collection cheaper; how often to collect is the remaining lever.

**F5. The rest of lowering.** `lowerClasses` with `fillVirtualTable` held 18 of the 166 samples of the from-source runs (11%), and the verifier 4% of the run. No item is proposed for them yet.

## Proposed work

Each item starts with a proposal: the rule, the one place that implements it, the tests, and for those that change a specification, its text. Nothing is implemented before approval.

| Item | Finding | What | Needs | Expected effect here |
| --- | --- | --- | --- | --- |
| W1 | — | `tools/uvm_workload_timing.py`: the conditions of this note on a given build, workload and library, written to a record with the fields of PERFORMANCE 5.3, so that every later item is measured the same way on the maintainer's host | A new tool; nothing new to install | — |
| W2 | F4 | Collect at a safe point only when the heap has grown by a set amount since the last collection, a deterministic trigger, instead of at every safe point | A rule for what may observe when collection happens (to be found: for example weak references and counters), in the specification that holds the heap's rules | Most of 0.22 s of `Fd8` and 0.56 s of `Fd64`; the share grows with the test |
| W3 | F2 | Tables made and used in the same VM run carry no design digest; the digest is computed only where a table meets generated code or leaves the run, once per run, streamed into SHA-256 with no 64 MiB limit (the native tier's `matchesIslandAnalysis` prints and hashes the design a second time today) | An amendment of CODEGEN_SPEC's key: when the digest is needed, and that it covers designs whose text passes the file limit | 0.26 s per VM run here; island tables back for designs over 64 MiB on both tiers |
| W4 | F3 | The same propagation with each caller's index kept across passes, and only callers whose callees grew visited again; the SIR byte for byte the same | Nothing in the specifications; `--dump-sir=0` and `=1` equal before and after on `spi_avip`, the UVM short sets and the suite's dumps | Most of 0.47 s |
| W5 | F1 | Saved SIR that holds `spi_avip`: (a) raise the limit of CLI.md 2.3, for example to 256 MiB; or (b) a format 2 that refers to the type table and omits default fields | (a) an amendment of CLI.md; (b) SIR_SPEC and the reader and writer | Compiling once for many tests: 0.6 to 0.75 s saved per test after the first, more with W3 |

**Recommended order:** W1, then W2, W3, W4 and W5 (a). W2 comes first of the code because a UVM regression runs many transfers, and its share grows with them while the others stay fixed per run. W3 before W4 because it also restores islands on large designs. For W5, (a) now; (b) only if reading saved SIR becomes the larger cost once W2 and W3 are in.

**A later candidate, not proposed now:** a virtual call's targets restricted to the overrides that the receiver's static class can reach. It would shrink F3's call graph, but it changes the write sets in SIR, so the SIR dumps that include virtual calls change with it, which needs its own proposal and a pull request of expected values.

## Questions for the maintainer

1. Approve the items and the order above, each to come back as its own proposal?
2. For W5, (a) raising the limit, or (b) a new format?
3. Is this series enough to aim the work, with each item measured before and after on the maintainer's host, or should the series be repeated there first?

**Answered on 2026-12-12, all as recommended:** the five items in the order W1, W2, W3, W4, W5, each coming back as its own proposal before any code; for W5, (a) raising the limit; and this series aims the work, with each item measured before and after on the maintainer's host. W1's proposal: [timing tool](p7-uvm-timing-tool-proposal.md). W2's: [collection under pressure](p7-w2-collection-pressure-proposal.md). W3's: [design digest](p7-w3-design-digest-proposal.md). W4's: [write propagation](p7-w4-write-propagation-proposal.md), which found that the change named in the table above would save little, and proposes another. W5's: [saved-SIR limit](p7-w5-saved-sir-limit-proposal.md).

## Not confirmed

- The same series on the maintainer's measurement host, and on macOS.
- Whether `SpiBaseTest`'s `UVM_ERROR` is what the AVIP reports on other tools.
- The other tests of `spi_avip`, beyond the five here.
- The effect of the island tables on `spi_avip`'s simulation time, when they exist.
- The format-1 size of Ibex and of the CVA6 synthesis view, against the 64 MiB limit.
- The rule of collection timing that W2 needs: which behaviours can observe it.
