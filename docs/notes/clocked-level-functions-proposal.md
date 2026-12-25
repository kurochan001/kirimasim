# Flip-flops in level functions — proposal and result

[日本語](clocked-level-functions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Base `8c3c62e21`. Status: **approved on 2026-12-26**. The maintainer asked for this step of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It extends [level functions](level-functions-proposal.md) and [their feedback loops](loop-level-functions-proposal.md), and belongs to M1 and M2 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** a level function held only combinational processes. A clock edge put every flip-flop into the queue of its island. Each one took a call, a record for every nonblocking assignment, an event in the NBA region and a write through the kernel.
- **Now:** level functions also hold flip-flops. The kernel finds the edge once for all of them, one call evaluates up to 64, and their assignments wait together as one event.
- **Gain:** Ibex CoreMark takes 61.7% fewer host instructions in four-state mode and 63.4% fewer in two-state mode. Output, order and every logical counter are the same.
- **CVA6:** 3.4% fewer in four-state mode and 3.0% fewer in two-state mode. About half of its time goes to processes that the VM still runs, which this step does not touch.
- **Cost:** designs with only a few flip-flops on one clock take 0.7% to 2.7% more instructions. Over 28 circuits the geometric mean fell by 10.0%.

## 1. Which processes were still outside

Evaluations of island processes by generated code per simulated cycle, in four-state mode:

| | Ibex before | Ibex now | CVA6 before | CVA6 now |
| --- | ---: | ---: | ---: | ---: |
| In a level function | 188.1 | 264.7 | 399.1 | 491.2 |
| Alone | 78.3 | 1.7 | 296.7 | 204.5 |
| Processes in functions | 436 | 514 | 4,364 | 4,458 |

The first 2,000 cycles of CoreMark on Ibex and the first 1,000 on CVA6. Flip-flops were 76 of the 78 calls that Ibex made for one process alone. CVA6 makes most of its remaining calls while other work waits in the Active queue.

## 2. One pass for each edge

[![Four flip-flops on one clock. One at a time they take four queue entries, four calls, four events and four writes. In level functions they take one row, one call, one event and one step that marks the readers.](../diagrams/level-function-clock.svg)](../diagrams/level-function-clock.svg)

- **Wake.** The kernel compares the old and the new value of the clock once. It keeps the flip-flops that wake together as a *pass*: a list of rows, each naming members of one function. While the same flip-flops wake together, the next edge takes the same rows.
- **Evaluate.** A clocked function has no immediate store. It writes each nonblocking assignment into a buffer of the kernel, with its value and its place.
- **Wait.** The assignments of calls that follow each other form one event of the NBA region.
- **Apply.** The kernel applies them in order. For a signal that only level functions of one island read, it stores the value and marks the readers in their bit masks, so they start without a queue as well.

## 3. How the order stays the same

The order in which flip-flops run decides which assignment comes last when two of them write one signal, so it has to stay exactly as it was.

| Situation | Rule |
| --- | --- |
| Flip-flops that wait for the same edge | They run in the order of their waits, which is the order in which they last ran. A row holds only members that ascend in this order; a flip-flop out of order starts a new row |
| Flip-flops that also wait for a reset | A reset wakes only some of them, and changes the order of the waits. The kernel then builds the passes again |
| A flip-flop outside the functions | It is a row of its own, and runs from the queue between the others |
| A second edge of the same kind while flip-flops still wait to run | They are awake already. The ordinary path handles this edge |
| A gated or divided clock | The clock is a signal like any other. The edge is found when a process or an assignment changes it |
| An assignment that waits for an event, such as `q <= @(e) d` | While one waits, no function runs, so no shared event can come before it |
| `--max-slot-events` | Every assignment counts as one event, also in the middle of a shared one. The run ends at the same assignment as before |
| An observer comes to the clock or to a signal during the run | From then on that signal takes the ordinary path |

## 4. What qualifies

[CODEGEN_SPEC](../spec/CODEGEN_SPEC.md#level-functions-in-a-static-island-p15-m1) has the rules, and [RUNTIME_ABI](../spec/RUNTIME_ABI.md) version 3 of service 24. A module built by an earlier release runs without the functions.

- **Flip-flops:** processes that wait for edges without `iff` and write only with nonblocking assignments without a delay. Elements, run-time parts and wide values are included.
- **At least four on one clock.** For fewer, a pass saves less than it costs. They stay on the ordinary path.
- **One island for the clock.** Every process that waits for the clock belongs to one island, and the flip-flops wait for the same bit of it. A clock that also wakes a test bench, as in `@(posedge clk)`, or a clock gate of another island stays on the ordinary path in this step; [the next one](shared-clock-passes-proposal.md) lifts this limit.
- **Counted loops.** An `always @*` body with a loop of at most 256 rounds, whose number is constant, now qualifies too, up to 65,536 steps in one evaluation. The limit on the size of a body rose from 768 to 3,072 SIR instructions.

## 5. Checks

- **Random designs:** 2.1 million random designs with registers, derived clocks, several islands, observers and event limits ran with and without the functions. Values, order of evaluation and counters were equal. These runs found four mistakes of the prototype that no hand-written test had shown. The unit test now runs 10,000 designs instead of 1,500.
- **Matrix:** nine kinds of clock × twelve kinds of assignment × eight kinds of reader × state mode, each on the VM, natively and with `--tier-check`.
- **Mutants:** 28 known mistakes are each caught by a test.
- **Ibex and CVA6:** output and logical counters equal the base's, and `--tier-check` finds no difference.

## 6. Measurements

Host instructions per simulated cycle, native tier:

| Design | State mode | `8c3c62e21` | Now | Change |
| --- | --- | ---: | ---: | ---: |
| Ibex CoreMark | 4 | 245,236 | 94,041 | −61.7% |
| Ibex CoreMark | 2 | 238,757 | 87,349 | −63.4% |
| CVA6 | 4 | 3,439,692 | 3,323,250 | −3.4% |
| CVA6 | 2 | 3,644,337 | 3,534,854 | −3.0% |

Ibex is the difference between runs of 12,000 and 2,000 cycles, CVA6 between 3,000 and 1,000.

Host instructions of the 28 daily circuits, native:

| Circuit | Change |
| --- | ---: |
| `event_fanout` | −87.7% |
| `large_hierarchy` | −49.8% |
| `nba_shift` | −19.6% |
| `bus_fabric` | −7.4% |
| `fifo_stream` | +2.6% |
| `uart_loopback` | +2.1% |
| `hierarchy_fanout`, `gate_udp`, `stream_pipeline` | +1.3% to +1.4% |
| `comb_chain`, `clock_domains`, `mem_rw` | +0.7% to +1.0% |
| The other 16 | within 0.4% |
| Geometric mean of all 28 | −10.0% |

The small circuits pay for a few more tests at each wake-up and NBA, and have too few flip-flops on one clock to gain.

The whole CoreMark run of 443,198 cycles, the median of alternated runs on a host that other work kept busy:

| State mode | Elapsed before | Now | Change | Processor time |
| --- | ---: | ---: | ---: | ---: |
| 4 | 7.22 s | 3.16 s | −56% | −56% |
| 2 | 6.73 s | 2.84 s | −58% | −58% |

These times compare only with each other: a quiet host, as in the published comparison with other simulators, is faster.

The first build of the generated code takes 4.4 s of processor time for Ibex (5.0 s before) and 57.6 s for CVA6 (54.5 s before).

## Next

- **Clocks that wake others too.** Many test benches wait for the clock of the design. The passes need to keep the place of such a process between the flip-flops. Done the same day: [proposal and result](shared-clock-passes-proposal.md).
- **CVA6.** It spends about half of its time in the VM. Of the VM's instructions there, 69.5% belong to 56 processes with local variables of a block, such as the register file and the scoreboard. These bodies need generated code. Done the same day: [proposal and result](native-body-locals-proposal.md).

## Questions

1. **Flip-flops in level functions, in the order of their waits.** *Recommended:* yes.
2. **At least four flip-flops on one clock.** *Recommended:* yes. The number is a cost estimate and changes no result.
3. **One event of the NBA region for consecutive assignments, counted one by one.** *Recommended:* yes. The counters and `--max-slot-events` keep their meaning.
4. **Bodies with counted loops, and larger bodies.** *Recommended:* include them.
