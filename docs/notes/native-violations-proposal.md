# Violations of unique and priority in generated code — proposal and result

[日本語](native-violations-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Base `2646d6dec`. Status: **approved on 2026-12-26**. The maintainer asked for this order of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It is the first item of "Next" in [locals, loops and wide values](native-body-locals-proposal.md#next), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** a process with a `unique case`, `unique if` or `priority case` always ran in the VM and stayed out of static islands. Its violation report waits in a queue until the end of the time step, and generated code could not fill that queue. A `casez` or `casex` kept a body in the VM too, because generated code could not match its items.
- **Now:** generated code tells the kernel the number of the statement, and the kernel queues the same report as before. Such processes join islands and level functions. Generated code also matches the items of `casez` and `casex`, at any width.
- **Gain:** CVA6 takes 39.6% fewer host instructions per cycle in four-state mode and 38.5% fewer in two-state mode. The output is the same.
- **Visible change:** a value that changes and changes back within one time step no longer runs such a process a second time, so a violation that was reported twice is now reported once. The [rules](#3-which-reports-can-change) are below.
- **Cost:** no measured design became slower. Ibex and the 28 small circuits stay within 0.2%.

## 1. Why these processes matter

RTL written for synthesis uses `unique case` for decoders and state machines, because it tells the synthesis tool that no two items match at once. One such statement kept the whole process, often hundreds of lines, in the VM. In CVA6 this held for 42 processes.

VM instructions of the first 300 cycles of CoreMark on CVA6, in four-state mode, by the reason in the tier report:

| Reason | Processes before | VM instructions before | Processes now | VM instructions now |
| --- | ---: | ---: | ---: | ---: |
| Not tried, before mostly for `unique case` | 47 | 529,492 | 5 | 62,165 |
| Locals that generated code cannot hold | 2 | 6,930 | 4 | 163,397 |
| A call of a function with wide arguments or a loop | 19 | 59,893 | 26 | 61,686 |
| A loop that counts in a module variable | 2 | 7,854 | 2 | 7,854 |
| Total | 70 | 604,169 | 37 | 295,102 |

A few processes moved from the first row to another one: without the `unique case`, the generator meets the next obstacle.

## 2. How a report travels

```mermaid
flowchart LR
    gen["generated body<br/>finds a violation"] -- "process, statement" --> svc["service 25"]
    vm["VM finds<br/>a violation"] --> line
    svc --> line["the VM builds the line:<br/>place, statement, scope, time"]
    line --> queue["pending queue<br/>of the process"]
    queue -- "the process runs again<br/>in this time step" --> drop["discarded"]
    queue -- "Observed region" --> out["reported"]
```

1. All statements that can report a violation are numbered in the order of the design. The generator and the VM use the same list.
2. Generated code passes the process and the number to the kernel. The call sits outside the usual path of the body, so a body without a violation pays only for the test.
3. One function builds the line and fills the queue, for the VM and for generated code. `$assertcontrol` therefore works on both paths.
4. Before a level function runs its members again, the kernel discards the reports they have pending, as IEEE 1800-2023 12.4.2.1 asks. The check costs nothing while no report is pending.

| Where the statement is | How it runs now |
| --- | --- |
| `always_comb`, `always_latch`, `always @*`, `always_ff`, or a clocked `always` that only makes nonblocking assignments | In a level function, when the rest of the body allows it |
| A member of a combinational feedback loop | Alone, because a level function repeats the members of a loop without returning to the kernel |
| A body that waits for time or an event | Alone |
| A function that a process calls | In the VM, as before |
| A deferred immediate assertion, `assert #0` or `assert final` | In the VM, as before |

## 3. Which reports can change

Inside an island each process runs once, after all of its inputs have their values. Without islands, it can run on an intermediate value first and then again.

| What happens in one time step | Reports without islands | Reports in an island |
| --- | --- | --- |
| An intermediate value violates, the last one does not | None: running again discards it | None |
| The last value violates | One | One |
| An input changes and changes back, and the process had already reported that value earlier | The same report once more | None, because no input has changed |
| At time 0, an input of an `always @*` leaves its unknown start value and returns to it | The process runs, and its variable keeps the result | The process waits for the first change that lasts, as every process of an island did before |

Both results follow the standard, which leaves the order of the processes open (IEEE 1800-2023 4.7). Reports come out in the same order as before: by process, then by the order of the statements. The VM and generated code always give the same reports.

## 4. casez and casex

`casez` ignores bits that are Z on either side, and `casex` ignores X and Z. Generated code now uses the comparison that the VM uses, for values up to 64 bits, and repeats it word by word for wider ones. `case … inside` uses the wildcard equality that was already generated.

## 5. Checks

- **Statements and places:** 468 modules cross 13 statements with 12 places and 3 containers. Each runs in the VM with and without islands, in generated code with and without islands, and with `--tier-check`, in both state modes. The stimulus changes inputs several times in one time step, before and after the Observed region.
- **Random networks:** processes of all kinds read each other's results, with registers and feedback loops. 300 networks gave the same values and reports on every path.
- **Assertion control:** 12 calls that switch reports off, on or drop them have the same effect on every path.
- **Matching:** 100 random designs compare `case`, `casez`, `casex` and `case … inside` over widths of 1 to 129 bits, with X and Z in the items and in the value.
- **`--tier-check`:** it now compares the violations that a body finds with those of the VM, also inside level functions.
- **Mutants:** seven new known mistakes are each caught by a test. The tests found one real mistake before it reached `main`: the kernel also looked for pending reports of members that a feedback loop does not have, and stopped with a crash.

## 6. Measurements

Host instructions per simulated cycle. The output is equal. CVA6 needs fewer events, because processes that ran on their own are now members of an island.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 4 | 2,037,299 | 1,231,109 | −39.6% |
| CVA6 | 2 | 2,071,776 | 1,273,458 | −38.5% |
| Ibex | 4 | 96,724 | 96,816 | +0.1% |
| Ibex | 2 | 90,022 | 90,093 | +0.1% |

The 28 daily circuits do not change (−0.2% to +0.2%), as none of them has such a statement in a process that counts.

## Next

- **Locals that are written in part.** The four processes with locals that generated code cannot hold run 55% of the VM instructions that remain on CVA6. They assign one bit or one part of a local. Done the same day: [parts of locals](native-body-locals-proposal.md#parts-of-locals).
- **Functions with wide arguments, loops, or a `unique case`.** Processes that call them hold most of the rest. Done the same day: [functions](native-functions-proposal.md).

## Questions

1. **Processes with `unique` and `priority` join islands, so that a repeated report can disappear as in section 3.** *Recommended:* yes. An island already works this way for every other effect of a process.
2. **Generated code names a violation by its number through a new service 25.** *Recommended:* yes. The call is the same form as the one for code coverage, and modules without such statements do not need the service.
3. **Members of feedback loops, functions and deferred assertions stay as they are for now.** *Recommended:* yes. No process of Ibex or CVA6 needs the first and the last one.
