# How kirimasim became faster

[日本語](SPEEDUPS.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

This page collects what was done for simulation speed: what cost time, what changed, how much it gained and since which version. Each entry links to its detailed note. The page grows with [each step](#adding-a-step). Speeds against other simulators are in [Performance measurements](BENCHMARKS.md).

| You want to know | Read |
| --- | --- |
| How much faster the newest versions are | [From 0.7.5 to 0.7.6](#from-075-to-076), [from 0.7.4 to 0.7.5](#from-074-to-075), [from 0.7.3 to 0.7.4](#from-073-to-074) |
| Whether your design gains | [What this means for your design](#what-this-means-for-your-design) |
| Every step with its gain and version | [At a glance](#at-a-glance) |
| How the steps work | [Where the time goes](#where-the-time-goes) and [The steps](#the-steps) |
| What did not work | [Tried, and not kept](#tried-and-not-kept-or-not-useful-yet) |

## From 0.7.5 to 0.7.6

A run that never queries Z3 saves about 3 ms at startup. In the [individual benchmarks](#at-a-glance), sampling large arrays of bins took 1/30 as many host instructions and constrained randomization with at most 16 random bits took 1/6 as many. Each figure compares the same test bench before and after the corresponding change.

## From 0.7.4 to 0.7.5

The steps in 0.7.5 are for test benches, on both tiers. None of them changes how hardware models run.

| Work | Change in instructions | What made the difference |
| --- | ---: | --- |
| `randomize()` with more than 16 random bits under usual constraints | 100 to 1,600 times fewer | [Random values](#random-values) |
| Filling and emptying a queue or an associative array of 100,000 entries at its ends | −84% to −97% | [Large queues and associative arrays](#large-queues-and-associative-arrays) |

## From 0.7.3 to 0.7.4

Version 0.7.4 holds the work of phase P15, and its gains are for `--tier=native`. The table compares host instructions of the same run in four-state mode, with the same output.

| Design | Change | What made the difference |
| --- | ---: | --- |
| Netlist of 5,888 cells with path delays | −94% | [A list of readers for each net](#netlists-with-path-delays) |
| Systolic array for matrix products, one element per cycle | −81% | [Local variables and loops](#local-variables-loops-wide-values), [flip-flops](#flip-flops) |
| CVA6, a processor that runs Linux | −79% | [Local variables](#local-variables-loops-wide-values), [`unique case`](#unique-case-and-casez), [wide signals](#wide-signals-and-arrays) |
| Ibex, a small processor | −74% | [Flip-flops](#flip-flops), [feedback loops](#feedback-loops-arrays-and-calls), [marks for later batches](#marks-for-later-batches) |
| 28 small circuits, geometric mean | −56% | [Loops of the test bench](#loops-of-the-test-bench), [flip-flops](#flip-flops), [bit counts](#bit-counts-and-wide-division) |
| XuanTie E902, a microcontroller core | −29% | The same steps as for Ibex |
| Bus with a VCD or FST waveform | −21%, −25% | [Flip-flops](#flip-flops) |
| SPI test bench in UVM | None beyond the spread | Its time is in classes and constraints |
| Tests on classes, containers, interfaces, reals and files | −0.3% to +0.7% | None of the steps touches them |

In time, one run of CoreMark on Ibex went from 5.00 s to 1.54 s. That is 31.8× the speed of Icarus Verilog and 2.62× that of Xezim 0.11.8 at its fastest. With `--state=2` it takes 1.42 s, and Verilator, at 0.10 s, stays far ahead. On CVA6 the same program went from 198 s to 42 s with `--state=2`. [Figure and method](BENCHMARKS.md#ibex-0-7-4)

Of the 28 small circuits, 15 need less than half of the instructions, and the worst one takes 0.4% more. The [exit record of P15](notes/p15-exit.md#beyond-the-two-processors) lists all of them. More of the design is compiled as C++, so the first native run takes longer: for CVA6 the compiler needs 85 s of CPU time instead of 52 s. Later runs use the cache.

## What this means for your design

| Your design has | What happens with `--tier=native` |
| --- | --- |
| Many flip-flops on one clock | One call evaluates up to 64 of them. This gains most |
| `unique case`, `casez`, local variables, functions, loops with a known number of rounds | They run as C++. Before 0.7.4 many of them ran in the interpreter |
| Structures, arrays and signals above 64 bits | A write looks only at the readers of the words that changed |
| A long loop in an `initial` block that also calls `$display` | The loop runs as C++, and only the `$display` in the interpreter |
| Classes, queues, strings, constraints, UVM | They stay in the interpreter, so little changes |
| A `$monitor` or a waveform | Only the signals that they watch take the ordinary path |
| `force`, a VPI application, code coverage, a clocking block, `--race-check` or `--sim-threads` above 1 | Each process runs by itself, on the ordinary path |

Run once with `--report-tier=tiers.jsonl` to [see which path each process takes](USER_MANUAL.md#read-the-tier-report). The default, `--tier=vm`, needs no compiler and starts faster, so it suits short runs.

## At a glance

[![Host instructions per cycle after each step. Ibex falls from 491 to 82 thousand, mostly with the step for flip-flops. CVA6 falls from 3,593 to 740 thousand, mostly with local variables and unique case.](diagrams/speedups.svg)](diagrams/speedups.svg)

Host instructions per simulated cycle do not depend on what else the computer does, so most steps are judged by them. They are not the same as time: a step can save instructions that were cheap.

| Step | Gain | Since |
| --- | --- | --- |
| [Interpreter](#interpreter): typed instructions, words instead of bits, less work per event | 47.5% less time over 25 circuits between 0.1.1 and 0.1.2 | 0.1.1 to 0.1.3 |
| [Generated C++](#generated-c) for RTL | Ibex 5.7 times as fast as Icarus Verilog 13.0 | 0.2.0, 0.3.0 |
| [Crossing waits](#crossing-waits) between generated code and the interpreter, [one call for a small design](#one-call-for-a-small-design) | Ibex 2% less time | 0.4.0 |
| [UVM test benches](#uvm-test-benches): memory collection, tables, lowering | 7% to 19% less time per change on an SPI test | 0.6.2 |
| [Members of feedback loops](#members-of-feedback-loops) in generated code | CVA6 30% less time | 0.7.0 |
| [`always @*` in static islands](#always--in-static-islands) | Ibex 18% fewer instructions | 0.7.2 |
| [Level functions](#level-functions) | Ibex 22% fewer | 0.7.2 |
| [ThinLTO and a profile](#thinlto-and-a-profile) for the released executable | Ibex 14% less time | 0.7.3, macOS |
| [Feedback loops, arrays and calls](#feedback-loops-arrays-and-calls) in level functions | Ibex 22% fewer instructions, CVA6 4% | 0.7.4 |
| [Flip-flops](#flip-flops) in level functions | Ibex 62% fewer, CVA6 3% | 0.7.4 |
| [Clocks that others wait for too](#clocks-that-others-wait-for-too) | 55% fewer on a circuit with 1,024 registers | 0.7.4 |
| [Local variables, loops, wide values](#local-variables-loops-wide-values) in generated code | CVA6 39% fewer | 0.7.4 |
| [`unique case` and `casez`](#unique-case-and-casez) in generated code | CVA6 40% fewer | 0.7.4 |
| [Parts of local variables](#parts-of-local-variables) | CVA6 6% fewer | 0.7.4 |
| [Wide signals and arrays](#wide-signals-and-arrays) | CVA6 27% fewer, Ibex 4% | 0.7.4 |
| [Functions](#functions) in generated code | CVA6 11% fewer | 0.7.4 |
| [Loops of the test bench](#loops-of-the-test-bench) in generated code | 35% fewer over 28 small circuits, up to 86% | 0.7.4 |
| [Bit counts and wide division](#bit-counts-and-wide-division) in generated code | 14% fewer over the 28 circuits, up to 83% | 0.7.4 |
| [Marks for later batches](#marks-for-later-batches) | Ibex 11% fewer | 0.7.4 |
| [Netlists with path delays](#netlists-with-path-delays) | 94% fewer for a multiplier of 5,888 cells | 0.7.4 |
| [Start of large netlists](#start-of-large-netlists) | 35 s became 0.5 s for 12,000 cells | 0.7.4 |
| [Large queues and associative arrays](#large-queues-and-associative-arrays) | 84% to 97% fewer instructions with 100,000 entries | 0.7.5 |
| [Random values](#random-values) | 100 to 1,600 times fewer instructions for usual constraints on wide variables | 0.7.5 |
| [Random values](#random-values) of at most 16 bits | 6 times fewer instructions in a test bench with ten kinds of random objects | 0.7.6 |
| [Bins with many values](#bins-with-many-values) | 30 times fewer instructions in a test bench whose bins hold 61,184 values | 0.7.6 |
| [States of assertions](#states-of-assertions) | 21% fewer instructions in a test bench with 50 assertions | 0.7.6 |
| [Properties of objects](#properties-of-objects) | 19% to 22% fewer instructions in test benches made of classes | 0.7.6 |
| [Calls of methods](#calls-of-methods) | 30% to 33% fewer instructions in the same test benches | 0.7.6 |
| [Entries in the middle of large containers](#entries-in-the-middle-of-large-containers) | 2 times fewer instructions with 100,000 entries, 10 to 16 times fewer with 1,000,000 | 0.7.6 |

A step that says "Unreleased" is on `main` and not yet in a release. Every step of the table adds to the ones above it, and each gain is against the state just before the step.

## Where the time goes

A simulator that follows IEEE 1800 works by events. When a signal changes, it finds the processes that wait for it, puts them in a queue and runs them one by one.

```mermaid
flowchart LR
    change["a signal changes"] --> find["find who waits"]
    find --> queue["put them<br/>in the queue"]
    queue --> run["run one process"]
    run --> store["store its result"]
    store --> change
```

On Ibex, a small processor, about 340 processes run in each clock cycle. In December 2026 the box "run one process" took less than a fifth of the time, and the four boxes around it took the rest. This gave the two directions of all the steps below:

1. **Make each box cheaper.** Run generated C++ instead of the interpreter, and find waiting processes from tables.
2. **Go around the circle less often.** One turn handles many processes, when nobody can see the difference.

The second direction has one strict condition: output, order, waveforms and counters stay as the standard and the reference path give them. Where a monitor, a waveform, a `force` or a VPI callback could see a difference, the ordinary path stays.

After the steps of P15 the shares on Ibex have turned around. Generated code takes 55% of the time, the kernel around it 36%, and the interpreter, which runs the test bench, 9%. The next gains have to come from smaller generated code.

## The steps

### Interpreter

The interpreter reads each instruction of the design, looks at the types and computes. Version 0.1.1 remembers the types of the operands and shifts and selects whole words of 64 bits. Version 0.1.2 handles small values, local variables, array indices and loop tests on short paths. Version 0.1.3 needs less work for frequent changes and short continuous assignments. Over the 25 fixed circuits, 0.1.2 took 0.48 times the time of Icarus Verilog. [Measurements](BENCHMARKS.md#simulation-speed-in-012-on-macos-2026-11-20)

### Generated C++

With `--tier=native`, kirimasim writes C++ for the processes of the design, compiles it once and keeps it in a cache. The compiler then removes the work of reading instructions. A process that the generator does not support stays in the interpreter, so every design runs. In 0.3.0 one run of CoreMark on Ibex took 10.2 s, and 58.7 s with Icarus Verilog 13.0. [Measurements](BENCHMARKS.md#p3-performance-targets) · [Three execution tiers](ARCHITECTURE.md#three-execution-tiers-one-kernel)

### Crossing waits

A process such as a clock generator runs, waits and goes on. Generated code can register the wait itself and continue after it. When one part of a process needs the interpreter, only the part between two waits stays there. [P4 exit](notes/p4-exit.md)

### One call for a small design

When a whole design is at most 64 simple combinational processes, one generated call evaluates those that changed. Larger designs came later, with [level functions](#level-functions). [P4 exit](notes/p4-exit.md)

### UVM test benches

A UVM test bench creates many objects and strings and has a long start. Three changes shortened an SPI test:

| Change | Gain |
| --- | ---: |
| Unused objects are collected only when memory runs short ([note](notes/p7-w2-collection-pressure-proposal.md)) | 18% less time |
| The interpreter no longer prints and hashes the design for its own tables ([note](notes/p7-w3-design-digest-proposal.md)) | 7% to 11% less time, 156 MiB less memory |
| Finding what a task writes through the tasks it calls skips what is known already ([note](notes/p7-w4-write-propagation-proposal.md)) | 11% to 19% less time |

### Members of feedback loops

Processes can depend on each other in a circle, for example through different bits of one signal. One process that needed the interpreter kept the whole circle there. Now each process of the circle is decided on its own. On CVA6 the share of generated code rose from 51% to 92%, and the time fell by 30%. [Measurements](BENCHMARKS.md#coremark-on-cva6-and-ibex-p15-m1-2026-12-13)

### `always @*` in static islands

A *static island* is a group of processes whose order is known before the run, so that each runs once, after its inputs are final. `always @*` now joins these groups, as `always_comb` did. Before, each `always @*` ran on its own and cut the groups apart. [Proposal](notes/comb-at-islands-proposal.md)

### Level functions

[![On the ordinary path each process goes through a queue. In a level function one generated function runs all awake processes of a level and marks the ones that read its results.](diagrams/static-island-levels.svg)](diagrams/static-island-levels.svg)

One generated function runs up to 64 processes of the same level. Each process has one bit that says whether it has to run. A store sets the bits of the readers directly, without a queue. [Proposal and result](notes/level-functions-proposal.md)

### ThinLTO and a profile

The executable of the macOS release is built twice. The first build records which code runs most while it simulates circuits of this repository, and the second one arranges the code by that record. Nothing changes for the user. A build from source stays as it was unless it asks for the profile. [Measurements](notes/release-pgo-proposal.md)

### Feedback loops, arrays and calls

Level functions first took only simple processes. They now also repeat the processes of a feedback loop until nothing changes, and hold array elements, wide values and calls of small functions. [Proposal and result](notes/loop-level-functions-proposal.md)

### Flip-flops

[![Four flip-flops on one clock. On the ordinary path each one passes through the queue. With level functions the kernel finds the edge once and one call evaluates all four.](diagrams/level-function-clock.svg)](diagrams/level-function-clock.svg)

At a clock edge, every flip-flop used to be woken, queued and called, and each of its nonblocking assignments became an event. Now the kernel finds the edge once, one call evaluates up to 64 flip-flops, and their assignments wait together as one event. This was the largest step for Ibex. [Proposal and result](notes/clocked-level-functions-proposal.md)

### Clocks that others wait for too

One `@(posedge clk)` in a test bench used to send all flip-flops back to the queue, because the order of those that wait for a clock is visible. The others now keep their place, and the flip-flops before and after them still run together. [Proposal and result](notes/shared-clock-passes-proposal.md)

### Local variables, loops, wide values

Generated code now holds local variables of a process, follows loops whose number of rounds it can compute, and handles values above 64 bits. On CVA6 the register file, the scoreboard and the cache arrays left the interpreter. [Proposal and result](notes/native-body-locals-proposal.md)

### `unique case` and `casez`

A `unique case` reports when no item or two items match. The report has to wait until the end of the time step, and only the interpreter could do that. Generated code now passes the number of the statement to the kernel, which queues the same report. [Proposal and result](notes/native-violations-proposal.md)

### Parts of local variables

An assignment such as `hit[i] = …` to a part of a local variable kept its process in the interpreter. [Result](notes/native-body-locals-proposal.md#parts-of-locals)

### Wide signals and arrays

A write to a signal above 64 bits or to an array element looked at everyone who waits for that signal. The kernel now has a table of the processes that read each word, and marks only those whose word changed. A pipeline with its registers in arrays needs 48% fewer instructions. [Proposal and result](notes/wide-slot-marks-proposal.md)

### Functions

Generated code could call only small functions. It now also has functions with loops, local variables, wide arguments and outputs, and arithmetic on values above 64 bits. A function that receives a configuration gets its own copy for each configuration, so that its loops have a known length. [Proposal and result](notes/native-functions-proposal.md)

### Loops of the test bench

[![Before, the interpreter runs the whole body because of $display. Now it runs the first part, generated C++ runs every round of the loop, and the interpreter prints. One frame holds the variables for both.](diagrams/shared-body.svg)](diagrams/shared-body.svg)

The steps before were chosen by Ibex and CVA6, whose work is in the RTL. In 12 of 28 small circuits nearly all of the work is a loop in an `initial` block, and one `$display` kept the whole block in the interpreter. Generated code and the interpreter now run such a block in turns. Eight circuits need less than half of the instructions. [Proposal and result](notes/shared-bodies-proposal.md)

### Bit counts and wide division

`$isunknown`, `$countones` and their relatives look like system tasks, and one of them kept its loop in the interpreter. So did a division above 64 bits. Both now run in generated code. [Result](notes/native-functions-proposal.md#division-and-bit-counts)

### Marks for later batches

A level function marks the processes that it wakes, but only while nothing else waited to run. When a flip-flop or the test bench changed a signal, or when other work was waiting, the kernel woke each reader by itself and sorted it into a queue. It now marks the readers in these cases too, for the round of work in which they will run. The order stays the same. [Proposal and result](notes/later-batch-marks-proposal.md)

### Netlists with path delays

A net that feeds a gate or a module path carries drive strengths, and its readers register for changes of the strength. Each change used to look at the readers of all nets of the design, so the work grew with the square of the number of gates. The kernel now keeps a list for each net. For a multiplier of 5,888 cells the processor time fell from 102 s to 18 s, and the gain grows with the netlist.

### Start of large netlists

The preparation of a flat netlist compared every cell with every other one in several places. For 12,000 cells with `specify` blocks, `--dump-sir=1` took 35 s of processor time and now takes 0.5 s.

### Large queues and associative arrays

Each new entry of a queue or an associative array moved the list of all entries to new memory, and each entry that came or went at the front moved all the others by one place. The time for n entries grew with the square of n, so that a memory model of 400,000 words took almost a minute to fill. The list now grows by half when it is full, and keeps room at its front ([#396](https://github.com/kurochan001/kirimasim/issues/396)).

| 100,000 entries, interpreter | Instructions before | After | Change |
| --- | ---: | ---: | ---: |
| `q.push_back` | 4,405 million | 336 million | −92% |
| `q.push_front` | 11,922 million | 335 million | −97% |
| `q.push_back` and `q.pop_front` in turn, on a full queue | 20,098 million | 1,004 million | −95% |
| New keys of an associative array in rising order | 4,837 million | 776 million | −84% |
| The same in falling order | 12,398 million | 819 million | −93% |
| The same in scattered order | 8,637 million | 2,697 million | −69% |

The numbers include the start of the simulator and the filling of the full queue. Entries that go into the middle still moved the shorter side of the list, which is why scattered keys gained less. A [later step](#entries-in-the-middle-of-large-containers) changed that.

### Random values

A call of `randomize()` with more than 16 random bits under constraints chooses its values step by step. At each step it asks whether the constraints can still hold with the variable in one half of its range. Every such question went to the solver Z3, and every call made a new environment for Z3. A constraint on one 32-bit address took dozens of questions and about 3 ms.

Most of these questions are easy, so kirimasim now answers them itself and asks Z3 only when it cannot ([RANDOMIZE_SPEC](spec/RANDOMIZE_SPEC.md#questions-answered-without-the-solver)):

- **Known combinations.** Legal combinations found earlier in the call are kept. One in the wanted range answers yes.
- **Ranges.** Each variable and each part of a constraint has a range of possible values. When a constraint cannot hold within them, the answer is no. The idea of ranges that serve signed and unsigned numbers alike is from a paper that RANDOMIZE_SPEC names.
- **Small changes.** Another value for one variable of a known combination, or a few variables moved as little as needed. Only the rows that read a changed variable are computed again.
- **One environment** for Z3 serves the whole run. It is made at the first question that goes to Z3 (0.7.6). In 0.7.5 every run made it at its start, also a run without `randomize()`, which took about 3 ms.

The values for a seed are the same as before. The tests compare them with the rule of the specification, applied to a list of all combinations.

| Constraint, interpreter | Instructions per call before | After | Before / after |
| --- | ---: | ---: | ---: |
| An address with a length and a size, `addr % (1 << size) == 0` | 455 million | 0.37 million | 1,200 |
| A memory transaction with a queue of 1 to 16 entries | 2,704 million | 1.7 million | 1,600 |
| `a[1:0] == 0`, 32 bits | 68 million | 0.14 million | 490 |
| `a < b; b < 1000`, 32 bits | 113 million | 0.32 million | 350 |
| 50 elements of 16 bits, each `inside {[10:20]}` | 1,050 million | 2.2 million | 480 |
| 20 numbers in rising order | 2,508 million | 13 million | 190 |
| 64 bytes with a given sum | 28,574 million | 149 million | 190 |
| `unique` over 32 bytes | 2,866 million | 29 million | 97 |
| `x > 5`, 16 bits: all combinations are counted, without Z3 | 67 million | 14 million | 4.7 |
| `a * b == 5040`, 16 bits each: most questions still go to Z3 | 158 million | 54 million | 2.9 |

Constraints that ranges say little about, such as products and remainders of several variables, gain least.

**At most 16 random bits (0.7.6).** Such a call needs no questions: it goes through all combinations of values, keeps the legal ones and draws one of them. Four different identifiers of 4 bits, `unique {id}`, have 65,536 combinations, and every call went through them again. A test bench often makes the same call many times, with the same constraints and the same state. kirimasim now keeps the lists of the last calls, 64 at most and 8 MiB in all, each with a description of the constraints and of the values that they read. A call with the same description draws from the kept list. It draws the same random numbers as before and so makes the same choice.

| Test bench, interpreter | Instructions before | After | Before / after |
| --- | ---: | ---: | ---: |
| `random_items` of the [M0 measurements](notes/native-testbench-m0-measurements.md), 1,000 rounds | 34,508 million | 5,384 million | 6.4 |

A call whose constraints read a value that is new each time still makes its list.

### Bins with many values

An array of bins of a fixed size, as `bins page[8] = {[256:65535]}`, shares its values out one by one, as 19.5.1 says. kirimasim kept them that way, as a list of single values, and compared each sample with one after the other. In the bench `coverage_cross` of the [M0 measurements](notes/native-testbench-m0-measurements.md), this one line took 95% of the run.

Two changes make the length of the list matter little:

- **Ranges.** After the values are shared out, the neighbours in a bin become one range again. `page[0]` holds one range and not 8,160 values.
- **A search.** The kernel keeps the ranges of each bin in rising order and finds the one that can hold the sample by halving the list. Bins of scattered values gain from this too. Wildcard patterns and values with x or z are still compared one by one.

| Test bench, interpreter | Instructions before | After | Before / after |
| --- | ---: | ---: | ---: |
| `coverage_cross`: four covergroups with crosses, 20,000 cycles | 81,193 million | 2,677 million | 30 |
| One covergroup with `page[8]`, 5,000 cycles | 21,338 million | 904 million | 24 |
| Odd and even values in arrays of four bins, 2,000 cycles | 6,304 million | 1,116 million | 5.6 |

The bins, their names and their counts are the same as before.

### States of assertions

An attempt of a concurrent assertion is in one state after each clock tick, and a state is a node of a graph. Equal states are one node, so many attempts share the work of a tick. To keep them equal, every step asks whether a state like the new one is known already. An ordered map answered that by comparing the new state with others, field by field: up to 12 of them among 4,096 states. The map also held a copy of every state.

Now a hash of the state leads to the place of its number in a table, and one comparison confirms it. The table holds only the numbers. The same table serves the values of local variables and the states begun with them.

| Test bench, interpreter | Before | After | Change |
| --- | ---: | ---: | ---: |
| `assertion_bus` of the [M0 measurements](notes/native-testbench-m0-measurements.md), 30,000 cycles, instructions | 13,126 million | 10,308 million | −21% |
| The same, memory | 48 MB | 35 MB | −28% |

### Properties of objects

Every read or write of a property starts from a handle: the simulator checks that the object is alive and that its class has the property, and finds the place of the value. Test benches made of classes do this all the time, and four parts of it did more than they had to:

- **The place of a property** was looked for in the list of all properties of the object's class. The properties of a class stand after those of the class it extends, so the place is one addition.
- **A write** copied all words of the property, checked them and copied them back. This is needed only for a property that holds a container. Others are now checked and written in place.
- **A read** went through a list allocated for it, which only handles need.
- **The variables of the running method** were found through the design at each use. The table is now at hand.

| Test bench, interpreter | Instructions before | After | Change |
| --- | ---: | ---: | ---: |
| `class_scoreboard` of the [M0 measurements](notes/native-testbench-m0-measurements.md), 40,000 items | 24,768 million | 19,442 million | −22% |
| `uvm_stream`, 8,000 items, without the start | 26,575 million | 21,516 million | −19% |

### Calls of methods

The interpreter works out once what a run of simple instructions needs, and keeps it in a compact form. This form covered numbers only. The methods of a test bench spend their time on handles, properties and calls of other methods:

- **Handles, strings and virtual interfaces** in variables, the comparison of two handles, and properties of one word are in the compact form too.
- **A call of a method** copied its instruction, to write the chosen method into it. The method is passed beside the instruction now. The call of a constructor is prepared once, before the run.
- **The variables of a method** started from their types at each call. They are now copied from a prepared set. Only the defaults that `--init-values=random` draws are made at each call.
- **The arguments** went through lists, with a check for each kind. If all of them are inputs of one word, they are written straight into the variables of the method.

| Test bench, interpreter | Instructions before | After | Change |
| --- | ---: | ---: | ---: |
| `class_scoreboard`, 40,000 items | 19,410 million | 13,515 million | −30% |
| `uvm_stream`, 8,000 items, without the start | 21,527 million | 14,349 million | −33% |

### Entries in the middle of large containers

A new entry in the middle of a queue, or a new index of an associative array between two others, moved all entries on its shorter side. A sparse memory model that is written at scattered addresses does this all the time ([#437](https://github.com/kurochan001/kirimasim/issues/437)).

- **Blocks:** once an entry would move more than 2,048 others, the list is cut into blocks of up to 1,024 entries. An entry then moves at most half of a block. Smaller lists, and those that are used at their ends only, stay as they were.
- **The search for an index** copied every entry that it looked at, with its value. It now compares the indices where they are.

| Filled, and then read once in order; interpreter | Instructions before | After | Change |
| --- | ---: | ---: | ---: |
| Associative array, 100,000 scattered indices | 4,300 million | 1,893 million | −56% |
| The same with 1,000,000 | 213.8 billion | 19.8 billion | −91% |
| Associative array, 1,000,000 rising indices | 25.1 billion | 17.1 billion | −32% |
| `q.insert` at 100,000 scattered places | 3,061 million | 1,274 million | −58% |
| The same with 1,000,000 | 199.1 billion | 12.5 billion | −94% |

A million scattered indices took 23.9 s of processor time and now take 4.0 s.

## Tried, and not kept or not useful yet

| Idea | What was found |
| --- | --- |
| Run a two-state version while no signal holds X or Z | Not built. `--state=2` never tests for X and Z, and Ibex took only 1.3% fewer instructions and 2.6% less time with it ([count](notes/loop-level-functions-proposal.md#8-the-count-for-trial-s2)) |
| Several threads for one simulation (`--sim-threads`) | It works and is off by default. CVA6 took 211.8 s with one thread and 212.4 s with eight, because the work between two meetings of the threads is too small ([measurements](measurements/2026-12-19/p7-exit/README.md)) |
| `-O3` for generated code | No change on Ibex, 5% fewer instructions on CVA6. The default stays `-O2` ([measurements](notes/release-pgo-proposal.md#1-options-compared)) |
| A just-in-time compiler | Put off. Ibex already runs nearly all of its RTL as C++, and what remained was the work around it |
| Skip flip-flops whose inputs did not change | Counted, not built. On CVA6 91% of the assignments of flip-flops store the value that is already there, but all work on them is only 7% of the time ([count](notes/p15-exit.md#trials-of-ideas-from-other-simulators)) |
| Copy whole words in the kernel's stores above 64 bits | A prototype took 0.2% fewer instructions on CVA6. Not kept |

## How a step is checked

A faster path must give the same result as the reference path. Each step passes these checks before it reaches `main`:

| Check | What it compares |
| --- | --- |
| Three ways to run | The interpreter, generated code, and `--tier-check`, which runs both and compares each write, in four-state and two-state mode |
| Matrix of forms | Every combination of place, form and reader that the step touches |
| Random designs | Thousands of random circuits, whose values and order must agree |
| Mutants | Known mistakes put into the code on purpose. A test must catch each one |
| Processors and circuits | CoreMark on Ibex and CVA6, and 28 small circuits: same output, and no loss beyond the spread |

## What is next

The [P19 proposal](notes/p19-simd-plan.md) asks where SIMD can speed up wide operations and change detection. Its baseline includes the loops the compiler already vectorizes.

P15 is complete. These ideas are left, and need a plan of their own ([exit record](notes/p15-exit.md#what-stays-open)):

- **One body for equal instances.** On CVA6, bodies that differ only in their signals hold 53% of the instructions. Sharing them makes the code smaller and the first compilation shorter.
- **Fewer loads and stores.** Generated code writes every signal back, also those that nobody watches.
- **Groups of logic that share registers.** When several rounds of work of one group wait at the same time, the kernel still wakes the readers of a signal one by one. This is most of the time of a multiplier of 5,888 gates between two registers.
- **Functions that read signals,** and clocks that are bits of a wide signal.

Two-state runs are still far slower than Verilator. [Why, and what would help](notes/two-state-verilator-gap.md) measures the causes and proposes steps. None of them is approved yet.

## Adding a step

Add a step to this page in the commit that makes it, together with the line in the [changelog](../CHANGELOG.md):

1. A row in the table of "At a glance", with the gain that was measured and "Unreleased". The release commit replaces that word with the version.
2. A short section under "The steps": what cost time, what changed, and a link to the note with the measurements.
3. A row in the figure, when Ibex or CVA6 changes by more than 2%.
4. An idea that was dropped goes into "Tried, and not kept", with the number that decided it.
