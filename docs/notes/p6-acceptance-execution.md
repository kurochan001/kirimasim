# P6 M8: the acceptance on a synthesized netlist

[日本語](p6-acceptance-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-acceptance-proposal.md), M8 of the [P6 timing plan](p6-timing-plan.md), step by step (section 9 of the proposal). Steps 1 to 4 are done, which ends the proposal's steps. The maintainer judged M8 complete on 2026-12-06.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. Path destinations joined to other nets | `43ab5366` (the expected value it changes) and `5eb1827a` | A module path's destination may be joined to other nets: by a port connected to a bit or part of a net (not collapsed), an `inout` port connected so, an `alias`, or a switch of 28.8, inside the cell or outside it. The cell's drivers of the destination are one driver of the network, delayed by the path as in M1; the network resolves it with the other drivers, which the path does not delay. A MOS switch that reads the destination sees the delayed value |
| 2. Load points on selects | `71821e12` (the expected value it changes), `1d7268a1`, and `3910ddfc` (a correction) | In a design that calls `$sdf_annotate`, an input port connected to a constant bit-select or part-select of a net, of the port's width, is a load point bit by bit, whose root is the bit outside: by position or by name, in a generate block, at any depth. `PORT`, `NETDELAY` and `INTERCONNECT` delay it on both tiers, as for a whole net (SYSTEM_TASKS 16, O17). A source port connected to a select is a source of that bit's net, so an `INTERCONNECT` from a cell output on `n[1]` finds it; several sources on one bit keep their own delays, and a source cell may have module paths (step 1) |
| 3. The design and the flow, without SDF | `0c683782` | `bench/acceptance/` (a design and its testbench) and `tools/acceptance_flow.py`, run by hand: the netlist of 358 sg13g2 cells that Yosys makes of the design runs beside its RTL on both tiers for 20,000 cycles with no mismatch, and prints the same checksum as Icarus 13.0 |
| 4. The SDF file, the checks and the violation on purpose | The commit of this note | The flow writes an SDF file with OpenSTA and joins its negative hold and removal limits to their partners, as IEEE 1497 asks. With it, the netlist runs on both tiers with its timing checks and negative limits, with no mismatch and the same checksum as Icarus 13.0. A setup violation caused on purpose is reported once, at the flip-flop and the time expected, on both tiers |

## Step 1: path destinations joined to other nets

- **What stays an error:** a destination whose own net is not `wire` or `tri` (for example `trireg`, `wand` or `tri1`) stays `unsupported: specify destination other than wire or tri (not implemented yet)`, whether or not it is joined; the nets joined to it may be of any kind. Until step 1, every joined destination was the error `unsupported: specify destination with passive connectivity (not implemented yet)`.
- **A destination whose own net has a delay** keeps its M1 behaviour (O13): the path's publication is one driver of the net, and the net's delay applies after it. A network joins the side before the delay (O16, M5 step 5), so a net joined to it sees the path's deadlines and the net itself sees them plus its own delay.

### Where the rules live

- **The one place:** the kernel's strength network. `Scheduler::driveStrength` commits a path's delayed origin as before, and the component it belongs to is solved with its edges (`Scheduler::resolveStrengthComponent` and the network solve in `src/kernel/strength_drivers.cpp` and `src/kernel/strength_network.cpp`), as for any other origin.
- **The three refusals removed:** `Lowerer::checkModulePathDrivers` (`src/front/lower_module_path.cpp`), the verifier's rule `module-path destination requires no passive connectivity` (`verifyModulePaths`, `src/sir/module_path.cpp`), and the edge test in `Scheduler::configureModulePaths` (`src/kernel/module_path.cpp`). Each keeps its check that the destination's own net is `wire` or `tri`. (Amended 2026-12-18, #282: the kernel sees the kind of the joined bit, Table 23-1, not that of the net, so it now refuses only `trireg`; the front and the verifier keep the check.)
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
- **Unit tests:** `ModulePaths.DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork` (a `tran` and an `rtran` with a weak 1 on the far side, from 28.12 and 28.14), `ModulePaths.DestinationNodeOtherThanWireOrTriIsRefusedWithOrWithoutEdges` (`DestinationNodeOfTriregIsRefusedWithOrWithoutEdges` since #282), `ModulePathSir.DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork` and `ModulePathSir.DestinationOfAnotherNetKindFailsWithOrWithoutEdges`.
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

## Step 4: the SDF file, the checks and the violation on purpose

- **The SDF file** comes from OpenSTA (item 4 of the proposal, way A): version 3.2.0 at `499e6e72`, with CUDD 3.0.0. Both are built from source outside the repository, and are only built and run. The flow gives OpenSTA the Liberty file, the netlist and a clock of 10 ns on `clk`, and its `write_sdf` writes the delays and limits of the Liberty tables as triples, with no parasitics.
- **One change by the flow.** OpenSTA writes negative `HOLD` and `REMOVAL` values. IEEE 1497 allows a sign only in the values of `SETUPHOLD` and `RECREM`, whose two limits must add up to more than 0. So kirimasim's reader rejects the file as written (`a sign is not allowed in this value`), as the grammar says.
  - The flow therefore joins, inside each `TIMINGCHECK`, each `SETUP` and `HOLD` on the same two ports into one `SETUPHOLD`, and each `RECOVERY` and `REMOVAL` into one `RECREM`. The joined item goes where the first of the two was, and nothing else changes.
  - It stops on a negative limit with no partner, or on a pair whose sum is not above 0. `tools/negative_controls` checks this on a small file.
- **The runs with the file** use `--negative-timing-checks=on`, so that the negative limits are used, through the delayed signals that the flip-flop models name (31.9, M4).
- **The testbench** calls `$sdf_annotate("acc.sdf", n)` under `SDF`.
  - Under `VIOLATE` it makes the violation on purpose: `force` gives the data input of one flip-flop of the netlist the other value `LEAD` ns before the rising clock edge of one cycle, and `release` frees it 2 ns after the edge.
  - It now also prints the first comparison that differs (-1 for none).
- **The flow** now also does the following:
  - It writes the SDF file, runs each tier with and without it and with the checks on and off, and runs Icarus with and without it (`-ginterconnect`).
  - It then runs the violation once on each tier. It picks the flip-flop whose output is `sum[0]`, the middle cycle of the run, and a lead in the middle of the window that the flip-flop's typical setup and hold limits leave, for both edges of its data input.
  - It checks that exactly one violation is reported, with the expected scope, check and times, and that the first comparison that differs is the one right after that edge.
  - The report adds the SDF items, the pairs joined and the violation. The exit code is also 1 when the violation is not as expected.

### Results

- **Host** as in step 3. The load was 2.44 before and 3.52 after, so the times are not exploratory.
- **Versions:** kirimasim `3910ddfc`, with Yosys, the PDK and Icarus as in step 3; OpenSTA 3.2.0 (`499e6e72`).
- **The SDF file** is SDF 3.0, with a time scale of 1 ns and triples. It holds the following:
  - one cell for each of the 358 instances, and one for the design, which holds the 958 `INTERCONNECT` items, all 0 (no parasitics);
  - 1,323 `IOPATH` items, 491 of them under `COND`, with the conditions of the models' state-dependent paths;
  - a `TIMINGCHECK` for each of the 77 flip-flops, with 154 `SETUP`, 154 `HOLD`, 77 `RECOVERY`, 77 `REMOVAL` and 231 `WIDTH`. Every `HOLD` and `REMOVAL` is negative, and the flow joined them into 154 `SETUPHOLD` and 77 `RECREM`.
- **20,000 cycles:** every run has 0 mismatches against the RTL, and the same checksum as in step 3, `0da0d7c30927282ea`. That holds with and without the file, on both tiers with the checks on and off, and on Icarus with and without the file. The outputs are compared at the falling edges, 5 ns after the rising ones, so delays below 5 ns do not change them.
- **Times,** the median of 5 runs of each command:

  | Run | Without the file (s) | With the file (s) |
  | --- | --- | --- |
  | kirimasim VM, checks on | 13.06 | 19.50 |
  | kirimasim VM, checks off | 12.82 | 17.42 |
  | kirimasim native, checks on | 12.87 | 18.89 |
  | kirimasim native, checks off | 12.62 | 17.37 |
  | Icarus 13.0 (no checks) | 1.80 | 2.15 |

- **Work per cycle** (`--stats=json`, VM, checks on, 2,000 cycles), without and with the file:
  - time slots: 2 and 147;
  - Active events: 2,220 and 3,800;
  - process wake-ups: 1,440 and 2,000;
  - VM instructions: 13,400 and 19,700.
- **The violation:** `_573_` (a `dfrbpq_1`), cycle 10,000, with a lead of 0.093 ns inside the window of 0.066 to 0.12 ns.
  - Both tiers report it once: `$setuphold`, the setup limit of 120 ps, data `posedge D` at 100,004,907 ps and reference `posedge CLK` at 100,005,000 ps, with the summary `1 timing violation`. There is no other violation in the run.
  - The notifier made the flip-flop's output x, as its UDP says.
  - One comparison differs: 9,999, the one right after the edge. The outputs agree again from the next comparison, because the next cycle loads the accumulator.
- **Messages with the file:**
  - kirimasim warns on both tiers that the 49 `INTERCONNECT` items to the design's output ports (`sum`, `lfsr`, `state`, `done`, `prod`, `dout`, `full` and `empty`) have no load point, and are not annotated. These ports are not input ports, so none of them is a load point (32.4.4, M6). All the items are 0, so leaving them out changes no time.
  - Icarus 13.0 annotates the delays. It reports `TIMINGCHECK not supported` for the 77 blocks, and `Chosen value not defined` for `VOLTAGE` and `TEMPERATURE`, which give no typical value.
  - Icarus cannot place 46 `INTERCONNECT` items (`Could not find intermodpath`): the 44 from the input port `din`, and 2 from cell outputs to the `D` of a flip-flop.
  - Its compiler warns that timing checks are not supported, and that delayed signals become copies of the original signals.

### Readings

- **The file costs about 35 to 50%.** With the checks on, 13.1 s becomes 19.5 s on the VM and 12.9 s becomes 18.9 s native; with them off, about 12.7 s becomes 17.4 s. With the delays, each cycle is spread over 147 time slots, and the events grow by about 70%. How the time splits between those events and the rest is not confirmed: no profile was taken.
- **The checks cost 9 to 12% with the file:** 17.42 s against 19.50 s on the VM, and 17.37 s against 18.89 s native. Without the file they cost about 2%. Why is not confirmed.
- **Icarus is about 8 times faster** with the file and the checks off (2.15 s against 17.4 s), against about 7 times without the file. Icarus runs no timing checks.
- **Output with the file, compared with Icarus's** (section 8 of the proposal). The comparisons at the falling edges agree, as the checksum shows. To compare the times of the changes as well, the netlist's 65 output bits were traced for the first 200 cycles (2 µs). A probe was added to a copy of the testbench, by hand; it is not part of the flow. Both tiers and Icarus ran it.
  - The two tiers print the same lines.
  - **After the first nanosecond,** Icarus differs only in the 8 bits of `dout`: 119 of their 260 changes come 0.01 to 0.06 ns earlier or later.
  - `dout` comes from the FIFO's read multiplexers, 8 `mux4_1` cells. Their select inputs have conditional paths beside an `ifnone` path, and the file gives each path its own values.
  - kirimasim uses the path whose condition holds; the `ifnone` path is used only when no condition holds (30.4.4.4). Icarus's times are those of the `ifnone` values; M6 recorded that Icarus leaves `COND` items unannotated, with no warning.
  - For example, at 115.27 ns, `S1` of one of the cells falls while `A0` is 0, `A2` is 1 and `S0` is 0. The path with that condition holds, and its typical fall delay is 0.130 ns. kirimasim changes the output at 115.40 ns, and Icarus at 115.41 ns, after the `ifnone` delay of 0.144 ns. Both round to the cells' precision of 10 ps.
  - With each `COND` item given its `ifnone` values (491 items), the two print the same change times for every bit after the first nanosecond.
  - **In the first nanosecond,** the flip-flops leave x for their reset values about 0.1 ns later on kirimasim. With `--negative-timing-checks=on`, the reset and the clock reach the flip-flop's UDP through the delayed signals of 31.9, and Icarus makes the delayed signals copies of the original signals. With `--negative-timing-checks=off` this difference goes away.
  - One difference is left, with the `ifnone` values above, at time 0, when all six inputs of the `mux4_1` cells leave x at once. kirimasim takes the smallest delay of the active paths (30.5.3), 0.14 ns from `S1`; Icarus takes 0.16 ns. This is M6's "two inputs at once".

## The proposal's open points

- **OpenSTA builds on this Mac** at `499e6e72`, with AppleClang 21.0.0, Tcl 8.6.18 (Homebrew's `tcl-tk@8`), SWIG 4.5.1, Bison 3.8.2, Flex 2.6.4 (Homebrew's, given to CMake by path) and CUDD 3.0.0.
- **What OpenSTA writes without parasitics:**
  - 958 `INTERCONNECT` items, all 0;
  - `TIMINGCHECK` items with `SETUP` and `HOLD`, and `RECOVERY` and `REMOVAL`, apart, with negative hold and removal limits, and with no conditions;
  - `WIDTH` on both edges of the clock and the falling edge of the reset;
  - `COND` on the `IOPATH` items of state-dependent paths, written as the models write the conditions.
- **The time of section 2** is measured in steps 3 and 4 and not worked on here.
- **Cell types:** the design uses 23 types, and kirimasim runs each model as the PDK gives it.

## Not confirmed

- Why the native tier is no faster on this design (no profile).
- How the time with the file splits between the events of the delays and the checks (no profile).
- Why Icarus cannot place the 2 `INTERCONNECT` items from cell outputs to the `D` of a flip-flop.
