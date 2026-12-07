# P6 plan: switch-level modeling, module paths and timing checks

[日本語](p6-timing-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `ea4c35ed`. Status: **approved on 2026-12-05** ([approvals](#approvals-this-plan-needs)): the plan (item 1) and all four additions of item 2. Items 3 to 5 come back for approval with M0. Written at the maintainer's request of 2026-12-05, who chose to start P6 with this part. Embedding (`lib-create`) keeps its own scope, and the parallel part waits for P15's M2 ([P6 plan: parallel execution](p6-parallel-execution-plan.md)). Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note. The amendments it needs are listed in "Approvals this plan needs", and are made only after a person approves them.

## Purpose

Run gate-level netlists that use the Verilog models of standard-cell libraries as those models are written. That needs:

- module paths of every terminal form, with their pulse controls;
- the timing checks of clause 31, with their notifiers;
- charge storage on `trireg` nets;
- the switch-level forms that the P1 matrices left out.

Each runs with the same results on both tiers. Today a model with a single timing check does not run: kirimasim reports `$setup` and the other checks as unsupported and stops (observed 2026-12-05).

## What is decided already

**Scope.**

- P1_SCOPE gives P6 "switch-level modeling beyond the matrices; remaining specify paths, pulse controls and timing checks".
- UNSPECIFIED_BEHAVIOR N7 leaves switches at `inout` connections to P6.
- VALUE_SEMANTICS 5.7 keeps `trireg` out until it has a contract.
- P1_SUPPORT lists SDF among the external interfaces to inventory before support is claimed.

**What runs today.**

- **Scalar module paths**, under two approved contracts:
  - The [specify contract](specify-p1-proposal.md) (approved 2026-11-01) covers parallel and full connections between scalar port nets, edge qualifiers, 1 to 12 delays and min:typ:max. Of a path delay and a distributed delay, the later applies. Filtering is full inertial, and negative pulses are cancelled.
  - The [state-dependent contract](specify-state-dependent-proposal.md) (approved 2026-11-03) adds simple `if` and `ifnone`.
- **Switches.** The six MOS forms and the six bidirectional forms run, with the strength reductions of 28.13 and 28.14 ([MOS proposal](mos-switch-proposal.md), approved). The kernel solves the networks, and a plain reference in `valsem` checks the solver. Pullup, pulldown and same-type net-to-net `inout` connections also run.
- **Options.** `--mintypmax` (default `typ`) and `--report-pulses` (CLI.md 2, approved 2026-10-19).

**What does not run.** The front end reports these as unsupported (`Lowerer::prepareModulePaths` in `src/front/lower_module_path.cpp`, `Lowerer::newSlot` and `Lowerer::lowerSystemTask`):

- every timing check, `PATHPULSE$`, `pulsestyle_onevent` and `pulsestyle_ondetect`, and `showcancelled` and `noshowcancelled`;
- path terminals that are vectors, selects, variables or `inout` ports;
- path destinations with more than one driver, or with three-state, MOS or UDP drivers;
- edge-sensitive paths with a condition;
- `trireg`;
- delays declared on a net (`wire #5 n;`);
- `$sdf_annotate`.

**Other tools** (observed 2026-12-05):

- On a model with `$setup`, `$hold`, `$width` and a path, Icarus 13.0 warns that timing checks are not supported and runs without them; with `-gspecify` it applies the path delay. It reports `trireg` as not supported.
- Verilator 5.054 ignores the whole specify block (warning SPECIFYIGN), and reports `tranif1` and `trireg` as unsupported.
- So no tool that this project may run gives expected values for timing checks or charge storage. Those values come from the standard.

**On native.** Native generation does not use its known-value model (`emitKnownModel` in `src/codegen/model.cpp`) for a design with module paths or strength networks, because path callbacks may write a value in the middle of an island's evaluation. Gate-level designs are therefore outside the speed work of P4 and P15.

## Rules every milestone keeps

- **Meaning in one place.** The front end lowers each construct to SIR once: paths, checks, pulse limits and charge. The kernel schedules path events, pulse filtering, check windows, notifier writes and charge decay. `valsem` holds the values: strengths, charge strengths and their reduction. The VM and generated code only execute. The window rules of the checks and pulse filtering get plain references in `tools/`, `tools/timing_check_reference.py` and `tools/module_path_reference.py`, which share no code with the kernel; the generated matrices take their expected values from them and run on both tiers. (Amended 2026-12-06 with the maintainer's approval: this sentence first put these references in `valsem`, but the approved M2 and M3 proposals put them in `tools/`. Windows are a matter of time and scheduling, not of values, and the checks still read edges by the rules of `valsem`.)
- **Expected values from the standard.**
  - Generators derive each case from the clause that it tests, and name the clause in the test's header.
  - Where Icarus 13.0 runs a case (path delays, pulse filtering, switches), its result is recorded beside kirimasim's. A difference is explained by clause, as in the [specify inventory](specify-reference-inventory.md).
  - Icarus is never the reference for what it skips.
- **Both tiers.** VM, native and native with `--tier-check`, in each state mode that accepts the construct.
- **Nothing ignored in silence.** A form that does not run yet stays an error, never a warning followed by a run without it. The option that turns timing checks off is one that the standard foresees (31.9.4), and is listed in CLI.md like every other option.
- **State belongs to the Context.** That includes check timestamps, pending pulses, charge and decay times. P11's checkpoints will need to save them.
- **No cost when unused.** A design without these constructs keeps its PerfCount values and its times on the fixed 25.
- **Clean room.** Icarus and Verilator are only run. Tests are written anew from the standard. No output of a commercial simulator is used, so the names of options and the format of violation reports are kirimasim's own.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Evidence and proposals. (1) Check the two approved specify contracts against IEEE 1800-2023 clause by clause: they were checked against the 2017 edition, and the 2023 text is now at hand. (2) Survey the Verilog models of open standard-cell libraries: which of these constructs they use and how often (paths by form, conditions, checks by kind, notifiers, negative limits, `PATHPULSE$`, `trireg`, UDPs), and under which licences. (3) Run those forms on Icarus 13.0 and Verilator, and record what each does. (4) Write the specification proposals that M1 to M5 need | The report, and the proposals listed in "Approvals this plan needs" |
| M1 | Module paths of every form. Vector terminals with full and parallel connections; bit- and part-select terminals; variable destinations (`output reg`); `inout` terminals; destinations with several drivers or with three-state, MOS or UDP drivers; edge-sensitive paths with conditions, and `ifnone` beside them; delay selection among active paths on vectors (30.5.3); delays declared on nets (`wire #5 n;`, 28.16) | Matrices of terminal form × connection × edge × condition × number of delays × kind of driver pass on both tiers, and these forms leave the matrix of unsupported constructs |
| M2 | Pulse control. `PATHPULSE$` for a module and for one path; reject and error limits as percentages set by options; on-event and on-detect styles; `showcancelled` and `noshowcancelled`, by declaration and by option, with the errors of 30.7.4; `--report-pulses` names the new outcomes | A matrix of pulse width against both limits × style × cancelled or not × transition × kind of path passes on both tiers |
| M3 | Timing checks. The twelve checks of 31.3 and 31.4, with conditions (`&&&`), edge-control specifiers, notifiers and the vector rule (31.8); the report of a violation and its effect on the exit status; an option that turns every check off (31.9.4). The option comes first, so that cell-library models run with M1's paths before the checks are complete | A matrix passes on both tiers, and the plain reference agrees on every case. It covers check × order and distance of the two events against the limits (simultaneous events and zero limits included) × values of the condition (x included) × edge set × start value of the notifier × width of a vector |
| M4 | Negative limits. `$setuphold` and `$recrem` with negative limits, behind the option of 31.9: implicit and explicit delayed signals; the adjustment of inconsistent limits, with its warnings; conditions and notifiers on the delayed signals; outputs moved later than their path delay | A matrix of limit pairs and event orders passes on both tiers |
| M5 | Charge storage and the rest of switch-level modeling. `trireg` with charge strengths, keeping its value when its drivers turn off and decaying to x after the decay time (28.16.2); charge sharing between `trireg` nets (6.6.4); switches at `inout` connections (N7); the switch forms that the P1 matrices reject (terminal shapes, vector controls, and delays where they are legal) | Matrices pass on both tiers; VALUE_SEMANTICS 5.7 and UNSPECIFIED_BEHAVIOR E7 and N7 are amended and in force |
| M6 | SDF back-annotation, if approved in scope. `$sdf_annotate` with a reader of IEEE 1497-2001 written in kirimasim, covering: IOPATH with conditions; DEVICE; the timing checks of Table 32-2; PATHPULSE and PATHPULSEPERCENT; INCREMENT and ABSOLUTE; scaling and the choice of min, typ or max; and warnings for data that cannot be applied. Interconnect and port delays between module ports (32.4.4) need a new mechanism in the kernel. LABEL (32.4.3) is a separate decision | A matrix of SDF constructs against the forms of M1 to M4 passes on both tiers |
| M7 | VPI for paths, checks and delays, if approved in scope: module path and timing check objects (37.39, 37.40), and `vpi_get_delays` and `vpi_put_delays`, in line with P8's static objects | A VPI matrix passes, as in P5.6 |
| M8 | Acceptance. A gate-level netlist built from an open standard-cell library runs on both tiers with its timing checks, with an SDF file from an open flow if M6 is in scope. A violation that the stimulus causes on purpose is reported where expected. Times are recorded beside Icarus 13.0, which runs the netlist without timing checks | A record under PERFORMANCE 5.3; no speed target |

## Order and dependencies

- M0 comes first and changes no code.
- M1, M3 and M5 need their M0 proposals but not one another, and they touch different code: module paths, a new check mechanism and strength networks.
- M2 needs M1. M4 needs M3, and M1 for outputs moved later than their path delay. M6 needs M1 to M4. M7 needs M1 and M3, and P8 M2's static objects if P8 is approved first. M8 comes last.
- One milestone is in work at a time unless the maintainer chooses otherwise. M3's option that turns the checks off may come before M1, because it lets cell-library models run at once with today's scalar paths.
- **Amended 2026-12-05** (approved, after the [cell-library survey](p6-cell-library-survey.md)): M3a (every check form accepted, `--timing-checks=on|off`, delayed signals as copies) and M1a (conditional edge-sensitive paths, `ifnone` beside them, the `edge` keyword) come first, by the [first proposal](p6-checks-off-proposal.md). Then M3, the rest of M1, M4, M2, M5, M6, M7 and M8. IHP's sg13g2 is the first candidate for M8 (item 3 of the approvals, in part).
- **Decided 2026-12-06** (by the maintainer): M5 is complete ([record](p6-charge-storage-execution.md)). M6 is written from IEEE 1497-2001, which the maintainer added to the private materials the same day; its [proposal](p6-sdf-proposal.md) was approved the same day under the standing approval, in five steps. For M8 (item 3 of the approvals, in part), the netlist is synthesized with Yosys, a new tool approved for this, from a small design with IHP's sg13g2; the design, the version of Yosys, and how an SDF file is made come with M8's proposal, and any other tool needs its own approval. M8's [proposal](p6-acceptance-proposal.md) was approved the same day (item 3 of the approvals, the rest): the design and the flow under the standing approval, and OpenSTA with CUDD, built from source, to write the SDF file, by the maintainer's own choice. M8 is complete ([record](p6-acceptance-execution.md)).
- **Decided 2026-12-06** (by the maintainer): P6 is complete with this plan, released as 0.6.0; its parallel execution and embedding parts move to P7.
- **Decided 2026-12-07** (by the maintainer): the embedding part returns to P6, as it was written for P6 and released in 0.6.1, a patch release of 0.6. The parallel part stays in P7.
- **P15** changes fused binding and generated bodies. This plan changes specify and strength lowering and the kernel's path and network code. Where both touch one file, whichever lands second adapts.
- **P11** saves the state that this plan adds when its CHECKPOINT_SPEC is written.
- **The parallel part** (moved to P7 on 2026-12-06) keeps paths and checks on the kernel's thread unless its M1 decides otherwise.

## What this plan does not promise

- **Speed of gate-level simulation.** M8 measures it; no target is set.
- **Agreement with commercial simulators.** Their output is not used.
- **Other SDF versions.** Only IEEE 1497-2001 is in scope. Where clause 32 leaves a choice to the tool (the configuration file, the format of the log), M6's proposal settles it.
- **User-defined nettypes on bidirectional switches (28.8).** kirimasim does not support user-defined nettypes.
- **The delay-mode directives of Annex E.** That annex is informative.
- **Timing analysis.** kirimasim checks the timing that a simulation exercises, as clause 31 describes; it does not check every path.

## Not confirmed

- Which of these constructs the models of open cell libraries use, and their licences. Candidates such as SkyWater's sky130, GlobalFoundries' gf180mcu and IHP's SG13G2 libraries are only named here; M0 checks them.
- Whether the approved specify contracts agree with IEEE 1800-2023. Both proposals record that they were checked against 2017 only.
- In which region the standard places the evaluation of a timing check and the write of a notifier. It is read in M0 and set in SCHEDULER_SPEC.
- What happens to negative limits when the option of 31.9 is off. 31.9.4 is read together with 31.3 in M0.
- How much of SDF Icarus 13.0 applies, for use as a cross-check in M6.
- Whether slang's semantic model gives every argument of the checks, `PATHPULSE$` and the pulse-style declarations. slang is under the MIT licence and may be read; this is checked in M0.
- The cost of a timing check per event on a large netlist.

## Approvals this plan needs

**Approved on 2026-12-05:** items 1 and 2, with all four additions. Items 3 to 5 come back with M0.

1. This plan, and its mention in the README's P6 row, the roadmap, the documentation guide and the work order.
2. What it adds to P6's row, each of which can be left out on its own:
   - `trireg` (VALUE_SEMANTICS 5.7, UNSPECIFIED_BEHAVIOR E7);
   - delays declared on nets;
   - SDF back-annotation (M6);
   - VPI for paths, checks and delays (M7).
3. The acceptance workload of M8: the library and the netlist, and any tool that must be run to make them. A new tool needs a person's approval.
4. The proposals of M0:
   - SIR_SPEC: vector paths, pulse limits, timing checks, `trireg` and net delays.
   - SCHEDULER_SPEC: pulse styles, the evaluation of checks and notifiers, delayed signals and charge decay.
   - VALUE_SEMANTICS 5.7.
   - UNSPECIFIED_BEHAVIOR: the value that a notifier at x takes (31.6); the format and stream of violation reports and their effect on the exit status; and checks for each bit of a vector (31.8).
   - CLI.md: pulse-limit percentages, overrides for the pulse style and for `showcancelled`, negative limits, and turning the checks off.
5. For M6, an SDF reader written in kirimasim without a new dependency, or a dependency proposed separately.
