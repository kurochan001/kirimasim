# P6 M8: acceptance on a synthesized netlist

[日本語](p6-acceptance-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `cf955918`. Status: **approved on 2026-12-06**: items 1 to 3 and 5 of section 10 under the maintainer's standing approval of the recommended choices, and item 4, the tools that write the SDF file, by the maintainer's own choice the same day (A: OpenSTA and CUDD, built from source), as a new tool needs a person's approval. This is the proposal for M8 of the [P6 timing plan](p6-timing-plan.md): a gate-level netlist built from an open standard-cell library runs on both tiers with its timing checks and an SDF file, a violation caused on purpose is reported where expected, and the times are recorded beside Icarus 13.0 (PERFORMANCE 5.3; no speed target). The plan named IHP's sg13g2 as the library and Yosys as the synthesis tool (both approved 2026-12-06). A prototype run on 2026-12-06 (section 2) found two things that kirimasim does not yet run, and M8 takes them first.

## 1. What it adds

- **Path destinations joined to other nets** (section 3): a module path whose output port is connected to a bit or part of a net outside, or is joined to another net by a switch, an `alias` or an `inout` connection that is not collapsed. Today this is the error `unsupported: specify destination with passive connectivity (not implemented yet)`.
- **Load points on selects** (section 4): an input port connected to a bit or part of a net outside becomes a load point in a design that calls `$sdf_annotate`, as a port connected to a whole net is since M6 step 4.
- **The acceptance flow** (sections 5 to 8): a small design written for this, synthesized with Yosys onto sg13g2, run against its RTL on both tiers, then with an SDF file and a violation on purpose, and the record.

No change to the language that kirimasim accepts beyond these, and no change to SDF's rules (O17).

## 2. The prototype

On 2026-12-06, a small design (an 8-bit accumulator with a load, a 16-bit LFSR and a three-state handshake on one clock with an asynchronous reset) was synthesized with Yosys 0.70 (Homebrew, `0c11ea09`) and the typical Liberty file of sg13g2 (`sg13g2_stdcell_typ_1p20V_25C.lib`, IHP-Open-PDK `e73adb40`), with `synth -flatten`, `dfflibmap`, `abc -liberty` and `hilomap`. The netlist has 105 cells of 13 types, among them 26 flip-flops `sg13g2_dfrbpq_1`. A testbench ran it beside the RTL for 20,000 cycles of random inputs and compared every output each cycle.

- **The netlist does not run as written.** Yosys connects cell outputs to bits of vector nets (`.Q(sum[3])`). Such a port is not collapsed; kirimasim joins it to the bit outside by identity edges, and a module path whose destination is joined so is unsupported in the front (`Lowerer::checkModulePathDrivers`), the verifier (`verifyModulePaths`) and the kernel (`Scheduler::configureModulePaths`). M1's proposal kept this for M5 (its section 7, "Kept"), and M5's proposal did not take it, so it is still open.
- **With scalar connections it runs.** With the ports split (`splitnets -ports`) and a wrapper that connects each to a scalar wire, the netlist gave the same outputs as its RTL in every cycle, on both tiers and on Icarus 13.0 (`-gspecify`).
- **With the three refusals removed it runs too.** Removing them in a scratch build (not committed) made the netlist as Yosys wrote it give the same outputs as its RTL in every cycle on both tiers, and a cell driving one bit of a vector gave the same waveform as Icarus 13.0. That is evidence for section 3, not its tests.
- **Time.** For 200,000 cycles, with the scalar connections, kirimasim took 43.2 s (VM) and 42.6 s (native) on a dev build, and Icarus 13.0 took 5.0 s, both without SDF and with all path delays 0. The checks are not the cost: with `--timing-checks=off`, 50,000 cycles took 10.8 s, the same per cycle. The run had 843 active events and 725 slot changes per cycle. A release build is not measured yet; M8's record measures it (section 8).

## 3. Path destinations joined to other nets

- **Rule.** A module path delays what the cell's drivers put on its output port (30.4, 30.5; O12): the drivers outside the cell are not delayed. When the port's net is joined to other nets by identity edges (a port not collapsed, 23.3.3.7), by a switch or by an `alias`, the cell's drivers are still drivers of that network, and the network resolves them with the others. So the path's origin is one driver of its node, delayed as now, and the node may belong to a component with edges.
- **The one place:** the kernel resolves a component with edges from the committed values of its origins (`Scheduler::resolveStrengthComponent` and the network solve); a delayed origin commits through `Scheduler::driveStrength` as now. The three refusals go: `Lowerer::checkModulePathDrivers`, the verifier's `module-path destination requires no passive connectivity`, and the edge test in `Scheduler::configureModulePaths`. The node's kind stays `wire` or `tri` (the private net of M1). (Amended 2026-12-18, #282: the destination's own net stays `wire` or `tri`; a bit of it that a port joins to a net of another kind has the kind of Table 23-1, so the kernel refuses only a `trireg` node.)
- **The other entries:** every connection that kirimasim lowers to edges (a select of a net, an `inout` connection not collapsed, an `alias`, `tran` and the switches of 28.8, MOS switches) reaches the same network solve, so each is a test, not a branch.
- **Kept:** a destination whose own net has a delay (M1, section 6 of its proposal), and `trireg` destinations.
- **SIR_SPEC** loses the verifier rule; UNSPECIFIED_BEHAVIOR O12 gains one sentence: a destination joined to other nets is one driver among theirs.

## 4. Load points on selects

- **Rule.** M6 step 4 made each bit of an input port a load point when its net inside is a whole `wire` or `tri` net with no driver inside and its connection is a whole net outside of the same shape that is not a `uwire` (32.4.4; SYSTEM_TASKS 16). A synthesized netlist connects nearly every input pin to a bit of a vector net (`.A(sum[0])`), so `INTERCONNECT` and `PORT` on those pins would only warn. The rule widens to connections that are a constant bit-select or part-select of a net outside, of the same width as the port; each bit of the port is a load point whose root is that bit outside.
- **The one place:** `Lowerer::connectPartialNetPorts` joins such a port by identity edges today; in a design that calls `$sdf_annotate`, for a port with no driver inside, it gives the bits to `Lowerer::makeLoadPoints` instead, which builds the rows as for whole nets (step 5's rows by source included). The names that meet a bit (`interconnect-net`) already carry declared indices.
- **The other entries:** connections by position, by name, `.name` and `.*`, in generate blocks and at any depth, all reach `connectPartialNetPorts`. A select whose index is not constant, a concatenation, and a port with a driver inside stay as today (identity edges, and the warning of an item that names them).
- **SYSTEM_TASKS 16, SIR_SPEC (load points) and UNSPECIFIED_BEHAVIOR O17** gain the wider rule.

## 5. The design and the flow

- **The design** is written for this, under the project's licence, in the repository (`bench/acceptance/`): the prototype's design, grown to a few hundred cells (adding a small multiplier and a FIFO), with one clock, an asynchronous reset, vector ports and its own testbench, which compares the netlist with the RTL every cycle and prints a checksum.
- **The flow** is a script, `tools/acceptance_flow.py`, run by hand, not in CI (the tools are not on the runners). It fetches IHP-Open-PDK at a pinned commit (the Verilog models, the UDP file and one Liberty file, by sparse checkout) into a directory outside the repository, runs Yosys with a fixed script, writes the SDF file (section 6), and runs kirimasim on both tiers and Icarus 13.0. Nothing from the PDK and no generated netlist or SDF file is committed (PERFORMANCE 5.2, category C).
- **Yosys:** the version found by `yosys -V`, recorded with each run; 0.70 at the time of this proposal.

## 6. The SDF file (item 4)

Yosys 0.70 has no command that writes SDF (`help write_sdf` finds none), and Homebrew has no formula for OpenSTA or OpenROAD (checked 2026-12-06). Two ways:

- **A. OpenSTA (recommended).** The static timing engine of the OpenROAD flows, under GPL-3.0; it is only built and run, and its source is not read (CLAUDE.md, clean room). Built from source at a pinned commit (`499e6e72` was its head on 2026-12-03) with CUDD 3.0.0 (BSD, also built from source); its other prerequisites (CMake, Tcl, SWIG, Bison, Flex, Eigen) are already installed from Homebrew. It reads the netlist and the Liberty file, takes a clock, and writes the SDF file, with no parasitics (so the wire delays come from pin loads only). Its SDF is what users of the open flows bring, so it also tests the reader on a file that kirimasim did not write.
- **B. A script in `tools/`** that writes SDF from the Liberty tables: each cell's `IOPATH` from the delay tables at a fixed input slope and the load of its fanout pins, and `TIMINGCHECK` from the setup and hold tables. No new tool, and CI could run it, but it tests kirimasim's reader only on files written by the project.

Recommended: A, with B as the fallback if OpenSTA does not build on macOS.

## 7. Timing checks and the violation on purpose

- The flip-flops' `$setuphold`, `$recrem` and `$width` run with their limits from the SDF file (`TIMINGCHECK`). The testbench changes one data input inside the setup window of one clock edge, once, at a time chosen from the SDF file's limit.
- **Expected:** one `$setuphold` violation, at that flip-flop and that time, on both tiers; the notifier makes the flip-flop's output x, as its UDP says (the survey, item 4), and the comparison with the RTL reports the cycles that differ from then on; no other violation in the run.
- Icarus 13.0 does not run timing checks, so this part is checked against the expected values alone.

## 8. What is recorded

A record, `docs/notes/p6-acceptance-execution.md`, under PERFORMANCE 5.3: the versions of Yosys, OpenSTA (or the script), Icarus and the PDK commit; the number of cells by type; cycles; mismatches against the RTL (expected 0 before the violation); the violation; and, on a release build, the median of 5 runs of each: kirimasim VM and native with and without SDF and with the checks on and off, and Icarus 13.0 with the same SDF file where it applies (it ignores `TIMINGCHECK`). Output with SDF is compared with Icarus's; a difference is explained by a clause, or recorded as not confirmed.

## 9. Steps

1. Path destinations joined to other nets (section 3), with a matrix: place of the join (select, part, `inout`, `alias`, `tran`, MOS switch) × the path's form (simple, edge-sensitive, conditional) × delays and pulse limits × both tiers, compared with `tools/module_path_reference.py`; Icarus 13.0 where it runs the form.
2. Load points on selects (section 4), with cases added to `cli/sdf`: bit and part, positions, names, generate, nested, several sources, and the forms that stay as today.
3. The design, the flow without SDF, and the record of section 8 without SDF.
4. The SDF file (by item 4), the checks, the violation on purpose, and the record; M8's end.

## 10. Approvals this proposal needs

1. Section 3, with its change to SIR_SPEC and O12.
2. Section 4, with its changes to SYSTEM_TASKS 16, SIR_SPEC and O17.
3. The design and the flow of section 5: the design in `bench/acceptance/`, the script run by hand, nothing from the PDK committed.
4. The SDF file: A (OpenSTA and CUDD, built from source, new tools) or B (a script, no new tool). **The maintainer chose A on 2026-12-06.**
5. The record of section 8 and the violation of section 7.

## Not confirmed

- Whether OpenSTA builds on this Mac (macOS 27, arm64) with Tcl 9.1, SWIG 4.5 and Eigen 5.0; its README lists Tcl 9.1.0, SWIG 4.1.1 and Eigen 3.4.0 for macOS.
- What OpenSTA writes without parasitics: whether it writes `INTERCONNECT` items and with which values, and the form of its `TIMINGCHECK` items and conditions. Checked after building, with its own `help`.
- The cause of the time in section 2. It is measured in M8 and not worked on in M8; improving it belongs to P7's performance work, if the maintainer puts it there.
- Whether a larger design uses cell types whose models kirimasim rejects; the prototype used 13 of the 84.
