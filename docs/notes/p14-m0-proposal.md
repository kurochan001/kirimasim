# P14 M0: schematics from SIR, measured — proposal

[日本語](p14-m0-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-23. Base `cc321c7e0`. Status: **approved on 2026-12-23**, with the recommended answer to each question; measured, see the [results](p14-m0-measurements.md). It covers milestone M0 of the [P14 plan](p14-integrated-debug-plan.md). Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note, and M0 itself changes none of them.

## Summary

- **Question:** can a schematic made from SIR be laid out and moved smoothly, with a source line behind its nodes?
- **Exporter:** a Python script reads the SIR and the `kirimasim inspect` output that 0.7.1 already writes. kirimasim's C++ stays as it is, and `introspect` does not need `sir` yet.
- **Place:** the prototype lives on a branch of kirimasim-vscode and is not merged. This repository gets this proposal and the result note.
- **Result:** a note with the measurements, which chooses the node limit, the default placement and the granularity for M1.

## What a first look found

Counts by a throwaway script on macOS arm64, with the SIR of kirimasim 0.7.1. A node here is one output of a hardware process. Ports and folded instances are not counted.

| Question | Found | What follows |
| --- | --- | --- |
| Does SIR give source lines? | Every process has one: 914 in Ibex with its testbench, 1,228 in the 25 circuits. So do 9,801 of 9,805 instruction lines in Ibex and 9,471 of 9,534 in the 25 | The target of 95 % looks reachable. M0 counts the nodes of the graph itself |
| How large are the modules? | At assignment level at most 225 nodes in Ibex (`ibex_cs_registers`) and 256 in the 25 (`event_fanout`, `hierarchy_fanout`). `ibex_cs_registers` has 1,599 instructions | A graph of 500 nodes appears only after expansion to operators |
| Do the 25 circuits have schematics? | 12 do. The other 13 have only `initial` blocks, with what these fork, and initial values | The 13 are listed and left out of the layout times |
| Can Yosys read them? | None of the 25 unchanged: 19 stop at `$value$plusargs`, 6 at their syntax. It reads Ibex | The comparison uses Ibex only |

## What M0 builds

1. **Exporter** (Python 3.12, standard library): reads `--dump-sir=1` and `inspect --depth=all --format=json`, and writes one graph in JSON per module instance. Each node has its kind, hierarchical path and source position. Each edge has its signal, bit range and width.
   - **Assignment level:** one node per continuous assignment or per output of a procedural block.
   - **Operator level:** one node per operation, with branches turned into multiplexers where they merge (decision 2 of the plan).
2. **Page in VS Code:** a webview that runs elkjs in a Web Worker and draws SVG with pan and zoom. VS Code loads such a worker only from a `blob:` or `data:` address ([documentation](https://code.visualstudio.com/api/extension-guides/webview#using-web-workers)), so the page fetches elkjs's own file, unmodified, and starts it from a `blob:`.
3. **Comparison:** Yosys 0.70 and netlistsvg 1.0.2 draw the Ibex modules. Only their output is looked at, not their source.

## What is measured

| Quantity | How | Draft target |
| --- | --- | --- |
| Nodes and edges | Per module definition, at both levels | None |
| Export time | `--dump-sir`, `inspect`, reading and building, each on its own. The Python time does not predict the time of M1's C++ | None |
| Layout time | Per module, and per cone of 3, 5 and 10 levels from up to 200 signals of each design, chosen by a fixed seed. Brandes–Köpf and network simplex, 10 runs each after a warm-up. Median, 95th percentile and maximum, with Ibex apart from the 12 circuits | At most 1 s at the 95th percentile |
| Pan and zoom | A scripted 10 s of movement in a visible window, at 500 nodes: `ibex_cs_registers` at operator level cut to 500 nodes, and a generated module | At least 30 frames per second |
| Source lines | Share of nodes that have a file and a line, by kind of node | At least 95 % |
| Against Yosys | Nodes and edges per Ibex module, and the share of net names that also exist in the waveform | None |

The measurements run on one Apple M5 Max with macOS. That machine is fast, so the note also gives the layout times on WSL2, without a window. A result there does not decide the targets.

**If a target is missed,** the note says so, with the causes found and the choices left, such as a lower node limit, Canvas in place of SVG, or the assignment level only. M1 is then proposed on that basis or not at all.

## Versions and files

- **elkjs 0.12.2** (2026-11-25), EPL-2.0 or GPL-3.0-or-later, taken under the EPL-2.0, without dependencies. The npm lock file records its hash. It is installed for the prototype only, not for the published extension.
- **netlistsvg 1.0.2** (MIT) and its dependencies go into a temporary folder, with install scripts off. Yosys is already installed.
- **Inputs:** the 25 circuits of [daily25.json](../measurements/2026-12-12/daily25.json) and the Ibex files of [the Ibex record](../measurements/2026-11-29/ibex-icarus14-vm-native.json), each checked against its recorded SHA-256.
- No build of kirimasim is needed, so M0 does not compete with P15 for the machine or for files.

## Steps

1. The exporter at assignment level, with unit tests on small designs whose graphs are written by hand.
2. The operator level, with the same tests.
3. The page, the layout and its times.
4. Pan and zoom, and the comparison with Yosys.
5. The result note, `p14-m0-measurements.md`, in both languages, with the script and the raw numbers.

## Not confirmed

- Whether elkjs 0.12.2 runs unchanged in the worker of a webview.
- Whether netlistsvg 1.0.2 runs on the installed Node.js 26. If it does not, the comparison uses only the netlist of Yosys.
- How complete the graph is for interfaces, functions and memories. M0 counts what it leaves out, and M1 covers those containers.

## Questions for the maintainer

1. **Place of the prototype.** Recommended: a branch `p14-m0` of kirimasim-vscode, kept for reference and not merged. The alternative is `tools/` here, which would bring Node.js files into this repository.
2. **elkjs 0.12.2 for M0,** on the conditions of the plan's approval. Recommended: yes.
3. **Three changes to the exit criteria of M0,** which follow from the first look: 13 circuits are listed without layout times, the test at 500 nodes uses an expanded and a generated module, and Yosys draws Ibex only. Recommended: yes.
