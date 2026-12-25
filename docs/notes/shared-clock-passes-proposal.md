# Clocks that others wait for too — proposal and result

[日本語](shared-clock-passes-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Base `c22535efc`. Status: **approved on 2026-12-26**. This is the first item of "Next" in [flip-flops in level functions](clocked-level-functions-proposal.md), and the questions at the end have their recommended answers under the maintainer's standing approval. It belongs to M2 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** the kernel woke the flip-flops of a clock together only when nothing else waited for that clock. One `@(posedge clk)` in a test bench, or one clock gate, sent every flip-flop back to the queue.
- **Now:** the others keep their place between the flip-flops, and the flip-flops on both sides still run in level functions.
- **How:** every wait has a number, and a change wakes the waits in the order of their numbers. The rule was the same before, but the kernel kept it by moving waits between two kinds of list.
- **Gain:** a circuit with 1,024 registers, whose test bench waits for the same clock in a loop, takes 55.3% fewer host instructions. A design in which nothing else waits for the clock signal gains nothing.
- **Cost:** at most 1.0% more instructions on the 28 small circuits (`nba_burst`), 0.2% in the geometric mean.

## 1. Why one other wait mattered

The order of the waits for a clock is visible. Suppose a test bench waits after flip-flop `b` and before flip-flop `c`:

| Order of the waits | What the edge has to do |
| --- | --- |
| `a`, `b` | Run in one batch |
| Test bench | Run next, as a process of its own |
| `c`, `d` | Run in a second batch, after the test bench |

When the test bench writes a signal with a blocking assignment, `c` reads the new value and `a` the old one. A pass that runs all four together would change the result.

## 2. One number for every wait

A process that waits at the head of its body, such as `always @(posedge clk)`, has a fixed entry in the list of its signal. Any other wait is added when it starts. Fixed entries carried a number already. When a wait of the other kind came to a signal, the kernel moved all fixed entries of that signal to the list in order of arrival, and from then on each of them was added again after every run.

Now both kinds carry a number, and stay where they are. A change goes through both lists together, from the lowest number to the highest. This order equals the earlier one.

## 3. An edge with others beside the pass

- The kernel collects the other waits that the edge ends, sorted by number.
- It goes through the rows of the pass and through these waits together. Rows before an outside wait join the batch that is open; the outside process is queued; rows after it start a new batch.
- A call never holds flip-flops from both sides of an outside wait that ends at this edge.
- When the outside process waits again at its usual place, the next edge finds the same rows and needs no sorting. When it stays away, the rows of the two batches are put together again.

| Situation | Path |
| --- | --- |
| A test bench waits for the clock, once or in a loop | Level functions, split at its place |
| A clock gate or a flip-flop of another island waits for it | The same |
| A wait with a condition, `@(posedge clk iff ready)` | The ordinary path while it waits, because the condition may call any function |
| A clocking block, `force`, a VPI callback, `$monitor` | The ordinary path, as before |

## 4. Checks

- **Random designs:** the unit test's random designs now have processes that wait for the clocks: for edges or changes, at the head of the body or later, with and without a condition, with pauses, and with blocking and nonblocking writes to the inputs. A `$monitor` can start during the run. 2.16 million designs ran with and without the functions, with the same values, order and counters.
- **Old against new:** 120,000 random designs gave the same results on the kernel before and after the change of the lists.
- **Matrix:** the matrix of clocked level functions holds the same readers as before, and now requires the functions where a process waits for the clock.
- **Mutants:** 12 new known mistakes are each caught by a test.

## 5. Measurements

Host instructions per cycle of the circuit `large_hierarchy`, in four-state mode, with one more process on its clock:

| What else waits for the clock | Before level functions held flip-flops | Before this change | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| No other wait | 3,050,469 | 1,450,586 | 1,456,665 | +0.4% |
| `initial forever @(posedge clk)` | 3,154,603 | 3,269,760 | 1,460,370 | −55.3% |
| `always @(posedge clk)` before the design | 3,050,733 | 1,451,491 | 1,459,137 | +0.5% |
| A clock gate with five flip-flops | 3,447,573 | 1,786,060 | 1,792,160 | +0.3% |
| `@(posedge clk iff …)` | 3,125,537 | 3,239,394 | 3,215,110 | −0.7% |

The process has to wait for the *same signal*. A test bench that drives `clk` and connects it to an input port of the design often waits for its own variable, not for the net inside the design. Such a design ran in level functions already.

Other designs, host instructions against the previous change: Ibex −0.3% (four-state) and −0.3% (two-state), CVA6 −0.6% and +0.1%, the 28 daily circuits 0.2% in the geometric mean and at most 1.0%. The change pays for itself only with a second wait on the clock, but without it one line of a test bench doubles the work.

## Questions

1. **Order numbers for all waits, in place of moving waits between lists.** *Recommended:* yes. It is simpler, and no result changes.
2. **Conditions (`iff`) on a clock keep the ordinary path.** *Recommended:* yes, until a design shows that it matters.
