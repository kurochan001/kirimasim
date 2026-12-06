# P6 M4: negative timing checks run

[日本語](p6-negative-limits-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This records the implementation of the [approved proposal](p6-negative-limits-proposal.md), M4 of the [P6 timing plan](p6-timing-plan.md), which came after the rest of M1 ([record](p6-module-paths-execution.md)) by the amended order. The expectation change, the text of the O11 warning, went first in a commit of its own (`9fb508ae`).

## What runs

- **The option** `--negative-timing-checks=on|off`, default `off`, read once at elaboration. With `off`, or with `--timing-checks=off`, nothing changes from M3: a negative limit of `$setuphold` or `$recrem` is used as 0, and the warning `kirima-negative-timing-limit` now names the option.
- **The delays** (31.9.1, O14). In each instance, every bit of a terminal of a `$setuphold` or `$recrem` has one delay, the least non-negative one that keeps the delayed reference one unit of the global precision inside each end of every window with a negative limit. The values of Figure 31-6 come out at 10 ps: dCP 10.01, dD 0, dTI 20.02 and dTE 2.02 ns.
- **Narrow windows.** A check with a negative limit whose window is narrower than two units adds no constraint and never reports.
- **Inconsistent limits.** When the joined checks have no delays that meet them, the most negative limit among them becomes 0, the first in source order on a tie, with a warning, until there is a solution. Checks joined to no inconsistent check keep their limits.
- **Checks on the delayed signals.** Every check but the skew checks reads the delayed signal of a terminal with a delayed bit, with its limits moved by the delays. A limit that a shift makes 0 or less is 0, with a warning. For a vector, each limit is the smallest among its pairs of bits.
- **Reports** give the original events and times and the limit in the original terms: for a check with a negative limit, the limit as written.
- **Explicit delayed signals** repeat their originals after the delays, so a model that reads them latches the value that is stable through the window, and its output changes later than the path delay, through M1's functional arrival.
- **Transport.** A delayed signal repeats every change, pulses shorter than its delay included.

## Where the rules live

- **Delays, inconsistency, adjusted limits and delayed signals:** `Lowerer::planNegativeTimingChecks` (`src/front/lower_timing_check.cpp`), called for each instance by `Lowerer::finishTimingChecks` from `prepareModulePaths`. The delays are the longest paths of the constraint graph from 0, by Bellman-Ford relaxation; a change after as many rounds as there are bits marks the joined bits that have no solution. Since P6 M6 step 2b this solve is `kernel::solveNegativeTiming` in the kernel, which runs it at the start of the run and again at each write of a limit, and the front makes delay lines instead of delays ([record](p6-sdf-execution.md)).
- **Delayed signals as SIR:** for each delay of a net, a private variable written by a `comb` process with `nba.delay`, and a `cont` copy to the private net `<net>.$delayed`, which takes each bit from its variable or, with delay 0, from the original. `Lowerer::lowerDelayedSignals` makes an explicit delayed signal copy that net.
- **The row:** `sir::TimingCheck` gains `referenceDelay` and `dataDelay` (optional fields of SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them). `sir::verifyTimingChecks` checks the rules of SIR_SPEC's P6 M4 paragraph.
- **Reports:** `Scheduler::timingViolation` gives the original times and limit for both tiers; `TimingViolation::shift` lets the VM print `$nochange`'s offsets in the original terms.
- **Not changed:** the kernel's evaluation of the checks (O8).

## Amendment during the implementation

- **O14** now says that a report of a vector whose bits have different delays gives its times less the smallest of those delays (the row has one delay per terminal). SIR_SPEC's P6 M4 paragraph says the same of the row.

## Tests

- `tools/gen_negative_timing_matrix.py`, run by `cli/timing_checks` on both tiers: 49 cases, 1,012 scenarios.
  - Limit pairs (negative setup, negative hold, both positive, zero, the narrowest window that reports, two narrow windows) × data events from 12 units before to 12 after the reference × `$setuphold` and `$recrem` × explicit and implicit delayed signals.
  - The conditions of 31.7 on either event and the timestamp and timecheck conditions of 31.9.2, with the values 0 and 1.
  - Checks joined through a shared reference; three inconsistent sets beside a consistent one in the same instance; every other kind of check on delayed signals, with limits that a shift makes 0 or less, and the skew checks on the originals.
  - Separate cases: Figure 31-6, an output moved later than its path delay (and the same with the option off), transport, vector terminals with different delays per bit, `--timing-checks=off`, and a value that is neither `on` nor `off`.
- The expected values come from `tools/timing_check_reference.py`. It finds the delays in closed form from the longest paths between every pair of signals (Floyd-Warshall), and for groups of up to three signals also by a search over a bounded grid, and the two must agree. It evaluates the checks with M3's tables. For each check with a negative limit, the generator also checks the equivalence of the proposal's section 4: the check reports a data event exactly when the event is inside the original window.
- Unit tests (`tests/unit/timing_check_test.cpp`, `TimingCheckDelays`): the kernel's reports in the original terms for each part and kind, the delays the kernel refuses, the front's rows, and six rows the verifier refuses, beside the valid row that it accepts.
- `tools/mutants.py` gains 17 mutants. Each was caught when it was added: seven by the unit tests and ten by the matrix. One first failed to build, as it left a parameter unused, and was rewritten.

## Cell libraries and other simulators

- None of the three surveyed libraries (gf180mcu, IHP sg13g2, sky130) uses negative limits ([survey](p6-cell-library-survey.md)). With `--negative-timing-checks=on`, IHP sg13g2's M3a testbench with the checks on printed the same 30,400 lines as with the option off and as Icarus 13.0, with and without x in the stimulus, on both tiers, with no warning (2026-12-06).
- Icarus 13.0 and 14.0 (devel, `ca6b8d3`) are no reference: they do not support timing checks and make each delayed signal a copy. Whether other simulators compute the same delays, and whether they filter pulses on delayed signals, is not confirmed.

## Not yet done

- Warnings are given once per source position, the existing rule of the lowering: when the inconsistency procedure sets a limit to 0 and the delays then make it 0 or less again, only the first warning appears.
- SDF values for the checks (M6), and VPI for paths and checks (M7).
