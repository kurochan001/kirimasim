# P6 M3a and M1a: cell libraries with the timing checks off

[日本語](p6-checks-off-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `7350d55e`. Status: **approved on 2026-12-05**, all five items of section 7. This is the first specification proposal of M0 of the [P6 timing plan](p6-timing-plan.md), for the two steps that the [cell-library survey](p6-cell-library-survey.md) puts first. With both, the IHP sg13g2 library runs with its timing checks turned off. Nothing in `docs/spec/` or the code changes with this note. The amendments are listed in section 7, and are made only after a person approves them.

## 1. What it adds

- **M3a.**
  - The front end accepts every timing check of 31.3 and 31.4 in every form.
  - A new option, `--timing-checks=on|off`, turns the checks off.
  - The delayed signals that a check names are driven as copies of their originals, as 31.9.4 requires.
- **M1a.**
  - Edge-sensitive paths with a condition (30.4.4.3).
  - A simple `ifnone` whose pair also has edge-sensitive paths with conditions (30.4.4.4).
  - The `edge` keyword on a path (30.4.3).
  - The combination that 30.4.4.4 forbids, reported as an error of the design.

Out of scope here, and kept as unsupported: evaluating the checks (M3), negative limits and implicit delayed signals (M4), pulse controls (M2), vector and other terminals (the rest of M1).

## 2. The option

`--timing-checks=on|off`. The default is `on`.

- **`off`.** No check is evaluated and no notifier is written. The standard foresees an option that turns every check off (31.9.4). The information line at the start of a run already lists every argument, so it shows this one too.
- **`on`.** Until M3, every timing check is a positioned error: "timing check `$<name>` is not implemented yet; `--timing-checks=off` runs without timing checks". After M3, the checks run. A check is never a warning followed by a run without it.
- `parse` and `--dump-sir` follow the same rule.
- The value for negative limits comes with M4's proposal.

## 3. What the front end accepts

The front end accepts all twelve checks with every optional argument:

- conditions after `&&&`;
- edge-control specifiers;
- notifiers;
- delayed reference and delayed data arguments;
- limits written as constant expressions, specparams and min:typ:max.

slang's checks of legality stay as slang reports them; kirimasim adds no rule and loosens none. While the checks are off, nothing of a check reaches SIR except its delayed signals (section 4).

## 4. Delayed signals are copies

31.9.4: when negative limits are not enabled, and also when an option turns every check off, the delayed reference and data signals become copies of the originals. Negative limits come only with M4, so in M3a every delayed signal is a copy, whether the checks are on or off.

- **What is copied.** For each delayed reference or delayed data argument, the delayed signal is driven by a copy of the check's reference or data signal. This is the terminal named in the check, its select included.
- **One copy per pair.** Each pair of delayed signal and original gets one copy. Several checks that name the same pair share it: 31.9.1 gives each signal a single delayed signal, and in sg13g2 `delayed_CLK` appears in three checks.
- **Two originals.** A delayed signal named for two different originals is reported as unsupported. The standard does not define it.
- **How the copy is made.** It is a continuous assignment with zero delay, from the original to the delayed net. One function of the front end lowers it, from a check's delayed arguments, as it lowers any `assign`.
  - It updates in the Active region of the original's change, as such an assignment would.
  - It drives with the strength of a continuous assignment (strong), whatever the original's strength.
  - Both readings are recorded in UNSPECIFIED_BEHAVIOR (section 7).
- **Nets only.** The delayed signal must be a net. A variable is reported as unsupported, because 31.9 does not say whether a variable is allowed (not confirmed).
- **Implicit delayed signals** (a check with no delayed argument) are not created. 31.9.1 creates them only for negative limits, which M4 adds.

## 5. Conditional edge-sensitive paths and `ifnone`

These extend the [state-dependent contract](specify-state-dependent-proposal.md). Its sections 2 to 6 still apply.

- **When a path is eligible.** An edge-sensitive path with a condition is eligible for a change of its source when two things hold:
  - the change matches its edge, by the edge rules of `valsem`, as for edge-sensitive paths without a condition;
  - its condition is enabled at selection, by the conversion of section 2 of that contract.
- **Declarations of one pair** must differ in edge, in condition, or in both, and must name the port the same way (30.4.4.3). slang's `dup-timing-path` warning stays as slang reports it.
- **`ifnone`.** A simple `ifnone` may have conditional edge-sensitive paths among its corresponding paths (30.4.4.4, second rule). The fallback is used only when the least significant bit of every corresponding condition is 0.
  - A change that does not match a path's edge does not make that path's condition 0. If the condition is enabled but the edge does not match, neither that path nor the fallback is eligible, and the output changes at functional arrival.
  - This reading is recorded in UNSPECIFIED_BEHAVIOR.
- **`ifnone` beside an unconditional simple path** for the same pair is an error of the design that names 30.4.4.4. Today it is reported as not implemented ([2023 check](p6-specify-2023-check.md), item 2).
- **Not yet supported.** `ifnone` beside an unconditional edge-sensitive path stays unsupported. The libraries do not use it, and its reading needs its own decision.
- **The `edge` keyword** means posedge or negedge (9.4.2). The existing edge rules of `valsem` decide it.

**SIR, the verifier and the kernel.**

- SIR's path rows already carry the edge, the kind of enable, the condition and the group, so the format does not change.
- The verifier's rule that a conditional path or fallback must be a simple path becomes the rule of 30.4.4.4: the fallback is simple, and its corresponding conditional paths may be edge-sensitive. This is in `src/sir/module_path.cpp`, and `Scheduler::configureModulePaths` in `src/kernel/module_path.cpp` holds the same rule.
- The kernel's selection filters by edge before it applies the enable, in one place, for conditional and unconditional paths alike.

## 6. Tests

- **Checks.**
  - A matrix of check (all twelve) × delayed arguments (none, reference, data, both, with a select) × option (`on`, `off`) × tier.
  - With `on`, the matrix expects the positioned error.
  - With `off`, it expects the copies: the delayed signals follow their originals in the same time slot.
  - Cases for a pair shared by several checks, a delayed signal for two originals (unsupported), and a variable as a delayed signal (unsupported).
- **Paths.**
  - A matrix of edge (posedge, negedge, `edge`, none) × condition value (0, 1, x, z, and `2'bx0`) × transition of the source (the six edges and the transitions to and from z) × `ifnone` present or not × number of delays × tier.
  - Cases for the 30.4.4.4 error and for `ifnone` beside an unconditional edge-sensitive path (unsupported).
- **Expected values.** They come from the clauses named above.
- **Icarus 13.0.** It also makes the delayed signals copies, and applies path delays with `-gspecify`. Its results are recorded beside kirimasim's where it runs a case. It reports `ifnone` on edge paths as not supported.
- **Acceptance.** sg13g2's flip-flops and latches, and a small netlist of its cells, run with `--timing-checks=off` on the VM and on native. Their outputs equal those of Icarus 13.0 with `-gspecify` on the same stimulus, and any difference is explained by clause.
- **No cost when unused.** PerfCount and the fixed 25 do not change.

## 7. Approvals this proposal needs

1. **CLI.md:** the option `--timing-checks=on|off` (section 2).
2. **SIR_SPEC:** the verifier's rule for conditional and fallback paths (section 5).
3. **UNSPECIFIED_BEHAVIOR:**
   - one new row, for the delayed copy: when it updates and with which strength;
   - one new row, for the readings of the [2023 check](p6-specify-2023-check.md) items 3 to 5, with the edge reading of section 5 added.
4. **The two specify contracts:** the wording fixes of the 2023 check (items 1 and 7).
5. **The plan's order:** M3a and M1a first, as the [survey](p6-cell-library-survey.md) proposes, with sg13g2 as the first candidate for M8.
