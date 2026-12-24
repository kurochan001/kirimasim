# P14 plan: schematics, tracing and an integrated debug view in VS Code

[日本語](p14-integrated-debug-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-01. Base `d40be856`. Status: approved by the maintainer on 2026-12-23, with M0 first in the order and the decisions recorded in "Approvals"; M0 is [measured](p14-m0-measurements.md), and M1 ([proposal](p14-m1-proposal.md)) is complete since 2026-12-26 ([results](p14-m1-measurements.md)). Written at the maintainer's request of 2026-12-01 for a plan that brings kirimasim, the Surfer waveform viewer and VS Code together into an integrated debug environment, and for how its schematics are made. It follows an investigation of the open-source parts available (see "Sources"). Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals" and are made only after a person approves them.

## Purpose

Debugging RTL means moving between the source, the hierarchy, the waveforms and the schematic, and following a wrong value back to where it came from. An integrated debug environment ties these views together: a signal selected in one view is shown in the others (cross-probing), the drivers and loads of a signal can be followed, and the values at the cursor time are written on the schematic and the source (value annotation).

kirimasim has or plans the layers underneath: the design database of [P8](p8-design-introspection-plan.md), the control protocol of [P9](p9-simulation-control-plan.md), and waveforms in Surfer through [P13](p13-waveform-viewer-plan.md). P14 adds what joins them: schematics made from what kirimasim runs, tracing of drivers and loads, value annotation, and a VS Code extension that holds these views and links them with Surfer and the editor.

## The parts of an integrated debug environment

| Part | What it does | Where it comes from |
| --- | --- | --- |
| Source view | Shows and edits the source | VS Code |
| Language features | Definitions, references, hierarchy, parameter values in the editor | slang-server, a separate open-source extension (MIT); not part of P14 |
| Hierarchy browser | The tree of instances, with ports and parameters | P8's design database, shown by the extension (M1) |
| Waveforms | Values over time | Surfer (P13) |
| Schematic | The RTL schematic of a module, or of a cone of fan-in or fan-out | A graph made by kirimasim (M1, M2), laid out by elkjs, drawn by the extension |
| Driver and load tracing | Which assignments drive a signal and which read it, and which driver was active at a time | M2, M3 |
| Value annotation | The values at a chosen time on the schematic and in the editor | M3 (waveform files), M4 (a paused run) |
| Cross-probing | Source, schematic and waveform follow one another | M3 |
| Design database | The static information of the elaborated design | P8's saved database, extended by P14 |
| Waveform database | The values over time | FST read through wellen (P13) |
| Tracing through time | From a wrong value back across clock edges to its cause | M5 |
| State machine view | States and transitions drawn from the design, with the waveform's state sequence | Out of scope; a separate proposal |

![The VS Code extension is the user interface; a Python service opens the design database, reads waveforms, talks to a paused run and is the one WCP client of Surfer.](../diagrams/p14-debug-architecture.svg)

## What exists

- P8 (proposed) defines `kirimasim inspect`, a saved design database (JSON with a fingerprint of its inputs, M1b) and a Python library in `python/kirimasim/introspect/`. Drivers and loads inside a module are out of its scope.
- P9 (proposed) defines the control protocol and its Python library: pause points, reads by name and watches.
- P13 (approved) reads VCD and FST through wellen, has a Python WCP client `kirimasim.viewer` (M2), lets Surfer follow a paused run (M3) and offers a live view (M4).
- [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) (V0 to V2 accepted) has the VS Code extension and a Python service on the standard library, which exchange JSON lines over standard input and output. The service opens saved results, designs and coverage, and has a WCP client of its own that opens waveforms in Surfer.
- SIR keeps the source location of its instructions (SIR_SPEC.md, format 1). How complete these locations are for schematic nodes is checked in M0.
- Surfer's WCP lets a client ask, in its greeting, for events that Surfer sends when the user acts on a signal: `goto_declaration`, `add_drivers` and `add_loads`. These names were found in third-party issues that quote Surfer's documentation; M3's proposal reads them from Surfer's source, which may be read (P13, decision 6).

## Decisions

1. The schematic comes from SIR. kirimasim makes the schematic graph from the same SIR that it executes, not from a separate synthesis. Every node and edge carries the SIR source location, the hierarchical path and bit range by P8's naming rule, and the waveform name by P13's rule. One set of identifiers ties together the schematic, the design database and the waveform, which value annotation and tracing need. The graph is built in the layer of P8's `introspect`, never in `kernel`. Ports and the boundaries of instances come from P8's model, as SIR folds the ports that join two nets into one net (SIR_SPEC 3.5; P8, decision 3); the logic inside each instance comes from SIR, and the name table of P8 preparation 4a joins the two.
2. Two granularities. The first is one node per continuous assignment or per output of a procedural block, which is quick and certain. A module shown on screen can be expanded to operators: arithmetic, logic, comparison, concatenation and select operators, multiplexers from `?:`, `if` and `case`, flip-flops, latches and constants. Procedural blocks become multiplexer trees by a method designed from published work (single assignment form and the merging of conditions), not from any tool's source.
3. No synthesis on the main path. A synthesis tool with a SystemVerilog front end and a schematic drawer would give a schematic quickly. But synthesis splits processes and merges logic, so its nets stop matching the waveform's names one to one; parameterized instances become separate modules and generate names and interfaces are flattened; testbench constructs are not read; and it is a second elaboration that can differ from what kirimasim runs. Yosys with netlistsvg is run in M0 only, as a tool to compare with; its source is not read (`CLAUDE.md`, "Code under the GPL or LGPL, and where ideas may come from").
4. Layout by elkjs, drawing by our own code. The layered algorithm of the Eclipse Layout Kernel (ELK), in its JavaScript build elkjs, places nodes with ports and routes edges orthogonally. The ELK paper puts ELK at about 146,000 lines of Java, about 60,000 of them in the layered algorithm; P14 does not rewrite it. elkjs is offered under the EPL-2.0 or the GPL-3.0-or-later; P14 takes it under the EPL-2.0, unmodified, as a dependency of the VS Code extension only, never of kirimasim. The drawing (symbols, pan, zoom, selection, folding, search) and all the linking are written for P14.
5. Bounded views. A schematic shows one module, or one cone of fan-in or fan-out of a chosen depth, up to a node limit (a draft of 300 to 500 nodes); beyond it, child instances stay folded. Layout runs in a Web Worker, uses Brandes–Köpf placement by default, and its results are cached. The grounds are third-party measurements of elkjs on other graphs: in one project, network simplex placement took about 11 s on a graph of 1,000 nodes and 2,400 edges, and about 1.3 s with Brandes–Köpf placement and polyline routing. Nothing has been measured on schematics; M0 measures.
6. A thin extension over a Python service. The VS Code extension, in TypeScript, is the user interface. The work is done by a Python service, which the extension starts and talks to with JSON over standard input and output. Both exist in kirimasim-vscode, and P14 extends them; it makes no second service (corrected on 2026-12-23). The service will also open P8's database, read waveforms through wellen (P13 M1) and talk to a paused run through P9's library. It speaks WCP to Surfer through its own client. Once `kirimasim.viewer` (P13 M2) exists, the two are compared and one of them is kept. The extension never parses SystemVerilog or a waveform file, and there is one WCP client, so meaning stays in one place (`CLAUDE.md`, "Decide meaning in one place, and do not fix by the shape of the symptom").
7. One WCP client at a time. slang-server has a WCP client of its own. Whether Surfer accepts several clients at once is not confirmed; until it is, the service of kirimasim-vscode is the client, and the user guide says to turn off slang-server's link to waveforms.
8. A separate repository for the extension, kirimasim-vscode, under the same licence as kirimasim. elkjs's EPL-2.0 notices and the Node.js tool chain then stay out of kirimasim's repository.
9. Where ideas come from. The rule of `CLAUDE.md` holds: papers, official documents, discussions in issues, and design notes without code. Surfer's source may be read (approved for P13). The source of Vaporview (GPL-3.0 since 1.6.0) is not read, nor that of TerosHDL, whose licence was not confirmed, nor that of any other viewer or synthesis tool; these are only run.
10. An independent oracle for drivers and loads. slang-netlist (MIT) builds a bit-level dependency graph from slang, with drivers and source locations. It is used only in tests, to cross-check the driver and load sets of P14, and is not a dependency of kirimasim.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Prototype and measurements: a small exporter from SIR to a graph in JSON at assignment level; elkjs in a Web Worker inside a VS Code webview; Yosys with netlistsvg on the same modules for comparison | A note records, with the environment and versions, on the fixed 25 circuits and Ibex: the number of nodes and edges per module at both granularities; export time; layout time (median and 95th percentile) per module and per cone of 3, 5 and 10 levels; the frame rate of pan and zoom at 500 nodes; the share of nodes with a source line. From these it chooses the node limit, the default placement and the granularity. Draft targets: layout at most 1 s at the 95th percentile, at least 30 frames per second at 500 nodes, at least 95 % of nodes with a source line |
| M1 | Module schematics in the extension: the graph at assignment level for every module definition, with the differences of each instance after parameters, stored in P8's database; the existing Python service reads it; the hierarchy tree; one level at a time, with instances folded and unfolded; a click opens the source | Every module of the fixed 25 circuits and Ibex is drawn, and every node opens its source line. The same database gives the same graph, byte for byte. A generated matrix covers the containers (module, generate, interface, package function, task, class method) as `CLAUDE.md` asks |
| M2 | Tracing: a table of drivers and loads per signal and bit range; cones of fan-in and fan-out with a depth and a node limit; expansion to operators; symbols for multiplexers, flip-flops and latches | For every signal of the fixed circuits and Ibex, the driver and load sets agree with slang-netlist's, and every difference is classified with its clause of the standard. Expansion to operators keeps every source location of the assignment level |
| M3 | Waveforms, annotation and cross-probing: values at a chosen time, from the waveform file through wellen, on the schematic and as editor decorations; WCP with Surfer both ways: Surfer's `goto_declaration`, `add_drivers` and `add_loads` open the source, the driver list and the cone; a signal selected in the editor or the schematic is added and focused in Surfer; the time is set from the extension (`set_cursor`); the driver that was active at that time is marked | Every annotated value equals what pywellen reads for that net and time, X and Z included. Each event works in a session with Surfer recorded in a note with its version |
| M4 | Live values: the values of a run paused through P9 are annotated the same way and follow each step; Surfer follows through P13 M3 | At each pause of P9's example session, the annotated values equal `sim.get()`, on tier 1 and tier 2 |
| M5 | Tracing through time: from a value at a time, the driver active then, its inputs at the previous clock edge, and so on back, one step per action | On generated designs with a planted fault, the trace reaches the planted assignment, and each step agrees with the waveform file |

## Order and dependencies

- M0 needs only main. M1 needs M0 only: it uses the run records of kirimasim-vscode in place of P8 M1b (the saved database) and P8 M3 (the Python package), as its [proposal](p14-m1-proposal.md#what-m1-builds-on) explains (changed on 2026-12-24). M2 needs M1. M3 needs M2, P13 M1 (wellen) and P13 M2 (`kirimasim.viewer`). M4 needs M3, P9 M5 and P13 M3. M5 needs M3.
- P14's place in the order of side milestones, one at a time (`HANDOFF.md`, section 5): **M0 goes first, before P13 M1** (chosen on 2026-12-23), as it needs nothing from P13. M1 follows it directly (chosen on 2026-12-24). Then, as recommended: M2 after P13 M2; M3 after M2; M4 after P9 M5 and P13 M3; M5 after M4. Each milestone starts with its own proposal.

## What P14 asks of other phases

| Phase | Item | Why |
| --- | --- | --- |
| P8 | The saved database gains tables of drivers and loads and the schematic graphs, with a new schema version, through P14's proposals; P8's own scope is unchanged | M1, M2 |
| P8 | The `introspect` layer may depend on `sir`, to build the graph from SIR | Decision 1. A change to the dependency table of `CLAUDE.md` |
| P13 | The naming rule of P13 M2 is shared; `kirimasim.viewer` receives the events `goto_declaration`, `add_drivers` and `add_loads` | M3 |
| P9 | Values of a paused run by name, already planned in P9 M3 | M4 |
| kirimasim-regress | `view` may also open the schematic of the first error's scope, through its own proposal | After M3 |

These become part of a phase only through that phase's approved proposal.

## Platforms

The extension runs in VS Code on Linux, macOS and Windows. The Python service runs where kirimasim runs, on Linux and macOS. On Windows, kirimasim and the service run through VS Code's remote development (SSH or WSL), with the views on the local machine. M1 ran its schematics over WSL2 with a stand-in for the simulator only ([results](p14-m1-measurements.md#open)).

## Out of scope

- The state machine view: drawing states and transitions found in the design, with the waveform's state sequence. It needs P14 M1 and is a separate proposal.
- Gate-level schematics, physical layout and synthesis.
- Editing the design from the schematic.
- Language features of the editor, which slang-server provides.
- Commands or file formats compatible with commercial tools, and comparing results with commercial tools (`CLAUDE.md`, "What must not go in the public repository").
- A server for AI agents (such as one speaking the Model Context Protocol): P8's and P9's Python libraries can be wrapped later by a separate proposal.

## Not confirmed

- The full list of Surfer's WCP events; whether Surfer sends an event when its cursor moves (none was found, so the extension sets the time and Surfer follows; adding such an event to Surfer is a candidate contribution upstream); whether Surfer's VS Code extension, a web build, offers WCP; whether Surfer accepts several WCP clients at once.
- How complete SIR's source locations are for schematic nodes (M0).
- The speed of elkjs on schematics, and the version of elkjs to pin (M0).
- The versions and dates of slang-netlist and slang-server: v0.12.0 and v0.3.1 were seen, without the year of their release.
- The licences of TerosHDL and of other schematic viewers.
- Running kirimasim and the service on Windows through remote development (M1).

## Approvals

The maintainer approved items 1 to 3 and the first half of item 6 on 2026-12-23, and item 4 and M1's part of item 7 on 2026-12-24 with the [M1 proposal](p14-m1-proposal.md). The rest is open, and each is decided with the proposal of the milestone that needs it.

1. This plan, the P14 row of the README's phase table, and P14's place in the order: approved, with M0 first.
2. The repository kirimasim-vscode and its licence, the same as kirimasim's: approved. The repository already exists.
3. elkjs under the EPL-2.0, as a dependency of the extension only: approved, on the conditions that it is unmodified, is shipped as a file of its own, and comes with its licence text and the place to get its source. M0 used version 0.12.2, which becomes a pinned runtime dependency of the extension in M1.
4. The `introspect` layer depending on `sir` (the dependency table of `CLAUDE.md`): approved. The table changes with step 2 of M1.
5. pywellen as a dependency of the Python service, beyond the check tool under `tools/` that P13 approved: open, for M3.
6. Yosys and netlistsvg as tools run only in M0, for comparison: approved. slang-netlist as an oracle for tests only, with the version reviewed: open, for M2.
7. The additions to P8's saved database: approved for M1, as additions to the JSON of `inspect` whose specification text is approved step by step; open for M2.

## Sources

- F. Skarman, L. Klemmer, D. Große, O. Gustafsson and K. Laeufer, "Surfer — An Extensible Waveform Viewer", CAV 2025, LNCS 15934: <https://link.springer.com/chapter/10.1007/978-3-031-98685-7_19>
- M. Domrös et al., "The Eclipse Layout Kernel", arXiv:2311.00533: <https://arxiv.org/pdf/2311.00533>
- elkjs: <https://github.com/kieler/elkjs>, <https://www.npmjs.com/package/elkjs>
- slang-netlist: <https://github.com/jameshanlon/slang-netlist>
- slang-server: <https://github.com/hudson-trading/slang-server>, features: <https://hudson-trading.github.io/slang-server/features/features/>
- Yosys: <https://github.com/YosysHQ/yosys/blob/main/CHANGELOG>; sv-elab: <https://github.com/povik/sv-elab>; netlistsvg: <https://www.npmjs.com/package/netlistsvg>
- Vaporview 1.6.0 release (licence changed to GPL-3.0): <https://github.com/Lramseyer/vaporview/releases/tag/1.6.0-rel>
- WCP events, quoted from Surfer's documentation in third-party issues: <https://github.com/connerohnesorge/gohard/issues/76>, <https://github.com/ru551n/yavs/issues/876>
- A measurement of elkjs placements on a 1,000-node graph: <https://github.com/rajsinghtech/tsflow/pull/413>
