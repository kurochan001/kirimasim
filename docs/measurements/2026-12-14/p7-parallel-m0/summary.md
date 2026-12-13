# P7 parallel study M0, 2026-12-14

[日本語](summary.ja.md) · The English text governs. [results.json](results.json) contains the measurements.

**Proposal for review.** Use the two-state CVA6 synthesis view for the first scaling study. Start work on the M1 scheduler contract when the estimated share of serial kernel work on this workload is below 50%. At 50%, even perfect division of everything else gives at most 1.60× on four threads. CVA6 measured 37.54% and Ibex 61.04%. Start with two and four threads if approved. This proposal sets no P7 pass ratio. The runs used one simulator thread. No parallel speedup was measured.

## What limits a possible gain

The figures below count samples under `Scheduler::run`. Self means samples in Scheduler functions themselves. Kernel also assigns helpers to the nearest Scheduler frame unless a VM or generated model frame intervenes. It estimates the share used for the proposal. P is a deliberately generous estimate of work that might be divided. It takes all samples under island evaluation except the samples assigned to Kernel, including work that would have to remain ordered. Times are nanoseconds per simulated time slot, rounded. Work is the slot time multiplied by P. Sync is a scenario charging one measured four-thread barrier per candidate group. It excludes task dispatch and ordered commit.

| Input | Samples | Self | Kernel | P | Slot | Work | Sync |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex | 7,702 | 52.64% | 61.04% | 23.32% | 11,023 | 2,570 | 6,352 |
| CVA6 | 23,007 | 25.14% | 37.54% | 54.61% | 108,405 | 59,195 | 10,965 |
| 25 | 13,761 | 41.72% | 47.43% | 16.59% | 993 | 165 | 22 |
| SPI | 3,029 | 5.30% | 6.24% | 0.03% | 232,806 | 77 | 198 |

For 2 / 4 / 8 participants, one C++20 `std::barrier` took **196 / 296 / 5,156 ns**. We alternated ascending and descending thread counts across five blocks. After starting the threads we warmed up for 2,000 rounds and timed 12,000 consecutive waits. The calling thread participates. Eight-thread block means ranged from 1,974 to 7,528 ns. The Mac has 6 and 12 cores at its two performance levels, 18 physical and 18 logical CPUs. No thread was pinned.

For a divisible fraction p and n threads the ideal factor is `1 / (1 − p + p/n)`. These are conditional ceilings for 2 / 4 / 8 threads, before synchronization. The two columns make different assumptions about which work can move to workers. P includes work whose independence has yet to be established.

| Input | Everything outside Kernel | Only P |
| --- | ---: | ---: |
| Ibex | 1.242 / 1.413 / 1.517 | 1.132 / 1.212 / 1.256 |
| CVA6 | 1.454 / 1.881 / 2.205 | 1.376 / 1.694 / 1.915 |
| 25 | 1.357 / 1.651 / 1.852 | 1.090 / 1.142 / 1.170 |
| SPI | 1.882 / 3.369 / 5.567 | 1.000 / 1.000 / 1.000 |

## How much work occurs together

Within one call of `evaluateIsland`, scan the actual evaluation order. Group consecutive generated members at the same dependency level. Start a new group at a read/write or write/write conflict against any prior member of that group. Compare whole slots, including trigger reads and NBA destinations. Omit views, feedback components and members without known writes. Do not count a singleton. Check the recorded order against the process-to-island report, dependency levels, tier calls and counters. The fused chain in `comb_chain` contributes its evaluations to the total only. These groups are candidates for the binding proof. Runtime observers, side effects and commit order still require review. Evaluation counts do not weight the time taken by different bodies.

| Input | Slots | Island evaluations | In groups | Share | Groups | Groups per slot |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex | 866,398 | 130,473,903 | 65,070,940 | 49.87% | 18,600,095 | 21.468 |
| CVA6 | 2,103,612 | 820,266,328 | 290,458,093 | 35.41% | 77,964,839 | 37.062 |
| 25 | 16,229 | 176,507 | 6,048 | 3.43% | 1,203 | 0.074 |
| SPI | 2,659 | 10,003 | 5,343 | 53.41% | 1,781 | 0.670 |

Only `bus_fabric` in the fixed 25 had groups under this screen. SPI has many candidates as a fraction of island visits, but very little of the run is spent in islands. Only one SPI sample fell in P. This is too little evidence to estimate a small speedup reliably.

## P15 M2 and execution order

On the [December 13 build](../../../../docs/BENCHMARKS.md#p15-coremark-2026-12-13) the two-state Ibex count after subtracting one cycle was 485,291 host instructions per cycle. It missed the [R2 tracking range](../../../../docs/notes/p4-onward-review-2026-11-29.md#ladder) of 90,000 to 175,000. Neither CPU bound the current M2 entry. Count time slots with an actual flip-flop evaluation separately because the normal report omits edge counters without a binding.

On Ibex the gate `@35` ran after an NBA was issued by a clocked batch and before the ordinary slot NBAs drained in all 433,198 such slots. In 433,194 of them another clocked batch ran after the gate. Between three and nine slot NBAs were already pending at the start of the first batch. On CVA6 all 1,051,805 such slots had 118 flip-flops in one batch with one to eleven slot NBAs already pending. Both designs exceed the closed-copy limit and have multi-trigger processes. Raising the count limit alone would leave ordering and domain closure unproved.

## How we measured

- Apple M5 Max, 128 GiB, macOS 27.2.1 arm64, Apple Clang 21. The simulator source is unchanged from `1dfb0c6b` to `e346357c` and `a25b90ef`. The [earlier measurements](../../../../docs/measurements/2026-12-13/p15-m1-feedback/results.json) give the CPU inputs and five warm timings. Use the difference of the full and one-cycle medians divided by the difference in slot counts. Sample separate full CoreMark runs of `e346357c` at 1 ms on Ibex and 8 ms on CVA6. Check stdout, CRCs and final cycles. No time from a sampled run enters the table.
- Use saved SIR, native tier and warm caches. For the fixed 25 use four states and `+n=200`. For the [five SPI tests](../../../../bench/uvm/spi_avip.json) use four states and seed 0. In a local diagnostic copy at `a25b90ef` time only `Scheduler::run`. Use five warm blocks in alternating order. A daily case uses the median of eleven fresh Contexts per block and SPI uses one. Sum the per-case medians, divide by total slots and weight sample fractions by the per-case medians. Separately use macOS `sample` at 1 ms on repetitions with fresh Contexts. Compare stdout, end reason and slot count. Keep the 2,000-cycle CPU checks separate.
- Record batch membership and the clock order in separate diagnostic runs. Check all 35 census records and the full CPU outputs. The one-minute load at the boundaries of the new series ranged from 2.35 to 3.25, below 9. Local CI had finished. These are diagnostic measurements for [the parallel plan](../../../../docs/notes/p6-parallel-execution-plan.md), with no second host or measurement of ordered commit cost.
