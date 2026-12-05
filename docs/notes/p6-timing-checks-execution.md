# P6 M3: the timing checks run

[日本語](p6-timing-checks-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. This note records the implementation of the [approved proposal](p6-timing-checks-proposal.md), M3 of the [P6 timing plan](p6-timing-plan.md).

## What runs

- **`--timing-checks=on`**, the default, evaluates the twelve checks of 31.3 and 31.4 on both tiers. They are no longer reported as unsupported.
  - A violation is reported at the check's position with `[kirima-timing-violation]`, and toggles the check's notifier (31.6, O10).
  - At the end of the run, `kirimasim: warning: N timing violations` gives the count.
  - With `--timing-violations=fail`, the reports are errors, and a run that would end with exit code 0 ends with 1 (CLI.md 2.2).
  - The counter `timing.violations` of `--stats=json` and the key `reports.timing_violations` of `--result` hold the count. The key is written only for a design with timing checks.
  - `--timing-checks=off` is unchanged from M3a: no check is evaluated and no notifier written.
- **The timestamp and timecheck conditions of `$setuphold` and `$recrem`** (31.9.2). The first version of the proposal did not name them. The amendment of the same day reads them as the conditions of 31.7, and in each part they enable the event that comes first and the one that comes second (proposal section 4, O9).
- **Undeclared names in events and conditions** are errors with the checks on (6.10; proposal section 4, amended after the implementation). slang makes an implicit net for them on purpose; it stays z and turns the check off unseen. Delayed signals may stay undeclared (31.9.4). A net that 6.10 does declare implicitly, at a gate's terminal before the specify block, stays legal: the gf180 cells read such nets in their conditions. Such a net used before the gate is an error, as it is in any expression.
- **Where the rules live.**
  - Lowering: `Lowerer::lowerTimingCheck` (`src/front/lower_timing_check.cpp`). It selects and scales the limits, reads the forms of the conditions, and reports the forms that are not supported.
  - SIR: the `timing-check` rows and their verifier, `verifyTimingChecks` (`src/sir/timing_check.cpp`).
  - Evaluation: one place for both tiers, in the kernel (`src/kernel/timing_check.cpp`).
    - `Scheduler::captureTimingChecks` records the changes of terminals as they are committed.
    - `Scheduler::runTimingChecks` evaluates them in Pre-Postponed of the same time slot (O8).
    - `Scheduler::timingEvent` holds the rule of each check.
    - `Scheduler::timingTimer` closes the windows of `$timeskew` and `$fullskew` at the end of a time slot.
  - The VM and native code only read the conditions and print the reports.
- **Reported as unsupported:**
  - `$width` with `edge`, or with every transition;
  - a negative end offset of `$nochange`;
  - a flag of `$timeskew` or `$fullskew` with x or z;
  - a notifier wider than one bit;
  - a terminal that is not a net, or a constant select of one.
- **Limits.**
  - A negative limit counts as 0 (O11).
  - For `$setuphold` and `$recrem`, a negative limit also gets the warning `kirima-negative-timing-limit` until M4.

## Tests

`cli/timing_checks` runs `tools/gen_timing_check_eval_matrix.py` on `--tier=vm` and on `--tier=native`: 35 cases, 899 scenarios and 70 runs. The expected values come from `tools/timing_check_reference.py`. It writes the tables of the proposal again, and shares no code with the kernel: a stability check is "the latest timestamp before each timecheck event" over the whole list of events, not a state machine.

- **The matrix families:**
  - the order and distance of the events against the limits, with same-time events from one process, after `#0`, and from another process;
  - each form of 31.7 with each value of the condition, and the 31.9.2 conditions, with the condition changing between the two events;
  - edge sets with x and z;
  - the notifier's start value and the count of violations;
  - vector terminals and constant selects;
  - the skew checks' flags and dormancy;
  - `$nochange`'s offsets;
  - `$width` and `$period`.
- **Separate cases:**
  - the report lines, warn and fail, and the end count;
  - `--stats=json` and `--result`;
  - a bad value of `--timing-violations`;
  - negative limits;
  - the forms reported as unsupported;
  - undeclared names in each kind of event and condition, with the checks on and off, undeclared delayed signals, and a condition that reads a gate's implicit net;
  - a cell with a module path and a check;
  - a window still open at `$finish`;
  - a UDP flip-flop that reads its notifier.

The 28 cases of `cli/specify_p6` that expected the M3a error with the checks on now run, with notifier values from the same reference. One case of `cli/specify` that expected the same error was removed. These changes were made in a commit of their own, before this one.

## Cell libraries

Run outside the repository, as in M3a. The libraries are not copied into it.

- **IHP sg13g2** (`e73adb40`), with the checks on.
  - The testbench of M3a gave the same 30,400 lines as with the checks off and as Icarus 13.0, on both tiers, with no violation. All the library's limits are 0, so no check can report.
  - In a copy of `sg13g2_dfrbp_1` with nonzero limits, a stimulus that broke each check once gave the 6 reports expected, on both tiers. The flip-flop's output became x through the notifier input of its UDP. With the checks off, the same stimulus gave known values.
- **SkyWater sky130** (`ac7fb61f`).
  - 126 of its 128 `$setuphold` and all 22 of its `$recrem` have the conditions of 31.9.2.
  - As the [survey](p6-cell-library-survey.md) found, the repository's specify files and its behavioral models use different names. In a copy of `dfrtp`, four names were renamed by hand (for example `AWAKE` to `awake`), and its limits were made nonzero.
  - The stimulus that broke each check once gave 5 reports, on both tiers. A setup violation while the reset held `cond0` false gave none, as the condition says.
  - With the names as they are, `AWAKE`, `COND0` and `COND1` become implicit nets that stay z, so the checks would never report; they are now errors at their positions. `RESETB_delayed`, a delayed signal, may stay undeclared (31.9.4), and leaves the model's `RESET_B_delayed` undriven.
  - Whether the library that the PDK's build assembles runs as it stands is not confirmed.

## Not yet

- Negative limits and the delayed signals that follow from them (M4). Until then, delayed signals are copies of their originals.
- The per-bit mode of 31.8 for vector terminals is not offered (proposal section 4).
