# P18 M0 measurements: where the time of a test bench goes

[日本語](native-testbench-m0-measurements.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-27. Source: `73ec96ff7`, between 0.7.4 and 0.7.5. This is the result of M0 of the [proposal to run test benches in native code](native-testbench-proposal.md). Nothing in `src/` was changed. Whether to go on is for the maintainer to decide.

## Result

- **The condition for M1 is not met.** It asked that the interpreter take at least half of the time in two of the five test benches. The highest shares are 49% and 47%.
- **The busy code is small.** At most 84 bodies hold 80% of the executed instructions, also in UVM, where 2,684 bodies run. That condition is met.
- **M1 alone would give at most 1.23×,** less than the 1.3× that the plan asks of it.
- **The largest costs are in the kernel.** In one test bench a single line, `bins page[8] = {[256:limit]};`, takes 95% of the time.
- **Recommendation:** make the kernel faster first (K1 to K4 below), then measure again and decide on M1. This was done on 2026-12-28; see [After K1 to K5](#after-k1-to-k5).

[![Stacked bars. The interpreter takes 49% of the UVM stream, 47% of the class scoreboard, 29% of the bus with 50 assertions, 2% of the covergroups and 1% of the random transactions. The rest is objects and strings, the kernel, the choice of random values, and memory.](../diagrams/p18-m0-shares.svg)](../diagrams/p18-m0-shares.svg)

## The five test benches

All are in [`bench/testbench`](../../bench/testbench) and written for this measurement. A plusarg sets the length.

| Test bench | Content | Length | Bodies that ran | Bodies with 80% of the instructions |
| --- | --- | --- | ---: | ---: |
| `uvm_stream` | Sequence, driver, monitor and scoreboard on uvm-core | `+items=45000` | 2,684 | 54 |
| `class_scoreboard` | Generator, mailbox, driver, and a scoreboard with an associative array and queues | `+items=240000` | 34 | 11 |
| `assertion_bus` | 50 concurrent assertions on five bus masters | `+cycles=300000` | 297 | 84 |
| `coverage_cross` | Four covergroups with crosses, sampled on each clock | `+cycles=44000` | 27 | 11 |
| `random_items` | Ten kinds of constrained transactions | `+rounds=5200` | 45 | 2 |

A body is a process, function, task or method, or one evaluation of an assertion. The counts are from shorter runs of the same test benches (16.4, 6.5, 1.5, 15.1 and 20.9 million instructions for the scoreboard, the covergroups, the random transactions, the assertions and UVM).

## Time

Each cell is the median of five samples of 4 s, with the lowest and the highest in brackets. Each run took at least 6 s.

| Test bench | Interpreter | Objects and strings | Kernel | Random values | Memory, copies, other |
| --- | ---: | ---: | ---: | ---: | ---: |
| `uvm_stream` | 48.5% (47.7–49.6) | 24.7% (23.9–26.6) | 5.0% (4.5–5.9) | 7.3% (6.8–7.8) | 14.2% (13.6–14.4) |
| `class_scoreboard` | 47.0% (46.5–47.5) | 26.9% (26.5–28.2) | 10.9% (10.5–11.8) | — | 15.3% (14.0–15.6) |
| `assertion_bus` | 29.2% (27.1–31.1) | 0.1% | 58.4% (57.0–61.4) | — | 11.9% (11.3–12.2) |
| `coverage_cross` | 2.2% (1.8–4.0) | — | 97.1% (94.9–97.7) | — | 0.6% (0.5–1.4) |
| `random_items` | 1.0% (0.8–1.4) | 0.3% | 0.1% | 98.4% (97.7–98.6) | 0.3% |

`--tier=native` gave the same output as the VM, in about the same time: these parts of a test bench stay on the VM today.

**What the large parts are**

- **Covergroups:** `page[8]` shares 61,184 values out to eight bins. Each sample compares its value with the stored values one after the other. With one bin for the whole range, `bins page = {[256:limit]};`, 5,000 cycles take 0.66 instead of 21.2 billion host instructions, 32 times fewer.
- **Random values:** with at most 16 random bits, every legal combination is listed for each call. Listing takes 41% of the run and computing the constraints 36%.
- **Assertions:** the engine finds the states of its properties in ordered maps. The comparisons and searches in these maps take 23% of the run.
- **Objects:** going from a handle to a property takes 15% in the UVM stream and 14% in the scoreboard.

## The most that each milestone can gain

The bound assumes that the interpreter's time for the bodies of a milestone falls to nothing, and that every instruction costs the same. The real gain is smaller.

| Test bench | M1: bodies of plain operations, properties and calls | M1 and M2: also containers, strings and formatting | All of the interpreter |
| --- | ---: | ---: | ---: |
| `uvm_stream` | 1.23× (39% of the instructions) | 1.63× (80%) | 1.94× |
| `class_scoreboard` | 1.23× (40%) | 1.26× (44%) | 1.89× |
| `assertion_bus` | 1.23× (65%) | 1.26× (71%) | 1.41× |
| `coverage_cross` | 1.01× (32%) | 1.01× (32%) | 1.02× |
| `random_items` | 1.00× (17%) | 1.01× (52%) | 1.01× |

The rest of the interpreter's work is in bodies that wait, fork, use a mailbox or assign with `<=`. Generated code could also reach a property in fewer steps than the kernel's functions do. That saving is not in the table, and the interpreter could have it too.

**M3** (covergroup sampling and assertions in generated code) would gain little: the time is in the kernel, which generated code calls as the interpreter does.

## Build time

| Functions of about 90 SIR instructions | First run | Later runs, from the cache |
| ---: | ---: | ---: |
| 50 | 1.9 s | 0.06 s |
| 200 | 5.9 s | 0.10 s |
| 1,000 | 28 s | 0.32 s |

A function costs about 25 ms of compiler time. The 54 busiest bodies of the UVM stream would take about 1.5 s once. Plain functions stand in for methods here, which cannot be generated yet.

## Recommendation: the kernel first

| Step | Change | Most it can gain | On |
| --- | --- | ---: | --- |
| **K1** | Keep consecutive values of a bin as one range, and search the ranges in order | 19× | `coverage_cross` |
| **K2** | Reuse the list of legal combinations, or compute constraints faster, for calls with at most 16 random bits | 4.3× | `random_items` |
| **K3** | Give the states of a property fixed numbers in place of ordered maps | 1.3× | `assertion_bus` |
| **K4** | Fewer steps from a handle to a property | 1.2× | `uvm_stream`, `class_scoreboard` |

These steps change no results, no SIR and no specification, help on both tiers, and need no build time. After them the interpreter's share is larger, so M1 may then meet its condition. The same five test benches will show it.

## After K1 to K5

K1 to K4 were made on 2026-12-28, and after them a fifth step in the interpreter itself:

- **K5:** the interpreter already kept runs of simple instructions on numbers in a compact form. Handles, strings and properties are in it now, and a call of a method copies less.

[SPEEDUPS](../SPEEDUPS.md) describes each step. The output of the five test benches did not change.

| Test bench | Length | Instructions of 0.7.5 | After K4 | After K5 | Change since 0.7.5 |
| --- | --- | ---: | ---: | ---: | ---: |
| `coverage_cross` | `+cycles=20000` | 81.3 billion | 2.6 billion | 2.5 billion | −97% |
| `random_items` | `+rounds=1000` | 34.4 billion | 5.2 billion | 5.1 billion | −85% |
| `class_scoreboard` | `+items=40000` | 24.8 billion | 19.4 billion | 13.5 billion | −45% |
| `assertion_bus` | `+cycles=30000` | 13.0 billion | 10.2 billion | 10.2 billion | −22% |
| `uvm_stream` | `+items=8000`, without the start | 26.6 billion | 21.5 billion | 14.3 billion | −46% |

| Test bench | Interpreter's share in 0.7.5 | After K4 (lowest–highest) | After K5 (lowest–highest) |
| --- | ---: | ---: | ---: |
| `coverage_cross` | 2% | 46% (45–47) | 46% (43–47) |
| `random_items` | 1% | 5% (4–6) | 4% (4–5) |
| `class_scoreboard` | 47% | 55% (54–58) | 55% (54–56) |
| `assertion_bus` | 29% | 38% (37–39) | 38% (38–38) |
| `uvm_stream` | 49% | 55% (54–56) | 58% (57–60) |

- **The two test benches made of classes take 45% fewer instructions**, about 1.8 times less work. The aim of M1 is 1.3×. This gain needs no compiler and no build time, and holds on both tiers.
- **The condition for M1 is met now:** the interpreter has more than half of the time in these two. It stays above half because the work around it shrank as well.
- **The aim of M1 cannot be reached by M1 alone.** With these shares it gives at most 1.28× on `class_scoreboard` and 1.29× on `uvm_stream`. M1 and M2 together give at most 1.32× and 1.85×.
- **All of the interpreter** is worth at most 2.2× and 2.4×. Much of it runs bodies that wait, fork or use a mailbox, which neither M1 nor M2 covers.

**Recommendation now:** do not start M1 yet, and go on with K5's way first: containers, strings and calls with outputs still take the long path. How much this gains is not confirmed. In `class_scoreboard` no single kind of instruction stands out any more, so each further step will gain less than K5 did. Then measure again. M1 is worth a new look when the compact form has no more to give. *The maintainer decided on 2026-12-28 not to start M1 yet.*

The shares are the median of three samples of 4 s for each test bench, one at a time, while other work kept the machine busy. The bounds use the instruction counts of the table above, and assume that every instruction costs the same.

## How it was measured

- **Machine:** Apple M5 Max, 18 cores, macOS. Two or three test benches ran at once. In the last two of the five rounds other work kept the machine busy; their shares agree with the first three.
- **Build:** the `release` preset, without a profile and ThinLTO.
- **Shares:** `sample` of macOS on the simulation thread, counted by the function at the top of the stack. Everything called by `randomize()` counts as random values.
- **Counts:** a build that counts each executed instruction by body, which is not committed.
- **UVM:** uvm-core 2020.3.1 (`78c06547`) with `+define+UVM_NO_DPI`. The proposal named 2020.3.2.

```sh
kirimasim bench/testbench/class_scoreboard.sv +items=240000
kirimasim --timescale=1ns/1ns +define+UVM_NO_DPI +incdir+$UVM/src \
  $UVM/src/uvm_pkg.sv bench/testbench/uvm_stream.sv --top uvm_stream +items=45000
```

## Not confirmed

- The shares on Linux and with GCC.
- The shares with the released macOS executable, which is built with a profile.
- The time to compile a generated class method.
- How other simulators spend the time of the same test benches.
