# P6 M8: the acceptance on a synthesized netlist

[日本語](p6-acceptance-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-acceptance-proposal.md), M8 of the [P6 timing plan](p6-timing-plan.md), step by step (section 9 of the proposal). Step 1 is done.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. Path destinations joined to other nets | `43ab5366` (the expected value it changes) and the commit of this note | A module path's destination may be joined to other nets: by a port connected to a bit or part of a net (not collapsed), an `inout` port connected so, an `alias`, or a switch of 28.8, inside the cell or outside it. The cell's drivers of the destination are one driver of the network, delayed by the path as in M1; the network resolves it with the other drivers, which the path does not delay. A MOS switch that reads the destination sees the delayed value |

- **What stays an error:** a destination whose own net is not `wire` or `tri` (for example `trireg`, `wand` or `tri1`) stays `unsupported: specify destination other than wire or tri (not implemented yet)`, whether or not it is joined; the nets joined to it may be of any kind. Until step 1, every joined destination was the error `unsupported: specify destination with passive connectivity (not implemented yet)`.
- **A destination whose own net has a delay** keeps its M1 behaviour (O13): the path's publication is one driver of the net, and the net's delay applies after it. A network joins the side before the delay (O16, M5 step 5), so a net joined to it sees the path's deadlines and the net itself sees them plus its own delay.

## Where the rules live

- **The one place:** the kernel's strength network. `Scheduler::driveStrength` commits a path's delayed origin as before, and the component it belongs to is solved with its edges (`Scheduler::resolveStrengthComponent` and the network solve in `src/kernel/strength_drivers.cpp` and `src/kernel/strength_network.cpp`), as for any other origin.
- **The three refusals removed:** `Lowerer::checkModulePathDrivers` (`src/front/lower_module_path.cpp`), the verifier's rule `module-path destination requires no passive connectivity` (`verifyModulePaths`, `src/sir/module_path.cpp`), and the edge test in `Scheduler::configureModulePaths` (`src/kernel/module_path.cpp`). Each keeps its check that the destination's own net is `wire` or `tri`.
- **The other entries:** every connection that kirimasim lowers to edges reaches the same network solve: a port connected to a select (`Lowerer::connectPartialNetPorts`), an `inout` connection, an `alias` (`Lowerer::aliasNets`) and the switches of 28.8 (`Lowerer::lowerPassive`). The matrix runs each of them; none has a branch of its own.

## Readings

- **A destination joined to other nets is one driver among theirs** (UNSPECIFIED_BEHAVIOR.md O12, amended with step 1). The drivers of the other nets, inside the cell or out, are not delayed by the path: the path delays the cell's drivers of its destination, and a switch inside the cell joins another net, whose drivers are its own. The case `join_inside_driven` shows a weak driver of such a net reaching the destination at once while the cell's three-state gate is off.
- **Time 0.** A network may pass through x at time 0 before its drivers' first values; this was so before step 1, with no path (`tran` from a gate prints x and then the gate's value at time 0). The order of events at time 0 is not set (4.7), so the matrix shows the changes after time 0.

## Tests

- **Matrix** `tools/gen_path_join_matrix.py`, run by `cli/specify_p6` on both tiers: 31 cases, 62 runs, 10,482 expected lines.
  - The grid: join (select, part, `inout`, `alias`, `tran`, `rtran`, `tranif1`, `nmos`) × driver on the far side (none, `pullup`, a strong 1) × driver inside the cell (a gate, a three-state gate) × form of the paths (simple; posedge-sensitive; conditional on a constant input with `ifnone`, both values) × number of delays (1, 3 and 12 for simple paths) × pulse limits (default, `PATHPULSE$ = (1, 3)`). The switches `tranif1` and `nmos` turn off for a while near the end, so that each side shows its own drivers; `rtran` shows each side's resolution with the reduced strength (Table 28-8).
  - Written by hand: a `tran` inside the cell (the shape that `tools/gen_specify_matrix.py` rejected before), a weak driver inside the cell behind a `tran`, a `trireg` joined by a `tran` whose charge holds the destination when the cell turns off, and a destination whose own net has a delay.
  - Errors: `trireg`, `wand` and `tri1` destinations, each joined by a `tran`.
  - The expected values come from `tools/module_path_reference.py` (the published values) and the resolution of 28.12 and Table 28-8 in `tools/charge_reference.py`, never from simulator output. Before `rtran` was added, this resolution gave the same lines for the other joins as an earlier, simpler model written for them alone.
- **Unit tests:** `ModulePaths.DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork` (a `tran` and an `rtran` with a weak 1 on the far side, from 28.12 and 28.14), `ModulePaths.DestinationNodeOtherThanWireOrTriIsRefusedWithOrWithoutEdges`, `ModulePathSir.DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork` and `ModulePathSir.DestinationOfAnotherNetKindFailsWithOrWithoutEdges`.
- **Mutants:** 3 new in `tools/mutants.py`, one for each place that keeps the `wire` or `tri` rule; all caught. Two network mutants were also run against the new tests alone: `passive network: graph resolution bypassed` was caught, and `passive network: edges omit strength reduction` survived the first matrix, which had no resistive switch; `rtran` was added, and both are caught.
- **Expected value changed** (a separate commit, approved): `reject_passive` of `tools/gen_specify_matrix.py`, which expected the old error, is removed; its shape runs as `join_inside_tran`.

## Cross-checks

- **Icarus 13.0** (`-gspecify`; it does not support `alias` or `trireg`, which were left out of its copies):
  - With the gate inside the cell and the default limits, every join prints the same lines as kirimasim, for every form and number of delays.
  - The cases inside the cell print the same.
  - It differs in three ways, none of them about joins. (1) It ignores `PATHPULSE$`, as M2 recorded. (2) A three-state gate with an x control gives H or L, which Icarus publishes through a path as a strong x, losing the range (M1 recorded this; it does the same with no join, while without a path it agrees with kirimasim). (3) With the conditional form and the condition 0, the first transition at time 0 takes the conditional path's delay in Icarus and the `ifnone` delay in kirimasim, which evaluates the condition with its constant input; the input settles at time 0, whose order is not set (4.7).
- **The prototype netlist** of the proposal (section 2: Yosys 0.70 on IHP sg13g2 `e73adb40`, with vector ports as Yosys writes them): it ran before only with its ports split by hand. It now runs as written on both tiers, with 0 mismatches against its RTL in 20,000 cycles, and the same final values as Icarus 13.0.

## Not yet

Steps 2 to 4 of the proposal: load points on selects, the design and the flow in the repository, and the SDF file with its checks and the violation on purpose.
