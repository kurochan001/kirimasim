# P6 M3: evaluating the timing checks

[日本語](p6-timing-checks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `49fda527`. Status: **approved on 2026-12-05**, all six items of section 11; section 4 amended the same day with the timestamp and timecheck conditions of 31.9.2, and with undeclared names in events and conditions. This is the specification proposal for M3 of the [P6 timing plan](p6-timing-plan.md). The amended order puts it after M3a and M1a ([record](p6-checks-off-execution.md)). The clauses are 31.2 to 31.8 of IEEE 1800-2023, with 31.9.4 and 9.4.2. They are paraphrased here, never quoted.

## 1. What it adds

- `--timing-checks=on`, the default, evaluates the twelve checks of 31.3 and 31.4. They are no longer reported as unsupported.
- **Events.** A check's reference and data events come with:
  - conditions (`&&&`, 31.7);
  - `posedge`, `negedge`, `edge` and edge-control specifiers (31.5);
  - scalar and vector terminals (31.8).
- **Violations.**
  - A violation is reported on stderr, and the check's notifier toggles (31.6).
  - A new option, `--timing-violations=warn|fail`, decides whether violations change the exit code.
- **The checks most used first.** Of the three open libraries of the [survey](p6-cell-library-survey.md), sky130 and sg13g2 use only `$setuphold`, `$recrem` and `$width`, and gf180 uses `$setup`, `$hold`, `$recovery`, `$removal`, `$width` and `$period`, 1,632 of them with an `&&&` condition. sky130 conditions them with a plain signal, and sg13g2 does not condition them.

Out of scope, and kept as they are:
- **M4:** negative limits and the delayed signals that follow from them. Until M4, the delayed signals stay copies, as 31.9.4 requires without the negative-limit option.
- **M7:** VPI objects for the checks. **M6:** SDF annotation of the limits.
- **Not planned:** the per-bit mode of 31.8, which the standard leaves optional.

## 2. When a check is evaluated

31.2 to 31.8 name no region for timing checks (31.2 and 31.6 say nothing on it).

- **Recording events.**
  - The kernel records a change of a check terminal when the change is committed, with its transition. This is the place where path sources are recorded (`Scheduler::captureModulePathSources`).
  - The terminals are marked as path sources are, so every tier commits their changes through the kernel.
- **Evaluating them.**
  - The recorded events are evaluated in the Pre-Postponed region of the same time slot.
  - The standard lets that region write values and create events (4.4.3.9). The reference algorithm iterates it with the other regions (4.5, SCHEDULER_SPEC.md 3).
  - Pending events count as events of that region.
- **Conditions** are read at that point, through the static evaluator that path conditions already use.
- **Notifiers** are written at that point, as a VPI write with no delay is.
  - A write that wakes processes starts the regions of the time slot again.
  - Events that follow are evaluated in the next pass of Pre-Postponed, still in the same time slot.
- **Why this point.** A check's outcome then depends only on the times of its events and on settled values. It does not depend on the order in which changes of one time slot are committed (4.7).
  - The notifier also changes after the clock edge it concerns has been taken. In a cell model, a flip-flop whose UDP reads the notifier therefore ends at x, whatever the order of the clock, the delayed copy and the notifier within the slot.
  - With the checks evaluated at the change itself, the notifier could reach the UDP before the delayed clock does. The violation would then be lost.

## 3. The rule of each check

ts is the time of the timestamp event, tc the time of the timecheck event, and L the limit after min:typ:max selection, scaling and rounding (as path delays are, 30.5.1).

| Check | Timestamp, timecheck | Violation | Events at the same time |
| --- | --- | --- | --- |
| `$setup(data, ref, L)` | data, ref | tc − L &lt; ts &lt; tc | never |
| `$hold(ref, data, L)` | ref, data | ts ≤ tc &lt; ts + L | when L &gt; 0 |
| `$removal(ref, data, L)` | data, ref | tc − L &lt; ts &lt; tc | never |
| `$recovery(ref, data, L)` | ref, data | ts ≤ tc &lt; ts + L | when L &gt; 0 |
| `$setuphold(ref, data, S, H)` | `$setup(data, ref, S)` with `$hold(ref, data, H)` | each part's rule | from the hold part |
| `$recrem(ref, data, REC, REM)` | `$removal(ref, data, REM)` with `$recovery(ref, data, REC)` | each part's rule | from the recovery part |
| `$skew(ref, data, L)` | ref, data | tc − ts &gt; L, at every data event | never |
| `$timeskew`, `$fullskew` | section 3.2 | tc − ts &gt; L | never |
| `$width(ref, L, threshold)` | the edge, the opposite edge | threshold &lt; tc − ts &lt; L | never |
| `$period(ref, L)` | the edge, the next like edge | tc − ts &lt; L | when L &gt; 0 |
| `$nochange(ref, data, start, end)` | section 3.3 | data inside the open window | at the leading edge only when start &gt; 0 |

### 3.1 Stability checks

- **The combined checks.**
  - `$setuphold` with non-negative limits is the pair `$setup` and `$hold`, as 31.3.3 says.
  - The pair gives each case that 31.3.3 states:
    - with both limits positive, the windows of its two orders;
    - a violation for events at the same time;
    - none when both limits are zero.
  - It also gives the cases that 31.3.3 leaves open, where one limit is zero and the other positive.
  - `$recrem` is the pair `$removal` and `$recovery` in the same way (31.3.6). Note the order of its limits: recovery first.
- **One report per timecheck event.**
  - Each timecheck event is checked against the latest timestamp event, and gives at most one violation.
  - The latest timestamp event is the one at a time before tc for `$setup` and `$removal`, and at a time not after tc for `$hold` and `$recovery`.
  - An earlier timestamp inside the window is never closer than the latest, so no violation is lost.
- **Order within a time slot.**
  - The timestamp of the same time counts as the tables say, whichever change was committed first.
  - Where a timestamp event at time t comes in a later pass than a timecheck event at t that did not violate, the pair is reported when the timestamp event is evaluated.

### 3.2 `$timeskew` and `$fullskew`

- **States.** Each check is dormant or active. It starts dormant.
- **Timer mode, the default.**
  - An enabled timestamp event makes the check active with a new window. For `$fullskew`, either signal starts a window, unless it is a timecheck event within the open window.
  - An enabled timecheck event within L ends the window without a violation. The check becomes dormant.
  - At the end of the time slot ts + L (Pre-Postponed), a window still open is a violation, reported at that time. The check becomes dormant.
  - The kernel schedules that time slot when the window opens. The violation is then decided after every event of ts + L, as the strict inequality requires.
- **Event mode** (`event_based_flag` set).
  - `$timeskew` checks as `$skew` does, and becomes dormant after its first violation.
  - For `$fullskew`, a timecheck event after L is a violation and opens a new window as a timestamp. One within L ends the window without a violation.
- **A timestamp event whose condition is false.**
  - With `remain_active_flag` set, it is ignored.
  - Without it, it makes an active check dormant.
  - A timecheck event whose condition is false is not detected (31.2).
- **Both flags set.** `$timeskew` is then exactly `$skew` (31.4.2).
- **Flags.** A flag is set when its constant value is a known value other than 0. A flag with x or z is reported as unsupported.
- **The end of the run.** A window still open when the simulation ends reports nothing.

### 3.3 `$nochange`

- **The window.** It opens at the leading edge minus the start offset, and closes at the trailing edge plus the end offset. Both ends are open.
- **Edges.** The leading edge is the named edge. The trailing edge is the opposite one. A leading edge while the window is open changes nothing.
- **Violations.**
  - Each data event inside the window is one violation.
  - At the leading edge, the latest data event inside the part of the window before it is one violation.
  - The window does not include its start at the leading edge itself when the start offset is 0. The example of 31.4.6 then reports nothing.
- **Negative offsets.**
  - A negative start offset is supported.
  - A negative end offset is reported as unsupported. Data in the last part of the level would be known to be outside the window only at the trailing edge.

### 3.4 Single-signal checks

- **`$width` and `$period` need an edge** (31.4.4, 31.4.5).
  - The opposite edge reverses each transition. For example, `posedge` becomes `negedge`, and `edge[01]` becomes `edge[10]`.
  - `$width` with the `edge` keyword or with every transition is reported as unsupported, because its opposite edge is itself.
- **A new matching edge replaces the timestamp.** For example, 0→x then x→1 measure from the change to 1.
- **The first edge** of a run only records its time.
- **Changes at time 0 count**, as for any edge (9.4.2, 31.5).

## 4. Events, conditions and vectors

- **Edges.**
  - An edge set holds some of the six transitions of 31.5: 01, 0x, 10, 1x, x0 and x1.
  - z counts as x, so 0z is 0x.
  - `posedge` and `negedge` are the sets of 31.5. The `edge` keyword is all six.
  - A change between x and z is a change, but no edge.
- **Vectors** (31.8).
  - A change of one or more bits of a vector terminal at once is one event.
  - Its edge is decided on the least significant bit, as 9.4.2 says for any event expression.
  - The per-bit mode of 31.8 is not offered.
- **Conditions** (31.7).
  - The least significant bit of the condition is read.
  - With the plain form, `~`, `===` or `!==`, the check is enabled only when the comparison is known true. An x or z on the signal does not enable it.
    - For `!==`, this follows the clause and not the operator, so `x !== 1` does not enable.
  - With `==` and `!=`, an x or z on the signal enables it.
  - A disabled event records no timestamp and checks nothing (31.2). The exceptions are in section 3.2.
- **The timestamp and timecheck conditions of `$setuphold` and `$recrem`** (31.9.2; amended 2026-12-05: the first version did not name them, and 126 of the 128 `$setuphold` of sky130 and all 22 of its `$recrem` have them).
  - They are read as the conditions of 31.7.
  - In each part, the event that comes first is the timestamp event and the other the timecheck event: with non-negative limits, data then reference for setup and removal, reference then data for hold and recovery. The timestamp condition enables the first, the timecheck condition the second.
  - An event with its own `&&&` condition is enabled only when both enable it.
  - With negative limits (M4), which event comes first follows the delayed signals.
- **Undeclared names** (amended 2026-12-05, after M3 was implemented).
  - 6.10 lists where an undeclared name declares an implicit net, and no argument of a timing check is among them. 31.9.4 lets a delayed signal be created by naming it.
  - slang makes an implicit net for an undeclared name in an event or a condition too, on purpose, for other tools' sake.
  - With the checks on, such a name is an error at its position. Otherwise a misspelled condition or terminal turns its check off unseen: the implicit net stays z. The cell models of sky130's repository do exactly that, as their specify files and models use different names.
  - A delayed signal may stay undeclared. With the checks off, the checks are not read, so the design runs.

## 5. Notifiers

- **Toggling** (31.6, Table 31-13). Each violation toggles the notifier: 0 to 1, 1 to 0, and z stays z.
  - **x becomes 1.** The standard allows 0 or 1. kirimasim fixes 1, so that runs repeat.
  - Two violations of one notifier in one pass toggle it twice. Both are reported.
- **Kind of variable.** A notifier is a variable of one bit, as the standard expects. A wider one is reported as unsupported.
- **Without a notifier**, the check only reports.

## 6. Reports and the exit code

- **The report.** Each violation prints one line on stderr, at the check's position. For example:

  `cell.v:41:5: warning: timing violation in top.u7: $setuphold hold, reference posedge CLK at 1000 ns, data D at 1003 ns, limit 5 ns [kirima-timing-violation]`

  - It names the instance, the check, the part for the two combined checks, both events, their times and the limit.
  - Times are given in the global precision with its unit.
  - Every violation is printed: they are the result that a timing run is for.
- **At the end.**
  - A nonzero count is printed once at the end of the run.
  - `--stats=json` gives it as `timing.violations`.
  - `--result` gives it as `reports.timing_violations`.
- **`--timing-violations=warn|fail`**, new, after `--assert-incomplete`.
  - `warn`, the default: violations are warnings and do not change the exit code. The model's notifier is how a design reacts to them (31.6).
  - `fail`: each violation is printed as an error, the run goes on, and a run that would have ended with code 0 ends with code 1. The reason for ending stays what it was.
- **Option changes.**
  - The row of `--timing-checks` in CLI.md 2.2 loses its "until P6 M3" sentence.
  - `--timing-checks=off` is unchanged.
  - With `--timing-checks=off`, `--timing-violations` changes nothing.

## 7. Limits

- **Selection.** Limits are constant expressions. They are selected with min:typ:max as path delays are, and scaled and rounded at the module's precision (30.5.1, 3.14.1).
- **A negative limit on a check whose table says non-negative** (every check other than `$setuphold`, `$recrem` and `$nochange`'s offsets).
  - slang already warns (`-Wnegative-timing-limit`).
  - kirimasim uses 0, and the check never reports. Each table says that a limit of 0 gives no violation.
- **A negative limit of `$setuphold` or `$recrem`.**
  - Until M4, it is used as 0, with the warning `kirima-negative-timing-limit` at its position.
  - 31.9.4 lets such models run without the negative-limit option. Their delayed signals are then copies.
- **`$width`.** A threshold greater than or equal to the limit makes the check never report. That follows from its inequality, and is not an error.

## 8. SIR and the kernel

- **SIR.** One `timing-check !cN` row per check and instance, beside the `module-path` rows. It holds:
  - the kind;
  - the reference and data terminals as slot ranges;
  - the two edge sets;
  - the two condition evaluator IDs and their modes (deterministic or not);
  - the selected limits, threshold, offsets and flags;
  - the notifier variable, if any;
  - the source position and the text the report names.
- **The verifier checks:**
  - terminals are nets of the instance;
  - each kind has its arguments;
  - `$width`, `$period` and `$nochange` have an edge;
  - `$nochange` has only `posedge` or `negedge`;
  - the notifier is a variable of one bit;
  - the delayed signals are kept as M3a made them.
- **The kernel.**
  - The kernel keeps the state of each check in the Context: timestamps, the window state of the skew checks, and the timers.
  - The rule of each check is in one place, the timing-check evaluator, for both tiers.
  - The VM and native code only transport the condition values.
- **The SIR text** (`--dump-sir`) shows the rows.
  - SIR v1's grammar is not frozen by this addition, as for module paths.

## 9. Tests

- **A plain reference**, `tools/timing_check_reference.py`.
  - It takes a check and a list of timed events, with transitions and condition values.
  - It returns the violations, from the tables of section 3 alone. It shares no code with the kernel.
- **A generated matrix** (`tools/gen_timing_check_eval_matrix.py`). Each case runs on `--tier=vm` and on `--tier=native`, and its expected output comes from the reference. It covers:
  - check;
  - order and distance of the two events against the limits, with events at the same time and zero limits;
  - the order of commits within one time slot, by process and by `#0`;
  - the condition's value (0, 1, x, z) with each form;
  - edge set, with x and z transitions;
  - the notifier's start value (0, 1, x, z, none);
  - the width of a vector terminal.
- **Separate cases:**
  - the skew checks' flags and dormancy, with the waveforms that Figures 31-1 to 31-3 describe, written anew;
  - `$nochange` offsets;
  - the reports, the end count and `--timing-violations`;
  - the forms reported as unsupported.
- **A flip-flop model** with a UDP that reads its notifier. A setup violation leaves its output at x on both tiers, whatever the order of the stimulus within the time slot.
- **sg13g2 and sky130 with the checks on** (outside the repository, as in M3a).
  - Clean stimulus gives no violation and the same outputs as with the checks off.
  - Stimulus that breaks setup, hold, recovery, removal and width gives the expected violations.
- **Existing expectations.**
  - The `_on` cases of `gen_timing_check_matrix.py` and the timing-check case of `gen_specify_matrix.py` expect the M3a error.
  - They change, in a commit of their own, to expect runs.

## 10. Rows of UNSPECIFIED_BEHAVIOR

- **O8.** The region of the checks: section 2. Conditions are read, and notifiers written, in Pre-Postponed. The outcome depends on times, not on the order of commits.
- **O9.** The readings of section 3:
  - the combined checks as their pairs, including one zero limit;
  - one report per timecheck event against the latest timestamp;
  - the latest edge replaces the timestamp;
  - the skew checks' states, flags and timer at the end of the slot;
  - `$nochange`'s window and edges.
- **O10.** Notifier from x to 1. One-bit notifiers.
- **O11.** Negative limits before M4: section 7.

## 11. Approvals this proposal needs

1. **The point of evaluation:** Pre-Postponed of the same time slot, with conditions read and notifiers written there (section 2, O8).
2. **The readings of the checks** (section 3, O9), and the event, condition and vector rules (section 4).
3. **Notifiers:** x becomes 1. Only one-bit notifiers (section 5, O10).
4. **Reports and exit code:**
   - the report line;
   - the end count;
   - `--timing-violations=warn|fail` with `warn` as the default (section 6).
5. **Limits:** negative limits as 0 until M4, with the warning `kirima-negative-timing-limit` for the two combined checks (section 7, O11).
6. **SIR and the tests:** the `timing-check` rows, the reference and the matrix (sections 8 and 9). The expectation changes of the M3a error come in a commit of their own.
