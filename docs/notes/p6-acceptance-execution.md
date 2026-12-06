# P6 M8: the acceptance on a synthesized netlist

[日本語](p6-acceptance-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-acceptance-proposal.md), M8 of the [P6 timing plan](p6-timing-plan.md), step by step (section 9 of the proposal). Steps 1 to 3 are done.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. Path destinations joined to other nets | `43ab5366` (the expected value it changes) and `5eb1827a` | A module path's destination may be joined to other nets: by a port connected to a bit or part of a net (not collapsed), an `inout` port connected so, an `alias`, or a switch of 28.8, inside the cell or outside it. The cell's drivers of the destination are one driver of the network, delayed by the path as in M1; the network resolves it with the other drivers, which the path does not delay. A MOS switch that reads the destination sees the delayed value |
| 2. Load points on selects | `71821e12` (the expected value it changes), `1d7268a1`, and `3910ddfc` (a correction) | In a design that calls `$sdf_annotate`, an input port connected to a constant bit-select or part-select of a net, of the port's width, is a load point bit by bit, whose root is the bit outside: by position or by name, in a generate block, at any depth. `PORT`, `NETDELAY` and `INTERCONNECT` delay it on both tiers, as for a whole net (SYSTEM_TASKS 16, O17). A source port connected to a select is a source of that bit's net, so an `INTERCONNECT` from a cell output on `n[1]` finds it; several sources on one bit keep their own delays, and a source cell may have module paths (step 1) |
| 3. The design and the flow, without SDF | The commit of this note | `bench/acceptance/` (a design and its testbench) and `tools/acceptance_flow.py`, run by hand: the netlist of 358 sg13g2 cells that Yosys makes of the design runs beside its RTL on both tiers for 20,000 cycles with no mismatch, and prints the same checksum as Icarus 13.0 |

## Step 1: path destinations joined to other nets

- **What stays an error:** a destination whose own net is not `wire` or `tri` (for example `trireg`, `wand` or `tri1`) stays `unsupported: specify destination other than wire or tri (not implemented yet)`, whether or not it is joined; the nets joined to it may be of any kind. Until step 1, every joined destination was the error `unsupported: specify destination with passive connectivity (not implemented yet)`.
- **A destination whose own net has a delay** keeps its M1 behaviour (O13): the path's publication is one driver of the net, and the net's delay applies after it. A network joins the side before the delay (O16, M5 step 5), so a net joined to it sees the path's deadlines and the net itself sees them plus its own delay.

### Where the rules live

- **The one place:** the kernel's strength network. `Scheduler::driveStrength` commits a path's delayed origin as before, and the component it belongs to is solved with its edges (`Scheduler::resolveStrengthComponent` and the network solve in `src/kernel/strength_drivers.cpp` and `src/kernel/strength_network.cpp`), as for any other origin.
- **The three refusals removed:** `Lowerer::checkModulePathDrivers` (`src/front/lower_module_path.cpp`), the verifier's rule `module-path destination requires no passive connectivity` (`verifyModulePaths`, `src/sir/module_path.cpp`), and the edge test in `Scheduler::configureModulePaths` (`src/kernel/module_path.cpp`). Each keeps its check that the destination's own net is `wire` or `tri`.
- **The other entries:** every connection that kirimasim lowers to edges reaches the same network solve: a port connected to a select (`Lowerer::connectPartialNetPorts`), an `inout` connection, an `alias` (`Lowerer::aliasNets`) and the switches of 28.8 (`Lowerer::lowerPassive`). The matrix runs each of them; none has a branch of its own.

### Readings

- **A destination joined to other nets is one driver among theirs** (UNSPECIFIED_BEHAVIOR.md O12, amended with step 1). The drivers of the other nets, inside the cell or out, are not delayed by the path: the path delays the cell's drivers of its destination, and a switch inside the cell joins another net, whose drivers are its own. The case `join_inside_driven` shows a weak driver of such a net reaching the destination at once while the cell's three-state gate is off.
- **Time 0.** A network may pass through x at time 0 before its drivers' first values; this was so before step 1, with no path (`tran` from a gate prints x and then the gate's value at time 0). The order of events at time 0 is not set (4.7), so the matrix shows the changes after time 0.

### Tests

- **Matrix** `tools/gen_path_join_matrix.py`, run by `cli/specify_p6` on both tiers: 31 cases, 62 runs, 10,482 expected lines.
  - The grid: join (select, part, `inout`, `alias`, `tran`, `rtran`, `tranif1`, `nmos`) × driver on the far side (none, `pullup`, a strong 1) × driver inside the cell (a gate, a three-state gate) × form of the paths (simple; posedge-sensitive; conditional on a constant input with `ifnone`, both values) × number of delays (1, 3 and 12 for simple paths) × pulse limits (default, `PATHPULSE$ = (1, 3)`). The switches `tranif1` and `nmos` turn off for a while near the end, so that each side shows its own drivers; `rtran` shows each side's resolution with the reduced strength (Table 28-8).
  - Written by hand: a `tran` inside the cell (the shape that `tools/gen_specify_matrix.py` rejected before), a weak driver inside the cell behind a `tran`, a `trireg` joined by a `tran` whose charge holds the destination when the cell turns off, and a destination whose own net has a delay.
  - Errors: `trireg`, `wand` and `tri1` destinations, each joined by a `tran`.
  - The expected values come from `tools/module_path_reference.py` (the published values) and the resolution of 28.12 and Table 28-8 in `tools/charge_reference.py`, never from simulator output. Before `rtran` was added, this resolution gave the same lines for the other joins as an earlier, simpler model written for them alone.
- **Unit tests:** `ModulePaths.DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork` (a `tran` and an `rtran` with a weak 1 on the far side, from 28.12 and 28.14), `ModulePaths.DestinationNodeOtherThanWireOrTriIsRefusedWithOrWithoutEdges`, `ModulePathSir.DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork` and `ModulePathSir.DestinationOfAnotherNetKindFailsWithOrWithoutEdges`.
- **Mutants:** 3 new in `tools/mutants.py`, one for each place that keeps the `wire` or `tri` rule; all caught. Two network mutants were also run against the new tests alone: `passive network: graph resolution bypassed` was caught, and `passive network: edges omit strength reduction` survived the first matrix, which had no resistive switch; `rtran` was added, and both are caught.
- **Expected value changed** (a separate commit, approved): `reject_passive` of `tools/gen_specify_matrix.py`, which expected the old error, is removed; its shape runs as `join_inside_tran`.

### Cross-checks

- **Icarus 13.0** (`-gspecify`; it does not support `alias` or `trireg`, which were left out of its copies):
  - With the gate inside the cell and the default limits, every join prints the same lines as kirimasim, for every form and number of delays.
  - The cases inside the cell print the same.
  - It differs in three ways, none of them about joins. (1) It ignores `PATHPULSE$`, as M2 recorded. (2) A three-state gate with an x control gives H or L, which Icarus publishes through a path as a strong x, losing the range (M1 recorded this; it does the same with no join, while without a path it agrees with kirimasim). (3) With the conditional form and the condition 0, the first transition at time 0 takes the conditional path's delay in Icarus and the `ifnone` delay in kirimasim, which evaluates the condition with its constant input; the input settles at time 0, whose order is not set (4.7).
- **The prototype netlist** of the proposal (section 2: Yosys 0.70 on IHP sg13g2 `e73adb40`, with vector ports as Yosys writes them): it ran before only with its ports split by hand. It now runs as written on both tiers, with 0 mismatches against its RTL in 20,000 cycles, and the same final values as Icarus 13.0.

## Step 2: load points on selects

- **What stays as before:** a select whose index is not constant, a concatenation, a select of another width than the port, a port with a driver inside, a `uwire` and a net with a delay of its own are no load points; an item that names them gets M6 step 4's warning. `.name` and `.*` always connect a whole net of the port's name (23.3.2.3, 23.3.2.4), so they stay step 4's case `connections`; the proposal listed them, but there is no select to try with them.
- **The error that changes:** an `INTERCONNECT` to a load on a net with several sources whose drivers are not apart stays an error for a net joined to another by a switch or of a kind other than `wire` and `tri`. Ports that are not collapsed no longer make the drivers not apart, and the message no longer names them: it is now `unsupported: SDF INTERCONNECT on a net with several sources whose drivers are not apart: joined to another net by a switch, or of a kind other than wire and tri (not implemented)`.

### Where the rules live

- **Which ports are load points:** one test, `loadPoint` in `Lowerer::mergePorts` (`src/front/lower.cpp`), now taken by whole nets and constant selects alike. Then `Lowerer::connectPartialNetPorts` (`src/front/lower_net_ports.cpp`) pairs the bits of the select (`staticNetBits`), and `Lowerer::makeLoadPoints` builds the rows, as for a whole net.
- **The names of a bit's net:** `Lowerer::finishLoadPoints` follows the bits that ports not collapsed join, at any depth and both ways, which `Lowerer::connectPartialNetPorts` records.
- **Rows apart on a net of identity edges:** `Lowerer::loadGroups` in the front, the verifier's `verifyLoadPoints` (`src/sir/module_path.cpp`) and the kernel's `Scheduler::configureLoadPoints` (`src/kernel/load_point.cpp`) take the nodes that identity edges join to the root, at any distance, when all of them are of `wire` or `tri` nets and they meet no other edge; `Scheduler::publishLoadPoints` resolves each row's drivers as before. A strength component is not the net: it may hold several bits of one vector (see the correction below).
- **The other entries:** connections by position and by name, generate blocks, a select of a load point's net inside it, sources through output and `inout` ports, and a source cell with module paths all reach these functions; none has a branch of its own.

### Readings

- **Ports that are not collapsed join bits into one net** (23.3.3): the drivers on the bits they join are the net's, and a source port connected to a select is a source of the bit's net, as 32.4.4 names a source by its port. A switch still joins another net (28.8), whose drivers keep one delay.

### Tests

- **Matrix** `select_runs` in `tools/gen_sdf_matrix.py`, run by `cli/sdf` on both tiers: 11 cases, 22 runs.
  - `select_bits`: bits by position and by name, a part and an indexed part. `select_force`: a force on the vector outside, which reaches the load after its delay, and one on the load inside, at once. `select_generate`: a genvar index. `select_nested`: a select of a load point's net, inside its instance, is a load point inside that one.
  - `select_sources` and `select_sources_whole_load`: two sources and a driver behind none on one bit, with the load on that bit or on the whole vector; each row delayed by its own. `select_source_output`: one source, an output port, found by `INTERCONNECT` with no warning. `select_source_path`: a source cell whose output is a module path's destination (step 1): the path's delay, then the load's. The call comes at 5 ns there, after the path's first publication at 1 ns, as the two would otherwise meet at one time, whose order is not set (4.7).
  - `select_source_neighbour_dp` and `select_source_neighbour_dr`: the load's cell drives another bit of the vector (it reads `n[2]` and drives `n[3]`), with a module path in the source cell and without one (the correction below).
  - `select_no_load_point`: the forms that stay, each with the warning.
  - The expected values come from `tools/sdf_reference.py` and `tools/module_path_reference.py`, as in M6. The helper that delays a bit now states the bit's value at time 0 when the reference publishes nothing then (a bit that starts at x); no earlier case changes.
- **Unit tests:** `LoadPointRows.SelectsAreLoadPointsAndSourcesOnThemNamesOfTheirBit` (the front's rows on selects, and the verifier's refusal of a switch or a node of another kind among the identity edges) and `LoadPoints.RowsOfSourcesReachDriversJoinedByIdentityEdgesOnly` (the kernel); with the correction, `LoadPointRows.ADriverOfAnotherBitOfTheVectorIsNoneOfTheNets` (the front), a driver of another bit in the first test (the verifier), and a node of the component with no edge in the second (the kernel).
- **Mutants:** 9 new in `tools/mutants.py`, for the test in `mergePorts`, the names through ports, and the identity-edge rule in the front, the verifier and the kernel; 7 of M6 steps 4 and 5 rewritten on the code that now holds their rules. With the correction, 3 more, which take the whole component in the front, the verifier and the kernel, and 6 rewritten on the new code. All caught.
- **Expected value changed** (a separate commit, approved): the error text of `interconnect_sources` and `interconnect_sources_switch` in `tools/gen_sdf_matrix.py`, which no longer names ports that are not collapsed. Both cases stay errors (a `wor` net, and a net joined by a `tran`).

### Cross-checks

- **Icarus 13.0** (`-gspecify -ginterconnect`, with the top as the call's scope): an `INTERCONNECT` from a cell output on `n[1]` to a load on `n[1]`, and from a cell with a module path on `n[2]`, delays the load as kirimasim does on both tiers (3 ns; the path's 1 ns, then 4 ns). At time 0 kirimasim prints the loads as x and Icarus prints nothing; after time 0 the lines are the same.
- **Several sources:** Icarus annotates neither item on such a net (M6 step 5 recorded this), so those cases are checked against the references alone.

### Correction (the same day)

- **What was wrong:** the first implementation (`1d7268a1`) took the root's whole strength component in the three places. A component may hold several bits of one vector. So when a cell reads one bit of a vector and drives another bit of it, as cells of a netlist do, the second bit's driver became a source's row of the first bit, and the load resolved the two bits together.
- **How it was found:** preparing step 4, the netlist of step 3, annotated with an SDF file that OpenSTA wrote, printed x on every output from the first cycle, while Icarus 13.0 printed none. Cutting the file down to one cell, then the design to an inverter with a module path whose output a buffer reads, gave the shape.
- **The fix:** the three places take the nodes that identity edges join to the root (the paragraph of SIR_SPEC is corrected with them). The kernel walks the network's adjacency, which a network without edges does not have.
- **Tests:** `select_source_neighbour_dp` fails without the fix. `select_source_neighbour_dr` passed before as well: with no path, both cells drive the vector's own nodes, with no identity edge, and the bit keeps one row; it stays as the neighbouring shape. All 14 mutants of the rule were run against the new tests, and all are caught.

## Step 3: the design and the flow, without SDF

- **The design** (`bench/acceptance/acc.v`, written for this): the prototype's accumulator with a load, 16-bit LFSR and three-state handshake, with a registered 8 x 4 multiplier and a four-entry FIFO added, on one clock with an asynchronous reset and vector ports.
- **The testbench** (`bench/acceptance/tb.v`) runs the netlist and the RTL side by side on the same inputs from a xorshift generator, changed at the falling edge. It compares their 65 output bits at each falling edge, counts the comparisons that differ, and prints a checksum of the netlist's outputs.
- **The flow** (`tools/acceptance_flow.py`, run by hand, not in CI) does the following:
  - It fetches IHP-Open-PDK at `e73adb40` (the Verilog models, the UDP file and the typical Liberty file, by a sparse checkout without other blobs) into a work directory outside the repository. It refuses a directory inside, which `tools/negative_controls` checks.
  - It synthesizes the design with Yosys, as the proposal's prototype was (`synth -flatten`, `dfflibmap`, `abc -liberty`, `hilomap`), and names the netlist's module `acc_net`.
  - It runs the netlist on both tiers with the timing checks on and off, and on Icarus 13.0.
  - It prints a JSON report: the versions, the host (CPU, cores, memory and OS, nothing that identifies it), the load before and after, the cells by type, and for each run its cycles, mismatches, checksum and median time.
  - It times by PERFORMANCE 5.3: the runs take turns, in an order that alternates. The native tier runs once before it is timed, so that its times leave out the C++ build, which the cache keeps.
  - Its exit code is 1 when a run has a mismatch or the checksums differ.

### Results

- **Host:** Apple M5 Max, 18 logical CPUs, 128 GiB, macOS 27.2.1 (arm64). The load was 2.35 before and 3.87 after: below half the CPUs, so the times are not exploratory.
- **Versions:** kirimasim `3910ddfc` (release build, AppleClang 21.0.0), Yosys 0.70+post (`0c11ea09`), IHP-Open-PDK `e73adb40`, Icarus 13.0 (stable).
- **The netlist:** 358 cells of 23 types (all `sg13g2_`): 77 `dfrbpq_1`, 39 `nand2_1`, 39 `xnor2_1`, 32 `mux2_1`, 23 `xor2_1`, 17 `a21oi_1`, 17 `inv_1`, 16 `o21ai_1`, 14 `nor2b_1`, 13 `nand2b_1`, 11 `and2_1`, 10 `nor2_1`, 8 `mux4_1`, 7 `nand3_1`, 7 `nor3_1`, 6 `a21o_1`, 5 `or2_1`, 4 `and3_1`, 4 `or3_1`, 3 `a22oi_1`, 3 `buf_1`, 2 `and4_1` and 1 `nand3b_1`. kirimasim runs every model as the PDK gives it.
- **20,000 cycles:** every run has 0 mismatches against the RTL and the same checksum, `0da0d7c30927282ea`: both tiers with the checks on and off, and Icarus.
- **Times,** the median of 5 runs of each command:

  | Run | Median (s) |
  | --- | --- |
  | kirimasim VM, checks on | 13.33 |
  | kirimasim VM, checks off | 13.10 |
  | kirimasim native, checks on | 13.28 |
  | kirimasim native, checks off | 13.10 |
  | Icarus 13.0 | 1.82 |

- **Work per cycle** (`--stats=json`, VM, checks on, the netlist and the RTL together): about 2,180 Active events, 2,010 slot changes and 1,410 process wake-ups.

### Readings

- **The checks cost little here:** with every limit 0 (no SDF file), turning them off saves under 2%.
- **The native tier is no faster on this design.** Why is not confirmed: no profile was taken.
- **Icarus is about 7 times faster** (1.82 s against 13.1 s). Speed is P7's subject, not M8's, so this is recorded as the baseline.

## Not yet

Step 4 of the proposal: the SDF file with its checks and the violation on purpose.
