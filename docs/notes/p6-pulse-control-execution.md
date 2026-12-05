# P6 M2: pulse control at module path outputs runs

[日本語](p6-pulse-control-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This records the implementation of the [approved proposal](p6-pulse-control-proposal.md), M2 of the [P6 timing plan](p6-timing-plan.md), which came after M4 ([record](p6-negative-limits-execution.md)) by the amended order. The expectation change went first in a commit of its own: of the four pulse-control rejections of `tools/gen_specify_matrix.py`, the two declarations after a path now expect the error of 30.7.4, and the two `PATHPULSE$` cases were removed, as those designs now run.

## What runs

- **`PATHPULSE$`** for a module and for a path (30.7.1). A path's comes first, then the module's, then the percentages of the options. The values are scaled and rounded as path delays are, `--mintypmax` chooses among `min:typ:max`, a negative value or one with x or z is 0, and one value gives both limits. A path's `PATHPULSE$` names the first input and the first output of a declaration and applies to every path of every declaration that has them.
- **The options** `--pulse-reject`, `--pulse-error`, `--pulse-style` and `--show-cancelled` (CLI.md 2.2), read once at elaboration.
- **The declarations** `pulsestyle_onevent`, `pulsestyle_ondetect`, `showcancelled` and `noshowcancelled`, for each bit of the outputs they list. The options override them.
- **The procedure of section 4** at each destination bit, on both tiers. Figures 30-5 to 30-9 come out as the proposal says, 30-6 read as reject 0 and error 100% (O15).
- **Notes.** `--report-pulses` names each outcome at a module path output: rejected, cancelled, filtered to x, or shown as x. Other delays keep their note, one for each instruction.
- **Errors:** a `PATHPULSE$` whose error limit is below its reject limit; a style or showcancelled declaration of an output after a path declaration to it (slang's warning `invalid-pulsestyle` stays); a bad value of an option; an error percentage below the reject percentage.
- **Warnings:** `kirima-pulse-style-redeclared` for a second declaration of the same kind, which applies; `kirima-pathpulse-ignored` for a path's `PATHPULSE$` that names no declaration by its first input and first output.
- **Under the defaults** every result is as before. PerfCount's expected values did not change.

## Where the rules live

- **Limits and declarations:** `Lowerer::pulseControls` (`src/front/lower_module_path.cpp`) reads them for each instance, from all the specify blocks of its module, before `Lowerer::prepareModulePaths` makes the rows; `Lowerer::pulseLimitTicks` converts a limit. The options reach the Lowerer as `front::PulseOptions`.
- **The row:** `sir::ModulePath` gains `pulseLimits`, `pulseReject`, `pulseError`, `onDetect` and `showCancelled`, optional fields of SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them. `sir::verifyModulePaths` checks the rules of SIR_SPEC's P6 M2 paragraph.
- **The procedure:** `Scheduler::driveModulePath` (`src/kernel/module_path.cpp`) for both tiers, with `kernel::pulseBelow`, which compares percentages exactly without overflow. The first scheduled transition of a bit stays where it was before M2; the later ones wait in a list held by the Context, and `Scheduler::nextModulePathTransition` schedules the next one when one is committed. Under full inertial filtering a pulse is always removed, so no path is selected for it, except to name the outcome under `--report-pulses`; conditions are now read only when a path is selected.
- **Notes:** the VM's pulse hook keeps the outcomes of an instruction and prints them after it.

## Found during the implementation

- **A second `PATHPULSE$` of a name** cannot reach the front: the specparams of all the specify blocks of a module share its scope, where slang reports the second as a redefinition. The test expects slang's error.
- **slang gives both values of a `PATHPULSE$` the type of the first.** `(1'bx, 4)` makes a one-bit specparam, so the error limit 4 is truncated to 0. Whether IEEE 1800-2023 6.20.5 means one type for both values is not confirmed; the test writes `(4'bx, 4)`. No issue was filed upstream.
- **A style for part of a destination.** A declaration may list a bit of a vector output. A path to the whole vector, whose bits then differ in style or showcancelled setting, is reported as unsupported, unless an option decides for every bit.

## Tests

- `tools/gen_pulse_control_matrix.py`, run by `cli/specify_p6` on both tiers: 42 cases and 12,795 expected lines.
  - Pulse widths from negative to wider than the delay, high and low, to x and to z, and bursts that leave several transitions pending.
  - Limits: default, the module's `PATHPULSE$` (a pair, one value, zero), a path's, a path's over the module's; and the percentages 0/0, 50/50, 50/100, 0/100, 25/75 and 100/100.
  - Every combination of style and showcancelled by declaration, and four overrides by option.
  - Kinds of path: parallel, full, edge-sensitive (posedge and negedge with their own delays), conditional and `ifnone`, a bit of a vector, a three-state driver with two sources (alone and beside a pulldown, which shows the strength of the x), and two declarations that share a source in either order, where the first gives the limits.
  - Separate cases: Figures 30-5 to 30-9; the values of `PATHPULSE$` (scaled, `min:typ:max` under `typ` and `max`, rounded reals, negative, unknown, one value); the two warnings; the notes; the errors; a partial style, unsupported and overridden.
- The expected values come from `tools/module_path_reference.py`, extended with section 4. It shares no code with the kernel.
- Unit tests: seven `ModulePathPulses` tests of the kernel's procedure, its exact comparison and the rows it refuses, and two `ModulePathSir` tests of the fields' text form, verification and run, and of six rows the verifier refuses.
- `tools/mutants.py` gains 27 mutants, and seven mutants of M1's selection were moved onto the rewritten code. Each was caught when it was added.

## Cell libraries and other simulators

- None of the three surveyed libraries uses pulse control ([survey](p6-cell-library-survey.md)), so M2 changes nothing for them: their designs take the defaults.
- Icarus 13.0 and 14.0 (devel, `ca6b8d3`) are no reference: they ignore `PATHPULSE$` and the style declarations (proposal, "Not confirmed"). How other simulators place the x of on-detect with several pending transitions is not confirmed.

## Not yet done

- SDF values for the limits (30.7.3) come with M6.
- The C entry `kirima_net_api::paths`, which generated code does not use, has no pulse fields: rows registered through it take the defaults.
