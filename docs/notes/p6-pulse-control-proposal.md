# P6 M2: pulse control

[日本語](p6-pulse-control-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `f1f58d0e`. Status: **approved on 2026-12-06** under the maintainer's standing approval of the recommended choices, all six items of section 10. This is the specification proposal for M2 of the [P6 timing plan](p6-timing-plan.md), which comes after M4 ([record](p6-negative-limits-execution.md)) by the amended order. The clauses are 30.7 to 30.7.4.2 of IEEE 1800-2023, with 30.4 and 30.5. They are paraphrased here, never quoted.

## 1. What it adds

Today kirimasim filters pulses at a module path output with full inertial behaviour, the default of 30.7: both pulse limits equal the delay, and a negative pulse is cancelled without a trace (the [specify contract](specify-p1-proposal.md), section 4). Every pulse-control declaration is reported as unsupported ("specify pulse control"). M2 adds:

- **`PATHPULSE$` specparams** for a whole module and for one path (30.7.1).
- **Two options** that set the reject and error limits as percentages of each path transition delay (30.7.2).
- **The on-event and on-detect styles** of filtering to x (30.7.4.1), by declaration and by option.
- **`showcancelled` and `noshowcancelled`** (30.7.4.2), by declaration and by option, with the error of a declaration that follows a path to its output.
- **`--report-pulses`** names each of the new outcomes.

Only module paths take these controls. Gate, continuous-assignment and net delays keep their inertial behaviour (C5, O13). SDF values for the limits (30.7.3) come with M6. None of the three surveyed cell libraries uses pulse control ([survey](p6-cell-library-survey.md)), so M2 serves designs written to the standard.

## 2. The options

| Option | Meaning |
| --- | --- |
| `--pulse-reject=<percent>` | The reject limit of every module path transition delay without a `PATHPULSE$`, as a percentage of that delay: an integer from 0 to 100. Default 100 |
| `--pulse-error=<percent>` | The error limit, in the same way. Default 100. An error limit below the reject limit is an error of the command line (exit 2): 30.7.2 calls it an error, and kirimasim stops rather than raise the error limit |
| `--pulse-style=on-event\|on-detect` | When given, every module path output takes this style, over its declarations (30.7.4.1). Absent: the declarations decide, and on-event where there is none |
| `--show-cancelled=on\|off` | When given, every module path output shows or hides negative pulses, over its declarations (30.7.4.2). Absent: the declarations decide, and off where there is none |

They are read once, at elaboration, as `--negative-timing-checks` is. Their names are kirimasim's own.

## 3. The limits of a path transition

- Each of the twelve transition delays of a module path has a reject limit r and an error limit e.
- **Precedence:** a `PATHPULSE$` that names the path, then the module's `PATHPULSE$` without a path, then the percentages of the options (30.7.1, 30.7.2).
- **`PATHPULSE$` values** are constant `min:typ:max` expressions in the module's time unit, chosen by `--mintypmax` and scaled and rounded as path delays are. A negative value, or one with x or z, is 0, as a path delay's is. One value gives both limits. The pair applies to every transition of the path.
- **An error limit below the reject limit** in a `PATHPULSE$` is a declaration error (30.7: the error limit is never below the reject limit).
- **Percentages** compare exactly, without rounding: a width w meets the limit P of a delay d when 100 × w ≥ P × d.
- **A `PATHPULSE$` that names a path** names the first input and the first output of a path declaration, and applies to every path of that declaration: each source and destination, and each bit. One that names the first input and first output of no declaration is ignored, as 30.7.1 says, with the warning `kirima-pathpulse-ignored`. When several declarations have that first input and first output, it applies to all of them.
- **A limit above the delay** acts as the delay: only pulses narrower than the delay reach the filter (30.7's definition of a pulse), so no rule is needed for it.
- **Which path's limits.** A transition at a destination takes its delay from the path that the existing selection chose (the latest source event, then the smallest delay; 30.5). It takes its limits from the same path. When several paths give that delay for the same source event, the first of them in source order gives the limits.

## 4. Pulses at a path output

Each bit of a destination keeps its committed value and the transitions it has scheduled, in time order. Under the default limits there is at most one, as today. When the destination's functional value becomes v at time t, with s the time of the selected path's source event, let L be the value of the last scheduled transition (the committed value when none is pending) and T_L its time:

1. **v equals L,** value and strength: nothing changes (as today).
2. **Nothing is pending:** v is scheduled at max(t, s + d(L→v)) (as today).
3. **v differs from L in strength only:** a change of strength is not an edge of a pulse. L's transition is removed and the procedure starts again with the transition before it as L (as today).
4. **Otherwise** v forms a pulse with L's transition. Its new transition would come at T = max(t, s + d(L→v)), and the width of the pulse is w = T − T_L:
   - **w ≤ 0, a negative pulse** (30.7.4.2). Without showcancelled, L's transition is removed and the procedure starts again (as today). With showcancelled, every pending transition at or after T is removed, and T_max is the latest of their times. On-event: the output becomes x at T and v at T_max. On-detect: every pending transition is removed, and the output becomes x at t and v at T_max.
   - **0 < w < r:** the pulse is **rejected.** L's transition is removed and the procedure starts again (as today, where r is the delay).
   - **r ≤ w < e:** the pulse is **filtered to x** (30.7.4.1). On-event: L's transition becomes a transition to x at T_L, and v is scheduled at T. On-detect: every pending transition is removed, and the output becomes x at t and v at T.
   - **w ≥ e:** the pulse **passes:** v is scheduled at T, after L's transition.
- **An x of zero length is not published.** When x would begin and end at the same time, the step behaves as a cancelled pulse without showcancelled. This is Figure 30-9 under on-event.
- **The strength of the x** spans every value it hides. Its interval runs from the lowest to the highest strength among the value before the first removed or changed transition and each removed or changed value. A strong 0 and a strong 1 give StX, and a strong 0 and z give StL, whose logic value is x.
- **Under the defaults** (both limits 100%, on-event, noshowcancelled), steps 1 to 4 do exactly what kirimasim does today, so existing results and PerfCount values do not change.

The figures of 30.7 come out as drawn:

- **Figure 30-5:** the pulse of width 2 is rejected.
- **Figure 30-7:** x from 15 to 16 on-event, and from 11 to 16 on-detect.
- **Figure 30-8:** x from 22 to 24 on-event, and from 12 to 24 on-detect.
- **Figure 30-9:** nothing on-event, and x from 14 to 24 on-detect.
- **Figure 30-6** says that both limits are 0, but draws x from 14 to 18 on-event and from 12 to 18 on-detect. By the rules of 30.7, a pulse of width 4 meets an error limit of 0 and passes. The drawing comes out with reject 0 and error 100%, which is how the tests read it (O15).

## 5. Declarations of style and showcancelled

- `pulsestyle_onevent`, `pulsestyle_ondetect`, `showcancelled` and `noshowcancelled` apply to each bit of the outputs they list, for every path to that bit in the module.
- **The error of 30.7.4.1 and 30.7.4.2.** A declaration that lists an output which an earlier module path declaration of the module has as a destination is a declaration error. "Earlier" means in source order. Like slang, kirimasim compares the output by name. slang reports this as the warning `invalid-pulsestyle`, which stays; kirimasim adds the error at the same terminal, as the standard calls it an error.
- **A second declaration of the same kind** for a bit (two styles, or showcancelled and noshowcancelled) is legal, since both come before every path of the output. The later one applies, with the warning `kirima-pulse-style-redeclared` at it.
- A declaration for an output with no path has no effect.
- The options of section 2 override the declarations.

## 6. Reports

With `--report-pulses`, each outcome at a module path output is a note at the place where today's notes for that output appear, at the time the pulse is detected:

- "module path rejected a pulse at T", which today's note "inertial delay removed a pulse" replaces for module paths;
- "module path cancelled a pulse at T";
- "module path filtered a pulse to x at T";
- "module path showed a cancelled pulse as x at T".

No existing expectation contains a note for a module path, so no expectation changes. Other delays keep today's note.

## 7. SIR, the kernel and the VM

- **SIR.** The `modulePath` row gains optional fields:
  - `pulseLimits`: percentages or ticks;
  - `pulseReject` and `pulseError`, the two values. When absent, the row takes the percentages 100 and 100. The text form shows ` pulse=(r%,e%)` or ` pulse=(r,e)` when they are not the default.
  - `onDetect` and `showCancelled`, false when absent, shown as ` on-detect` and ` showcancelled`.

  The front folds the options into these fields. The verifier checks that percentages are at most 100, that the error limit is not below the reject limit, and that ticks do not pass the largest time. It also checks that the rows of one destination bit agree on both flags. No SIR v1 grammar is frozen by this addition. The reviewed contract `docs/spec/sir-v1-contract.txt` takes the fields.
- **Kernel.** `ModulePathSpec` gains the same fields. `Scheduler::driveModulePath` is the one place that applies section 4, for both tiers. A destination bit keeps its first pending transition where it keeps it today. Later ones go in a list held by the Context, which runs without these controls never use, so they keep their cost. `PulseKind` gains the four outcomes, and the signature of the hook does not change.
- **VM.** It passes the fields and prints the notes of section 6.

## 8. Tests

- **The matrix.** A generator, `tools/gen_pulse_control_matrix.py`, run on both tiers. Its axes:
  - pulse width, from negative to wider than the delay, against both limits;
  - limits by default, by percentages (0, 50, 100, and reject below error), by the module's `PATHPULSE$` and by a path's;
  - style and showcancelled, by declaration and by option;
  - the transition (rise and fall delays that differ, to z, to x);
  - the kind of path: parallel, full, edge-sensitive, conditional, and a bit of a vector.

  The expected values come from the plain reference `tools/module_path_reference.py`, extended with section 4. This is M2's exit criterion in the plan.
- **Separate cases:** Figures 30-5 to 30-9 (30-6 read as in section 4), and `PATHPULSE$` naming a later terminal of a declaration (ignored, with the warning). The errors: an error limit below the reject limit, a declaration after a path, a bad option value, and an error percentage below the reject percentage. Also a redeclared style, and the notes of `--report-pulses`.
- **Other tests:** unit tests for the kernel's procedure and for the rows the verifier refuses; new mutants in `tools/mutants.py`; PerfCount values unchanged.

## 9. Rows of UNSPECIFIED_BEHAVIOR

A new row **O15**, the readings of 30.7:

- the limits of a transition come from the path that gave its delay, the first in source order on a tie;
- percentages compare without rounding;
- pending transitions follow section 4, and on-detect hides every pending transition;
- with on-event, a shown negative pulse is x from the new transition's time to the latest removed one;
- an x of zero length is not published;
- the x spans the strengths it hides;
- a change of strength alone is not an edge of a pulse;
- a second declaration of the same kind applies, with a warning;
- an unmatched path-specific `PATHPULSE$` is ignored with a warning;
- Figure 30-6 is read as reject 0 and error 100%.

C5 notes that module paths take these controls.

## 10. Approvals this proposal needs

1. **The four options** (section 2, CLI.md).
2. **The limits** and their precedence, values and selection (section 3, O15).
3. **The procedure** at a path output, and the x it publishes (section 4, O15).
4. **The declarations** and their error and warning (section 5).
5. **The notes** of `--report-pulses` (section 6).
6. **SIR, the kernel, the VM and the tests** (sections 7 and 8).

## Not confirmed

- Whether an erratum corrects the limits that Figure 30-6 states. The 2023 text was checked; earlier editions and errata lists were not.
- How other simulators place the x of on-detect when several transitions are pending, and whether they hide every pending transition as section 4 does.
- **Icarus** is no reference. Icarus 13.0 and 14.0 (devel, `ca6b8d3`) ignore `PATHPULSE$` with no message and keep full inertial filtering. They warn that `pulsestyle_ondetect` and `showcancelled` are not supported and ignore them. Checked on 2026-12-06 with a buffer of delay 10, `PATHPULSE$a$y = (2, 5)` and pulses of width 1, 3 and 6: no pulse reached the output on either version. Verilator does not run specify blocks.
