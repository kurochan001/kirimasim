# P13 plan: working with the Surfer waveform viewer

[日本語](p13-waveform-viewer-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-30. Base `8f4ced23`. Status: approved by the maintainer on 2026-11-30, with its place in the order and the decisions recorded in "Approvals"; not started. Written at the maintainer's request of 2026-11-30 for a plan of how kirimasim and [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) work with the Surfer waveform viewer. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments that its milestones need are made through their own proposals, after a person approves them.

## Purpose

A waveform is read in a viewer. kirimasim writes VCD and FST (`--wave=<file>.vcd` and `--wave=<file>.fst`, CLI.md 2.2), and the README lists how FST works with viewers, and how fast, as not confirmed. kirimasim has no viewer of its own and plans none.

Surfer is an open-source waveform viewer under the EUPL-1.2. It reads VCD, FST and GHW, runs on Linux, macOS and Windows and in a web browser, and offers two protocols to other tools:

- The Waveform Control Protocol (WCP). The viewer is the host, and a client tells it what to show: load a file, add signals, move the cursor and the view, add markers.
- The CXXRTL debug server protocol (here CDSP). The simulator is the host. The viewer connects to a running simulation, asks it for the design's scopes and items and for their values over intervals of time, and runs and pauses it. Its specification says that any tool that exchanges waveform data may implement it, not only Yosys's CXXRTL.

P13 uses these in the order of what each needs: the files that exist today (M1); WCP from Python, so that a script or kirimasim-regress opens a waveform at the right place (M2); a viewer that follows a run paused through P9 (M3); and a live view through CDSP (M4).

![Three links between kirimasim and Surfer: waveform files, a Python WCP client, and a bridge that is a P9 client and a CDSP server.](../diagrams/p13-surfer-links.svg)

## What exists

- `--wave` writes VCD, and FST through libfst (MIT, at a pinned commit; `THIRD_PARTY_NOTICES.md`), with interface and program scopes, aliases, filters, glitch output and the dump controls (README, "Current status"; [FST execution](fst-execution.md)).
- The result file of P10 M1 names the waveform files (`files.waveforms`) and gives the time and the scope of the first error (`first_error.time`, `first_error.scope`; CLI.md 2.8). These are what a tool needs to open a failure at the right place.
- [P9](p9-simulation-control-plan.md) (proposed) defines pause points, a control protocol on a Unix domain socket with one JSON object per line (`kirimasim.control/1`), events when a run pauses or finishes, reads by name, and the dump controls. Its decision 2 already says that a waveform viewer may connect through the same protocol.
- [P8](p8-design-introspection-plan.md) (proposed) defines the design model and the Python library that P13's Python parts join.

## Decisions

1. kirimasim never needs a viewer. Nothing of Surfer is linked, fetched or built with kirimasim; viewers are reached only through files and sockets. A run without a viewer is the run of today, and P13 costs something only while a viewer is connected, as P9's checks do (P9, "Preparation in earlier phases", P7).
2. One source of values. A viewer sees what `--wave` writes (M1 to M3) or what P9 reads (M4). P13 adds no second dumper and no second way of reading a value, so the viewer, the waveform file and `sim.get()` cannot disagree. Names are those of the waveform file and of P8's model, related by one rule that M2 writes down.
3. The binary speaks no viewer protocol. WCP is spoken by a Python client, `kirimasim.viewer`. CDSP is served by a bridge, a Python program that is a P9 client on one side and a CDSP server on the other. kirimasim's binary keeps one protocol, `kirimasim.control/1`. Both viewer protocols are young: the CDSP specification read for this note is version 0.14.0 and says that incompatible changes may come without notice. Their changes then stay outside the binary. Serving CDSP from the driver itself is the alternative, taken up only if M4 measures that the bridge is too slow.
4. Standard library only. `kirimasim.viewer` and the bridge use Python's standard library (`socket`, `json`, `base64`, `subprocess`), as P9 M5 does. Surfer is a program that the user installs; each note that uses it records its version.
5. X and Z are never shown as 0 or 1 without saying so. CDSP 0.14.0 carries values as 32-bit words of bits and says nothing of X or Z, while kirimasim's values have four states. Until CDSP carries four states, the bridge shows the unknown bits beside each value (the form is decided in the M4 proposal; one draft is a second item `<name>$xz` with a 1 for each bit that is X or Z), and M5 proposes four-state values to the protocol's steward. Waveform files (M1 to M3) are not affected: VCD and FST carry X and Z.
6. Where the protocols are learned. Surfer is under the EUPL-1.2, which the rule on GPL and LGPL code in `CLAUDE.md` does not name. On 2026-11-30 the maintainer allowed Surfer's source to be read, so that WCP and Surfer's use of CDSP are learned from what Surfer does as well as from the published specifications. No code of Surfer is copied, ported or translated into kirimasim: the client and the bridge are written anew, and whether code under the EUPL-1.2 could be combined with kirimasim's licence was not checked. A note that uses an idea from Surfer's source names the file and the Surfer version, as `CLAUDE.md` asks for ideas taken from elsewhere.
7. Local by default. The CDSP specification defines no transport, and no authentication was found in it; for WCP this is not confirmed. The bridge listens on a Unix domain socket made owner-only, as P9's socket is, or on 127.0.0.1, and on no other address by default. A viewer on another machine connects through a tunnel, such as SSH port forwarding.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | Waveform files that viewers read. A check tool under `tools/` reads the VCD and the FST of `--wave` with wellen, the library through which Surfer reads files, by its Python binding pywellen. A note records a check by hand in Surfer | On the fixed 25 circuits and Ibex, pywellen reads the same scopes, names, times, timescale and value changes, X and Z included, from the VCD and the FST of the same run. A generated matrix (`CLAUDE.md`, matrix tests) covers interface and program scopes, aliases, escaped identifiers, arrays and filtered dumps, and compares what pywellen reads with values that the test prints at known times. The note records Surfer's version and the OS, and the time and memory of opening the FST of Ibex/CoreMark, as a measurement series |
| M2 | `kirimasim.viewer`, a WCP client: start Surfer or connect to one, load a waveform file, add signals by name, set the cursor and the view, add markers, reload | `unittest` tests run against a small WCP server written in the test, so that CI needs no Surfer. A session with Surfer is recorded in a note with its version. Works with a waveform file alone, without P9 |
| M3 | Following a paused run. With P9, when a run pauses, the dump is flushed, and the viewer reloads the file and moves the cursor to the pause time; breakpoints show as markers. Surfer notices a changed file and can update by itself (since 0.3.0); M3's proposal chooses between that and a reload through WCP | In the example session of P9, after each `run` that pauses, the viewer shows values up to the pause time, and they equal `sim.get()` for the signals shown, on tier 1 and tier 2 |
| M4 | A live view through CDSP: the bridge. `list_scopes` and `list_items` come from P8's model; `reference_items` becomes P9 watches; `query_interval` is answered from the values that the bridge keeps for the referenced items; `get_simulation_status`, `run_simulation` and `pause_simulation` map to P9's state, `run --until` and `pause`; the events `simulation_paused` and `simulation_finished` come from P9's events | Surfer connected to the bridge shows a running Ibex. For every referenced item, the values that `query_interval` returns equal those that pywellen reads from the FST written by the same run. Run and pause from Surfer work. The cost with the bridge connected and nothing referenced is measured, and a run without the bridge costs nothing more (P7's gates) |
| M5 (separate proposal) | Four states in CDSP: propose to the protocol's steward an encoding of X and Z, and use it in the bridge once it is in the specification and in Surfer | Proposed upstream; the rest depends on the answer |

## Order and dependencies

- Order, chosen by the maintainer on 2026-11-30 as recommended, within the rule of one side milestone at a time (`HANDOFF.md`, section 5): M1 right after P8 M1, before P8 M1b, as it needs nothing beyond main and settles what the README lists as not confirmed; M2 after P8 M3, so that `kirimasim.viewer` joins the Python package that P8 M3 starts and uses its names; M3 after P9 M5; M4 after M3; M5 after M4.
- M3 needs P9 M4 (waveform control) and P9 M5 (the Python library), and a flush of the dump at a pause (below).
- M4 needs P9 M2 and M3, P8 M1 (the model), and value-change events for watched signals (below).
- kirimasim-regress opens failures in Surfer through WCP for its triage (its plan, "Triage"). It writes its own small client, as it opens the waveforms of every simulator it runs, and it needs from kirimasim only what exists: the waveform files and the result file of P10 M1.
- [P14](p14-integrated-debug-plan.md) (proposed 2026-12-01) builds schematics, tracing and value annotation in VS Code on P13's reading through wellen and on `kirimasim.viewer`, and asks M2 to receive Surfer's events `goto_declaration`, `add_drivers` and `add_loads`.

## What P13 asks of other phases

| Phase | Item | Why |
| --- | --- | --- |
| P9 | A waveform command that flushes the dump at a pause, so that a reader sees every change up to the pause time | M3. Whether libfst lets a reader open an FST that is still being written is not confirmed; M3's proposal checks it, and a VCD flushed at the pause is the fallback |
| P9 | Value-change events for watched signals, sent without a request while the run goes on | M4. The bridge answers `query_interval` from them |
| P4 | Watches added at run time fall back safely on fused islands (pillar 2b, already planned for P9) | M4's referenced items are watches |
| P7 | The cost of a connected viewer or bridge is measured on the performance gates; with none connected there is none | A viewer must not slow ordinary runs |

These become part of a phase only through that phase's approved proposal, as for P8 to P12.

## Platforms

kirimasim runs on Linux and macOS; Surfer also runs on Windows. Waveform files (M1) are read anywhere. `kirimasim.viewer` (M2) reaches Surfer by TCP, not by a Unix domain socket, so that it runs where Surfer runs, Windows included. The bridge (M4) runs on the machine of the simulation, and a viewer elsewhere connects through a tunnel (decision 7).

## Out of scope

- A waveform viewer of kirimasim's own.
- Changes to Surfer, except what M5 proposes upstream through the processes of Surfer and of CDSP.
- Analog waveforms, such as those of a SPICE simulator: Surfer and wellen list no SPICE formats among those they read.
- FSDB and other formats of commercial tools, and commands compatible with commercial viewers.
- Embedding Surfer, or its web version, in kirimasim.

## Not confirmed

- Surfer's current version. Surfer 0.6.0 was released on 2026-02-12 (looked up on 2026-11-30 in a mirror of its repository). A 0.7.0 was reported in a package index and was not confirmed.
- The whole of WCP: its commands, its framing and its default port. The paper on Surfer describes WCP without listing its commands. Surfer's release notes name some messages: greetings, required since 0.4.0, `add_scope`, `add_scope_recursive` and `waveforms_loaded` in 0.4.0, and `set_cursor`, added before 0.6.0. M2's proposal reads the rest from Surfer's source and documents at the version chosen.
- How Surfer is told to connect to a CDSP server (an option or a menu), and which commands of CDSP 0.14.0 it uses.
- Whether Surfer opens kirimasim's FST as it should. M1 checks it.
- Whether libfst lets a reader open an FST that is still being written (M3).
- Whether CDSP has or plans authentication.
- The licence text of pywellen. pywellen 0.25.7, the newest on PyPI on 2026-11-30, states `BSD-3-Clause` in its metadata and needs Python 3.9 or later; its wheel for Linux x86-64 holds no licence file. If M1 must reproduce the notice, the text is taken from wellen's repository at the matching version.

## Approvals

The maintainer approved on 2026-11-30 the first three items below, and asked for the rest to follow the recommendations of this note; they are recorded as such.

1. This plan and the P13 row of the README's phase table: approved. Its place in the order: as in "Order and dependencies".
2. pywellen as a dependency of a check tool under `tools/` only, not of kirimasim itself: approved, with pywellen 0.25.7 reviewed. Surfer as a program used for checks by hand: approved as recommended, with Surfer 0.6.0 reviewed. Each milestone's note records the versions it used.
3. Surfer's source may be read (decision 6): approved. No code of it is copied into kirimasim.
4. Where the Python parts sit, as recommended: `python/kirimasim/viewer/` for the WCP client, beside P8's proposed `python/kirimasim/introspect/`, and the bridge as a module of it run with `python -m kirimasim.viewer.cdsp_bridge` (names are drafts, fixed in the proposals of M2 and M4).
5. The two additions to P9 in "What P13 asks of other phases", as recommended: they are written into the P9 plan as planned items of its M4 and M3, and are decided with those milestones' proposals.
6. How the bridge shows X and Z: left to the M4 proposal, and the proposal upstream to M5, as recommended.

## Sources

- Surfer: <https://gitlab.com/surfer-project/surfer>
- F. Skarman, L. Klemmer, D. Große, O. Gustafsson and K. Laeufer, "Surfer — An Extensible Waveform Viewer", CAV 2025, LNCS 15934: <https://link.springer.com/chapter/10.1007/978-3-031-98685-7_19> (WCP with the viewer as host, CDSP with the simulator as host, the server mode)
- CXXRTL debug server protocol, version 0.14.0: <https://cxxrtl.org/protocol.html>
- wellen: <https://github.com/ekiwi/wellen>; pywellen: <https://pypi.org/project/pywellen/>
- Surfer 0.3.0 release notes (surver, reloading a changed file, the first WCP): <https://blog-surfer-project-org-surfer-project-c2eeebf267aad3958c909c58.gitlab.io/v0-3-0>
- Surfer 0.4.0 release record (changes to WCP): <https://zenodo.org/records/17543775>
- A mirror of Surfer's repository as of 0.6.0 (release date, `set_cursor`): <https://codeberg.org/whitequark/surfer>
