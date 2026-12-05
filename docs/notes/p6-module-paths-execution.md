# P6 M1: module paths of every form run

[日本語](p6-module-paths-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-module-paths-proposal.md), the rest of M1 of the [P6 timing plan](p6-timing-plan.md). M1a ran first ([record](p6-checks-off-execution.md)). The work went in the six steps of section 12 of the proposal, each with its own tests on both tiers, and each with its expectation changes in a commit of their own before it.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. Drivers inside the cell | `cf2ede0f`, `f1ff5bea` | A destination's drivers in the cell instance (the module that declares the paths and its child instances) are resolved with their strengths and delayed as one driver; drivers outside the cell are not delayed (O12). Several drivers, three-state gates, MOS switches, UDPs, child and grandchild instances, and cells nested in cells |
| 2. Vectors and selects | `fc9ec4ec`, `ea8181d7` | `=>` pairs bits from the right end and `*>` every bit with every bit; constant bit-, part- and indexed part-selects; each destination bit selects its delay on its own; the edge of a vector source on its rightmost bit (30.4.3, 30.4.5, 30.5.3, O12) |
| 3. `inout` and interface ports | `e831b4ef`, `2a18bb2b` | `inout` sources and destinations, and nets named through an interface port, with or without a modport; the drivers inside the cell are those written in the cell (O12) |
| 4. Variable destinations | `07e19798`, `0cb17ce4` | An `output` variable is delayed where its value leaves the cell through its port; inside the cell, hierarchical references, waveforms and VPI see it undelayed (O12) |
| 5. `ifnone` and duplicates | `76683240`, `214df8c5` | `ifnone` beside an unconditional edge-sensitive path, which does not turn it off; a path declared twice is two paths, and the smaller delay wins (30.4.4.4, 30.5.3, O12) |
| 6. Net delays | `a5523dbc` and the commit of this note | Delays declared on nets (`wire #(1, 2, 3) n;`), bit by bit after the drivers are resolved, by Table 28-9, with pulses filtered as for a continuous assignment, after the drivers' own delays and a path's published value; no delay for a change of strength alone (28.16, 10.3.3, O13) |

- **New errors** where slang accepts the form (section 7): a select in a path terminal that is not constant (30.4.2, A.7.3), and a parallel edge-sensitive path to more than one bit (30.4.3). Whether slang accepts them by design is still not confirmed.
- **Amendment made during step 6** (UNSPECIFIED_BEHAVIOR.md O13, proposal section 6, 2026-12-06). A port between a net with a delay of its own and another net is a continuous assignment to it or from it, not a merge of the two nets (23.3.3), so the other side keeps its own value. Connections that join the net both ways stay for M5: drivers that meet it through a port, an `inout` port of it, an `alias` of it. A net of an unpacked type with a delay is unsupported too. The proposal had not said how a port meets a net delay.

## Where the rules live

- **Drivers inside the cell:** `Lowerer::checkModulePathDrivers` (`src/front/lower_module_path.cpp`). For each cell and destination net, deepest cell first, it moves the drivers inside the cell onto a private net, and adds a relay that publishes the private net's resolved value as the path's origins, one per bit.
- **Terminals:** `Lowerer::specifyTerminal`, shared with the timing checks; `sir::modulePathBits` pairs the bits of a row for both tiers.
- **Variable destinations:** `Lowerer::delayVariablePort`. A relay in the cell reads the variable, makes each bit strong and publishes it on a private net, from which the port processes read.
- **Net delays:** `Lowerer::delayNets` moves every driver of the net (continuous writers, gates and UDPs, MOS outputs, and path relays) onto a private net `<net>.$undelayed`, and adds a relay `<net>.$netdelay` that publishes its resolved value bit by bit. The SIR row `net-delay` names both nets, the relay, its first origin and the three delays. The kernel delays those origins: `Scheduler::driveNetDelay` selects by Table 28-9 (`netDelay` in `src/kernel/module_path.cpp`) and filters pulses through the same pending state as a continuous assignment's delayed drive.
- **Path selection, pulses, functional arrival:** the kernel's existing rules (`Scheduler::driveModulePath`), unchanged in meaning; step 5 removed three checks that stood in their way.
- **The verifier:** `sir::verifyModulePaths` and `sir::verifyNetDelays` (`src/sir/module_path.cpp`).
- **The reference implementation:** `valsem::netDelay` holds Table 28-9 for the kernel's unit tests to cross-check.

## Tests

`cli/specify_p6` runs, on `--tier=vm` and on `--tier=native`, the generators of M1a and M3a and two of M1:

- `tools/gen_module_path_matrix.py`. Its expected values come from `tools/module_path_reference.py`, a plain reference written from Tables 30-2, 30-3 and 28-9, 30.5.3 and the scalar contract. It takes every timed change at once and walks them in time order, sharing no code with the kernel.
  - Step 1: eleven kinds of driver × 1, 2, 3, 6 and 12 delays × no driver, a pullup or a pulldown outside the cell, a nested cell and a cell with no driver.
  - Step 2: 12 path shapes × 3 spellings of each terminal × the directions `[3:0]` and `[0:3]`, and the two new errors.
  - Step 3: the drivers matrix for an `inout` destination, an interface port and a modport, and hand-written `inout` and interface cases.
  - Step 4: eight kinds of writer × five delay counts × five destinations (a net with no pull, a pullup or a pulldown, a four-state and a two-state variable), and hand-written cases.
  - Step 5: five forms of duplicates and `ifnone` × five delay counts, and a case with a conditional path as well.
- `tools/gen_net_delay_matrix.py` (step 6). Its expected values come from `net_table` and `run` of the same reference, and from hand calculation for the separate cases.
  - The kinds of driver of the path matrix × 1, 2 and 3 delays × no pull, a pullup or a pulldown.
  - Places: the top, a generate block, an instance, an interface, and a driver in another module through a hierarchical name.
  - Ports: a net with a delay inside or outside an output port and an input port.
  - Net kinds: `wire`, `tri`, `wand`, `triand`, `wor`, `trior`, `tri0`, `tri1`, `uwire`.
  - Chains: a delayed assignment or gate, a delayed three-state gate, two nets with delays one after the other, a path destination outside and inside the cell, and a net declaration assignment.
  - Separate cases: force and release, a change of strength alone, a weak driver, a vector, a zero delay, a port whose inside keeps its own value, and min:typ:max with `--mintypmax`.
  - The forms that stay unsupported: a switch, an alias, an `inout` port, an unpacked net, and drivers that meet through a port.

`cli/specify_p6` passes 390 runs, 195 cases on both tiers. The path matrix gives 81 of the cases and the net-delay matrix 50.

Unit tests: the kernel's net-delay rules (`NetDelayValues`, `NetDelays` in `tests/unit/module_path_test.cpp`: every arity and transition against `valsem::netDelay`, pulse filtering, strength alone, registration, and a delay past the largest time); and the `net-delay` row of SIR through the shared kernel and twelve malformed rows that the verifier rejects (`NetDelaySir` in `tests/unit/module_path_sir_test.cpp`).

`tools/mutants.py` gained 28 mistakes over the six steps, and two were moved to follow the code. Each was caught by hand when it was added. One mistake that step 6 first wrote survived: it removed two conditions of the overflow check of `Scheduler::driveNetDelay`, which were always true where the check runs. The code now leaves them out, and the mistake was dropped.

## Cell libraries

Run outside the repository, as in M1a and M3. The libraries are not copied into it.

- **GlobalFoundries gf180mcu, 7-track** (the copy of the [survey](p6-cell-library-survey.md)). Its cells take their outputs from a functional submodule, which step 1 made run.
  - 193 of its 229 cells run. The other 36 write `ifnone` on an edge-sensitive path, which 30.4.4.4 does not allow and slang rejects.
  - Of those 193, the 175 with inputs and outputs got 300 random input changes each. The other 18 are fillers, ties, antenna, endcap and hold cells.
  - With the timing checks off, all 175 print the same as Icarus 13.0, on both tiers (2026-12-06, after step 6).
  - With the checks on, all 175 run on both tiers. The three sizes of the negative clock gate `icgtn` report 2 violations each under the random stimulus, the same on both tiers; the other 172 print the same as Icarus 13.0.
- **IHP sg13g2** (`e73adb40`). The testbench of M3a, with the checks on, gave the same 30,400 lines as Icarus 13.0 on both tiers, for the stimulus with and without x, with no violation (2026-12-06).
- **SkyWater sky130** was not run again for M1. Its paths are scalar, with one driver inside the cell, which M1a already ran.

## Cross-checks with other simulators

- Icarus 13.0 printed the same as kirimasim where it runs the form: the gf180 cells, `inout` probes, simple duplicates, and most of the output-variable matrix.
- It is not a reference for:
  - vector paths: it applies the delay of the least significant bit to every bit;
  - selects in path terminals, interface ports, and `ifnone` beside an edge-sensitive path: it rejects them;
  - output variables: it delays the variable itself, and a two-state variable outside holds x;
  - net delays: Icarus 13.0 and 14.0 (devel, `ca6b8d3`) both say that they are not supported. Their expected values come from the clauses alone. The fixed P1 probe `bare_delayed_net` (`tests/gates/p1_probes.txt`), which Icarus 13.0 does not compile, now prints its expected lines on kirimasim.

## Not yet

- `PATHPULSE$`, pulse styles and `showcancelled` (M2).
- Switches, `trireg`, and nets joined both ways with a net that has a delay (M5).
- A variable named through an interface port as a destination: no milestone until a person decides a reading.
- SDF (M6).
