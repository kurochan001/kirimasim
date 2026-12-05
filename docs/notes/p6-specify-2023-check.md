# P6 M0: the specify contracts against IEEE 1800-2023

[日本語](p6-specify-2023-check.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `402a5ba3`. This is part (1) of M0 of the [P6 timing plan](p6-timing-plan.md). The two approved specify contracts, the [scalar contract](specify-p1-proposal.md) and the [state-dependent contract](specify-state-dependent-proposal.md), were checked against IEEE 1800-2017 only, and both recorded the 2023 check as not confirmed. This note compares each of their rules with the 2023 text, and paraphrases the standard without quoting it.

Read in 2023: clause 30 (30.1 to 30.7.4.2), 6.20.5 with Table 6-11, 28.16, 9.4.2, 3.14.1 and 4.4.2. About twenty small inputs were run on a dev build of `e4500db0` to see where slang and kirimasim draw the lines that the contracts leave implicit. The two findings that change behaviour (items 1 and 2 below) were run again on `ea4c35ed`.

No change between the editions can be seen: the 2023 text of clause 30 has no change marks, and its front matter says only that the revision corrects and clarifies 2017.

## Rules that agree

**Scalar contract.**

| Rule | 2023 |
| --- | --- |
| Scalar input nets to wire or tri outputs, with `=>`, `*>`, posedge, negedge or no edge | 30.4.1, 30.4.5 and 30.4.6, as a subset. The `edge` keyword is missing; see item 6 |
| The mapping of 1, 2, 3, 6 and 12 delays to transitions | Table 30-2. The contract rightly does not use the gate rule of 28.16 for transitions to z |
| Omitted transitions to and from x: the smallest delay into x, the largest out of x | 30.5.2 and Table 30-3 |
| Choosing min, typ or max; negative delays clamped to 0; rounding at the module's precision | 30.5.1 and 3.14.1 |
| Edges come from `valsem`; no qualifier means any change | 30.4.3 and 9.4.2 |
| The most recent eligible source wins, and a tie goes to the smallest delay | 30.5.3 and its first example |
| The later of functional arrival and source time plus path delay | 30.6 |
| Polarity and the data source do not affect execution | 30.4.3 and 30.4.7 |
| Pulse limits default to the delay; negative pulses are cancelled | 30.7 and 30.7.4.2 (run: a pulse exactly as wide as the delay passes, and a shorter one is rejected) |

**State-dependent contract.**

| Rule | 2023 |
| --- | --- |
| Simple `if` and `ifnone`, with paths of several terminals split into pairs | 30.4.4.2, 30.4.6 and 30.4.4.4 |
| Operands: local nets and variables, specparams, constant selects | 30.4.4.1, as a subset (2023 does not require the selects to be constant) |
| Operators | Table 30-1. slang enforces it, and rejects `<`, `===` and `+`. The contract's text leaves out the reduction operators, which are implemented |
| The least significant bit decides: 0 disables, and 1, x and z enable | 30.4.4.1 |
| `ifnone` applies only when every corresponding condition is 0; an x or z blocks it; an `ifnone` with no corresponding path is an unconditional path | 30.4.4.4 and 30.4.4.1 |
| Several conditions may be on at once | The second example of 30.5.3 |

## Findings

In order of importance.

1. **Parameters in path delays.** Table 6-11 does not allow parameters in specify blocks, and 30.5 limits delay values to literals and specparams. kirimasim accepts `(a => q) = P;` with slang's default warning (`-Wspecify-param`) and runs it. That is slang's default, so kirimasim does not loosen slang. The scalar contract's words "parameter overrides" (`specify-p1-proposal.md`, section 1) should say that they mean a specparam whose value comes from a parameter, which is legal. Proposed: amend the wording; no change in behaviour.
2. **`ifnone` beside an unconditional path for the same pair is illegal, but is reported as not implemented.** 30.4.4.4 makes the combination illegal. kirimasim exits with code 2, but its message reads "unsupported: specify fallback with an unconditional or edge-sensitive path (not implemented yet)" (`Lowerer::finishModulePaths`, `src/front/lower_module_path.cpp`), and `kirimasim parse` passes with only slang's duplicate-path warning. Proposed: report it as an error of the design that names 30.4.4.4, in M1a, where that message is split anyway (`ifnone` beside edge-sensitive paths becomes legal there).
3. **Which paths are active (30.5.3) can be read two ways.** The standard says that the active paths are those whose input changed most recently and whose condition is true or absent. The contract applies the conditions first and then takes the most recent change among the enabled paths. Under the other reading, a newest change whose path is disabled leaves no path active.
   - Example: `b => q` with delay 9, unconditional; `if (c) a => q` with delay 2 and c = 0. b changes at 18 and a at 20. The contract publishes at 27.
   - Proposed: record the contract's reading as a row of UNSPECIFIED_BEHAVIOR.
4. **With no active path, the output changes at functional arrival.** The standard does not cover this case, and the effect is visible. With only `(posedge a => (q : a))`, a falling output changes at once; with every condition 0 and no `ifnone`, it does too. Proposed: record it as a project choice in the same row.
5. **A wide condition with an x and a zero least significant bit.** 30.4.4.1 says both that x or z counts as true and that the least significant bit decides, without an order. The contract takes the least significant bit first, so `2'bx0` disables the path (run: the `ifnone` delay applied). Proposed: record the order in the same row.
6. **The `edge` keyword.** 30.4.3 allows `edge` on a path, meaning either posedge or negedge (9.4.2). kirimasim reports it as unsupported, at the right position. Proposed: add it in M1a.
7. **Table 30-1 and the second example of 30.5.3 disagree.** The example uses `<`, which the table does not list; slang follows the table. Proposed: keep slang's rule, and add the reduction operators to the contract's list of operators.
8. **Smaller choices that the standard leaves open:** which transition's delay applies when pending work is replaced (from the committed value to the new one), and the rejection of selects that are not constant in conditions. They stay as the contracts say.

The forms that 2023 allows and the contracts already list as not supported stay that way, and the P6 plan covers them: output variables and `inout` terminals, conditional edge-sensitive paths, `ifnone` beside edge-sensitive paths, `PATHPULSE$`, pulse-limit percentages, pulse styles and `showcancelled`. Without those controls, the behaviour matches the 2023 default.

## What this note asks

- Items 1 and 7: amend the wording of the two contracts. Behaviour does not change.
- Items 2 and 6: fix in M1a, with tests.
- Items 3, 4 and 5: one row of UNSPECIFIED_BEHAVIOR that records the contract's readings.
- With those, the 2023 check that both contracts recorded as not confirmed is done.
