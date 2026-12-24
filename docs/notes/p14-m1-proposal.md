# P14 M1: module schematics in VS Code — proposal

[日本語](p14-m1-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `1a0fe8abd`. Status: **approved on 2026-12-24**, with the recommended answer to each question; complete since 2026-12-26, see the [results](p14-m1-measurements.md). It covers milestone M1 of the [P14 plan](p14-integrated-debug-plan.md) and uses the [results of M0](p14-m0-measurements.md). Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note. The specification text of each step is shown to the maintainer before it is implemented.

## Summary

- **What the user gets:** in VS Code, open the schematic of any instance, click a node to see its source line, and open a child instance from the drawing.
- **kirimasim:** `inspect` gains the option `--schematic` and the positions that M0 found missing. The graph is made from SIR in C++.
- **kirimasim-vscode:** a schematic view with elkjs, on top of the existing Python service and its checked run records. This is the first part of stage V3.
- **Order:** M1 can start now. It needs neither the saved database (P8 M1b) nor the Python library (P8 M3), which [changes the plan](#what-m1-builds-on).

![kirimasim inspect --schematic takes positions and ports from slang and the logic from SIR, and writes design.json. The extension keeps it with the hashes of its inputs. The Python service checks it and hands one graph at a time to a webview, where elkjs places it. A click opens the source line.](../diagrams/p14-m1-flow.svg)

## What M1 builds on

The plan put M1 behind four milestones that have not started: P8 M1b, P8 M3, P13 M1 and P13 M2. The extension has since gained what M1 wanted from the first two. It runs `inspect`, keeps the output in a run directory together with the inputs and their SHA-256, and checks both before it opens a source file.

| Choice | Effect |
| --- | --- |
| **A. Use the run record (chosen)** | M1 starts now. `inspect` writes to standard output as today. When P8 M1b adds saved files, they carry the same JSON |
| B. Keep the plan's order | P8 M1b, P8 M3, P13 M1 and P13 M2 come first. Nothing in M1 becomes simpler, because the extension has its own reader |

The exit criterion "the same database gives the same graph" becomes "the same inputs, options and version give the same JSON, byte for byte".

## What a first look found

The prototype of M0 read a small design with every kind of container, and Ibex, with kirimasim 0.7.1.

| Question | Found | What follows |
| --- | --- | --- |
| Do interfaces work? | An interface instance has a graph, but an interface port of a module is missing from the drawing, and so are its connections | An interface port becomes one node with a pin per member that the module uses |
| Functions, tasks and generate blocks? | They are drawn. The body of a package function and of a task is part of the process that calls it | No separate graph. The source line is the one of the assignment |
| Classes? | A process that calls a method is one node per output, without the reads and writes inside the method | Drawn as such, and marked as incomplete |
| Do instances of one module differ? | Ibex has 34 instances of 19 modules and 22 different graphs. `hierarchy_fanout` has 129 instances and 2 graphs | One graph per different instance, with names relative to it. Instances refer to it by number |
| How large is the output? | In compact JSON, the 22 graphs of Ibex take 612 kB, next to 308 kB for its hierarchy | No index or compression in M1 |
| Where are the missing positions? | SIR has none for signals either. slang has them for ports, instances and signals, and `inspect` already reads slang | They come from the builder of `inspect`, not from SIR |

## What M1 builds

### 1. Positions in `inspect`

Each port and each instance that is not a top gets the position where it is written: file, line and column. The existing `location` of an instance stays the position of its *definition*, so the new field of an instance has a name of its own, `instanceLocation`. These are additions, which readers of `kirimasim.introspect/1` ignore when they do not know them.

### 2. Graphs from `inspect --schematic`

- The option needs `--format=json`. It lowers the design to SIR, so a design that kirimasim cannot run has no schematic. `inspect` then reports the construct and exits as a run does. Without the option, `inspect` stays as it is, SIR included.
- The document gains a list of graphs, and each instance the number of its graph.

| Object | Content |
| --- | --- |
| Graph | Definition, nodes, edges, and what was left out, by kind |
| Node | Kind (port, interface port, instance, assignment, combinational, latch, register, process, undriven signal), name, position, and whether its inputs are complete. An undriven signal has the position of its declaration |
| Edge | Driving node and pin, reading node and pin, signal, bit range, width |

- Nodes and edges come in the order of SIR, which is the same every time. The graph is at assignment level. Operators follow in M2.
- `introspect` then depends on `sir` as well as slang. `kernel` stays untouched.

### 3. The schematic view

- **Opening:** from an instance in the Design view. The extension offers `--schematic` when it inspects. An older kirimasim refuses the option, and the message then names the version that is needed.
- **One level at a time:** opening a child instance replaces the drawing, and a path at the top leads back. Child instances are not unfolded inside the drawing of their parent.
- **Click:** opens the source line through the existing checks. If a file changed since the inspection, the view says so and opens nothing.
- **Limit:** 500 nodes and 1,200 edges, chosen in M0. Above it the view shows the counts and asks before it draws. A layout can be cancelled and stops after 60 s.
- **Safety:** the view stays off in Restricted Mode. Names from the design are text, never markup. Scripts come from the extension only.
- **elkjs 0.12.2** with Brandes–Köpf placement becomes the first runtime dependency of the extension: pinned with its hash, unmodified, a file of its own, with the EPL-2.0 text and the place to get its source.

## Exit criteria

| Criterion | Check |
| --- | --- |
| Every module of the 12 circuits with hardware and of Ibex is drawn | Automatic, in VS Code. The other 13 circuits say that there is nothing to draw |
| Every node opens its source line | Automatic: 100 % of the nodes have a position. For a port, an instance and an undriven signal, the line contains its name |
| The same inputs give the same JSON | Four runs, two each on dev and release, byte for byte |
| Edges are right | On small designs with graphs written by hand, and against the prototype on the 25 circuits and Ibex. Every difference is explained |
| Containers | A generated matrix: module, generate, interface, package function, task and class method, with ports by name, by order and by `.*` |
| Speed | Layout at most 1 s at the 95th percentile, and the time of `inspect` with and without the option |
| Hosts | macOS and WSL2, and VS Code 1.90 as the oldest supported version |

## Steps

Each step is a change of its own, checked and pushed on its own.

| Step | Repository | Content | Needs before it starts |
| --- | --- | --- | --- |
| 1 | kirimasim | Positions of ports and instances | The text for INTROSPECTION_SPEC 1, 2 and 4, and the changed expected output of `inspect`, approved |
| 2 | kirimasim | `--schematic` and its graphs, with the matrix | The text for CLI 2.9 and INTROSPECTION_SPEC, approved |
| 3 | kirimasim-vscode | The reader of the graphs and the view | Step 2 in a build. The release of kirimasim that has it, before users can try it |
| 4 | Both | The exit criteria on macOS and WSL2, a result note, and the reference and the pictures of the extension | Step 3 |

## Not in M1

Operators inside an assignment, tables of drivers and loads, cones, values from waveforms, and links to and from Surfer. They belong to M2 and M3.

## Not confirmed

- Size and time on a design larger than Ibex. Step 2 measures CVA6, which has 332 instances.
- Whether the worker of the webview runs in VS Code 1.90. M0 used 1.151.1.
- How a module with several hundred ports looks. If it is unreadable, ports are grouped, which changes only the view.

## Questions and answers

The maintainer took the recommended answer to all five on 2026-12-24.

1. **Start M1 now, without P8 M1b and M3 and before P13 M1 and M2** (choice A). Recommended: yes.
2. **`introspect` may depend on `sir`,** which changes the table in `CLAUDE.md` (item 4 of the plan's approvals). Recommended: yes.
3. **The additions to `inspect`:** the positions and `--schematic` (item 7 of the plan's approvals, for M1). Recommended: yes, with the specification text shown before each step.
4. **elkjs 0.12.2 as a runtime dependency of the extension,** on the conditions above. Recommended: yes.
5. **One level at a time,** without unfolding a child inside its parent. The plan names folding and unfolding for M1. Recommended: yes, and decide on unfolding after people have used the view.
