# P6 M3a and M1a: what runs

[日本語](p6-checks-off-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. This note records the implementation of the [approved proposal](p6-checks-off-proposal.md) (M3a and M1a of the [P6 timing plan](p6-timing-plan.md)).

## What runs

- **`--timing-checks=on|off`** (CLI.md 2.2).
  - **`off`:** every timing check of 31.3 and 31.4 is accepted, in every form, and none is evaluated. No notifier is written.
  - **`on`, the default:** each timing check is reported as unsupported, at its position, and the message names the option. A note on the next line says that `--timing-checks=off` runs the design without timing checks, as the proposal (section 2) gives. P6 M3 makes the checks run ([record](p6-timing-checks-execution.md)); this error is gone since then.
  - The delayed signals of `$setuphold` and `$recrem` are copies of their originals (31.9.4, UNSPECIFIED_BEHAVIOR O7). There is one copy per pair of delayed signal and original. It is made by `Lowerer::lowerDelayedSignals`, through the same `lowerCont` as an `assign`.
  - These are reported as unsupported: a delayed signal named for two originals, a variable as a delayed signal, and a select that is not constant. A check without delayed arguments makes no implicit delayed signal; that comes with M4.
- **Module paths.**
  - Edge-sensitive paths with a condition (30.4.4.3).
  - A simple `ifnone` beside them (30.4.4.4).
  - The `edge` keyword (30.4.3), shown as `edge=both` in `--dump-sir`.
  - The rules live in one place each:
    - the SIR verifier, `src/sir/module_path.cpp`;
    - `Scheduler::configureModulePaths`, which holds the same rule;
    - `Scheduler::captureModulePathSources`, which decides for each path whether the change matched its edge.
  - The selection in `Scheduler::driveModulePath` is unchanged. It already read an enabled condition as blocking `ifnone`, whether the edge matched or not (O6).
- **The 30.4.4.4 error.** An `ifnone` beside an unconditional simple path for the same input and output is an error of the design, and the message names the clause. Beside an unconditional edge-sensitive path, it stays unsupported.

## Tests

`cli/specify_p6` runs two generated matrices on `--tier=vm` and on `--tier=native`: 64 cases and 128 runs. The expected values come from the clauses, not from simulator output.

- **`tools/gen_specify_edge_matrix.py`**
  - The main matrix: edge (posedge, negedge, `edge`, none) × condition value (0, 1, x, z, `2'bx0`) × the 12 changes between 0, 1, x and z × with or without `ifnone` × 1, 2 or 6 delays. This is 1,441 expected lines in one design: 576 changes take the path's delay, 288 take the `ifnone` delay, and 576 change at functional arrival.
  - Two full connections with two sources.
  - The 30.4.4.4 error.
  - The unconditional edge-sensitive case that stays unsupported.
- **`tools/gen_timing_check_matrix.py`**
  - All twelve checks with `on` and `off`.
  - Conditions, edge-control specifiers, specparams, min:typ:max and no notifier.
  - The delayed arguments (none, reference, data, both, a select) of both checks that have them.
  - One pair shared by two checks, in two instances.
  - The two unsupported forms.
  - `--dump-sir` with each option.

Nine existing expectations, in four files, were changed in a commit of their own (`5d60afcb`), before this one, with the reasons given there.

## Comparison with Icarus 13.0

The whole IHP sg13g2 library was run with `--timing-checks=off` on both tiers, and with Icarus 13.0 using `-gspecify`. This is the cell file and the UDP file at `e73adb40`: 84 cells, 76 of them with outputs.

- **Stimulus.** A testbench drove every cell from a fixed pseudo-random sequence for 400 steps, changing one input of each cell per step from time 1. It sampled the outputs in the middle of each step. One run used 0 and 1; the other also used x.
- **Result.** All 30,400 lines were equal in both runs, on the VM and on native.
- **Where they differ.** Two stimulus patterns differ, and both are races that the standard leaves open (4.7):
  - Several inputs of one cell changing in the same time slot. For example, a latch's data and its gate change together. The result then depends on which change is evaluated first.
  - Stimulus at time 0. It races the first evaluation of continuous assignments and primitives (SCHEDULER_SPEC.md 6.1). kirimasim gives a flip-flop's reset its value there, where Icarus leaves the output at x until the next event.

  Not run as a test in the repository: the library is not copied into it.
- **Not comparable.** Icarus 13.0 rejects edge-sensitive paths with a condition and the `edge` keyword as a syntax error. The matrix's expected values come from the clauses alone. In sg13g2 all 267 path delays are 0, so this comparison checks the logic, the UDPs, the selection of paths and the delayed copies, but not the delay values.
