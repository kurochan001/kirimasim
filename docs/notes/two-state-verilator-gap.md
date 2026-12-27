# Why two-state runs are slower than Verilator, and what would help

[日本語](two-state-verilator-gap.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-27. Status: **analysis and proposals. Nothing here is approved or built.** Measured at `858e720d`, which is 0.7.4 with later fixes. It continues the [exit record of P15](p15-exit.md#what-stays-open).

## Summary

- **The gap.** On Ibex with CoreMark, `--state=2 --tier=native` takes 81,604 host instructions per simulated cycle when clang compiles the generated code, and 125,506 with GCC, which is what the default `c++` usually is on Linux. Verilator 5.054 takes 5,314. In time that is 16 and 20 times as long.
- **X and Z are not the reason.** Against `--state=4`, `--state=2` saves at most 12%, usually less than 5%, and on some circuits it takes up to 5% more. It is the same machine with the unknown bits held at 0.
- **The reason is the path around the logic.** With clang, 32% of the instructions are in generated code. Most of the rest goes into deciding what runs next, and into storing and counting. Each separate piece of logic between registers is an event of its own, and one round of such a piece costs about 1,400 instructions, even for a single addition.
- **The design data is good enough.** A prototype that turns the same SIR into one function per clock edge, in a fixed order, takes 4,280 to 7,498 instructions per cycle.
- **What to do.** Small changes, tried together in a scratch build, bring Ibex to 41,909 instructions. That is half of today's number with clang and a third of GCC's, and still 8 times Verilator's. Getting near Verilator needs the fixed order: a closed clocked region that runs as one function, with today's event path as the fallback.

**Until something changes:** on Linux, `--cxx=clang++` takes 35% fewer instructions than the default on Ibex, and about 20% less time.

[![Ibex takes 125,506 host instructions per cycle with GCC and 81,604 with clang. Scratch builds reach 41,909. A static model of the same design reaches 4,381, and Verilator 5,314.](../diagrams/two-state-gap-ladder.svg)](../diagrams/two-state-gap-ladder.svg)

## 1. How it was measured

| Item | Value |
| --- | --- |
| Host | Virtual machine with 2 CPUs, Intel Xeon at 2.1 GHz (x86-64), Ubuntu 24.04.5 |
| kirimasim | Release build with GCC 13.3.0, without Z3, no profile. The 0.7.4 archive for Linux gives the same count within 0.02% |
| Compilers of generated code | GCC 13.3.0 and clang 18.1.3, both with kirimasim's own options (`-O2`) |
| Verilator | 5.054, `--binary --timing --threads 1`. With `-O3 --x-assign fast --x-initial fast` it takes 4,720 instructions |
| Ibex | The case `ibex_coremark` of [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench), one iteration, 1,132,143 cycles |
| Counting | Instructions counted by Valgrind 3.22, as the difference between a run of 20,000 and one of 60,000 cycles, so start-up is left out |

All runs of kirimasim, of the scratch builds and of the prototype went to the end of CoreMark and gave the five CRCs that it expects. With the rewritten test bench of T6 and in the prototype, the run ends one cycle later.

The numbers are not comparable with those of the [benchmark page](../BENCHMARKS.md#ibex-0-7-4), which come from an Apple M5 Max and another firmware build. The ratios are close: there kirimasim takes 13.7 times as long as Verilator, here 16 times with clang.

**Clean room.** Verilator was built and run, and its instructions were counted by function name. Neither its source nor the C++ that it writes was opened. The ideas below come from kirimasim's own profiles and from the public documents that the [list of ideas](verilator-optimization-ideas.md) names.

## 2. How large the gap is

### Ibex

| Run | Instructions per cycle | Against Verilator | Seconds, one iteration |
| --- | ---: | ---: | ---: |
| kirimasim, four states, GCC | 134,773 | 25.4× | |
| kirimasim, two states, GCC | 125,506 | 23.6× | 15.0 |
| kirimasim, two states, clang | 81,604 | 15.4× | 12.0 |
| Verilator 5.054 | 5,314 | 1 | 0.77 |

The seconds are medians of seven runs. The host is shared and the times spread widely (10.1 to 14.7 s with clang), so this note argues with instruction counts.

XuanTie E902 from RTLMeter (test `memcpy`, clang) shows the same picture: 768,526 instructions per cycle against 34,125 for Verilator, or 22.5×. With all logic in one island it is 678,800 (−12%).

### Small circuits

These circuits use a few operations in different arrangements. All of them give the same result as Verilator.

[![Seven small circuits. A clock alone takes 2.6 times Verilator's instructions, 64 registers 5.4 times, 64 small cones 56 times, and the same cones behind four levels of modules 180 times.](../diagrams/two-state-gap-circuits.svg)](../diagrams/two-state-gap-circuits.svg)

| Circuit | kirimasim | One island for all logic (scratch) | Verilator |
| --- | ---: | ---: | ---: |
| `clk`, a clock and a cycle counter | 8,160 | 8,165 | 3,128 |
| `idle`, 64 registers that are not enabled | 13,475 | 11,071 | 3,143 |
| `idle`, 512 registers that are not enabled | 26,529 | 18,917 | 3,143 |
| `regs`, 64 registers in a ring | 17,577 | 17,577 | 3,258 |
| `regs`, 512 registers in a ring | 72,322 | 72,397 | 4,156 |
| `chain`, 64 assignments in a row | 33,773 | 33,776 | 3,267 |
| `chain`, 512 assignments in a row | 194,649 | 194,623 | 4,163 |
| `fsm`, 64 state machines, two processes each | 186,711 | 56,159 | 6,388 |
| `fsm`, 512 state machines, two processes each | 1,421,784 | 381,370 | 27,355 |
| `cones`, 64 cones of one addition | 189,803 | 30,723 | 3,387 |
| `cones`, 512 cones of one addition | 1,454,555 | 178,269 | 5,179 |
| `port`, 64 such cones with their logic four modules deep | 609,917 | 42,945 | 3,387 |
| `port`, 512 such cones with their logic four modules deep | 4,791,471 | 275,858 | 5,179 |

- **A cycle in which nothing happens** costs 8,160 instructions against 3,128.
- **Another register** costs about 122 instructions per cycle against 2.
- **Another assignment in a chain** costs about 360 against 2.
- **Another cone** costs about 2,800 against 4, and about 9,300 when its logic is four modules deep.

The 28 daily circuits show the same. On the 25 whose two-state result can be compared, the geometric mean is 12.7 times Verilator's instructions.

| Group | Examples, against Verilator | Where kirimasim's instructions go |
| --- | --- | --- |
| Logic in many small pieces | `hierarchy_fanout` 126×, `gate_udp` 39× | 86–90% in the kernel |
| Loops in procedures | `memory_scatter` 73×, `large_memory` 45×, `casez_struct` 28× | 72–73% in writing variables |
| Functions, queues, strings | `func_call` 504×, `dyn_queue` 46×, `string_fmt` 18× | 68–86% in the VM |
| Clocked logic | `large_hierarchy` 19×, `stream_pipeline` 16×, `bus_fabric` 5× | 47–52% in writes and wake-ups for the first two |
| Mostly waits and events | `event_fanout` 1.1×, `clock_domains` 1.8×, `proc_wait` 2.6× | Verilator is slow here too |

## 3. The causes

### 3.1 Every separate piece of logic is an event

[An island](../spec/CODEGEN_SPEC.md#dependency-graph-islands-and-level-order) is a connected part of the dependency graph. Logic between two registers connects to nothing else, as a nonblocking assignment makes no edge. A design with 64 such cones has 64 islands for them. After the clock edge each one is woken, queued, taken out of the queue and set up on its own:

```mermaid
flowchart LR
    reg["A register<br/>gets a value"] --> store["Compare, store,<br/>count"]
    store --> wake["Find the reader,<br/>wake it"]
    wake --> queue["Queue an<br/>Active event"]
    queue --> batch["Take the event,<br/>set up the island"]
    batch --> body["One addition"]
    body --> store2["Compare, store,<br/>count, wake"]
```

In the circuit `cones` with 64 cones, generated code is 3.4% of all instructions. With more cones, each further batch adds 1,412 instructions, its share of the registers included. Behind module ports it is 1,333. An island with fewer than eight members in level functions also cannot use [marks for a later batch](later-batch-marks-proposal.md#3-small-islands), so its second level waits for a batch of its own.

Ibex has one large cone and is hurt less: 6.7 batches per cycle, with 40 islands.

### 3.2 The general path costs more than the logic

Profile of Ibex with clang, instructions per cycle:

| Part | Instructions | Share |
| --- | ---: | ---: |
| Generated code | 25,900 | 32% |
| Kernel and VM | 50,800 | 63% |
| Counting bits for the logical counters (`__popcountdi2`) | 3,760 | 5% |

A cycle makes 255 evaluations of processes in about 44 calls of level functions, so one call has 5.8 processes to share its set-up among. The bits counted in the last row feed `island.member_evals` and `wait.subscriptions`, which nobody reads in an ordinary run. On x86-64 without `-mpopcnt` each count is a library call. On arm64 it is an instruction, so this row should be smaller there (not confirmed).

### 3.3 Two-state mode runs on four-state storage

`--state=2` keeps [both words of each signal](../spec/CODEGEN_SPEC.md#two-version-switching), with the unknown word at 0. Generated code still

- reads, compares and writes the word that is always 0;
- looks up the address of each signal in two tables;
- stores every result in memory, also those that no other process or observer reads;
- keeps copies from port to port as processes. Of the 803 combinational processes of Ibex, 259 only copy a signal and 154 give a constant.

### 3.4 GCC does not inline the helpers

The generated file defines `load`, `select_bits` and `narrow` as plain functions. clang inlines them and GCC does not: 905 calls of `load` per cycle take 27,100 instructions. With the helpers forced inline, GCC falls from 125,506 to 83,923 instructions, close to clang.

### 3.5 The test bench runs on the VM

A clocked process with `$display` or `$finish` in it stays out of the islands ([`system-task`](../spec/CODEGEN_SPEC.md#candidates-and-reasons)), even when the call is reached once in a run. A `for` loop over a module-level `integer` is not generated either. In the test bench of Ibex these two forms cost 5,580 instructions per cycle (7%).

### 3.6 What is not the cause

| Suspect | Finding |
| --- | --- |
| Arithmetic on X and Z | Two states take 7% fewer instructions than four on Ibex with GCC. On the small and daily circuits the difference is between 12% fewer and 5% more |
| Too many evaluations | Ibex evaluates 255 processes per cycle, a third of its logic. 55% of them change something |
| False feedback loops | Splitting the two processes behind the one loop of Ibex gains 1.1% today. A fixed order needs it, see section 4 |
| `-O2` instead of `-O3` | [No change on Ibex](../SPEEDUPS.md#tried-and-not-kept-or-not-useful-yet) |

## 4. How far the same design data can go

To see whether SIR itself limits the speed, a prototype reads the text of `--dump-sir=0` and writes one C++ function per clock edge. It evaluates the logic in one fixed order, includes the clock gate of Ibex, and applies the nonblocking assignments directly. It knows no X or Z, no observers and no events. Its main loop in C++ replaces the clock and the `initial` block.

| Prototype, GCC `-O2` | Instructions per cycle | Seconds |
| --- | ---: | ---: |
| Two words per signal, each store compared and counted, one call per process | 20,989 | 4.2 |
| Two words, plain stores | 10,229 | |
| One word, each store compared and counted | 11,527 | |
| One word, plain stores | 7,498 | |
| and the feedback loop opened | 5,604 | 0.62 |
| and signals that nobody watches in variables | 4,381 | 0.41 |
| and registers and logic in one function | 4,280 | 0.42 |

Three points follow:

- **SIR is not the limit.** Verilator's 5,314 contain about 2,900 for its clock and waits, by function name. So its logic, about 2,400, is still lighter than the prototype's, but the distance is a factor of 2 and not 15.
- **Running only what changed is cheap when the test is cheap.** With one mark per process and compared stores, the prototype evaluates 211 processes per cycle and takes 7,050 instructions. In groups of 4 it takes 7,030, and in groups of 16 it takes 7,304. The event-driven way of working is not the problem. The cost of one event is.
- **This corrects an estimate of P15.** The [exit record](p15-exit.md#why-r4) expected 37,000 to 45,000 instructions to remain in generated code and its stores without any kernel work. Most of that is the bookkeeping inside the generated functions, which a fixed order does not need.

## 5. Countermeasures

### 5.1 Small steps on today's path

Effects are on Ibex. "Scratch" means that the change was made in a copy and not in the repository.

| | Change | Measured effect | Specification |
| --- | --- | --- | --- |
| T1 | Mark the helpers of the generated file, stores included, `always_inline` | GCC: 125,506 → 81,737 (−35%). clang, after T4: 67,254 → 61,672 (−8%) | No change |
| T2 | Read and write only the value word in `--state=2`, with storage as it is | After T1, GCC: 81,737 → 76,790 (−6%). clang: 61,672 → 58,456 (−5%) | No change. It relies on today's rule that X and Z are normalized to 0 |
| T3 | Write the addresses of signals into the generated code | After T2, GCC: 76,790 → 74,593 (−3%). clang: 58,456 → 56,878 (−3%) | RUNTIME_ABI: the layout becomes part of the contract |
| T4 | Put all zero-delay logic into one island | clang: 81,604 → 67,254 (−18%). `hierarchy_fanout` −82%, `cones` −84%, `port` −93% | CODEGEN_SPEC: "An island is made for each connected component" |
| T5 | Count only when `--stats=json` or a report asks | clang, after T4: 67,254 → 61,350 (−9%). A `popcnt` instruction alone gives −6% | PERFORMANCE 3.1: "always counted, in every build". The instruction alone needs no change, but the x86-64 baseline lacks it, so the kernel has to test the CPU |
| T6 | Generate clocked processes with a system task on a rare path, and loops over module variables | clang: 81,604 → 76,022 (−7%), measured by rewriting the test bench | CODEGEN_SPEC: the reason `system-task` |
| T7 | Store variables that nobody watches directly, in procedures too | `memory_scatter` 2,198 → 524, `casez_struct` 1,148 → 288, `large_memory` 94,654 → 22,752 (hand-edited code) | The rule for direct stores, today for level functions |

T1 to T6 together, with a shorter sweep over the levels and the loop of Ibex opened, take 41,909 instructions with clang (−49%).

**First check of T4.** 9,229 tests of `tests/suite` gave the same verdict with one island for all logic as without it. They cover `sched`, `cont`, `gen` and `smoke` in full and a random part of the rest, on the VM in four-state mode. Ten constraint tests fail in both builds, which have no solver. The daily and the small circuits print the same results too. Native mode in the suite, `--tier-check` and the tests outside `tests/suite` were not run with it.

### 5.2 The step that closes the gap: a fixed order for a closed region

**Proposal.** `analysis` finds a region that is closed at a clock edge: registers, the logic between them, and clock gates and derived clocks inside it. `codegen` writes one function for each edge of the clock. The function computes the new values of the registers, stores them, and evaluates the logic once in its fixed order, without waking or queueing anything.

- **The event path stays the reference and the fallback.** The function runs only when nothing can see the difference. With VPI, `force`, coverage or race exploration, the region takes today's path. A signal in a waveform, in a monitor or read by an outside process stays in memory, and its changes are reported at the end of the function.
- **Clock gates belong to the region.** The [count of P15 M0](p15-m0-measurements.md#the-four-censuses) found no closed time slot on Ibex, because the clock gate came first in 866,396 of 866,397. The [single entry of P15 M2](../spec/SCHEDULER_SPEC.md#one-generated-entry-for-a-closed-clock-domain-p15-m2) already asks to include gates. It handles up to 65 copies and is not used on Ibex.
- **Processes are split by output first.** An `always @*` that writes 26 signals makes loops that are not in the hardware. Opening the loop took 25% off the prototype.
- **Signals that nobody watches become variables** (F6 of P15), another 22%.
- **Large regions are cut into groups**, each with one mark that says whether an input changed. On Ibex the marks cost more than they save (7,030 against 5,604 instructions). In a larger design with idle parts they should pay (not measured). The size also has to respect the compiler: XuanTie E902 already makes 24 MB of C++ today.

**Expected result (estimate, not measured):** about 13,000 instructions per cycle on Ibex, or 2.5 times Verilator's. The region takes 4,400 to 5,600 of it. The rest is the fixed cost of a cycle, 8,160 in the circuit with only a clock. That is about rung R4 of the [ladder](p4-onward-review-2026-11-29.md#ladder). Going lower needs a lighter clock and time step.

**What the specifications would have to allow:**

| Rule today | Needed |
| --- | --- |
| "No slot is removed or merged: every slot keeps its storage" (CODEGEN_SPEC) | A signal without observers may have no storage in the fast form |
| "Four-state declarations retain their two-plane storage" (CODEGEN_SPEC) | One word per signal in `--state=2` (F5). Optional, as T2 already leaves the second word alone |
| "Counters are always counted, in every build" (PERFORMANCE 3.1) | Evaluations and writes inside a region are not counted, or a separate mode counts them |
| The order of evaluation and the values that a time slot passes through are equal on both tiers (CODEGEN_SPEC) | Equal values when the region ends. Glitches inside it are not visible |

## 6. Suggested order

| Step | Content | Judge by | Decision needed |
| --- | --- | --- | --- |
| 1 | T1 and T2, and the bit counts of T5 with an instruction | Ibex below 80,000 with GCC on Linux. No change of output or counters | None |
| 2 | T4, then T7 | `cones` and `port` at a sixth or less. No daily circuit loses more than 1% | The rule for islands, and the order that outside processes see |
| 3 | T5 and T6 | Ibex near 45,000 with clang | The meaning of the counters |
| 4 | Count closed regions with clock gates on Ibex, CVA6 and the XuanTie cores, without building anything | At least 75% of evaluations in closed edges, the threshold of the [earlier count](p4-region-censuses-proposal.md) | None |
| 5 | A proposal for the fixed order, with a prototype in kirimasim on Ibex | At most 14,000 instructions. The same output, waveforms and exit status as the event path | The four rules above, and a phase of its own |

Except for T2, steps 1 to 3 do not depend on two-state mode. Step 5 is the one that decides how close to Verilator `--state=2` can come. S4 of P15 (one body for equal instances) stays useful beside it, as it makes the generated code of large designs smaller.

## 7. Risks and checks

- **Order.** One island for all logic changes when an outside process runs between two cones. The standard allows both orders, but tests with fixed output may see it. `--race-check` must keep the small islands, or it explores fewer orders.
- **The unknown word in two-state mode.** A check in the generated stores found it at 0 for 60,000 cycles of Ibex. Writes through DPI-C, VPI, `force` and `$readmemh` have to be tested before T2.
- **`--tier-check`** compares each write. A region needs a second form of the check: the state after each edge against the event path.
- **Matrix and mutants** as for the steps of P15: place, form and observer, with a mutant for each condition that sends a region to the event path.

## 8. Not confirmed

| Open point | How to check |
| --- | --- |
| The effect of each step on macOS and arm64, where clang is the default and counting bits is one instruction | Repeat T1 to T6 on the measuring host |
| CVA6. It was not run here. The record of P15 has 757,262 instructions per cycle and 2.0% of Verilator's speed | The same profile and scratch builds on CVA6 |
| How much of a large design with several clocks is closed at an edge | Step 4 |
| The size and compile time of a region as large as CVA6 | Prototype with groups of several sizes |
| Whether instructions predict time as well for the fixed order, whose code is one long run without loops | Hardware counters on the measuring host. This virtual machine has none |

## 9. Questions for the maintainer

1. Shall step 1 start now? **Recommended: yes.** It changes no rule and is worth a third of the instructions for Linux users.
2. May all zero-delay logic form one island (T4)? **Recommended: yes**, with the small islands kept for `--race-check`.
3. May the counters be off unless `--stats=json` or a report asks (T5)? **Recommended: decide it together with step 5**, which needs the same decision. Until then the cheaper instruction gives most of the gain.
4. Shall the fixed order become a phase of its own after step 4? **Recommended: yes, if the count shows that most evaluations are in closed edges.**

[Values](../measurements/2026-12-27/two-state-gap.json). The prototype and the scratch builds are not in the repository.
