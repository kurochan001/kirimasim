# P6 M4: negative timing checks

[日本語](p6-negative-limits-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `683c3126`. Status: **approved on 2026-12-06** under the maintainer's standing approval of the recommended choices, all seven items of section 9. This is the specification proposal for M4 of the [P6 timing plan](p6-timing-plan.md), which comes after the rest of M1 ([record](p6-module-paths-execution.md)) by the amended order. The clauses are 31.9 to 31.9.4 of IEEE 1800-2023, with 31.3, 31.4 and 30.6. They are paraphrased here, never quoted.

## 1. What it adds

- **An option**, `--negative-timing-checks=on|off`, that enables negative limits of `$setuphold` and `$recrem` (31.9, 31.9.4). The default is `off`, as the standard asks for an invocation option.
- With it on:
  - delays for the delayed reference and data signals, computed from the negative limits of each instance (section 3);
  - implicit delayed signals for checks that name none (31.9.1);
  - the timing checks evaluated on the delayed signals, with adjusted limits (section 4);
  - the warnings of 31.9.1: an adjusted limit set to 0, and inconsistent limits (section 5);
  - conditions and notifiers that follow the delayed signals (31.9.2, 31.9.3);
  - outputs that change later than their path delay, when the model reads a delayed signal (section 6).

**Why now.** M4 is next by the amended order of the plan. None of the three surveyed libraries uses negative limits ([survey](p6-cell-library-survey.md)), but the standard has them, and SDF files (M6) often carry negative setup or hold values.

**What stays as it is:** with the option off, or with `--timing-checks=off`, every delayed signal is a copy of its original (O7), and a negative limit is used as 0 with the warning `kirima-negative-timing-limit` (O11). The warning now names the option.

## 2. The option

- `--negative-timing-checks=off`, the default: today's behaviour. The warning reads, for example, "negative limit of $setuphold used as 0; --negative-timing-checks=on uses it".
- `--negative-timing-checks=on`: sections 3 to 6.
- `--timing-checks=off` wins: the delayed signals are copies, whatever this option says (31.9.4).
- The option is read once, at elaboration. A saved SIR keeps the delays it was made with, as it keeps the selected limits.

## 3. The delays of the delayed signals

- **Signals.** Each bit of each net that is the reference or data terminal of a `$setuphold` or `$recrem` in an instance has one delay, `d`. Every delayed signal of that bit, explicit or implicit, in every check of the instance, carries the same delay (31.9.1, examples 2 and 3).
- **The two limits of a check.** For `$setuphold`, B, the limit for data before the reference, is the setup limit, and A, for data after it, is the hold limit. For `$recrem`, B is the removal limit and A the recovery limit, as M3 evaluates them (O9).
- **Constraints.** Each check that has a negative limit asks, for every pair of a reference bit `r` and a data bit `x`:
  - `d(r) - d(x) >= p - B` and `d(x) - d(r) >= p - A`,
  - where `p` is one unit of the simulation precision (one tick of the design's global precision).
  - Then the delayed window, with limits `B + d(r) - d(x)` and `A - d(r) + d(x)`, holds the delayed reference strictly inside it, at least one unit from each end. A data change at an end of the original window is then strictly before or after the delayed reference, so the value latched is the one stable inside the window (31.9.1 b).
- **Which delays.** The least non-negative delays that meet every constraint. Such constraints between differences always have a least solution when they have one (a system of difference constraints).
- **Checks with no negative limit** add no constraint. 31.9.1 delays the signals only when negative limits are present, and says that with every negative limit at 0 no delayed signal is needed. Their limits are still adjusted when their signals are delayed (section 4).
- **A window narrower than two units** (`B + A < 2p`) cannot report (31.9.1 a). Such a check adds no constraint and never reports.
- **The standard's examples** agree with this reading:
  - Figure 31-6, at a precision of 10 ps, gives dCP 10.01, dD 0, dTI 20.02 and dTE 2.02, the least solution of the three checks' constraints;
  - the example of 31.9.1 that moves an output gives dCLK 7 plus one unit, at a precision of 1 ps 7.001.
- These are readings (O14): the standard gives the requirements and the example values, not the computation.

## 4. Checks on the delayed signals

- **Which checks.** `$setup`, `$hold`, `$setuphold`, `$recovery`, `$removal`, `$recrem`, `$width`, `$period` and `$nochange` read the delayed signals of their terminals. `$skew`, `$timeskew` and `$fullskew` read the originals (31.9.1).
- **Adjusted limits.** A limit for data before the reference becomes `B + d(r) - d(x)`, and one for data after it `A - d(r) + d(x)`:
  - `$setup`, `$removal` and the B of the combined checks take the first form; `$hold`, `$recovery` and the A of the combined checks the second;
  - `$nochange`'s start offset takes the first form and its end offset the second;
  - `$width` and `$period` read one signal, so their limits do not change.
  - For a vector terminal whose bits have different delays, the check takes, for each limit, the smallest adjusted value among its pairs of bits.
- **Equivalence.** For a check that adds constraints, the adjusted check on the delayed signals reports exactly the violations that the original limits give on the original signals, only later, by the delay of the second event.
- **Conditions** (31.9.2). The rule of M3 stays: in each part of a combined check, the timestamp condition enables the event that comes first, and the timecheck condition the one that comes second. With delayed signals, first and second are those of the delayed events. Condition signals are not delayed: a condition is read when the delayed event happens.
- **Notifiers** (31.9.3) toggle when the delayed events violate the adjusted limits, as O8 says for any check.
- **Reports.** A violation line gives the original events and their times (the delayed event's time minus its signal's delay) and the limit in the original terms (the adjusted limit, less the shift). For a check that adds constraints, that is the limit as written.

## 5. Warnings

- **An adjusted limit at or below 0.** When a shift makes an adjusted limit 0 or less, the limit is set to 0, and a warning, `kirima-negative-timing-limit`, names the check and the limit (31.9.1). A limit that was 0 and is not shifted gets no warning.
- **Inconsistent limits.** When the constraints of an instance have no solution, a warning names the limit that is changed. Within the checks whose signals are joined by constraints and have no solution together, the most negative limit becomes 0, the first in source order on a tie, and the delays are computed again, until there is a solution (31.9.1). A check whose negative limits have all become 0 adds no constraint, so the procedure always ends.
- "The smallest negative limit value" is read as the most negative value. This is a reading (O14).

## 6. The delayed signals at run time

- **Transport.** A delayed signal with delay `d` repeats every change of its original `d` later, in the same order, with no pulse filtering. 31.9.1 calls them delayed copies; a copy that dropped pulses shorter than `d` would hide changes from the very checks that need them. This is a reading (O14).
- **Scheduling.** A change of the original at time `t` is scheduled for `t + d` as a nonblocking update of a private variable, and the delayed signal copies that variable as the zero-delay copies of O7 do. A delay of 0 is the copy of O7.
- **Implicit delayed signals** are private: no name, not in waveforms or VPI, and not readable by the model (31.9.1).
- **Outputs later than their path delay** (31.9.1). A model that reads an explicit delayed signal in its function gets its functional value later. The functional arrival of M1 (30.6) then publishes the path's output no earlier than that, which is what 31.9.1 requires. No new mechanism is needed. *Amended 2026-12-15 (#235):* this covered only a function that reads the delayed signal; 31.9.1 states its rule from the delays alone, so a path whose source bit has a longer delay now takes that delay (UNSPECIFIED_BEHAVIOR.md O14).
- The kernel's rules for evaluating checks (O8) do not change. The checks only take other terminals and other limits.

## 7. SIR, the kernel and the tests

- **SIR.**
  - A `timing-check` row names the delayed signal of each terminal when it has one, carries the adjusted limits, and gains the two delays, `referenceDelay` and `dataDelay`, so that a report can give the original times and limit.
  - A delayed signal with a delay is ordinary SIR: a private variable written with `nba.delay`, and a continuous copy to the delayed net. No new instruction is needed.
  - The verifier checks that the delays are non-negative and that a row with a delay names a terminal that is a delayed signal.
- **Front.** One place computes the delays and the adjusted limits for an instance, and gives the warnings. It shares no code with the reference below.
- **Kernel.** The evaluation of the checks is unchanged. A violation record gives the original times and limit from the row's delays, so both tiers print the same line.
- **Tests:**
  - a plain reference that finds the least delays by another method, a search over a bounded grid of values, and evaluates each check on the original signals with the original limits (the equivalence of section 4);
  - a matrix of limit pairs (negative setup, negative hold, both positive, zero, a window narrower than two units, inconsistent sets) × event orders (data before, at the start of, inside, at the end of and after the window) × `$setuphold` and `$recrem` × explicit and implicit delayed signals × conditions, on both tiers;
  - separate cases: the values of Figure 31-6; the output moved later of 31.9.1; the adjusted-limit and inconsistency warnings; a vector terminal; the option off, and `--timing-checks=off`.

## 8. Rows of UNSPECIFIED_BEHAVIOR

- **O7** gains: a delayed signal with a delay of 0 under the option is the same copy.
- **O11** applies with the option off; its warning names the option.
- **O14** (new). Readings of negative timing checks: the least delays with a margin of one unit of precision, constraints only from checks with a negative limit; a window narrower than two units never reports; the most negative limit is the one set to 0, within the joined checks; transport delayed signals scheduled as nonblocking updates; reports in the original terms; the smallest adjusted limit among the bits of a vector.

## 9. Approvals this proposal needs

1. **The option** `--negative-timing-checks=on|off`, default `off` (section 2, CLI.md).
2. **The delays:** one per bit and instance, the least delays with a margin of one unit, constraints only from checks with a negative limit, and narrow windows that never report (section 3, O14).
3. **The checks on the delayed signals,** the adjusted limits, conditions and notifiers (section 4).
4. **The warnings,** and the reading of the inconsistency procedure (section 5, O14).
5. **Transport delayed signals** and their scheduling (section 6, O14).
6. **Reports** in the original terms (section 4).
7. **SIR, the kernel and the tests** (section 7). The expectation changes (the text of the O11 warning) come in a commit of their own.

## Not confirmed

- How other simulators compute the delays, and whether they agree with Figure 31-6 to the unit. Icarus 13.0 and 14.0 (devel, `ca6b8d3`) are no reference: they warn that timing checks are not supported and make each delayed signal a copy. On 2026-12-06, a flip-flop with `$setuphold(posedge CP, D, -10, 20, ...)` and D changing 5 after CP latched the old D on both; this proposal latches the new one, which is stable through the window.
- Whether other simulators filter pulses on delayed signals.
