# P9 plan: controlling a running simulation from Python

[日本語](p9-simulation-control-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `75df6231`. Status: proposed, not yet approved. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note.

## Purpose

P9 lets a user control a running simulation interactively and from scripts: see where it is, pause and resume it, run it to a time, read and write values, force and release, and stop at breakpoints. [P8](p8-design-introspection-plan.md) answers questions about the elaborated design without running it; P9 works while it runs. P8's M4 (access during simulation) moves here.

Today kirimasim has no interactive debugger. SCHEDULER_SPEC 16.2 says so, and `$stop` ends the run, or with `--stop=ignore` goes on (`--stop=finish|ignore|error`, CLI.md 2.2). VPI already dispatches `cbStartOfSimulation`, `cbEndOfSimulation`, `cbValueChange`, `cbNextSimTime`, `cbAfterDelay`, `cbReadWriteSynch` and `cbReadOnlySynch`, and `vpi_control` accepts `vpiStop` and `vpiFinish`, both of which end the run (`src/kernel/vpi_api.cpp`).

![Clients send commands over an owner-only socket, one JSON object per line; the driver carries them to a queue in the Context, and the kernel takes them only at pause points.](../diagrams/p9-control-protocol.svg)

## Decisions

1. Control goes through a protocol, not an embedded interpreter. kirimasim accepts commands on a socket; a Python library sends them. kirimasim's binary links no Python and no Tcl, and the client's Python version does not matter. This follows P8's choice not to embed an interpreter.
2. The Python library `kirimasim.control` is the user's interface, both in scripts and interactively. No dedicated shell is planned: Python's own interactive mode, IPython and Jupyter already are interactive shells, so the library is made comfortable to use there instead (see "Interactive use"). The same protocol lets other clients connect: a waveform viewer or an editor's debugger.
3. A pause never changes what the simulation computes. The simulation pauses only at points the scheduler already has (below); a run that pauses and resumes without writing gives the same output, waveforms and exit code as a run that does not pause. A write made during a pause has the meaning a VPI write has at that point (VPI_SPEC, SCHEDULER_SPEC 7).
4. Meaning is decided in one place. The kernel decides where it may pause and what a command does there; the driver only carries messages; the Python library only builds and reads them. Names are resolved with P8's model and SIR's name table (P8 preparation 4a), never by a second set of rules.
5. Running Python inside the simulator through VPI, as cocotb does, is a different use (writing testbenches in Python). It stays the goal of P5's remaining VPI ([P8 preparation 5e](p8-preparation.md#5e-cocotb-as-an-acceptance-target-of-the-remaining-vpi)) and does not depend on P9.

## Where a simulation may pause

| Point | When | Notes |
| --- | --- | --- |
| Time-slot boundary | Before the next time slot starts | The default. Every command is allowed |
| PLI callback regions | Where SCHEDULER_SPEC 7 places `cbReadWriteSynch` and `cbReadOnlySynch` | Writes follow the rules of that region (no writes in read-only synchronization) |
| Stop check points | Where the kernel already checks SIGINT (SCHEDULER_SPEC 16.2): before each event, and in tier 1 at each branch | Used for `$stop`, a pause request (Ctrl-C during a `run` from Python), and later for stepping statements |

- Native code (tier 2) is not stopped in the middle of a fused island. A pause request is taken at the next check point that native code reaches; where P4's fallback rules apply, the island continues on the conventional path when an observer or a write needs it.
- With `--stop=pause` (a new value of an existing option, to be added to CLI.md; "No hidden knobs"), `$stop` and `vpi_control(vpiStop)` pause and wait for commands instead of ending. Without a control connection, `pause` is an input error, as nothing could resume the run.

## Commands (draft)

| Group | Commands |
| --- | --- |
| Run | `run` (to the end), `run --for=<time>`, `run --until=<time>`, `step --slot`, `pause`, `finish` |
| State | current time and region, why it paused, number of live processes, the last events (as the limit reports of CLI.md 2.6 already list) |
| Design | P8's model: instances, ports, parameters, types |
| Values | read a net or variable by name, in the formats of P8's value text rules; write it (deposit); `force` and `release` (the existing VPI net writes); value-change events for watched signals, sent without a request while the run goes on (for P13 M4) |
| Breakpoints | at a time, on a value change of a named signal, with an optional value to compare, on `$stop`; list and delete |
| Waveforms | start and stop dumping (the meaning of `$dumpon` and `$dumpoff`); flush the dump at a pause, so that a reader sees every change up to the pause time (for P13 M3) |

A read of a signal that has no storage (P8 preparation 4a) answers "not stored" with the reason; watching such a signal moves its island to the conventional path from the next time slot, as P4's pillar 2 defines for observers added at run time. Commands that the current pause point does not allow are refused with an error value, and the simulation stays paused.

## Protocol (draft)

- Transport: a Unix domain socket named by `--control=<path>`. kirimasim creates it with owner-only permissions and refuses a path it does not own, as the native model cache does for its files. Linux and macOS, the supported systems, both have such sockets.
- Messages: one JSON object per line, each request with an `id`, each answer with the same `id`, and events (paused, finished) sent without a request. The first message gives the protocol's version: `kirimasim.control/1`.
- The protocol runs on the driver's main thread; the kernel takes commands only at pause points, through a queue that belongs to the Context. The kernel's side is an interface the driver implements: no `std::function`, no exceptions across the kernel's boundary, errors as values, and no mutable global state (`CLAUDE.md`).
- kirimasim has a JSON writer (`src/json_string.h`) but no reader. P9 needs a small reader for requests. Writing one is the default; using a library would be a new dependency and needs approval.
- What happens when the client disconnects (finish, or run to the end) is decided in the M2 proposal and written in CLI.md.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | Pause and resume in the kernel: pause points, the command queue, `run`, `step --slot`, `pause`, `finish`, state queries, and `--stop=pause` | On the fixed 25 circuits and Ibex, runs that pause at chosen time-slot boundaries and resume give the same output, waveforms and exit codes as runs without pauses, on tier 1 and tier 2 |
| M2 | The protocol and its transport: `--control=<path>`, messages, versioning, the JSON reader, CONTROL_SPEC | Malformed and out-of-order messages are refused with error values and never crash or change the simulation; permission checks pass; the CLI amendment is approved |
| M3 | Values: reads by name, deposits, `force` and `release`, the "not stored" answer and watching (P8's M4 moves here), and value-change events of watched signals (P13 M4) | Each read and write agrees with the same operation made by a VPI C plugin at the same point; tier 1 and tier 2 agree |
| M4 | Breakpoints and waveform control, with a flush of the dump at a pause (P13 M3) | Time, value-change and `$stop` breakpoints stop at the expected time and region in a matrix over places and containers (`CLAUDE.md`, matrix tests) |
| M5 | The Python library `kirimasim.control`, made for interactive use as well as scripts (see "Interactive use") | Example scripts and example interactive sessions run as `unittest` tests, including a Ctrl-C during a `run`; standard library only (`socket`, `json`) |
| M6 (separate proposal) | Debugging in tier 1: breakpoints on source lines and stepping by statement; an adapter for the Debug Adapter Protocol so that an editor can connect | Planned after M5; the adapter is written in Python with the standard library or needs approval for any dependency |

M1 depends on P4's pause-safe frames (below). M3 needs P8's M1 (the model) and P8 preparation 4a (the name table). M5 needs M2 and P8's M3 (the Python model classes it reuses).

## Example (draft API)

```python
from kirimasim import control as kc

with kc.start(["core.sv", "tb.sv"], args=["--top=tb"]) as sim:
    sim.breakpoint(change="tb.u_core.din", equals=0x1234)
    sim.run()                       # runs until the breakpoint
    print(sim.time, sim.reason)     # e.g. 1250ns, breakpoint 1
    print(sim.get("tb.u_core.pk"))  # value text as in P8, X and Z kept
    sim.force("tb.u_core.s", 1)
    sim.run(duration="100ns")
    sim.release("tb.u_core.s")
    sim.run()                       # to the end
```

## Interactive use

Python's interactive mode is the shell, so the library is designed for it:

- Ctrl-C during a long `run` pauses the simulation and returns control, instead of ending Python: the library catches `KeyboardInterrupt`, sends `pause`, and returns the state once the simulation has paused. The library starts kirimasim in a session of its own, so that the terminal's Ctrl-C reaches Python only; kirimasim's own handling of SIGINT (SCHEDULER_SPEC 16.2: stop, run `final`, end) stays as it is for a signal sent to kirimasim itself.
- Hierarchical names complete with Python's own completion: `sim.tb.u_core.<Tab>` walks P8's model through attributes, and `sim.get("tb.u_core.din")` takes the same names as text. Attribute access is a convenience: a name that is not a Python identifier (an escaped identifier, a generate index such as `gen[1]`) or that clashes with a method of the library is reached through `sim.get()` or `sim["..."]`.
- Values, ports and the state show readably when evaluated, for example `din = 16'h1234 [31:16]`, in P8's value text rules.
- `run` returns when the simulation pauses, with the reason and the time, so that a breakpoint hands control back to the prompt.

```python
>>> sim = kc.start(["core.sv", "tb.sv"], args=["--top=tb"])
>>> sim.run(duration="100ns")
paused at 100ns (run duration reached)
>>> sim.tb.u_core.din
din = 16'h1234 [31:16]
```

A small command shell in the style of other simulators' consoles (`run 100ns`, `get tb.u_core.din`) can be added later as an example on top of the library, if users ask for it; it would add no commands of its own.

## Related plans

[P11](p11-checkpoint-triage-plan.md) takes checkpoints and branches at the pause points defined here, and adds `snapshot`, `branch`, `save` and `restore` to this protocol.

[P13](p13-waveform-viewer-plan.md) (approved 2026-11-30) connects the Surfer waveform viewer: it follows a run paused here (P13 M3) and serves a live view through a bridge that is a client of this protocol (P13 M4). The two additions it asks of this plan, a flush of the dump at a pause and value-change events for watched signals, are written above as planned items of M4 and M3 (2026-11-30, as P13 recommends), and are decided with those milestones' proposals.

## Out of scope

- Commands compatible with any commercial tool's shell.
- Evaluating arbitrary SystemVerilog expressions during a pause (this needs the front end at run time; a later proposal may take it up).
- Running backwards, and saving or restoring the state of a simulation.
- Changing the design during a run.

## Preparation in earlier phases

| Phase | Item | Why |
| --- | --- | --- |
| P4 | A task suspended across VM and native code (pillar 1) can be listed, with its process and position, while the simulation is paused at a time-slot boundary | State queries and breakpoints must see suspended processes in both tiers |
| P4 | Observers added at run time fall back safely (pillar 2b, already planned), and the outcome is recorded per name (P8 preparation 4a) | Watching a fused signal during a pause relies on it |
| P5 | The P5 VPI proposal defines `vpi_control(vpiStop)` as doing what `$stop` does, so that `--stop` decides both | One meaning of stopping for VPI, `$stop` and P9 |
| P6 | Parallel execution stops every thread at a time-slot boundary before a pause is taken (a barrier) | A pause must see one consistent state |
| P7 | With no control connection, pause checks cost no more than the existing SIGINT checks, and P7's performance gates measure it | Control must not slow ordinary runs |

[Preparing P4–P7 for P8](p8-preparation.md) lists P8's items; the ones above are added for P9 and become part of a phase only through that phase's approved proposal.

## Approvals this plan needs

1. This plan, the P9 row of the README's phase table, and moving P8's M4 here.
2. `--stop=pause` and `--control=<path>` in CLI.md, and the change to SCHEDULER_SPEC 16.2 that `$stop` may pause.
3. A new specification, `docs/spec/CONTROL_SPEC.md` with its Japanese version: pause points, commands, the protocol and its versioning.
4. The kernel's control interface in RUNTIME_ABI (it is part of the kernel's boundary).
5. A JSON reader in C++, written for kirimasim or taken from a library (a library is a new dependency).
6. Each item of "Preparation in earlier phases", through its phase's proposal.
7. M6, by its own proposal.
