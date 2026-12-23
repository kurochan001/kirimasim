# One generated function per level of a static island — proposal

[日本語](level-functions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-23. Base `69fdd8643`. Status: **approved on 2026-12-23**, with the recommended answer to each question. It extends M1 of the [P15 plan](p15-fewer-events-plan.md) and follows [`always @*` in static islands](comb-at-islands-proposal.md).

**What ran.** kirimasim at the base, and a prototype that is not on `main`, on macOS (arm64). The host was busy, so this note compares host instructions and gives no times. Linux was not run.

## Summary

- **Today** each member of an island is a call of its own. The kernel takes it from a queue, calls it, handles its write, wakes the readers, puts them in the queue and arms the member again. The fused path avoids this, but only when the whole design has at most 64 members, each a single block that writes one whole variable. Ibex has 910 members and CVA6 11,801, so neither uses it.
- **Proposed:** generate one function for up to 64 members of the same level. A write in it marks the members it wakes in a bit set. The kernel then calls the function of the next marked level.
- **Gain:** Ibex CoreMark takes 22% fewer host instructions in both state modes. The output is the same, and so are the numbers of evaluations, writes, changes and wake-ups.
- **CVA6 gains nothing yet.** Section 3 says why.
- **Cost:** the first build of the generated code takes longer: 2.0 s to 2.9 s of CPU time on Ibex, 17 s to 22 s on CVA6. Later runs use the cache.

## 1. Measurements

Native tier, host instructions per simulated cycle:

| Design | Base | Prototype | Change |
| --- | ---: | ---: | ---: |
| Ibex CoreMark to its end, `--state=4` | 402,409 | 313,672 | −22.1% |
| Ibex CoreMark to its end, `--state=2` | 397,866 | 308,937 | −22.3% |
| CVA6, cycles 1,000 to 3,000, `--state=2` | 3,758,033 | 3,765,498 | none |

The P15 plan sets rung R1 at about 365,000 for Ibex. The prototype passes it.

The functions hold 563 of the 910 members of Ibex, which make 51% of its evaluations. Of the rest, flip-flops make about 27%, members of combinational loops 11% and other shapes 10%.

Two kinds of member decide how wide the change should be (first 5,000 cycles, four-state; the base takes 396,614):

| Members in the functions | Instructions per cycle | Change |
| --- | ---: | ---: |
| Single block, whole signal | 336,735 | −15.1% |
| Also bodies with several blocks | 323,569 | −18.4% |
| Also writes of a fixed part of a signal | 323,731 | −18.4% |
| Both | 309,502 | −22.0% |

**Checks of the prototype.** 18 small circuits (feedback, partial writes, `force`, a clock gate, a loop, a late observer and others) gave the same verdict as the base in every comparison between the VM, native and the VM without islands. Of 312 existing tests on the command line, the Context and the generated code, 306 passed. The other six check how many calls or evaluations a report shows, and the prototype does not count the evaluations inside the new functions there. These tests ran before a last change to how the generated code writes the marks; the circuits and the table above are from the final version. The whole test suite was not run on the prototype.

## 2. The order stays the same

A first version was faster: −26.8% on Ibex and −7.8% on CVA6. It joined newly woken members to the running island even when another process was already waiting in the Active queue. The standard allows that order (4.4.2.2, 4.7), but it differs from the VM's: an `always` that displays the signals printed once where the VM prints twice. The P15 plan asks for the VM's order, so that version was dropped.

Three rules keep the order:

1. **Level, then process.** Members outside the functions keep their place between those inside. When such a member is due in the middle of a level, the function runs first for the earlier members and again for the later ones.
2. **Direct writes only while the Active queue is empty.** When something is queued, each change goes through the kernel, and what it wakes goes behind the queue as today.
3. **Order of waits.** When a member waits for a signal together with a process outside the functions, it is armed again after each evaluation, as today.

## 3. Why CVA6 does not gain

In CVA6 other processes are nearly always queued while an island runs, so rule 2 sends the writes through the kernel. A variant that marks the members of the next queued island run instead kept the order too. It saved another 0.8% on Ibex and 0.9% on CVA6 for much more bookkeeping, and is not proposed. CVA6 spends about half its time in the VM. Generating the processes that still run there is the next step, with its own proposal.

## 4. What goes into a level function

A member qualifies when all of these hold:

- It is a continuous assignment, `always_comb` or `always @*`, and not in a combinational loop.
- Its waits are fixed ranges without an edge or a guard, and it writes nothing it waits for.
- Its body has no loop, no call, no frame variable and no access to an array element. Its values have at most 64 bits.
- It writes variables, or nets that the verified SIR writes with an ordinary store. A fixed part of a signal is allowed.

A signal is written directly only while every process waiting for it is in the functions of the same island, or nothing waits for it. When any other observer registers, the signal returns to the kernel's write for the rest of the run.

The ordinary path stays for time 0 and for runs with VPI, glitch waveforms, `force` or another held value, clocking blocks, sampled values, waits on nonblocking events, code coverage, race exploration, `--sim-threads` above 1 or `--max-wall-time`.

The present fused path for small designs does not change.

## Proposed specification text

- **CODEGEN_SPEC**, a new section after "Multiple regions, clocked members and CombAt (P15 M1)":

  > ### Level functions in a static island (P15 M1)
  >
  > When whole-design fusion does not apply, group the qualifying members of one island and level, in process order, into generated functions of at most 64 members. A qualifying member is an acyclic `cont`, `comb` or `comb-at` without a frame, a call, a loop or an array element access, whose scalars have at most 64 bits, whose triggers are fixed ranges without an edge or a guard, and which writes no range it waits for. Its destinations are variables, or nets that verified SIR writes with an ordinary store, whole or in a constant part.
  >
  > Keep the reference order of members, levels and waits. Evaluate members outside the functions at their own place. A store in a level function may update the slot and mark the woken members itself only while the Active queue is empty and every wait on the slot belongs to a level function of the same island. Any other changed value goes through the kernel at that point. When another observer registers on a slot, use the kernel for that slot from then on.
  >
  > Use the ordinary path at time zero and whenever an observer, a held value, race exploration, parallel evaluation, code coverage or a wall-clock limit is active. Keep every logical counter. Look at an interrupt before each level function; its members are complete when the run stops. With `--tier-check`, run the function on a private copy, compare each write, value and mark in order with the VM, and publish only the VM's effects.

- **CODEGEN_SPEC**, "Continuous assignment to an ordinary single-driver wire in a fused region", added at the end of the item that ends "a dynamic index is ineligible": "In a level function a constant part is eligible when verified SIR writes it with an ordinary store and no other process writes the same bits."
- **RUNTIME_ABI**, a new optional service 24, version 1: a table of level functions, each with its island, level, member rows and entry, and for each slot the list of members a change marks. At setup the host compares the lists with the registered waits and declines the island when they differ. An old module or an incomplete table uses the ordinary entries.
- **CLI.md**, `--report-tier`: a new field `fused_evals`, the number of evaluations of the process inside a fused or level function. `native_calls` keeps its meaning.

## Tests

- **Matrix:** destination (variable, net; whole, part) × body (one block, `if`, `case`) × place in the level (before, between and after a member outside the functions) × reader (inside, outside, another island, none, a late `@`, `$monitor`, a waveform) × state mode. Compare the VM without islands, the VM, native and `--tier-check`.
- **Order:** a process queued before the island, and one woken in the middle of a level. The printed lines must match the VM's.
- **Negative cases:** a loop, an element write, a value above 64 bits, a combinational loop, `force`, VPI, glitch waveforms.
- **Size:** more than 64 members in one level, and more than one island.
- **Counts:** a PerfCount case, and `fused_evals` above zero wherever a member qualifies.
- **Mutants** for each of the three order rules and for the return of a signal to the kernel.
- **Existing suites:** all tests of this repository and all of kirimasim-tests, on both tiers.

## Expected values that change

The five `cli/comb_at_islands_*` tests require `native_calls` above zero for every member. They would accept `native_calls` or `fused_evals`. No printed value or order changes. `cli/static_islands_cache` stays as it is: its counts must include the evaluations in the level functions.

If the full run shows another one, it is put to the maintainer first.

## Steps

1. The specification text, after approval.
2. The implementation with its tests. The changed expectation goes in a separate commit.
3. Measurements on Ibex, CVA6 and the daily circuits on a quiet host, with times and build times.

## Result (2026-12-23)

Steps 1 and 2 are done. Host instructions per cycle of the first pushed version (`a19094eec`), native, against `69fdd8643`:

| Design | Before | After | Change |
| --- | ---: | ---: | ---: |
| Ibex CoreMark to its end, `--state=4` | 402,495 | 318,782 | −20.8% |
| Ibex CoreMark to its end, `--state=2` | 397,966 | 313,944 | −21.1% |
| CVA6, cycles 1,000 to 3,000, `--state=2` | 3,761,593 | 3,759,222 | none |

- The output is the same in each row. On the first 5,000 cycles of Ibex and on CVA6, so are the numbers of evaluations, writes, changes and waits.
- The gain is a little smaller than the prototype's 22%. The difference was not broken down.
- One condition is not in the proposal: a design has level functions only when at least two of its members qualify. One member alone has no other to wake inside a function.
- `--tier-check` runs each function on copies of the member's signals and compares the values, the order of the stores and the marked readers with the VM's.
- Random designs that run with and without the functions are now a unit test. Thirteen known mistakes, among them one for each order rule, were each caught by a test.

### Small islands

The 28 daily circuits showed a loss that the prototype had not. Host instructions, native, against `69fdd8643` for the first column and `cc321c7e0` for the second. These two differ by less than 0.1% on the circuits listed.

| Circuit | `a19094eec` | `866d4aac7` |
| --- | ---: | ---: |
| `hierarchy_fanout` | +11.8% | +1.5% |
| `gate_udp` | +9.5% | +1.6% |
| `uart_loopback` | +5.4% | +2.1% |
| `large_memory` | +1.8% | 0.0% |
| `large_hierarchy` | −8.1% | −8.3% |
| `bus_fabric` | −7.9% | −7.8% |
| Geometric mean of all 28 | +0.7% | −0.4% |

There were two causes:

- In `hierarchy_fanout`, 128 islands of three processes wake together. While other islands wait, a store cannot mark the member it wakes, so each level came back as a batch of its own and paid for entering the functions again. A batch with fewer than four awake members now takes the ordinary path in that case. The maintainer approved the rule on December 23.
- `large_memory` has no island. The new members of two classes had pushed others out of the reach of one load instruction, which lengthened the VM's main loop. They now stand last.

Every circuit still prints the expected result. [Run times of Ibex on December 23](../BENCHMARKS.md#ibex-2026-12-23).

### Build cost

Building the generated code for the first time takes longer, also for CVA6, whose run does not get faster. Medians of two builds with two at a time, against `cc321c7e0`:

| Design | Build before (s) | Build now (s) | Library before (bytes) | Library now (bytes) |
| --- | ---: | ---: | ---: | ---: |
| Ibex, `--state=4` | 2.6 | 3.3 | 687,784 | 934,648 |
| CVA6, `--state=2` | 16.7 | 24.0 | 7,428,728 | 9,747,176 |

## Not proposed now

- Flip-flops, members of combinational loops and values above 64 bits in the functions.
- Generated code for the CVA6 processes that run in the VM.

## Questions

1. **Level functions with the VM's order kept.** *Recommended:* yes. The faster version that changes the order is not proposed.
2. **Bodies with several blocks and writes of a fixed part.** *Recommended:* include both. Without them the gain is 15%, not 22%.
3. **The longer first build.** *Recommended:* accept it. The other choice is to generate the functions only from a given number of members, which would not help CVA6.
4. **The new field `fused_evals` and the change of the five tests.** *Recommended:* yes.
