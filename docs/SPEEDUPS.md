# How kirimasim became faster

[日本語](SPEEDUPS.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

This page collects what was done for simulation speed: what cost time, what changed, how much it gained and since which version. Each entry links to its detailed note. The page grows with [each step](#adding-a-step). Speeds against other simulators are in [Performance measurements](BENCHMARKS.md).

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
| [Feedback loops, arrays and calls](#feedback-loops-arrays-and-calls) in level functions | Ibex 22% fewer instructions, CVA6 4% | Unreleased |
| [Flip-flops](#flip-flops) in level functions | Ibex 62% fewer, CVA6 3% | Unreleased |
| [Clocks that others wait for too](#clocks-that-others-wait-for-too) | 55% fewer on a circuit with 1,024 registers | Unreleased |
| [Local variables, loops, wide values](#local-variables-loops-wide-values) in generated code | CVA6 39% fewer | Unreleased |
| [`unique case` and `casez`](#unique-case-and-casez) in generated code | CVA6 40% fewer | Unreleased |
| [Parts of local variables](#parts-of-local-variables) | CVA6 6% fewer | Unreleased |
| [Wide signals and arrays](#wide-signals-and-arrays) | CVA6 27% fewer, Ibex 4% | Unreleased |
| [Functions](#functions) in generated code | CVA6 11% fewer | Unreleased |
| [Loops of the test bench](#loops-of-the-test-bench) in generated code | 35% fewer over 28 small circuits, up to 86% | Unreleased |
| [Bit counts and wide division](#bit-counts-and-wide-division) in generated code | 14% fewer over the 28 circuits, up to 83% | Unreleased |
| [Marks for later batches](#marks-for-later-batches) | Ibex 11% fewer | Unreleased |
| [Netlists with path delays](#netlists-with-path-delays) | 94% fewer for a multiplier of 5,888 cells | Unreleased |
| [Start of large netlists](#start-of-large-netlists) | 35 s became 0.5 s for 12,000 cells | Unreleased |

"Unreleased" is on `main` and not yet in a release. Every step of the table adds to the ones above it, and each gain is against the state just before the step.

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

On Ibex, a small processor, about 340 processes run in each clock cycle. In December 2026 the box "run one process" took less than a fifth of the time, and the four boxes around it took the rest. This gives the two directions of all the steps below:

1. **Make each box cheaper.** Run generated C++ instead of the interpreter, and find waiting processes from tables.
2. **Go around the circle less often.** One turn handles many processes, when nobody can see the difference.

The second direction has one strict condition: output, order, waveforms and counters stay as the standard and the reference path give them. A monitor, a waveform, a `force` or a VPI callback sends the signals it touches back to the ordinary path.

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

## Tried, and not kept or not useful yet

| Idea | What was found |
| --- | --- |
| Run a two-state version while no signal holds X or Z | Not built. `--state=2` never tests for X and Z, and Ibex took only 1.3% fewer instructions and 2.6% less time with it ([count](notes/loop-level-functions-proposal.md#8-the-count-for-trial-s2)) |
| Several threads for one simulation (`--sim-threads`) | It works and is off by default. CVA6 took 211.8 s with one thread and 212.4 s with eight, because the work between two meetings of the threads is too small ([measurements](measurements/2026-12-19/p7-exit/README.md)) |
| `-O3` for generated code | No change on Ibex, 5% fewer instructions on CVA6. The default stays `-O2` ([measurements](notes/release-pgo-proposal.md#1-options-compared)) |
| A just-in-time compiler | Put off. Ibex already runs nearly all of its RTL as C++, and what remained was the work around it |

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

- **Groups of logic that share registers.** When several rounds of work of one group wait at the same time, the kernel still wakes the readers of a signal one by one. This is most of the time of a multiplier of 5,888 gates between two registers.
- **Functions that read signals,** and clocks that are bits of a wide signal.
- **Groups with one test for several processes,** and shared code for equal instances ([plan](notes/p15-fewer-events-plan.md)).

## Adding a step

Add a step to this page in the commit that makes it, together with the line in the [changelog](../CHANGELOG.md):

1. A row in the table of "At a glance", with the gain that was measured and "Unreleased". The release commit replaces that word with the version.
2. A short section under "The steps": what cost time, what changed, and a link to the note with the measurements.
3. A row in the figure, when Ibex or CVA6 changes by more than 2%.
4. An idea that was dropped goes into "Tried, and not kept", with the number that decided it.
