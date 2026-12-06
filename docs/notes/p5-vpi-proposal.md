# P5.6 proposal: the remaining VPI

[日本語](p5-vpi-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base: `main` with the approved VPI subsets of [VPI_SPEC](../spec/VPI_SPEC.md) (the P1 contract, whole-net writes, end of compilation, handle release and scope traversal, null-handle time queries, value parameters) and the cocotb comparison of 2026-12-04. Status: **approved 2026-12-05**, slice by slice, as the specifications took it in under the maintainer's standing approval of recommended options for P5 (2026-12-03, renewed for Claude Code on 2026-12-04): slices 1 to 3 in VPI_SPEC by `a4173c63`, `82e90299` and `825902da`, slice 3 clarified by `bfa7d210`; slice 4 is the acceptance runs. Written by Claude Code; each decision below was taken as recommended unless the maintainer said otherwise.

## Why

P5.6 is done when the VPI matrices pass with callbacks in every region they name, the cocotb tests give the same results as on Icarus Verilog 13.0 apart from recorded exclusions, the fixed 25 stay within the 10% triage rule with a VPI library loaded but idle, and the measurements are recorded ([plan](p5-plan.md#p5-6)). Today:

- **Callbacks.** Value change on whole variables and nets, `cbAfterDelay`, `cbNextSimTime`, `cbReadWriteSynch` (Post-NBA), `cbReadOnlySynch` (Postponed), start and end of simulation, and end of compilation run. `cbAtStartOfSimTime`, `cbNBASynch` and `cbAtEndOfSimTime` are rejected as unsupported reasons, and a value-change callback on an array element is rejected because its target is not a whole slot.
- **Writes in a read-only callback** set the reason that `vpi_chk_error` reports and also end the run with a run-time error (UNSPECIFIED_BEHAVIOR A13 asks for a call that fails).
- **Delay modes.** Inertial, transport and pure transport writes work on variables, but transport and pure transport are handled alike; `vpiReturnEvent` and `vpiCancelEvent` are not supported; a delayed write to a net, a write to a selected part of a net and a deposit on a net of a switch network are rejected.
- **Formats.** `vpiTimeVal`, `vpiStrengthVal` and the SystemVerilog formats of Annex M are not supported.
- **Objects.** Modules, named blocks, tasks, functions, generate scopes, parameters, nets, regs, integer and real variables and memories are reflected; iteration takes its kinds from a fixed `switch` in `vpi_iterate`; ports, ranges, part-selects and the SystemVerilog variable kinds are not reflected. `sv_vpi_user.h` names three constants.
- **Control.** `vpi_control` accepts `vpiStop` and `vpiFinish`; only `vpiFinish` is tested.
- **cocotb.** One test (`follow_clock`) at six settings and two seeds agrees with Icarus 13.0 on both tiers in the nightly jobs of Linux and macOS.
- **Fusion.** A design with a VPI library loaded declines fused islands at binding, whether or not the library observes anything (P4 pillars 2 and 3).

## What this proposal covers

The work items of the plan in four slices, each with its own matrix and record:

1. **Slice 1, callbacks and control (38.36, 4.4, 4.5, 38.4).**
   - `cbAtStartOfSimTime` in Pre-Active, `cbNBASynch` in Pre-NBA and `cbAtEndOfSimTime` in Pre-Postponed, with the errors of 38.36.2: a `cbAtStartOfSimTime` for the current time outside such a callback once the time slot has started, and a same-slot request from the read-only part. Each region runs as the reference algorithm of 4.5 places it: Pre-NBA each time the active part has run out and the NBA region is processed, Pre-Postponed once the active and reactive parts have run out, and again if a callback there makes events.
   - A value-change callback on an element of an unpacked array, called when that element changes, not when another element does.
   - A write in a read-only callback fails, as A13 says: the call returns without writing, `vpi_chk_error` gives the reason, and the run goes on.
   - `vpi_control(vpiStop)` does what `$stop` does, so that `--stop` decides both, and `vpi_control(vpiFinish)` what `$finish` does, with their diagnostics.
   - A value-change callback raised by a write inside another callback keeps the P1 contract's order (decision 1).
2. **Slice 2, values and writes (38.15, 38.34, M2, J7).**
   - Every value format of 38.15 and Annex M for the objects kirimasim reflects: `vpiTimeVal` for `time` variables, `vpiStrengthVal` for scalar nets (the strength of 28.11, read only), `vpiShortIntVal`, `vpiLongIntVal`, `vpiShortRealVal`, `vpiRawTwoStateVal` and `vpiRawFourStateVal`.
   - The delay modes of 38.34 on variables and nets: `vpiInertialDelay` removes every scheduled event of the object first, `vpiTransportDelay` removes those later than the new one, `vpiPureTransportDelay` removes none; `vpiReturnEvent` returns a `vpiSchedEvent` handle whose `vpiScheduled` property says whether it is still pending, and `vpiCancelEvent` on that handle cancels it. A string written with a delay honours the delay mode (J7).
   - A write to a bit-select or a part-select of a net, with no delay or with a delay, as a deposit on those bits of the net's value (the existing whole-net rules, applied to a range of bits).
3. **Slice 3, objects and iteration (37, Annex M; P8 preparation 5a).**
   - Iteration from a table of (parent kind, relation) to the kinds it yields, which replaces the fixed list, so that later kinds add rows, not branches.
   - Ports: `vpiPort` from a module, with `vpiDirection`, `vpiName`, `vpiSize`, `vpiPortIndex`, and `vpiLowConn` and `vpiHighConn` to the connected net or variable when the connection is a reflected object.
   - Ranges: `vpiRange` iteration and `vpiLeftRange` and `vpiRightRange` on vectors, memories and arrays, as constant objects whose value `vpi_get_value` reads.
   - Part-selects: `vpiPartSelect` objects from `vpi_handle_by_multi_index` and from the `vpiParent` of a bit-select, readable and writable as bits of their parent.
   - The SystemVerilog variable kinds of Annex M for the types the reflection already stores: `vpiIntVar`, `vpiShortIntVar`, `vpiLongIntVar`, `vpiByteVar`, `vpiBitVar`, `vpiLogicVar`, `vpiEnumVar`, `vpiStringVar`, `vpiTimeVar`, and unpacked arrays of them as `vpiArrayVar`; and interface instances and packages as scopes. Which of these cocotb and UVM reach is checked first (cocotb's source is BSD and may be read); the kinds that neither reaches move outside P5.
   - `sv_vpi_user.h` with the constants of the kinds, relations, properties and formats above, written anew from the standard and checked with probes, as `vpi_user.h` was.
4. **Slice 4, acceptance and measurements.**
   - cocotb tests written anew over the mechanisms of P8 preparation 5e: clock and reset, edges and timers, reads and writes of nets and variables, arrays and packed selects, parameters, `force` and `release`, and the read-write, read-only and next-time triggers. Each test runs on Icarus 13.0 and on both kirimasim tiers from source and saved SIR in the nightly jobs; a case where Icarus disagrees with the standard is excluded with its reason.
   - UVM's access to the design: the remaining force fixture of kirimasim-uvm-tests, and `uvm_hdl_deposit` waking processes as `vpiNoDelay` does (R4).
   - The measurements of the plan: callbacks per second (the record of 2026-12-04, linked from BENCHMARKS), and the fixed 25 with an idle library against the same build without one (decision 6).

**Outside P5 (recorded in the exit record):** the statement, force, assign, disable, class-object, size-change, frame and thread callbacks of 38.36.1 (`cbStmt` to `cbEndOfObject`); the action and save/restart callbacks of 38.36.3 other than start, end and end of compilation; `vpi_get_delays`, `vpi_put_delays`, `vpi_get_data`, `vpi_put_data` and timing checks; class objects, queues, dynamic and associative arrays through VPI; the assertion and coverage interfaces of clauses 39 and 40; typespecs, which P8 M2 takes with its other objects without storage (decision 4); one elaboration shared with introspection, P8 preparation 5b (decision 5); and deposits on a net inside a switch network, which need a strength for a value with no driver that the physical-network contract does not define.

## The design

**Regions.** The kernel already has the regions Pre-NBA and Pre-Postponed (`Region::PreNba`, `Region::PrePostponed`) and runs Pre-Postponed when the active and reactive parts are empty. `cbNBASynch` and `cbAtEndOfSimTime` are scheduled into them through `Scheduler::vpiSchedule`, the entry of the existing time callbacks; `cbAtStartOfSimTime` goes to Pre-Active as `cbAfterDelay` does. The only new state is a flag that says a `cbAtStartOfSimTime` callback is running, for the error and the repeat of 38.36.2.

**Element callbacks.** A value-change registration on an element keeps the slot, the element's offset and its last value; a change of the slot compares only that element. The subscription lists of slots stay as they are.

**Read-only writes.** `Vpi::Impl::write` checks the read-only part before any write, as now, but fails the call (`fail`) instead of raising the run-time error (`runtimeFailure`). The scheduler's own guard (`Scheduler::vpiSchedule` in Postponed) stays for writes from any other path.

**Scheduled events.** A delayed write becomes a scheduler event that carries the object, the value and a serial number; `vpiReturnEvent` returns a handle to that serial. Inertial and transport cancellation walk the object's pending writes, kept per object in time order; pure transport adds without removing. A net write applies through the existing whole-net deposit at its time, limited to the selected bits.

**Objects.** The reflection that `front` builds (`Lowerer::buildForeignReflection`, the `ForeignObject` rows of SIR) records each object's name, scope, slot, packed range, scalar flag and, for a parameter, its constant. Slice 3 adds what the new objects need: the declared kind of a variable, its unpacked ranges, and rows for ports with their direction and connection. The host adds their kinds to its object table and the rows of the iteration table. No run-time storage is added for objects that have none.

## SIR

The foreign reflection rows that saved SIR carries when VPI is enabled (SIR_SPEC, the named foreign object rows) gain optional fields for the declared variable kind and the unpacked ranges, and a new row kind for ports. As with the parameter fields added on 2026-12-04, older format-1 rows without them keep their meaning, and the verifier checks the new fields. The instructions do not change.

## Tests and the oracle

- **The oracle.** The standard, through C fixtures whose expected calls and orders are written from 4.4, 4.5 and clause 38, as the existing VPI fixtures are, and through the reference probes of Icarus 13.0 where the standard leaves a choice (the time of the time callbacks, decision 3).
- **The callback matrix.** Callback reason × place of registration (start of simulation, another callback of each region, a system task) × delay (0, 1, more) × writes in the callback (none, no-delay, delayed), checking the order of calls against the reference algorithm, on both tiers, from source and saved SIR.
- **The value matrix.** Format × object kind × direction (get, put with each delay mode) × value class (0/1, x/z, wide, signed), checked against `valsem`'s conversions and against Icarus 13.0 where it supports the format.
- **The object matrix.** Relation × parent kind, checked against the declarations of generated designs.
- **cocotb.** The tests of slice 4, in the existing comparison runner.
- **Mutants** for each rule above.

## Measurements

Callbacks per second for value change and each time reason, on both tiers; and the fixed 25 with an idle VPI library against the same build without it. If a design is more than 10% slower with the idle library, the fusion decline at binding is narrowed to designs where the library registers a value-change callback, forces, or writes through a handle on an island's slot, and that change goes in its own commit with its own measurement.

## Specifications to amend

SIR_SPEC (the new fields and the port rows of the foreign reflection); VPI_SPEC (a section for the remainder: the callback reasons and their regions, element callbacks, read-only writes, delay modes and scheduled events, formats, objects and iteration, `sv_vpi_user.h`); SCHEDULER_SPEC 7, 17.2 and 19 (the new regions, and `cbReadWriteSynch` confirmed by the cocotb tests); CLI.md (`--stop` also governs `vpi_control(vpiStop)`); UNSPECIFIED_BEHAVIOR A13, J7, M1, M2 and M3 marked in force; CHANGELOG, the user and reference manuals and the FAQ's cocotb answer.

## Decisions

1. **A callback raised by a write inside a callback.** The approved P1 contract calls value-change subscribers synchronously, before `vpi_put_value` returns, as Icarus does in its reference probe; UNSPECIFIED_BEHAVIOR M3, written before that contract, says such a callback is queued until the present one returns. Recommended: keep the contract, so that tests written for Icarus see the same order, and amend M3 to say so (time callbacks registered inside a callback are queued in their region, as now). Alternative: queue value-change callbacks as M3 says, which changes approved behaviour and existing expectations.
2. **A write in a read-only callback.** Recommended: the call fails, `vpi_chk_error` gives the reason, and the run continues, as A13 says. The unit test that expects the run-time error changes in its own commit, with the reason and the clause (38.36.2).
3. **The time of the time callbacks.** 38.36.2 lets the time fields give either the time at which the callback is wanted or the delay before it, without saying which applies to which reason. A probe of Icarus Verilog 13.0 on 2026-12-05 (kept with slice 1's tests) read the time of `cbAtStartOfSimTime` and `cbAtEndOfSimTime` as an absolute time and that of `cbAfterDelay`, `cbReadWriteSynch` and `cbReadOnlySynch` as a delay; it rejected `cbNBASynch` as an unsupported reason, and a `cbAtStartOfSimTime` placed for the current time from a `cbAfterDelay` was neither called nor rejected. Recommended: the same readings, with an absolute time for `cbAtStartOfSimTime` (the clause describes it by a time queue) and `cbAtEndOfSimTime`, and a delay for the other three and for `cbNBASynch`, which Table 4-1 places beside `cbReadWriteSynch`. An absolute time before the current time is an error, and a `cbAtStartOfSimTime` for the current time is the zero-delay case of 38.36.2.
4. **Static objects (plan decision 14: whichever of P5.6 and P8 M2 starts first).** P5.6 starts first. Recommended: P5.6 adds the table-driven iteration, ports, ranges and part-selects that cocotb and UVM reach; typespecs, which only introspection needs today, stay for P8 M2 on the same table.
5. **One elaboration (P8 preparation 5b).** It needs a library of model types in `CLAUDE.md`'s dependency table, which the P8 plan, not yet approved, proposes. Recommended: move it to P8 M1b and record it in the exit record.
6. **Fusion with an idle library.** Recommended: measure first, and narrow the decline at binding only if the 10% rule is broken, as in "Measurements".
7. **cocotb's makefile.** Plan decision 13 keeps the comparison runner in kirimasim. Recommended: P5 proposes no makefile to cocotb; the runner stays as it is.

## Approvals this note needs

The decisions above, taken as recommended under the standing approval unless the maintainer says otherwise. Each slice amends `docs/spec/` in its own commit before its implementation, with an `Approved-by` trailer.
