# Marks for a batch that waits — proposal and result

[日本語](later-batch-marks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Status: **approved on 2026-12-26**. The maintainer asked for more work on the speed of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It follows [level functions](level-functions-proposal.md) and [direct marks for wide signals and arrays](wide-slot-marks-proposal.md), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** a level function marked the processes it wakes as bits only while nothing else waited to run. Behind other work, and for every change that came from outside the running functions, the kernel woke each process by itself and put it into a sorted queue.
- **Now:** such changes set the same bits, for the batch in which the processes will run.
- **Gain:** Ibex takes 11.4% fewer host instructions per cycle in four-state mode and 11.0% fewer in two-state mode. Output, order and every logical counter are the same.
- **Cost:** none of the 28 daily circuits loses more than 0.5%. One of three larger designs outside that set takes 1.4% more.

## 1. Where the time went

A static island runs in batches. A batch takes the processes of the island that are awake, level by level. When another process waits to run, what the batch wakes belongs to a later batch, because the order of the reference path has to stay.

After the steps before this one, a profile of Ibex showed the kernel with 46% of the instructions, the generated code with 45% and the VM with 9%. Much of the kernel's part was waking processes one by one: when a flip-flop, the test bench or a member on the VM changed a signal, and when a function ran while other work waited.

```mermaid
flowchart LR
    change["A signal changes that only<br/>one island reads"] --> who{"Which batch will run<br/>its readers?"}
    who -->|"the present one"| now["Set their bits<br/>for this batch"]
    who -->|"a new one, or the last<br/>work in the queue (new)"| later["Set their bits<br/>for that batch"]
    who -->|"another one"| each["Wake each reader and<br/>sort it into a queue"]
```

## 2. The rule

The [rule for direct stores](../spec/CODEGEN_SPEC.md#level-functions-in-a-static-island-p15-m1) keeps the condition that only level functions of one island read the signal. Two things are new:

- **A store of a function while other work waits.** When a batch of the same island is the last work in the Active queue, and the only one of its island there, the store marks its readers for that batch. Before, the kernel had to do it.
- **A change from elsewhere.** The kernel sets the same marks when a process of the test bench, a member on the VM, an assignment or a function of another island writes the signal.

Three things keep the result equal to the reference path:

- **One waiting batch.** With two batches of one island in the queue, a process that is awake for the first must not wake for the second. The kernel then wakes one by one, as before.
- **Awake already.** A process that still has to run in the present batch does not wake again for what the batch stores before that. Its mark for the later batch is taken back when it runs.
- **Feedback loops.** The place of a member in a loop decides whether it runs in this round or the next one, so changes from elsewhere mark members of loops only for later batches.

An earlier version of the first rule was measured with the first level functions and not kept: it gained 0.8% on Ibex. The work that it saves is about the same today, but the rest has shrunk to a quarter, and the marks now cover changes from elsewhere too.

## 3. Small islands

The first version also marked for small islands. In `hierarchy_fanout`, 128 islands have three processes each, and the circuit took 7.8% more instructions: finding the batch cost more than waking one process. With marks only from eight processes in level functions on, it is back at its old value. An island below that number behaves as before.

## 4. Checks

- **Matrix:** 405 cells cross nine ways to write a signal with five kinds of signals, three kinds of readers and three kinds of observers. A process of the test bench is queued before, between or behind the work of the island. Each cell runs without islands, on the VM, in generated code and with `--tier-check`, in both state modes, with equal output and counters.
- **Random designs:** 96 modules in 16 designs, each with up to four islands, two clocks, feedback loops, members on the VM and processes that print or write in between. Half of the designs have many loops and members on the VM, and run with the least `--max-scc-iter` that they allow, so that batches go back to the ordinary path in the middle.
- **Existing tests:** the 33 groups of tests for level functions and clocked members pass unchanged.
- **Mutants:** 22 new known mistakes are each caught.

## 5. Measurements

Host instructions per simulated cycle in native execution, on top of [bit counts and wide division](native-functions-proposal.md#division-and-bit-counts). Ibex runs 433,198 cycles of CoreMark, and CVA6 is measured from cycle 1,000 to 3,000.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| Ibex | 4 | 93,078 | 82,446 | −11.4% |
| Ibex | 2 | 86,384 | 76,907 | −11.0% |
| CVA6 | 4 | 742,773 | 739,559 | −0.4% |
| CVA6 | 2 | 760,136 | 757,262 | −0.4% |

In each cycle of Ibex, 7.2 calls of a function store for a later batch, and 4.8 changes from elsewhere set marks. Another 2.1 changes find several batches waiting, and 1.5 wake members of loops, so they take the old way. On CVA6 most changes wake members of loops.

The 28 daily circuits change by −0.1% in the geometric mean. `bus_fabric` takes 4.3% fewer, and the others stay within 0.5%.

Three designs outside that set, host instructions of a whole run:

| Design | 0.7.3 | Before | Now |
| --- | ---: | ---: | ---: |
| Multiplier of 5,888 gates between registers | 5.82e8 | 6.14e8 | 5.82e8 |
| Systolic array for GEMM, one element per cycle | 1.139e10 | 2.166e9 | 2.192e9 |
| Systolic array for GEMM, 16 elements per cycle | 7.42e9 | 2.639e9 | 2.676e9 |

The multiplier had lost 5% to 0.7.3 in the steps before, and is back at the same count.

## Next

- **Several batches of one island in the queue.** They come from islands that share input registers: each register that changes wakes them in turn. In the multiplier of gates this holds for 394 of 461 changes per clock cycle.
- **Calls with few processes.** A level function costs the same to enter for one process as for 64.

## Questions

1. **Marks only for islands with at least eight processes in level functions.** *Recommended:* yes. Smaller islands lost up to 7.8%.
2. **No new version of the interface to generated code.** *Recommended:* yes. Generated code reads the place of the marks again after each call into the kernel, so existing modules work unchanged.
