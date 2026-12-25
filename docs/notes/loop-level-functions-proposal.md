# Feedback loops, arrays, wide values and calls in level functions — proposal and result

[日本語](loop-level-functions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Base `c65e4384d`. Status: **approved on 2026-12-26**. The maintainer asked for this step of P15 on that day, after the counts of section 1, and the questions at the end have their recommended answers under the maintainer's standing approval. It extends [level functions](level-functions-proposal.md) and belongs to M1 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** a level function held only acyclic processes with values of at most 64 bits, without array elements and calls. On Ibex 348 of the 910 processes of its islands ran in the functions. The rest came from the queue one by one.
- **Now:** the functions also take processes of feedback loops, array elements, parts at a run-time position, values above 64 bits and calls of functions. On Ibex they hold 436 processes.
- **Gain:** Ibex CoreMark takes 21.6% fewer host instructions in four-state mode and 22.4% fewer in two-state mode. Output, order and every logical counter are the same.
- **CVA6:** the functions hold 4,364 of 11,801 processes instead of 2,337. The run takes 4.1% fewer instructions in four-state mode and 3.8% fewer in two-state mode. Its clocked processes, and much work that arrives while other work is queued, stay on the ordinary path.
- **Cost:** the first build of the generated code takes more work, 19% for Ibex and 32% for CVA6. Small designs without loops or arrays take 0 to 1.2% more instructions; over 28 circuits the geometric mean fell by 2.2%.

## 1. Which processes were still outside

Evaluations of island processes per simulated cycle, in four-state mode, by what kept the process outside. A process that qualifies can still run alone, so the first row is more than what the functions run.

| Process | Ibex before | Ibex now | CVA6 before | CVA6 now |
| --- | ---: | ---: | ---: | ---: |
| In a level function | 137.5 | 189.0 | 164.2 | 574.4 |
| Clocked | 75.9 | 75.9 | 121.1 | 121.1 |
| In a feedback loop | 42.6 | 3.3 | 334.3 | 26.4 |
| Value above 64 bits | 8.6 | 0.0 | 125.0 | 28.0 |
| Array element | 3.6 | 0.0 | 4.7 | 0.2 |
| Procedure with local variables or calls | 0.0 | 0.0 | 14.0 | 13.2 |
| Other | 1.1 | 1.1 | 13.9 | 13.9 |

The first 2,000 cycles of CoreMark on Ibex and the first 1,000 on CVA6. A process with several reasons counts in the first row that fits, from the top.

## 2. The rounds of a feedback loop

The ordinary path repeats a loop in rounds. A round takes the woken processes in process order. A store wakes a later process for the same round and an earlier one for the next. The function keeps exactly this: it goes once through its processes and runs those whose bit is set at that moment. A bit that a later store sets for an earlier process stays for the next call.

[![Three processes form a loop. In round one B and C run in one call, and C marks A. In round two A runs, x stays 0, and the loop has settled.](../diagrams/level-function-loop.svg)](../diagrams/level-function-loop.svg)

These rules keep the order where the functions and the kernel meet:

| Situation | Rule |
| --- | --- |
| A process stores in a signal that it also reads | It keeps its bit until it has run, so its own store does not wake it. The ordinary path does the same, as the process does not wait while it runs |
| A process outside the functions is due in the middle of a round | The call ends before the processes that follow it, also when a store of the same call has just woken it |
| A loop takes over in a later round, after other work was queued in between | Processes that wait for a later round stay in the queue and run at their place there |
| The loop nears `--max-scc-iter` | The last two rounds take the ordinary path, which writes the report |

Two or more loops can share a level. The functions of a loop's processes come after those of the other processes of the level.

## 3. The report of a loop that does not settle

`kirima-comb-not-converged` names the signals that changed in the last two rounds. The kernel used to note every change of every round for it, and began again when a round was taken up in another batch. It now notes only the changes of the last two rounds that `--max-scc-iter` allows. The names no longer depend on how the rounds were divided, and a loop that settles pays nothing for the report.

## 4. What qualifies

[CODEGEN_SPEC](../spec/CODEGEN_SPEC.md#level-functions-in-a-static-island-p15-m1) has the rules, and [RUNTIME_ABI](../spec/RUNTIME_ABI.md) version 2 of service 24. A module built by an earlier release runs without the functions.

- **Direct stores** stay limited to signals of one element and at most 64 bits. Array elements and wider signals are read directly and written through the kernel.
- **A continuous assignment that reads its own output** stays outside. It has no moment at which it does not wait, so its own store wakes it.
- **Signals of more than 4,096 words** stay outside, because `--tier-check` copies what a process reads.
- **Nets:** the condition that no other process writes the same bits is gone. Every store in a level function is an ordinary store of verified SIR, whose meaning does not depend on other writers.

## 5. Checks

- **Random designs:** 1.8 million random designs with loops ran with and without the functions. Values, order of evaluation and counters were equal.
- **Matrix:** eight more bodies (array element, run-time part, wide value, two calls, three loops) × place × reader × state mode, each on the VM, natively and with `--tier-check`.
- **Mutants:** 21 known mistakes, one for each rule above, are each caught by a test.
- **Ibex and CVA6:** output and logical counters equal the base's.

## 6. Measurements

Host instructions per simulated cycle, native tier:

| Design | State mode | `c65e4384d` | Now | Change |
| --- | --- | ---: | ---: | ---: |
| Ibex CoreMark | 4 | 318,867 | 249,941 | −21.6% |
| Ibex CoreMark | 2 | 313,927 | 243,533 | −22.4% |
| CVA6 | 4 | 3,596,684 | 3,450,877 | −4.1% |
| CVA6 | 2 | 3,803,472 | 3,658,173 | −3.8% |

Ibex is the whole run of 433,198 cycles. CVA6 is the difference between runs of 3,000 and 1,000 cycles.

Host instructions of the 28 daily circuits, native:

| Circuit | Change |
| --- | ---: |
| `bus_fabric` | −30.9% |
| `large_hierarchy` | −27.4% |
| `fifo_stream` | +1.2% |
| `uart_loopback` | +0.7% |
| The other 24 | 0.0% to +0.5% |
| Geometric mean of all 28 | −2.2% |
| Geometric mean of the fixed 25 | −1.2% |

A function now also returns which of its processes ran, and the kernel prepares a few more fields for each batch. Small designs pay for this and gain nothing. Over fifteen alternated runs of `fifo_stream`, `uart_loopback` and `nba_burst`, the median of the processor cycles changed by −0.8% to +0.9%.

Build cost of the generated code, four-state, as instructions of the compiler:

| Design | Before | Now | Change | Library before (bytes) | Library now (bytes) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 38.5 billion | 45.9 billion | +19% | 934,648 | 1,041,176 |
| CVA6 | 387.7 billion | 510.4 billion | +32% | 10,340,136 | 12,343,832 |

The whole CoreMark run on Ibex also takes less time. Medians of five alternated runs, two at a time, with a one-minute load of 25 from other work on the host; the times are therefore longer than on a quiet host, and only the change counts:

| State mode | Before (s) | Now (s) | Elapsed time | Processor cycles |
| --- | ---: | ---: | ---: | ---: |
| 4 | 10.50 | 7.45 | −29.0% | −29.1% |
| 2 | 10.19 | 7.18 | −29.5% | −30.3% |

## 7. Expected values that changed

`cli/level_functions_ordinary` listed an array element, a wide value and a loop between processes as cases that stay on the ordinary path. They now expect the functions. A design whose loaded SIR has two processes that store in one net does so too. No printed value or order changed. `cli/scalar_locals` counts how often the generated text reads parts of wide signals. It now counts in the ordinary bodies only, as the level functions repeat these reads.

## 8. The count for trial S2

Trial S2 of the [P15 plan](p15-fewer-events-plan.md#trials-of-ideas-from-the-public-documents-of-other-simulators-approved-2026-12-19) would run a two-state version of a body while its inputs hold no X or Z. `--state=2` is an upper bound for the gain: it never tests an input. On Ibex, 0.7.3 took 1.3% fewer instructions and 2.6% less time with it than in four-state mode. The trial is not continued now. CVA6 was not counted.

## Next

Flip-flops make most of the calls that are left on Ibex. Taking them into functions changes how nonblocking assignments are issued, so it gets its own proposal.

## Questions

1. **Feedback loops in the functions, with the rounds of the ordinary path.** *Recommended:* yes.
2. **Array elements, wide values and calls.** *Recommended:* include them, with stores through the kernel.
3. **The report of a loop that does not settle names only changes of the last two rounds that the limit allows.** *Recommended:* yes. It is what A6 of [UNSPECIFIED_BEHAVIOR](../spec/UNSPECIFIED_BEHAVIOR.md) says, and it makes the report independent of the path.
4. **The condition on other writers of a net.** *Recommended:* remove it, as it changes no result.
