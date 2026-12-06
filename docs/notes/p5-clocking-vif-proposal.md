# P5.4 proposal: clocking blocks and virtual interfaces

[日本語](p5-clocking-vif-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base: `e329c2dc` (branch `work/p5-dpi-timed`). Status: **approved 2026-12-05**, slice by slice, as the specifications took it in under the maintainer's standing approval of recommended options for P5 (2026-12-03, renewed for Claude Code on 2026-12-04): slices 1 to 3 in `e3c15741` and `cd3a789b`, and `a1135a33` changed when an access through a virtual interface decides its instance. Written by Claude Code; each decision below was taken as recommended unless the maintainer said otherwise.

## Why

Decision 6 of the [plan](p5-plan.md#p5-4) placed clocking blocks, programs and virtual interfaces in P5.4 (work item 6), and the [SVA proposal](p5-sva-proposal.md) left clocking blocks to a proposal of their own. Programs already run as the [program amendment](program-execution-proposal.md) says. Two pieces are left:

- **Clocking blocks** run only as the [input contract](clocking-input-1step-proposal.md) of 2026-10-29 allows: named blocks with integral inputs sampled at `#1step`. Outputs, inouts, other skews, cycle delays and default clocking for `##` are diagnosed.
- **Virtual interfaces** run only as SIR_SPEC 3.2.3 allows: handles in slots and automatic frames, compared and assigned, with access to packed integral variables. Class properties of a virtual interface type, modport-qualified handles, nonblocking assignments through a handle, named events, calls and clocking blocks through a handle are deferred.

UVM drivers and monitors need both. In kirimasim-uvm-tests (`761b6441`) all 14 RTL tests keep their handle in a class property, and on 2026-12-05 each stopped at `virtual interface class property`. Two of their helper designs declare four clocking blocks, with `output #0` drives and `#1step` inputs, reached as `vif.drv_cb.x <= v` and `@(vif.mon_cb)`.

**A bug found while preparing this proposal.** A call of an interface's task or function through a virtual interface (`v.get()`, `v.wait_clocks(2)`) is lowered against the caller's instance: front makes a slot that nothing drives in place of the interface's own signal. On 2026-12-05 `v.get()` returned 0 where the instance that `v` held had 9, and a task waiting on the interface's clock never returned. SIR_SPEC 3.2.3 defers calls through handles, so the call should have been reported as unsupported. The rule broken is 25.9 (a component reached through a virtual interface is the component of the instance it holds); slice 1 makes such calls go to that instance.

## What this proposal covers

Three slices, each with its own matrix and record.

### Slice 1 · Virtual interfaces (25.9)

1. **Where a handle lives.** Everywhere a class handle can: class properties, including a type parameter of a class (`uvm_config_db#(virtual bus_if)`), elements of fixed, dynamic, queue and associative arrays, and arguments and results of subroutines. The value is the handle that slots hold today: the instance's number plus one, and 0 for null.
2. **Modport-qualified handles** (`virtual bus_if.drv v`). The modport is part of the type, so slang checks assignments and directions (25.9, 25.5); the value and the members are those of the instance. A clocking block named in the modport is reached through it. Modport expressions (`.name(expr)`, 25.5.4) stay outside P5.
3. **Members.** Every variable, net or named event of the instance whose type a static hierarchical reference supports, not only packed integral variables: reads, blocking writes of variables, and nonblocking assignments with or without an intra-assignment delay. The instance is the one the handle holds when the target's indices are decided: for a nonblocking assignment when it executes, before its delay (SCHEDULER_SPEC 13).
4. **Calls** of the interface's tasks and functions go to the subroutine of the instance the handle holds when the call starts; the arguments are evaluated once.
5. **Event controls and waits.** An expression through a handle is evaluated again when the handle or the member in any instance of the type changes, as today (9.4.2 allows an extra evaluation). For a named event member, `@(v.ev)` and `->v.ev` use the instance held when the wait starts or the trigger executes.
6. **A null handle** used in any of these is the fatal run-time error of 25.9, as today.

The open rows of UNSPECIFIED_BEHAVIOR for virtual interfaces are settled with it:

- **D4.** The implicit sensitivity of `always_comb` and `always @*` takes, for a read through a virtual interface, the handle and that member in every instance of the type. This is today's behaviour, and Verilator 5.054 agreed on a sample run on 2026-12-05. A read through a class handle adds nothing (9.2.2.2.1), in place of today's unsupported diagnostic. The warning `kirima-comb-dynamic-read` moves to the lint warnings, outside P5.
- **D10.** slang reports a member of a virtual interface in a continuous assignment (`dynamic-non-procedural`). An event control that names a member is a procedural statement and runs as item 5 says; the implicit lists follow D4. No diagnostic of kirimasim's is needed, and `kirima-vif-in-sensitivity` is withdrawn.
- **N8.** slang checks the directions of a modport-qualified handle from its type at elaboration (an assignment to an input of the modport is an error, observed on 2026-12-05). A handle without a modport reaches every member. Nothing is left to check at run time, and `kirima-modport-violation` is withdrawn.

### Slice 2 · Outputs, inouts and skews (14.3, 14.4, 14.13, 14.16)

1. **Directions.** `output` and `inout` clockvars. An inout acts as an input and an output with one name: a read gives the sampled value, and a drive does not change it (14.3, 14.16.1).
2. **Skews.** A constant number in the block's time unit, a time literal, `#0`, or `#1step` for inputs, rounded to the design's precision as delays are. Defaults: `#1step` for inputs and `#0` for outputs (14.3).
   - Input `#1step`: as today, the value at the end of the previous time step.
   - Input `#0`: the value in the Observed region where the clocking event is processed. A later pass of Observed in the same time step does not sample again unless a new clocking event occurs (14.13).
   - Input `#d`, with d ticks above 0: the value at the end (Postponed) of the time step d ticks before the event (14.13). For an event earlier than d ticks, the value after static initialization at time zero.
   - Output `#0`: the Re-NBA region of the event's time step. Output `#d`: the Re-NBA region of the time step d ticks after the event (14.16).
   - A skew written above zero that rounds to zero ticks acts as `#0` (B7).
   - Edge skews (`posedge`, `negedge`, `edge`) stay outside P5.
3. **Synchronous drives** `cb.x <= e`, `cb.x[i] <= e`, `cb.x[m:n] <= e` and `cb.x <= ##n e`. The right side, the selects and n are evaluated when the drive executes (14.16). Let k be the number of the block's clocking events so far. A drive is coincident with its clocking event if the block's event has already occurred in the current time step, the same test as `##0` (14.11). A coincident drive matures at event k + n; any other at event k + max(n, 1), since a drive between events acts at the next one (14.16). This reproduces every example of 14.16 and 14.16.2. A drive that matures updates its target in the Re-NBA region of that event's time step, plus the output skew.
4. **Several drives of one target** that mature in the same Re-NBA region merge their bits in execution order, and the target changes once: only the last value reaches the signal (14.16.2). Drives in different passes of Re-NBA in one time step change it in each pass, as the standard says.
5. **A net target** gets an implicit variable, all z at first, that drives the net with strength (strong0, strong1) through a continuous driver (14.16); drives write that variable. A variable target is written directly.
6. **Illegal forms** (other writes of a clockvar, an intra-assignment delay on a drive, a read of an output) are slang's errors.

### Slice 3 · Cycle delays, default clocking and clocking through handles (14.9, 14.11, 14.12)

1. **`##n` as a statement** uses the default clocking of its scope (14.12). n is evaluated once. `##0` goes on if the block's event has already occurred in the current time step and waits for it otherwise; `##n` with n ≥ 1 waits for n events (14.11). A count with x or z bits, or below zero, ends the run with a run-time error (B7). In a program, the waiter keeps its execution group, as `@(cb)` does today.
2. **Through a handle**: `@(v.cb)`, reads of `v.cb.x`, and drives `v.cb.x <= e` and `v.cb.x <= ##n e`, use the block of the instance the handle holds when the statement executes, also when a modport names the block.
3. **Synchronous events** `@(cb.x)` and `@(posedge cb.x)` follow the sampled value (9.4.2, 14.15), which today's clockvar slot already gives; the matrix checks them.

**Outside P5**, listed in the exit record with their place in P6: edge skews; global clocking (14.14) and `$global_clock`; clocking events other than one signal event without `iff`; clockvars of nonintegral types or of dynamic or automatic storage; modport expressions; and the lint warning `kirima-comb-dynamic-read`.

## Kernel and SIR

- **The descriptor.** `ClockingBlock` keeps its fields. `ClockingInput` gets an optional `skew` (absent means `#1step`, so saved SIR of `main` loads unchanged), and `ClockingBlock` gets an optional list of outputs: the target range and the skew in ticks.
- **One new instruction.** `clocking.drive <block>, <output>, [position,] value, cycles` gives the kernel the value, the selected bits and the count. One kernel function (`Scheduler::driveClocking`) decides maturity, merging and the Re-NBA update, and both tiers call it.
- **Counting and history.** The kernel counts each block's events when it publishes them in Observed. For an input `#d`, it keeps the value at the end of each time step where it changed, back to d ticks, taken from the snapshot it already makes before each time step.
- **No other instruction.** `##n` becomes existing instructions: a loop of `wait.named` on the block's event, and for `##0` a `triggered` test. Members, calls, named events and clocking blocks through a handle branch on the handle over the instances bound to the type, one static access or call per instance, as members do today (`interfaceMember`).

## Tests and the oracle

- **Clocking matrix.** `tools/gen_clocking_matrix.py`: skew (each kind) × direction × target (variable, net, part-select) × when the drive executes (coincident; between events; in the event's time step before the event) × cycle count (0, 1, 2) × the region that changes the clock (Active, NBA, Reactive) × container (module, interface, program, a class through a handle). The generator computes each expected trace from the rules above with a reference model of its own, written apart from the kernel.
- **Virtual interface matrix.** `tools/gen_vif_matrix.py`: where the handle lives (module variable, class property, queue element, argument) × access (read, write, NBA, NBA with delay, call, event control, named event, clocking block) × modport (none, one) × the instances (one; two; the handle changed during a wait).
- **Other simulators**, as information only: Verilator 5.054 runs the matrix designs, and the cells where it agrees are recorded. Icarus 13.0 does not parse clocking blocks (observed on 2026-12-05) and runs only the virtual interface cells.
- **kirimasim-uvm-tests**: the 14 RTL tests and the short sets, at seeds 1 and 73, on both tiers.
- **Mutants** for maturity, merging, skews and the choice of instance; positioned diagnostics for each form outside P5 in `tests/cli/`.

## Measurements

The number of kirimasim-uvm-tests that pass, before and after; and drives and samples per CPU second for a block of eight outputs and eight inputs on both tiers.

## Specifications to amend

SCHEDULER_SPEC part 4 (a section for clocking blocks: sampling, publication, maturity, Re-NBA updates, cycle delays); SIR_SPEC (3.2.3 for virtual interfaces; the descriptor; `clocking.drive`); UNSPECIFIED_BEHAVIOR (B6's P5 row and B7 in force, with the rules of B7 named above; D4, D10 and N8 as above); CHANGELOG and the reference manual.

## Decisions

1. **The slices and their order: 1, 2, 3 (recommended).** Slice 1 lets the UVM RTL tests reach their drivers; slices 2 and 3 run the drivers.
2. **When a drive matures: k + n if coincident, k + max(n, 1) otherwise (recommended).** It matches every example of 14.16 and 14.16.2, and uses the same test of coincidence as `##0`.
3. **Inputs `#d` from a history in the kernel (recommended),** rather than scheduling a sample d ticks before a future event, which cannot be known; the input contract already forbids such a timer.
4. **D4, D10 and N8 as above (recommended).** They keep slang's checks and today's behaviour where the standard allows it, and add no diagnostic of their own.
5. **A skew that rounds to zero acts as `#0`; a count of `##` with unknown bits or below zero is a run-time error (recommended),** recorded in B7.
6. **The forms outside P5 as listed (recommended).**
