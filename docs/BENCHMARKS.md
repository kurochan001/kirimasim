# Performance measurements

[日本語](BENCHMARKS.ja.md) · This English text is the main version.

Elapsed time measures speed under the recorded conditions, while
[PerfCount](GLOSSARY.md#perfcount) measures operation counts without establishing
elapsed-time performance.

## Peak memory on Linux

For a run with `--tier=native`, measure the simulator's own peak by sampling
`VmHWM` in `/proc/<pid>/status`, as [bench.py](../tools/bench.py) does.
A short run can end between samples. GNU `time -f %M` can include the peak of
a child that the simulator waited for. Even on a cache hit, kirimasim queries
the C++ compiler with `--version` to identify the cached model. Time that
command separately when comparing small designs with `--tier=vm`. The two
peaks do not add up to the total memory in use at any one time.

## Host instructions and parallel work · December 23, 2026

[Ibex and CVA6 counts, Xezim comparison and interactive report](measurements/2026-12-23/native-parallel/README.md)

With up to eight simulation threads, workers received no work on Ibex and performed 0.0054% of island member evaluations in the first 20,000 cycles on CVA6.

<a id="p7-exit"></a>

## P7 exit · December 19, 2026

[All measurements and controls](measurements/2026-12-19/p7-exit/README.md) · [Decision](notes/p7-exit.md)

On Apple M5 Max at `039052772`, four-state Ibex reached 4.98× Icarus and two-state Ibex reached 1.0416% of Verilator. Two-state CVA6 reached 0.4010% of Verilator. Native speed on the fixed 25 retained 99.01% of the reference geometric mean. SPI passed all ten time limits with UVM 2020.3.2. External UVM timing remains pending.

[![1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h.](diagrams/p7-cva6-exit.svg)](measurements/2026-12-19/p7-exit/README.md)

<a id="p7-g6"></a>

## SPI UVM timing and coverage cost (P7 G6, 2026-12-17)

At `8ebbc67a0c9c` on an Apple M5 Max, each of the five `spi_avip` tests produced the same stdout from source and saved SIR. All ten medians were within the 1.05× limit relative to [W5](#p7-spi-avip). The one-minute load peaked at 7.24 during timing, below the limit of 9. The earlier series peaked at 15.76 and remains exploratory.

| Median of five runs per test | From source | From saved SIR |
| --- | ---: | ---: |
| Range across five tests | 0.6203–0.6518 s | 0.2994–0.3322 s |
| Sum of medians | 3.1779 s | 1.5885 s |
| Including one save (0.5689 s) where needed | 3.1779 s | 2.1574 s |

The totals estimate one run of each test. A separate series measured functional, line, branch and toggle coverage in 300 timed simulations. Enabling all four cost 1.395× the time from source and 1.787× from saved SIR, taking the median of the five per-test ratios. [Per-test results, measurement conditions and samples](measurements/2026-12-17/p7-g6/summary.md)


<a id="ibex-0-7-6"></a>

## Ibex / CoreMark with kirimasim 0.7.6 (2027-01-02)

On the same Apple M5 Max (macOS 27.3, arm64), we timed one CoreMark iteration using the [inputs from the 0.7.5 runs](#ibex-0-7-5). We ran the published macOS binaries of 0.7.6 and 0.7.5 in native mode with the same SIR, firmware and options.

We warmed each setting with a one-cycle run and a full run. We then ran one simulator at a time, rotating the starting configuration in each round and alternating the order of the full and one-cycle runs. All 28 full runs matched the five CRCs and finished at cycle 433,198 with firmware exit code 0.

![Ibex / CoreMark runtime · 2027-01-02 · One iteration · 433,198 cycles · Median of 7 runs · Shorter is faster. Four-state kirimasim 0.7.6 native 1.5618 s, kirimasim 0.7.5 native 1.5471 s, kirimasim 0.7.4 native † 1.6240 s, kirimasim 0.7.3 native † 5.1791 s, Xezim 0.11.8 standard † 5.2387 s, Xezim 0.11.8 JIT † 4.6405 s, Xezim 0.11.8 AOT † 4.6741 s, Xezim 0.11.8 PGO + AOT † 4.1635 s. Two-state kirimasim 0.7.6 native 1.4313 s, kirimasim 0.7.5 native 1.4646 s, kirimasim 0.7.4 native † 1.4594 s, kirimasim 0.7.3 native † 5.0465 s, Verilator 5.054 † 0.1075 s. † December 29–30, 2026 measurements](diagrams/ibex-coremark-0.7.6.svg)

Each row gives the median and range of full runs, the median CPU time (user plus system) of those runs and the median wall time of a one-cycle run. All times are in seconds. The bars show the full wall time without subtracting the one-cycle time.

| Engine | States | Wall time | Range | CPU time | One cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.6 native | 4 | 1.5618 | 1.539–1.589 | 1.510 | 0.0847 |
| kirimasim 0.7.5 native | 4 | 1.5471 | 1.509–1.565 | 1.500 | 0.0903 |
| kirimasim 0.7.6 native | 2 | 1.4313 | 1.414–1.466 | 1.400 | 0.0883 |
| kirimasim 0.7.5 native | 2 | 1.4646 | 1.460–1.495 | 1.420 | 0.0867 |

Builds and warm-ups are excluded. We retained every pair, including those recorded during other work on the host. The December measurements marked † excluded runs above a load limit. Small differences between medians across these series may reflect host load.

- [kirimasim 0.7.6 / 0.7.5 samples, options and hashes](measurements/2027-01-02/ibex-coremark-0.7.6.json) · one-minute load at start and exit 3.42–4.98.

We measured kirimasim during the local test suite and repeated the entire series when it finished. The chart and table use the repeat for both versions. [The first series](measurements/2027-01-02/ibex-coremark-0.7.6-during-tests.json) gave four- and two-state medians of 2.1738 and 1.9985 s for 0.7.6 and 2.1100 and 1.8567 s for 0.7.5.

<a id="cva6-0-7-6"></a>

## CVA6 / CoreMark with kirimasim 0.7.6 (2027-01-01 – 2027-01-02)

On the same Apple M5 Max (macOS 27.3, arm64), we timed one CoreMark iteration using the [inputs from the 0.7.5 runs](#cva6-0-7-5). We ran the published macOS binaries of 0.7.6 and 0.7.5 in native mode with the same SIR, firmware and options. We used the CVA6 synthesis view. We measured the four Xezim 0.12.0 configurations in a separate series with the same firmware. Each matched the AXI trace at 200 and 2,000 cycles.

We warmed each setting with a one-cycle run and a full run. We then ran one simulator at a time, rotating the starting configuration in each round and alternating the order of the full and one-cycle runs. All 40 full runs matched the five CRCs and finished at cycle 1,051,805 with firmware exit code 0.

![CVA6 / CoreMark runtime · 2027-01-01 – 2027-01-02 · One iteration · 1,051,805 cycles · Median of 5 runs · Shorter is faster. Each panel has its own scale. Four-state kirimasim 0.7.6 native 43.512 s, kirimasim 0.7.5 native 43.163 s, kirimasim 0.7.4 native † 44.994 s, Xezim 0.12.0 standard 2170.71 s, Xezim 0.12.0 JIT 1679.67 s, Xezim 0.12.0 AOT 1768.79 s, Xezim 0.12.0 PGO + AOT 1593.88 s. Two-state kirimasim 0.7.6 native 43.438 s, kirimasim 0.7.5 native 43.253 s, kirimasim 0.7.4 native † 44.713 s, Verilator 5.054 † 0.8631 s. † December 29–30, 2026 measurements](diagrams/cva6-coremark-0.7.6.svg)

Each row gives the median and range of full runs, the median CPU time (user plus system) of those runs and the median wall time of a one-cycle run. All times are in seconds. The bars show the full wall time without subtracting the one-cycle time.

| Engine | States | Wall time | Range | CPU time | One cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.6 native | 4 | 43.512 | 43.477–43.593 | 43.420 | 0.6002 |
| kirimasim 0.7.5 native | 4 | 43.163 | 43.103–43.421 | 43.070 | 0.6053 |
| Xezim 0.12.0 standard | 4 | 2170.71 | 1626.20–3012.46 | 2143.570 | 0.2873 |
| Xezim 0.12.0 JIT | 4 | 1679.67 | 1639.45–2634.69 | 1677.260 | 0.3213 |
| Xezim 0.12.0 AOT | 4 | 1768.79 | 1651.60–3158.13 | 1766.120 | 0.7712 |
| Xezim 0.12.0 PGO + AOT | 4 | 1593.88 | 1459.90–6971.01 | 1559.950 | 0.7566 |
| kirimasim 0.7.6 native | 2 | 43.438 | 43.416–43.523 | 43.370 | 0.6083 |
| kirimasim 0.7.5 native | 2 | 43.253 | 43.125–43.334 | 43.160 | 0.6056 |

Builds and warm-ups are excluded. We retained every pair, including those recorded during other work on the host. The December measurements marked † excluded runs above a load limit. Small differences between medians across these series may reflect host load.

- [kirimasim 0.7.6 / 0.7.5 samples, options and hashes](measurements/2027-01-02/cva6-coremark-0.7.6.json) · one-minute load at start and exit 3.08–4.88.
- [Xezim 0.12.0 samples, options and hashes](measurements/2027-01-01/cva6-coremark-xezim-0.12.0.json) · one-minute load at start and exit 3.05–44.69.

We measured kirimasim during the local test suite and repeated the entire series when it finished. The chart and table use the repeat for both versions. [The first series](measurements/2027-01-02/cva6-coremark-0.7.6-during-tests.json) gave four- and two-state medians of 60.204 and 52.149 s for 0.7.6 and 58.194 and 51.707 s for 0.7.5.

<a id="p15-coremark-2026-12-13"></a>

<a id="ibex-0-7-5"></a>

## Ibex / CoreMark with kirimasim 0.7.5 (2026-12-29)

We repeated the [runs with 0.7.4](#ibex-0-7-4) with the published macOS archives of kirimasim 0.7.5, 0.7.4 and 0.7.3, and ran Xezim and Verilator again in the same rounds. The inputs, the options, the method, the host and the files of the other simulators were the same. We did not run Icarus, whose 49 s are in the [runs with 0.7.4](#ibex-0-7-4). The figure leaves out the VM, which is in the table: bars that long make the others hard to compare.

| Engine | States | Full median (s) | Range (s) | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.5 native | 4 | 1.5546 | 1.523–1.588 | 0.0784 | 79,750 |
| kirimasim 0.7.4 native | 4 | 1.6240 | 1.529–1.756 | 0.0787 | 79,679 |
| Xezim 0.11.8, PGO + AOT | 4 | 4.1635 | 4.038–5.032 | 0.0975 | 203,764 |
| Xezim 0.11.8, JIT | 4 | 4.6405 | 4.530–4.871 | 0.0983 | 225,245 |
| Xezim 0.11.8, AOT | 4 | 4.6741 | 4.507–4.951 | 0.1090 | 222,898 |
| kirimasim 0.7.3 native | 4 | 5.1791 | 5.044–5.868 | 0.0746 | 291,416 |
| Xezim 0.11.8, standard | 4 | 5.2387 | 5.185–6.558 | 0.0276 | 264,365 |
| kirimasim 0.7.5 VM | 4 | 15.7608 | 15.441–18.238 | 0.0340 | 733,680 |
| Verilator 5.054 | 2 | 0.1075 | 0.102–0.120 | 0.0173 | 6,494 |
| kirimasim 0.7.5 native | 2 | 1.4366 | 1.410–1.580 | 0.0687 | 74,360 |
| kirimasim 0.7.4 native | 2 | 1.4594 | 1.417–1.693 | 0.0665 | 74,281 |
| kirimasim 0.7.3 native | 2 | 5.0465 | 4.971–6.154 | 0.0671 | 287,533 |
| kirimasim 0.7.5 VM | 2 | 15.8205 | 15.441–17.923 | 0.0333 | 735,538 |

[![Median wall time for one CoreMark iteration on Ibex on December 29, 2026. Four-state results were kirimasim 0.7.5 native 1.5546 s, kirimasim 0.7.4 native 1.6240 s, Xezim 0.11.8 PGO + AOT 4.1635 s, Xezim 0.11.8 JIT 4.6405 s, kirimasim 0.7.3 native 5.1791 s, Xezim 0.11.8 5.2387 s. Two-state results were Verilator 5.054 0.1075 s, kirimasim 0.7.5 native 1.4366 s, kirimasim 0.7.4 native 1.4594 s, kirimasim 0.7.3 native 5.0465 s.](diagrams/ibex-coremark-0.7.5.svg)](diagrams/ibex-coremark-0.7.5.svg)

0.7.5 runs Ibex at the speed of 0.7.4. Its instructions per cycle are 0.1% more in both modes, and the differences in time, 4% in four-state mode and 2% in two-state mode, are within the spread of the runs. The steps for speed in 0.7.5 are for test benches ([what they are](SPEEDUPS.md#from-074-to-075)). Four-state native ran at 3.33× the speed of 0.7.3, at 3.37× the speed of Xezim's standard configuration and at 2.68× the speed of its fastest one, PGO + AOT. Against the VM it reached 10.1×. In two-state mode native reached 7.5% of the speed of Verilator.

0.7.5 uses more memory: 53.5 MB in four-state native, against 34.5 MB with 0.7.4. One cause is the environment of Z3, which 0.7.5 makes at the start of every run; since then it is made only when a call of `randomize()` needs it. The other causes are not confirmed.

The warm-up runs filled the caches, so the times contain no compilation. All 91 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 433,198. The one-minute load at the start and end of each accepted sample ranged from 4.69 to 8.88. [Samples, loads and hashes](measurements/2026-12-29/ibex-coremark-0.7.5.json)

<a id="cva6-0-7-5"></a>

### One CoreMark iteration on CVA6 with 0.7.5 (2026-12-29 – 2026-12-30)

We used the [same CVA6 synthesis view, firmware and single-threaded Verilator model](#cva6-0-7-4) with the published macOS archives of kirimasim 0.7.5 and 0.7.4 on an Apple M5 Max. After warming the caches, we ran five rounds with one simulator at a time and one simulation thread. We rotated the first engine and alternated the order of the full and one-cycle runs. Times include startup and exclude compilation.

| Engine | States | Full median (s) | Range (s) | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.5 native | 4 | 44.793 | 44.449–46.057 | 0.575 | 707,206 |
| kirimasim 0.7.4 native | 4 | 44.994 | 44.750–46.312 | 0.570 | 706,559 |
| Verilator 5.054 | 2 | 0.863 | 0.858–0.881 | 0.016 | 21,931 |
| kirimasim 0.7.5 native | 2 | 44.610 | 44.532–46.027 | 0.560 | 719,086 |
| kirimasim 0.7.4 native | 2 | 44.713 | 44.520–45.608 | 0.557 | 718,469 |

[![CVA6 / CoreMark runtime · 2026-12-29 – 2026-12-30 · One iteration · 1,051,805 cycles · Median of five runs per setting · Shorter is faster. Four-state kirimasim 0.7.5 native 44.793 s, kirimasim 0.7.4 native 44.994 s. Two-state Verilator 5.054 0.863 s, kirimasim 0.7.5 native 44.610 s, kirimasim 0.7.4 native 44.713 s.](diagrams/cva6-coremark-0.7.5.svg)](diagrams/cva6-coremark-0.7.5.svg)

All 25 accepted full runs matched the five CRCs, firmware exit code 0 and final cycle 1,051,805. One-minute load ranged from 2.62 to 4.96 at the boundaries of accepted samples. [Samples, loads and hashes](measurements/2026-12-29/cva6-coremark-0.7.5.json)

<a id="ibex-0-7-4"></a>

## Ibex / CoreMark with kirimasim 0.7.4 (2026-12-26)

We repeated the [runs with 0.7.3](#ibex-2026-12-26) with kirimasim 0.7.4, and ran 0.7.3 and the other simulators again in the same rounds. The 0.7.4 archive was not published yet, so we built the executable on the measuring host from [`73b756fcd`](https://github.com/kurochan001/kirimasim/commit/73b756fcd3ae454de3b0062328f7cfc6a2984f61) with the steps of the release workflow: ThinLTO and a recorded profile, as in the 0.7.3 archive. The inputs, the options, the method and the files of the other simulators were the same. The host was an Apple M5 Max with macOS 27.3 arm64.

| Engine | States | Full median (s) | Range (s) | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.4 native | 4 | 1.5406 | 1.529–1.845 | 0.0739 | 79,672 |
| Xezim 0.11.8, PGO + AOT | 4 | 4.0368 | 4.012–5.531 | 0.0731 | 203,743 |
| Xezim 0.11.8, JIT | 4 | 4.5143 | 4.488–4.529 | 0.0949 | 225,236 |
| Xezim 0.11.8, AOT | 4 | 4.5214 | 4.439–6.065 | 0.0772 | 222,885 |
| kirimasim 0.7.3 native | 4 | 5.0008 | 4.945–5.020 | 0.0715 | 291,393 |
| Xezim 0.11.8, standard | 4 | 5.1937 | 5.138–5.235 | 0.0261 | 264,347 |
| kirimasim 0.7.4 VM | 4 | 15.3181 | 15.143–19.163 | 0.0304 | 734,665 |
| Icarus 14.0 devel | 4 | 48.9758 | 48.366–49.466 | 0.0249 | 2,637,750 |
| Verilator 5.054 | 2 | 0.1039 | 0.102–0.117 | 0.0160 | 6,492 |
| kirimasim 0.7.4 native | 2 | 1.4187 | 1.410–1.614 | 0.0646 | 74,287 |
| kirimasim 0.7.3 native | 2 | 4.9323 | 4.898–4.963 | 0.0622 | 287,506 |
| kirimasim 0.7.4 VM | 2 | 15.2010 | 15.146–16.286 | 0.0300 | 736,405 |

[![Median wall time for one CoreMark iteration on Ibex on December 26, 2026. Four-state results were kirimasim 0.7.4 native 1.5406 s, Xezim 0.11.8 PGO + AOT 4.0368 s, Xezim 0.11.8 JIT 4.5143 s, kirimasim 0.7.3 native 5.0008 s, Xezim 0.11.8 5.1937 s, kirimasim 0.7.4 VM 15.3181 s, Icarus 14.0 devel 48.9758 s. Two-state results were Verilator 5.054 0.1039 s, kirimasim 0.7.4 native 1.4187 s, kirimasim 0.7.3 native 4.9323 s, kirimasim 0.7.4 VM 15.2010 s.](diagrams/ibex-coremark-0.7.4.svg)](diagrams/ibex-coremark-0.7.4.svg)

Four-state native ran at 3.25× the speed of 0.7.3, with 73% fewer instructions. It ran at 3.37× the speed of Xezim's standard configuration and at 2.62× the speed of its fastest one, PGO + AOT. Against Icarus it reached 31.8×, and against the VM 9.9×. In two-state mode native reached 7.3% of the speed of Verilator, up from 2.1% with 0.7.3.

The warm-up runs filled the caches, so the times contain no compilation. All 84 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 433,198. The one-minute load at the start and end of each accepted sample ranged from 2.72 to 8.27. Two rounds with a load above 9 were repeated. [Samples, loads and hashes](measurements/2026-12-26/ibex-coremark-0.7.4.json)

On December 27 we compared the published macOS archive with that executable, native on Ibex and CVA6 in both modes and the VM on Ibex in four-state mode. The archive took 0.01% to 0.03% fewer instructions and 0.5% to 2.3% less time, which is within the variation between runs. The tables here therefore hold for the archive too. [Samples](measurements/2026-12-27/archive-0.7.4.json)

<a id="cva6-0-7-4"></a>

### One CoreMark iteration on CVA6 with 0.7.4

The runs of [December 19](measurements/2026-12-19/p7-exit/README.md) again, with the same saved design, firmware and Verilator model, and the executables above. Each configuration ran five times.

| Engine | States | Full median (s) | Range (s) | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| kirimasim 0.7.4 native | 4 | 42.316 | 42.130–43.505 | 0.555 | 706,602 |
| Verilator 5.054 | 2 | 0.860 | 0.853–0.865 | 0.016 | 21,931 |
| kirimasim 0.7.4 native | 2 | 42.253 | 42.137–43.335 | 0.550 | 718,533 |
| kirimasim 0.7.3 native | 2 | 198.460 | 197.011–200.456 | 0.469 | 3,277,842 |

In two-state mode 0.7.4 ran at 4.70× the speed of 0.7.3, with 78% fewer instructions. That is 2.0% of the speed of Verilator, up from 0.4%. Four-state mode took about as long as two-state mode.

All 20 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 1,051,805. The one-minute load ranged from 2.75 to 4.17, and no round was repeated. [Samples, loads and hashes](measurements/2026-12-26/cva6-coremark-0.7.4.json)

<a id="daily-0-7-4"></a>

### The 25 fixed workloads with 0.7.4

The method is that of the [runs with 0.7.3](#daily-2026-12-26). Times are in seconds, with Δ = median T(N) − median T(1) over five runs at each count, in four-state mode. The speed is the Δ of Xezim divided by the Δ of kirimasim 0.7.4 native. `gate_udp` is excluded again, as Xezim drops its UDP instance with a warning.

| Reference | Matched workloads | kirimasim native faster | Geometric mean of the speed | Range |
| --- | ---: | ---: | ---: | --- |
| Xezim 0.11.8, standard | 24 | 22 | 12.01× | 0.647× (`nba_burst`) to 584× (`casez_struct`) |
| Xezim 0.11.8, PGO + AOT | 24 | 22 | 9.23× | 0.572× (`nba_burst`) to 420× (`casez_struct`) |

![kirimasim 0.7.4 native speed relative to Xezim 0.11.8. Native was faster on 22 of 24 matched workloads. Its geometric mean speed was 12.01× Xezim speed. Against Xezim built with PGO and running with AOT, native was faster on 22, with a geometric mean of 9.23×.](diagrams/daily25-xezim-0.7.4.svg)

| Workload | N | 0.7.3 native Δ, earlier that day | 0.7.4 native Δ | Xezim Δ | Xezim PGO + AOT Δ | Native / Xezim speed | Native / PGO + AOT speed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `casez_struct` | 5,000,000 | 0.89929 | 0.13948 | 81.49580 | 58.64916 | 584.265× | 420.471× |
| `comb_chain` | 3,000,000 | 0.45167 | 0.43829 | 15.45217 | 11.01483 | 35.256× | 25.132× |
| `dyn_queue` | 4,000,000 | 1.50126 | 1.58267 | 29.61441 | 18.28338 | 18.712× | 11.552× |
| `fork_join` | 4,000,000 | 2.01985 | 1.99595 | 22.58049 | 15.13230 | 11.313× | 7.582× |
| `func_call` | 1,500,000 | 1.84282 | 1.84373 | 11.58007 | 8.48124 | 6.281× | 4.600× |
| `gate_udp` | 400,000 | 2.02253 | 2.00692 | — | — | — | — |
| `mem_rw` | 4,000,000 | 0.87496 | 0.87481 | 1.77143 | 1.19068 | 2.025× | 1.361× |
| `nba_burst` | 500,000 | 0.02675 | 0.01161 | 0.00751 | 0.00664 | 0.647× | 0.572× |
| `nba_shift` | 1,000,000 | 1.99547 | 0.46644 | 3.51328 | 3.20086 | 7.532× | 6.862× |
| `proc_wait` | 1,000,000 | 1.98951 | 1.94789 | 8.81059 | 8.10677 | 4.523× | 4.162× |
| `string_fmt` | 500,000 | 1.40920 | 1.42553 | 40.07390 | 25.18853 | 28.112× | 17.670× |
| `wide_arith` | 1,500,000 | 1.08670 | 0.14878 | 0.67896 | 0.60672 | 4.564× | 4.078× |
| `fourstate_mix` | 1,000,000 | 0.29842 | 0.10909 | 9.25552 | 6.49488 | 84.847× | 59.539× |
| `fifo_stream` | 200,000 | 0.12522 | 0.09876 | 1.41953 | 0.94737 | 14.374× | 9.593× |
| `uart_loopback` | 20,000 | 0.14384 | 0.13030 | 0.56916 | 0.37474 | 4.368× | 2.876× |
| `bus_fabric` | 150,000 | 0.26762 | 0.12855 | 1.74669 | 1.24304 | 13.588× | 9.670× |
| `hierarchy_fanout` | 100,000 | 2.31900 | 1.84900 | 1.77877 | 1.67169 | 0.962× | 0.904× |
| `event_fanout` | 50,000 | 0.43576 | 0.02103 | 0.57863 | 0.52539 | 27.517× | 24.985× |
| `word_boundary` | 4,000,000 | 1.77917 | 0.27456 | 1.16901 | 1.18901 | 4.258× | 4.331× |
| `wide_divide` | 80,000 | 0.05253 | 0.00882 | 0.29766 | 0.29929 | 33.740× | 33.924× |
| `packed_slice` | 1,500,000 | 0.69621 | 0.13985 | 10.18452 | 7.48438 | 72.825× | 53.517× |
| `memory_scatter` | 5,000,000 | 0.73814 | 0.22308 | 0.75473 | 0.79440 | 3.383× | 3.561× |
| `clock_domains` | 20,000 | 0.03685 | 0.03625 | 0.09053 | 0.05689 | 2.497× | 1.569× |
| `fourstate_arith` | 100,000 | 0.05019 | 0.00402 | 0.45127 | 0.31596 | 112.243× | 78.589× |
| `resolved_bus` | 50,000 | 0.07341 | 0.02386 | 0.64668 | 0.41387 | 27.107× | 17.348× |

Both configurations of Xezim were faster on `nba_burst` and `hierarchy_fanout`. With 0.7.3 they were also faster on `wide_arith` and `word_boundary`. Compared with 0.7.3, native ran 2.37× as fast in the geometric mean of the 25 workloads. The largest increase in time was 5.4%, on `dyn_queue`, with 1.9% more instructions. Loops that run in generated code as a whole make very short differences, such as the 0.004 s of `fourstate_arith`, so their ratios say little beyond "much faster".

The one-minute load ranged from 2.58 to 4.92, and no round was repeated. [Individual samples and input hashes](measurements/2026-12-26/daily25-0.7.4.json)

<a id="ibex-2026-12-26"></a>

## kirimasim 0.7.3 and Xezim 0.11.8 (2026-12-26)

We ran the macOS archive of [kirimasim 0.7.3](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.3), which is built with ThinLTO and a profile, and [Xezim 0.11.8](https://github.com/aionhw/xezim/commit/535e2ee81fd1dc5cd2fd7abe6e623cc8d768b46e), its latest release on that day. The host was an Apple M5 Max (18 cores, 128 GiB) with macOS 27.3 arm64. The inputs, the options and the method were those of [December 12](#p7-ibex-2026-12-12).

Xezim has several ways to run a design. We built it with Rust 1.100.1 and measured four of them:

| Configuration | Build | Run |
| --- | --- | --- |
| Standard | `cargo build --release` | The build and run that its defaults give |
| JIT | The same with `--features jit` | `XEZIM_JIT=1` compiles parts of the design in memory while it runs |
| AOT | The JIT build | `XEZIM_JIT=1 XEZIM_AOT=1` also compiles the design with `rustc` on the first run and keeps the result |
| PGO + AOT | Its `build-pgo.sh`, with the 16 default training workloads and `target-cpu=native` | As for AOT |

The warm-up runs filled the caches of kirimasim's generated code and of Xezim's AOT code, so the times contain no compilation of either. Icarus and Verilator ran with the files of December 12.

### One CoreMark iteration on Ibex

| Engine | States | Full median (s) | Range (s) | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: |
| Xezim 0.11.8, PGO + AOT | 4 | 4.0831 | 4.051–4.678 | 0.0739 | 203,764 |
| Xezim 0.11.8, JIT | 4 | 4.5193 | 4.477–4.561 | 0.0946 | 225,249 |
| Xezim 0.11.8, AOT | 4 | 4.5231 | 4.468–5.420 | 0.0762 | 222,898 |
| kirimasim 0.7.3 native | 4 | 5.0903 | 5.010–5.998 | 0.0719 | 291,410 |
| Xezim 0.11.8, standard | 4 | 5.1845 | 5.146–5.280 | 0.0265 | 264,363 |
| kirimasim 0.7.3 VM | 4 | 15.6801 | 15.449–16.036 | 0.0318 | 735,008 |
| Icarus 14.0 devel | 4 | 49.2736 | 48.751–53.219 | 0.0257 | 2,638,503 |
| Verilator 5.054 | 2 | 0.1027 | 0.101–0.109 | 0.0159 | 6,492 |
| kirimasim 0.7.3 native | 2 | 4.9557 | 4.920–6.125 | 0.0612 | 287,515 |
| kirimasim 0.7.3 VM | 2 | 15.5959 | 15.395–19.500 | 0.0313 | 737,081 |

[![Median wall time for one CoreMark iteration on Ibex on December 26, 2026. Four-state results were Xezim 0.11.8 PGO + AOT 4.0831 s, Xezim 0.11.8 JIT 4.5193 s, kirimasim 0.7.3 native 5.0903 s, Xezim 0.11.8 5.1845 s, kirimasim 0.7.3 VM 15.6801 s, Icarus 14.0 devel 49.2736 s. Two-state results were Verilator 5.054 0.1027 s, kirimasim 0.7.3 native 4.9557 s, kirimasim 0.7.3 VM 15.5959 s.](diagrams/ibex-coremark-2026-12-26.svg)](diagrams/ibex-coremark-2026-12-26.svg)

Four-state native took 1.8% less time than Xezim's standard configuration although it retired 10% more instructions. The ranges of the two overlap, so they are about as fast as each other. Xezim ran at 1.13× the speed of native with its JIT and at 1.25× with PGO + AOT. Native ran at 9.68× the speed of Icarus and 3.08× the speed of the VM. In two-state mode it reached 2.07% of the speed of Verilator.

All 70 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 433,198. The one-minute load at the start and end of each accepted sample ranged from 2.32 to 7.81. [Samples, loads and hashes](measurements/2026-12-26/ibex-coremark.json)

<a id="daily-2026-12-26"></a>

### The 25 fixed workloads in four-state mode

Times are in seconds, with Δ = median T(N) − median T(1) over five runs at each count. The speed is the Δ of Xezim divided by the Δ of kirimasim native on the same workload. Every run that counts printed the expected result. Xezim drops the UDP instance of `gate_udp` with a warning, as on December 12, so that workload is excluded.

| Reference | Matched workloads | kirimasim native faster | Geometric mean of the speed | Range |
| --- | ---: | ---: | ---: | --- |
| Xezim 0.11.8, standard | 24 | 20 | 5.02× | 0.287× (`nba_burst`) to 101.74× (`casez_struct`) |
| Xezim 0.11.8, PGO + AOT | 24 | 20 | 3.89× | 0.250× (`nba_burst`) to 68.91× (`casez_struct`) |

![kirimasim 0.7.3 native speed relative to Xezim 0.11.8. Native was faster on 20 of 24 matched workloads. Its geometric mean speed was 5.02× Xezim speed. Against Xezim built with PGO and running with AOT, native was faster on 20, with a geometric mean of 3.89×.](diagrams/daily25-xezim-2026-12-26.svg)

| Workload | N | kirimasim native Δ | Xezim Δ | Xezim PGO + AOT Δ | Native / Xezim speed | Native / PGO + AOT speed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `casez_struct` | 5,000,000 | 0.89929 | 91.49720 | 61.96942 | 101.744× | 68.909× |
| `comb_chain` | 3,000,000 | 0.45167 | 15.41797 | 11.00334 | 34.135× | 24.361× |
| `dyn_queue` | 4,000,000 | 1.50126 | 29.53807 | 18.30162 | 19.676× | 12.191× |
| `fork_join` | 4,000,000 | 2.01985 | 23.08366 | 15.72979 | 11.428× | 7.788× |
| `func_call` | 1,500,000 | 1.84282 | 11.78396 | 8.56783 | 6.395× | 4.649× |
| `gate_udp` | 400,000 | 2.02253 | — | — | — | — |
| `mem_rw` | 4,000,000 | 0.87496 | 1.80491 | 1.20172 | 2.063× | 1.373× |
| `nba_burst` | 500,000 | 0.02675 | 0.00769 | 0.00668 | 0.287× | 0.250× |
| `nba_shift` | 1,000,000 | 1.99547 | 3.55065 | 3.23742 | 1.779× | 1.622× |
| `proc_wait` | 1,000,000 | 1.98951 | 8.93058 | 8.26581 | 4.489× | 4.155× |
| `string_fmt` | 500,000 | 1.40920 | 40.70705 | 25.22716 | 28.887× | 17.902× |
| `wide_arith` | 1,500,000 | 1.08670 | 0.68411 | 0.60631 | 0.630× | 0.558× |
| `fourstate_mix` | 1,000,000 | 0.29842 | 9.45627 | 6.96076 | 31.688× | 23.325× |
| `fifo_stream` | 200,000 | 0.12522 | 1.48815 | 1.02528 | 11.884× | 8.188× |
| `uart_loopback` | 20,000 | 0.14384 | 0.61607 | 0.40292 | 4.283× | 2.801× |
| `bus_fabric` | 150,000 | 0.26762 | 1.83812 | 1.33752 | 6.868× | 4.998× |
| `hierarchy_fanout` | 100,000 | 2.31900 | 1.79166 | 1.70320 | 0.773× | 0.734× |
| `event_fanout` | 50,000 | 0.43576 | 0.58554 | 0.53021 | 1.344× | 1.217× |
| `word_boundary` | 4,000,000 | 1.77917 | 1.16395 | 1.18118 | 0.654× | 0.664× |
| `wide_divide` | 80,000 | 0.05253 | 0.29639 | 0.29910 | 5.642× | 5.694× |
| `packed_slice` | 1,500,000 | 0.69621 | 10.35562 | 7.59728 | 14.874× | 10.912× |
| `memory_scatter` | 5,000,000 | 0.73814 | 0.84121 | 0.91354 | 1.140× | 1.238× |
| `clock_domains` | 20,000 | 0.03685 | 0.09408 | 0.05995 | 2.553× | 1.627× |
| `fourstate_arith` | 100,000 | 0.05019 | 0.47152 | 0.35373 | 9.396× | 7.048× |
| `resolved_bus` | 50,000 | 0.07341 | 0.64922 | 0.43446 | 8.843× | 5.918× |

Both configurations of Xezim were faster on `nba_burst`, `wide_arith`, `hierarchy_fanout` and `word_boundary`.

The one-minute load ranged from 3.65 to 8.65. Six rounds with a load above 9 were repeated. [Individual samples and input hashes](measurements/2026-12-26/daily25.json)

<a id="ibex-2026-12-23"></a>

## Ibex / CoreMark after the island changes (2026-12-23)

We repeated the [December 12 runs](#p7-ibex-2026-12-12) of kirimasim with [`866d4aac`](https://github.com/kurochan001/kirimasim/commit/866d4aac7663ed7bb246045010afa634cdd09098), which runs `always @*` [inside static islands](notes/comb-at-islands-proposal.md) and evaluates an island level in [one generated function](notes/level-functions-proposal.md). The host, inputs, options and method were the same. macOS was 27.3 instead of 27.2.1, and Apple Clang was build 2100.5.3.3 instead of 2100.4.1.1.

Icarus and Verilator ran as controls, with the same files as on December 12. They took 7.4% and 7.0% longer than then, so the host was slower during these runs. The kirimasim times are not adjusted for this. The figure keeps the December 12 times of the controls. Xezim did not run again. The one-minute load at the start and end of each accepted sample ranged from 3.39 to 8.84. Three rounds with a load above 9 were repeated. All 42 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 433,198.

| Engine | States | December 12 (s) | December 23 (s) | Change | One-cycle median (s) | Host instructions per cycle |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| kirimasim native | 4 | 9.6961 | 6.0164 | −37.9% | 0.0706 | 317,973 |
| kirimasim VM | 4 | 22.7817 | 19.1529 | −15.9% | 0.0261 | 839,885 |
| kirimasim native | 2 | 9.5343 | 5.9578 | −37.5% | 0.0597 | 313,067 |
| kirimasim VM | 2 | 23.0442 | 19.2112 | −16.6% | 0.0270 | 839,136 |
| Icarus 14.0 devel | 4 | 48.4059 | 51.9807 | +7.4% | 0.0279 | 2,635,480 |
| Verilator 5.054 | 2 | 0.1015 | 0.1086 | +7.0% | 0.0175 | 6,492 |

[![Median wall time for one CoreMark iteration on Ibex, measured on December 12 and, for kirimasim, again on December 23, 2026. Four-state results were Xezim 0.11.7 dev (12-12) 4.7916 s, kirimasim native (12-23) 6.0164 s, kirimasim native (12-12) 9.6961 s, kirimasim VM (12-23) 19.1529 s, kirimasim VM (12-12) 22.7817 s, Icarus 14.0 devel (12-12) 48.4059 s. Two-state results were Verilator 5.054 (12-12) 0.1015 s, kirimasim native (12-23) 5.9578 s, kirimasim native (12-12) 9.5343 s, kirimasim VM (12-23) 19.2112 s, kirimasim VM (12-12) 23.0442 s.](diagrams/ibex-coremark-2026-12-23.svg)](diagrams/ibex-coremark-2026-12-23.svg)

[Samples, loads and hashes](measurements/2026-12-23/ibex-coremark.json)

## CoreMark on CVA6 and Ibex (P15 M1, 2026-12-13)

We compared [`ea3dbd31`](https://github.com/kurochan001/kirimasim/commit/ea3dbd31191f10150ce5fbf489e30a0285202a37) with [`1dfb0c6b`](https://github.com/kurochan001/kirimasim/commit/1dfb0c6b5a5a2770ce7e9e13bb94db97ed7f9bc9) on the same saved SIR and firmware. The change lets native execution call eligible members of a feedback loop even when a peer needs the VM. The scheduler still decides when each member runs. [Implementation](notes/p15-fewer-events-plan.md#implementation) · [Samples, flags and hashes](measurements/2026-12-13/p15-m1-feedback/results.json)

**CVA6 synthesis view.** Two-state native time fell **30.29%** across the medians and was lower in all five pairs. Speed relative to single-threaded Verilator rose from 0.2642% to **0.3790%**, above the 0.30% tracking target. The ratio using time differences was 0.3722%. In separate diagnostic runs, generated code handled 419,620,197 of 820,266,328 island evaluations before the change and 751,069,065 afterwards (51.16% to 91.56%). The total stayed constant.

**Ibex.** Every island member already ran as generated code. Two-state native time fell in three of five pairs. The ranges overlapped and the instruction count stayed near 485,300 per cycle after subtracting startup, above R1 at about 365,000. Two-state speed reached **1.0655%** of Verilator speed (0.9018% using differences). Four-state native ran at 0.982× two-state native speed and 5.07× Icarus speed.

### Timing and checks

Apple M5 Max, 18 cores, 128 GiB, macOS 27.2.1 arm64, Apple Clang 21, release builds. We warmed a separate cache for each native configuration, then ran one process at a time in five blocks, varying the order. All ten blocks qualified. Peak one-minute load was 5.00 on CVA6 and 4.27 on Ibex, below the limit of 9.0. No local CI overlapped. All full runs matched the five CRCs and finished at cycle 1,051,805 on CVA6 or 433,198 on Ibex.

T(N) and T(1) are median elapsed seconds for the full run and one cycle. We subtract the medians before rounding. The last column divides the difference in median host instructions by the number of completed cycles minus one.

| Design | States | Engine or native commit | T(N) | T(1) | Difference | Host instructions/cycle |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| CVA6 | 2 | `ea3dbd31` | 327.692504 | 0.373268 | 327.319236 | 5,744,632 |
| CVA6 | 2 | `1dfb0c6b` | 228.426141 | 0.383810 | 228.042331 | 3,521,267 |
| CVA6 | 2 | Verilator 5.054 | 0.865730 | 0.017011 | 0.848718 | 21,617 |
| Ibex | 2 | `ea3dbd31` | 9.891403 | 0.054126 | 9.837277 | 485,297 |
| Ibex | 2 | `1dfb0c6b` | 9.603299 | 0.053156 | 9.550142 | 485,291 |
| Ibex | 2 | Verilator 5.054 | 0.102322 | 0.016202 | 0.086119 | 5,737 |
| Ibex | 4 | `ea3dbd31` | 10.011566 | 0.063956 | 9.947610 | 491,385 |
| Ibex | 4 | `1dfb0c6b` | 9.775714 | 0.063270 | 9.712444 | 491,359 |
| Ibex | 4 | Icarus 14.0 devel | 49.519956 | 0.025699 | 49.494257 | 2,634,630 |

**Separate correctness checks.** All 16 CoreMark runs with line and branch coverage matched the VM output, per-process visits and coverage files across both designs, state modes, run lengths and native modes (`--tier=native` and `--tier-check`). Neither design used the M2 single clock entry. At `+n=200`, 11 of the 25 fixed designs made no generated call in each state mode. The 188 fixed-design coverage runs and 20 SPI runs also matched their respective references. CVA6 four-state speed was not measured here. The December 12 Xezim comparison below used a different build.

<a id="p7-ibex-2026-12-12"></a>

## Ibex / CoreMark and the 25 fixed workloads (2026-12-12)

We ran on an Apple M5 Max (18 cores, 128 GiB) with macOS 27.2.1 arm64. We built kirimasim [`2e638711`](https://github.com/kurochan001/kirimasim/commit/2e6387111581c5741685d76d24c0697f3fd941fc) from `main` with Apple Clang 21 and the release preset. The default VM and native tier loaded the same saved SIR. We compiled the generated C++ at `-O2` before timing. Native runs still use the VM for work that cannot run as generated code.

We built Xezim [`d79a26a4`](https://github.com/aionhw/xezim/commit/d79a26a4fd0fb48aadbe785d97dae6566129713f), a development revision reporting 0.11.7, with Rust 1.100.1 in release mode without JIT. It loaded a design saved with `--compile -o`. Icarus Verilog 14.0 devel (`a2f4a3ac1`) ran through `vvp`. Verilator 5.054 ran with one simulation thread. For every engine we excluded model builds and measured elapsed time from process start through model loading, simulation and exit.

### One CoreMark iteration on Ibex

All 40 input hashes matched the [November 29 runs](#ibex-coremark-replay), including the RTL, testbench, firmware and SIR. We warmed each configuration with one cycle and one complete run. We then ran seven serial rounds of all seven configurations, rotating the first engine and alternating the order of full and one-cycle runs. The one-minute load at the start and end of each accepted sample ranged from 2.95 to 5.10.

All 49 timed full runs matched the five CRCs, firmware exit code 0 and final cycle 433,198. All one-cycle controls stopped at the same PC. Δ subtracts the one-cycle median from the full-run median.

| Engine | States | Full median (s) | One-cycle median (s) | Δ (s) |
| --- | ---: | ---: | ---: | ---: |
| Xezim 0.11.7 dev | 4 | 4.791631 | 0.028037 | 4.763594 |
| kirimasim native | 4 | 9.696067 | 0.084179 | 9.611888 |
| kirimasim VM | 4 | 22.781716 | 0.037859 | 22.743857 |
| Icarus 14.0 devel | 4 | 48.405933 | 0.025491 | 48.380442 |
| Verilator 5.054 | 2 | 0.101540 | 0.016096 | 0.085444 |
| kirimasim native | 2 | 9.534325 | 0.064363 | 9.469962 |
| kirimasim VM | 2 | 23.044171 | 0.038068 | 23.006103 |

In four-state mode Xezim ran at 2.02× the speed of kirimasim native. The VM ran at 2.12× Icarus speed and native at 4.99×. Two-state native ran at 1.017× four-state native speed, 2.42× two-state VM speed and **1.065%** of Verilator speed, below the tracked 1.40% target. Using Δ gives **0.902%**. The one-cycle control accounts for 15.9% of the much shorter Verilator run.

Two-state native retired 484,310 host instructions per simulated cycle, above [R1](notes/p4-onward-review-2026-11-29.md#ladder) at about 365,000. The approved [P15 plan](notes/p15-fewer-events-plan.md) covers fusion of large islands and batching of nonblocking assignments. Its [M0 measurements](notes/p15-m0-measurements.md) use earlier builds for the region counts and the breakdown of instructions in generated code.

[Samples, instruction counts, loads, options and hashes](measurements/2026-12-12/ibex-coremark.json)

<a id="p7-daily-2026-12-12"></a>

### The 25 fixed workloads

We checked the SHA-256 of each of the [25 fixed workloads](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json). We included only runs that exited successfully and printed the expected result line at both the listed count N and one iteration. After warming up at `+n=1`, we rotated the order and measured five runs at each count. Times below are in seconds, with Δ = median T(N) − median T(1). Each speed ratio divides the reference Δ by the corresponding kirimasim Δ on the same workload. The summary shows geometric means. Xezim did not match the expected output on `gate_udp`, so we excluded that workload from its comparison.

Xezim warned that it could not resolve a UDP input in `gate_udp` and dropped the instance. In separate checks the accumulator was `00000000` after both one and 400,000 iterations. The expected values were `610673f5` and `8bcfd518`, respectively.

On the 14 four-state workloads that called generated C++, native ran at 1.47× VM speed by geometric mean. The other 11 made no generated calls. We counted calls separately at N using `--report-tier`.

Native speed relative to Xezim ranged from 0.224× on `nba_burst` to 66.84× on `casez_struct`. The counts include small differences whenever the measured Δ was lower.

| Four-state reference | Matched workloads | Native faster | Native speed | VM speed |
| --- | ---: | ---: | ---: | ---: |
| kirimasim VM | 25 | 22 | 1.24× | 1.00× |
| Icarus 14.0 devel | 25 | 25 | 2.75× | 2.22× |
| Xezim 0.11.7 dev | 24 | 19 | 3.94× | 3.18× |

![kirimasim native speed relative to Xezim. Native was faster on 19 of 24 matched workloads. Its geometric mean speed was 3.94× Xezim speed.](diagrams/daily25-xezim-2026-12-12.svg)

| Workload | N | VM Δ | Native Δ | Generated calls | Icarus Δ | Xezim Δ | Native / Xezim speed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `casez_struct` | 5,000,000 | 1.04403 | 1.03657 | 0 | 3.17396 | 69.28745 | 66.843× |
| `comb_chain` | 3,000,000 | 1.94472 | 0.47790 | 3,000,008 | 7.47276 | 13.57197 | 28.399× |
| `dyn_queue` | 4,000,000 | 2.03057 | 2.02945 | 0 | 5.45364 | 26.32265 | 12.970× |
| `fork_join` | 4,000,000 | 2.84533 | 2.73827 | 12,000,000 | 4.07620 | 24.09834 | 8.801× |
| `func_call` | 1,500,000 | 2.30776 | 2.30227 | 0 | 7.31187 | 9.91953 | 4.309× |
| `gate_udp` | 400,000 | 2.59138 | 2.09621 | 20,716,368 | 2.64151 | — | — |
| `mem_rw` | 4,000,000 | 1.50618 | 1.03225 | 16,000,000 | 2.81320 | 1.72824 | 1.674× |
| `nba_burst` | 500,000 | 0.03142 | 0.03160 | 0 | 0.09092 | 0.00708 | 0.224× |
| `nba_shift` | 1,000,000 | 5.55607 | 2.32209 | 19,000,002 | 18.15624 | 3.49200 | 1.504× |
| `proc_wait` | 1,000,000 | 2.85054 | 2.45968 | 24,335,769 | 5.06675 | 8.29570 | 3.373× |
| `string_fmt` | 500,000 | 1.54640 | 1.54525 | 0 | 7.17917 | 32.28481 | 20.893× |
| `wide_arith` | 1,500,000 | 1.27026 | 1.25568 | 0 | 2.00349 | 0.64121 | 0.511× |
| `fourstate_mix` | 1,000,000 | 0.34198 | 0.32958 | 1,000,001 | 1.25159 | 8.14586 | 24.716× |
| `fifo_stream` | 200,000 | 0.19205 | 0.13166 | 2,159,644 | 0.27289 | 1.19604 | 9.084× |
| `uart_loopback` | 20,000 | 0.19262 | 0.15180 | 1,670,012 | 0.17134 | 0.67094 | 4.420× |
| `bus_fabric` | 150,000 | 0.44638 | 0.32158 | 8,418,454 | 0.39283 | 1.48713 | 4.625× |
| `hierarchy_fanout` | 100,000 | 2.81387 | 2.56324 | 38,400,384 | 4.26223 | 1.68423 | 0.657× |
| `event_fanout` | 50,000 | 1.34908 | 0.50375 | 12,900,000 | 1.72538 | 0.51656 | 1.025× |
| `word_boundary` | 4,000,000 | 2.15567 | 2.15325 | 0 | 5.40572 | 1.15278 | 0.535× |
| `wide_divide` | 80,000 | 0.05909 | 0.05899 | 0 | 0.41803 | 0.34518 | 5.852× |
| `packed_slice` | 1,500,000 | 0.74686 | 0.73999 | 0 | 1.98059 | 9.09103 | 12.285× |
| `memory_scatter` | 5,000,000 | 0.77713 | 0.78713 | 0 | 4.06604 | 0.74489 | 0.946× |
| `clock_domains` | 20,000 | 0.05586 | 0.04196 | 930,003 | 0.06028 | 0.08681 | 2.069× |
| `fourstate_arith` | 100,000 | 0.06462 | 0.06514 | 0 | 0.13417 | 0.39726 | 6.098× |
| `resolved_bus` | 50,000 | 0.07861 | 0.07732 | 120,006 | 0.23669 | 0.57817 | 7.477× |

#### Two-state comparison

We measured two-state native and single-threaded Verilator 5.054 on the 22 workloads left after excluding `fourstate_mix`, `fourstate_arith` and `resolved_bus`, which depend on four-state values. Both engines matched the expected output on 21 workloads.

On `casez_struct`, two-state native missed the expected output at 5,000,000 iterations. The dash marks this exclusion. Separate two-state VM and native reruns reproduced the [discrepancy tracked in #225](https://github.com/kurochan001/kirimasim/issues/225). The four-state comparison includes this workload.

Counts and units match the table above. Verilator had a negative Δ on `nba_burst`, so we could not distinguish the cost of the iterations from startup variation. We omit aggregate two-state speed ratios.

| Workload | Two-state native Δ | Verilator Δ | Generated calls |
| --- | ---: | ---: | ---: |
| `casez_struct` | — | 0.01476 | — |
| `comb_chain` | 0.47904 | 0.14685 | 3,000,008 |
| `dyn_queue` | 2.07015 | 0.01498 | 0 |
| `fork_join` | 2.71232 | 0.83706 | 12,000,000 |
| `func_call` | 2.30185 | 0.00261 | 0 |
| `gate_udp` | 2.09592 | 0.03127 | 20,716,355 |
| `mem_rw` | 1.04428 | 0.45898 | 16,000,000 |
| `nba_burst` | 0.03154 | -0.00022 | 0 |
| `nba_shift` | 2.33610 | 0.15137 | 19,000,002 |
| `proc_wait` | 2.44978 | 1.74315 | 24,335,769 |
| `string_fmt` | 1.58072 | 0.12257 | 0 |
| `wide_arith` | 1.41752 | 0.06465 | 0 |
| `fifo_stream` | 0.13335 | 0.03053 | 2,159,643 |
| `uart_loopback` | 0.15348 | 0.03658 | 1,670,012 |
| `bus_fabric` | 0.32220 | 0.03973 | 8,418,446 |
| `hierarchy_fanout` | 2.56639 | 0.01339 | 38,400,384 |
| `event_fanout` | 0.49022 | 0.02070 | 12,900,000 |
| `word_boundary` | 2.29478 | 0.01906 | 0 |
| `wide_divide` | 0.06569 | 0.00273 | 0 |
| `packed_slice` | 0.84762 | 0.03069 | 0 |
| `memory_scatter` | 0.79401 | 0.00494 | 0 |
| `clock_domains` | 0.04281 | 0.03513 | 930,003 |

One-minute load at the start and end of each accepted fixed-workload run ranged from 2.63 to 6.83. [Individual samples and input hashes](measurements/2026-12-12/daily25.json)

In a separate diagnostic run, one CoreMark iteration on the CVA6 synthesis view matched all five CRCs and completed at cycle 1,051,805. Generated code handled 34,147,449 of 820,266,328 island member evaluations (4.163%) in two-state native mode. This fraction measures use of generated code. [Counters](measurements/2026-12-12/cva6-eligibility.json)

<a id="p7-spi-avip"></a>

## UVM workload `spi_avip` (P7, 2026-12-11 and 12)

The first timed series by stage, on a cloud Linux host with 2 logical CPUs, aims P7's UVM work and is not a reference figure: 2.1 to 2.7 s per test from source, and about 36 ms of simulation per 8-bit transfer. At the time, the design exceeded the saved-SIR text limit. The stages, the findings and the five approved work items are in the [baseline note](notes/p7-uvm-baseline.md). From 2026-12-12, `tools/uvm_workload_timing.py` takes these measurements from `bench/uvm/spi_avip.json`, checking each run's outcome first, and `--compare` times a build before and after a change in one series ([proposal](notes/p7-uvm-timing-tool-proposal.md)). With W2, collection under pressure, the same binary took 12 to 18% less time on the transfer tests from source than under `--collect=every-safe-point`, with the same output ([record](measurements/2026-12-12/p7-w2-implemented/summary.md)). With W3, which drops the design digest from the tables of a VM run, the tests from source took 7 to 11% less time than at `fc4437d3`, with peak RSS from 489 to 333 MiB and the same output ([record](measurements/2026-12-12/p7-w3-implemented-repeat/summary.md); the first series was exploratory and was repeated). With W4, which numbers the ranges that subroutine calls propagate, they took 11 to 19% less again, with the same SIR and output and peak RSS 6 to 8 MiB higher ([record](measurements/2026-12-12/p7-w4-implemented/summary.md)).

In the [W5 comparison](measurements/2026-12-12/p7-w5-implemented/summary.md) on an Apple M5 Max running macOS, the earlier build refused to save `spi_avip`. The new build saved a 69,488,386-byte file in a median of 0.807 s. Each of the five tests produced identical standard output from source and from the saved file. After one warm-up per condition, we timed five runs each. The one-minute load average stayed between 7.24 and 8.48, below the limit of 9 on 18 logical CPUs.

The [per-test medians](notes/p7-w5-saved-sir-limit-proposal.md#implementation) on the new build ranged from 0.863 to 0.933 s from source and from 0.435 to 0.481 s from saved SIR. To estimate the time for a suite that runs each test once, we added the five medians. Running from source totals 4.4784 s. Saving once and running all five tests from that file totals 3.1189 s, **30.4% less**. We did not time the suite as a single run.

In the [December 14 reference check](measurements/2026-12-14/p7-spi-reference/summary.md), the four SPI transfer tests finished at the same times and reported the same scoreboard results in kirimasim and Xezim. The MOSI and MISO traces differed in all four. A speed ratio for these runs would compare different transfers.

## VPI after P5.6 (2026-12-05)

Apple M5 Max (18 cores), macOS arm64, Release. The fixed 25 ran from saved SIR on both tiers with and without `--vpi` of a library that registers nothing after start-up, in five samples per case and tier with the order of the two runs alternating. Each ratio is the median of the CPU-time differences between the configured count and one iteration, with the library over without it; every pair printed the same output. P5.6 asks that the fixed 25 stay within the 10% triage rule of PERFORMANCE 2 with such a library loaded.

| Build | VM geometric mean | VM largest | Native geometric mean | Native largest | Cases above 1.10, VM / native |
| --- | ---: | ---: | ---: | ---: | ---: |
| `e329c2dc`, before the change of net writes | 2.09 | 44.9 | 2.44 | 49.0 | 11 / 13 |
| `238547db`, plain nets written through held storage | 1.25 | 2.75 | 1.42 | 4.21 | 9 / 11 |
| `050539af`, queues cleaned only after a cancellation | 1.05 | 2.57 | 1.16 | 2.97 | 1 / 7 |

The last build is the working tree of `238547db` with the change of `050539af` and the clocking sources of `af19a225`, which the fixed 25 do not use; one-minute load averages were 3.7 to 12.2. The triage of what is still above 10%:

- **`resolved_bus`** (2.57 in the VM, 2.68 native; 0.08 s without the library). With a VPI library loaded, a net with several drivers keeps its drivers on the strength network so that VPI can read and write them (VPI_SPEC, held net-write amendment); the run makes 40% more slot writes and 34% more VM instructions. It follows from the specification and stays.
- **Native `comb_chain` (2.97), `nba_shift` (2.42), `clock_domains` (1.29), `fifo_stream` and `proc_wait` (1.17), `mem_rw` (1.12).** With a VPI library loaded, the native tier compiles static islands only and leaves ordinary processes, frame loops and scalar functions to the VM, so that every write takes the path that VPI callbacks observe (CODEGEN_SPEC, "Two-version switching"). Generated code that reports its writes to VPI would remove the cost; it is left for after P5.

Callback rates were measured on 2026-12-04 before and after `fcec8fc0`, which visits only the pending next-time observers when time advances: chains of `cbAfterDelay` ran 2.7 to 3.3 million callbacks per second on both tiers at 1,000, 10,000 and 100,000 callbacks, where the earlier build fell from 1.4 million to 10,600 per second as the count grew (18 and 297 times slower at 10,000 and 100,000); `cbValueChange` stayed at about 3 million per second.

[Idle runs after the queue change](measurements/2026-12-05/p5-vpi-idle.json) · [at `238547db`](measurements/2026-12-05/p5-vpi-idle-238547db.json) · [at `e329c2dc`](measurements/2026-12-05/p5-vpi-idle-e329c2dc.json) · [Idle library](measurements/2026-12-05/p5_vpi_idle.c) · [Measuring script](measurements/2026-12-05/p5_vpi_idle_measure.py) · [Callback rates](measurements/2026-12-04/p5-vpi-callback-rate.json)

## Concurrent properties after P5.4 (2026-12-05)

Apple M5 Max (18 cores), macOS arm64, Release, at `dc29fdd3`. One design ran 10,000 and 210,000 clock events of the same pseudo-random stimulus, without a property or with one of three, in five interleaved samples per tier after a warm-up run; each rate takes the median of the differences between the long and the short run. The one-minute load average was 15.1 to 15.5.

| Property | VM: clock events per CPU second | VM: attempts per CPU second of assertion work | Native: clock events | Native: attempts | Peak live residuals |
| --- | ---: | ---: | ---: | ---: | ---: |
| None | 2.86 million | — | 3.05 million | — | — |
| `a \|\| b \|\| !req` | 1.41 million | 2.78 million | 1.46 million | 2.77 million | 0 |
| `a ##[1:4] b` | 1.14 million | 1.84 million | 1.17 million | 1.90 million | 4 |
| `req \|-> ##[1:$] ack` | 1.15 million | 1.91 million | 1.18 million | 1.92 million | 1 |

"Assertion work" is the CPU time with the property minus that without it. Over the 497 cells of the operator matrix, the peak number of distinct live residuals of a property is at most 5, with a median of 2. A sample of the matrix on two other simulators, one `assert` cell per operator, is recorded as information only: Icarus Verilog 13.0 rejected all 51 at compilation, and Verilator 5.054 accepted 35, of which 7 gave the pass and fail lines of the Annex F oracle; the differences were not investigated, and neither simulator is an oracle for these tests.

[Individual times and build identity](measurements/2026-12-05/p5-sva-throughput.json) · [Design](measurements/2026-12-05/p5_sva_throughput.sv) · [Measuring script](measurements/2026-12-05/p5_sva_measure.py) · [Other simulators](measurements/2026-12-05/p5-sva-other-simulators.json)

## Functional coverage after P5.5 (2026-12-05)

Apple M5 Max (18 cores), macOS arm64, Release, at `dc29fdd3`, the tree with all four slices of P5.5. The method is that of 2026-12-04: 50,000- and 500,000-iteration runs of the same saved design, and the median of five paired differences of process CPU time after one warm-up pair. Other work ran on the machine, with one-minute load averages from 46 to 51, recorded for each run.

- The design of 2026-12-04, which calls `sample()` with two coverpoints and one cross, ran 10.69 and 10.85 million iterations per CPU second in the VM and native with collection off, and 1.86 and 1.87 million with it on. On 2026-12-04, before the slices, the rates on were 2.04 and 2.07 million under heavier load.
- A covergroup sampled on a clock edge, with four value bins, two transition bins and an array of 16 transition bins over the same variable, a second point and a cross, ran 2.99 and 3.46 million clock cycles per CPU second with collection off and 1.44 and 1.51 million with it on.
- Peak RSS stayed between 17.6 and 18.6 MiB in every configuration. The bin counts in each coverage file, 14 for the first design and 32 for the second, equal those computed from the same generator by the measuring script, and every run printed the same final word.

[Individual times, RSS and build identities](measurements/2026-12-05/p5-coverage-sampling-throughput.json) · [Clock-sampled design](measurements/2026-12-05/p5_covergroup_event_sampling.sv) · [Measuring script](measurements/2026-12-05/p5_coverage_throughput.py)

## DPI-C, concurrent assertions and functional coverage (2026-12-04)

Apple M5 Max (18 cores), macOS arm64, Release. Each configuration pairs a short run with a long run. Rates use the median of five paired differences after one warm-up pair. The figures below use process CPU time. Builds and tests ran concurrently, so the record also includes wall time, peak RSS and the load average for each sample.

- DPI-C ran the same integer transformation 100,000 and 500,000 times. Ordinary calls reached 4.59 million calls per CPU second in the VM and 4.50 million in native. The `pure` import reached 4.65 and 4.70 million. The same arithmetic in SV reached 14.50 and 14.35 million iterations with DPI compiled out, or 13.62 and 13.48 million with an idle library loaded. Every configuration produced the same checksum.
- CVA6 ran for 128 and 8,192 cycles with identical stimulus. Both tiers reached 12,600 cycles per CPU second without the 59 properties and 10,897 with them enabled. The one-minute load average ranged from 68 to 91.
- Functional coverage used identical 50,000- and 500,000-iteration stimuli. The VM and native completed 9.47 and 9.27 million iterations per CPU second with sampling off, and 2.04 and 2.07 million with two coverpoints and one cross sampled. Independent integer calculations reproduced all 14 bin counts.

[Individual times, RSS, outputs and build identities](measurements/2026-12-04/p5-dpi-assertion-coverage-throughput.json) · [Sampling design](measurements/2026-12-04/p5_covergroup_sampling.sv)

<a id="v030-native-vm"></a>

## VM and native execution in 0.3.0 (macOS, 2026-11-27)

Both modes used `v0.3.0` (`f0abaff2`, Apple Clang 21 Release build) on an Apple M5 Max
running macOS 27.2.1 arm64. We checked the source hashes of the [25 fixed workloads](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json)
and saved each one to SIR format 1. Both modes loaded the same saved SIR with `--state=4`
and matched the expected output.

We warmed both modes with `+n=1` before timing. Generated C++ used Apple Clang 21.0.0 (clang-2100.4.1.1)
with the default `-O2`. Each tier and input size ran nine times in rotating order,
one at a time. Δ is median T(N) minus median T(1). The speedup is VM Δ divided by
native Δ. A separate `--report-tier` run at N counted actual generated C++ calls.
Rows with zero generated calls ran their process bodies on the VM in both modes.

The geometric mean was **1.17×** across all 25 workloads and **1.41×** across the
12 that ran generated C++. Other work shared the host. The one-minute load
average was 97.2 at the start and 108.0 at the end. We repeated `wide_arith`
after observing variation between consecutive VM/native pairs. Its table
entries use 18 runs per condition. Values close to 1.00× are sensitive to load.

![Warm native speed in 0.3.0 with the VM at 1×. Filled points mark workloads with generated C++ calls.](diagrams/simulation-speed-0.3.0-vm-native-daily25.svg)

| Workload | N | VM Δ (s) | Native Δ (s) | Native speedup | Generated C++ calls |
| --- | ---: | ---: | ---: | ---: | ---: |
| `casez_struct` | 5,000,000 | 3.0249 | 3.0760 | 0.983× | 0 |
| `comb_chain` | 3,000,000 | 3.4788 | 1.7432 | 1.996× | 24,000,008 |
| `dyn_queue` | 4,000,000 | 4.6289 | 4.8391 | 0.957× | 0 |
| `fork_join` | 4,000,000 | 6.4264 | 6.5653 | 0.979× | 0 |
| `func_call` | 1,500,000 | 5.4587 | 5.5193 | 0.989× | 0 |
| `gate_udp` | 400,000 | 4.6998 | 3.5958 | 1.307× | 20,716,368 |
| `mem_rw` | 4,000,000 | 2.6191 | 1.9640 | 1.334× | 8,000,000 |
| `nba_burst` | 500,000 | 0.0572 | 0.0565 | 1.012× | 0 |
| `nba_shift` | 1,000,000 | 9.9905 | 4.0103 | 2.491× | 17,000,000 |
| `proc_wait` | 1,000,000 | 5.3684 | 5.4559 | 0.984× | 0 |
| `string_fmt` | 500,000 | 4.7979 | 4.7537 | 1.009× | 0 |
| `wide_arith` | 1,500,000 | 2.8177 | 2.9263 | 0.963× | 0 |
| `fourstate_mix` | 1,000,000 | 0.5664 | 0.5585 | 1.014× | 1,000,001 |
| `fifo_stream` | 200,000 | 0.3100 | 0.2467 | 1.257× | 1,759,644 |
| `uart_loopback` | 20,000 | 0.3090 | 0.2481 | 1.245× | 1,670,012 |
| `bus_fabric` | 150,000 | 0.7235 | 0.5415 | 1.336× | 7,818,454 |
| `hierarchy_fanout` | 100,000 | 4.9850 | 4.3765 | 1.139× | 38,400,384 |
| `event_fanout` | 50,000 | 2.3531 | 0.8996 | 2.616× | 12,800,000 |
| `word_boundary` | 4,000,000 | 4.9260 | 4.8351 | 1.019× | 0 |
| `wide_divide` | 80,000 | 0.0979 | 0.0986 | 0.993× | 0 |
| `packed_slice` | 1,500,000 | 1.5973 | 1.6039 | 0.996× | 0 |
| `memory_scatter` | 5,000,000 | 1.8331 | 1.8166 | 1.009× | 0 |
| `clock_domains` | 20,000 | 0.0897 | 0.0852 | 1.053× | 310,000 |
| `fourstate_arith` | 100,000 | 0.1061 | 0.1038 | 1.022× | 0 |
| `resolved_bus` | 50,000 | 0.1278 | 0.1240 | 1.031× | 120,006 |

<a id="v022-native-vm"></a>

## VM and native execution in 0.2.2 (macOS, 2026-11-25)

Both modes used the same Apple Clang 21 Release binary at `a50ec73c37d8` on an Apple M5 Max running macOS 27.2.1 arm64. The RTL hashes matched the [25-workload manifest](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json). Each workload was saved once as format-1 SIR. Both modes loaded the same SIR in four-state mode, and every run matched its expected output.

A warmup at `+n=1` prepared each workload, including native compilation with the default generated-code flags (Apple Clang, `-O2`). Each mode ran N=1 and the listed N nine times serially, varying the order of modes and counts. Δ is median T(N) minus median T(1), in seconds. Speedup is VM Δ divided by native Δ, so values above 1× favor native. A separate run with `--report-tier` at the listed N counted actual generated C++ calls. With zero calls, process bodies ran on the VM even under `--tier=native`.

The geometric mean speedup was **1.17×** across all 25 workloads, including the 12 that called generated C++ and the 13 that made zero generated calls. The one-minute load average was 17.6 at the start and 15.9 at the end.

| Workload | N | VM Δ (s) | Native Δ (s) | Native speedup | Generated C++ calls |
| --- | ---: | ---: | ---: | ---: | ---: |
| `casez_struct` | 5,000,000 | 1.0410 | 1.0395 | 1.001× | 0 |
| `comb_chain` | 3,000,000 | 2.0092 | 0.9423 | 2.132× | 24,000,008 |
| `dyn_queue` | 4,000,000 | 2.0050 | 2.0130 | 0.996× | 0 |
| `fork_join` | 4,000,000 | 2.8351 | 2.8285 | 1.002× | 0 |
| `func_call` | 1,500,000 | 2.3866 | 2.3899 | 0.999× | 0 |
| `gate_udp` | 400,000 | 2.7014 | 2.2076 | 1.224× | 20,716,368 |
| `mem_rw` | 4,000,000 | 1.5398 | 1.1689 | 1.317× | 8,000,000 |
| `nba_burst` | 500,000 | 0.0330 | 0.0320 | 1.031× | 0 |
| `nba_shift` | 1,000,000 | 5.7149 | 2.3432 | 2.439× | 17,000,000 |
| `proc_wait` | 1,000,000 | 2.8268 | 2.7900 | 1.013× | 0 |
| `string_fmt` | 500,000 | 1.7165 | 1.7169 | 1.000× | 0 |
| `wide_arith` | 1,500,000 | 1.4055 | 1.4082 | 0.998× | 0 |
| `fourstate_mix` | 1,000,000 | 0.3898 | 0.3791 | 1.028× | 1,000,001 |
| `fifo_stream` | 200,000 | 0.2168 | 0.1714 | 1.265× | 1,759,644 |
| `uart_loopback` | 20,000 | 0.2166 | 0.1692 | 1.280× | 1,670,012 |
| `bus_fabric` | 150,000 | 0.4988 | 0.3787 | 1.317× | 7,818,454 |
| `hierarchy_fanout` | 100,000 | 2.9573 | 2.8386 | 1.042× | 38,400,384 |
| `event_fanout` | 50,000 | 1.3688 | 0.5425 | 2.523× | 12,800,000 |
| `word_boundary` | 4,000,000 | 2.1955 | 2.1690 | 1.012× | 0 |
| `wide_divide` | 80,000 | 0.0593 | 0.0592 | 1.003× | 0 |
| `packed_slice` | 1,500,000 | 0.7518 | 0.7553 | 0.995× | 0 |
| `memory_scatter` | 5,000,000 | 0.7740 | 0.7810 | 0.991× | 0 |
| `clock_domains` | 20,000 | 0.0550 | 0.0509 | 1.080× | 310,000 |
| `fourstate_arith` | 100,000 | 0.0644 | 0.0652 | 0.989× | 0 |
| `resolved_bus` | 50,000 | 0.0784 | 0.0774 | 1.013× | 120,006 |

<a id="v022-daily25"></a>

## Release 0.2.2 and Icarus on 25 fixed workloads (macOS, 2026-11-25)

An Apple M5 Max running macOS 27.2.1 arm64 ran the 0.2.2 candidate (`e1f11acd5792`, AppleClang 21 Release build) in the default four-state VM with static islands. Icarus Verilog 14.0 devel (`1eba369`) compiled each input with `iverilog -g2012` before timing `vvp`. Both tools ran the [25 fixed inputs](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json) used for 0.1.3, 0.2.0 and 0.2.1. The input hashes and output of every run were checked.

After one warmup at N=1 per tool, N=1 and the listed N each ran five times serially, rotating tool and input-size order. Δ is median T(N) minus median T(1). Each kirimasim invocation includes its front end. Speedup is Icarus Δ divided by kirimasim Δ, so a value above 1× favors kirimasim. Initial and final one-minute load averages were 23.60 and 17.31.

kirimasim was faster on 23 of 25 inputs. The geometric mean speedup over all 25 was 2.25×.

| Workload | N | kirimasim Δ (s) | Icarus Δ (s) | Speedup |
|---|---:|---:|---:|---:|
| `casez_struct` | 5,000,000 | 1.0534 | 3.2614 | 3.096× |
| `comb_chain` | 3,000,000 | 2.1775 | 8.9392 | 4.105× |
| `dyn_queue` | 4,000,000 | 2.2549 | 6.2888 | 2.789× |
| `fork_join` | 4,000,000 | 2.8268 | 4.1805 | 1.479× |
| `func_call` | 1,500,000 | 2.3933 | 7.4871 | 3.128× |
| `gate_udp` | 400,000 | 2.6868 | 2.7576 | 1.026× |
| `mem_rw` | 4,000,000 | 1.5384 | 2.9306 | 1.905× |
| `nba_burst` | 500,000 | 0.0324 | 0.0896 | 2.766× |
| `nba_shift` | 1,000,000 | 5.7507 | 18.9024 | 3.287× |
| `proc_wait` | 1,000,000 | 2.8006 | 5.0848 | 1.816× |
| `string_fmt` | 500,000 | 1.5089 | 7.2147 | 4.782× |
| `wide_arith` | 1,500,000 | 1.2596 | 2.0609 | 1.636× |
| `fourstate_mix` | 1,000,000 | 0.3522 | 1.2840 | 3.646× |
| `fifo_stream` | 200,000 | 0.1972 | 0.2774 | 1.407× |
| `uart_loopback` | 20,000 | 0.1914 | 0.1814 | 0.948× |
| `bus_fabric` | 150,000 | 0.4655 | 0.3998 | 0.859× |
| `hierarchy_fanout` | 100,000 | 2.9631 | 4.4817 | 1.512× |
| `event_fanout` | 50,000 | 1.3713 | 1.6994 | 1.239× |
| `word_boundary` | 4,000,000 | 2.2379 | 5.6343 | 2.518× |
| `wide_divide` | 80,000 | 0.0596 | 0.4354 | 7.305× |
| `packed_slice` | 1,500,000 | 0.7822 | 2.0872 | 2.669× |
| `memory_scatter` | 5,000,000 | 0.8120 | 4.2010 | 5.174× |
| `clock_domains` | 20,000 | 0.0563 | 0.0626 | 1.112× |
| `fourstate_arith` | 100,000 | 0.0641 | 0.1390 | 2.167× |
| `resolved_bus` | 50,000 | 0.0798 | 0.2452 | 3.073× |

Inputs below 1.15× in the primary comparison ran another 11 times per size. The repeat speedups were `gate_udp` 1.022×, `uart_loopback` 0.909×, `bus_fabric` 0.872×, `clock_domains` 1.113×. The chart and geometric mean use the primary five-run measurements.

<a id="v021-daily25"></a>

## Release 0.2.1 and Icarus on 25 fixed workloads (macOS, 2026-11-23)

An Apple M5 Max running macOS 27.2.1 arm64 ran the 0.2.1 candidate (`f0468c4edaa2`, AppleClang 21 Release build) in the default four-state VM with static islands. Icarus Verilog 14.0 devel (`1eba369`) compiled each input with `iverilog -g2012` before timing `vvp`. Both tools ran the [25 fixed inputs](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json) used for 0.1.3 and 0.2.0. The input hashes and output of every run were checked.

After one warmup at N=1 per tool, N=1 and the listed N each ran five times serially, rotating tool and input-size order. Δ is median T(N) minus median T(1). Each kirimasim invocation includes its front end. Speedup is Icarus Δ divided by kirimasim Δ, so a value above 1× favors kirimasim. Initial and final one-minute load averages were 12.10 and 8.29.

kirimasim was faster on 22 of 25 inputs. The geometric mean speedup over all 25 was 2.07×.

| Workload | N | kirimasim Δ (s) | Icarus Δ (s) | Speedup |
|---|---:|---:|---:|---:|
| `casez_struct` | 5,000,000 | 1.2500 | 3.6652 | 2.932× |
| `comb_chain` | 3,000,000 | 3.3433 | 11.5890 | 3.466× |
| `dyn_queue` | 4,000,000 | 3.0284 | 7.8620 | 2.596× |
| `fork_join` | 4,000,000 | 3.6806 | 5.0932 | 1.384× |
| `func_call` | 1,500,000 | 2.3634 | 7.4655 | 3.159× |
| `gate_udp` | 400,000 | 3.0011 | 2.7735 | 0.924× |
| `mem_rw` | 4,000,000 | 1.6117 | 2.8965 | 1.797× |
| `nba_burst` | 500,000 | 0.0374 | 0.0909 | 2.428× |
| `nba_shift` | 1,000,000 | 5.9752 | 18.5985 | 3.113× |
| `proc_wait` | 1,000,000 | 2.9331 | 5.2531 | 1.791× |
| `string_fmt` | 500,000 | 1.8830 | 8.4759 | 4.501× |
| `wide_arith` | 1,500,000 | 2.2250 | 2.3497 | 1.056× |
| `fourstate_mix` | 1,000,000 | 0.5424 | 1.8790 | 3.464× |
| `fifo_stream` | 200,000 | 0.3004 | 0.4094 | 1.363× |
| `uart_loopback` | 20,000 | 0.2962 | 0.2581 | 0.872× |
| `bus_fabric` | 150,000 | 0.7807 | 0.5944 | 0.761× |
| `hierarchy_fanout` | 100,000 | 4.9490 | 6.9663 | 1.408× |
| `event_fanout` | 50,000 | 2.2910 | 2.6949 | 1.176× |
| `word_boundary` | 4,000,000 | 3.3964 | 7.4468 | 2.193× |
| `wide_divide` | 80,000 | 0.0684 | 0.4314 | 6.309× |
| `packed_slice` | 1,500,000 | 0.8459 | 2.0692 | 2.446× |
| `memory_scatter` | 5,000,000 | 0.8271 | 4.2829 | 5.178× |
| `clock_domains` | 20,000 | 0.0577 | 0.0624 | 1.081× |
| `fourstate_arith` | 100,000 | 0.0677 | 0.1398 | 2.065× |
| `resolved_bus` | 50,000 | 0.0837 | 0.2584 | 3.087× |

Inputs below 1.15× in the primary comparison ran another 11 times per size. The repeat speedups were `gate_udp` 0.922×, `wide_arith` 1.362×, `uart_loopback` 0.890×, `bus_fabric` 0.840×, `clock_domains` 1.111×. The chart and geometric mean use the primary five-run measurements.

<a id="v020-daily25"></a>

## Release 0.2.0 and Icarus on 25 fixed workloads (macOS, 2026-11-23)

An Apple M5 Max running macOS 27.2.1 arm64 ran the 0.2.0 candidate (`f8e7118f7342`, AppleClang 21, Release build) in the default four-state VM with static islands. Icarus Verilog 14.0 devel (`1eba369`) compiled each input with `iverilog -g2012` before timing `vvp`. Both tools ran the same [25 fixed inputs](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json) used for 0.1.3. Source hashes and the expected output of every run were checked.

After a warmup at N=1 for each tool, N=1 and the listed N each ran five times, serially, rotating tool and input-size order. Δ is median T(N) minus median T(1). Each kirimasim run includes its front end. Speedup is Icarus Δ divided by kirimasim Δ. Values above 1× favor kirimasim. Initial and final one-minute load averages were 9.08 and 8.22.

| Workload | N | kirimasim Δ (s) | Icarus Δ (s) | Speedup |
|---|---:|---:|---:|---:|
| `casez_struct` | 5,000,000 | 1.0805 | 3.2804 | 3.036× |
| `comb_chain` | 3,000,000 | 2.0091 | 8.0834 | 4.023× |
| `dyn_queue` | 4,000,000 | 1.9826 | 5.5889 | 2.819× |
| `fork_join` | 4,000,000 | 2.9439 | 4.3098 | 1.464× |
| `func_call` | 1,500,000 | 3.6421 | 11.1386 | 3.058× |
| `gate_udp` | 400,000 | 5.2306 | 3.8731 | 0.740× |
| `mem_rw` | 4,000,000 | 2.6292 | 4.1364 | 1.573× |
| `nba_burst` | 500,000 | 0.0364 | 0.0911 | 2.505× |
| `nba_shift` | 1,000,000 | 9.4894 | 27.2609 | 2.873× |
| `proc_wait` | 1,000,000 | 4.0852 | 6.3177 | 1.546× |
| `string_fmt` | 500,000 | 1.5851 | 7.3408 | 4.631× |
| `wide_arith` | 1,500,000 | 1.4935 | 2.0947 | 1.403× |
| `fourstate_mix` | 1,000,000 | 0.3577 | 1.2957 | 3.623× |
| `fifo_stream` | 200,000 | 0.1952 | 0.2827 | 1.448× |
| `uart_loopback` | 20,000 | 0.1974 | 0.1782 | 0.903× |
| `bus_fabric` | 150,000 | 0.4824 | 0.4113 | 0.853× |
| `hierarchy_fanout` | 100,000 | 2.8490 | 4.4233 | 1.553× |
| `event_fanout` | 50,000 | 1.3405 | 1.6856 | 1.257× |
| `word_boundary` | 4,000,000 | 2.3948 | 5.6165 | 2.345× |
| `wide_divide` | 80,000 | 0.0680 | 0.4320 | 6.352× |
| `packed_slice` | 1,500,000 | 0.8300 | 2.0834 | 2.510× |
| `memory_scatter` | 5,000,000 | 0.8116 | 4.2304 | 5.212× |
| `clock_domains` | 20,000 | 0.0578 | 0.0631 | 1.091× |
| `fourstate_arith` | 100,000 | 0.0691 | 0.1396 | 2.020× |
| `resolved_bus` | 50,000 | 0.0875 | 0.2469 | 2.821× |

Inputs below 1.15× in the primary comparison were repeated 11 times per size. The repeat speedups were `gate_udp` 0.918×, `uart_loopback` 0.859×, `bus_fabric` 0.854×, `clock_domains` 1.106×.

<a id="p3-performance-targets"></a>

## P3 exit measurements

The [November 26 roadmap revision](notes/p3-p7-roadmap-revision.md) sets two [P3 exit targets](spec/PERFORMANCE.md#2-goals-draft) for native Ibex/CoreMark. Four-state mode must reach at least **3.0×** Icarus `vvp` speed, and two-state mode must reach at least **1%** of single-threaded Verilator speed. The next target for the CVA6 synthesis view is **0.2%** of single-threaded Verilator speed in two-state mode.

The `main` build at `c6c255ef` met both targets in the P3 exit run. Both native modes and the comparison engines used the same Ibex RTL, testbench and one-iteration CoreMark firmware. The CRCs were `e9f5`, `e714`, `1fd7`, `8e3a` and `e714`, and all runs ended after 433,198 cycles.

| Mode | kirimasim native | Reference | Relative speed | P3 target |
| --- | ---: | ---: | ---: | ---: |
| Four-state | 10.244 s | Icarus 13.0 `vvp`, 58.674 s | **5.73×** | 3.0× |
| Two-state | 9.939 s | Verilator 5.054, one thread, 0.1012 s | **1.018%** | 1% |

Apple M5 Max, macOS 27.2.1 arm64. Values are wall-clock medians of 6 runs per engine with alternating execution order within each mode. The host build used Apple Clang 21, `-O3 -DNDEBUG` and `-ffp-contract=off`. Native used the same saved SIR with `--tier=native`, `--state=4` or `--state=2` and `--max-scc-iter=65536`. Generated C++ used Apple Clang 21, `-O2 -fno-fast-math -ffp-contract=off`. The native cache and reference executables were prepared before timing.

RTL is the Ibex snapshot at `flow/designs/src/ibex` in OpenROAD-flow-scripts at `404977691e8496126a607dba4398b91b5a770326`, and CoreMark comes from Ibex `041098fe2380`. Icarus was built with `iverilog -g2012 -s top`; Verilator used `--binary --timing --threads 1 --top-module top -Wno-fatal`. The recorded SHA-256 prefixes are `dc4dfdc469330447` for saved SIR and `6af83d1f86eec882` for the firmware image.

The two-state result is 0.018 percentage points above the target on this host. CVA6 retains its separate tracking target.

The [Stage A record](notes/p4-performance-profile.md) shows the
snapshot verification for the 37 Ibex RTL files used in the P3 run.

<a id="ibex-coremark-replay"></a>

<a id="ibex-four-state-icarus14"></a>

### Four-state Ibex/CoreMark comparison (2026-11-29)

We compared the P3 exit kirimasim build (`c6c255ef`) with [Icarus 14.0 devel (`a2f4a3ac`)](https://github.com/steveicarus/iverilog/commit/a2f4a3ac1bb7b63722787c93db3ecf60b2ea52ec) on Apple M5 Max (macOS 27.2.1 arm64). We built the November 29 upstream master revision of Icarus with Apple Clang 21 and compiled the same 37 RTL files and testbench with `iverilog -g2012 -s top`. Kirimasim used the archived executable and saved SIR from the P3 exit run.

| Simulator | Median wall time | Speed relative to Icarus 14.0 devel |
| --- | ---: | ---: |
| Icarus 14.0 devel (vvp) | 48.840 s | 1.00× |
| kirimasim default VM (four-state) | 22.868 s | 2.14× |
| kirimasim native (four-state) | 9.881 s | 4.94× |

We compiled the RTL, prepared the native cache and ran each simulator once before timing. We then ran the three simulators serially in all six possible orders. All 18 timed runs used the same firmware, exited successfully at cycle 433,198 and matched all five CRCs. [Individual times, host load, effective options and input hashes](measurements/2026-11-29/ibex-icarus14-vm-native.json)

### Two-state Ibex/CoreMark comparison (2026-11-29)

We used the same Mac, kirimasim executable, saved SIR, Ibex RTL, testbench and firmware as the four-state session and selected `--state=2` at run time. The references were the [November 29 Verilator 5.055 development snapshot (`664f8840`)](https://github.com/verilator/verilator/commit/664f8840ee9f3f3f7f9e1173647231f11b03c36b) and the 5.054 release used for the P3 gate. We compiled both models before timing with Apple Clang 21 and `--binary --timing --threads 1 -Wno-fatal --top-module top`.

| Simulator | Median wall time |
| --- | ---: |
| Verilator 5.055 devel (1 thread) | 0.1035 s |
| Verilator 5.054 (1 thread) | 0.1045 s |
| kirimasim default VM (two-state) | 23.302 s |
| kirimasim native (two-state) | 9.771 s |

Native ran at 2.38 times VM speed, 1.059% of Verilator devel speed and 1.069% of 5.054 speed. After one warmup per configuration, we ran the VM, native and the pair of Verilator models serially in all six group orders. The two Verilator models traded places each round. Wall time covers process start to exit. All 24 timed runs exited successfully at cycle 433,198 and matched all five CRCs. [Individual samples, effective options and input hashes](measurements/2026-11-29/ibex-verilator-vm-native.json)

<a id="ibex-coremark-linux-lyra"></a>

### Ibex/CoreMark on Linux with Lyra (2026-12-01)

[Lyra](https://github.com/hankhsu1996/lyra) builds and runs only on x86-64 Linux, so it cannot join the macOS comparisons above. We timed every engine in one session on a Linux host instead, with the Ibex RTL, testbench, firmware and saved SIR of the November 29 sessions; all 40 SHA-256 values match that record. The host and the engine versions differ from the macOS sessions, so these numbers do not belong in the same table or chart as the macOS ones.

- **Host:** AMD Ryzen 9 7950X (16 cores, 32 logical CPUs), 110 GiB of memory, Ubuntu 24.04.4 LTS on WSL2, kernel 6.18.58.1-microsoft-standard-WSL2, glibc 2.39.
- **kirimasim:** `main` at `e5337f09` (0.3.0), release build (`-O3 -DNDEBUG -ffp-contract=off`) with clang 23.1.6. Native compiled the generated C++ with clang 23.1.6 (`-O2 -fno-fast-math -ffp-contract=off`).
- **Icarus Verilog:** 14.0 devel, [`837b0c0e`](https://github.com/steveicarus/iverilog/commit/837b0c0e5b1789288edd0fa044cc4c613ad4ec3c) (master on December 1). We built it with the steps of `tools/build_icarus.sh` and GCC 15.2.0, and compiled the RTL with `iverilog -g2012 -s top`.
- **Verilator:** 5.055 devel, [`11b0f134`](https://github.com/verilator/verilator/commit/11b0f134d500569905550548c3aafa10f3a1df72) (master on December 1), built with configure and GCC 15.2.0. The model used `--binary --timing --threads 1 --top-module top -Wno-fatal`. Verilator compiled it with `ccache g++ -Os` (GCC 15.2.0) and linked it with mold.
- **Lyra:** [`c5472293`](https://github.com/hankhsu1996/lyra/commit/c5472293f928684386ae131c5b16182055a8e96f) (main on December 1), built with `bazel build -c opt //:lyra` through bazelisk (Bazel 8.4.0, from Lyra's `.bazelversion`). We tried three forms: the defaults (LLVM backend, `-O 0`), `-O3`, and `--backend cpp`. Lyra compiles and links a design with the first `clang++` on `PATH`, which was clang 23.1.6.

[The script](measurements/2026-12-01/ibex-linux-engines.py) built each engine's model once and ran each configuration once untimed and checked, which also filled the native cache. It then ran six rounds, with every configuration once per round; the starting configuration rotated each round, and every other round ran in reverse. A round started only while the one-minute load was below 16, half the logical CPUs ([PERFORMANCE.md 5.3](spec/PERFORMANCE.md)). No other build or test ran during the session (22:12–22:31 JST), and the load was 0.98–1.11 before and after every timed run. The session ran with `/usr/lib/llvm-23/bin` first on `PATH`, so `clang++` was clang 23.1.6 for both kirimasim's `--cxx=clang++` and Lyra. `VERILATOR_ROOT` was unset, so the Verilator named above used its own files. Wall time covers process start to exit. All 36 timed runs exited successfully at cycle 433,198 and matched all five CRCs.

| Engine | States | Median wall time | Relative to Icarus | Share of Verilator speed |
| --- | ---: | ---: | ---: | ---: |
| Icarus 14.0 devel (vvp) | 4 | 63.657 s | 1.00× | 0.242% |
| kirimasim default VM | 4 | 36.326 s | 1.75× | 0.425% |
| kirimasim native | 4 | 16.993 s | 3.75× | 0.908% |
| kirimasim default VM | 2 | 36.807 s | 1.73× | 0.419% |
| kirimasim native | 2 | 16.341 s | 3.90× | 0.944% |
| Verilator 5.055 devel (1 thread) | 2 | 0.154 s | 412.55× | 100% |
| Lyra: defaults, `-O3`, `--backend cpp` | 4 | failed to build | – | – |

Both ratios are given for every row. Icarus runs four-state and Verilator two-state, so the like-for-like ratios are Icarus for the four-state rows and Verilator for the two-state rows. Native ran at 2.14 times VM speed in four-state mode and 2.25 times in two-state mode; two-state native took 0.962 times the four-state time.

- **Building the engines:** Icarus took 75 s, Verilator 177 s and Lyra 823 s. The three built at the same time (`make -j16` for Icarus and Verilator, Bazel's default parallelism for Lyra), so these are not each one's time on an idle machine.
- **Building the Ibex model:** `iverilog` took 0.05 s, and Verilator 0.60 s. ccache probably already held Verilator's objects from a one-round trial of the script just before, whose build took 7.50 s. Whether that trial started from an empty cache is not confirmed. The untimed first native run, which compiles the generated C++, took 22.6 s in four-state mode and 20.7 s in two-state mode.
- **Lyra failed to build:** all three forms stopped in the front end with the same error. `tb.sv` sets `` `timescale 1us/1us ``, and none of the 37 RTL files sets a time scale. Lyra reported "design element does not have a time scale defined but others in the design do" for each RTL design element, and stopped at its error limit after 20 of them. Icarus and Verilator accepted the files as given. kirimasim ran from the saved SIR. Given the same files in the same way, its current build reports the same error, and it accepts them with `--single-unit` or `--timescale=1us/1us`. Which option produced the saved SIR of the P3 exit run is not recorded. As planned for this session, we changed neither the RTL, the testbench nor Lyra's options. With its own `--single-unit`, Lyra builds and runs Ibex ([second session](#ibex-coremark-linux-lyra-single-unit)). Its `--timescale` option was not tried.
- **Two-state Lyra:** Lyra has no option that runs a whole design in two-state mode. `lyra --help` at this commit lists none, and Lyra's [LIR notes](https://github.com/hankhsu1996/lyra/blob/c5472293f928684386ae131c5b16182055a8e96f/docs/architecture/lir.md) record two-state or four-state as part of each integral type. Ibex's RTL is declared four-state, so a Lyra row belongs with the four-state rows, as in the second session below.
- **Peak memory:** the record's peak RSS for vvp and the Verilator model, about 24 MB, is the size of the measuring Python process. Linux keeps a process's peak across `exec`, so these values are a floor, not those programs' own peak. A `/bin/true` started the same way from a 217 MB Python process reported 217 MB.
- **Not measured:** how WSL2 compares with Linux running directly on the same hardware.

[Individual samples, loads, effective commands, failure messages and input hashes](measurements/2026-12-01/ibex-linux-engines.json) · [Measurement script](measurements/2026-12-01/ibex-linux-engines.py)

<a id="ibex-coremark-linux-lyra-single-unit"></a>

#### Second session: Lyra with `--single-unit` (2026-12-01)

kirimasim reads these files only with `--single-unit` or `--timescale`, so we ran a second session in which every Lyra form also got `--single-unit` (the script's `--lyra-option=--single-unit`). The host, engines, inputs and method were those of the first session, and kirimasim again ran from the saved SIR. The session ran from 22:47 to 23:53 JST, and the load was 1.00–1.10 before and after every timed run. All 54 timed runs exited successfully at cycle 433,198 and matched all five CRCs.

| Engine | States | Median wall time | Relative to Icarus | Share of Verilator speed |
| --- | ---: | ---: | ---: | ---: |
| Icarus 14.0 devel (vvp) | 4 | 62.903 s | 1.00× | 0.244% |
| kirimasim default VM | 4 | 35.332 s | 1.78× | 0.434% |
| kirimasim native | 4 | 16.318 s | 3.85× | 0.940% |
| Lyra, defaults (LLVM backend, `-O 0`) | 4 | 24.704 s | 2.55× | 0.621% |
| Lyra, `-O3` | 4 | 20.878 s | 3.01× | 0.735% |
| kirimasim default VM | 2 | 35.827 s | 1.76× | 0.428% |
| kirimasim native | 2 | 15.880 s | 3.96× | 0.966% |
| Verilator 5.055 devel (1 thread) | 2 | 0.153 s | 409.98× | 100% |

- **Four-state comparison:** kirimasim native took 0.66 times the time of Lyra's defaults and 0.78 times that of Lyra `-O3`. The kirimasim VM took 1.43 times the time of Lyra's defaults and 1.69 times that of Lyra `-O3`. Lyra builds the design into a program ahead of the run, and its build is not in these times: building the Ibex model took 2.6 s at its defaults and 5.2 s with `-O3`.
- **Optimization levels:** kirimasim compiles generated C++ at a fixed `-O2`, while the Lyra rows are at `-O 0` and `-O3`. The effect of a different level on kirimasim is not confirmed.
- **C++ backend:** the record also holds Lyra's `--backend cpp` form; it is left out of this table.
- **Against the first session:** every engine that ran in both sessions took 0.6–4.0% less time in the second. The cause is not confirmed.
- **Same caveats as the first session:** Verilator's model build took 1.0 s with ccache, and the record's peak RSS for vvp and the Verilator model is the launcher's size.

[Individual samples, loads, effective commands and input hashes](measurements/2026-12-01/ibex-linux-engines-lyra-single-unit.json)

<a id="p3-coremark"></a>

## P3 development builds on Ibex and CVA6 (2026-11-23)

The RTL targets at the time were at least 10× Icarus speed in four-state mode and 0.5–1× single-threaded Verilator speed in two-state mode. Speed is **reference run time divided by kirimasim run time**. The last column shows the additional speedup needed for the lower historical target.

| Design and mode | kirimasim native | Reference | Relative speed | Speedup still needed |
| --- | ---: | ---: | ---: | ---: |
| Ibex, four-state | 134.46 s | Icarus 13.0, 541.97 s | 4.03× | 2.48× |
| Ibex, two-state | 136.18 s | Verilator 5.054, 1.057 s | 0.00776× | 64.4× |
| CVA6 synthesis view, two-state | 1,345.02 s | Verilator 5.054, 1.881 s | 0.00140× | 358× |

**Ibex.** On macOS arm64, `f9edd4bd` ran with `--tier=native` and either `--state=4` or `--state=2`. All four runs used the same CoreMark image with 10 iterations. All five CRCs and the final cycle count (4,099,842) matched. Each engine was timed once, after compilation and cache preparation. These are run-only observations. This native mode already enabled islands before the VM default changed at `a4075801`.

**CVA6.** The `cv32a65x` synthesis view honors the upstream RTL's synthesis exclusions. At `8a533ad0`, kirimasim in both state modes and Verilator matched all five CRCs and 1,051,805 cycles for one CoreMark iteration. Icarus 13.0 rejected a struct-typed `localparam` in this configuration, so there is no four-state speed ratio. The full simulation RTL still encounters 59 unsupported concurrent-assertion diagnostics.

<a id="v013-daily25"></a>

## Release 0.1.3 and Icarus on all 25 daily workloads (macOS, 2026-11-21)

The release build of `v0.1.3` (`b5b4cef0`, AppleClang 21) and Icarus Verilog 14.0 devel (`1eba369`) ran on an Apple M5 Max with macOS 27.2.1 arm64. All 25 daily inputs from the [fixed manifest](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json) were included. Source hashes and expected outputs were checked for both tools. After a warmup at N=1 for each tool, both N=1 and the listed N ran five times, serially, with rotating tool and count order. Δ is the median T(N) minus the median T(1). Icarus times cover `vvp` execution after `iverilog -g2012` compilation. Speedup is Icarus Δ divided by kirimasim Δ. Other work shared the host. The initial and final one-minute load averages were 13.49 and 5.24.

| Workload | N | kirimasim Δ (s) | Icarus Δ (s) | Speedup |
|---|---:|---:|---:|---:|
| `casez_struct` | 5,000,000 | 1.5060 | 4.2073 | 2.794× |
| `comb_chain` | 3,000,000 | 5.6654 | 19.3356 | 3.413× |
| `dyn_queue` | 4,000,000 | 3.3978 | 8.9655 | 2.639× |
| `fork_join` | 4,000,000 | 3.8778 | 6.0864 | 1.570× |
| `func_call` | 1,500,000 | 2.9409 | 9.6267 | 3.273× |
| `gate_udp` | 400,000 | 1.5581 | 3.0940 | 1.986× |
| `mem_rw` | 4,000,000 | 1.6003 | 3.2921 | 2.057× |
| `nba_burst` | 500,000 | 0.0390 | 0.1002 | 2.569× |
| `nba_shift` | 1,000,000 | 6.6163 | 23.8698 | 3.608× |
| `proc_wait` | 1,000,000 | 2.6631 | 5.3295 | 2.001× |
| `string_fmt` | 500,000 | 1.4626 | 7.1688 | 4.902× |
| `wide_arith` | 1,500,000 | 1.4498 | 2.0440 | 1.410× |
| `fourstate_mix` | 1,000,000 | 0.3089 | 1.2826 | 4.152× |
| `fifo_stream` | 200,000 | 0.1592 | 0.2821 | 1.772× |
| `uart_loopback` | 20,000 | 0.1685 | 0.1764 | 1.047× |
| `bus_fabric` | 150,000 | 0.3775 | 0.4036 | 1.069× |
| `hierarchy_fanout` | 100,000 | 2.1429 | 4.4194 | 2.062× |
| `event_fanout` | 50,000 | 1.0219 | 1.7167 | 1.680× |
| `word_boundary` | 4,000,000 | 2.3880 | 5.6455 | 2.364× |
| `wide_divide` | 80,000 | 0.0766 | 0.4364 | 5.696× |
| `packed_slice` | 1,500,000 | 0.9302 | 2.1072 | 2.265× |
| `memory_scatter` | 5,000,000 | 0.7517 | 4.2345 | 5.633× |
| `clock_domains` | 20,000 | 0.0495 | 0.0625 | 1.263× |
| `fourstate_arith` | 100,000 | 0.0679 | 0.1413 | 2.081× |
| `resolved_bus` | 50,000 | 0.0874 | 0.2434 | 2.785× |

Inputs below 1.15× in the primary comparison were repeated 11 times per size. The repeat speedups were `uart_loopback` 1.015×, `bus_fabric` 1.027×.

## Simulation speed in 0.1.3 on macOS (2026-11-21)

On an Apple M5 Max running macOS arm64, the v0.1.2 tag, the 0.1.3 runtime candidate and Icarus Verilog 14.0 devel (`1eba369`) ran in rotating order. Each input size ran 11 times. The simulation-time delta Δ is the median T(N) minus the median T(1). Icarus timings cover `vvp` on the compiled input. Every run produced the expected output.

| Design | N | 0.1.2 Δ (ms) | 0.1.3 candidate Δ (ms) | Icarus Δ (ms) |
|---|---:|---:|---:|---:|
| `uart_loopback` | 20,000 | 225.6 | 166.5 | 172.7 |
| `bus_fabric` | 150,000 | 592.1 | 374.7 | 395.7 |
| `clock_domains` | 20,000 | 63.4 | 46.8 | 60.8 |

With N quadrupled and seven repetitions per size, the candidate deltas were 2.9%, 5.2% and 24.1% lower than Icarus, respectively.

## Simulation speed in 0.1.2 on macOS (2026-11-20)

Measured with Apple M5 Max, 18 cores and 128 GiB on macOS 27.2.1 arm64. The initial 1-, 5- and 15-minute load averages were 65.61/93.50/74.00. Local CI shared the host during the campaign. The release builds use AppleClang 21.0.0.21000401 with `-O3 -DNDEBUG -ffp-contract=off` and default simulation options. The candidate contains the runtime changes at `5eede4659338` and reports version 0.1.1 before the release metadata is applied. The baseline is `cb97fc93bf6b`, the `v0.1.1` tag is `26f359bcd504` and the starting `main` is `3159cb87b1d7`. Icarus Verilog is a pinned 14.0 devel build at `1eba369` using `iverilog -g2012` and `vvp`.

Each version ran each of the 25 daily inputs once at `+n=1` to warm up and five times at each count. The runs used one process at a time and alternated the orders of the counts and tools. Every run had the expected output line. Δ = median T(N) − median T(1). For Icarus, Δ uses only `vvp` runs, with compilation recorded separately. The geometric mean candidate ratio is **0.760** against `cb97fc93`, **0.525** against v0.1.1, **0.800** against the starting `main` and **0.484** against Icarus. The commit with timing results in its message is `af65d4ba4093` and has the same source tree.

| Design | +n | v0.1.1 Δ s | cb97fc93 Δ s | Starting main Δ s | 0.1.2 candidate Δ s | Icarus Δ s | Baseline / Icarus | Candidate / Icarus |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `casez_struct` | 5,000,000 | 4.2237 | 2.1663 | 1.9517 | 1.7579 | 4.7776 | 0.453 | 0.368 |
| `comb_chain` | 3,000,000 | 10.7142 | 6.2330 | 6.0916 | 5.2849 | 12.4355 | 0.501 | 0.425 |
| `dyn_queue` | 4,000,000 | 7.6180 | 6.4992 | 4.5463 | 3.4582 | 11.5117 | 0.565 | 0.300 |
| `fork_join` | 4,000,000 | 15.5864 | 13.1726 | 11.6872 | 11.5496 | 17.3838 | 0.758 | 0.664 |
| `func_call` | 1,500,000 | 6.0014 | 4.7980 | 4.6721 | 3.6845 | 12.8827 | 0.372 | 0.286 |
| `gate_udp` | 400,000 | 5.1422 | 2.8383 | 2.8178 | 2.3790 | 3.7911 | 0.749 | 0.628 |
| `mem_rw` | 4,000,000 | 3.6730 | 2.4908 | 2.2793 | 1.9210 | 3.4271 | 0.727 | 0.561 |
| `nba_burst` | 500,000 | 0.1063 | 0.0732 | 0.0720 | 0.0560 | 0.1296 | 0.565 | 0.432 |
| `nba_shift` | 1,000,000 | 16.1566 | 9.6068 | 9.1581 | 6.4924 | 19.4045 | 0.495 | 0.335 |
| `proc_wait` | 1,000,000 | 6.5223 | 5.3395 | 5.0716 | 3.8601 | 5.8187 | 0.918 | 0.663 |
| `string_fmt` | 500,000 | 3.5945 | 2.8747 | 2.9491 | 1.8914 | 8.6957 | 0.331 | 0.218 |
| `wide_arith` | 1,500,000 | 2.0704 | 2.0038 | 2.0218 | 1.8483 | 2.4977 | 0.802 | 0.740 |
| `fourstate_mix` | 1,000,000 | 1.0040 | 0.7236 | 0.6988 | 0.4678 | 1.6068 | 0.450 | 0.291 |
| `fifo_stream` | 200,000 | 0.4791 | 0.3585 | 0.3418 | 0.2744 | 0.3552 | 1.009 | 0.773 |
| `uart_loopback` | 20,000 | 0.4457 | 0.3627 | 0.3430 | 0.2944 | 0.2177 | 1.666 | 1.352 |
| `bus_fabric` | 150,000 | 1.1791 | 0.9056 | 0.9653 | 0.7042 | 0.5128 | 1.766 | 1.373 |
| `hierarchy_fanout` | 100,000 | 7.9817 | 5.5130 | 5.0902 | 4.2016 | 5.4833 | 1.005 | 0.766 |
| `event_fanout` | 50,000 | 2.4575 | 2.1631 | 1.9997 | 1.6535 | 2.3116 | 0.936 | 0.715 |
| `word_boundary` | 4,000,000 | 4.8180 | 3.7858 | 3.7581 | 3.2903 | 7.3076 | 0.518 | 0.450 |
| `wide_divide` | 80,000 | 0.6868 | 0.0974 | 0.0945 | 0.0818 | 0.4862 | 0.200 | 0.168 |
| `packed_slice` | 1,500,000 | 1.6706 | 1.5584 | 1.5391 | 1.1148 | 2.4394 | 0.639 | 0.457 |
| `memory_scatter` | 5,000,000 | 2.9989 | 1.4088 | 1.3676 | 0.9548 | 5.1010 | 0.276 | 0.187 |
| `clock_domains` | 20,000 | 0.1256 | 0.1086 | 0.0946 | 0.0807 | 0.0771 | 1.409 | 1.047 |
| `fourstate_arith` | 100,000 | 0.1057 | 0.0940 | 0.0961 | 0.0811 | 0.1706 | 0.551 | 0.475 |
| `resolved_bus` | 50,000 | 0.2161 | 0.1579 | 0.1512 | 0.1117 | 0.2973 | 0.531 | 0.376 |

Icarus had a smaller Δ on 3 of 25 inputs (`bus_fabric` 1.37×, `uart_loopback` 1.35×, `clock_domains` 1.05×). The two Icarus ratio columns show how the ten inputs slower on the earlier Linux run compare on this Mac. Only this Mac campaign covers the candidate. Linux timing, an expanded workload and Callgrind instruction counts remain unmeasured.

`ScalarCode` grew from 48 to 56 bytes. `InstrInfo` is 88 bytes in both builds. The median across inputs of the `+n=1` medians is 10.75 / 11.06 ms for baseline / candidate. The 0.1.1 verified-SIR probe gives median load-and-empty-run time below. Peak RSS also includes design construction and verification.

| Instructions | Width | Baseline load ms | Candidate load ms | Baseline peak MiB | Candidate peak MiB |
|---:|---:|---:|---:|---:|---:|
| 101,001 | 32 | 6.94 | 7.75 | 41.8 | 42.8 |
| 101,001 | 64 | 6.68 | 6.99 | 41.8 | 42.8 |
| 101,001 | 65 | 4.68 | 5.32 | 36.6 | 36.6 |
| 404,001 | 32 | 27.39 | 30.64 | 155.2 | 159.4 |
| 404,001 | 64 | 27.01 | 29.46 | 155.2 | 159.4 |
| 404,001 | 65 | 19.35 | 20.74 | 134.4 | 134.7 |

The measured revision records the five-repetition deltas for `nba_shift` and `bus_fabric` in its [commit message](https://github.com/kurochan001/kirimasim/commit/af65d4ba4093).

## macOS speed improvements for 0.1.1 (2026-11-17)

Version 0.1.1 adopts word-based wide shifts and aligned selections, immutable operand-type caching, and integral/void instruction routing. The [detailed report](https://github.com/kurochan001/kirimasim-tests/blob/main/docs/simulation-speed-20261117.md) distinguishes the earlier full thirteen-input measurement from the final three-input comparison.

At `7f5a9134`, the thirteen-input time ratio has geometric mean 0.823 against Icarus and 0.774 against the unoptimized source; ten inputs have smaller time. At the final routing source `1745b8fc`, paired timing improves gate_udp 4.2%, mem_rw 10.0% and proc_wait 4.8% relative to 7f5a9134. Directly remeasured against Icarus:

| Design | 1745b8fc Δ s | Icarus Δ s | 1745/Icarus |
|---|---:|---:|---:|
| `gate_udp` | 3.815 | 2.600 | 1.467 |
| `mem_rw` | 3.039 | 2.781 | 1.093 |
| `proc_wait` | 4.975 | 5.093 | 0.977 |

Only proc_wait has a smaller median Δ among these three. The final source has no new thirteen-input timing score. These Mac measurements are provisional with concurrent local CI, five repetitions per count/tool, Δ = median T(N) − median T(1). Linux performance/RSS remeasurement of the adopted source remains deferred. No performance acceptance criterion changes.

On the measured Mac, the first type cache grows InstrInfo from 72 to 88 bytes (about +6 MiB RSS on a 404,001-instruction probe); the routing bit stays within 88 bytes. The additional routing load probe is about 11 ms and 134 MiB for both sources. The detailed report retains raw samples, spread, hashes and separate campaign conditions. Historical measurements below retain their original scope.

The historical record below contains two separate tier 1 measurements: macOS on 2026-10-23
at `dec94ff21979`, and [Linux (WSL2) on 2026-10-25](#development-versions-on-linux-wsl2-2026-10-25)
at `b66834254c65`, on eleven designs with the newest development versions of
Icarus Verilog, Verilator and Lyra. It supports the
[README summary](../README.md) without changing performance acceptance criteria.

The execution-control options in [P1 features](P1_FEATURES.md), container
integration, repeated event controls, aggregate capture/timing and wide gate-mask changes were added
after the macOS runs. The Linux run uses a later simulator revision;
the macOS and short test-suite times below have not been refreshed. The latest
[functional validation](notes/p1-icarus-progress.md) and
[Icarus 13.0 feature comparison](notes/icarus-13-comparison.md) use newer
sources; neither is itself a timing or memory measurement.

## macOS conditions (2026-10-23)

- kirimasim 0.0.0, commit `dec94ff21979`, release build, `-O3 -DNDEBUG`,
  `-ffp-contract=off`, AppleClang 21.0.0.21000334. Default runtime options,
  including `--bounds-check=off`. Uncommitted documentation and measurement
  tooling changes do not affect the simulator binary.
- Icarus Verilog 14.0 devel, `s20260301-541-gb25510638`.
- Verilator 5.053 devel, `v5.052-349-g2cb54975a`.
- Apple M5 Max, 18 cores, 128 GiB, macOS 27.0.1 arm64. Pre-benchmark load
  averages (1/5/15 minutes): 2.37/2.54/3.26. Benchmarks, sv-tests and the
  own suite were run sequentially, without overlapping each other. OS
  background processes were not stopped.
- These are locally available comparison builds; whether they are the
  projects' newest versions is not confirmed. The tables below up to
  [Development versions on Linux](#development-versions-on-linux-wsl2-2026-10-25) are
  these macOS runs only; that section is a separate measurement on another
  machine with other tool versions, and its numbers are not mixed with these.

## Simulation time

[tools/bench.py](../tools/bench.py) warmed each design/tool once, then
alternated five runs with `+n=1` and five at the stated count. Times below
are the large-run median less the small-run median, in seconds. Expected
results were unchanged. All 60 measured large runs had their output and
exit status checked; all matched.

| Design | `+n=` | kirimasim | Icarus Verilog | Verilator |
| --- | --- | --- | --- | --- |
| `comb_chain` | 3,000,000 | 5.043 s | 7.968 s | 0.142 s |
| `nba_shift` | 1,000,000 | 11.273 s | 18.739 s | 0.120 s |
| `proc_wait` | 1,000,000 | 3.966 s | 5.204 s | 1.817 s |
| `fork_join` | 4,000,000 | 2.763 s | 4.084 s | 0.843 s |

For these four designs kirimasim was about 1.31–1.66 times faster than
Icarus; Verilator was about 2.2–93.9 times faster than kirimasim. Four-state
interpretation and two-state C++ generation have different execution models.
These results alone do not establish general real-design performance or
an improvement over earlier versions, and do not resolve issue #28.

### Small-run startup-inclusive time (ms)

Medians of five `+n=1` runs, including kirimasim's reading and elaboration.

| Design | kirimasim | Icarus Verilog | Verilator |
| --- | --- | --- | --- |
| `comb_chain` | 8.067 | 6.426 | 3.164 |
| `nba_shift` | 7.714 | 6.266 | 3.107 |
| `proc_wait` | 8.353 | 7.272 | 3.445 |
| `fork_join` | 7.402 | 6.187 | 3.168 |

### Design build time (seconds, once per design)

Icarus uses `iverilog -g2012`; Verilator uses `--binary --timing`, its
default C++ settings and `--build-jobs 0`. The script and raw data give the
warning options too. kirimasim has no separate design build; preparation
occurs within a run. A clean build of kirimasim itself was not timed.

| Design | kirimasim | Icarus Verilog | Verilator |
| --- | --- | --- | --- |
| `comb_chain` | — | 0.023 | 1.581 |
| `nba_shift` | — | 0.014 | 1.528 |
| `proc_wait` | — | 0.015 | 1.641 |
| `fork_join` | — | 0.014 | 1.542 |

### Peak RSS (MiB)

The median of the per-process peak RSS across five large runs, not the
maximum over all samples.

| Design | kirimasim | Icarus Verilog | Verilator |
| --- | --- | --- | --- |
| `comb_chain` | 9.19 | 5.34 | 2.00 |
| `nba_shift` | 9.19 | 5.50 | 2.00 |
| `proc_wait` | 10.09 | 5.86 | 2.16 |
| `fork_join` | 9.19 | 5.33 | 2.06 |

## Development versions on Linux (WSL2), 2026-10-25

Measured on 2026-10-25, 10:55–11:42 UTC, on eleven designs: the four above
and seven written for other mechanisms, with the same method, by
[tools/bench.py](../tools/bench.py), each tool at its newest development
commit of that day. It is a separate measurement from the macOS one above:
another machine, and other tool versions.

- kirimasim 0.0.0, commit `b66834254c65` (main), release build
  (`-O3 -DNDEBUG`), clang 20.1.8.
- Icarus Verilog 14.0 devel, `2b8d42dc088f` (master), built with the steps of
  `tools/build_icarus.sh`.
- Verilator 5.053 devel, `1838b6ed035c` (master), built with configure's
  defaults; the generated C++ is compiled with `ccache g++ -Os` (g++ 15.2.0)
  and linked with mold.
- Lyra at `63922502ff0a` (main), built with `bazel build -c opt`. Its default
  backend is the C++ backend (a program built without `--backend` is the same
  file as one built with `--backend cpp`); the LLVM backend, which Lyra's
  README calls the main one, is a column of its own. Both at Lyra's default
  `-O 0`, each design built once into an empty cache; designs are compiled
  with clang 20.1.8.
- AMD Ryzen 9 7950X (32 logical CPUs under WSL2), 110 GiB, Ubuntu 24.04.4 LTS
  on WSL2, kernel 6.18.33.1, glibc 2.39. The runs started once the 1-minute
  load average had stayed under 1.2 with no other build or test running;
  0.22–1.15 during them. The benchmark runs were sequential; these load
  observations do not establish the absence of background work.

The seven new designs, under [bench/](../bench/), each print one checksum
line that kirimasim, Icarus Verilog and Verilator printed alike at its count
when it was added; none depends on X or Z, so two-state Verilator agrees:

| Design | What it does | `+n=` |
| --- | --- | --- |
| `wide_arith` | 256-bit additions, a 128-bit product, shifts and compares in one loop | 1,500,000 |
| `mem_rw` | A 1024-word memory written and read at moving addresses on every clock edge | 4,000,000 |
| `func_call` | A task with `inout` and `output` arguments calling a function that recurses four deep | 1,500,000 |
| `string_fmt` | `$sformatf`, `substr`, concatenation and a hash of every character | 500,000 |
| `dyn_queue` | A queue fed and drained around a dynamic array | 4,000,000 |
| `gate_udp` | 32 xor gates and 32 instances of a combinational UDP | 400,000 |
| `casez_struct` | `casez` decoding into a packed struct and a register file | 5,000,000 |

Seconds (large-run median less the `+n=1` median). All 265 large runs that
were built had exit status 0 and the expected line, and every `+n=1` run
printed `n=1`. Lyra does not support gates or UDPs yet, so it built no
program for `gate_udp`.

| Design | `+n=` | kirimasim | Icarus Verilog | Verilator | Lyra (C++ backend, default) | Lyra (LLVM backend) |
| --- | --- | --- | --- | --- | --- | --- |
| `comb_chain` | 3,000,000 | 9.249 s | 9.796 s | 0.223 s | 31.915 s | 2.878 s |
| `nba_shift` | 1,000,000 | 25.486 s | 26.585 s | 0.196 s | 140.711 s | 5.900 s |
| `proc_wait` | 1,000,000 | 6.786 s | 5.688 s | 2.283 s | 73.445 s | 6.164 s |
| `fork_join` | 4,000,000 | 4.837 s | 5.023 s | 1.190 s | 15.826 s | 4.860 s |
| `wide_arith` | 1,500,000 | 4.944 s | 2.036 s | 0.086 s | 6.236 s | 0.380 s |
| `mem_rw` | 4,000,000 | 4.937 s | 3.645 s | 0.696 s | 23.079 s | 2.705 s |
| `func_call` | 1,500,000 | 4.917 s | 7.511 s | 0.005 s | 7.887 s | 0.395 s |
| `string_fmt` | 500,000 | 5.003 s | 8.080 s | 0.135 s | 18.770 s | 0.279 s |
| `dyn_queue` | 4,000,000 | 4.112 s | 6.686 s | 0.083 s | 16.275 s | 0.412 s |
| `gate_udp` | 400,000 | 5.378 s | 3.517 s | 0.046 s | not supported | not supported |
| `casez_struct` | 5,000,000 | 3.976 s | 4.117 s | 0.018 s | 22.159 s | 0.466 s |

- The spread of the five large runs was at most 7.8% of their median, but
  14.7% for Verilator on `comb_chain`.
- kirimasim was slower than Icarus Verilog on `proc_wait` (1.19 times),
  `wide_arith` (2.4 times), `mem_rw` (1.35 times) and `gate_udp` (1.53
  times); faster on `func_call` (1.53 times), `string_fmt` (1.61 times) and
  `dyn_queue` (1.63 times); and within about 6% on the other four. Verilator
  was faster than kirimasim on every design. Lyra's default backend was
  slower than kirimasim on every design it built; its LLVM backend was faster
  on all of them but `fork_join`, where the two were within 1%.
- kirimasim at `b66834254c65` was slower than at `8a8607690aa6`, measured the
  same morning (`comb_chain` 9.249 s against 8.288 s), while Icarus Verilog
  and Verilator kept their times. Run alternately three times each, the later
  commit took 1.08 times as long on `comb_chain` and `proc_wait` and 1.14
  times on `fork_join`. A bisection on `fork_join` puts the change at
  `b17234e420b6` (4.26 s at its parent, 4.96 s with it).
- On `dyn_queue`, kirimasim's peak memory grows with the count: GNU time gave
  44 MiB at 100,000, 164 MiB at 1,000,000 and 541 MiB at 4,000,000, about
  130 bytes per iteration, while the queue never holds more than 33 elements.
  Why is not confirmed.
- `+n=1` runs took 1–6 ms for every tool. Builds, timed apart: Icarus
  0.005–0.024 s; Verilator 0.34–1.06 s with ccache; Lyra 5.4–6.3 s (default)
  and 0.44–0.50 s (LLVM backend) into an empty cache.
- Sampled RSS high-water values (median of the five large runs, MiB):
  kirimasim 21.6–25.3 and 547.5 on `dyn_queue`, Icarus 7.7–8.2, Verilator
  1.4–3.9, Lyra 4.3–4.8 (default) and 5.2–5.7 (LLVM). On Linux,
  tools/bench.py samples each program's `VmHWM` every 10 ms. A peak near
  process exit can fall after the last sample, so these are observed
  high-water values, not guaranteed final peak RSS; Verilator's 1.4 MiB on
  `func_call`, a run of a few milliseconds, is such a sample. `ru_maxrss` of a
  child also counts the Python process it was started from, so earlier Linux
  numbers, including the nightly job's before the sampling, cannot be below
  about 19 MiB. The sampling breaks direct comparison with that earlier Linux
  RSS history; macOS still uses `ru_maxrss`.
- An earlier run the same morning, on the four first designs with kirimasim
  `8a8607690aa6`, is kept as raw data in
  [measurements/2026-10-25-wsl2/bench.json](measurements/2026-10-25-wsl2/bench.json).
- Raw data: [bench.json](measurements/2026-10-25-wsl2-designs/bench.json).

### Reproducing the Linux comparison

Use the executable versions and build settings listed above. Set `KIRIMASIM`,
`IVERILOG`, `VERILATOR` and `LYRA` to their executable paths; `vvp` must be
next to `iverilog`. `LYRA_COMMIT` is the full commit of the Lyra build
(`63922502ff0a0cdc8d162009f73abc11b2401415` for this record). If
`VERILATOR_ROOT` is set for another Verilator, unset it. Run this separately
from other measurements:

```sh
env -u VERILATOR_ROOT python3 tools/bench.py --kirimasim "$KIRIMASIM" \
  --iverilog "$IVERILOG" --verilator "$VERILATOR" \
  --lyra "$LYRA" --lyra-llvm "$LYRA" --lyra-version "$LYRA_COMMIT" \
  --runs 5 --out build/bench-linux
```

`--lyra` uses the executable's default backend; `--lyra-llvm` explicitly
selects LLVM. `--lyra-version` records the supplied commit because this Lyra
executable has no `--version`. Building Lyra itself with `-c opt` does not
change the design's default `-O 0` used by these commands.

The tool writes `results.json` and `summary.md` even when a design fails and
exits 1 if any result fails; a failed design keeps its `stage` and
`diagnostics` and is not a zero-second run. Successful records keep the
warmup, five small and five large samples, output lines, exit status and
timeout flags. On Linux, `max_rss_mib` is a sampled `VmHWM` value; an
unobserved value is `null`, not zero. `bench_report.py` still reads this same
key and does not separate historical RSS acquisition methods automatically;
interpret nightly RSS comparisons across the method change accordingly.

The published JSON preserves the original samples; rerunning creates new
measurements. Use the recorded simulator revisions to reproduce this record;
using a newer revision measures that revision instead. Do not use `--n` for
the published comparison: it overrides the work counts and disables the
full expected-checksum check.

## Short test-suite times

The [sv-tests runner](../tools/svtests.py) and
[own-population timing tool](../tools/measure_population_times.py) ran each
test once, with up to six concurrent tests. Totals sum per-test durations;
they are not elapsed suite times. Startup and preparation dominate these
short tests, so these are separate from the simulation-speed comparison.

- sv-tests: 344 cases at pinned `15490e95fd978ada1c1dc59b7c4b53a7edb23b78`.
  In these runs kirimasim passed 213 and Icarus 210.
- Own P1 population: 1,466 cases from frozen kirimasim-tests `179c55de9c83`.
  Runners were copied and fixed at `bc1609dc0055`. kirimasim passed 1,451;
  Icarus passed 1,274. Existing runners judged the results; no expectations
  changed.
- kirimasim preparation is `--dump-sir`; running is whole duration less
  preparation, clamped to zero. Icarus preparation is compilation; running
  starts its program. The own-suite runner invokes `vvp` with the program.
  Normalization and Python judging time are excluded.
- kirimasim's difference includes noise and SIR-printing cost. Verilator's
  per-test rebuild time was not measured. The historical acceptance-count
  comparison tables were not refreshed by this timing run.

| Test set | Simulator | Build step | Run step | Total |
| --- | --- | --- | --- | --- |
| sv-tests, 344 | kirimasim | 7.06 s | 0.18 s | 7.24 s |
|  | Icarus Verilog | 4.79 s | 33.52 s | 38.31 s |
| Own P1 population, 1,466 | kirimasim | 11.65 s | 1.15 s | 12.80 s |
|  | Icarus Verilog | 21.54 s | 9.15 s | 30.70 s |

For tests **both measured tools passed**, the subset is below. It differs
from the earlier three-way intersection. The 184 sv-tests cases include
43 expected rejections. Totals are computed before rounding, so displayed
build plus run may differ from the total by 0.01 s.

| Test set | Simulator | Build step | Run step | Total |
| --- | --- | --- | --- | --- |
| sv-tests, 184 | kirimasim | 1.70 s | 0.09 s | 1.79 s |
|  | Icarus Verilog | 2.51 s | 27.22 s | 29.73 s |
| Own P1 population, 1,269 | kirimasim | 10.06 s | 1.00 s | 11.06 s |
|  | Icarus Verilog | 18.75 s | 9.04 s | 27.79 s |

## Raw data and reproduction

- [Linux bench.json](measurements/2026-10-25-wsl2-designs/bench.json): the eleven
  designs and five tool/backend columns of 2026-10-25, every run and the build
  commands. Reproduction is described in the Linux section above. The earlier
  Linux runs, of the four first designs, are kept in
  [measurements/2026-10-25-wsl2/bench.json](measurements/2026-10-25-wsl2/bench.json)
  (the same morning, kirimasim `8a8607690aa6`) and
  [measurements/2026-10-24-wsl2/bench.json](measurements/2026-10-24-wsl2/bench.json)
  (older tool versions).
- [bench.json](measurements/2026-10-23/bench.json): all five timing samples,
  medians, RSS, versions, load, options and SHA-256 hashes of the designs,
  script and kirimasim binary.
- [svtests.json](measurements/2026-10-23/svtests.json): per-test verdicts and times.
- [population.json](measurements/2026-10-23/population.json): per-test verdicts,
  times and SHA-256 hashes of the four runner files.

The commands below reproduce the older macOS and short test-suite measurements.
Set the variables to the executable/checkouts at those recorded versions.
`TESTS_REPO` is a kirimasim-tests clone containing `179c55de9c83`;
`RUNNERS_REPO` is kirimasim-tests at `bc1609dc0055`. `SV_TESTS` is the pinned
sv-tests checkout including its UVM submodule. Run the measurements
sequentially.

```sh
cmake --preset release
cmake --build --preset release
python3 tools/check_release_flags.py
python3 tools/bench.py --kirimasim build/release/src/driver/kirimasim \
  --iverilog "$IVERILOG" --verilator "$VERILATOR" --runs 5 --out build/bench
python3 tools/svtests.py --sv-tests "$SV_TESTS" \
  --kirimasim build/release/src/driver/kirimasim --iverilog "$IVERILOG" \
  --jobs 6 --out build/suite-times/svtests
mkdir -p build/population
git -C "$TESTS_REPO" archive 179c55de9c83 > build/population.tar
tar -xf build/population.tar -C build/population
python3 tools/measure_population_times.py --tests-repo build/population \
  --runner-repo "$RUNNERS_REPO" --kirimasim build/release/src/driver/kirimasim \
  --iverilog "$IVERILOG" --jobs 6 --out build/suite-times/population.json
```
