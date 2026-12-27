# P14 M0: schematics from SIR, measured — results

[日本語](p14-m0-measurements.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Measured with kirimasim 0.7.1 for milestone M0 of the [P14 plan](p14-integrated-debug-plan.md), as its [proposal](p14-m0-proposal.md) describes. The maintainer chose the placement and the limit of one view on 2026-12-24. The other choices below are recommendations for the proposal of M1. Records: [counts, times and versions](../measurements/2026-12-24/p14-m0.json), [every layout time](../measurements/2026-12-24/p14-m0-layout.json), [prototype and scripts](https://github.com/kurochan001/kirimasim-vscode/tree/68d136ca3438dccfe2e6ed2d8b4bbc955caa9ac4/prototype/p14-m0).

## Summary

**A schematic made from SIR is fast enough. What is missing is a source line for ports.**

| Quantity | Target | Result | Met |
| --- | --- | --- | --- |
| Layout time, 95th percentile | At most 1 s | 0.46 s over all graphs with Brandes–Köpf. The heaviest group, Ibex cones of 10 levels at assignment level, takes 1.08 s, or 0.97 s when graphs over 500 nodes are left out | Yes |
| Pan and zoom at 500 nodes | At least 30 frames per second | 60 | Yes |
| Nodes with a source line | At least 95 % | 70.6 % at assignment level and 87.1 % at operator level | **No** |

| Choice for M1 | Value | State |
| --- | --- | --- |
| Placement | Brandes–Köpf | Chosen by the maintainer |
| Limit of one view | 500 nodes and 1,200 edges | Chosen by the maintainer |
| Granularity | Assignment level first, operators on request, as in the plan | Recommended |
| Source lines | Positions of ports and instances go into P8's database | Recommended, needs approval with M1 |

## Layout time

Each graph counts with the median of its runs, and as often as the picked signals had this cone. Failed layouts are left out of the percentiles. Times are in milliseconds.

| Inputs | View | Level | Signals or modules | Most nodes | Brandes–Köpf: median | 95 % | Maximum | Network simplex: 95 % | Failed |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex | Module | Assignment | 19 | 274 | 36.1 | 200 | 200 | 5,294 | 0 |
| Ibex | Module | Operator | 19 | 403 | 61.5 | 244 | 244 | 6,158 | 0 |
| Ibex | Cone of 3 levels | Assignment | 200 | 97 | 3.2 | 37.6 | 143 | 108 | 0 |
| Ibex | Cone of 3 levels | Operator | 200 | 131 | 3.2 | 35.5 | 75.5 | 53.8 | 0 |
| Ibex | Cone of 5 levels | Assignment | 200 | 270 | 20.2 | 174 | 428 | 2,678 | 0 |
| Ibex | Cone of 5 levels | Operator | 200 | 334 | 12.6 | 125 | 262 | 571 | 0 |
| Ibex | Cone of 10 levels | Assignment | 200 | 683 | 553 | 1,079 | 2,148 | 47,847 | 37 |
| Ibex | Cone of 10 levels | Operator | 200 | 1,377 | 181 | 762 | 1,528 | 19,098 | 2 |
| 12 circuits | Module | Assignment | 18 | 258 | 4.5 | 288 | 288 | 382 | 0 |
| 12 circuits | Module | Operator | 18 | 1,538 | 7.2 | 1,385 | 1,385 | 7,738 | 0 |
| 12 circuits | Cone of 10 levels | Assignment | 290 | 258 | 0.3 | 7.0 | 284 | 8.6 | 0 |
| 12 circuits | Cone of 10 levels | Operator | 290 | 1,538 | 0.6 | 13.8 | 1,466 | 19.4 | 0 |

The cones of 3 and 5 levels in the circuits are in the record. The slowest there takes 1,434 ms with Brandes–Köpf.

- **Brandes–Köpf never failed.** Of 3,014 signals and modules, 2,990 were laid out within 1 s, and the slowest took 2.1 s.
- **Network simplex is too slow for large graphs.** Its 95th percentile is 5.1 s and its slowest layout took 59 s. It failed on 39 graphs, all of them Ibex cones of 10 levels: 37 exceeded the call stack and 2 ran into the limit of 60 s.
- **Every module of Ibex is laid out within 0.25 s,** at both levels. M1 shows modules, so it stays far below the target. The cones belong to M2.

### Limit of one view

The time follows the number of edges more closely than the number of nodes. The last two columns are about the heaviest group, the 200 Ibex cones of 10 levels at assignment level.

| Limit | Graphs within it, of 2,188 | Over 1 s | Maximum | Heaviest group: within the limit | 95 % |
| --- | ---: | ---: | ---: | ---: | ---: |
| 300 nodes | 1,987 | 0 | 842 ms | 98 | 628 ms |
| 500 nodes | 2,143 | 7 | 1,260 ms | 190 | 966 ms |
| **500 nodes and 1,200 edges** | 2,107 | 0 | 977 ms | 151 | 787 ms |
| None | 2,188 | 23 | 2,148 ms | 200 | 1,079 ms |

**Chosen: 500 nodes and 1,200 edges.** No graph within both took longer than 1 s. A cone beyond the limit is shown with fewer levels.

### On WSL2

On 2026-12-27 every fifth graph was laid out on a second host too: 438 graphs, which stand for 578 signals and modules. This changes no decision, because the targets were judged on macOS. The [raw numbers and the conditions](https://github.com/kurochan001/kirimasim-vscode/blob/04a0e5d71acc832de9a2fa504e6045f1fa803f90/prototype/p14-m0/README.md#result-on-wsl2-2026-12-27) are with the prototype. Times are in milliseconds.

| Inputs | Signals or modules | Most nodes | Brandes–Köpf: median | 95 % | Maximum | Network simplex: 95 % | Failed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex modules, assignment level | 3 | 131 | 63.6 | 148 | 148 | 1,256 | 0 |
| Ibex modules, operator level | 4 | 143 | 70.1 | 151 | 151 | 888 | 0 |
| Ibex cones of 10 levels, assignment level | 38 | 683 | 1,339 | 2,532 | 3,318 | 52,686 | 20 |
| Ibex cones of 10 levels, operator level | 39 | 1,377 | 349 | 1,806 | 2,750 | 15,187 | 3 |
| All graphs | 578 | 1,538 | 3.8 | 891 | 3,318 | 4,978 | 23 |

- **About 1.8 times as long as on the Apple M5 Max.** This is the median over the graphs of at least 5 ms that can be identified on both hosts. The runtimes differ as well: Node.js 25.2.1 on an AMD Ryzen 9 7950X here, Chrome there.
- **The modules that M1 shows stay fast.** Each of the 7 Ibex modules in the sample took at most 0.15 s.
- **Large cones can take longer than 1 s here, even within the chosen limit.** Of the 420 graphs with at most 500 nodes and 1,200 edges, 12 did, and the slowest took 1.7 s. All 12 are cones of 10 levels at assignment level, which belong to M2.
- **Only network simplex failed.** 22 graphs reached the limit of 60 s, and one exceeded the call stack.

## Source lines

| Nodes | Assignment level | Operator level |
| --- | ---: | ---: |
| With a line, of all | 1,482 of 2,098 (70.6 %) | 4,179 of 4,796 (87.1 %) |
| Ports, none with a line | 586 | 586 |
| Without ports | 98.0 % | 99.3 % |
| If ports and instances had a line | 98.8 % | 99.5 % |

**The cause is in the inputs, not in the logic.** Neither SIR nor `kirimasim inspect` says where a port is declared or where an instance stands. The prototype takes the line of an instance from the expressions connected to it, and 5 of the 169 instances have none. The rest are 25 signals that no hardware drives, such as `rst` of the testbench, and one concatenation.

M1 requires that every node opens its source line, so leaving ports out of the count would not be enough. **Recommended:** the proposal of M1 adds the positions of ports, instances and signal declarations to P8's database. This changes the output of `inspect`, so it needs the maintainer's approval.

## Pan and zoom

A scripted movement of 10 s zooms between the whole drawing and three times its size, in a visible window of VS Code.

| Graph | Nodes | Edges | Frames per second | Longest frame |
| --- | ---: | ---: | ---: | ---: |
| `ibex_cs_registers`, operator level | 403 | 848 | 60.0 | 17.7 ms |
| 500 connected nodes of the flattened Ibex, operator level | 500 | 795 | 60.0 | 17.7 ms |
| Generated module, assignment level | 500 | 1,145 | 60.0 | 17.7 ms |

Other work kept the machine busy during this run, with a load between 23 and 27, so these numbers are not flattered by a quiet machine. The drawings have 3,151, 3,433 and 3,435 SVG elements.

The proposal wanted `ibex_cs_registers` cut to 500 nodes, but it has only 403. The piece of the flattened Ibex was added for this reason. SVG is fast enough at this size, so Canvas is not needed.

## Graphs and export

- **Size.** The largest module of Ibex is `ibex_cs_registers` with 274 nodes and 488 edges at assignment level, and 403 and 848 at operator level. The largest circuit is `event_fanout` with 258 and 1,538 nodes.
- **Left out.** 13 of the 25 circuits have no hardware to draw. 12 processes with a loop or a delay stay one node at operator level, 6 in the circuits and 6 in Ibex.
- **Edges.** At assignment level every edge carries the name of a signal. At operator level 2,071 of the 5,056 edges in the 18 modules of Ibex are intermediate values without a name.
- **Export time.** Ibex takes 0.39 s in total: 0.04 s for `--dump-sir`, 0.02 s for `inspect`, 0.22 s to read the SIR in Python, and 0.04 s and 0.06 s to build the two levels. The slowest circuit, `event_fanout`, takes 0.13 s. These are medians of five runs, and the Python times do not predict M1's C++.

## Against Yosys

Yosys 0.70 read the 18 modules of Ibex up to `proc`.

| Quantity | SIR, assignment level | SIR, operator level | Yosys |
| --- | ---: | ---: | ---: |
| Nodes | 1,487 | 2,758 | 6,380 |
| Edges | 3,552 | 5,056 | 11,749 |
| Net names that the waveform has too | 1,181 of 1,186 | 1,016 of 1,019 | 1,247 of 7,326 |
| Nodes of `ibex_cs_registers` | 274 | 403 | 2,824 |

The names support the plan's decision to make the graph from SIR: a click in the schematic finds its signal in the waveform. Most names of Yosys are its own. netlistsvg 1.0.2 drew 16 of the 18 modules. `ibex_cs_registers` took longer than 60 s and `ibex_register_file_ff` ended with an exception.

## How it was measured

Apple M5 Max, 18 cores, 128 GB, macOS 27.3. elkjs 0.12.2 ran unmodified in a Web Worker, which works in a webview of VS Code 1.151.1. The inputs were checked against their recorded SHA-256.

Four things differ from the proposal.

| Difference | Reason and effect |
| --- | --- |
| Fewer than 10 runs for slow graphs: at least 3 once they took 5 s together, or 1 when the first took more than 5 s | 112 graphs with Brandes–Köpf have 3 to 9 runs. With network simplex 159 have 3 to 9 and 136 have one |
| A limit of 60 s per layout | Two layouts with network simplex reached it |
| One warm-up per page with about 60 small graphs, not one per graph | The first run of a graph also counts |
| Chrome 159 without a window instead of VS Code for the layout times | The runs took 74 minutes together and would have covered the screen. Of 183 graphs measured in both, the ones of at least 5 ms have a median ratio of 1.00 with either placement, between 0.81 and 1.11 with Brandes–Köpf. Two graphs with network simplex exceeded the call stack in VS Code only, so it may fail there slightly more often |

Three pages ran at a time. A group of runs was discarded and repeated when the load of the machine exceeded 10. This happened four times, and the kept groups peaked between 4.3 and 9.5.

## Not confirmed

- Interfaces, functions and memories as containers. The inputs have no interface port. M1 covers these.
