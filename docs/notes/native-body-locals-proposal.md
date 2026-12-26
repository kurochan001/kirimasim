# Locals, loops and wide values in generated bodies — proposal and result

[日本語](native-body-locals-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Base `a2aa89bd6`. Status: **approved on 2026-12-26**. The maintainer asked for this order of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It is the last item of "Next" in [flip-flops in level functions](clocked-level-functions-proposal.md#next), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** the VM ran every process with a local variable of a block, with a `for (int i = …)` loop beyond a simple form, or with most operations on values above 64 bits. On CVA6 these were the register file, the scoreboard and the cache arrays.
- **Now:** generated C++ holds the locals, follows nested loops whose rounds are known, and handles the common operations on wide values. Such processes also run in level functions.
- **Gain:** CVA6 takes 39.1% fewer host instructions per cycle in four-state mode and 41.5% fewer in two-state mode. Output, order and every logical counter are the same. Of 28 small circuits `stream_pipeline` falls by 44.4% and `nba_shift` by 42.0%.
- **Cost:** no measured design became slower. The first build of CVA6's generated code takes 7.6% more processor time, 70.5 s instead of 65.5 s.

## 1. What kept CVA6 in the VM

VM instructions of the first 300 cycles of CoreMark on CVA6, in four-state mode, by the reason in the tier report:

[![CVA6 ran 2,681,551 VM instructions in 300 cycles and now runs 604,169. Processes with locals fell from 1,825,639 to 6,930. Processes that are not tried, nearly all for a unique case, stay at 529,492.](../diagrams/native-body-locals.svg)](../diagrams/native-body-locals.svg)

| Reason | Processes before | VM instructions before | Processes now | VM instructions now |
| --- | ---: | ---: | ---: | ---: |
| Locals of a block, and loops that count in them | 56 | 1,825,639 | 2 | 6,930 |
| Not tried, nearly all for the report of a `unique case` | 47 | 529,492 | 47 | 529,492 |
| An operation on a value above 64 bits | 86 | 230,581 | 0 | 0 |
| A value above 64 bits that a branch passes on | 4 | 62,273 | 0 | 0 |
| A call of a function with wide arguments or a loop | 18 | 25,712 | 19 | 59,893 |
| A loop that counts in a module variable | 2 | 7,854 | 2 | 7,854 |
| Total | 213 | 2,681,551 | 70 | 604,169 |

One process moved from "locals" to "a call" because the generator reports the first reason that it meets.

## 2. Locals

A local variable is part of the *frame* of its process. Generated code takes a frame whose variables are integral values of at most 64 bits that only the body itself uses.

| Where the body runs | Where the locals live |
| --- | --- |
| In a level function | In the C++ function, so the compiler can keep them in registers |
| Alone | In the frame that the VM uses too, so that `--tier-check` can compare every local |

A local above 64 bits, an unpacked array, a `real`, or a variable that a `fork` branch shares keeps the process on the VM.

**Parts of a local, added later the same day.** An assignment to a part of a local, such as `hit[i] = …`, a bit field or a member of a packed structure, is generated too, also when the place is known only at run time. Bits outside the local are left out, as on the VM. A loop counter that is assigned in part has no known number of rounds. A body with locals may now also have blocks of more than 192 instructions, which are generated as several functions that share the locals.

## 3. How many rounds a loop takes

A level function may not run without a bound, because it looks at an interrupt only between calls. The generator therefore needs the number of rounds. It follows the counter itself:

1. It takes the value that the counter has before the loop.
2. It evaluates the test at the head of the loop. When the test leaves the loop, the number is known.
3. It evaluates the step at the end of the loop and returns to 2.

Every other value in the test and the step has to be known when code is generated. That covers a literal, a parameter, a member of a structure parameter such as `CVA6Cfg.NrCommitPorts`, and arithmetic over them such as `2**N - 1`. A `break` or `continue` may make a round shorter, so the number is an upper limit.

| Limit | Value | Beyond it |
| --- | ---: | --- |
| Rounds of one loop | 4,096 | The body stays on the VM |
| SIR steps of one evaluation, over all nested loops | 65,536 | The body runs alone |
| Nonblocking assignments of one evaluation | 4,096 | The body runs alone |

## 4. Values above 64 bits

A wide value is an array of words in the function. New operations are:

- parts at run-time positions, and elements of arrays at run-time indices, read and written;
- concatenation and replication, where all constant parts come from one table;
- zero extension, sign extension, truncation, and conversion between two and four states;
- the conditional operator, and wide values that a branch passes on.

Bitwise operators and equality existed before. Wide addition, multiplication, shifts and order comparisons kept a body on the VM until [arithmetic on wide values](native-functions-proposal.md#4-arithmetic-on-wide-values) followed on the same day.

## 5. Checks

- **Loops:** 184 combinations of the counter's place and type, the test, the step, nesting and early exits run on the VM, in generated code and with `--tier-check`, in both state modes. Each states whether generated code is expected.
- **Wide values:** 1,500 random designs with ten bodies each gave the same values on every path, in both state modes. The operations are the ones of section 4, with unknown bits in the inputs.
- **Bodies at the edge of a rule:** 16 designs state whether a body runs in a level function, alone, or on the VM, and for what reason.
- **Known values:** the unit test compares every operator that the generator evaluates with the reference implementation `valsem`, for 100,000 random operands of 1 to 64 bits.
- **Parts of locals:** 150 random designs write parts of locals at known and run-time places, in and out of range, inside and outside loops and in blocks of more than 192 instructions.
- **Mutants:** 20 new known mistakes are each caught by a test. The random designs found one real mistake before it reached `main`: a wide assignment that ends past its variable, and is cut to 64 bits or fewer, was recorded with the place of its value instead of the value.

## 6. Measurements

Host instructions per simulated cycle. Outputs and logical counters are equal.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| Ibex | 4 | 96,711 | 96,690 | 0.0% |
| Ibex | 2 | 90,017 | 90,005 | 0.0% |
| CVA6 | 4 | 3,331,613 | 2,029,706 | −39.1% |
| CVA6 | 2 | 3,540,100 | 2,070,592 | −41.5% |

The 28 daily circuits change by −4.1% in the geometric mean. The largest gains are `stream_pipeline` −44.4%, `nba_shift` −42.0%. No circuit became slower.

Ibex hardly changes because its generated code already held nearly all of its processes.

### Parts of locals

This was measured on top of the [reports of `unique` and `priority`](native-violations-proposal.md) in generated code. The four processes that still had such locals leave the VM: CVA6 runs 131,705 VM instructions in the 300 cycles instead of 295,102.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 4 | 1,229,064 | 1,154,308 | −6.1% |
| CVA6 | 2 | 1,268,158 | 1,189,406 | −6.2% |
| Ibex | 4 | 96,758 | 96,754 | 0.0% |
| Ibex | 2 | 90,062 | 90,075 | 0.0% |

The 28 daily circuits do not change (−0.2% to 0.0%).

## Next

- **`unique case`.** Of the VM instructions that CVA6 still runs, 88% belong to processes that report a violation of `unique` or `priority`. The report waits in a queue until the end of the time step, which generated code cannot fill yet. Done the same day: [violations of unique and priority](native-violations-proposal.md).
- **Functions with wide arguments or loops.** Processes that call them hold most of the rest. Done the same day: [functions](native-functions-proposal.md).

## Questions

1. **Locals of at most 64 bits in generated code.** *Recommended:* yes.
2. **At most 4,096 rounds for one loop, found by following the counter.** *Recommended:* yes. A design beyond the limit runs as before.
3. **The listed operations on wide values, and no wide arithmetic yet.** *Recommended:* yes. No process of Ibex or CVA6 needs wide arithmetic. The [functions](native-functions-proposal.md#4-arithmetic-on-wide-values) of CVA6 do, so it was added with them.
