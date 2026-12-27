# Test benches in native code — proposal

[日本語](native-testbench-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-27. Base `df62559e1`. Status: **phase P18; the maintainer approved M0, the measurement alone, on 2026-12-27.** M1 and the later milestones are an outline and not approved; each comes back as its own proposal once M0 has shown where the time goes. This note changes nothing in the code or in `docs/spec/`.

## Summary

- **Goal:** run the busy bodies of a test bench as generated C++ (tier 2), so that the whole run takes less time. The results stay those of the VM.
- **What is missing:** class methods and the 142 operations without native code, among them objects, queues, strings and formatting.
- **What a first look says:** native code can shorten a class-based test bench by a factor of about 1.5 to 3 at most, because a third to two thirds of its time is in the kernel, which generated code calls too.
- **What is slower than all of that:** one `randomize()` with a constraint on a 32-bit variable takes about 3 ms. That is not a matter of native code. It has since been done apart from this proposal (see "The solver" below).

## What runs in native code today

| Body | Today |
| --- | --- |
| Members of static islands, and processes with a fixed sensitivity list | Native |
| `initial`, `always` and fork branches | Mixed since 0.7.4: each basic block runs in native code or on the VM. A block with one unsupported operation goes to the VM as a whole ([rules](../spec/CODEGEN_SPEC.md#ordinary-bodies-that-wait-in-generated-code-pillar-1)) |
| Functions and tasks that never wait | Native when they are automatic, belong to no class, name no signal, and use only integral values without unpacked arrays ([rules](../spec/CODEGEN_SPEC.md#functions-p15-m3)) |
| Class methods, functions that name signals, tasks that wait | VM |
| Processes that call imported C functions | VM |

SIR has 209 operations, and the generator handles 67. The other 142 include all of these:

- **Classes:** objects and their properties, method calls, casts, `randomize`
- **Containers:** queues, dynamic arrays and associative arrays
- **Strings and formatting:** `syscall`, `builtin`, `pattern.format`
- **Processes:** fork, `disable`, mailboxes, semaphores, `process`
- **References, reals and strengths**

## A first look

One small test bench, with one part switched on at a time, ran on an Apple M5 Max in a release build. Other work ran on the machine, so the figures only aim M0. The shares come from sampling the running thread for 3 s.

| Part | VM (s) | Native (s) | Interpreter | Kernel, memory, library | Most that native code can gain |
| --- | --- | --- | --- | --- | --- |
| Arithmetic in a function | 0.65 | 0.02 | 97% | 3% | Already native: about 30× |
| Queue | 0.75 | 0.76 | 69% | 31% | 3.2× |
| Covergroup sampling | 0.61 | 0.61 | 66% | 34% | 2.9× |
| `$sformatf` and strings | 0.75 | 0.76 | 50% | 50% | 2.0× |
| Virtual method and properties | 1.28 | 1.43 | 49% | 51% | 2.0× |
| Associative array | 0.53 | 0.54 | 39% | 61% | 1.6× |
| One concurrent assertion | 0.66 | 0.59 | 39% | 61% | 1.6× |
| Items, scoreboard and queue together | 1.37 | 1.41 | 36% | 64% | 1.6× |
| `randomize()`, 1,000 calls | 3.57 | 3.60 | 0% | 100% | None |

The last column assumes that the interpreter's share falls to nothing. The real gain is smaller.

**The solver.** With `addr[1:0] == 0` on a 32-bit `addr`, 500 calls take 1.6 s. With a constraint on a 4-bit variable alone they take no measurable time. Above 16 constrained random bits a call goes to Z3, makes a new Z3 context, and asks it again and again while it chooses the value. Version 0.7.4 behaves the same.

*Since then (same day, released in 0.7.5):* most questions are answered without Z3, one Z3 context serves the whole run, and the values for a seed stay the same ([SPEEDUPS](../SPEEDUPS.md#random-values)). The 1,000 calls of the table take 0.01 s instead of 3.57 s.

**UVM.** Running `SpiSimpleFd64BitsTest` of `spi_avip` from saved SIR takes 0.34 s on the VM and 0.59 s with `--tier=native`: building the native code costs more than it saves. The VM runs 7.8 million instructions, 6.7 million of them also in the base test, which sends nothing. The design has 10,215 subroutines, so generating all of them is out of the question.

**Earlier work.** P7 already made UVM runs faster by other means ([W1–W5](p7-uvm-baseline.md)): fewer collections, tables, lowering and saved SIR. Native code for classes was not part of it, and nothing here repeats it.

## Milestones

| | Content | Goes on when |
| --- | --- | --- |
| **M0** | Measure long test benches: time by operation, by kernel function and by subroutine | The interpreter has at least half of the time in two of the five test benches, and at most 200 subroutines hold 80% of that time |
| M1 | Choose the busy subroutines, and generate methods and functions that read and write properties and signals, with direct and virtual calls | Same results, and at least 1.3× on the class-based test bench with the build time included |
| M2 | Call the kernel for a single unsupported operation, so that its block stays native: queues, dynamic and associative arrays, strings, formatting | Same results, and at least 1.3× more on two test benches |
| M3 | Covergroup sampling and assertions | Only if M0 shows a large share |

The choice of busy subroutines is in M1, not at the end, because of the 10,215 subroutines above. How to choose is open: a count from an earlier run (as the profile of a compiler), or a count at the start of the same run.

**Left out:** special treatment of UVM or any other library by its names, which the project's rules forbid, and constraint solving, which is question 3.

## M0 in detail

**Test benches.** Each runs for at least 5 s on the VM, and its length is a plusarg.

| Test bench | Source |
| --- | --- |
| UVM: sequence, driver, monitor, scoreboard with many transactions | Written for this, on uvm-core 2020.3.2 |
| Classes: generator, mailbox, scoreboard with associative array and queues | Written for this |
| Coverage: covergroups with crosses, sampled on a clock | Written for this |
| Assertions: 50 concurrent assertions on a small bus | Written for this |
| Random stimulus: ten constrained transactions of typical shape | Written for this |

`spi_avip` stays as the check of start-up and build time. Its tests are too short for the rest.

**What is measured**

1. Instructions by operation and by subroutine, with a build that counts them. This build is not committed.
2. Time of the interpreter, the kernel, memory and the solver, by sampling, with five runs each on a quiet machine.
3. The most that M1, M2 and M3 can each gain, computed from 1 and 2.
4. The time to generate and compile the 50, 200 and 1,000 busiest subroutines, estimated from plain functions of the same length.

**Result:** a note `native-testbench-m0-measurements.md` with the numbers, and a decision on M1: go on, change the order, or stop and speed up the kernel instead. The test benches go under `bench/testbench/`.

## How each later milestone is checked

- `--tier-check` on every generated body
- The whole test suite on both tiers with the same output
- A matrix of each operation × place × type, with mutants
- The same random choices and the same order of events for a given seed

## Risks

| Risk | What M1 must answer |
| --- | --- |
| Build time grows with the number of methods | How bodies are chosen, and whether compiled code is kept between runs |
| The collector must find the handles that generated code holds | Handles stay in the frame that the collector already scans, or a new rule |
| A method can wait in the middle | At first only methods that never wait |
| `RUNTIME_ABI` needs new services | An amendment of the specification, approved before any code |

## Questions for the maintainer

1. **Approve M0,** the measurement alone? Recommended: yes. *Approved on 2026-12-27.*
2. **Phase number.** Recommended: P18, the first free one. *P18, decided on 2026-12-27; the README has its row.*
3. **The solver.** Should `randomize()` above 16 bits be made faster now, ahead of M1? Done without waiting, under the maintainer's standing approval of recommendations: the values for a seed stay the same ([RANDOMIZE_SPEC](../spec/RANDOMIZE_SPEC.md#questions-answered-without-the-solver)). Nothing is left to decide here, unless the maintainer wants it changed.
4. **The conditions to go on after M0** (half of the time, 200 subroutines for 80%). Recommended: as in the table, and to be reviewed with the results. *Measured on 2026-12-27: the first is not met (49% and 47%), the second is ([results](native-testbench-m0-measurements.md)). The kernel was made faster first; measured again on 2026-12-28, the first is met too (55% and 58%), but M1 alone could give at most 1.29×. Steps in the kernel and the interpreter gave 1.8× on both without generated code. Recommended now: go on with these steps before M1.*

## Not confirmed

- The shares on Linux and with GCC.
- The figures on a quiet machine.
- Whether a new Z3 context per call or the number of questions costs more.
- The time to compile a generated class method.
- How other simulators spend the time of the same test benches.
