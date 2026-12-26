# P15 exit

[日本語](p15-exit.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**P15 is complete. The maintainer judged it so on December 26, 2026.** The milestones M1 to M3 reach their exit criteria on Ibex, and M4 ends with a recorded reason, which its criterion allows. This record measures `7d8862047` of that day against 0.7.3. The gains are in 0.7.4. The [plan](p15-fewer-events-plan.md) gives the scope, and [How kirimasim became faster](../SPEEDUPS.md) describes each step in plain words.

## Results at a glance

| Design, native execution | 0.7.3 | Now | Change |
| --- | ---: | ---: | ---: |
| Ibex with CoreMark, 4 states, host instructions per cycle | 318,690 | 82,411 | −74.1% |
| Ibex with CoreMark, 2 states | 313,754 | 76,887 | −75.5% |
| CVA6, 4 states | 3,592,805 | 739,559 | −79.4% |
| CVA6, 2 states | 3,805,670 | 757,262 | −80.1% |
| 28 daily circuits, 4 states, geometric mean | | | −56.5% |

Both versions are builds without a profile, so the gain of the [profile in the macOS archive](release-pgo-proposal.md) is not part of these numbers. Output and exit codes are equal in every pair of runs.

[![Ibex took 484,310 host instructions per cycle on 13 December, 313,655 with 0.7.3 and 76,907 now. That is below the rungs R1, R2 and R3 and above R4 at 13,000.](../diagrams/p15-ladder-2026-12-26.svg)](../diagrams/p15-ladder-2026-12-26.svg)

One run of CoreMark on Ibex takes 1.54 s instead of 5.00 s in four-state mode, and 1.42 s instead of 4.93 s in two-state mode. These are [medians of seven runs](../BENCHMARKS.md#ibex-0-7-4) with ThinLTO and a profile, as in the released archives. The instruction counts here come from builds without a profile.

## Milestones

| Milestone | Exit criterion | Result |
| --- | --- | --- |
| M0 | Published counts and the proposals for M1 and M2 | Done on December 12 ([measurements](p15-m0-measurements.md)) |
| M1, wider regions | R1 on Ibex, at most 365,000 instructions per cycle, and 1.40% of Verilator's speed | **Met in 0.7.3**: 313,754, and [2.07%](../BENCHMARKS.md#ibex-2026-12-26). Now 76,887, and [7.3%](../BENCHMARKS.md#ibex-0-7-4) |
| M2, one entry per clock edge | R2 on Ibex, at most 175,000 | **Met**: 90,257 after the [step for flip-flops](clocked-level-functions-proposal.md) |
| M3, compact bodies | R3 on Ibex, at most 90,000 | **Met**: 76,887 in two-state and 82,411 in four-state mode |
| M4, whole active ranges | R4 on Ibex, at most 13,000, or a recorded reason why the rest lies outside the event path | Not built. The [reason](#why-r4) is below |

M1 and M2 also ask for shares of the work, counted over 2,000 cycles of Ibex and 1,000 cycles of CVA6:

| | Ibex, 0.7.3 | Ibex, now | CVA6, 0.7.3 | CVA6, now |
| --- | ---: | ---: | ---: | ---: |
| Processes in static islands | 910 | 910 | 11,844 | 11,844 |
| Of these, evaluated in a function shared by many | 348 | 514 | 2,337 | 4,774 |
| Evaluations of island processes in the VM | 0 | 0 | 65,525 | 103 |

The [single generated entry for a closed clock domain](../spec/SCHEDULER_SPEC.md#one-generated-entry-for-a-closed-clock-domain-p15-m2), the first form of M2, still takes neither processor. Level functions reach the rung in another way: one call evaluates up to 64 flip-flops, and the kernel finds the edge once for all of them.

## Steps

Each row was measured on top of the ones above it. The [plan](p15-fewer-events-plan.md#implementation) has the values of every step for both state modes.

| Step | Ibex | CVA6 | 28 circuits |
| --- | ---: | ---: | ---: |
| [Feedback loops, arrays and calls in level functions](loop-level-functions-proposal.md) | −21.6% | −4.2% | |
| [Flip-flops in level functions](clocked-level-functions-proposal.md) | −61.2% | −3.3% | |
| [Clocks that others wait for too](shared-clock-passes-proposal.md) | −0.3% | −0.1% | |
| [Local variables, loops, wide values](native-body-locals-proposal.md) | 0.0% | −38.9% | |
| [`unique`, `priority` and `casez`](native-violations-proposal.md) | +0.1% | −39.3% | |
| [Parts of local variables](native-body-locals-proposal.md#parts-of-locals) | 0.0% | −6.6% | |
| [Wide signals and arrays](wide-slot-marks-proposal.md) | −3.5% | −27.2% | |
| [Functions, wide arithmetic](native-functions-proposal.md) | −0.3% | −11.3% | |
| [Loops of the test bench](shared-bodies-proposal.md) | 0.0% | 0.0% | −35.3% |
| [Bit counts, wide division](native-functions-proposal.md#division-and-bit-counts) | 0.0% | 0.0% | −14.2% |
| [Marks for later batches](later-batch-marks-proposal.md) | −11.4% | −0.4% | −0.1% |

The column of the 28 circuits is empty where only the total was kept.

## Beyond the two processors

Work that is tuned on two processors can make other designs slower. These runs look for that.

**The 28 daily circuits**, host instructions of a whole run in four-state native execution, against 0.7.3:

| Circuit | Change | Circuit | Change |
| --- | ---: | --- | ---: |
| `event_fanout` | −89.4% | `fourstate_mix` | −59.1% |
| `wide_arith` | −85.8% | `bus_fabric` | −47.5% |
| `casez_struct` | −84.4% | `hierarchy_fanout` | −27.6% |
| `fourstate_arith` | −83.2% | `fifo_stream` | −12.2% |
| `word_boundary` | −82.5% | `fork_join` | −4.3% |
| `large_hierarchy` | −81.6% | `gate_udp` | −1.1% |
| `wide_divide` | −80.2% | `comb_chain` | −0.8% |
| `packed_slice` | −78.1% | `clock_domains` | −0.6% |
| `stream_pipeline` | −72.3% | `proc_wait` | −0.5% |
| `nba_shift` | −71.5% | `dyn_queue` | 0.0% |
| `large_memory` | −70.6% | `string_fmt` | 0.0% |
| `memory_scatter` | −65.8% | `uart_loopback` | 0.0% |
| `resolved_bus` | −64.8% | `func_call` | +0.1% |
| `nba_burst` | −60.9% | `mem_rw` | +0.4% |

**Other designs**, measured with the same method:

| Design | Change |
| --- | ---: |
| Multiplier of 5,888 cells with path delays | −93.5% |
| Systolic array for matrix products, one element per cycle | −80.7% |
| Systolic array, 16 elements per cycle | −64.0% |
| XuanTie E902 processor, `hello` of RTLMeter | −29.2% |
| Bus that writes an FST waveform | −24.8% |
| XuanTie E906 processor, `hello` | −22.6% |
| `force` and `release` | −22.2% |
| The same with VCD | −21.4% |
| Nets with delays | −4.3% |
| Module paths | −1.7% |
| Multiplier of 5,888 gates between registers | −0.9% |
| Filter on `real` values | −0.3% |
| Dynamic arrays that change their size | 0.0% |
| Class objects | +0.1% |
| Bus through interfaces with modports | +0.7% |
| File output | +0.7% |

A UVM test bench for SPI took the same time within the spread, and 11 MiB less memory. It ran on the build before the last step. Most of its time goes into classes and constraints, which P15 does not touch.

## Cost

- **The first run compiles longer.** More of the design becomes C++. The compiler takes 6.6 s of CPU time instead of 5.2 s for Ibex, and 85 s instead of 52 s for CVA6. Later runs take the compiled code from the cache.
- **Some circuits take slightly more instructions.** Of the small circuits `mem_rw` takes 0.4% more. File output and the bus through interfaces take 0.7% more.
- **A visible change.** A process of an island whose inputs change and change back within one time slot no longer runs twice, so it can report a violated `unique` once where it reported it twice. The standard allows both ([A8](../spec/UNSPECIFIED_BEHAVIOR.md)).
- **What turns the faster paths off.** A `force` anywhere in the design, VPI, coverage and the race explorer send all processes to the ordinary path. A monitor or a waveform does so only for the signals it watches.

## Trials of ideas from other simulators

The plan approved [five trials](p15-fewer-events-plan.md#speed-trials), each to begin with a count.

| Trial | State | What was found |
| --- | --- | --- |
| S1, profile-guided builds | **In use** since 0.7.3, for the macOS archive | 14% less time on Ibex. The gain on Linux is not measured yet |
| S2, two-state evaluation in four-state mode | Ended by its count | `--state=2` bounds the gain: 1.3% fewer instructions on Ibex with 0.7.3. Today the bound is 6.7% |
| S3, skipping flip-flops whose inputs did not change | Counted, not built | 74% of the nonblocking assignments on Ibex and 91% on CVA6 store the value that is already there. All work on them is only 6.5% and 6.9% of the time, and the test for a change would cost a part of it |
| S4, one body for equal instances | Counted, **worth a trial** | Bodies that repeat with other signals hold 17% of the SIR instructions of Ibex and 53% of those of CVA6. In the systolic arrays it is 21%, and over 99% when constants and bit positions may differ too |
| S5, larger groups | Counted, not built | A call evaluates 4.2 processes on Ibex and 3.3 on CVA6. Choosing and entering functions takes about 11% of the time on Ibex, which bounds the gain |

S4 could also shorten the first compilation, and CVA6 has a reason to gain from smaller code: the host finishes 2.5 instructions per clock on it, and 3.4 on Ibex.

<a id="why-r4"></a>

## Why R4 is out of reach for M4

A profile of Ibex, by time:

| Part | 4 states | 2 states |
| --- | ---: | ---: |
| Generated code | 47.2% | 40.8% |
| Storing results and marking who reads them | 7.9% | 8.0% |
| Kernel: queue, clock edges, assignments, test bench | 36.2% | 41.8% |
| VM: the test bench and the memory model | 8.7% | 9.1% |

M4 removes event work: tests per process, marks and queue entries. If the kernel and the VM cost nothing at all, the generated code and its stores would still take about half of today's instructions. That is 37,000 to 45,000 per cycle, about three times what R4 allows. So the way to R4 leads through the generated code itself: fewer loads and stores of signals that nobody watches (F6 and C3), and one word per value in two-state mode (F5).

## What stays open

| Item | What it could give |
| --- | --- |
| F6, results kept in local variables between processes; C3, one place for equal signals | The way below 40,000 instructions per cycle on Ibex. Both need a rule for signals that are observed later |
| F5, storage without the X/Z word for `--state=2` | Two-state runs only |
| S4, one body for equal instances | Smaller code for CVA6 and arrays, shorter first compilation |
| Wide stores of CVA6 | A service of the kernel compares and stores values wider than 64 bits, 350 times in a cycle, and marks the readers. It takes 12% of the time. Copying whole words in it saved only 0.2% of the instructions |
| Several batches of one island in the queue | Netlists between registers |
| M4 and S5, ranges without a test per process | At most the 11% above, and it needs the decision on [logical counters](p15-fewer-events-plan.md#approvals-this-plan-needs) |
| [Matrix products](p15-fewer-events-plan.md#gemm) in tiles, with SIMD | Arrays of equal elements. Not started |
| Processes that stay outside: clocks that are bits of a wide signal, recursive functions, functions that read signals, wide powers | Single processes on CVA6 and in test benches |

## Checks

- Every step kept output, order of events, waveforms, exit codes and logical counters equal among the VM, native execution, `--tier-check` and runs without islands, in both state modes.
- Each step has a matrix of its mechanism, random designs and mutants. The list of mutants grew to 3,828, and those of the steps are caught.
- At the end all 29,050 tests of the dev configuration and all 29,051 of the release configuration pass on macOS. CI runs them on Linux too, and with the sanitizers.

## Decision

The maintainer closed P15 on December 26, 2026, on the recommendation of this record: M1 to M3 have their rungs, and the reason above answers M4. The open items change storage and the generated code rather than event work, so they need a plan of their own. S4 is a good first one, as it changes nothing that can be observed.

[Values](../measurements/2026-12-26/p15-exit.json)
