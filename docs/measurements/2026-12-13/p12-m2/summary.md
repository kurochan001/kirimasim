# P12 M2 line and branch coverage

[日本語](summary.ja.md) · [Results and samples](results.json)

At `7576f3bf618e`, the island VM, native execution and `--tier-check` produced byte-identical coverage files in all 94 daily conditions and all four CoreMark conditions. Standard output matched on all four routes. **Turning islands off changed counts** in four daily conditions and all four CoreMark conditions. The follow-up below accounts for these differences.

## Checks

We ran [the fixed 25](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json) at N=1 and the manifest N, in four-state mode for all 25 designs and two-state mode for 22. We saved one instrumented SIR per design with `--dump-sir=1 --code-coverage=line,branch`. We ran each state and stimulus on the VM with islands off, the VM with islands on, `--tier=native` and `--tier-check`, using seed 1 and the same SIR. Each of the 376 outputs matched the manifest. The JSON records options, hashes, point counts and execution counters.

- Generated code ran in 52 of 94 daily conditions. The other 42 used the VM throughout. The native runs recorded 320,184,293 ordinary generated calls. The check runs recorded 368,184,309 calls including individual member checks.
- In the four `comb_chain` conditions the native and check runs each recorded 48,000,016 fused member evaluations and four fusion fallbacks in total. Only those four conditions differed with islands off.
- The one-iteration CoreMark image finished with firmware exit 0 and CRCs `e9f5 e714 1fd7 8e3a e714` on every route. The [input inventory](../../2026-11-27/p4-coremark-profile.json) matches all 37 Ibex and 165 CVA6 synthesis-view inputs and both adapters. Neither CPU used fusion or recorded a fusion fallback. The last column counts points with different counts between the two VM schedules.

| CPU | States | Cycles | Measured points | Native calls | Checked calls | Differing points |
|---|---:|---:|---:|---:|---:|---:|
| Ibex | 2 | 433,198 | 3,169 | 156,024,923 | 156,024,923 | 518 |
| Ibex | 4 | 433,198 | 3,169 | 155,786,552 | 155,786,552 | 469 |
| CVA6 | 2 | 1,051,805 | 14,232 | 36,251,061 | 36,251,061 | 2,785 |
| CVA6 | 4 | 1,051,805 | 14,232 | 36,254,381 | 36,254,381 | 2,935 |

[Island execution](../../../spec/CODEGEN_SPEC.md#island-execution-on-tier-1) groups wake-ups and evaluates members in level order. In `comb_chain` at N=1, the last four stages each ran three times without islands and twice with them, even with probes off. For the first 2,000 cycles, all 914 Ibex processes and all 11,849 CVA6 processes present before instrumentation retained their VM entry counts at each fixed island setting in both state modes. Instrumentation also added 31 and 72 static initialization processes respectively. Each ran once to count initial subscription to fixed event controls. The files preserve actual visits as required by [P12 M2](../../../spec/CODEGEN_SPEC.md#line-and-branch-coverage-p12-m2).

## Follow-up on 2026-12-13

The [comparison rule](../../../spec/TEST_SUITE.md#p12-m2-tier-comparisons) requires identical output and coverage files across tiers at each island setting. We added `--disable-pass=islands` to the native and tier-check commands for all 98 conditions, using the same binary, saved designs, stimuli and seed. **All 98 conditions passed at both settings** across 588 runs in total. The 196 additional runs used the VM throughout. Each process had the same entry count as on the VM with islands off.

Across settings, output and point identities matched in all 98 conditions. Counts differed in eight, with 6,729 differences summed over those conditions. Only CVA6 changed which points were reached. In both state modes five statements and four branch arms in `load_store_unit.sv` ran only with islands off. The [regression test](../../../../tests/cli/code_coverage.py) shows how two paths of different lengths can expose a transient branch during settlement.

For the eight conditions we mapped each affected point to its SIR sites, removed all `code.hit` instructions and coverage metadata, and retained the process layout. In 16 runs of a diagnostic build of the same VM, we counted block entries and sampled conditional operands at the corresponding instruction boundaries. An unknown conditional operand counts both arms. We summed all sites for each point, using the union of affected points per design. All 14,108 counts matched the recorded visits for their respective schedules, including zeros. Standard output and every process entry count also matched. No count difference remains unexplained. These checks add no timing samples.

The [schedule record](schedule-checks.json) uses `flat` for islands off. For each group, `pair_digest_sha256` hashes one ASCII line per additional run in `results.json` case order, native then tier check. Each line contains `stdout_sha256`, a space, `flat_sha256` and LF. Each diagnostic `counts_sha256` hashes the zero-based index in `code.points`, a space, the observed count and LF, in ascending index order.

## Effects on code generation

At `64047b27`, coverage probes obscured copies in functions and the initialization of loop counters. An ineligible member can keep its whole island on the VM. At `7576f3bf` the generator emits the probes in order while recognizing both constructs. Over 8,192 cycles in two-state mode, the number of generated calls with coverage rose from 1,467,431 to 2,861,543 on Ibex and from 182,219 to 247,786 on CVA6. Both state modes now have the same number of generated calls with and without code coverage on each CPU. Standard output and the coverage files matched the earlier build for each corresponding mode. The JSON preserves those earlier measurements under `before_eligibility_fix`.

## Time and memory on 2026-12-13

Apple M5 Max, 18 logical CPUs, 128 GiB, macOS-27.2.1-arm64-arm-64bit-Mach-O. Apple clang version 21.0.0 (clang-2100.4.1.1). The [measurement protocol](../../../spec/PERFORMANCE.md#53-what-is-recorded) uses a load limit of 9. The four series stayed within the load limit.

Both modes used `--tier=native`, a warm cache, saved SIR and `--coverage`. A recorded functional coverage alone. B also recorded line and branch coverage. Each sample covers the first 8,192 cycles from process launch through file output and exit. The complete runs above were used for correctness only. We warmed up each mode once, then alternated the order for five pairs. Times are medians in seconds. RSS is the median of peak resident memory in MiB. Load is the one-minute average at the start and end. These timings measure coverage cost on a prefix. They do not establish a P7 speed ratio.

| CPU | States | A (s) | B (s) | B/A | A RSS | B RSS | Load |
|---|---:|---:|---:|---:|---:|---:|---:|
| Ibex | 2 | 0.2429 | 0.2841 | 1.170× | 43.98 | 51.42 | 2.85 → 2.94 |
| Ibex | 4 | 0.2553 | 0.3017 | 1.182× | 44.97 | 51.73 | 2.94 → 3.11 |
| CVA6 | 2 | 2.9940 | 3.4393 | 1.149× | 224.30 | 249.33 | 3.02 → 2.58 |
| CVA6 | 4 | 2.7649 | 3.2316 | 1.169× | 243.44 | 250.50 | 2.38 → 2.64 |
