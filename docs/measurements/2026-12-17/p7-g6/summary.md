# P7 G6 local measurements of spi_avip

[日本語](summary.ja.md) · The English version is authoritative.

All ten medians meet the limit of 1.05 times the W5 reference. The five source and saved-SIR pairs produced identical standard output. This record covers the SPI checks only. The P7 exit decision remains open.

Measured on 2026-12-17 JST at commit `8ebbc67a0c9c`. The Release build uses Apple Clang 21 on an Apple M5 Max with 18 logical CPUs and 128 GiB of RAM under macOS 27.2.1 arm64.
Inputs were spi_avip 04d4c3ad and uvm-core 78c06547 (2020.3.1). All runs used seed 0 and the options in `bench/uvm/spi_avip.json`. The manifest specifies the expected UVM diagnostics, including one UVM_ERROR for SpiBaseTest.

## Times against the W5 reference

The W1 timing tool ran each condition once for warm-up and five times for measurement, reversing the condition order on alternate rounds. Medians below are in seconds. Ratios use build B in docs/measurements/2026-12-12/p7-w5-implemented/results.json.

| Test | Source | Reference | Ratio | Saved SIR | Reference | Ratio |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| SpiBaseTest | 0.6203 | 0.8633 | 0.719× | 0.2994 | 0.4355 | 0.687× |
| SpiSimpleFd8BitsTest | 0.6302 | 0.8705 | 0.724× | 0.3162 | 0.4620 | 0.684× |
| SpiSimpleFd16BitsTest | 0.6360 | 0.8841 | 0.719× | 0.3169 | 0.4585 | 0.691× |
| SpiSimpleFd32BitsTest | 0.6396 | 0.9328 | 0.686× | 0.3238 | 0.4752 | 0.681× |
| SpiSimpleFd64BitsTest | 0.6518 | 0.9277 | 0.703× | 0.3322 | 0.4809 | 0.691× |

Saving 69,092,433 bytes took a median of 0.5689 s. The maximum one-minute load across the timed samples was 7.24 against a limit of 9.0. The earlier run at 2b9be11277c4 reached 15.76 and is kept separately as exploratory.

## Coverage cost

A separate local script used the W1 commands, timer and outcome checks. Each of 60 conditions had one warm-up and five timed runs, with the order reversed each round. Code instrumentation used all scopes. The saved design and the simulation used the same selection. The highest one-minute load during timed simulations was 5.03.

All 300 timed runs matched the source output with coverage off. Coverage files were byte-identical across the two paths for each test and mode. Resolving source indices through the corresponding SIR file table and excluding the design digest and code data left identical functional coverage records across instrumentation modes.

Each ratio is the median of the five per-test time ratios to the off setting in this series. Peak RSS and file sizes are the largest of the ten condition medians per mode. Code rows marked unmeasured are counted separately.

| Mode | Source | Saved SIR | Functional rows | Code points | Unmeasured rows | Peak RSS (MiB) | File (bytes) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Off | 1.000× | 1.000× | 0 | 0 | 0 | 327.0 | 0 |
| Functional | 1.364× | 1.727× | 336 | 0 | 0 | 465.3 | 62,345 |
| Functional + line | 1.376× | 1.755× | 336 | 308 | 7,156 | 466.8 | 774,698 |
| Functional + branch | 1.371× | 1.731× | 336 | 110 | 3,326 | 466.2 | 410,924 |
| Functional + toggle | 1.377× | 1.752× | 336 | 556 | 3,827 | 465.8 | 511,404 |
| Functional + line,branch,toggle | 1.395× | 1.787× | 336 | 974 | 14,309 | 448.5 | 1,571,519 |

[Samples and commands](results.json) · [Exploratory series](exploratory.json) · [Coverage samples](coverage.json) · [Functional coverage checks](verified.json)

To reproduce the first series, use [the workload manifest](../../../../bench/uvm/spi_avip.json) and the [W1 tool](../../../../tools/uvm_workload_timing.py) with `--runs 5`. The reference is [build B from December 12](../../2026-12-12/p7-w5-implemented/results.json). These are separate series on different dates. The ratios check the P7 threshold and do not isolate the effect of any single change.

For the coverage series, repeat the source and saved-SIR runs for each row above. Add `--coverage=<file>` for every enabled mode. For code measurements add the corresponding `--code-coverage=<kinds>` to compilation, saving and replay. Omit `--coverage-scope` to include the full hierarchy. The six saves and 60 warm-ups are separate from the 300 timed simulations.
