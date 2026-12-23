# `always @*` in static islands — proposal

[日本語](comb-at-islands-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-23. Base `cc321c7e0`. Status: **approved on 2026-12-23**, with the recommended answer to each question. It extends M1 of the [P15 plan](p15-fewer-events-plan.md). Clauses are those of IEEE 1800-2023, in our own words.

**What ran.** kirimasim at the base, and a prototype of this proposal that is not on `main`, on macOS (arm64). The host was busy, so this note compares host instructions and gives no times. Linux was not run.

## Summary

- **Today** an `always @*` enters a static island only as a link of a simple chain: one input, one output, no other reader. All 77 `always @*` processes of Ibex stay outside. Each runs as an event of its own and splits the island work around it.
- **Proposed:** admit it under the conditions of `always_comb`, in the same level order.
- **Gain:** Ibex CoreMark takes 18.3% fewer host instructions in four-state mode and 18.0% fewer with `--state=2`. The output is the same.
- **One rule changes for `--state=2`:** an `always @*` also runs once at time 0. Without this, Ibex lost 13 stores in the prototype and stopped with an error (section 3).

## 1. What the standard says

- `always @*` waits for a change of what its statement reads. It does not run by itself at time 0, and it does not react to what a called function reads (9.2.2.2.2, 9.4.2.2).
- The order in which active events run is not set (4.4.2.2, 4.7). Level order is one of the orders allowed. Islands already use it for `always_comb` and continuous assignments (UNSPECIFIED_BEHAVIOR A8).

## 2. Measurements

Ibex CoreMark, 433,198 cycles, native tier, RTL unchanged:

| | Base | Prototype | Change |
| --- | ---: | ---: | ---: |
| Host instructions per cycle, `--state=4` | 492,412 | 402,502 | −18.3% |
| Host instructions per cycle, `--state=2` | 485,517 | 397,962 | −18.0% |
| Island runs per cycle (first 20,000 cycles, four-state) | 96.9 | 5.2 | −95% |
| Slot writes per cycle (same) | 981 | 597 | −39% |

Results of the prototype:

- **CoreMark:** the same standard output as the base in both state modes.
- **Signals:** the settled values of all 894 dumped Ibex signals were equal at every time over 3,000 cycles (VM, four-state). This was checked before the two rules of sections 3 and 4 were added; neither changes which Ibex processes are admitted.
- **Existing tests:** 264 tests of the two suites use `always @*`. Each gave the same verdict as at the base (263 pass, 1 skipped), comparing the VM, the VM without islands and native.
- **Small circuits:** 18 circuits cover feedback, partial writes, `force`, a clock gate, a loop, a late observer and others. In four-state mode every line of output was equal with and without islands and on both tiers. With `--state=2`, two of them printed different intermediate values and the same settled values.

CVA6 was not measured with the prototype. The daily circuits contain no `always @*`, so they could not show this cost.

## 3. `--state=2` and time 0

In four-state mode the inputs start at x, so their first write is a change and wakes the process. With `--state=2` an input that starts at 0 and is written 0 does not change, and the process never runs. Its output stays 0 even when the function of its inputs is not 0.

At the base this is hidden by luck. In Ibex the byte enable of the load-store unit stayed at 0 until 750 µs. A short pulse on an input within one time step then woke the process. Level order removes such pulses, so the first 13 stores ran with an empty mask. The program later fetched from address 0, and the testbench stopped the run.

The proposal is to run each `always @*` once at time 0 when `--state=2` is given, at the step of `always_comb`, inside and outside islands alike. This is closer to the four-state run, which `--state=2` approximates (UNSPECIFIED_BEHAVIOR E5). A side effect such as `$display` in the block then also happens at time 0.

The same weakness remains in four-state mode when every input is of a two-state type, has an initial value, or starts from `--init-values`. The standard gives no evaluation there, so the proposal adds none. A design that relies on a pulse there may give another result than today.

## 4. Conditions

An `always @*` enters an island when all of these hold:

1. It is at the top level, and every wait is on a fixed slot range, with no guard and no edge.
2. It meets the conditions of every other candidate (no delay, no system task, no heap value and so on).
3. Every variable that it or a function it calls reads is in its sensitivity, or no other process writes it. A hidden read has no edge in the dependency graph, so level order could change the value it sees. Such a process stays outside, as today. In one small circuit this rule kept the intermediate values equal, and on Ibex it excluded nothing.

Two details follow from the meaning of `always @*`:

- It does not wait while it runs, so its own writes make no edge to itself.
- Its loops that use a module variable as the counter are generated inside islands too. Without this, such a process falls back to the VM. In an earlier trial that rewrote the RTL to `always_comb`, four of them did, and the gain was lost.

## Proposed specification text

- **CODEGEN_SPEC, "Candidates and reasons"**, in place of the item on P15 M1 and `comb-at`:

  > A top-level `comb-at` whose triggers are all fixed slot ranges without a guard or an edge is also a candidate. It arms at step 3 of SCHEDULER_SPEC 6.1 and is evaluated in level order. It is not sensitive while it runs, so its own writes make no edge to itself. Leave it out, with the reason `kind`, when it or a subroutine it calls reads a slot outside its sensitivity that another process writes. Use the same decision on all tiers.

  The table's entry for `kind` becomes "its kind is ineligible, or a `comb-at` does not meet the conditions above".
- **SIR_SPEC 7.1**, the sentence on `comb-at` as a candidate: "A top-level `comb-at` may also be a candidate under the conditions of CODEGEN_SPEC. It does not run at time zero, except with `--state=2` (SCHEDULER_SPEC 6.1)."
- **SCHEDULER_SPEC 6.1, step 7**, added at the end: "With `--state=2`, `always @*` is put in Active here too, to run once, as no change from x can wake it." One with an empty sensitivity still never starts (UNSPECIFIED_BEHAVIOR A3). The row of 6.2 refers to this step.
- **UNSPECIFIED_BEHAVIOR D6**, a new row: "With `--state=2`, `always @*` also runs once at time 0; written as a difference".

## Tests

- **Matrix:** position in the graph (first, middle, last, in a loop) × body (assignment, partial write, `if` without `else`, `case`, loop, nonblocking) × reader (none, `always_comb`, a late `@`, `$monitor`, a waveform) × writer of the input (`initial`, `always_ff`, continuous assignment) × state mode. Compare the VM without islands, the VM, native and `--tier-check`.
- **Negative cases:** a hidden read through a function, a guard, a dynamic wait, a delay, `force` on the output.
- **Time 0:** an `always @*` whose inputs never change, in both state modes.
- **Speed:** a PerfCount case with `always @*` between continuous assignments, so that a return of the split island runs is noticed.
- **Existing suites:** all of this repository's tests and all of kirimasim-tests, on both tiers.

## Expected values that change

Four functions of `tests/cli/run_static_islands_tests.py` fix today's behaviour. They go in a separate commit.

| Function | What it fixes today |
| --- | --- |
| `ordinary_comb_at_chain` | A chain with an observer, a nonblocking assignment or feedback stays outside. No evaluation at time 0 with `--state=2` |
| `ordinary_native` | The two processes are generated outside islands, as a single module per run |
| `tier_report` | The report shows `kind` for a simple `always @*` |
| `bounded_slot_loops` | Two evaluations with `--state=2`; three with this proposal |

## Steps

1. The specification text, after approval.
2. The admission rule, the generated loops and the new tests. The changed expected values follow the rule of `CLAUDE.md`.
3. Measurements on Ibex, CVA6 and the daily circuits on a quiet host, with times.

## Not proposed now

- Fusion of nets, of bodies with several blocks and of more than 64 members. It is the next step, and needs a proposal of its own.
- An evaluation at time 0 in four-state mode.

## Questions

1. **Level order for `always @*`.** *Recommended:* yes, under the conditions of section 4. Intermediate values within one time step can then differ from today in designs with races, as they already can for `always_comb`.
2. **`--state=2`.** *Recommended:* run once at time 0, inside and outside islands. The other choice is to keep `always @*` outside islands with `--state=2`. Nothing changes there then, and the 18.0% is not gained.
3. **Processes with hidden reads.** *Recommended:* keep them outside.
4. **The four changed expectations** in a separate commit. *Recommended:* yes.

## Result (2026-12-23)

Steps 1 and 2 are done. Host instructions per cycle of the final code, native, against `cc321c7e0`:

| Design | Before | After | Change |
| --- | ---: | ---: | ---: |
| Ibex CoreMark to its end, `--state=4` | 492,412 | 402,609 | −18.2% |
| Ibex CoreMark to its end, `--state=2` | 485,517 | 398,078 | −18.0% |
| CVA6, cycles 1,000 to 3,000, `--state=2` | 3,766,627 | 3,768,235 | none |

- The output is the same in each row. All 77 `always @*` of Ibex are in islands: 910 members in 36 islands, instead of 833 in 242.
- CVA6 has no candidate `always @*`, so its islands are the same as before.
- One more test held the earlier rule: the ordinary bodies of `tests/context/run_emitted_island.py`. Its design got one line and its expected values stay. The maintainer approved that change separately.
- With `--state=2`, a body that accumulates, such as `always @* sum = sum + a`, also runs once more at time 0.
- Not done: times. The host was busy, so only instruction counts are given. The daily circuits have no `always @*`.
