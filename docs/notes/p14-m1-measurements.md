# P14 M1: schematics of single modules — results

[日本語](p14-m1-measurements.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Complete.** The maintainer accepted M1 on 2026-12-26, with Ubuntu 24.04 in place of WSL2, whose machine had broken down. Measured for the exit criteria in the [proposal](p14-m1-proposal.md#exit-criteria) with `98338a64a` and kirimasim-vscode `70ef4be`, on an Apple M5 with 18 cores and macOS 27.3. The searches for missing edges ran before the last two rebases, which left the code of the graphs as it was.

## Summary

| Criterion | Result | Met |
| --- | --- | --- |
| Every module of the 12 circuits with hardware and of Ibex is drawn | VS Code 1.151.1 drew all 40. The other 13 circuits show that there is nothing to draw | Yes |
| Every node opens its source line | All 2,115 nodes have a position. The line of a port, an instance and an undriven signal contains its name | Yes |
| The same inputs give the same JSON | Two runs each on dev and release are identical for the 25 circuits and Ibex, and one each for CVA6 | Yes |
| Edges are right | See [below](#are-the-edges-right) | Yes |
| Containers | The matrix of the proposal is part of the test `cli/schematic` | Yes |
| Layout at most 1 s at the 95th percentile | 0.19 s with the drawing, and 0.40 s at most. With VS Code 1.90.0 it is 0.21 s and 0.45 s | Yes |
| macOS, WSL2 and VS Code 1.90 | macOS and Ubuntu 24.04 arm64 with 1.151.1 and 1.90.0. All 95 checks of the desktop suite passed in each | Yes, with [Ubuntu instead of WSL2](#on-ubuntu-instead-of-wsl2) |

## Are the edges right?

| Check | Inputs | Result |
| --- | --- | --- |
| Graphs written by hand | 21 tests, several of them generated matrices | All pass |
| The prototype of M0 | 25 circuits and Ibex | Only explained differences: a register that keeps its value has no edge to itself, switched-off code is gone, and names follow the declarations |
| Simulation | 4,500 random modules with the final version, after more than 15,000 with earlier ones. When a change of one input changes an output, the graph must have a path from one to the other | No path is missing. Some edges are too many, as the specification says for loops |
| Simulation of sampled values, `expect` and ports of several signals | 3,060 random modules with 27,814 pairs of an input and an output that it changes. The build before the last corrections missed a path in 139 of 420 | No path is missing |
| Variants of a netlist | 1,150 random netlists of cells, each plain and with module paths, strengths, delays and annotation. No cell has two ports on one net | The graphs are equal, except in 5 netlists that meet the [defect below](#found-on-the-way) |
| All test sources of kirimasim | 27,167 files on release | 24,996 give graphs in which every node has a name and a position. The others are refused, as in a run |
| Address and undefined-behaviour sanitizers in the code of the graphs | The tests, the 25 circuits, Ibex, CVA6 and all test sources | No report. One source took longer than the limit of 60 s, which led to the correction [below](#time-and-size) |

## Time and size

Medians in milliseconds of 10 runs on release, one process at a time, with a load of about 10 on 18 cores.

| Design | `inspect` | With `--schematic` | JSON |
| --- | ---: | ---: | ---: |
| `hierarchy_fanout`, 129 instances | 9 | 12 | 200 kB |
| `event_fanout` | 9 | 12 | 78 kB |
| Ibex, 34 instances | 24 | 38 | 863 kB |
| CVA6, 336 instances | 551 | 685 | 6,144 kB |

- **The time of the graphs grows with the design.** They take about 0.1 s of the 2.7 s for a chain of 48,000 cells on one bus. The first version compared every connection with every cell and needed 32 s for 3,000.
- **CVA6 has 3 modules above the limit** of 500 nodes and 1,200 edges: `issue_read_operands` (473 and 1,914), `csr_regfile` (254 and 2,280) and `hpdcache_ctrl_pe` (183 and 1,325). VS Code asks before it draws them. It drew the other 142 with a 95th percentile of 0.15 s and 0.43 s at most.
- **A write through a virtual interface can reach every instance of the interface in the design,** and the graph shows them all. The draft also counted them as read, so that a generated test with 148 instances gave 366 MB. Without these wrong edges it gives 20 MB. The correction changed 20 of the 24,685 sources, all with virtual interfaces, and added no node or edge.

## On Ubuntu instead of WSL2

Ubuntu 24.04.5 arm64 ran in a container in a virtual machine on the same Mac, with 6 processors and Xvfb, on 2026-12-26. GCC 13.3 built `519e542a7` there.

| Check | Result |
| --- | --- |
| The 36 circuits of both `bench` directories that can be inspected | The graphs equal those of macOS, except for the paths of the files |
| Drawing them with VS Code 1.151.1 and 1.90.0 | 95th percentile 0.37 s and 0.38 s, at most 0.66 s and 0.57 s |
| The [steps by hand](https://github.com/kurochan001/kirimasim-vscode/blob/main/docs/acceptance.md#schematics-of-single-modules-p14-m1) | As described, also with Tab and Enter alone and in the high contrast theme |

## Found on the way

- **An `inout` port can lose its driver without a message.** It takes a net with a delay, a module between the net and a cell with a `specify` block, and a call of `$sdf_annotate`. The net then stays Z. The release 0.7.1 does this. It is not part of P14 and was corrected separately in `0e38c53b6` ([issue 367](https://github.com/kurochan001/kirimasim/issues/367)).
- **Lowering took most of the time of a large netlist, and more than its share as the netlist grew.** This was corrected separately in `3f15a216f`, with the same graphs before and after. A run has the same cost. The table gives medians of the CPU time in seconds of `inspect --schematic`, measured in turn with `98338a64a` and `8c3c62e21` on 2026-12-26 with a load of 8 to 14. The runs with `$sdf_annotate` were single ones.

  | Chain of cells on one bus | Before | After |
  | --- | ---: | ---: |
  | 3,000 | 0.10 | 0.06 |
  | 12,000 | 0.98 | 0.32 |
  | 48,000 | 13.1 | 2.7 |
  | 3,000 with module paths and `$sdf_annotate` | 0.85 | 0.31 |
  | 12,000 with module paths and `$sdf_annotate` | 15.8 | 4.0 |

  The rest still grows faster than the netlist. More than half of it is one comparison of all drivers of a net (`resolvedNet`) or, with `$sdf_annotate`, of all load points (`loadGroups`).

## Open

- WSL2: a VS Code on Windows that is connected to it, and the view on x64. The tests of step 2 pass in CI on Ubuntu 24.04 x64.
- **Large modules are hard to find one's way in**, so the view has a search for nodes, modules, pins and signals. `ibex_id_stage` has 111 ports and 199 nodes. The whole drawing fits a window of 1,300 × 820 only at 13 % of its size, where no name can be read. Grouped ports would help further, and only change the view. A module with 400 ports is above the limit, so VS Code asks first.
