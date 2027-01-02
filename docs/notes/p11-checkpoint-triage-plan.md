# P11 plan: checkpoints and branching for regression triage

[日本語](p11-checkpoint-triage-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `6858be47`. Status: proposed, not yet approved. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note.

## Purpose

P11 makes finding the cause of a regression failure faster. kirimasim saves the state of a simulation and restores it later, makes fast in-process snapshots, and starts several branches from one state, each with a different change, so that the branches show which change makes a failure go away. It also records a digest of the state per time slot, so that the first time slot where two runs differ can be found without dumping every signal.

The triage workflows that use these features (grouping failures, rerunning with waveforms, generating and running branches in parallel, bisecting RTL commits) belong to the sister project [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) ([its plan](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/PLAN.md)). P11 provides the simulator's side only.

## Uses

- Skipping long start-up: save after a CPU's boot or a long reset sequence, and start many tests from there. This shortens regressions as well as triage.
- Looking again just before a failure: restore a checkpoint taken shortly before the failure, and rerun only that window with full waveforms.
- Cutting down the cause: from one checkpoint, run branches that differ in a forced or deposited value, a plusarg, or the seed of later randomization, and see which branches still fail.
- Finding the first difference: compare the per-slot digests of a passing and a failing run (or of two RTL versions, or of tier 1 and tier 2) to find the first time slot where their states differ, then look only there.

![Branches restored from a checkpoint at time T, each with one change, and the per-slot digests of a passing and a failing run that differ first at one time slot.](../diagrams/p11-checkpoint-branches.svg)

## Why it is feasible in kirimasim

- All state belongs to the Context; there are no mutable globals, statics or singletons (`CLAUDE.md`, "C++ versions and prohibitions"). Saving the Context therefore saves the simulation, with the exceptions listed under "External state".
- [P9](p9-simulation-control-plan.md) defines where a simulation may pause. Checkpoints are taken only at time-slot boundaries, where no region is in progress and every queue is in a defined state.
- State that the kernel derives from the design and the Context at start-up is not saved; it is made again on restore: the analysis tables, the native module, the bindings of generated store sites and fused regions to a Context (RUNTIME_ABI, services 19 and 20), and observation generations. A restored Context starts with fresh bindings, as a new Context does (added 2026-11-29).

## Two kinds of snapshot

| Kind | How | For | Limits |
| --- | --- | --- | --- |
| In-process snapshot | At a pause, the paused process is copied with `fork()`; copy-on-write makes it fast | Branching within one session | Only the calling thread exists in the child, so the driver's other threads (the control server of P9) are made again in the child; open files and sockets are shared until the child reopens them |
| Checkpoint file | The Context is written to a file, schema `kirimasim.checkpoint/1` | Restoring later, in another process or on another day | Restored only into the same model: kirimasim's version, slang's pin, the native model's identity (`design_sha256`) and P8's fingerprint must all match; anything else is refused |

## External state

| State | Rule |
| --- | --- |
| Files opened by `$fopen` | The path, mode and position are saved. On restore they are reopened and positioned; files open for writing are cut to the length they had when saved. Each branch must run in its own directory; kirimasim-regress does that |
| Standard output | A restored run writes its own standard output from the point of restore |
| Waveforms | A restored run starts a new waveform file at the time of restore, beginning with the values of every dumped signal, so that a viewer sees a complete start |
| Limits | Simulation-time limits go on from the saved time; wall-clock limits start again at restore |
| VPI plugins | The callbacks `cbStartOfSave`, `cbEndOfSave`, `cbStartOfRestart` and `cbEndOfRestart`, and `vpi_put_data` and `vpi_get_data`, let a plugin save and restore its own data. They are defined in the IEEE `vpi_user.h` (checked in the copy that slang ships); kirimasim does not have them yet (M5) |
| DPI-C | C-side memory is invisible to kirimasim. The P5 proposal for DPI-C decides whether a checkpoint is refused while foreign state could exist (for example a non-null `chandle`), or the user declares it safe |

## Resuming a long run after an interruption (#489)

A CPU boot can span several days even in tier 2. Save periodically during
the run and, when possible, once more before stopping. The following
options are proposals. None is available yet.

- `--save-every=6h` uses elapsed wall time. `--save-every-sim=1ms` uses
  simulation time. Choose at most one interval and require a positive
  value. A deadline requests a save at the next completed time slot.
  If several deadlines pass before then, write one checkpoint and advance
  the deadline past that slot. Track the next simulation deadline across
  restores. Start the wall timer again on resume.
- `--save-on-stop` requests a final checkpoint when `--max-wall-time` is
  reached or on SIGTERM. The signal handler only records the request.
  Finish the current slot, save once even if a periodic save is due,
  and report the original stop reason. A hard kill, a power loss or a
  slot that never completes can leave only the earlier checkpoint.
- Write a temporary file under `--save-dir`. Flush and sync its contents,
  rename it to a new generation on the same filesystem and sync the
  directory. Publish `latest` by replacing a small manifest in the same
  way. Only then prune old generations according to `--save-keep` (at
  least one). On failure report the error and retain earlier generations.
  Restore checks the manifest, completeness and model identity before
  modifying external files.
- M2 must resume a native run with open instruction and event logs. Flush
  them before saving and record their positions and lengths without copying
  the logs. Refuse a missing, replaced or shortened log. Truncate only
  the validated logs of this run to their saved lengths on resume.
  Include the restore count, simulation time range and elapsed wall time
  of each segment in `--result`. VPI checkpoint data in M5 is independent.

For M2, compare uninterrupted and resumed runs in both tiers, including
a save near a nonblocking update. Require identical outputs, log bytes
and per-slot digests. Interrupt writes before and after each rename,
exhaust the disk and send SIGTERM at a periodic deadline. Verify that
`latest` always selects a complete generation and failed restores leave
logs intact.

## Branches

A branch starts from a snapshot or a checkpoint and may change only what is listed here, each through a documented interface:

- values written by deposit, `force` and `release` through P9 (they mean what a VPI write means at a time-slot boundary);
- plusargs: after a restore, `$test$plusargs` and `$value$plusargs` read the plusargs given to the restoring run;
- the seed of later randomization: a rule, written in SYSTEM_TASKS 13 when M4 is approved, derives new seeds for every process and object RNG from a new seed at the restore point, in the same way as the RNGs are seeded at time 0.

A branch that changes nothing gives the same output, waveforms (after the restore point) and exit code as the original run.

## Per-slot state digest

`--state-digest=<file>` writes, at time-slot boundaries, the simulation time and a SHA-256 of the logical state of the Context (defined below). How often (every slot, or every N slots) is set by an option listed in CLI.md. Two runs whose digests agree up to a time have the same logical state up to that time; the first slot where they differ is where to look. This uses the SHA-256 that `analysis` already has.

### What the digest covers

Changed on 2026-11-29 by the [review of the way forward from P4](p4-onward-review-2026-11-29.md). Before, the digest was taken over the saved form of a checkpoint without external state; that form cannot serve two of the comparisons listed under "Uses".

- **Logical state only.** The digest is taken over the logical state, written in an order that depends neither on the tier nor on addresses: the values of slots in the order of SIR's slot numbers, the pending NBAs and scheduled events by time, region and order, the container and object heap in the order a checkpoint writes it, and the RNG states. The frames of suspended processes are not in it: the VM and generated code lay them out differently, so with frames the digests of tier 1 and tier 2 would differ from the first suspended process on. Frames are covered by the restore tests of M1 and M2.
- **Signals without storage.** A signal that a fused island keeps without storage of its own ([P8 preparation 4a](p8-preparation.md#p4)) has a stored value on one tier and none on the other. The M4 proposal decides whether such a signal is given its value for the digest, or is left out on every tier with the omission recorded in the digest file, so that two files are compared only when they cover the same signals.
- **A scope for comparing designs.** Two versions of the RTL do not have the same slots, so their digests of the whole state differ from time 0 and say nothing. `--state-digest-scope=<hierarchical path>` (repeatable; the name is a draft for CLI.md) limits the digest to the nets and variables declared under the named instances, taken by hierarchical name and not by slot number. Comparing two designs is meaningful only over a scope whose declarations are the same in both. The digest file records the scope and the number of signals it covers, and a tool refuses to compare files whose scopes differ.
- **Cost.** Hashing the whole state at every time slot costs time in proportion to the size of the design, not to its activity. M4 measures the cost on Ibex with the interval at one slot and at N slots, and decides between the interval alone and a digest that is updated only from the slots that changed.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | Saving and restoring the Context in tier 1: slots, scheduler queues, NBAs, delayed events, processes and VM frames, the container and object heap, strings, RNGs, `$monitor` and `$strobe` state, files and waveform state; the checkpoint file and its identity check; `--save-at=<time>` and `--restore=<file>` | On the fixed 25 circuits, Ibex and a chosen part of the test suite, a run saved at time T and restored gives the same output, waveforms after T and exit code as a run that was not interrupted; a checkpoint of another model is refused |
| M2 | Tier 2: suspended native frames and the state of generated islands at slot boundaries, restored into the same native model | M1's criteria also with `--tier=native` |
| M3 | In-process snapshots and P9 commands: `snapshot`, `branch` (a new process from a snapshot, with its own control socket), `save` and `restore` | A branch that changes nothing agrees with the original; branches run at the same time do not affect each other |
| M4 | Branch changes (deposit, `force`, plusargs, the reseeding rule) and the per-slot state digest | Identical runs give identical digests; for an injected difference, the first differing slot is the slot of the injection; tier 1 and tier 2 give identical digests on the fixed 25 circuits and Ibex; two designs that differ only outside a scope give identical digests of that scope; the cost of the digest is measured and recorded |
| M5 | VPI save and restart callbacks with `vpi_put_data` and `vpi_get_data`, and the DPI-C rule of P5 | A plugin's data survives a save and a restore, in a matrix over callbacks and data sizes |

M1 needs P9's pause points (P9 M1) and P4's frames; M2 needs P4's native frames; M5 needs P5's VPI and DPI-C.

## Preparation in earlier phases

| Phase | Item | Why |
| --- | --- | --- |
| P4 | Suspended VM and native frames (pillar 1) have a described layout with no addresses that cannot be rebased, so that they can be written out and read back. The bindings that services 19 and 20 make for a Context can be made again from the design and the Context alone (the item on rebinding that the [fixed-store note](p4-fixed-variable-w.md) leaves open before P5) | M1 and M2 save processes suspended in either tier, and a restored Context binds anew |
| P5 | The class heap (objects, handles as indices), mailboxes, semaphores and the RNG of each process and object can be written out; the DPI-C proposal states the rule for foreign state at a checkpoint | UVM testbenches are saved with these |
| P6 | Under parallel execution, a snapshot is taken only after every thread has stopped at the time-slot boundary (the same barrier as P9's pause), parked where it holds no lock that the child of `fork()` needs, the allocator's among them; where that cannot be shown, an in-process snapshot is refused and a checkpoint file is used | One consistent state. Only the calling thread exists in the child, so a lock held by another thread would never be released there |
| P7 | The time and size of a checkpoint are measured on the UVM environments of P5 and P7 | The format must hold for large testbenches |

These are added to the items of [Preparing P4–P7 for P8](p8-preparation.md) and of P9, and become part of a phase only through that phase's approved proposal.

## Out of scope

- Restoring into a changed design or another version of kirimasim.
- Running backwards.
- Changing the design during a run.
- A non-standard system task for saving (such as a `$save` of kirimasim's own); saving is started from the command line or through P9, so that the design's source does not depend on it.

## Approvals this plan needs

1. This plan and the P11 row of the README's phase table.
2. The options `--save-at`, `--save-every`, `--save-every-sim`, `--save-keep`, `--save-dir`, `--save-on-stop`, `--restore`, `--state-digest`, `--state-digest-scope` and the digest interval in CLI.md.
3. A new specification of the checkpoint (`docs/spec/CHECKPOINT_SPEC.md` with its Japanese version): what is saved, the file's schema, the identity check, and the rules for external state and branches.
4. The reseeding rule in SYSTEM_TASKS 13 (M4).
5. The VPI save and restart callbacks and `vpi_put_data` and `vpi_get_data` in VPI_SPEC (M5).
6. Each item of "Preparation in earlier phases", through its phase's proposal.
