# P7 exit measurements · 2026-12-19 JST

[日本語](README.ja.md) · [Exit record](../../../notes/p7-exit.md) · [Measured commit 039052772](https://github.com/kurochan001/kirimasim/commit/0390527726db569f24c7746ca80f28fc96cead37)

**1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h.** These results apply to this CVA6 synthesis view and firmware. The adaptive native scheduler can run small batches serially. The thread count is a limit.

Apple M5 Max, 18 cores, 128 GiB, macOS 27.2.1 arm64, Apple Clang 21.0.0. We alternated the order and used medians of five warm runs per condition. We kept local CI off this machine during timing. Short analysis commands overlapped two of the CVA6 runs (217.73 s with 4 threads, 216.17 s with 5). Both samples are kept. Without them, these two medians would be less than 0.5 s lower. Peak one-minute load at the measured boundaries was 7.03 (limit 9). No sample exceeded the limit. The records include options, input and binary hashes, individual timings and load. The measured driver still identified itself as 0.6.2. The 0.7.0 release commit changes the version and documentation.

## CoreMark and parallel execution M5

[Ibex samples](ibex.json) · [CVA6 samples](cva6.json) · [Batch samples](throughput.json) · [December 13 reference](../../2026-12-13/p15-m1-feedback/results.json)

Run the pinned saved SIR with `--tier=native`, the indicated state mode, `--max-scc-iter=65536` and a warm native cache. Supply the same `ram.hex` to each engine. Each pair includes a one-cycle control. The gates use the full time, including warm loading. Every full run validated CRCs `e9f5 e714 1fd7 8e3a e714` and firmware exit at 433,198 cycles for Ibex or 1,051,805 for CVA6. The kirimasim stdout digests also match the reference for each mode and cycle limit. The controls are recorded separately.

| Design | Native (s) | Reference (s) | Speed relative to reference |
| --- | ---: | ---: | ---: |
| Ibex four-state | 9.73923 | Icarus 14.0 devel 48.46737 | 4.9765× |
| Ibex two-state | 9.62808 | Verilator 5.054 0.10028 | 1.0416% |
| CVA6 two-state | 211.81272 | Verilator 5.054 0.84927 | 0.4010% |

Both Verilator models use one thread. The full Ibex times were 0.9963× and 1.0026× their respective December 13 medians. The two-state run retired about 485,075 instructions per simulated cycle including loading, or 483,210 after subtracting the control. This is above R1 (about 365,000). The 1.40% goal and R1–R4 remain with P15.

![1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h.](../../../diagrams/p7-cva6-exit.svg)

| Threads | Median (s) | Range (s) | Speed vs. 1 thread |
| --- | ---: | ---: | ---: |
| 1 | 211.813 | 211.610–212.371 | 1.0000× |
| 2 | 213.006 | 212.350–214.506 | 0.9944× |
| 3 | 213.054 | 211.902–213.700 | 0.9942× |
| 4 | 212.254 | 211.695–217.729 | 0.9979× |
| 5 | 213.105 | 211.945–216.170 | 0.9939× |
| 6 | 212.654 | 212.177–214.260 | 0.9960× |
| 7 | 212.742 | 211.686–213.358 | 0.9956× |
| 8 | 212.396 | 211.446–213.200 | 0.9973× |

For throughput, start separate processes together with `--sim-threads=1`, `2` or `4` and four simulation threads in total. Divide completed runs by the elapsed time from dispatch to the last completion. Each process runs the full firmware. This measures completed tests, including warm loading, without assuming perfect overlap.

| Concurrent runs | Threads per run | Batch median (s) | Runs per hour |
| --- | ---: | ---: | ---: |
| 4 | 1 | 240.830 | 59.79 |
| 2 | 2 | 220.651 | 32.63 |
| 1 | 4 | 210.961 | 17.06 |

## Fixed 25 and name lookup

[Daily samples](daily25.json) · [December 12 reference](../../2026-12-12/daily25.json) · [Name lookup](names.json)

Use the 25 source hashes and counts of the frozen daily manifest at `befffe9069ef` in kirimasim-tests. Dump SIR once per circuit. Run four-state VM and native at `+n=N` and `+n=1` and check both outputs. Divide the VM difference of medians by the native difference. The geometric mean was 1.22988× against 1.24216× earlier (99.01%). The largest increase in either tier was 5.43% for `nba_shift` on native. None crossed 10%.

The full `context_name_table` probe ran on all 25 and Ibex. Both modes found all 1,872 declarations. Fifteen designs loaded native code and eleven used the VM fallback. The probe checks frame names separately for automatic variables with run-time bodies. Ibex's `sv2v_cast_32` has no run-time body.

## SPI AVIP with UVM 2020.3.2

[Timing and manifest](spi.json) · [Coverage samples](spi-coverage.json) · [Candidate checks](spi-reference.json) · [W5 baseline B](../../2026-12-12/p7-w5-implemented/results.json)

Use unmodified `spi_avip` at `04d4c3ad` and Accellera's 2020.3.2 archive with `UVM_NO_DPI`. We verified all 339 files against the [lock](https://github.com/kurochan001/kirimasim-uvm-tests/blob/292eabf9893ed23235c37e797779bae2e646de9d/third_party/uvm.lock) before invoking `Series` in [the W1 tool](../../../../tools/uvm_workload_timing.py) with the manifest in `spi.json`. The standalone CLI checks a Git revision, so the archive check was separate. The old 2020.3.1 manifest is unchanged.

The four transfer tests produced two warnings instead of the old three. In 2020.3.2 `uvm_sequence_base.svh` suppresses `SEQPRTZMB` at run-phase cleanup by default. We required both remaining warnings (`NO_DPI_USED` and `NO_VISIT_CHECK` in the reference checks), the original finish times, five transfers at each width and the original scoreboard counts. The base test still has no transfers and one expected scoreboard error. Stdout matched byte for byte between source and saved SIR. Library versions differ from W5, so these ratios include the library change.

| Test | Source (s) | Saved SIR (s) | Source / W5 | Saved / W5 |
| --- | ---: | ---: | ---: | ---: |
| SpiBaseTest | 0.635 | 0.343 | 0.735 | 0.787 |
| SpiSimpleFd8BitsTest | 0.651 | 0.365 | 0.748 | 0.789 |
| SpiSimpleFd16BitsTest | 0.651 | 0.370 | 0.736 | 0.807 |
| SpiSimpleFd32BitsTest | 0.659 | 0.377 | 0.707 | 0.793 |
| SpiSimpleFd64BitsTest | 0.669 | 0.398 | 0.721 | 0.828 |

Adding the five medians gives 3.265 s from source and 2.444 s from saved SIR including one 0.592 s save. These sums are estimates of total time. For a transfer test, divide its time by five to include startup in the cost per transfer.

### Coverage overhead

The baseline omits `--coverage`. Functional collection adds `--coverage=<file>`. Code coverage rows also select `--code-coverage=<kinds>`, using matching SIR. Each cell is the median across tests of the per-test time ratio to collection off. In 300 measured runs (6 modes × 2 paths × 5 tests × 5 repetitions) stdout was unchanged. Each enabled mode produced the same SHA-256 for a given test on both paths and matched `files.coverage_sha256`.

| Collection | Source time ratio | Saved SIR time ratio |
| --- | ---: | ---: |
| off | 1.000 | 1.000 |
| functional | 1.365 | 1.734 |
| line | 1.386 | 1.762 |
| branch | 1.373 | 1.742 |
| toggle | 1.383 | 1.750 |
| line,branch,toggle | 1.398 | 1.798 |

### External comparison pending

Verilator 5.054 rejected two sequence references in `SpiSlaveAssertions.sv` at lines 77 and 82 with assertions enabled. Xezim 0.11.7 dev (`22a8ad2f`) matched all five finish times, scoreboard messages, reported coverage percentages and UVM counts. For each VCD signal we took the final value per picosecond and removed consecutive duplicates. Reset, clocks and chip select matched, but MOSI and MISO differed at all four transfer widths. Equivalent assertion and state handling in Xezim remains unconfirmed. Neither tool qualified for a speed ratio.
