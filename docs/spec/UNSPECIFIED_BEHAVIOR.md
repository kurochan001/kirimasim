# UNSPECIFIED_BEHAVIOR: what kirimasim does where the standard leaves the result open

[日本語](UNSPECIFIED_BEHAVIOR.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** A reference simulator’s output alone does not decide behavior where
the standard permits choices; the [comparison
FAQ](../FAQ.md#my-design-prints-something-different-from-icarus-verilog-or-verilator-which-is-right)
explains how to assess a difference.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

Priority: P1. Status: **approved (2026-10-19)**. On 2026-10-19, this document was written (approved). The same day, a person chose the approved rules for the four differences of 9: for J3 and A13 as they are, for A2 with a lint warning, and for P4 with the memory's bounds where the arguments give none. The same day, the options of slang's limits for A11 and A12 were set (CLI.md 2.1; approved). The same day, N9 (the top from configs in the sources) was added (CLI.md 2.1; approved). The same day, N10 (variable input ports under `` `unconnected_drive ``) was added (VALUE_SEMANTICS.md 5.3; approved). On 2026-10-20, P6 (descriptors that are not open, and `$fopen` with a type not in Table 21-6) was added (SYSTEM_TASKS.md 6.1; approved). On 2026-10-21, input from such a descriptor was added to P6 (SYSTEM_TASKS.md 6.3; approved). The same day, what Annex N leaves open for `$random` and `$dist_*` was added to K3 (SYSTEM_TASKS.md 12; approved). The same day, the dump tasks called late or under `--wave` were added to D3 (WAVEFORM.md; approved). The same day, how seeds are given to procedures and fork branches, and the generator of `$urandom`, were added to K1, K2 and K3 for P1 (SYSTEM_TASKS.md 13; approved).

This document lists the places where IEEE 1800-2023 does not set an order or a result, leaves it to the implementation, or where following its wording literally would break practical code, and says what kirimasim does at each. The text of the standard is not copied; clause numbers are given. Most rules this document relies on are written in other specifications. This document gives them as references, and writes here only what has no other home: the principles (1), the kinds of diagnostics (4), the status of each item (6), and the lists of 7 and 8.

The item IDs (A1 to R5, with A14 and A15 added) follow a private survey made in October 2026.

**Status of a row.** Every row of the tables has one of these values:

- **in force**: already set by an approved specification. The section is given, and the rule is not repeated here.
- **approved 2026-10-19**: proposed by this document and approved by a person on 2026-10-19. A row approved later carries its own date. Only approved rows are implemented.
- **later (P3)**, **later (P4)**, **later (P5)** and **later (P6)** record the originally planned phase.
- **Implemented in 0.3.0** records release evidence. **Planned** marks remaining work.

## 1. Principles

Every item follows these eight principles.

1. What the standard sets is implemented as the standard says. The 4-state default, the rules of x and the way the regions proceed are not changed for speed.
2. Where the standard does not set an order, one deterministic default order is chosen, written down, and fixed by tests. For the same version, input, options and seed, the result is the same whatever the tier, the OS and the run (NFR-2).
3. Where following the wording literally would break practical code (switching processes in the middle of a statement), kirimasim takes a choice the standard allows that matches common practice, and writes why.
4. There is a race exploration mode that perturbs the order, to find code that relies on the default order. Passing with the default order does not prove that there is no race.
5. There is no compatibility mode that copies another simulator's results, for now; a run has one meaning. The exceptions are `--state=2` (an approximation in 2 states; P3) and `--init-values` (E9). Neither is the default.
6. Speed-ups (tier 2, the 2-state version, static ordering, parallelism) do not change observable results. What could change them is a separate mode, watched by `--tier-check` and differential tests.
7. A run where time does not advance, and a run that uses too much of a resource, always stop at a limit and say where. Nothing loops silently.
8. Code that looks as if it relies on unspecified behaviour is reported in two steps: checks at elaboration (lint) and detection at run time.

## 2. Order at time 0

The steps at time 0 are written in SCHEDULER_SPEC.md 6.1 (approved 2026-10-19). Items B8, B9, B10, D2 and J3 rest on them. Static initializers (step 1) keep declaration order within a scope (9).

## 3. Default order within a region

- The order in which events are taken from a region, and the cooperative running of processes: SCHEDULER_SPEC.md 4.3 (in force). The order in which a change wakes the processes waiting on it: SCHEDULER_SPEC.md 4.3 (approved 2026-10-19).
- The order of NBA updates, and where an NBA with a delay goes when its time comes: SCHEDULER_SPEC.md 13 (the first in force, the second approved 2026-10-19).
- The order of evaluation within a static island is shared by tiers 1 and 2 in 0.3.0. [Static islands](CODEGEN_SPEC.md#static-islands)

Items B1, B2, C1, C2 and A8 rest on these.

## 4. Kinds of diagnostics

| Kind | When | By default | Examples | Status |
| --- | --- | --- | --- | --- |
| Lint warning | Elaboration | Printed, and the run goes on. Each can be turned off or made an error with `-W` | A path with no timing control, `casex` | approved 2026-10-19 |
| Elaboration error | Elaboration | Exit code 2 | Several drivers on a `uwire` (slang's) | in force (CLI.md 5) |
| Run-time warning | Run | Printed, and the run goes on. Printed once per place, with a count at the end | An x in a condition, an out-of-range index | approved 2026-10-19 |
| Run-time error | Run | One line, then the run ends with `final` (reason error, code 2) | A write in the Postponed region, a time past the largest time | in force (SCHEDULER_SPEC.md 16.2) |
| Run-time error with a result the standard gives | Run | One line, reported as `$error`; the call returns that result and the run goes on | `try_get()` of a semaphore with a negative key count returns 0; `randomize()` whose constraints meet an evaluation error returns 0 | approved 2026-12-14 (SCHEDULER_SPEC.md 16.2, #209; `randomize()` 2026-12-15, #211, #212) |
| Run-time fatal | Run | `final` runs, and the run ends with the exit code of its reason | The limits on runs where time does not advance, and on resources | in force for zero_time_limit (SCHEDULER_SPEC.md 16.2); approved 2026-10-19 for resource_limit and wall_time_limit |

- **Names:** each diagnostic of this document has a name of the form `kirima-<words>`, in lower case with hyphens (for example `kirima-zero-time-loop`), so that `-W` takes it as it takes slang's warning names and it cannot be confused with slang's. How the names are given, and the switches `-W<name>`, `-Wno-<name>` and `-Werror=<name>`, are in CLI.md 6 (approved 2026-10-19). The names are fixed in M7. Run-time errors and limits cannot be turned off; a limit can only be raised.
- **Content:** the file and line, the hierarchical names of the process and the block, and at run time the chain of SystemVerilog calls. `--diag-format=json` (CLI.md 2.3, M7) gives the same.
- Where slang gives a diagnostic of the same content (B4, E8 and others), kirimasim uses slang's and does not give a second one. Which of these slang has is checked in M7 against the diagnostics of the pinned slang (not confirmed).

## 5. Race exploration mode

What the mode perturbs and what it keeps are written in SCHEDULER_SPEC.md 4.3 and 11 (approved 2026-10-19; the mode itself is P3). The order of NBAs of different processes is perturbed only with `--race-nba` (P3). A static check reports, as the lint warning `kirima-race-blocking`, a variable that one process writes by blocking assignment and another reads on the same edge (B3, B6; approved 2026-10-19).

## 6. The items

Columns: ID; what kirimasim does; the diagnostics and options it gives; the clauses of the standard to check; the phase; the status. A row with "in force" names the section that holds the rule. An item whose parts differ in status has one row per part.

### 6.1 A: runs where time does not advance

Found at elaboration where possible, stopped at a limit at run time, and reported with where it happened.

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| A1 | `#0` resumes in Inactive (Re-Inactive in a program). Moves into the Active or Reactive region in one time slot are counted, and the run stops at the limit | Reason zero_time_limit, code 5. `--max-zero-delay` | 4.4.2.3, 9.4.1 | P1 | in force (SCHEDULER_SPEC.md 8, 16.2; CLI.md 2.6) |
| A1 | The report of a limit gains the last process and the latest events | CLI.md 2.6 | — | P1 | approved 2026-10-19 |
| A1 | Lint for a loop whose only timing control is `#0` | `kirima-zero-delay-loop` | 4.4.2.3 | P1 | approved 2026-10-19 |
| A2 | An `always` with no timing control on any path that does not reach `$finish`, `$fatal` or a disable gets a lint warning, and runs as the next row says; one where only some paths have none gets a lint warning too | `kirima-always-no-wait`, `kirima-always-no-wait-path` | 9.2.2.1 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 6.2) |
| A2 | At run time it stops at the limit of A14 | `--max-steps` | 9.2.2.1 | P1 | in force (SCHEDULER_SPEC.md 6.2, 16.2) |
| A3 | `always @*` with an empty sensitivity never starts | — | 9.4.2.2 | P1 | in force (SCHEDULER_SPEC.md 6.2, 9.2) |
| A3 | Warn, suggesting `always_comb` | `kirima-empty-sensitivity` | 9.4.2.2 | P1 | approved 2026-10-19 |
| A4 | A `wait` that is always true or always false behaves as the standard says. A `wait` that goes on at once is not a wait for the limit of A14 | `--max-steps` | 9.4.3 | P1 | in force (SCHEDULER_SPEC.md 9.3, 16.2) |
| A4 | Warn about a `wait` in a loop that is always true after constant folding; `wait(0)` only as a note | `kirima-const-wait` | 9.4.3 | P1 | approved 2026-10-19 |
| A5 | A limit on the number of live processes made at run time | Reason resource_limit, code 6. `--max-procs` | 9.3.2 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 16.2; CLI.md 2.7) |
| A6 | A strongly connected component of a static island is iterated until it settles, up to a limit, on tier 1's island execution and on tier 2 alike; the first version leaves such components out of islands | Reason zero_time_limit, code 5. `--max-scc-iter` | 4.5, 4.7 | P3 | in force (SCHEDULER_SPEC.md 16.2; CLI.md 2.6); tiers and first version approved 2026-11-14 (CODEGEN_SPEC.md "Static islands") |
| A6 | The report names the signals that changed in the last two iterations | `kirima-comb-not-converged` | 4.5, 4.7 | P3 | Implemented and tested in 0.3.0 |
| A6 | Lint for a loop that is a real loop bit by bit | `kirima-comb-loop` | 4.5, 4.7 | P3 | Planned |
| A7 | The dependency graph is built on bit ranges, so that a loop between different bits of a vector is cut. An index known only at run time is evaluated by iteration; until that is implemented, a process with such an index in a range it writes or reads as sensitivity stays out of islands | `kirima-comb-loop-unsplit` (also in `--report-state-opt`) | 9.4.2, 11.5.3 | P3 | later (P3); first version approved 2026-11-14 (CODEGEN_SPEC.md "Static islands") |
| A8 | Inside an island, each process is evaluated once in level order, and tier 1 uses the same order | — | 4.7 | P3 | approved 2026-10-19 and 2026-11-14 (CODEGEN_SPEC.md "Static islands") |
| A8 | `ff` and `ff-plain` members woken by the same trigger are evaluated in the order they started to wait, as without islands | — | 4.7 | P3 | approved 2026-11-14 (SCHEDULER_SPEC.md 4.3) |
| A9 | The count of A1 includes moving from the NBA region back to Active | `--max-zero-delay` | 4.5 | P1 | in force (CLI.md 2.6) |
| A9 | Lint for an `always` that waits on a variable it writes itself (`always @(x) x <= ~x;`) | `kirima-self-trigger` | 4.5 | P1 | approved 2026-10-19 |
| A10 | Loop variables are in the sensitivity as the standard says. There is no option to leave them out | — | 9.4.2.2 | P1 | in force (SCHEDULER_SPEC.md 9.2) |
| A10 | Warn about a module variable used as the loop variable of two or more `always @*` | `kirima-shared-loop-var` | 9.4.2.2 | P1 | approved 2026-10-19 |
| A11 | Endless recursion of a constant function is left to slang, and slang's limits on constant evaluation are passed through | slang's `--max-constexpr-depth`, `--max-constexpr-steps` | 13.4.3 | P1 | approved 2026-10-19 (CLI.md 2.1) |
| A12 | Endless recursion of instances, and generate blocks that do not end, are left to slang, and slang's limits are passed through (as A11) | slang's `--max-hierarchy-depth`, `--max-generate-steps` | 27 | P1 | approved 2026-10-19 (CLI.md 2.1) |
| A13 | Nothing is written in the Postponed region; a forbidden write is a run-time error | Run-time error `kirima-readonly-write` | 4.4.2.9 | P1 | in force (SCHEDULER_SPEC.md 2.2, 16.2) |
| A13 | A function called from the arguments of `$monitor` or `$strobe` may write its own variables (its arguments, its automatic and static variables); any other write is a run-time error | — | 4.4.2.9, 21.2.2, 21.2.3 | P1 | in force (SCHEDULER_SPEC.md 2.2) |
| A13 | `vpi_put_value` in a read-only callback fails, and `vpi_chk_error` gives the reason; the run continues | — | 38 | P5 | in force (VPI_SPEC.md, "Time callbacks in every region"; 2026-12-05) |
| A13 | Lint for a function with side effects in the arguments of `$monitor` or `$strobe` | `kirima-monitor-side-effect` | 21.2.3 | P1 | approved 2026-10-19 |
| A14 | The instructions one process runs without waiting are counted (tier 1), and the run stops at the limit | Reason zero_time_limit, code 5. `--max-steps` | 9.4 | P1 | in force (SCHEDULER_SPEC.md 16.2; CLI.md 2.6) |
| A15 | The depth of nested calls has a limit, so that the run stops before the C++ stack overflows | Reason resource_limit, code 6. `--max-call-depth` | 13.4.2 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 16.2; CLI.md 2.7; RUNTIME_ABI.md 5) |

### 6.2 B: races and the order of execution

The order is set by sections 2 and 3. Code that relies on it is reported by lint and by race exploration. Results may differ from other simulators within what the standard allows; there is no mode to make them agree.

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| B1 | Each region is first in, first out | — | 4.7 | P1 | in force (SCHEDULER_SPEC.md 4.3) |
| B1 | A change wakes the processes waiting on it in the order they started to wait | — | 4.7 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 4.3) |
| B1 | Race exploration perturbs these orders | `--race-check`, `--race-seed` | 4.7 | P3 | Implemented in 0.3.0 (SCHEDULER_SPEC.md 11) |
| B2 | Cooperative running: a process is not switched until it waits or ends. A continuous assignment a write wakes is put in Active, not run inside the writing process | — | 4.7 | P1 | in force (SCHEDULER_SPEC.md 4.3, 9.5) |
| B3 | A blocking assignment and a clock edge run in the default order | — | 4.7, 10.4.1 | P1 | in force (SCHEDULER_SPEC.md 4.3) |
| B3 | Lint for a variable written by blocking assignment in one process and read in another on the same edge | `kirima-race-blocking` | 4.7, 10.4.1 | P1 | approved 2026-10-19 |
| B4 | A variable that `always_comb`, `always_latch` or `always_ff` writes must not be written by another process (bit ranges); slang's diagnostic is used | slang's error | 9.2.2.2, 9.2.2.4 | P1 | in force (SCHEDULER_SPEC.md 6.4) |
| B4 | Warn when two ordinary `always` write the same bits | `kirima-multi-write` | 9.2.2.1 | P1 | approved 2026-10-19 |
| B5 | Blocking and nonblocking assignments to the same bits of one variable run as written, with a warning | `kirima-blk-nblk-mix` | 10.4 | P1 | approved 2026-10-19 |
| B6 | A test bench and a design driving at the same time run in the default order; `kirima-race-blocking` covers module `initial`s too | `kirima-race-blocking` | 14, 24 | P1 | approved 2026-10-19 |
| B6 | `program` and clocking blocks as the standard says | — | 14, 24 | P5 | approved 2026-12-05 ([P5.4 proposal](../notes/p5-clocking-vif-proposal.md); SCHEDULER_SPEC.md, "Approved clocking blocks") |
| B7 | The regions of clocking block skews: inputs `#1step` at the end of the previous time step, `#0` in Observed, `#d` at the end of the time step d ticks before the event; outputs in the Re-NBA region of the event's time step plus the skew. A skew written above zero that rounds to zero ticks acts as `#0`, and a `##` count with x or z bits or below zero ends the run with a design run-time error | — | 14.4, 14.11, 14.13, 14.16 | P5 | approved 2026-12-05 (SCHEDULER_SPEC.md, "Approved clocking blocks") |
| B8 | Initial values in declarations make no events and no edges | — | 6.8 | P1 | in force (SCHEDULER_SPEC.md 6.1) |
| B9 | `always_comb` and `always_latch` start last at time 0 | — | 9.2.2.2.2 | P1 | in force (SCHEDULER_SPEC.md 6.1) |
| B10 | Initial values of nets: bits with no driver are z (or the value of the net type), bits with a driver are x until it first writes | — | 6.6, 10.3 | P1 | in force (VALUE_SEMANTICS.md 5.3, 5.4) |
| B11 | After `$finish`, no further event of the same time runs; `final` runs | — | 20.2 | P1 | in force (SCHEDULER_SPEC.md 6.2, 16.2) |
| B11 | Race exploration reports results that depend on the order | `--race-check` | 20.2 | P3 | Implemented in 0.3.0 |
| B12 | Reading in `always_comb` before writing sees the previous value, as the standard says | — | 9.2.2.2.1 | P1 | in force (SCHEDULER_SPEC.md 6.3) |
| B12 | Warn about it | `kirima-comb-read-before-write` | 9.2.2.2.1 | P1 | approved 2026-10-19 |

The cooperative running of B2 is also what tier 2 and future parallelism rest on: no switch happens inside a statement, so generated code can optimize a process as an ordinary C++ function.

### 6.3 C: details of NBAs

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| C1 | The NBA region is one first-in, first-out queue: updates take effect in the order issued, within a process and across processes | — | 4.6, 10.4.2 | P1 | in force (SCHEDULER_SPEC.md 4.1, 4.3, 13) |
| C2 | An NBA with a delay, when its time comes, goes ahead of the NBAs issued in that time slot, in the order (time it falls due, issue number) | — | 4.5 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 13) |
| C3 | The right side is evaluated when the statement runs. The target of an NBA is decided then too; the target of a blocking assignment with an intra-assignment delay when it resumes | — | 9.4.5, 10.4 | P1 | in force (SCHEDULER_SPEC.md 5, 8) |
| C4 | Intra-assignment delays of NBAs are not cancelled. Delays of continuous assignments and gates are inertial | — | 10.3.3, 10.4.2 | P1 | in force (SCHEDULER_SPEC.md 12, 13) |
| C5 | Inertial delays remove pulses shorter than the delay; rise, fall and turn-off delays as the standard says. Module path outputs take the pulse controls of 30.7 (O15, from P6 M2) | — | 10.3.3, 28.16 | P1 | in force (SCHEDULER_SPEC.md 12) |
| C5 | `min:typ:max` takes typ by default; an option chooses; another reports removed pulses as notes | `--mintypmax`, `--report-pulses` | 30.7 | P1 | approved 2026-10-19 (CLI.md 2.2) |
| C6 | `#0` resumes in Inactive; `a <= #0 b` is an NBA of the same time; `a = #0 b` evaluates the right side, resumes in Inactive, then writes | — | 4.4.2.3, 9.4.1, 9.4.5 | P1 | in force (SCHEDULER_SPEC.md 5, 8) |
| C6 | A table of the orders of the forms of `#0`, fixed by tests | — | 4.4.2.3 | P1 | approved 2026-10-19 (8: region_order) |
| C7 | An NBA in a combinational block stays an NBA | — | 9.2.2.2 | P1 | in force (as written; no rule changes it) |
| C7 | Warn about it | `kirima-comb-nba` | 9.2.2.2 | P1 | approved 2026-10-19 |
| C8 | An NBA in `final` takes no effect, as no region runs after `final` | — | 9.2.3 | P1 | in force (SCHEDULER_SPEC.md 6.2) |
| C8 | Warn about it | `kirima-final-nba` | 9.2.3 | P1 | approved 2026-10-19 |

### 6.4 D: event controls and sensitivity

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| D1 | Edges follow the table of the standard, decided by one function | — | 9.4.2 | P1 | in force (VALUE_SEMANTICS.md 4.3) |
| D2 | In 4 states, a change from the initial x to 0 or 1 is an edge, and processes that start with an edge or event wait are waiting before anything runs at time 0, so they see it | — | 9.4.2 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 6.1) |
| D2 | With `--state=2` there is no x, so these edges do not happen; written as a difference | — | 6.11 | P3 | Implemented in 0.3.0 |
| D3 | A change in the middle of a time is seen only by the processes waiting then; island optimization keeps it | — | 9.4.2, 4.7 | P1 | in force (SCHEDULER_SPEC.md 9.1) |
| D3 | Waveforms record the value at the end of each time slot; an option records every change | `--wave-glitches` | 4.7 | P1 | approved 2026-10-19 (CLI.md 2.2, WAVEFORM.md 4) |
| D3 | A `$dumpvars` at a later time than the first, and a `$dumpfile` after dumping started, are ignored with a run-time warning; with `--wave`, the design's `$dumpfile` and `$dumpvars` are ignored with a run-time warning | `kirima-dumpvars-late`, `kirima-dumpfile-late`, `kirima-dump-command-line` | 21.7.1 | P1 | approved 2026-10-21 (WAVEFORM.md 4, 5) |
| D4 | The sensitivity of `always_comb` follows called functions, package variables and hierarchical references | — | 9.2.2.2.1 | P1 | in force (SCHEDULER_SPEC.md 6.3) |
| D4 | A read through a virtual interface adds the handle; a read of a member through it that would be part of the implicit sensitivity of `always_comb`, `always_latch` or `always @*` is an error (25.9; amended 2026-12-15, #186, in place of adding that member in every instance of the type); a read through a class handle adds nothing (9.2.2.2.1). The warning comes with the other lint warnings, after P5 | `kirima-comb-dynamic-read` | 9.2.2.2.1, 25.9 | P5 | approved 2026-12-05, amended 2026-12-15 (SCHEDULER_SPEC.md 6.3) |
| D5 | Longest static prefixes: `a[i]` with a variable `i` subscribes to all of `a` and to `i`; a constant index to its bit range | — | 11.5.3 | P1 | in force (SCHEDULER_SPEC.md 6.3, 9.5) |
| D6 | The differences of `always @*` and `always_comb` | — | 9.2.2.2.2 | P1 | in force (SCHEDULER_SPEC.md 6.2, 6.3, 9.2) |
| D6 | With `--state=2`, `always @*` also runs once at time 0, unless its sensitivity is empty (A3); written as a difference | — | 9.2.2.2.2 | P15 | approved 2026-12-23 (SCHEDULER_SPEC.md 6.1) |
| D7 | `iff` is evaluated when the edge is found; compound expressions use monitor records | — | 9.4.2.1, 9.4.2.3 | P1 | in force (SCHEDULER_SPEC.md 9.1, 9.5) |
| D8 | `triggered` stays true to the end of the time slot | — | 15.5.1, 15.5.3 | P1 | in force (SCHEDULER_SPEC.md 9.4) |
| D8 | A run-time warning when `@e` starts to wait on an event already triggered in the same time slot (suggesting `wait (e.triggered)`); not given when the process woken by that trigger waits again | `kirima-event-missed` | 15.5.1 | P1 | approved 2026-10-19 |
| D9 | `->>` triggers in the NBA region | — | 15.5.2 | P1 | in force (SCHEDULER_SPEC.md 9.4) |
| D9 | `wait_order` with several events at one time follows the order they were triggered | — | 15.5.4 | P16 | approved 2026-12-19 (SCHEDULER_SPEC.md 9.4) |
| D9 | An event that a `wait_order` names twice, or two of its entries that refer to one event: one trigger moves the position once, and a trigger of an event already passed is ignored | — | 15.5.4 | P16 | approved 2026-12-19 (SCHEDULER_SPEC.md 9.4) |
| D9 | `@` and `wait_order` on a null event are a run-time error of the design | — | 15.5.5.2 | P16 | approved 2026-12-19 (SCHEDULER_SPEC.md 9.4) |
| D10 | A member of a virtual interface in a continuous assignment is slang's error; an event control that names one is a procedural statement and runs; implicit lists follow D4. kirimasim adds no diagnostic | — | 25.9 | P5 | approved 2026-12-05 ([P5.4 proposal](../notes/p5-clocking-vif-proposal.md)) |

`kirima-event-missed` is given for the typical race where `-> e` and `@e` happen at the same time and the default order put `-> e` first. Whether correct code ever gets it is to be checked on real designs (not confirmed).

### 6.5 E: 4 states and x

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| E1 | An unknown condition of `if` or `case` is not true | — | 12.4, 12.5 | P1 | in force (VALUE_SEMANTICS.md 4.1, 4.2) |
| E1 | An option reports conditions and case expressions that had x or z, once per place, with a count at the end | `--cond-x` | 12.4, 12.5 | P1 | approved 2026-10-19 (CLI.md 2.2; SIR_SPEC.md 5.2 `cond.x`) |
| E2 | The conditional operator merges both sides on an unknown condition | — | 11.4.11 | P1 | in force (VALUE_SEMANTICS.md 3.9) |
| E2 | `--cond-x` covers its condition too | `--cond-x` | 11.4.11 | P1 | approved 2026-10-19 (VALUE_SEMANTICS.md 3.9) |
| E3 | The x rules of each operator are set by `valsem` and tested in full | — | 11.4 | P1 | in force (VALUE_SEMANTICS.md 3) |
| E4 | Sources of x as the standard says; an out-of-range read of a 2-state type is 0 | — | 7.4.6, 11.4.3 | P1 | in force (VALUE_SEMANTICS.md 1.2, 3.11) |
| E5 | `--state=2` is an approximation and not a reference for expected values; `--tier-check` compares runs of the same `--state` | `--state`, `--tier-check` | 6.11 | P3 | Implemented in 0.3.0 |
| E6 | `casex` as the standard says | — | 12.5.1 | P1 | in force (VALUE_SEMANTICS.md 4.2) |
| E6 | Warn, suggesting `casez` or `case ... inside` | `kirima-casex` | 12.5.1 | P1 | approved 2026-10-19 |
| E7 | Strengths and resolution, with `trireg` since P6 M5 (O16) | — | 6.6, 28 | P1 | in force (VALUE_SEMANTICS.md 5); `trireg` approved 2026-12-06 ([M5 proposal](../notes/p6-charge-storage-proposal.md) sections 2 to 4) and implemented in P6 M5 step 1 ([record](../notes/p6-charge-storage-execution.md)) |
| E8 | Several drivers on a `uwire` are an error (slang's) | — | 6.6.2 | P1 | in force (VALUE_SEMANTICS.md 5.5) |
| E9 | Initial values as the standard says by default; an option sets the initial value of 4-state variables and memories that have none, and a run with a non-default value says so at its start | `--init-values` | 6.8 | P1 | approved 2026-10-19 (CLI.md 2.2, 4; VALUE_SEMANTICS.md 1.4) |

Used together, `--cond-x=warn` and `--init-values=one` make a reset that x optimism hides easier to find. Neither is the default, so a default run does not change in result or speed.

### 6.6 F: widths and signs of expressions

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| F1 | Context-determined widths follow slang's typing | slang's warnings | 11.6, 11.8 | P1 | in force (VALUE_SEMANTICS.md 2) |
| F1 | Tier 2 computes widths over 64 bits exactly | — | 11.6 | P3 | later (P3) |
| F2 | Mixed signedness follows slang's typing | slang's warnings | 11.7, 11.8.1 | P1 | in force (VALUE_SEMANTICS.md 2) |
| F3 | Shift amounts as the standard says; generated code handles amounts at or over the width with a test | — | 11.4.10 | P1 | in force (VALUE_SEMANTICS.md 3.8); generated word-sized operations implemented in 0.3.0 |
| F4 | Division and modulus by 0 give x; generated code tests the division of INT64_MIN by -1 too | — | 11.4.3 | P1 | in force (VALUE_SEMANTICS.md 3.2); generated word-sized operations implemented in 0.3.0 |
| F5 | The special cases of the power operator | — | 11.4.3 | P1 | in force (VALUE_SEMANTICS.md 3.2) |
| F6 | Real to integer rounds to the nearest, half away from zero | — | 6.12, 6.24.1 | P1 | in force (VALUE_SEMANTICS.md 1.5) |
| F7 | Out-of-range reads are x (0 for 2-state types) and writes do nothing; a part partly out of range writes its bits in range | — | 7.4.6, 11.5.1 | P1 | in force (VALUE_SEMANTICS.md 3.11) |
| F7 | Warn about a constant index out of range; an option reports run-time indices out of range, once per place | `kirima-const-out-of-range`, `--bounds-check` | 11.5.1 | P1 | approved 2026-10-19 (CLI.md 2.2; VALUE_SEMANTICS.md 3.11) |
| F8 | `+:`, `-:` and ascending ranges follow slang | slang's warnings | 11.5.1 | P1 | in force (VALUE_SEMANTICS.md 3.11) |
| F9 | A replication count of 0 follows slang | slang's diagnostics | 11.4.12.1 | P1 | in force (VALUE_SEMANTICS.md 7.2) |

### 6.7 G: short-circuiting and side effects

The presence, number and order of evaluations of expressions with side effects are not changed by optimization. Where the standard does not set the order, it is left to right.

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| G1 | The right side is not evaluated when the left decides the result | — | 11.3.5, 11.4.7 | P1 | in force (VALUE_SEMANTICS.md 3.1; SIR_SPEC.md 5.2) |
| G1 | Turning a logical operation into a bitwise one only when the right side is proved free of side effects and of null references | — | 11.3.5 | P3 | later (P3; CODEGEN_SPEC.md "Rules of C++ generation") |
| G2 | Optimization does not change how many times an expression with side effects is evaluated | — | 11.3.5 | P1 | in force (VALUE_SEMANTICS.md 3.1) |
| G2 | Warn about `++` or a function with side effects inside an index or part-select | `kirima-side-effect-in-index` | 11.3.5 | P1 | approved 2026-10-19 |
| G3 | Arguments are evaluated left to right | — | 11.3.5 | P1 | approved 2026-10-19 (VALUE_SEMANTICS.md 3.1) |
| G3 | Generated code fixes the order with temporaries, as C++ does not set the order of arguments | — | 11.3.5 | P3 | later (P3; CODEGEN_SPEC.md "Rules of C++ generation") |
| G4 | Operands are evaluated left to right | — | 11.4.2 | P1 | approved 2026-10-19 (VALUE_SEMANTICS.md 3.1) |
| G4 | Warn when one expression writes the same variable twice or more | `kirima-multi-side-effect` | 11.4.2 | P1 | approved 2026-10-19 |
| G4 | A blocking assignment with `=` evaluates its right side before its left side; an assignment operator such as `+=` evaluates its left side first | — | 10.4.1, 11.4.1 | P1 | approved 2026-10-19 (VALUE_SEMANTICS.md 3.1) |

### 6.8 H: lifetimes of tasks and functions

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| H1 | Static and automatic as the standard says (slang decides) | — | 6.21, 13.3.2 | P1 | in force (SIR_SPEC.md 3.3) |
| H1 | A run-time warning, once per task, when a static task is called again while an earlier call waits | `kirima-static-task-reentry` | 13.3.2 | P1 | approved 2026-10-19 |
| H2 | Loop variables inside `fork` as the standard says | — | 9.3.2 | P1 | in force (SCHEDULER_SPEC.md 10.2) |
| H2 | Warn when the body of `join_none` or `join_any` reads a loop variable its parent changes, not through an automatic copy | `kirima-fork-loop-var` | 9.3.2 | P1 | approved 2026-10-19 |
| H3 | A parent's frame that a child refers to is kept until the child ends (frames are GC roots) | — | 6.21, 9.3.2 | P5 | in force (RUNTIME_ABI.md 8; checked at the P5 exit) |
| H4 | A `ref` to an element of a dynamic array, queue or associative array that is removed, or whose array is resized or deleted, while the subroutine runs keeps that element: reads and writes through it reach the element and are not seen in the array (outdated references; amended at the P5 exit: the row said a run-time error, which 13.5.2 does not allow) | — | 13.5.2 | P5 | in force (RUNTIME_ABI.md 6) |
| H5 | A timing control inside a function is an error, with no compatibility exception | slang's diagnostic | 13.4 | P1 | in force (slang) |
| H6 | A disabled task does not copy back its output and inout arguments | — | 9.6.2 | P1 | in force (SCHEDULER_SPEC.md 10.4) |

### 6.9 I: process control and ending

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| I1 | Disabling a task by name ends every running call of it | — | 9.6.2 | P1 | in force (SCHEDULER_SPEC.md 10.4) |
| I2 | A killed process is removed from subscriptions, monitor records and event waits | — | 9.7 | P1 | in force (SCHEDULER_SPEC.md 10.7) |
| I2 | And from the waits of semaphores and mailboxes | — | 15.3, 15.4 | P5 | in force (SCHEDULER_SPEC.md 10.7) |
| I3 | `wait fork` waits for direct children; `disable fork` ends every descendant | — | 9.6.1, 9.6.3 | P1 | in force (SCHEDULER_SPEC.md 10.3, 10.5) |
| I4 | `suspend` and `resume` | — | 9.7 | P5 | in force (SCHEDULER_SPEC.md 10.6); implemented in P5 |
| I5 | `final` runs on every ending but the second SIGINT and an internal error | — | 9.2.3 | P1 | in force (SCHEDULER_SPEC.md 16.2) |
| I6 | Exit codes gain 6 for the resource limits | Reason resource_limit | 20.2 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 16.2; CLI.md 5) |
| I6 | The argument of `$finish` changes only what is printed; `$stop` prints its line and ends with code 0 | — | 20.2 | P1 | in force (SCHEDULER_SPEC.md 16.2; SYSTEM_TASKS.md 10.2) |
| I6 | An option chooses what `$stop` does | `--stop` | 20.2 | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 16.2; CLI.md 2.2) |
| I7 | No interactive mode | — | — | P1 | in force (SCHEDULER_SPEC.md 16.2) |
| I8 | A limit on wall-clock time, besides the limit on simulated time | Reason wall_time_limit, code 4. `--max-wall-time` | — | P1 | approved 2026-10-19 (SCHEDULER_SPEC.md 16.2; CLI.md 2.7) |
| I9 | `process::self()` outside a process (static initializers, continuous assignments, arguments of `$strobe` and `$monitor`) returns null | — | 9.7 | P5 | approved 2026-12-02 (SCHEDULER_SPEC.md 10.6) |
| I10 | `get_randstate()` gives the 64-bit generator state as 16 lowercase hexadecimal digits; `set_randstate()` of another string warns and changes nothing | Run-time warning | 18.13.3, 18.13.4 | P5 | approved 2026-12-02 (SCHEDULER_SPEC.md 10.6) |
| I11 | A semaphore's `try_get` succeeds only when no `get` waits, so a nonblocking request does not pass a waiting one in the FIFO queue | — | 15.3.3 | P5 | approved 2026-12-02 (SIR_SPEC.md 7.8) |

### 6.10 J: classes and memory

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| J1 | Precise mark-and-sweep GC | GC counts and pause times in `--stats=json` | 8.29 | P5 | in force for the collector (RUNTIME_ABI.md 6); later (after P5) for the counts and times in `--stats=json` ([P5 exit](../notes/p5-exit.md#left-for-later)) |
| J2 | A null reference is a run-time error (reason error, code 2), with the chain of SystemVerilog calls | `kirima-null-deref` | 8.4 | P5 | in force for the reason and code (SCHEDULER_SPEC.md 16.2); later (after P5) for the chain of calls and the name ([P5 exit](../notes/p5-exit.md#left-for-later)) |
| J3 | Static initializers are evaluated in declaration order within a scope, packages and compilation units first in source order; an initial value that may read a static variable before it is set gets a warning | `kirima-static-init-order` | 6.8, 8.9, 26.3 | P1 | in force (SCHEDULER_SPEC.md 3, 6.1; SIR_SPEC.md 7.1); the warning's details approved 2026-10-19 |
| J4 | Which method a virtual call inside a constructor reaches is checked in the standard and fixed (not confirmed) | slang's diagnostics | 8.7, 8.20 | P5 | later (after P5): on 2026-12-05 such a call reached the derived class's override, which read its own property's default; the rule and its test are not written ([P5 exit](../notes/p5-exit.md#left-for-later)) |
| J5 | Specializations of parameterized classes follow slang, and each has static properties of its own. Their initializers run in the `static-init` of the scope that declares the generic class: those of the specializations that exist when the scope's declarations are lowered at the class's declaration, in the order of the specializations' names; those of later specializations after the scope's other initializers, in rounds, each in name order. When two printed specialization names use the same parameter aliases, break the tie by their hierarchical paths with the actual type arguments expanded | — | 8.25, 6.21 | P5 | approved 2026-12-02 (SIR_SPEC.md 4.2, 7.1; [proposal](../notes/p5-generic-class-statics-proposal.md)) |
| J6 | `weak_reference` becomes null after marking if its object did not survive | — | 8.30 | P5 | in force (RUNTIME_ABI.md 6; `std::weak_reference` since 2026-12-25, SIR_SPEC.md 7.9). A wait on `get()` hears of it at the safe point of the collection |
| J7 | Conversion between strings and integers as the standard says | — | 6.16 | P1 | in force (VALUE_SEMANTICS.md 7.4, 7.6) |
| J7 | Writing a string through VPI honours the delay mode | — | 6.16, 38 | P5 | in force (VPI_SPEC.md, "Values, delay modes and scheduled events") |
| J8 | An associative array indexed by a class orders its keys by the order in which their objects were created (the identity of `object.id`), with null first. In a key of any other type the first single value that differs decides: integers by their number, strings by their bytes, class handles as above, events, chandles and virtual interfaces by the value of the handle with null first, and containers by their elements from the first, one that ends earlier before the longer one | — | 7.8.3, 7.8.5 | P5 | approved 2026-12-02 (SIR_SPEC.md 5.8; [proposal](../notes/p5-associative-class-handles-proposal.md)); keys of other types approved 2026-12-25 ([proposal](../notes/associative-keys-proposal.md)) |
| J9 | For an associative array of any index type that changes size during `foreach`, continue with the least currently present key greater than the last visited key, in the order of its keys (J8 for a class) | — | 12.7.3, 7.8.3 | P5 | in force (SIR_SPEC.md 5.8); extended from class keys to every index type, approved 2026-12-14 (#224) |
| J10 | When collection happens: at a safe point once the heap or the strings have grown to twice what survived the last collection, with a fixed minimum; the same input collects at the same points. `weak_reference` (J6), memory use and the VPI callbacks on the end of an object ([VPI_SPEC](VPI_SPEC.md#objects-of-classes)) are the only ways to see it | `--collect=every-safe-point` | 8.29, 8.30 | P7 | approved 2026-12-12 (RUNTIME_ABI.md 6; [proposal](../notes/p7-w2-collection-pressure-proposal.md)) |
| J11 | A `foreach` over nested dimensions whose body removes the entry of an outer dimension that holds the inner dimension being iterated, so that its key is no longer in an associative array or its index is no longer below the size of a queue or dynamic array: the inner dimension ends, and the outer dimension goes on by its own rule (J9 for an associative one, the size taken on entry for a positional one). Before each step of an inner dimension the loop checks the entries that hold it, from the outermost, so the loop's own reads never warn | — | 12.7.3 | P7 | approved 2026-12-15 (#238; SIR_SPEC.md 5.8) |
| J12 | Array methods visit an associative array in the order of its keys (J8 for a class), and an associative array that is an item of an unpacked array concatenation gives its values in that order. Among equal entries `min`, `max` and `unique` keep the first | — | 7.12, 7.12.1, 10.10 | P17 | in force (VALUE_SEMANTICS.md 3.13 and 7.9), approved 2026-12-20 ([proposal of M1](../notes/p17-m1-proposal.md), [of M2](../notes/p17-m2-proposal.md)) |
| J13 | An array method that returns a value uses the array as it was when the call started, whatever its `with` clause writes | — | 7.12 | P17 | in force (VALUE_SEMANTICS.md 7.9), approved 2026-12-20 ([proposal](../notes/p17-m1-proposal.md)) |
| J14 | A message that a variable of `get` or `peek` cannot take, as their types are not equivalent, stays in the mailbox, the variable keeps its value, and the run ends with a run-time error (reason error, code 2). `try_get` and `try_peek` return −1. `null` as a message has no type of its own: every variable that holds a handle takes it | — | 15.4.5 to 15.4.9, 6.22.2 | P16 | in force (SIR_SPEC.md 7.8), approved 2026-12-25 ([proposal](../notes/untyped-mailbox-proposal.md)) |

### 6.11 K: random numbers and constraints

The same seed gives the same result, across versions too. Only `$random` and `$dist_*`, whose computation the standard sets, give the same sequences as other simulators.

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| K1 | How seeds are given out (the global seed, the order processes and objects are made, hierarchical names) is fixed in RANDOMIZE_SPEC.md and kept across versions; a change raises the major version | — | 18.14, 18.14.1 | P5 | in force (SYSTEM_TASKS.md 13.2; RANDOMIZE_SPEC.md, the format of the random state) |
| K1 | The seed is written at the start of a run | — | 18.14 | P1 | in force (CLI.md 4) |
| K1 | For processes: the default seed `--seed`, an initialization generator for each module, interface and program instance and each package, every one starting from the seed, seeds for the procedures in the order of declaration, and for fork branches from their parent | `--seed` | 18.14.1, 18.14.2 | P1 | approved 2026-10-21; the initialization generators amended 2026-12-15, #210, from the seed XOR a hash of the hierarchical name (SYSTEM_TASKS.md 13) |
| K2 | Each procedure and fork branch has its own random state; `$urandom` elsewhere draws from the instance's initialization generator | — | 18.14.2 | P1 | approved 2026-10-21 (SYSTEM_TASKS.md 13) |
| K2 | Each process and object has its own random state | — | 18.14.2, 18.14.3 | P5 | approved 2026-12-02 (RANDOMIZE_SPEC.md, the format of the random state) |
| K3 | `$random` and `$dist_*` give the results of the algorithms of Annex N | — | 20.14, Annex N | P1 | in force (SYSTEM_TASKS.md 12; written 2026-10-21) |
| K3 | Where Annex N leaves them open: no fused multiply-add; a result outside 32 bits takes the nearest end, and a NaN 0; `$random` with no argument uses one seed of the Context, starting at 0; a seed variable of 32 bits or more is read through its low 32 bits, x and z as 0; a mean, degree of freedom or k_stage of 0 or less gives a run-time warning | `kirima-dist-argument` | 20.14, Annex N | P1 | approved 2026-10-21 (SYSTEM_TASKS.md 12) |
| K3 | `$urandom` uses kirimasim's own algorithm, kept across versions: SplitMix64, from 2026-10-21 | — | 18.13 | P1 | approved 2026-10-19 (the algorithm approved 2026-10-21; SYSTEM_TASKS.md 13) |
| K4 | The same seed gives the same solution; `randc` repeats nothing within its cycle; unsupported constraints are errors where the randomization of their class is reached (2026-12-03) | `kirima-constraint-unsupported` | 18.4.2, 18.5 | P5 | approved 2026-12-02 (RANDOMIZE_SPEC.md) |
| K5 | A contradiction makes `randomize()` return 0 and leave the variables (not confirmed), with the constraints involved | `kirima-randomize-failed`, `--randomize-fail` | 18.6.3 | P5 | approved 2026-12-02 (RANDOMIZE_SPEC.md) |
| K6 | A seed function for DPI-C, as an extension of svdpi.h (name not decided) | `kirima_dpi_seed()` | — | P5 | later (after P5; [P5 exit](../notes/p5-exit.md#left-for-later)) |
| K7 | Value choice: the variables no constraint reads are drawn uniformly and apart from the rest; the rest in independent groups, joining variables transitively across constraint items only (a `solve ... before` pair between two groups changes no value; within a group, a pair counts with the pairs it implies through other groups), with an exact uniform choice among a group's legal combinations when it has at most 16 random bits (or, in the size phase only, at most 2^17 candidate combinations), counted by kirimasim's own evaluation; beyond that bound, the solver first narrows each variable of the group to the least and greatest values of the legal combinations, in the variable's own order (signed for a signed variable), one check per bit, and when the product of those ranges is within the same bound (2^16, or 2^17 in the size phase) the exact choice runs over them; beyond that variable by variable (`solve ... before`'s levels in order, declaration order within a level), each by a random descent over its range (halves that hold a completable value kept, one random bit between two such, until one value is left; a range of a `dist` naming the variable chosen first by its whole weight), with the solver asked only whether choices can be completed: an approximation, not uniform over the combinations nor over a variable's values | — | 18.5.9, 18.5.3 | P5 | approved 2026-12-02, the method beyond the bound and the free variables 2026-12-03; `solve ... before`'s levels and the weights of `dist` ranges amended 2026-12-15, #214, #216; the groups by constraint items only the same day, #214; the narrowed ranges the same day, #215 (RANDOMIZE_SPEC.md) |
| K8 | Division and remainder by zero in a constraint, where 18.3 allows no x: as SMT-LIB's bit-vectors, so kirimasim's evaluation and the solver agree; unsigned `x / 0` is all ones and `x % 0` is `x`; signed `x / 0` is -1 for `x` at or above 0 and 1 below it, and `x % 0` is `x` | — | 18.3, 11.4.2 | P5 | approved 2026-12-03 (RANDOMIZE_SPEC.md) |
| K9 | Soft priorities the standard leaves open (18.5.13.1): an object held through a rand handle ranks together with all it holds, so the objects held by a later handle's object rank above an earlier handle's object; the handles of a class chain count in declaration order from the base class, so a derived class's handle is later than its base classes'; the elements of an array of handles count in index order | — | 18.5.13.1 | P7 | approved 2026-12-15 (#213; RANDOMIZE_SPEC.md, "Soft constraints") |
| K10 | `randsequence`: the order of its draws, and the probabilities of `rand join` for each bias | — | 18.17, 18.17.5 | P16 | approved 2026-12-19 (SYSTEM_TASKS.md 13.3) |
| K10 | `shuffle`: the order of its draws and exchanges | — | 7.12.2 | P16 | approved 2026-12-19 (SYSTEM_TASKS.md 13.3) |
| K11 | The values of the free variables of checkers: drawn, then searched completely up to 12 bits or drawn again up to 1,024 times; with an empty assume set, new values in every time step after the first | — | 17.7.2 | P16 | approved 2026-12-24 (ASSERTION_COVERAGE_SPEC.md, "Checkers") |

### 6.12 L: assertions

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| L1 | Preponed samples are the values at the start of the time slot | — | 16.5.1, 4.4.2.1 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Procedural sampled-value functions in P2" and "Sequences and properties") |
| L2 | `disable iff` reads current values, at each clock event and whenever its operands change, and disables every attempt still pending | — | 16.12, 16.15 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Module-scope single-clock properties") |
| L3 | Deferred immediate assertions and unique and priority use pending queues and flush points | — | 16.4, 12.4.2.1, 12.5.3 | P1 | in force (SCHEDULER_SPEC.md 15) |
| L4 | Attempts not finished at the end are not failures by default, and their number is printed | `--assert-incomplete` | 16 | P5 | in force for single-clock properties (ASSERTION_COVERAGE_SPEC.md, "Sequences and properties"; CLI.md 2.3) |
| L5 | Action blocks run in Reactive; before the first clock event, `$past` and the other sampled-value functions use the default sample (the declaration's initializer or the type's default) | — | 16.9.3, 16.14 | P5 | in force (ASSERTION_COVERAGE_SPEC.md) |
| L6 | Vacuous successes are counted apart from successes | `kirima-never-match` | 16.13, 16.14 | P5 | the counts in force (`assertion.vacuous`); a sequence that can never match is reported by slang's warning, and the name is not yet used |
| L7 | An attempt is decided when its truth is, and its vacuity is that of 16.14.8 evaluated with what is known at that clock event: a part still pending neither holds nor fails, a part not yet begun is vacuous, a sequence is nonvacuous. A sequence that could not match with every later Boolean true and `first_match` taken as its operand is no match from that event | — | 16.14.8 | P5 | approved 2026-12-05, in force (ASSERTION_COVERAGE_SPEC.md, "Sequences and properties") |
| L8 | The assertion control tasks (20.11): a site reads its state when an immediate assertion runs, when a deferred assertion queues its action, and when a concurrent attempt would start, the action controls of the attempt being those its site had when it started (an attempt already executing is not affected; amended 2026-12-15, #194); a report already queued keeps its action; Kill counts the attempts it ends as disabled; a call with x or z bits, a negative value or a control_type outside 1 to 11 does nothing and warns | — | 20.11 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Assertion control") |
| L9 | Calls in match items (16.11): one per attempt for each point a thread reaches with a distinct valuation of the locals, also in operands whose other threads cannot match; at one clock event, all calls before the actions, those of the attempts in the order they began, and those of one attempt in the order of their items, then of the valuations. A local read before it is assigned gives x bits in a four-state type and 0 in a two-state one | — | 16.10, 16.11 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Sequences and properties") |
| L10 | Transition bins (19.5.2): a bin counts at each sample at which a sequence matching one of its alternatives ends, at most once per sample; an attempt begins at a sample in its first item; `default sequence` counts a sample after the first since the start or `stop()` at which no transition bin of the point, counted, ignored or illegal, ends a match and no attempt begun at an earlier sample is still alive; a false point guard leaves the attempts as they are; a bin array orders its sequences by alternative, then by the counts and values of each step in turn | — | 19.5.2, 19.5.5, 19.5.6 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Bin forms of P5.5") |
| L11 | Default bins (19.5.1): the values outside every value the point's other bins declare, including `ignore_bins` and `illegal_bins` and the values they remove; a bin array of them follows increasing value; a point with a default bin has no automatic bins | — | 19.5.1, 19.5.3 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Bin forms of P5.5") |
| L12 | A bin value with x or z bits (19.5.4, 19.5.7): 19.5.4 matches it by case equality, and 19.5.7 b) 3) asks for a warning and leaves it out of the bin; in a bin that is not a wildcard bin of a four-state point, kirimasim follows 19.5.4, without a warning, when an integer literal of the value's expression as written has an x or z digit; when the bits come only from what the expression computes or from a parameter it names, it follows 19.5.7 b) 3) (amended 2026-12-15, #196) | — | 19.5.4, 19.5.7 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Bin forms of P5.5") |
| L13 | Ranges and transitions in value resolution (19.5.7): its rules are stated for single values; kirimasim reads each bound of a range with its own type, keeps the integers between the bounds that the point's type holds, and warns once for a range that loses values; a transition item that keeps no value removes the alternatives through it, and a transition bin left with none is an empty bin | — | 19.5.7 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Value resolution of bins") |
| L14 | Crosses with bins of their own (19.6): the order of a cross's bins is not given; kirimasim puts its counted bins first in declaration order, then the automatic bins in tuple order, the first point most significant, and a bin left with no tuple has no counter; `intersect` values are read as bin values of the point are (19.5.7), without warnings; the values of a transition bin in `binsof` and in `with` are those of its last items; `matches` counts distinct value tuples | — | 19.6.1, 19.6.1.2, 19.6.1.4 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Crosses of P5.5") |
| L15 | `stop()` of a point or cross (19.8, 19.9): the standard does not say whether a cross of a stopped point samples; kirimasim samples neither the stopped point nor its crosses, and stopping an item ends its transition attempts, as `stop()` of the covergroup does | — | 19.8, 19.9 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Sampling, arguments and options of P5.5") |
| L16 | Generated names and overlap warnings (19.7): until the design sets `option.name`, it reads as the declaration's hierarchical name, `_`, and the number of earlier constructions of that declaration in the run, from 0; `detect_overlap` gives one warning per point at the point, naming the pairs of value bins that share a value in declaration order of the first bin, then of the second; transition bins are not compared | warning | 19.7 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Sampling, arguments and options of P5.5") |
| L17 | Coverage results (16.14.3, 19.9, 19.11): `$get_coverage` counts the declarations that have had an instance constructed, so a declaration never constructed neither lowers nor raises it; `$set_coverage_db_name` keeps the last name given, an empty name withdraws it, and `--coverage` wins over it; the coverage file names a cover statement without a label by the name of its process, as `--dump-sir` shows it, and orders the rows of `directives` by name, then source | — | 16.14.3, 19.9, 19.11 | P5 | in force (ASSERTION_COVERAGE_SPEC.md, "Results of P5.5") |
| L18 | Matches with multiplicity (16.9.5, 16.9.7, 16.9.8, 16.14.3): clause 16 counts the matches of `and`, `or` and `first_match` with multiplicity in its examples, and the pass statement of `cover sequence` runs for each match, while Annex F gives sets of end points only; kirimasim counts a match as one way the operators match: a Boolean once; a concatenation (`##m`, `##0` too) once for each pair of operand matches that join; `or` once for each match of each operand, also when the operands are the same; `and` and `intersect` once for each pair of operand matches (that end together, for `intersect`); `within` once for each pair of a match of the outer sequence and a match of the inner one inside it; `throughout` once for each match of its sequence while the condition holds; `first_match` once for each match of its operand that ends with the earliest; a repetition once for each way to split its match into nonempty iterations, where iterations that match the empty sequence, allowed to reach the least count, are not told apart; `[->]` and `[=]` once for each end. Properties, the sequence methods and the counts of `cover property` are unchanged; the matches of one attempt at one clock event past 65,536 end the run with `kirima-assert-limit` | — | 16.9, 16.14.3 | P7 | amended 2026-12-15 (#190), with ASSERTION_COVERAGE_SPEC.md, "Sequences and properties" |
| L19 | An `expect` whose attempt a `disable iff` ends (16.12, 16.17): the property then neither succeeds nor fails, and 16.17 lets the process go on only at one of the two; kirimasim lets it go on after the Observed region of that time slot, without an action | — | 16.12, 16.17 | P16 | in force (ASSERTION_COVERAGE_SPEC.md, "Assertions started by procedures") |
| L20 | Clocks of one property that tick at different moments of one time step (16.13, 16.14.1): 1800-2023 rewrites the property to a clock on which all of them tick (F.5.1), and does not say when two ticks are one of its ticks. kirimasim takes those that come before the same Observed region as simultaneous, as the sampled values are the same for all of them; a clock that ticks again before that region begins another instant | — | 16.13, 16.14.1, F.5.1 | P16 | in force (ASSERTION_COVERAGE_SPEC.md, "Several clocks") |
| L21 | When an asynchronous abort is decided (16.12.14): the clause evaluates the condition at the granularity of the time step, and gives an attempt no time for its action when no clock ticks there. kirimasim decides the attempt in Observed of the time step in whose sampled values the condition is true, and runs its action in Reactive of that time step, as at a tick | — | 16.12.14, 16.14.1 | P16 | in force (ASSERTION_COVERAGE_SPEC.md, "Asynchronous aborts, recursion and output arguments") |

### 6.13 M: VPI and DPI

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| M1 | `cbReadWriteSynch` is called in Post-NBA, and writes there make the active side run again; `cbReadOnlySynch` allows no writes | — | 4.10, 38 | P5 | in force (SCHEDULER_SPEC.md 17.2, 2.2; VPI_SPEC.md) |
| M2 | Delay modes of `vpi_put_value` | — | 38 | P5 | in force (VPI_SPEC.md, "Values, delay modes and scheduled events") |
| M3 | A value-change callback made by a write inside a callback is called before the write returns, as the P1 VPI contract specifies; a time callback registered inside a callback waits for its region (amended 2026-12-05: the row said queued until the present callback returns) | — | 38 | P5 | in force (VPI_SPEC.md, "Time callbacks in every region") |
| M4 | Calling an export or `svGetScope` from an import that is not `context` is a run-time error; `pure` calls are not left out | `kirima-dpi-not-context` | 35.5.3, Annex H | P1 | approved 2026-10-19 (with DPI-C import, M7) |
| M5 | A timed DPI task export suspends its calling process on supported fiber targets. A call requiring suspension on another target reports a run-time error at the import site. | `kirima-dpi-task-wait` | 35.8–35.9 | P5 | Approved 2026-12-04. See RUNTIME_ABI 9.6. |
| M6 | `$finish` inside an export, and how long 4-state arguments and open arrays stay valid | — | Annex H, 20.2 | P5 | in force (RUNTIME_ABI.md 8, 9.6) |
| M7 | Readings of the VPI of module paths and timing checks (P6 M7): one module path object per path declaration, with all its terminals; `vpiModPathHasIfNone` is 1 for a path declared with `ifnone`; the `vpiDirection` of a path term is the declared direction of its port, and `vpiNoDirection` for a data source that names no port; `$width` has one limit, its threshold being none, and `$nochange` two, its offsets; reading *n* delays of a path gives the first *n* of the twelve transitions in the order of 30.5.1; a pulse limit given as a percentage reads as the least whole number of ticks not below it; a write of delays alone keeps the pulse limits as times; a check's limits read as written, before O11 and O14 change them; a write applies to path transitions scheduled after it and to the events that checks evaluate after it: a check compares an event with the limits in force when it evaluates that event, a skew window that a timer closes keeps the close time and the limit it opened with, and the window of `$nochange` ends at the trailing edge plus the end offset in force at the data event; with `--negative-timing-checks=on`, a `$setuphold` or `$recrem` takes negative limits, and a write to a check of an instance with delay lines solves O14 again for that instance (O14); `append_flag`, `vpiSuppressTime`, a write in `cbReadOnlySynch`, a write whose solve of O14 passes the largest time, and reading or writing the delays of a path with nothing to delay (O12) fail with a reason; a path's delays are given from the start of simulation, a check's limits from the end of compilation | — | 37.39, 37.40, 38.10, 38.32 | P6 | approved 2026-12-06 ([M7 proposal](../notes/p6-vpi-delays-proposal.md) sections 2 to 5; the data source's direction with step 1, a path with nothing to delay and when delays are given with step 2, the windows and the checks that O14 solved with step 4). Objects from P6 M7 step 1, reading delays from step 2, writing a path's delays from step 3, writing a check's limits from step 4; writes to the checks that O14 solved, refused until then, from P6 M6 step 2b (2026-12-06); `mtm_flag`, refused until then, from P5 V8d (2026-12-25) |
| M8 | An embedded model's outputs reach the host at once or in its NBA region, by rule 4 of LIB_EXPORT_SPEC 4; other orders of events within a time slot across the boundary may differ from a direct run | — | 4.7, 35 | P6 | approved 2026-12-06 (LIB_EXPORT_SPEC; P6 embedding M0); implemented with P6 embedding M1 (the two groups) and M2 (the wrapper) (state amended 2026-12-07, M3 proposal 2) |
| M9 | A combinational loop through the boundary of an embedded model is evaluated by repeated calls, under the host's own limits | — | 4.7 | P6 | approved 2026-12-06 (LIB_EXPORT_SPEC; P6 embedding M0); implemented with P6 embedding M2 (the wrapper's process wakes on each change of an input); no test has a loop through the boundary yet (state amended 2026-12-07, M3 proposal 2) |
| M10 | An embedded model's Postponed region of a time runs when the host's time passes it, so its lines may come after the host's lines of a later time | — | 4.4.2.9, 21.2 | P6 | approved 2026-12-06 (LIB_EXPORT_SPEC; P6 embedding M0); implemented with P6 embedding M1 (state amended 2026-12-07, M3 proposal 2) |
| M11 | Only values cross the ports of an embedded model; its outputs are strong | — | 28.11 | P6 | approved 2026-12-06 (LIB_EXPORT_SPEC; P6 embedding M0); implemented with P6 embedding M2 (the wrapper's outputs are variables) (state amended 2026-12-07, M3 proposal 2) |
| M12 | On a two-state host or with a two-state library, `x` and `z` at the ports become 0 | — | H.7, H.8 | P6 | approved 2026-12-06 (LIB_EXPORT_SPEC; P6 embedding M0); implemented with P6 embedding M1 for a two-state library, and by the host's DPI-C on a two-state host (M3 runs Verilator) (state amended 2026-12-07, M3 proposal 2) |
| M13 | An embedded model's wrapper repeats the top's ports as packed vectors or scalars of their widths and signedness, so a hierarchical reference from the host to a member of a structure port or an element of an array port does not resolve; it declares only the top's value parameters of integral, real and string types, so the host cannot set the others | — | 6.20.2, 23.6 | P6 | approved 2026-12-07 (LIB_EXPORT_SPEC; P6 embedding M2 proposal 2); implemented with M2 step 1 |
| M14 | When an embedded model ends the run (`$finish`, `$stop`, `$fatal` or a run-time error), the host writes its own lines for that end in its own form, naming the wrapper's position, and the model writes its message in kirimasim's form; what the host's end then does, such as whether final procedures run after `$stop` or `$fatal`, is the host's, as for the top in a direct run on that host | — | 9.2.3, 20.2, 20.10 | P6 | approved 2026-12-07 (LIB_EXPORT_SPEC; P6 embedding M3 proposal 2); implemented with M2 |

### 6.14 N: hierarchy and connections

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| N1 | Ports are collapsed only where no difference can be observed | — | 23.3.3 | P1 | in force (SCHEDULER_SPEC.md 5; SIR_SPEC.md 3.5) |
| N1 | `--report-state-opt` gives how many were collapsed and why others were not | `--report-state-opt` | 23.3.3 | P3 | later (P3) |
| N2 | `force` and `release` as the standard says | — | 10.6.2 | P1 | in force (SCHEDULER_SPEC.md 14) |
| N3 | Implicit nets follow `` `default_nettype `` | slang's warnings | 6.10, 22.8 | P1 | in force (slang) |
| N4 | Hierarchical and upward names are resolved by slang | — | 23.6, 23.8 | P1 | in force (slang; SIR_SPEC.md 11) |
| N5 | `defparam` is left to slang | slang's diagnostics | 23.10 | P1 | in force (slang) |
| N6 | Unnamed generate blocks take the names slang gives (`genblk`); VPI and waveforms use them too | — | 27.6, 23.11 | P1 | in force (SIR_SPEC.md 1) |
| N7 | `inout` connections are resolution points. One that is not collapsed joins each bit of the port to its bit of the connection, as a `tran` would, pairing the bits from the right end whatever the signedness; bits of the wider side with no partner stay unjoined (P6 M5) | — | 23.3.3, 28 | P1 | in force (VALUE_SEMANTICS.md 5.3); the joining approved 2026-12-06 ([M5 proposal](../notes/p6-charge-storage-proposal.md) section 5) and implemented in step 4 ([record](../notes/p6-charge-storage-execution.md)) |
| N8 | slang checks modport directions through a virtual interface from the handle's type at elaboration; nothing is left for run time | — | 25.5, 25.9 | P5 | approved 2026-12-05 ([P5.4 proposal](../notes/p5-clocking-vif-proposal.md)) |
| N9 | Without `--top`, one top config in the sources (one that no other config uses, 33.4.2) gives the top; with more than one, the standard does not say which is meant, so it is an error that asks for `--top`. `--top=<module>` takes the one top config whose design statement names the module; when two or more do, an error asks for `--top=<config>:config` | `--top` | 33.5.4 | P1 | approved 2026-10-19, amended 2026-11-14 (CLI.md 2.1) |
| N10 | An unconnected variable input port under `` `unconnected_drive `` is not pulled: it keeps the initial value of its type (23.3.3.2), with a lint warning. 22.9 speaks of all unconnected input ports, but 23.3.3.2 sets the value of an unconnected variable input port, and a pull is a driver with a strength, which a variable does not have | `kirima-unconnected-drive-var` | 22.9, 23.3.3.2 | P1 | approved 2026-10-19 (VALUE_SEMANTICS.md 5.3) |

### 6.15 O: timescales and time

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| O1 | Mixed and missing timescales; `--timescale` sets the default | slang's diagnostics | 3.14, 22.7 | P1 | in force (SCHEDULER_SPEC.md 1; CLI.md 2.1) |
| O2 | Delays are rounded as the standard says | — | 3.14.3 | P1 | in force (SCHEDULER_SPEC.md 1) |
| O2 | Warn about a constant delay that rounds to 0; a run-time warning, once per place, for a delay expression that does | `kirima-delay-rounded-zero` | 3.14.3 | P1 | approved 2026-10-19 |
| O3 | A time past the largest time is a run-time error (reason error, code 2) | `kirima-time-overflow` | 20.3 | P1 | in force (SCHEDULER_SPEC.md 8, 16.2) |
| O4 | x, z and negative delays | — | 9.4.1 | P1 | in force (SCHEDULER_SPEC.md 8) |
| O4 | A run-time warning, once per place, for a delay with x or z, and for a negative one | `kirima-delay-unknown`, `kirima-delay-negative` | 9.4.1 | P1 | approved 2026-10-19 |
| O5 | `#1step` is one step of the smallest precision | — | 14.4 | P1 | in force (SCHEDULER_SPEC.md 1) |
| O6 | Readings of module paths that the standard leaves open: the paths are filtered by their enables before the most recent eligible change is taken (30.5.3); with no eligible path the output changes at functional arrival; the least significant bit of a wide condition is taken before x and z count as true, so `2'bx0` disables (30.4.4.1); a change that does not match the edge of a conditional edge-sensitive path whose condition is enabled does not make that condition 0, so neither that path nor the `ifnone` path applies (30.4.4.4) | — | 30.4.4, 30.5.3 | P6 | approved 2026-12-05 ([2023 check](../notes/p6-specify-2023-check.md), [proposal](../notes/p6-checks-off-proposal.md)); the first three in force (the specify contracts), the last with P6 M1a |
| O7 | The delayed signals of `$setuphold` and `$recrem`, when they are copies of their originals (31.9.4: without negative limits, or with the checks off): a continuous assignment with zero delay, updated in the Active region of the original's change, driving with strong strength whatever the original's strength; with `--negative-timing-checks=on`, a delayed signal whose delay is 0 is the same copy (P6 M4, approved 2026-12-06) | `--timing-checks`, `--negative-timing-checks` | 31.9.4 | P6 | approved 2026-12-05 ([proposal](../notes/p6-checks-off-proposal.md)); with P6 M3a |
| O8 | When timing checks are evaluated: a change of a check terminal is recorded with its transition when it is committed; the recorded events are evaluated in the Pre-Postponed region of the same time slot, where conditions are read and notifiers written as a VPI write with no delay; pending events count as events of that region, and writes that wake processes run the regions again. The outcome depends on the times of the events and on settled values, not on the order of commits within a time slot | `--timing-checks` | 31.2, 31.6, 31.7, 4.4.3.9 | P6 | approved 2026-12-05 ([M3 proposal](../notes/p6-timing-checks-proposal.md) section 2); with P6 M3 |
| O9 | Readings of the timing checks that the standard leaves open: `$setuphold` and `$recrem` with non-negative limits are their two checks, also when one limit is 0; each timecheck event is checked against the latest timestamp event and gives at most one violation; a new matching edge replaces a timestamp; the states, flags (x or z unsupported) and end-of-slot timer of `$timeskew` and `$fullskew`; `$nochange`'s open window, with a negative end offset unsupported; edges on the least significant bit of a vector, z counted as x, one event per vector change; with the plain form, `~`, `===` and `!==` only a known true comparison enables, so `x !== 1` does not; the timestamp and timecheck conditions of `$setuphold` and `$recrem` are read as those of 31.7, and in each part enable the event that comes first and the one that comes second, together with the event's own condition | `kirima-timing-violation` | 31.3 to 31.8, 31.9.2, 9.4.2 | P6 | approved 2026-12-05 ([M3 proposal](../notes/p6-timing-checks-proposal.md) sections 3 and 4; the 31.9.2 conditions amended the same day); with P6 M3 |
| O10 | A notifier toggles from x to 1 (Table 31-13 allows 0 or 1); notifiers are one-bit variables, and a wider one is unsupported | — | 31.6 | P6 | approved 2026-12-05 ([M3 proposal](../notes/p6-timing-checks-proposal.md) section 5); with P6 M3 |
| O11 | Negative limits without negative timing checks: on a check whose table says non-negative, an error (CLI.md 2.1; amended 2026-12-16, #200), and with `-Wno-error=negative-timing-limit` 0, so the check never reports (slang warns); on `$setuphold` and `$recrem` with `--negative-timing-checks=off`, the default, 0, with a warning at its position that names the option (amended 2026-12-06, P6 M4) | `kirima-negative-timing-limit`, `--negative-timing-checks` | 31.3, 31.4, 31.9.4 | P6 | approved 2026-12-05 ([M3 proposal](../notes/p6-timing-checks-proposal.md) section 7); with P6 M3 |
| O12 | Readings of module paths of every form (P6 M1): a destination's value is that of its drivers inside the cell instance (in the module that declares the path or its child instances), resolved together with their strengths, and the path delays it as one driver of the net, beside the undelayed drivers outside the cell; `=>` pairs bits from the right end of each terminal; the edge of a vector source is detected on its rightmost bit, and only that bit's changes are the path's events; an `inout` source's events are its net's changes, whoever drives them; for a terminal named through an interface port, the drivers inside the cell are those written in the cell; a variable destination is delayed where its value leaves through its port, and reads of the variable see it undelayed; an `ifnone` path ignores an unconditional edge-sensitive path for the same terminals; a path declared twice is two paths, but an edge-sensitive path declared again with the same edge and condition, or with a port referenced in another way (entire port, bit-select, part-select), is an error, as 30.4.4.3 lets declarations of one edge-sensitive path differ only so (amended 2026-12-16); a destination joined to other nets (by a port not collapsed, an `alias` or a switch, inside the cell or out) is one driver among the drivers of that network, and the drivers of the other nets, inside the cell or out, are not delayed by the path; the operands of a state-dependent condition are those that 30.4.4.1 lists, with a parenthesized min:typ:max expression of them, of which `--mintypmax` selects one, and a system function call whose value is a constant: a call of a function of the design, or of a system function whose value is not constant, which the grammar of A.8.4 admits but 30.4.4.1 does not list, is an error of the design at its position (amended 2026-12-15, #97) | — | 30.4.1, 30.4.3, 30.4.4.4, 30.4.5, 30.5.3 | P6 | approved 2026-12-05 ([M1 proposal](../notes/p6-module-paths-proposal.md) sections 2 to 5); with P6 M1; joined destinations approved 2026-12-06 ([M8 proposal](../notes/p6-acceptance-proposal.md) section 3), with P6 M8 step 1 |
| O13 | Delays declared on nets: applied bit by bit to the net's value after its drivers are resolved; selected from the bit's transition from its current value by Table 28-9; pulses filtered as for the delay of a continuous assignment; added to the drivers' own delays and to a path's published value; no delay for a change of strength alone; an input or output port to or from such a net is a continuous assignment, not a merge of the two nets, so the other side keeps its own value (23.3.3); an inout port between whole nets collapses them into one net, which takes the delay of the dominating net of Table 23-1 and not the other's (23.3.3.7; SIR_SPEC.md 3.5; amended 2026-12-15, #207); in a network of switches, `alias` and the inout connections that do not collapse, the network is solved from undelayed values and only the net's readers see the delayed value (O16, since P6 M5 step 5); drivers that meet such a net through an input or output port, and a net of an unpacked type with a delay, stay unsupported | — | 28.16, 10.3.3, 23.3.3, 23.3.3.7 | P6 | approved 2026-12-05 ([M1 proposal](../notes/p6-module-paths-proposal.md) section 6); ports amended 2026-12-06, and inout ports between whole nets on 2026-12-15 (#207); implemented in P6 M1 ([record](../notes/p6-module-paths-execution.md)), and in networks in P6 M5 step 5 ([record](../notes/p6-charge-storage-execution.md)) |
| O14 | Readings of negative timing checks (31.9): each bit of a terminal of `$setuphold` or `$recrem` has one delay per instance, the least non-negative one with which every check that has a negative limit holds its delayed reference at least one unit of the global precision inside each end of its window; checks with no negative limit add no constraint, and a window narrower than two units adds none and never reports; with no solution, the most negative limit among the joined checks becomes 0, the first in source order on a tie, until there is one; a delayed signal repeats every change of its original after its delay, with no pulse filtering, scheduled as a nonblocking update of a private variable that the signal copies as in O7; for a vector, each adjusted limit is the smallest among its pairs of bits; reports give the original times and the limit in the original terms, and for a vector whose bits have different delays, the times less the smallest of them (amended 2026-12-06 with the implementation); since P6 M6 step 2b the kernel solves this at the start of the run, and again for an instance when VPI or SDF writes a limit of one of its checks: a change of a delayed signal already scheduled keeps its time; a bit whose delay leaves 0 for the first time starts from its original's value at the write, and a bit that has had a delay keeps going through its queue when its delay comes back to 0, so that its changes keep their order; a pair of events across such a write is compared as the check sees them, each at its time on the signal it was read from, with the limits in force at the evaluation; the warnings of the solve at the start of the run come once for each position in the source, those of a later solve each time, with the instance and the time; a solve at the start of the run that passes the largest time is a run-time error at the check, and a later one refuses its write; a module path whose source bit has a delay longer than the path's delay for a transition takes that delay instead, both to schedule the transition and to choose among the paths of its destination bit, so that the output changes no earlier than the delayed signal, whether the function reads the terminal or its delayed signal (31.9.1; amended 2026-12-15, #235) | `--negative-timing-checks`, `kirima-negative-timing-limit` | 31.9, 31.9.1 to 31.9.3 | P6 | approved 2026-12-06 ([M4 proposal](../notes/p6-negative-limits-proposal.md) sections 3 to 6; the solve in the kernel with the [M6 proposal](../notes/p6-sdf-proposal.md) section 7); with P6 M4, and in the kernel since P6 M6 step 2b (2026-12-06; [record](../notes/p6-sdf-execution.md)) |
| O15 | Readings of pulse control at module path outputs (30.7): a transition takes its limits from the path that gave its delay, the first in source order on a tie; percentages compare without rounding (100 × width ≥ percentage × delay); a destination bit keeps its scheduled transitions in time order and a new one forms a pulse with the last; on-detect hides every pending transition; with on-event, a shown negative pulse is x from the new transition's time to the latest removed one; an x of zero length is not published; the x spans the strengths of the values it hides; a change of strength alone is not an edge of a pulse; a second declaration of the same kind for an output applies, with a warning; a path-specific `PATHPULSE$` that names no declaration's first input and first output is ignored, with a warning; Figure 30-6 is read as reject 0 and error 100%, since its stated limits of 0 would let the pulse pass | `--pulse-reject`, `--pulse-error`, `--pulse-style`, `--show-cancelled`, `kirima-pathpulse-ignored`, `kirima-pulse-style-redeclared` | 30.7, 30.7.1 to 30.7.4.2 | P6 | approved 2026-12-06 ([M2 proposal](../notes/p6-pulse-control-proposal.md) sections 3 to 5). From P6 M2 |
| O16 | Readings of charge storage (6.6.4, 28.16.2) and of nets with a delay in a network (P6 M5): a `trireg` bit whose drivers give L or H takes the hull of its driven value without the z end and its capacitive value; its stored value is the 4-state value of each new value, and z only after a force to z or when no charge reaches a bit that held z; charge sources are used only in groups of conducting nodes with no driver, with one resolution per change; decay starts when the drivers are off in every world, is not restarted by charge sharing, and publishes x at the decay time without the rise or fall delay; with fewer than three delays there is no decay; `` `default_decay_time `` and `` `default_trireg_strength `` (Annex E, informative) are not applied; a net with a delay in a network delays only what its readers see, and the network is solved from undelayed values; a force on such a net stays on the net and does not reach the network; a bit of such a net that the network joins starts unknown until its first delayed value, as a bit with a driver does | `kirima-directive-ignored` | 6.6.4, 23.3.3.7, 28.14 to 28.16.2, Annex E | P6 | approved 2026-12-06 ([M5 proposal](../notes/p6-charge-storage-proposal.md) sections 2 to 4 and 8). Implemented in P6 M5 step 1 ([record](../notes/p6-charge-storage-execution.md)), and nets with a delay in a network in step 5; the force and the start of such a net added on 2026-12-06 with step 5 |
| O17 | Readings of SDF back-annotation (32, IEEE 1497-2001; P6 M6): `scale_type` other than `FROM_MTM` makes its member the base of all three before the factors apply; identifiers in the file match with their letter case; an element of an instance array or generate loop is named with its index in escaped brackets; values are rounded to the time precision of the module that holds the item (the load port's instance for an interconnect delay); a transition whose expansion formula names an empty value keeps its value; a single delay value sets the limits from `--pulse-reject` and `--pulse-error`; a negative `SKEW` value annotates the checks whose reference is the second port; conditions match when their expressions have the same structure, signals and constant values, not when they are only logically equivalent; an `IOPATH` with an edge other than `posedge` or `negedge` matches no path; interconnect delays apply at load points, the input and inout ports with no driver inside, and other loads are warned; a load point is a bit of an input port whose net inside is a whole `wire` or `tri` net and whose connection is a whole net of the same shape, or a constant bit-select or part-select of a net of the port's width (P6 M8 step 2), not a `uwire`, or a bit of an inout port whose net inside is such a net and whose connection is a whole net of the same shape (amended 2026-12-15, #221), so that ports with another net kind inside, unpacked arrays, nets with a delay of their own, and expressions (a select whose index is not constant and a concatenation among them) or variables outside are no load points; a driver inside, at any depth, joins the port to its net as a collapsed port (23.3.3.7), and a force on that net is not supported, as on a collapsed port's; the net inside a load point is a net of its own, so a force inside it does not reach the net outside, and a force outside reaches it after the load's delay; an item to a load point is an item to every load point inside it, each from its own values (32.4.4: the ports at or within it), so that in the file's order a later `ABSOLUTE` item replaces the values of the subset it names and a later `INCREMENT` adds to each one's own (32.5), and a load point's delays count from the net's sources, whatever encloses it (amended 2026-12-15, #220); `NETDELAY` names a port's load points before a net's; a source port names a port on the load's net, an output or inout port, or an input port around the load, a port with another source port inside it being one source with it; an `INTERCONNECT` that names as its source an input port not around the load, or a net, gets a warning and is annotated as a `PORT` (amended 2026-12-15, #223); an `INTERCONNECT` whose load is an output or inout port around its source, with no load point of its own, annotates up the hierarchy: the outermost load points on that port's net outside its instance (the ports above it and those that connect to its net above it) take the item, for the source's rows, and those inside them with them, while load points between the source and the load keep their own delays; with none there, it is warned and not annotated; the nets themselves are not delayed, so a reference to such a load port's net, or to a net above it, reads the value before the delay (not supported; #239; amended 2026-12-15, #221); a row's delays count from the change of the value it publishes, not from the net's last change, so a source's contribution is delayed even while other drivers hold the net's value; on a net with more than one source, or with one and other drivers, each source port's contribution reaches a load after its own delays and the load resolves them, as the net would (6.6.1, 28.12): the drivers that a source port beside or below the load stands for are those inside its instance, each behind the innermost source port around the process that makes its value; a source port around the load (an annotation down the hierarchy) stands for the drivers outside its instance and those behind no source port, which reach the load from above it (32.4.4; amended 2026-12-15, #219), and on a net whose rows are not apart such an item takes the load's one row; the drivers behind no source port (outside every source instance, a pull among them) take the `PORT` delay and that of a source port around the load; a force or a deposit on such a net reaches each load through every source's delays; a source port with no driver on the net gets a warning, and its item is not annotated; a net whose drivers cannot be told apart by source, joined to another net by a switch or of a kind other than `wire` and `tri`, keeps one delay for all of them, so `INTERCONNECT` to a load on it, with more than one source, is an error; the bits that ports not collapsed join to a net (a source port on a select) are one net with it (23.3.3), their source ports and drivers its own (P6 M8 step 2); rules on the file itself are errors before anything is annotated, and data that does not fit the design is warned and skipped; with `--negative-timing-checks=on`, the limits that one file writes are solved together after it, instance by instance (O14), and if an instance's solve passes the largest time, the file's limits of that instance are taken back, with a warning at its last item for that instance; the log file's form is kirimasim's (SYSTEM_TASKS 16); in a design that calls `$sdf_annotate`, every gate, MOS switch, UDP and `tranif` can take `DEVICE` values, not only those that drive a module output, as a gate's cell can name any gate; a gate takes the first three values, one value being all three and with two the turn-off delay the smaller of the two (Table 28-9), each result below 0 being 0, and a `tranif` the first two as its turn-on and turn-off delays; an annotated delay acts as one written in the source, so an annotated 0 is a written `#0`, while a gate written without a delay and never annotated keeps the timing of a gate without a delay; `DEVICE` with a port finds the gates whose output nets are that port, followed up through port connections that are a net or a constant select of one of the same width, and a port that is no output but names an instance or a gate below takes the values as that cell does; on a gate's cell, items other than `DEVICE` without a port are warned and skipped | `kirima-negative-timing-limit` | 32, 30.5.1, 30.7, 31, 28.16 | P6 | approved 2026-12-06 ([M6 proposal](../notes/p6-sdf-proposal.md) sections 2 to 11); step 1 and the first part of step 2 implemented 2026-12-06 (module paths and timing checks; [execution record](../notes/p6-sdf-execution.md)); the checks whose delayed signals O14 solves with the second part of step 2 (2026-12-06); `DEVICE` and gates with step 3 (2026-12-06); interconnect delays at load points with step 4 (2026-12-06); several sources with step 5 (2026-12-06); load points on selects with P6 M8 step 2 (2026-12-06, [M8 proposal](../notes/p6-acceptance-proposal.md) section 4, approved 2026-12-06; [record](../notes/p6-acceptance-execution.md)); inout load points, items reaching the load points inside, sources down the hierarchy, loads up the hierarchy and sources that are no output or inout port amended and implemented 2026-12-15 (#219, #220, #221, #223; approved 2026-12-15) |

### 6.16 P: files and display

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| P1 | Formats of `$display` as the tables of the standard | — | 21.2.1 | P1 | in force (SYSTEM_TASKS.md 3) |
| P2 | `$monitor` prints in Postponed when a value changed; only the last one called is active | — | 21.2.3 | P1 | in force (SYSTEM_TASKS.md 4) |
| P3 | SystemVerilog's output and DPI-C's `printf` share one standard output and keep their order | — | 21.3 | P1 | in force (SYSTEM_TASKS.md 2) |
| P3 | When output is written out, and an option that writes it out after every display task | `--autoflush` | 21.3 | P1 | approved 2026-10-19 (SYSTEM_TASKS.md 2; CLI.md 2.2) |
| P4 | `$readmemh` leaves words the file does not give unchanged | — | 21.4 | P1 | in force (SYSTEM_TASKS.md 7.1) |
| P4 | An address in the file outside the range is an error and reading stops; without a finish address the range ends at the highest address of the memory, and without a start address it begins at the lowest | — | 21.4 | P1 | in force (SYSTEM_TASKS.md 7.1); the range without a finish address approved 2026-10-19 |
| P4 | Run-time warnings for a range of the arguments that the memory does not hold, or a word count that does not match | `kirima-readmem-range`, `kirima-readmem-short` | 21.4 | P1 | approved 2026-10-19; an address in the file outside the range is the error of the row above, not this warning (clarified 2026-12-15, #146) |
| P5 | `$dumpvars` can only dump slots kept by the build; asking for others lists them | `kirima-dump-not-preserved` | 21.7 | P3 | later (P3) |
| P6 | Output to a descriptor that is not open (closed, never opened, x or z bits) writes nothing there, and input from one reads nothing (an mcd too; added 2026-10-21), with a run-time warning; `$fopen` with a type not in Table 21-6 returns 0 with a run-time warning | `kirima-file-not-open`, `kirima-fopen-mode` | 21.3.1 | P1 | approved 2026-10-20 (SYSTEM_TASKS.md 6.1) |

### 6.17 Q: determinism and parallelism

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| Q1 | Only static islands with no side effects run in parallel; processes with `$display`, DPI-C, random numbers or `$finish` run on the main thread in the default order | — | 4.5 | P6 | later (P6; RUNTIME_ABI.md 8) |
| Q2 | No container with an unset order is walked where it affects results | — | — | P1 | in force (CLAUDE.md; SIR_SPEC.md 1) |
| Q2 | The same input gives the same C++ (NFR-6), checked in CI by generating twice | — | — | P3 | later (P3; CODEGEN_SPEC.md "Rules of C++ generation") |
| Q3 | The kernel and generated code are built without `-ffast-math`, and with `-ffp-contract=off` so that no multiply and add are fused; math functions are left to libm (an exception to NFR-2) | `tools/check_release_flags.py` | 6.12 | P1 | approved 2026-10-19 (CLAUDE.md; CODEGEN_SPEC.md "Floating point") |

### 6.18 R: other items and UVM

| ID | Handling | Diagnostics and options | Clause | Phase | Status |
| --- | --- | --- | --- | --- | --- |
| R1 | `always_latch` as the standard says | — | 9.2.2.3 | P1 | in force (SCHEDULER_SPEC.md 6.2) |
| R1 | Warn when `always_comb` makes a latch, and when `always_latch` makes none | `kirima-latch-inferred`, `kirima-no-latch` | 9.2.2.3 | P1 | approved 2026-10-19 |
| R2 | `assign` and `deassign` are a layer below `force` | — | 10.6.1 | P1 | in force (SCHEDULER_SPEC.md 14) |
| R3 | Preprocessor expressions are left to slang | slang's diagnostics | 22.6 | P1 | in force (slang) |
| R4 | UVM's non-standard dependencies: DPI-C functions of kirimasim's own, `uvm_hdl_*` through the name table and `force`; `$psprintf` as `$sformatf`, with a warning | `kirima-nonstandard` | — | P5 | in force for the UVM foreign functions, which opt in with `--uvm-dpi` (CLI 2.2, RUNTIME_ABI 9.6); **Planned** for the warning: `$psprintf` runs as `$sformatf` without it, and `kirima-nonstandard` is not given yet |
| R5 | Mixed language versions are left to slang (`` `begin_keywords ``) | — | 22.14 | P1 | in force (CLI.md 2.1) |

A value written by `uvm_hdl_deposit` wakes processes as a write by `vpiNoDelay` does (M2; in force: VPI_SPEC.md, "Values, delay modes and scheduled events").

## 7. Options, reasons for ending and diagnostics

### 7.1 Options

The meaning, default and stage of each option are in CLI.md. None changes the result of a default run.

| Option | Items | Where | Status |
| --- | --- | --- | --- |
| `--max-scc-iter`, `--max-zero-delay`, `--max-slot-events`, `--max-steps` | A1, A6, A9, A14 | CLI.md 2.6 | in force |
| `--max-procs`, `--max-call-depth`, `--max-wall-time` | A5, A15, I8 | CLI.md 2.7 | approved 2026-10-19 |
| `--stop`, `--init-values`, `--cond-x`, `--bounds-check`, `--autoflush`, `--mintypmax`, `--report-pulses`, `--wave-glitches` | I6, E9, E1, E2, F7, P3, C5, D3 | CLI.md 2.2 | approved 2026-10-19 |
| `--max-hierarchy-depth`, `--max-generate-steps`, `--max-constexpr-depth`, `--max-constexpr-steps` (slang's) | A11, A12 | CLI.md 2.1 | approved 2026-10-19 |
| `--timing-checks` | O7, O8 | CLI.md 2.2 | approved 2026-12-05 |
| `--timing-violations` | O9 | CLI.md 2.2 | approved 2026-12-05 |
| `--negative-timing-checks` | O11, O14 | CLI.md 2.2 | approved 2026-12-06 |
| `--pulse-reject`, `--pulse-error`, `--pulse-style`, `--show-cancelled` | O15 | CLI.md 2.2 | approved 2026-12-06 |
| `--race-nba`, `--randomize-fail`, `--assert-incomplete` | B1, K5, L4 | CLI.md 2.3 (options of P3 and later) | approved 2026-10-19 (P2 and later) |

### 7.2 Reasons for ending

The reasons and exit codes are in SCHEDULER_SPEC.md 16.2 and CLI.md 5.

| Reason | Code | Items | Status |
| --- | --- | --- | --- |
| resource_limit | 6 | A5, A15 | approved 2026-10-19 |
| wall_time_limit | 4 | I8 | approved 2026-10-19 |
| fatal, error, zero_time_limit | 1, 2, 5 | A1, A6, A9, A13, A14, J2, O3 | in force |

### 7.3 Diagnostics

Names as in 4. The status of each follows its row in 6; the names themselves are fixed in M7.

| Kind | Names (items) |
| --- | --- |
| Elaboration error | `kirima-constraint-unsupported` (K4). Several writers of `always_comb` and the like, and several drivers of a `uwire`, are slang's (B4, E8) |
| Lint warning | `kirima-zero-delay-loop` (A1), `kirima-always-no-wait`, `kirima-always-no-wait-path` (A2), `kirima-empty-sensitivity` (A3), `kirima-const-wait` (A4), `kirima-comb-loop` (A6), `kirima-self-trigger` (A9), `kirima-shared-loop-var` (A10), `kirima-monitor-side-effect` (A13), `kirima-race-blocking` (B3, B6), `kirima-multi-write` (B4), `kirima-blk-nblk-mix` (B5), `kirima-comb-read-before-write` (B12), `kirima-comb-nba` (C7), `kirima-final-nba` (C8), `kirima-comb-dynamic-read` (D4), `kirima-casex` (E6), `kirima-const-out-of-range` (F7), `kirima-side-effect-in-index` (G2), `kirima-multi-side-effect` (G4), `kirima-fork-loop-var` (H2), `kirima-static-init-order` (J3), `kirima-never-match` (L6), `kirima-unconnected-drive-var` (N10), `kirima-delay-rounded-zero` (O2), `kirima-latch-inferred`, `kirima-no-latch` (R1), `kirima-nonstandard` (R4), `kirima-negative-timing-limit` (O11, O14), `kirima-pathpulse-ignored`, `kirima-pulse-style-redeclared` (O15), `kirima-directive-ignored` (O16), `kirima-uwire-not-merged` (N1) |
| Note | `kirima-comb-loop-unsplit` (A7), `kirima-const-wait` for `wait(0)` (A4), removed pulses (C5) |
| Run-time warning | `kirima-event-missed` (D8), `kirima-cond-x` (E1, E2), `kirima-out-of-range` (F7), `kirima-static-task-reentry` (H1), `kirima-randomize-failed` (K5), `kirima-delay-unknown`, `kirima-delay-negative` (O4), `kirima-readmem-range`, `kirima-readmem-short` (P4), `kirima-dump-not-preserved` (P5), `kirima-file-not-open`, `kirima-fopen-mode` (P6), `kirima-dist-argument` (K3), `kirima-dumpvars-late`, `kirima-dumpfile-late`, `kirima-dump-command-line` (D3), `kirima-timing-violation` (O9; printed as an error under `--timing-violations=fail`, CLI.md 2.2) |
| Run-time error | `kirima-readonly-write` (A13), `kirima-dpi-not-context` (M4), `kirima-dpi-task-wait` (M5), `kirima-null-deref` (J2), `kirima-time-overflow` (O3), `kirima-constraint-unknown`, `kirima-randomize-no-solver`, `kirima-randomize-size` (RANDOMIZE_SPEC.md; 2026-12-03), `kirima-assert-limit` (ASSERTION_COVERAGE_SPEC.md, "Sequences and properties") |
| Run-time fatal | `kirima-zero-time-loop` (A1, A9, A14), `kirima-comb-not-converged` (A6), `kirima-process-limit` (A5), `kirima-call-depth-limit` (A15) |

## 8. Test groups

Every choice of this document is fixed by tests of the suite. Where the standard does not set the result, the oracle `choice` marks kirimasim's choice (TEST_SUITE.md, approved 2026-10-19). Limits and diagnostics are checked by `:expected_exit:` and `:expected_stderr:`; once the IDs are fixed (M7), by the output of `--diag-format=json`. The generators that make these groups are named in TEST_SUITE.md, "What is added during P1".

| Group | Items | Source of expected values | Content | Phase |
| --- | --- | --- | --- | --- |
| zero_time | A1, A2, A4, A5, A6, A9, A14, A15 | spec (the reason for ending and the diagnostic) | `forever #0;`, `forever begin end`, an inverting combinational loop, an NBA that wakes itself, endless `join_none`, endless recursion | P1 |
| time0_order | B8, B9, B10, D2, J3 | choice | The falling edge of a reset with `initial` and `always` in either order, the initial value of a continuous assignment with a delay, static initializers that depend on each other | P1 |
| region_order | B1, B2, B11, C1, C2, C6 | choice, spec | Several NBAs at one time, the orders of the forms of `#0`, `$finish` at one time, no switch inside a statement | P1 |
| race_detect | B3, B6, D7, D8 | spec (that `--race-check` reports the race) | Races of blocking assignments, `->` and `@` at one time | P3 |
| sensitivity | A10, B12, D4, D5, D6 | spec | Reads inside functions, package variables, indices, read before write, the differences from `always @*` | P1 |
| delay | C3, C4, C5, O2, O4 | spec | Indices of intra-assignment delays, inertial delays and no cancelling, rounding to 0, delays with x | P1 |
| x_semantics | E1 to E4, E6, F3 to F7 | spec, iverilog | x in conditions, x of each operator, out of range, the power operator, rounding of reals | P1 |
| side_effect | G1 to G4 | spec, choice | Short-circuiting and null, `++` in an index, the order of arguments | P1 |
| lifetime | H1 to H6, I1 to I4 | spec | Calls of a static task at once, loop variables in `fork`, disable, cleaning up after kill, `wait fork` | P1, P5 |
| random | K1 to K8 | spec, choice | The same sequence for the same seed, random stability, `$random` against Annex N, contradictory constraints | P1, P5 |
| assertion | L1 to L17 | spec | When samples are taken, `disable iff`, unfinished attempts, vacuous successes, when vacuity is decided, assertion control, calls in match items, transition and default bins, bin values with x or z, ranges and transitions in value resolution, the bins of crosses, `stop()` of points and crosses, generated names, coverage results | P5 |
| vpi_dpi | M1 to M7, J7 | cocotb's tests, spec | When callbacks are called, delay modes, re-entry, `context`, the objects and delays of module paths and timing checks | P1, P5, P6 |
| output | P1 to P6 | iverilog, spec | Formats, `$monitor`, the order of output, `$readmemh` | P1 |
| determinism | Q1 to Q3 | checks in CI | Runs with different thread counts, two generations compared, floating-point flags | P1, P3, P6 |

## 9. Differences from the first proposal

This document's first proposal differed from the approved specifications in these four points. On 2026-10-19 a person chose for each what is written below.

1. **The order of evaluating static initializers (J3; SCHEDULER_SPEC.md 6.1 step 1).** The first proposal was the order of dependency (declaration order where there is none), with a warning and declaration order for a cycle. The approved rule is declaration order within a scope, packages and compilation units first in source order (SCHEDULER_SPEC.md 3, 6.1; SIR_SPEC.md 7.1). The standard sets no order among them (6.8, 10.5), and asks that a package be compiled before the scopes that read it (26.3). **Chosen on 2026-10-19: the approved rule.** Other simulators differ here too (Icarus Verilog 14.0 (devel) follows declaration order, Verilator 5.052 the order of dependency), so what matters is the warning the approved rule gives when an initial value may read a static variable before it is set (`kirima-static-init-order`; SCHEDULER_SPEC.md 3).
2. **An `always` with no timing control on any path (A2).** The first proposal made it an elaboration error. The approved rule runs it and stops it at `--max-steps` (SCHEDULER_SPEC.md 6.2, 16.2). The standard describes such an `always` as looping forever at one time, without making it illegal (9.2.2.1). **Chosen on 2026-10-19: the approved rule, with a lint warning.** The standard allows it, so it is not rejected (principle 1). It runs and stops at `--max-steps` as before (principle 7), and the lint warning `kirima-always-no-wait` tells of it at elaboration (principle 8).
3. **Writes by a function called from the arguments of `$monitor` or `$strobe` (A13).** The first proposal made every such write an error. The approved interpretation lets the function write its own arguments and its automatic and static variables (SCHEDULER_SPEC.md 2.2). The standard forbids writing nets and variables in the Postponed region (4.4.2.9). **Chosen on 2026-10-19: the approved interpretation.** Making every write an error would forbid calling a function that keeps its own work in its variables, which `$monitor` and `$strobe` allow (21.2.2, 21.2.3). The lint warning `kirima-monitor-side-effect` tells of a function with side effects there.
4. **An address out of range in `$readmemb` and `$readmemh` (P4).** The first proposal ignored it. The approved rule makes an address in the file outside the range given by the arguments an error that stops the reading (SYSTEM_TASKS.md 7.1). An address outside the memory's declared range when no range is given was set by neither. **Chosen on 2026-10-19: the approved rule, with the memory's bounds where the arguments give none.** Without a finish address the range ends at the highest address of the memory, and without a start address it begins at the lowest, so an address outside the memory is the same error (SYSTEM_TASKS.md 7.1). Icarus Verilog 14.0 (devel) does the same; Verilator 5.052 ends the run at an address or a word past the memory.

## 10. Not confirmed

- Which diagnostics of 7.3 the pinned slang already gives (4). To check: list slang's diagnostics in M7 and compare.
- Whether correct code ever gets `kirima-event-missed` (D8). To check: real designs and UVM test benches in P5.
- The clauses marked "not confirmed" in 6 (D10, H4, J4, J6, K5, L2, L5, N8). To check: read the clauses named in each row.
- The defaults of the limits (`--max-procs` and the others of CLI.md 2.6 and 2.7) on real designs. To check: Ibex, CVA6 and UVM examples in M6 and later (CLI.md 2.6).
- Whether putting `always` before `initial` at time 0 troubles real designs and UVM test benches. To check: the same runs.
- How a zero-delay `vpiInertialDelay` is queued (M2). To check: chapter 38 and cocotb's tests in P5.
- Whether a compatibility mode is ever wanted (principle 5). To check: users' requests in P6.

## 11. References

Public pages only. The standard's text is not copied; only clause numbers are given.

- Accellera, [IEEE 1800-2023 available through the IEEE GET Program](https://accellera.org/news/press-releases/394-accellera-announces-ieee-1800-2023-standard-available-through-ieee-get-program)
- Verilator: [Warnings](https://verilator.org/guide/latest/warnings.html), [Revision History](https://verilator.org/guide/latest/changes.html), [Input Languages](https://verilator.org/guide/latest/languages.html), [issue #1538 (UVM support)](https://github.com/verilator/verilator/issues/1538)
- Icarus Verilog: [iverilog manual page](https://manpages.ubuntu.com/manpages/noble/man1/iverilog.1.html), [vvp flags](https://steveicarus.github.io/iverilog/usage/vvp_flags.html)
- cocotb: [Timing Model](https://docs.cocotb.org/en/stable/timing_model.html), [Simulator Support](https://docs.cocotb.org/en/stable/simulator_support.html), issues [#448](https://github.com/cocotb/cocotb/issues/448), [#2178](https://github.com/cocotb/cocotb/issues/2178), [#4082](https://github.com/cocotb/cocotb/issues/4082)
- slang: [Command Line Reference](https://sv-lang.com/command-line-ref.html)
- A. Lööw, [The Simulation Semantics of Synthesisable Verilog](https://arxiv.org/abs/2502.19348) (arXiv 2502.19348)
