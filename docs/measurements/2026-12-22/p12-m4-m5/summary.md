# P12 M4 and M5 coverage costs on CoreMark

[日本語](summary.ja.md) · [All counts, timings and peak memory](results.json)

At `482ff4cefcdf`, expression coverage increased the median time by 1.7–2.4% on Ibex and 5.6–6.5% on the CVA6 synthesis view. The FSM ratios stayed within 0.5% of 1. These are observations on this host. Small differences can be noise. No performance threshold has been set.

## Output checks

All 24 complete runs finished one iteration with firmware exit 0 and CRCs `e9f5 e714 1fd7 8e3a e714`. Ibex took 433,198 cycles and CVA6 took 1,051,805 in both state modes. Standard output matched the [M2 reference](../../2026-12-13/p12-m2/results.json) for the full runs and the 8,192-cycle prefix. We verified the [RTL and adapter hashes](../../2026-11-27/p4-coremark-profile.json) and the M2 firmware hash before generating SIR. Every warm-up and timed run reproduced the coverage file of its own prefix control byte for byte.

## Time for the first 8,192 cycles

Apple M5 Max, 18 logical CPUs, 128 GiB, macOS 27.3 arm64. The [protocol](../../../spec/PERFORMANCE.md#53-what-is-recorded) uses saved SIR, native execution, seed 1 and a warm cache. Each run writes functional coverage. Off disables code coverage. E adds expression, F adds FSM and LB enables line and branch. Values are median seconds from launch through output and exit. Each row uses one warm-up per condition followed by five rounds, reversing the column order each round. Only the separate count runs enable statistics and tier and fusion reports. Peak RSS uses `wait4` for each process.

The first complete timing series exceeded the one-minute load limit of 9 (peak 10.553). We discarded the series and repeated all 144 invocations after the load fell. The retained series ranged from 6.072 to 7.659 at the boundaries. The results file includes flags, input hashes, samples and medians. Ratios use unrounded medians.

| CPU / states | Off | E | F | LB | LB+E | LB+F |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex / 2 | 0.2474 | 0.2516 | 0.2475 | 0.2909 | 0.2961 | 0.2914 |
| Ibex / 4 | 0.2608 | 0.2669 | 0.2616 | 0.3078 | 0.3143 | 0.3063 |
| CVA6 / 2 | 2.2257 | 2.3588 | 2.2278 | 2.5838 | 2.7517 | 2.5814 |
| CVA6 / 4 | 2.2191 | 2.3582 | 2.2222 | 2.5739 | 2.7180 | 2.5801 |

| CPU / states | E / Off | (LB+E) / LB | F / Off | (LB+F) / LB |
| --- | ---: | ---: | ---: | ---: |
| Ibex / 2 | 1.017× | 1.018× | 1.001× | 1.002× |
| Ibex / 4 | 1.024× | 1.021× | 1.003× | 0.995× |
| CVA6 / 2 | 1.060× | 1.065× | 1.001× | 0.999× |
| CVA6 / 4 | 1.063× | 1.056× | 1.001× | 1.002× |

## Counts from separate runs

Adding E or F preserved native calls, VM entries, fused member evaluations and fallback counts in every comparison. The first five numeric columns refer to the prefix. VM entries depend on LB. The final two columns cover the full run.

| CPU / states | Native calls | VM without LB | VM with LB | Evaluations | Changes | Full evaluations | Full changes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex / 2 | 2,861,543 | 8,199 | 8,230 | 162,343 | 4,535 | 8,468,361 | 269,448 |
| Ibex / 4 | 2,876,997 | 8,199 | 8,230 | 163,096 | 4,535 | 8,461,652 | 269,448 |
| CVA6 / 2 | 5,483,272 | 623,760 | 623,832 | 1,132,543 | 7,191 | 156,024,013 | 1,027,129 |
| CVA6 / 4 | 5,499,032 | 623,816 | 623,888 | 1,133,475 | 7,191 | 156,072,268 | 1,027,129 |

Ibex had 40 expressions (508 points) and 5 recognized FSM registers (28 named states, 58 explicit arcs). CVA6 had 386 expressions (6,273 points) and 14 registers (76 named states, 182 explicit arcs). The JSON includes output bytes, other and unknown bins and omitted rows by reason in the point totals and breakdowns.

Sum the hits of all arms at expression node 0 to count evaluations. Count FSM state hits after the first sample of each register. This matched the total arc hits. The prefix completed 16,385 time slots. The final slot ends at `$finish` before the FSM sample.
