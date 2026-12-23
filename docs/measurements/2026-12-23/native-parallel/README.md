# CPU instructions and parallel work in kirimasim native

[日本語](README.ja.md) · [Measurements](measurements.json) · [Interactive report in Japanese](report.ja.html) (save the file and open it locally)

**Ibex took about twice as many host instructions per simulated cycle as Xezim in the December 12 comparison.** In a separate check on December 23, allowing eight simulation threads gave the workers no evaluations on Ibex and 801 of 14,933,569 on a short CVA6 run. These two observations explain different parts of performance.

## Where the factor of two comes from

The [December 12 runs](../../../BENCHMARKS.md#p7-ibex-2026-12-12) used four-state Ibex, one CoreMark iteration and an Apple M5 Max. All seven measured runs of each engine agreed on five CRCs, exit code 0 and 433,198 cycles. The models were built before timing. Xezim 0.11.7 dev ran without JIT.

| Engine and commit | Full median | Less one cycle | Host instructions per simulated cycle | Billion instructions per second |
| --- | ---: | ---: | ---: | ---: |
| kirimasim native, `2e638711` | 9.6961 s | 9.6119 s | 488,044 | 22.00 |
| Xezim, `d79a26a4` | 4.7916 s | 4.7636 s | 237,513 | 21.60 |

For each quantity, subtract the median one-cycle run from the full median in the [seven rounds](../../2026-12-12/ibex-coremark.json). Divide the instruction difference by 433,197 for the fourth column and by the time difference for the fifth. Before rounding, the instruction ratio of 2.055 divided by the throughput ratio of 1.018 gives the time ratio of **2.018**. The gap persists after accounting for startup. This comparison applies to these builds and this design. On the same date kirimasim native was faster on 19 of 24 fixed workloads with matching results.

The [Xezim README at the measured commit](https://github.com/aionhw/xezim/blob/d79a26a4fd0fb48aadbe785d97dae6566129713f/README.md#L113-L134) describes checking waiting processes on writes to the signals they watch and using two-state evaluation until X or Z requires four states. The contribution of each technique to the gap is not confirmed. Changing kirimasim from four to two states shortened its full run by only 1.7%.

## Where the workers ran on December 23

At [`1ec6d8bbd213`](https://github.com/kurochan001/kirimasim/commit/1ec6d8bbd213cb6705fddfbbf3c705ae28743218), `--sim-threads=8` permits up to eight threads including the simulation thread. A generated function may run on that thread even when it cannot run on a worker.

| CoreMark input | Cycles | Eligible island members | Member evaluations | Dispatches | Worker evaluations |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex, four states | 433,198 | 7 / 833 | 130,336,855 | 0 | 0 |
| Ibex, two states | 433,198 | 7 / 833 | 130,473,903 | 0 | 0 |
| CVA6 synthesis view, two states | 20,000 | 4,678 / 11,801 | 14,933,569 | 81 | 801 |

**Ibex.** The seven eligible continuous assignments were spread across five islands. The largest group had three members and the minimum was 16. The pool started no workers. In four states 581 members first failed the output check because their destination was a net. They accounted for 90,079,073 calls (69.11% of native calls inside islands). Another 82 had multiple basic blocks (26.63%). The seven candidates accounted for 1.76%. Call shares do not measure time.

**CVA6.** Of 24,288 searches for work, 23,517 found too few members together. The remaining 771 had estimated work of at most 403 SIR instructions, below the regular threshold of 512. The scheduler occasionally tries a small group and dispatched 81 such groups. Workers performed 0.0054% of the member evaluations. These counts cover the first 20,000 cycles. The [December 19 timings](../../2026-12-19/p7-exit/README.md) cover a different build and the full 1,051,805 cycles. The median was 211.813 s on one thread and 212.396 s on eight. Four independent runs using one thread each delivered 59.79 runs per hour versus 17.06 for one run at a time using four threads.

## How to check the counts

Use the saved SIR and firmware identified by SHA-256 in the data file. Run the release build with a warm cache and the options in that file, once with one thread and once with eight. The host was an Apple M5 Max with 18 cores, 128 GiB, macOS 27.3 arm64 and Apple Clang 21.0.0. Local CI overlapped this check, so the December 23 runs supply counts only.

- Record `--stats=json`. In the ordinary eight-thread run add `--report-tier` and `--report-fusion`. Compare stdout including the logical counters with the two diagnostic runs. They matched within each row. Check the Ibex CRCs and exit cycle, or the [CVA6 control](../../2026-12-17/p7-cva6-threads/results.json) ending at 4,025 reads and 532 writes.
- In a diagnostic build read `Scheduler::parallelActivity()` at the end of the run. Separately record the first failed condition per process in [prepareParallel](../../../../src/vm/vm.cpp#L1851-L1924) during initialization. Join process IDs to native calls in the tier report, excluding processes outside islands. On CVA6 the denominator for call shares is 13,643,594 native calls. The total evaluation count also includes VM work.
- In [IslandPool](../../../../src/kernel/island_pool.cpp#L83-L135) count members per plan at startup. Before [admission](../../../../src/kernel/island_pool.cpp#L291-L326) record group size, minimum and estimated work. Check that recording these decisions leaves stdout and the activity totals unchanged. The diagnostic counters and rejection reasons need instrumentation. The ordinary CLI reports logical events and tier counts.

## What to measure next

Measure the CPU cost of handling unchanged writes and rearming waits. The four-state Ibex run counted 222,992,632 writes with no change and 500,336,278 logical wait registrations. [Logical counts](../../../spec/PERFORMANCE.md) can include operations that have already been combined. Check whether single-driver nets can be evaluated together while preserving resolution, notification order and observable intermediate values. Compare copying, synchronization and ordered commit costs against work saved before changing any thresholds.
