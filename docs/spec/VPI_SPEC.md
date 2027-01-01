# VPI_SPEC: VPI

[日本語](VPI_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** [VPI](../GLOSSARY.md#vpi) lets a C plugin inspect and affect
simulation through registered calls and callbacks; start with the [plugin
workflow](../USER_MANUAL.md#use-a-c-plugin-through-vpi) for the executable subset.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; old P4→P5 and old P5→P6 ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

**Phase scope amendment (approved 2026-10-23):** [P1_SCOPE](P1_SCOPE.md)
advances the Icarus-required subset of later-phase or out-of-scope work into
P1. Existing semantic rules remain; missing details need review before code.
Phase labels below describe the original plan, subject to this amendment.

Priority: P1 for the Icarus-required subset; P5 for the remainder.
Status: **first execution contract approved (2026-11-01)**.

The maintainer approved [sections 1–6 of the P1 VPI contract](../notes/vpi-p1-proposal.md).
They are the operative detailed amendment to this document, CLI 2,
SCHEDULER_SPEC 7/17 and RUNTIME_ABI 9.6. Implementation status and the
finite reference inventory are separate from approval.

**Variable release-result correction (2026-11-03):** `vpiReleaseFlag` fills
non-null `value_p` with the released object value (38.34), using the existing
read conversion and owned buffers. Rejected writes preserve caller output.
[Implementation and checks](../notes/vpi-release-results.md).

**Numeric strings given to `vpi_put_value` (added 2026-11-12, approved):** a
string of `vpiBinStrVal`, `vpiOctStrVal`, `vpiDecStrVal` or `vpiHexStrVal` is
the whole number. Every character belongs to the format: a digit of the radix,
`x`, `z`, `?` or `_`, and for a decimal number a sign in front. A string with
any other character, or with none, is invalid: the call sets the error and the
object keeps its value. (Before, the digits ahead of the first bad character
were taken.)

## The VPI functions supported

The approved first host API, explicit `--vpi=<file>` loading, startup and
system task/function registration follow contract sections 2–3. Unsupported
API forms remain diagnosed; this subset does not establish full VPI parity.

### Calls from registered applications (36.3.2, 36.4, 37.3.5, 37.42)

**Registration and call data (37.42, 38.8, 38.12, 38.14, 38.33).** `vpi_get_systf_info` copies the registered name, kind, function type, entry points and registration data into the application's record. Use the registration or its user-defined call handle. `vpi_iterate(vpiUserSystf, NULL)` lists the registered routines in registration order. `vpi_get(vpiUserDefn, call)` is true for these calls. `vpi_get_cb_info` copies a simulation callback's registration. The time and value descriptors returned by the query live until the next callback query in this Context. The value descriptor gives the requested format. `vpiFuncType` gives the type of the function of a `vpiFuncCall` and a `vpiSysFuncCall`: that of the registration for a user-defined system function, and that of the result for the others. A method call has `vpiUserDefn`, 1 for a method that a class declares and 0 for a built-in one. `vpiUserSystf` and `vpi_get_systf_info` work on every call of a registered routine in the object model, such as an argument, not only on the running one (amended 2026-12-27). Its registration and the associated call sites are linked by `vpiUserSystf` and `vpiSysTfCall`. `vpi_handle(vpiCallback, object)` gives the first live callback of a signal, a terminal, another expression, a statement or a time queue, in the order of registration, and NULL without one; `vpi_iterate` gives all of them. A null parent gives the callbacks that neither an object nor a time in the queue leads to (37.80; amended 2026-12-27). The type of a registration handle is `vpiUserSystf` for a system routine and `vpiCallback` for a callback. A query does not execute an argument or invoke a callback.

Each elaborated system call site starts with a null application pointer. `vpi_put_userdata` stores or clears it and returns 1 on success. `vpi_get_userdata` reads it. Calls to the same site share it across `compiletf` and `calltf`. Other sites and Contexts have separate storage. The application owns the pointed-to data. An invalid handle sets a VPI error and returns 0 or NULL as appropriate. Reset and restart remain outside this subset.

After refusing a system task or function registration at startup, elaborate any source inputs with the declarations accepted so far and report source diagnostics as well. Preserve the registration error and exit code 2. Do not run end-of-compilation callbacks or simulation. This extra elaboration does not apply to a library load failure, missing startup symbol, resource exhaustion or saved SIR.

The following rules supersede the corresponding choices in sections 2
and 3 of the P1 VPI proposal. Registration may override a built-in system
task or function, including signedness conversions, but never a timing
check. A duplicate application registration is still an error. The
registered signature determines the result type and width.
A `vpiTimeFunc` result is a 64-bit unsigned four-state value (Table 6-8, 38.37.1, Annex K).

Calling the application does not by itself evaluate actual arguments.
A request for an expression's value evaluates it once per request in
the live calling activation, including its side effects. An unused
expression has no effects. Metadata queries do not evaluate expressions.
A parameter, system function call, operation or string literal retains
its own object kind and, for a literal, its constant kind. A select with
an effectful index is not writable. A property of an object and an element of
a dynamic array, a queue or an associative array, such as `o.n`, `q[i]` or
`m["a"].n`, are that object and take writes when the variable that the source
begins with is static. Behind an automatic variable or in a method they are
variables of their type that can be read and not written, as an automatic
string is. A dynamic array, queue or associative array there has its elements
during the call, and these are not written either (amended 2026-12-25). The
value of a string
is its text (`vpiStringVal`), and other formats fail with a reason. An argument
left out of the call is a `vpiOperation` with the operator `vpiNullOp`, and
`null` a `vpiConstant` of the type `vpiNullConst` (37.42, detail 8); neither
has a value (amended 2026-12-24). These rules apply to source and
saved designs in both tiers. Unsupported argument forms require a
positioned unsupported diagnostic. [SIR_SPEC](SIR_SPEC.md#vpi-argument-evaluation-364-3735-3742) defines the approved representation. The [implementation](https://github.com/kurochan001/kirimasim/commit/2b9be11277c4) is on `main` after 0.6.2.

## Objects

The approved declaration-preservation rule also applies to supported whole
automatic integral arguments. Their [argument declaration implementation](../notes/vpi-argument-declarations.md)
keeps bounds and scalar/vector metadata without granting new access permissions
or adding transient storage to global reflection. Captured bit/parent views keep
the original activation and reject expired access, including frame reuse.

Static reflection, argument-time values and writable bindings, conversions,
Context ownership, handle/iterator lifetimes and errors follow sections 3–5.
The [whole-net amendment](../notes/vpi-net-write-execution.md) connects writes to the physical net's capabilities. [Delay modes and net bits](#values-delay-modes-and-scheduled-events-p56-slice-2) cover immediate and delayed deposits on writable whole nets and on their `vpiNetBit` handles from `vpi_handle_by_index`. [Parts of nets, elements and strengths](#parts-of-nets-elements-and-strengths) has the writes to other parts, and force and release of them. Passive deposits remain outside this subset.

## Callbacks and their regions

Sections 4–5 preserve the existing scheduler's timing callback regions and
specify synchronous value-change reentry, registration snapshots, cancellation
and teardown. The existing single guarded current-Context pointer exception
applies, with the concrete allowlist entry approved by section 5.

Acceptance requires the source, lifetime, malformed-input, compiled-control
and configuration checks in section 6. The [reference inventory](../notes/vpi-reference-inventory.md)
remains availability evidence rather than native implementation evidence.

Implementation status: the [first tier-1 execution subset](../notes/vpi-execution.md)
is connected. See the [validation record](../notes/vpi-validation.md) and explicit
unsupported API/object boundaries.

**Whole-net write amendment (approved 2026-11-03):** [net-write contract sections 1–8](../notes/vpi-net-write-proposal.md) govern immediate point-net deposits and whole-net force/release through verified physical capabilities. They override the initial contract's net-write rejection within that subset. The [native subset is implemented](../notes/vpi-net-write-execution.md). The direct 2023 edition audit remains unconfirmed. The exact one-assertion/two-case physical-origin count migration was separately approved and applied; all other expectation-migration rules remain.

**Held net-write amendment (approved 2026-12-05):** a net that one driver or none writes, with no pull or supply of its own and not on the strength network, takes VPI deposits, force and release through the held storage that HDL `force` uses (SCHEDULER_SPEC 14), instead of being moved onto the strength network whenever a VPI or DPI-C library may reach it. Sections 3 and 4 of the net-write contract keep their meaning: a deposit replaces the bits it names until a driver's write changes a bit of the net, and then the net shows its driver's value; an identical write keeps it; a force takes precedence and clears the deposits under it; release shows the driver's value at once. Such a net reads as strong, and z as highz, as before. Nets that the strength network carries (bits that several drivers share, pulls and supplies, drive strengths, switches, module paths) keep the contract's path. The reason: moving every net onto the strength network made the fixed 25 up to 49 times slower with an idle VPI library loaded (P5.6 "Done when"; BENCHMARKS, "VPI after P5.6").

### End of compilation

After successful elaboration, the host makes its reflected objects available, runs each registered system call site's `compiletf`, then delivers `cbEndOfCompile` once per live registration in registration order. At this point the callback can discover static objects and register callbacks for later simulation phases. A retained static object handle continues to designate that object during a simulation in the same Context.

Source input, saved SIR and the two execution tiers use the same boundary. Successful VPI-enabled compile-only commands, including source parsing and SIR dumping, reach it and then return. A failed elaboration or call-site check returns before the boundary. The host rejects a new `cbEndOfCompile` registration once delivery has started. Removing a pending registration suppresses its call. Each Context owns its registrations and records this boundary once. IEEE 1800-2023, clauses 37 and 38.

### Releasing handles and traversing reflected scopes

A system call argument that denotes a reflected module or generate scope yields the scope handle through `vpiArgument`. It has no data value. In the same way a whole static array, structure, string, event, class variable, virtual interface or `chandle` gives the object of its declaration (amended 2026-12-24 and 2026-12-27); a whole array or structure of an automatic variable is unsupported. Primitive arguments remain unsupported.

**Object identity (37.2.2, 38.3).** `vpi_compare_objects` returns 1 for
two live references to the same existing object in the active Context.
A variable or net is identified by its storage, unpacked element and
remaining rank, and selected bits. A call argument uses its current
binding. A captured automatic view uses its original activation.
A missing selection or expired activation compares false, including
against itself. Comparison does not evaluate an expression or require
write access. Ranges and bound constants keep their owner and dimension
or relationship. Other reflected objects retain their individual
identity. Invalid or released handles return 0 with a VPI error.

**Indexed and enclosing objects (37.10, 38.19, 38.20).**
`vpi_handle_by_multi_index` applies the same selections as
`vpi_handle_by_index` in declaration order from the left, optionally
ending with a bit index. An empty list, a missing list or an invalid
selection gives a null handle. For the reflected module hierarchy,
`vpi_handle(vpiModule, object)` follows the enclosing scopes to the
nearest containing module, or returns null if there is none.

`vpi_release_handle` returns 1 when the active Context accepts a live handle and 0 on failure. The legacy spelling `vpi_free_object` performs the same operation. Explicit release and a scan past the end of an iterator release its member list. Releasing a reference to a static object leaves independently obtained references and registered callbacks usable. Removing a callback uses `vpi_remove_cb`. See IEEE 1800-2023 clauses 37.2.2, 38.38 and C.2.4.

The public `sv_vpi_user.h` includes `vpi_user.h`. Its initial SystemVerilog names are `vpiLogicVar` and `vpiLogicNet` for the corresponding register and net kinds, and `vpiInstance` for an instance relationship. Root instance iteration returns the reflected top-level modules and then the packages. Instance iteration from a module or generate scope visits its immediate reflected module instances. A one-to-one instance query on a reflected value returns its containing module through intervening named scopes. `vpiVariables` iteration from a reflected scope returns its direct register, integer, real and variable-memory declarations. Iteration uses the existing declaration order. See clauses 36.12.1, 37.10 and 37.12 and annexes K and M.

With a NULL handle, `vpi_get(vpiTimeUnit, NULL)` and `vpi_get(vpiTimePrecision, NULL)` both return the base-10 exponent of the simulation tick in seconds. This is the finest precision of the instantiated design. A module handle continues to report that module's unit and precision. IEEE 1800-2023 37 (module properties) and 38.6.

### Elaborated value parameters

With VPI reflection enabled, a module or generate scope exposes its directly declared integral, real and string value parameters and localparams. A plugin can look them up by name or iterate over `vpiParameter`. `vpi_get_value` reads the effective value, including overrides and dependent localparam expressions, at end of compilation and during simulation. Integral reads preserve their width, signedness, X and Z. Real and string reads support `vpiRealVal` and `vpiStringVal` respectively. `vpiLocalParam` reports whether the declaration is local. A write, deposit, force or release on a parameter reports an error. IEEE 1800-2023 37.28 and clause 38.

### Time callbacks in every region, read-only writes and control (P5.6 slice 1)

*Approved 2026-12-05 under the maintainer's standing approval of recommended options for P5 ([P5.6 proposal](../notes/p5-vpi-proposal.md), decisions 1 to 3).*

**Reasons and regions.** Besides the reasons above, `vpi_register_cb` accepts `cbAtStartOfSimTime` (Pre-Active), `cbNBASynch` (Pre-NBA) and `cbAtEndOfSimTime` (Pre-Postponed). Each is called once and then retired, as the other time callbacks are. IEEE 1800-2023 4.4, 4.5 and 38.36.2.

**Their times.** The time of `cbAtStartOfSimTime` and `cbAtEndOfSimTime` is an absolute simulation time. The time of `cbAfterDelay`, `cbReadWriteSynch`, `cbReadOnlySynch` and `cbNBASynch` is a delay from the current time. Both are read in `vpiSimTime` ticks or in `vpiScaledRealTime` units of the callback object's module, or of the finest precision without an object; `vpiSuppressTime` and a NULL time are errors, as before.

**Where they run.** Pre-NBA callbacks run when the Active and Inactive regions of the active part are empty, before the events of the NBA region become active. A `cbNBASynch` with delay 0 registered after that point of the time slot makes the active part run again and is called at its next such point, in the same time slot. Pre-Postponed callbacks run once the active and reactive parts are empty; a write or an event that one of them makes runs another iteration of the time slot before the read-only part.

**Errors.** The registration fails, returns NULL and sets the reason that `vpi_chk_error` reports, and no callback is made, for: an absolute time earlier than the current time; a `cbAtStartOfSimTime` for the current time once the time slot has started, unless it is registered inside a `cbAtStartOfSimTime` callback; and any time callback for the current time registered in the read-only part of the time slot. A `cbAtStartOfSimTime` for the current time registered inside a `cbAtStartOfSimTime` callback is called in the same Pre-Active region, after the callbacks already there. Registered before the time slot starts (for example in `cbStartOfSimulation` or `cbEndOfCompile`), a callback for time 0 runs in that time slot.

**Element callbacks.** A `cbValueChange` whose object is an element of an unpacked array, obtained through `vpi_handle_by_index` or `vpiMemoryWord` iteration, is called when that element's value changes, with that element's value. A change of another element does not call it. On a class variable the callback comes when it holds another object. The value cannot be obtained, so `value` is NULL in the call, whatever the format of the registration (38.36.1; amended 2026-12-24).

**Callbacks raised inside callbacks.** A write inside a callback calls the value-change callbacks of the objects it changes before `vpi_put_value` returns, as the P1 contract specifies. A time callback registered inside a callback waits for its region.

**Writes in the read-only part.** `vpi_put_value` with any flag, including `vpiForceFlag` and `vpiReleaseFlag`, called in the read-only part of a time slot (a `cbReadOnlySynch` callback, or a system task or function called there) fails: it returns NULL, writes and schedules nothing, and `vpi_chk_error` reports a `vpiError` with the reason. The run continues, and its exit code does not change. This replaces the run-time error that such a write raised before. Setting the value that a system function called there returns (`vpi_put_value` on its call handle) is not a write to the design and works as before (clarified 2026-12-05).

**Simulation control.** `vpi_control(vpiStop, level)` does what `$stop(level)` does and `vpi_control(vpiFinish, level)` what `$finish(level)` does, with the same diagnostics at the end of the run (the end reason, and the statistics at level 2), and `--stop` decides both stops (CLI.md 2). The line naming the source line of the call, which `$stop` and `$finish` print at levels 1 and 2, has no counterpart: a VPI call has no source line (clarified 2026-12-05). Where `$stop` or `vpi_control(vpiStop)` suspends the run (`--stop=suspend`), the callbacks of `cbEnterInteractive` are called before the wait and those of `cbExitInteractive` after it, with `obj` NULL (38.36.3). A `vpiStop` that the application asks for meanwhile does nothing more, and a `vpiFinish` ends the run without the wait, or after it. With any other `--stop` the two can be registered and are never called (added 2026-12-28 under the maintainer's standing approval, #233). During simulation `vpiSetInteractiveScope` selects a named scope of the design for the current Context: an instance, a generate block, a named block, a task, a function, a class, a package or a clocking block. Each request that succeeds calls the callbacks of `cbInteractiveScopeChange` with a handle of the scope in `obj`, also when it is the scope that was selected before (38.36.3; amended 2026-12-27). Successful requests return 1. During compilation, with an invalid scope or with an unsupported operation, the call returns 0 and sets the reason. IEEE 1800-2023 38.4 and 20.2.

### Values, delay modes and scheduled events (P5.6 slice 2)

*Approved 2026-12-05 under the maintainer's standing approval of recommended options for P5 ([P5.6 proposal](../notes/p5-vpi-proposal.md), slice 2). Where this section and the proposal differ, this section holds.*

**Time values.** `vpi_get_value` with `vpiTimeVal` reads an integral object of at most 64 bits as a `vpiSimTime` time: `high` and `low` hold the upper and lower 32 bits of its value, read unsigned, with x and z bits as 0, as `vpiIntVal` reads them. `vpi_put_value` with `vpiTimeVal` takes a `vpiSimTime` time and writes the 64-bit number, cut to the object's width. A real object, an object wider than 64 bits, or a time of another type fails with a reason. IEEE 1800-2023 38.15 and 38.34. Icarus Verilog 13.0 stops with an internal error on this format (probe of 2026-12-05), so the rule comes from the standard alone. `vpiObjTypeVal` gives `vpiTimeVal` for `time` variables once the reflection records the declared kind (slice 3).

**Strength values.** `vpi_get_value` with `vpiStrengthVal` gives one `s_vpi_strengthval` per bit, the least significant bit first, in storage the host owns until the next call. For a net, `logic` is the bit's four-state value (`vpi0`, `vpi1`, `vpiX`, `vpiZ`; never `vpiH` or `vpiL`); `s0` is the strength of the 0 end of the bit's strength range when the range reaches 0, and `s1` the strength of its 1 end when the range reaches 1, each as one of the codes `vpiSupplyDrive` to `vpiHiZ`; an end at highz gives `vpiHiZ`, and a side the range does not reach gives 0. A variable reads as strong. Icarus Verilog 13.0 gives the same readings on the cases of the probe of 2026-12-05 (St0, St1, HiZ, We0, Pu1, Su1, StX, `35X`, StL, PuH, WeX). [Writing](#parts-of-nets-elements-and-strengths) with `vpiStrengthVal` is for scalars, and on a vector it fails with a reason (38.34; amended 2026-12-25). A `cbValueChange` with `vpiStrengthVal` is registered only on a scalar object, and on a net it is called whenever the strength changes, with or without a change of value (38.36.1); on a vector the registration fails. A `cbValueChange` of any other format is called only when the value changes; Icarus Verilog 13.0 also calls it on a change of strength alone (probe of 2026-12-05).

**Formats of the array routines.** `vpiShortIntVal`, `vpiLongIntVal`, `vpiShortRealVal`, `vpiRawTwoStateVal` and `vpiRawFourStateVal` are formats of `vpi_get_value_array` and `vpi_put_value_array` (38.16, 38.35), not of `vpi_get_value`; the proposal listed them by mistake. The five formats fail as unsupported in `vpi_get_value` and `vpi_put_value`.

`vpi_user.h` defines `PLI_UBYTE8`, `PLI_INT16`, `PLI_UINT16`, the array descriptor `s_vpi_arrayvalue` and its pointer type `p_vpi_arrayvalue`, and the array flags `vpiUserAllocFlag`, `vpiOneValue` and `vpiPropagateOff` (38.16, 38.35, K.2). Guard the shared integer types with `PLI_TYPES` and the 64-bit types with `SVPI_TYPES`. The public type of `vpiHandle` is `PLI_UINT32*` as in K.2. It remains an opaque handle. Plugins must not dereference it.

**Contiguous array transfers (38.16, 38.35).** For a static unpacked array exposed through VPI, supply one starting index per remaining unpacked dimension. Advance from each declared left bound toward its right bound, changing the rightmost index fastest. The section must contain at least one element and fit in the array. Validate its range, element type, format, flags and storage before transferring any elements.

- `vpi_get_value_array` reads variable or net arrays. Its buffer belongs to the Context and may be reused on the next array read. With `vpiUserAllocFlag` the caller supplies a buffer large enough for the requested elements. On error the result pointer becomes null and `vpi_chk_error` reports the error.
- `vpi_put_value_array` updates writable arrays immediately, of nets by deposits. It accepts the default flags (zero), `vpiNoDelay`, `vpiOneValue`, which repeats the first input element, and `vpiPropagateOff` for arrays of variables ([details](#parts-of-nets-elements-and-strengths); amended 2026-12-25). In a read-only simulation region it fails before any update.
- Each integral element takes one group of `ceil(width / 32)` A/B pairs for `vpiVectorVal`. In raw format each group has `ceil(width / 8)` bytes in increasing significance. `vpiRawFourStateVal` places the B group after the A group of each element. `vpiRawTwoStateVal` transfers A only. Raw writes to two-state elements ignore B.
- Use `vpiIntVal` for integral elements up to 32 bits (map X and Z bits to zero on read), `vpiShortIntVal` for `byte` or `shortint`, `vpiLongIntVal` for `byte`, `shortint` or `longint`, `vpiTimeVal` for `time`, `vpiRealVal` for `real` and `vpiShortRealVal` for `shortreal`. Use `vpiSimTime` for time inputs. Each value occupies one entry in the corresponding typed buffer.

**Console and file channels (38.5, 38.24–30, 38.41).** `vpi_printf` and `vpi_vprintf` write to the active Context's output. `vpi_flush` flushes it. When a log captures that output, it sees the same writes. The application can pass an active argument list to either `vprintf` routine. Printed lengths count bytes once across all selected channels. A formatting or write failure returns `EOF`. A flush returns zero on success and a nonzero value on failure.

`vpi_mcd_open` shares the Context's file table with `$fopen`. It reuses a channel already open under the supplied name, or opens a new multichannel descriptor for writing. It returns zero on failure. `vpi_mcd_name` borrows the original name of one open channel or file descriptor until the next name query. A closed channel or multiple channels give NULL. `vpi_mcd_printf` and `vpi_mcd_vprintf` accept channel masks including bit zero for standard output. They reject file descriptors. `vpi_mcd_flush` flushes the selected channels. `vpi_mcd_close` closes each open file selected by a mask or a file descriptor, returns the unclosed bits, and leaves the predefined output open.

**Delay modes.** `vpi_put_value` with `vpiInertialDelay`, `vpiTransportDelay` or `vpiPureTransportDelay` schedules the write after the delay that its time gives (`vpiSimTime` ticks, or `vpiScaledRealTime` in the units of the object's module); a NULL time fails. It applies to variables, their bit-selects and memory words, and to whole nets and their bit-selects as a deposit (below). Before it schedules, an inertial write removes every pending delayed write on the same object, a transport write removes those on it due later than itself, and a pure transport write removes none (38.34). The same object means the same declaration, element and bits; a write on a bit-select does not remove one on its parent, nor the reverse. A removed write never happens. Writes due at the same time happen in the order they were made. A string written with a delay is converted when the call is made and then follows its delay mode like any other value (UNSPECIFIED_BEHAVIOR J7). Icarus Verilog 13.0 removes no pending write in any of the three modes, and returns NULL for `vpiReturnEvent` (probe of 2026-12-05), so these rules and those of scheduled events come from the standard alone.

**Scheduled events.** With `vpiReturnEvent` added to one of the three delay modes, `vpi_put_value` returns a handle of type `vpiSchedEvent` for the write it scheduled; with no delay, force or release it returns NULL and is not an error (38.34). `vpi_get(vpiScheduled, event)` is 1 while the write is pending and 0 once it has happened or been removed. `vpi_put_value(event, NULL, NULL, vpiCancelEvent)` removes the write if it is still pending, is not an error if it is not, and frees the handle; later use of the handle fails. Writes that the cancelled one removed when it was scheduled stay removed. `vpi_release_handle` frees the handle and leaves the write scheduled. `vpiCancelEvent` on any other object, and any other flag on a `vpiSchedEvent`, fail with a reason.

**Bits of a net.** `vpi_put_value` with no delay or a delay mode on a bit-select (`vpiNetBit`) of a net whose whole declaration accepts VPI writes deposits that bit: its value replaces the resolved value of that bit until a driver of the net changes, as a whole-net deposit does (38.34; the physical-network contract), and the other bits keep their resolved values. Force, release and the other parts of a net follow [Parts of nets, elements and strengths](#parts-of-nets-elements-and-strengths) (amended 2026-12-25).

### Objects and iteration (P5.6 slice 3)

*Approved 2026-12-05 under the maintainer's standing approval of recommended options for P5 ([P5.6 proposal](../notes/p5-vpi-proposal.md), slice 3). Where this section and the proposal differ, this section holds.*

**What slice 3 covers.** The proposal asks first which objects cocotb and UVM reach. The VPI layer of cocotb 2.1.0 (its GPI sources, BSD-licensed, read on 2026-12-05) finds objects by iterating the relations of a scope, reads ranges through `vpiRange` or through `vpiLeftRange` and `vpiRightRange`, indexes vectors and arrays with `vpi_handle_by_index`, and sorts handles by the types of clause 37 and Annex M; it uses no port, part-select or typespec. UVM reaches the design through kirimasim's `uvm_hdl` routines (`--uvm-dpi`), which use names, sizes, values, force and release. Slice 3 therefore gives objects their types, adds the ranges and the iteration relations that cocotb uses, and ships `sv_vpi_user.h`. Ports, part-selects, `vpi_handle_by_multi_index`, string variables, the members of structures and unions, typespecs, and interface and package scopes are outside P5 and are listed in the exit record.

**Types of variables.** A variable has the type that its declared data type gives (37.17, Annex M): `logic` and `reg` give `vpiLogicVar` (the number of `vpiReg`), `bit` `vpiBitVar`, `byte` `vpiByteVar`, `shortint` `vpiShortIntVar`, `int` `vpiIntVar`, `longint` `vpiLongIntVar`, `integer` `vpiIntegerVar`, `time` `vpiTimeVar`, `real` and `realtime` `vpiRealVar`, `shortreal` `vpiShortRealVar`, an enumeration `vpiEnumVar`, and `chandle` `vpiChandleVar`, which has no value in VPI (amended 2026-12-27). A structure gives `vpiStructVar`, a union `vpiUnionVar`, and a packed array whose elements are enumerations, structures or unions `vpiPackedArrayVar` ([below](#structures-unions-and-packed-arrays)); bits with any number of packed dimensions stay `vpiLogicVar` or `vpiBitVar` (amended 2026-12-24). The argument of a task or a function follows the same rule. The argument of a system task or function can be `shortreal` as it can be `real`, and VPI has the value of both as a double (amended 2026-12-27). A net has the net type that its data type gives in the same way: `vpiNet` (`vpiLogicNet`) for `logic`, `vpiIntNet`, `vpiTimeNet`, `vpiEnumNet`, `vpiStructNet` and so on (37.16; amended 2026-12-24). The Verilog view uses `vpiNet` for all of them. Iteration by `vpiNet` includes them all. `vpiScalar`, `vpiVector`, `vpiSize` and `vpiSigned` keep their meaning.

**Arrays and their elements.** An unpacked array of variables has the type `vpiArrayVar` (the number of `vpiRegArray`), and one of nets `vpiNetArray` (36.12.1, C.4.3); `vpiMemory` stays only as a relation. An element from `vpi_handle_by_index` or from an iteration has the type of a variable of the element type, as above, or `vpiNet`; `vpiMemoryWord` stays only as a relation.

**Ranges.** `vpi_iterate(vpiRange, object)` gives the range of the packed dimension of a vector, or the ranges of the unpacked dimensions of an array from the leftmost, as objects of type `vpiRange`. `vpi_handle(vpiLeftRange, range)` and `vpi_handle(vpiRightRange, range)` give its bounds as constants, and `vpi_get(vpiSize, range)` its number of indices. A scalar has no range: the call returns NULL without an error. A variable with several packed dimensions gives all of them, and an array with a dimension that has no fixed bounds follows ["Structures, unions and packed arrays"](#structures-unions-and-packed-arrays) (amended 2026-12-24). `vpiLeftRange` and `vpiRightRange` on the object itself keep their meaning.

**Iteration.** `vpi_iterate(relation, parent)` looks the pair of the parent's class and the relation up in one table, and gives the objects that the row names, in the order of their reflection rows. A pair that is not in the table fails with a reason; a pair in it with nothing to give returns NULL without an error. A scope is a module instance, a generate scope, a named `begin` or `fork` block, a task or a function. A task or a function has a reflection row when the design calls it and it holds a static variable, as for waveform scopes (WAVEFORM.md 2), or a call of a registered system task or function; kirimasim lowers only the subroutines that are called, and one without such a row is given by no relation. The object model below gives the others too. The table:

| Parent | Relation | Gives |
| --- | --- | --- |
| NULL | `vpiModule` | The top-level instances |
| NULL | `vpiInstance` | The top-level instances, then the packages |
| A scope | `vpiModule`, `vpiGenScope`, `vpiNamedBegin`, `vpiNamedFork`, `vpiTask`, `vpiFunction` | The scopes of that type directly inside it |
| A scope | `vpiInternalScope` | Every scope directly inside it |
| A scope | `vpiNet` | Its nets that are not arrays |
| A scope | `vpiNetArray` | Its net arrays |
| A scope | `vpiReg` | Its variables of type `vpiLogicVar` that are not arrays |
| A scope | One of the other types of variables above | Its variables of that type that are not arrays |
| A scope | `vpiRegArray` (`vpiArrayVar`) | Its variable arrays |
| A scope | `vpiMemory` | Its variable arrays of one unpacked dimension whose elements are of type `vpiLogicVar` (37.20) |
| A scope | `vpiVariables` | All its variables and variable arrays |
| A scope | `vpiParameter` | Its parameters |
| A vector net or variable | `vpiBit` | Its bits from the left bound, of type `vpiNetBit` or `vpiVarBit` (the number of `vpiRegBit`) |
| A vector or an array | `vpiRange` | Its ranges, as above |
| An array of one unpacked dimension | `vpiMemoryWord`; also `vpiReg` for a variable array and `vpiNet` for a net array | Its elements from the left bound |
| A call of a system task or function | `vpiArgument` | Its arguments |

**`sv_vpi_user.h`.** kirimasim ships `sv_vpi_user.h` beside `vpi_user.h`. It includes `vpi_user.h` and defines the numbers of Annex M for the types above (`vpiLongIntVar`, `vpiShortIntVar`, `vpiIntVar`, `vpiShortRealVar`, `vpiByteVar`, `vpiEnumVar`, `vpiBitVar`, `vpiLogicVar`, `vpiArrayVar` and `vpiVarBit`), written anew and checked at compile time against the numbers of the standard. `vpi_user.h` gains `vpiTimeVar`, `vpiNetArray`, `vpiRange`, `vpiRegArray`, `vpiBit` and `vpiInternalScope` with the numbers of Annex K. The headers may define numeric constants from Annexes K and M before the corresponding operations are available. A defined constant alone does not imply support for the operation. Unsupported operations report a VPI error. A supported lookup with no matching object returns an empty result. Declare a routine only with a callable implementation.

**SIR.** The named foreign object rows and the foreign argument rows gain an optional field for the declared type of a variable (SIR_SPEC). A row without it keeps its meaning, `vpiIntegerVar` for an `integer` row and `vpiLogicVar` otherwise, as older format-1 rows do.

### The object model

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), part V2: the behaviour of a module). It adds to "Objects and iteration" above. Where the two differ, this section holds.*

**What it is.** A row describes each statement, expression, primitive and array of instances of the elaborated design: its type, its properties and its relations to other objects, by the numbers of Annexes K and M. `front` makes the rows in one place (`object_model.cpp`) when a VPI library is loaded, when a design that imports or exports DPI-C routines runs with a DPI-C library, whose context imports can call VPI (35.5.3), or when `--dump-sir` writes a design compiled with `--vpi`. The kernel answers from the rows and knows no construct of the language. A design run without such a library has no rows and pays nothing. The VM, native code and a saved design give the same objects.

**Relations.** "One" is `vpi_handle`, "many" `vpi_iterate` in source order. A relation in the table that leads nowhere in the design gives NULL without an error. A relation that the type does not have in this table or in the one above fails with a reason.

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| A scope | | `vpiContAssign`, `vpiProcess`, `vpiInitial`, `vpiAlways`, `vpiFinal`, `vpiPrimitive`, `vpiGate`, `vpiSwitch`, `vpiUdp`, and the arrays `vpiPrimitiveArray`, `vpiGateArray`, `vpiSwitchArray`, `vpiUdpArray`, `vpiInstanceArray`, `vpiModuleArray`, `vpiInterfaceArray`, `vpiProgramArray` | 37.10 |
| An array of instances or primitives | `vpiLeftRange`, `vpiRightRange`, `vpiDelay`; `vpiExpr`, the list of its connections | `vpiRange`, and its elements by their type | 37.11, 37.35 |
| A primitive | `vpiDelay`, `vpiIndex`, the array that holds it | `vpiPrimTerm` | 37.35 |
| A terminal of a primitive | `vpiExpr`, `vpiPrimitive`, `vpiGate`, `vpiSwitch`, `vpiUdp` | | 37.35 |
| An object that can have attributes | | `vpiAttribute` | 37.83 |
| An attribute | `vpiParent` | | 37.83 |
| A user-defined primitive | `vpiUdpDefn` | | 37.36 |
| The definition of one | `vpiInitial` | `vpiIODecl`, `vpiTableEntry` | 37.36 |
| An io declaration, a table entry or the initial statement of a definition | `vpiUdpDefn` | | 37.36 |
| `vpiContAssign` | `vpiLhs`, `vpiRhs`, `vpiDelay` | `vpiBit` | 37.47 |
| A process, a task or a function | `vpiStmt` | | 37.41, 37.60 |
| `vpiBegin`, `vpiNamedBegin`, `vpiFork`, `vpiNamedFork` | | `vpiStmt`, and the declarations of the block | 37.12, 37.61 |
| `vpiAssignment`, `vpiAssignStmt`, `vpiForce` | `vpiLhs`, `vpiRhs`; for an assignment also `vpiDelayControl`, `vpiEventControl`, `vpiRepeatControl` | | 37.64, 37.76 to 37.78 |
| `vpiDeassign`, `vpiRelease` | `vpiLhs` | | 37.77, 37.78 |
| `vpiIf`, `vpiIfElse`, `vpiWhile`, `vpiDoWhile`, `vpiRepeat`, `vpiForever`, `vpiWait` | `vpiCondition`, `vpiStmt`, `vpiElseStmt` as the statement has them | | 37.66, 37.67, 37.71 |
| `vpiFor` | `vpiCondition`, `vpiStmt` | `vpiForInitStmt`, `vpiForIncStmt`, and the variables that it declares | 37.74 |
| `vpiForeachStmt` | `vpiVariables`, `vpiStmt` | `vpiLoopVars` | 37.75 |
| `vpiCase` | `vpiCondition` | `vpiCaseItem` | 37.72 |
| `vpiCaseItem` | `vpiStmt` | `vpiExpr`: expressions, ranges and patterns; nothing for `default` | 37.72 |
| `vpiDelayControl`, `vpiEventControl`, `vpiRepeatControl` | `vpiDelay`; `vpiCondition`; `vpiExpr` and `vpiEventControl`; and `vpiStmt` | | 37.65, 37.68, 37.69 |
| `vpiEventStmt`, `vpiDisable`, `vpiReturnStmt` | `vpiNamedEvent`; `vpiExpr`; `vpiCondition` | | 37.63, 37.73, 37.79 |
| `vpiOrderedWait` | `vpiStmt`, `vpiElseStmt` | `vpiCondition` | 37.67 |
| An immediate assertion | `vpiExpr`, `vpiStmt`, `vpiElseStmt` | | 37.55 |
| A call | `vpiFunction`, `vpiTask`, `vpiPrefix`, `vpiWith` | `vpiArgument` | 37.42 |
| `vpiOperation` | | `vpiOperand` | 37.59 |
| A select | `vpiParent`; `vpiIndex`; `vpiLeftRange` and `vpiRightRange`; `vpiBaseExpr` and `vpiWidthExpr` | `vpiIndex` | 37.58, 37.59 |
| A pattern | `vpiPattern` | `vpiPattern` | 37.72 |

Every object also gives its `vpiScope`, `vpiModule` and `vpiInstance`, and a statement its `vpiProcess`. The relations of clause 37 that are missing here belong to later parts of the proposal.

**Identity.** An operand, a target or an argument that names a declared net, variable, parameter or event is that object, so `vpi_compare_objects` finds it equal to the handle from `vpi_handle_by_name`. Everything else is an object of its own at each place in the source.

**Expressions (37.59).** An expression is described as written. A conversion that the language adds has no object. A parenthesis has none either. `a += b` has the operator `vpiAddOp` and the right side `b`. An assignment pattern with keys gives its operands in the order of the elements. `vpiDecompile` writes one space around a binary operator, none after a unary one, and only the parentheses that precedence needs. An array of nets or of variables has its name as its text (amended 2026-12-27). The implication of expressions, `->`, is `vpiImplyOp`. For the equivalence `<->`, Annex M has no number of its own, and kirimasim gives `vpiIffOp`. Whether another number is meant is not confirmed.

**Constants.** `vpiConstType` follows the spelling: a based literal gives its base, an unbased one such as `'1` gives `vpiBinaryConst`, and other numbers give `vpiDecConst`, `vpiRealConst` or `vpiTimeConst`. `vpiSize` is the number of bits, 8 for each character of a string.

**Selects.** The element of an unpacked array of variables is a `vpiVarSelect` with one `vpiIndex` for each dimension; a bit of a vector is a `vpiBitSelect`; the element of a net array is a net. `vpiConstantSelect` is 1 when all indices are constant and all that the select stands on keeps its place during the run: a static variable or a net, without a dynamic array, queue, associative array or string on the way. A select can be written when its parent can and its indices select something. The indices are read at each access. The full name of a bit-select or a var-select is that of what it selects from, followed by the indices as written (37.58). For its value, see ["Values of expressions"](#values-of-expressions).

**Scopes of statements (37.12).** A block without a name is a scope when it declares something, and a `for` or `foreach` statement when it declares its variables. Such a scope adds nothing to full names. When several of them give one name to their variables, `vpi_handle_by_name` finds the first, and `vpi_iterate(vpiVariables, block)` each. A named block of a task or function belongs to that task or function. An automatic variable, also an argument or the result of a routine, is listed after the static ones and found by its name. This declaration has no value ([threads and frames](#threads-and-frames)). A routine that is never called has no storage, and lists at most its automatic integral variables.

**Tasks, functions and packages (37.10, 37.41).** Every task and function that a module, a generate block or a package declares is given, called or not. `vpi_iterate(vpiTaskFunc, scope)` gives both kinds. `vpi_iterate(vpiInstance, NULL)` gives the packages after the top-level instances. The full name of a package ends with `::`, and `vpi_handle_by_name` takes it with and without. For the compilation unit scope, see ["Scopes"](#scopes).

**Directives and the binding of an instance (37.10, 33.7).** `vpiDefNetType` of a module, an interface, a program or a package gives the default net type in force where its definition begins, `vpiNone` after `` `default_nettype none ``. `vpiUnconnDrive` gives `vpiPull0`, `vpiPull1` or `vpiHighZ` in the same way. `vpiDefDelayMode` is always `vpiDelayModeNone`, as the directives of Annex E are not applied (UNSPECIFIED_BEHAVIOR.md, O16), and `vpiProtected` is 0, as no encrypted source is read. `vpiTop` is 1 for a top-level instance only. `vpiLibrary` and `vpiCell` name the library and the cell that an instance is bound to, which `%l` prints as well. `vpiConfig` is the `library.cell` name of the configuration that controls the binding, and NULL without one (added 2026-12-27).

**Attributes (37.83, 5.12).** Every object that the diagram names gives the attributes that the source attaches to it: a construct with none gives NULL without an error, and so does a kind of object that the grammar gives no attribute, such as a terminal of a primitive or a module path. An attribute has its `vpiName`, its value, `vpiDefFile`, `vpiDefLineNo` and `vpiParent`. A value in quotes is a string; an attribute without a value is one bit, 1. A declaration of several objects gives its attributes to each. A port has those of its declaration, and the net or variable that the same declaration makes has them too. A `vpiParamAssign` has those of the declaration of its parameter, as the grammar has no place for others. `vpiDefAttribute` is 1 for an attribute that stands in the definition of an instance, of a port or of a parameter, or on a package, and 0 for one where the instance or the connection stands, and for that of every other object; an instance gives both kinds (added 2026-12-27).

**Definitions of user-defined primitives (37.36, 38.15).** `vpi_iterate(vpiUdpDefn, NULL)` gives the definitions that the design has instances of, one object for all instances of a definition. A row of the table gives its symbols as the source writes them with `vpiStringVal`, one blank between two symbols and ` : ` between the parts, as in `(01) ? : 0 : 1`. With `vpiVectorVal` it gives their characters: two bytes for each symbol, the second NUL unless the symbol is an edge written with two values, and four symbols in an element, from the upper half of `aval` to the lower half of `bval`. Every other format is an error. The name of a definition is its `vpiDefName`. `vpiInitial` is the initial statement; an initial value in the declaration of the output (`output reg q = 1`) is none. `vpi_put_value` to a gate, a switch or a combinational primitive is an error that says so (38.34; added 2026-12-27).

**Delays (38.10).** `vpi_get_delays` on a continuous assignment, a primitive or a delay control gives the delays as written, in the order rise, fall, turn-off, when they are constant. `vpi_put_delays` on them is an error. A net with a delay in its declaration gives the expression of this delay by `vpiDelay` (37.16), and a bit of a continuous assignment that of the assignment (37.47).

**Version selection (36.12.2.1, Annex L.2, #479).** Define at most one VPI compatibility version across the application and its callbacks. The header rejects multiple definitions before mapping 1800-2017 and 1800-2023 to the 1800-2012 entry points. With no version selected, calls keep their unversioned names.

**Virtual interface iteration (36.12.1, Table 36-10, items 8 and 9, #478).** In 1800-2005 and 1800-2009 mode, an application can iterate over virtual interfaces on a class definition. In these modes the iteration yields `vpiRefObj` handles. In the current view a class definition has no such iteration, and a class typespec yields `vpiVirtualInterfaceVar` handles.

**Compatibility mode (36.12.2.1, Annex M.2, #477).** `vpi_get(vpiCompatibilityMode, NULL)` reports the mode bound to the entry point. The IEEE 1364-1995, 1364-2001, 1364-2005, 1800-2005 and 1800-2009 entries return the corresponding `vpiMode` constant. The 1800-2012 and later entries return zero.

**Default edition (36.12.2.2, #272).** Unversioned entries use the edition selected by [`--vpi-default`](CLI.md) from plugin startup through the end of the run. If omitted, it defaults to 1800-2023. Mode queries, type numbers and names, and iteration all use that edition. Calls bound at compile time keep their own edition regardless of plugin load order. The default belongs to the simulation context and is never stored in SIR.

**Names of values.** `vpi_get_str` gives the constant's name for `vpiType`, `vpiOpType`, `vpiConstType`, `vpiPrimType`, `vpiNetType`, `vpiAlwaysType`, `vpiCaseType`, `vpiJoinType`, `vpiDirection`, `vpiStrength0`, `vpiStrength1`, `vpiIndexedPartSelectType`, `vpiArrayType`, `vpiRandType`, `vpiFuncType`, `vpiAccessType`, `vpiDPICStr`, `vpiDefNetType`, `vpiUnconnDrive` and `vpiDefDelayMode`.

### Values of expressions

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-values-proposal.md), part V8a).*

**What has a value (37.3.5, 37.59).** An operation, a call of a function, a stream, and a select whose indices can change have the value that the design would compute at this moment, in the type that the expression has at its place. Each request evaluates the expression once, with its side effects. A string needs the format `vpiStringVal` or `vpiObjTypeVal`, and any other format fails with a reason. A select whose index is out of range or unknown has the value that the design reads there ([VALUE_SEMANTICS](VALUE_SEMANTICS.md)).

**What has none.** A request fails with a reason for these expressions, unless they are arguments of the running call:

- one that names an automatic variable, a property of `this`, a local variable of an assertion or the variable of a `with` clause;
- one that calls a function of an application, `randomize`, `triggered`, `matched` or a sampled value function (16.9.3, 16.9.4);
- one in the definition of a class (37.31, detail 2).

**A request is no part of the run.** Side effects apart, asking for a value changes nothing. An error that would end the run, such as a null handle or `$fatal`, ends the request, and `vpi_chk_error` gives its text. Code coverage does not count what a request executes, and `--cond-x`, `--bounds-check` and the warnings of the run do not report it. The arguments of a running call are evaluated for the call, and follow the rules of the run.

**Continuous assignments (37.47).** The value of an assignment is what it drives. Without a delay, this is the right side in the type of the left side. With a delay, it is the last value that has passed the delay. Each driver of a net has its own value, whatever the net has. A bit of an assignment has the bit of this value. When a delayed assignment is the only driver of a net and the design also forces the net, the assignment has no value.

**Callbacks (38.36.1).** `cbValueChange` on an expression, a continuous assignment, one of its bits, or a terminal of a primitive reports each change of its value. A request is refused for a string, for an expression with side effects, which each look for a change would have, and for an expression that reads an object, a dynamic array, a queue, an associative array or the strength of a net.

**Uses (37.58).** `vpi_iterate(vpiUse, object)` on a net, a variable, a parameter, a specparam or a part of one gives the statements, assertions, continuous assignments, terminals and ports with an expression that names it, or that names a part which overlaps it. Each is given once. The terminals of module paths and timing checks follow.

**Built-in methods (37.42).** A call of a built-in method, such as `q.size()`, is a `vpiMethodFuncCall`. `vpiPrefix` gives the object that the method is applied to, and `vpiWith` the expression after `with` of an array method. `vpiFunction` is NULL (detail 11). `std::randomize` has no object and is a `vpiFuncCall`. The constraints of `randomize() with {…}` are not provided. An output argument is given as written.

### Parts of nets, elements and strengths

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-values-proposal.md), part V8b).*

**What takes a write (38.34, 10.6.2).** The object can come from its name, an index, an iteration or an argument of a system task. A net has to accept writes as a whole declaration does.

| Object | Deposit, also with a delay mode | Force and release |
| --- | --- | --- |
| A net, an element of an array of nets, a member of a structure net, a bit or a part-select of one | Yes | Yes |
| A net of a user-defined nettype whose data type is integral or real | Yes, as a whole | Yes, as a whole |
| A bit, an element or a member of a net of a nettype | No: such a net is written whole (6.6.7) | No: the statement takes none either |
| An interconnect net, an element or a bit of an array of them, whose bits lie in one net | As that net | As that net |
| A variable or an element of an array of variables | Yes | Yes |
| A bit, a part-select or a member of a packed variable | Yes | No: the statement takes none either |
| A string variable, element or property | Yes. With a delay mode, only a variable of the design | No |
| An element of a dynamic array, a queue or an associative array, or a part of one | Yes ([rules](#elements-of-containers)) | No |
| A concatenation of nets and whole variables | No | Yes |
| Any other expression, or an argument that has only the value of a string | No | No |

**A deposit on a part** replaces the value of its bits until a driver of the net changes, whichever bits the driver changes. Each element of an array is a net of its own.

**A force on a part** holds its bits only, with the rule of the `force` statement. The two take bits from each other, and either can release what the other forced. A force ends the deposits on its bits. A release returns the value that the object has afterwards.

**A concatenation** takes the leftmost bits of the value in its first part. All parts are checked before the first is written.

**Strengths.** `vpiStrengthVal` writes to a scalar: a net or variable with no packed dimension, or one bit. `s0` and `s1` have the codes that a read gives, and a write whose `logic` does not fit them fails with a reason. A bit written without strengths is strong. `vpiH` and `vpiL` stand for a bit between highz and 1 or 0, also in the format `vpiScalarVal`: a read of a scalar net in that format gives them, and a write of them is strong on that side. A variable keeps the value only.

**Callbacks on an array (38.36.1).** `cbValueChange` on an array or subarray of nets or variables reports each element that changes. `value` is the value of the element, and `index` its index in the rightmost dimension. Arrays of strings, class handles and other arrays are refused, and so is `vpiStrengthVal`.

**Callbacks on a named event (38.36.1, 15.5).** `cbValueChange` on a named event is called at each trigger of the event that the variable holds at that time, whichever variable the trigger names, and before the processes that wait for the event run. A variable that is null hears of nothing. An event has no value, so `value` is NULL in the call. On an array of events, `index` is the index in the rightmost dimension of the one that was triggered. An event in a frame is refused, as other automatic variables are (added 2026-12-27, #415).

**Arrays at once (38.35).** `vpi_put_value_array` deposits on arrays of nets, element by element. With `vpiPropagateOff`, an array of variables has the new values for later reads, and nothing that waits for a change hears of them: no process, no continuous assignment, no callback and no waveform. A forced element keeps the value of the force. Arrays of nets refuse this flag.

**What stays outside.** A net joined to another by a switch takes no deposit, as before.

### Connections

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), part V3).*

**Relations.** They add to the table of the object model.

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| An instance | | `vpiPort`, `vpiIODecl` | 37.13, 37.14 |
| A task or a function | | `vpiIODecl` | 37.13 |
| `vpiPort` | `vpiHighConn`, `vpiLowConn` | `vpiBit` | 37.14 |
| `vpiPortBit` | `vpiHighConn`, `vpiLowConn`, `vpiParent` | | 37.14 |
| `vpiIODecl` | `vpiExpr` | | 37.13 |
| `vpiRefObj` | `vpiActual`, `vpiParent`, `vpiTypespec`, `vpiTaskFunc`, its port or its declaration | `vpiUse`, `vpiPorts`, `vpiPortInst` | 37.15 |
| A net or a part of one | | `vpiDriver`, `vpiLoad`, `vpiLocalDriver`, `vpiLocalLoad`, `vpiPorts`, `vpiPortInst`, `vpiPathTerm`, `vpiTchkTerm`; a scalar or a bit also `vpiPrimTerm`, `vpiContAssign` | 37.16 |
| A variable or a part of one | `vpiPathTerm`, `vpiTchkTerm`: the term that names it, the first of several, null when there is none (approved 2026-12-28) | `vpiDriver`, `vpiLoad`, `vpiPorts`, `vpiPortInst`, `vpiPrimTerm`, `vpiContAssign` | 37.17 |

**One place for each fact.** `front` gives only what the source says at one place: a port with its two sides, a terminal with its net, an assignment with its target. The kernel makes the opposite direction from these rows (`vpi_connect.cpp`) at the first request, for nets and variables alike.

**Ports (37.14).** The sides of a port are the expressions as written. A default gives no `vpiHighConn` (detail 10). For one instance of an array, `vpiHighConn` is the part of the connection that this instance has; the list of the array has the connection as written. A port of several signals, `.p({a, b})`, has a concatenation as `vpiLowConn` and takes the direction that slang gives the whole. A null port has the size 0 and no name. The bits of a port run from the least significant one. Each gives the bit of the net or variable on both sides; where a side is another expression, it gives that expression. A port bit has no name and no index (detail 7).

**Direction of an I/O declaration (37.13, detail 3, #476).** When `vpiExpr` is a `vpiVirtualInterfaceVar`, the declaration reports `vpiUndefined` for `vpiDirection`. This leaves argument passing unchanged.

**Declarations of ports and arguments (37.13).** A `vpiIODecl` gives the declared object by `vpiExpr` and has its size and sign. An argument passed by reference gives a `vpiRefObj` without `vpiActual`, since it can stand for another object in each call. An interface port gives a `vpiRefObj` whose `vpiActual` is the interface or the modport. For a port that is an array of interfaces, it is the declared `vpiInterfaceArray`, the same object for every port that takes that array, whatever the range of the port and of the ports between; `vpiDefName` is the name of the interface, or that of the modport that the port names, since the standard has no array of modports. A part of an array, `bus[0:1]` or a row of an array with more dimensions, is a `vpiInterfaceArray` of its own, one for all ports that take it, whose name has the indices and which no name finds (amended 2026-12-28 under the maintainer's standing approval, #469).

**Reference objects of `ref` ports (37.15; approved 2026-12-27 under the maintainer's standing approval).** The `vpiLowConn` of a `ref` port, the `vpiExpr` of its declaration and each use of its name in the module are one `vpiRefObj`, named as the port. `vpiActual` is the variable, the element, the member or the event that the port is connected to, through every instance between them, never another reference. A part of the port, `r[1]` or `r.m`, is a `vpiRefObj` too, whose `vpiParent` is the reference to the whole and whose `vpiActual` is that part of the actual object; with an index that is not constant, that is a select that follows the index. A reference has the value, the size, the sign and the elements of its actual object, a value put to it goes there, and a value change callback on it is one on that object (`referred` in `vpi_connect.cpp`). As an argument of a system task the port is a `vpiRefObj` as well. `vpiPorts` gives the port that the reference is inside of, `vpiPortInst` the ports of instances that it is connected to, and `vpiUse` everything that names it or a part of it but the port that it is inside of. No value goes through a `ref` port (SIR_SPEC.md 3.5), so it is neither a driver nor a load of the variable: what writes or reads the variable through the port is, as if it named the variable (`actualRow` in `vpi_connect.cpp`). The handles of the variables of an instance and `vpi_handle_by_name` give a port of a whole variable as a variable with the port's name. The `vpiHighConn` of an interface port is the reference of the interface port of the instance around when that is what it is connected to.

**References in expressions (37.15, amended 2026-12-30 under the maintainer's standing approval, #475).** A signal reached through an interface port, such as `s.v`, is a `vpiRefObj`. Its `vpiActual` gives the signal in the connected interface. A use of a whole `ref` argument of a task or function gives the reference of its declaration. When a running system call receives it, `vpiActual` on the call argument gives the named design variable or the element of a fixed-size unpacked array bound to it for this call. The binding must identify the whole variable or the whole element. The declaration itself retains no binding. The variable in a frame remains available through `vpiAutomatics` (37.43).

**Drivers and loads (37.16, 37.21, 37.46).**

- A driver is a continuous assignment, an output terminal of a primitive, a port, or a `force` or procedural `assign` on the object. A load is one of these that reads the object, also in an index or an operand. Procedural assignments are neither.
- On a net, the search goes through the ports that join nets, up and down the hierarchy, and gives what it finds there instead of the port. A port that joins a net to a variable or to another expression is itself the driver or the load. A port also drives a variable that it is connected to, and is no load of one.
- `vpiLocalDriver` and `vpiLocalLoad` do not leave the module of the net. They give its own ports, not those of the instances in it (detail 17).
- A whole vector gives whole drivers and loads. A bit gives the bit of an assignment or a port that has bits (`vpiContAssignBit`, `vpiPortBit`), and the whole owner where no single bit belongs to it, as in `a + 1`. Bits that a narrower side cuts off take no part (detail 8).
- A `force` or `assign` counts only while it is in effect (details 14 and 15). As a driver of a bit it counts while it holds that bit: a later `force` of the bit or a `release` ends that.
- `vpiPrimTerm` and `vpiContAssign` go through ports as well (detail 4). Asked of a vector net they fail with a reason (detail 5).
- `vpiPorts` gives the ports of the module that the object is, `vpiPortInst` the ports of instances that it is connected to.

**Properties of nets (37.16).** `vpiNetType`, `vpiNetDeclAssign`, `vpiImplicitDecl`, `vpiExplicitScalared`, `vpiExplicitVectored`, `vpiStrength0`, `vpiStrength1` and `vpiChargeStrength` follow the declaration, and a part of a net has those of the net. The strengths are `vpiUndefined` without an assignment in the declaration, and `vpiChargeStrength` for all but `trireg`. An implicit net has the line 0.

**Nets of structures and of user-defined nettypes (37.16; approved 2026-12-25 under the maintainer's standing approval, [proposal](../notes/nettypes-proposal.md)).** A net has the type that its data type gives: `vpiStructNet`, `vpiUnionNet`, `vpiRealNet`, `vpiBitNet` and so on. An array of any nets, also one inside a union, is a `vpiNetArray`, whose elements `vpiNet` gives. The members of an unpacked structure net are nets, read, watched and written as others are. The nets on the two sides of a port are objects of their own scopes, also where the port makes them one net (added 2026-12-28 under the maintainer's standing approval, #455). `vpiNetType` is `vpiNettypeNet` for a net of a nettype and for an element of an array of them. A part of such a net, that is a member, an element of its data type or a bit, has `vpiNettypeNetSelect`, and its iterations of `vpiDriver` and `vpiLocalDriver` give NULL, since a driver drives the whole net (detail 11).

**Declarations of nettypes (37.23; approved 2026-12-25 under the maintainer's standing approval).** An instance or another scope gives the nettypes that it declares by the iteration `vpiNettypeDecl`, in the order of the source. The diagrams of 37.10 and 37.85 call this relation `vpiNetTypedef`, a name to which the header files of Annexes K and M give no number, so the type of the objects names it. Each has a name, the place of its declaration, and three relations: `vpiTypespec` is the data type of its nets, `vpiWith` the function that resolves them, or NULL when there is none, and `vpiNetTypedefAlias` the nettype of which it is another name (6.6.7), or NULL. Another name has the data type and the function of its nettype.

**`interconnect` nets (37.16, 37.24; approved 2026-12-25 under the maintainer's standing approval).** Such a net has no type of its own (6.6.8). What it is connected to gives the rest.

| Object | Type and parts | `vpiTypespec`, `vpiSize`, value |
| --- | --- | --- |
| `interconnect n` | `vpiInterconnectNet`. Its members, elements, bits and ranges are those of the type that it is connected to, and are interconnect nets | Those of what it is connected to (details 13 and 24). Without a connection to a net: NULL, 0, no value |
| `interconnect a [0:3]` | `vpiInterconnectArray`; `vpiElement` gives its elements, one dimension at a time | NULL, the number of elements, no value (details 13, 24 and 30) |
| `interconnect [3:0] v` | `vpiInterconnectArray` with `vpiPacked`; `vpiElement` gives its bits | As for an array |

- `vpiNetType` is `vpiInterconnect` for each of them. `vpiResolvedNetType` is the net type of the net that each is simulated as (detail 12).
- **`vpiSimNet` (detail 20).** Nets that ports, `alias` or interconnect nets join are one net, and each of them gives the same object. It is a net with a type before an interconnect net, the widest first, and of those the first in the order of the design. A bit or an element gives the part of that net. The relation gives NULL where no one object has the bits: for an array whose elements belong to several nets, or lie in another order. An interconnect net that connects only terminals of primitives, or a part-select of a net, is itself that object.
- A net or an element whose bits lie in one net reads, writes and tells of changes as that net does. Where they lie in several nets, its bits have the values, and it has none. An array of interconnect nets takes no write and no `force`.
- `vpi_iterate(vpiNet, scope)` leaves these nets out. `vpiInterconnectNet` and `vpiInterconnectArray` give them. An application of an edition of IEEE 1364 (36.12) sees them as `vpiNet` and `vpiNetArray`.

**What is not provided yet.** The delays of input ports (part V8). A `vpiRefObj` for a generic interface has the interface that is connected.

### Types

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), part V4).*

**Relations.** They add to the table of the object model.

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| A net, a variable, a parameter, a port, a `vpiIODecl`, a member, an element of an array, a named event, an array of them, a cast, an assignment pattern | `vpiTypespec` | | 37.13 to 37.17, 37.28, 37.59 |
| An instance or another scope | | `vpiTypedef`, `vpiTypespec`, `vpiNettypeDecl`; an instance also `vpiParamAssign`, `vpiDefParam` | 37.10, 37.12, 37.23, 37.28 |
| `vpiNettypeDecl` | `vpiTypespec`, `vpiWith`, `vpiNetTypedefAlias` | | 37.23 |
| Any typespec | `vpiTypedefAlias`, `vpiInstance` | | 37.25 |
| `vpiLogicTypespec`, `vpiBitTypespec`, `vpiPackedArrayTypespec`, `vpiArrayTypespec` | `vpiElemTypespec`, `vpiLeftRange`, `vpiRightRange`; an associative array also `vpiIndexTypespec` | `vpiRange` | 37.25 |
| `vpiEnumTypespec` | `vpiBaseTypespec` | `vpiEnumConst` | 37.25 |
| `vpiEnumConst` | `vpiEnumTypespec`, `vpiTypespec` | | 37.25 |
| `vpiStructTypespec`, `vpiUnionTypespec` | | `vpiTypespecMember` | 37.25, 37.26 |
| `vpiTypespecMember` | `vpiTypespec`, `vpiExpr` (its default) | | 37.26 |
| `vpiParameter`, `vpiTypeParameter` | `vpiExpr` (the default as declared), and the ranges when it is declared with one | | 37.28 |
| `vpiParamAssign`, `vpiDefParam` | `vpiLhs`, `vpiRhs` | | 37.28 |
| `vpiFunction` | `vpiReturn`, `vpiLeftRange`, `vpiRightRange` | | 37.41 |
| `vpiVariables` | `vpiExpr` (its initial value) | | 37.17 |

**One object for one type.** Each `typedef` and each enumeration, structure or union has one typespec, however many objects have the type. Arrays without a name that have the same element, kind and bounds share one. `vpi_compare_objects` therefore tells whether two objects have the same typespec.

**Names (37.25).** Only a typespec that a `typedef` names has a `vpiName`; otherwise the name is NULL. `vpiTypedefAlias` gives the type that a `typedef` renames: another `typedef`, or a built-in type such as `time`. When the `typedef` itself describes an array, an enumeration, a structure or a union, there is nothing to rename, and the relation gives NULL. `vpiInstance` gives the instance or the package that declares the type, and NULL for a built-in type and for an array without a name.

**Type parameters and enumerations (37.25; amended 2026-12-27).** In the definition of a class, a type that one of its type parameters names is the `vpiTypeParameter` itself, also as the element, the index or the member of another type, and a `typedef` of it has the same `vpiType` (details 6 and 11). Everywhere else the parameter has a value: the typespec is that of the type that it is given, and has the name of a `typedef` only when that type has one. A constant of an enumeration leads to the typespec of the `typedef` that declares the enumeration, or to the enumeration itself without one, whatever other name the variable's type has.

**Arrays.** `vpiElemTypespec` removes one dimension, the leftmost, and `vpiRange` gives all of them from the leftmost, those of a `typedef` in between included. The kind, `vpiArrayType`, is that of the leftmost dimension. A dimension without bounds, such as `[]`, `[$]` or `[string]`, has a `vpiRange` of size 0 whose bounds are NULL.

**Parameters (37.28).** `vpiExpr` of a parameter gives the default of its declaration, also when an instance gives another value; `vpi_get_value` gives the value in effect. `vpiParamAssign` stands for what the instance statement writes, with `vpiConnByName`, and `vpiDefParam` for a `defparam` in the scope that writes it. A parameter declared without a type or a range has the type of its value and no bounds.

**Functions.** `vpiFuncType` gives `vpiIntFunc` for a function that returns `integer` or `int`, `vpiTimeFunc` for `time`, `vpiRealFunc` for the real types, `vpiSizedFunc` or `vpiSizedSignedFunc` for every other integral type, and `vpiOtherFunc` for the rest, such as strings and unpacked structures. That `int` gives `vpiIntFunc`, whose text dates from the `integer` of Verilog, is not confirmed.

**Routines of the foreign language interface (37.41, details 6 to 10).** `vpiAccessType` is `vpiDPIImportAcc` for an imported task or function and `vpiDPIExportAcc` for an exported one. `vpiDPICStr` gives the version string of the declaration as `vpiDPIC` or `vpiDPI`, and `vpiDPICIdentifier` the name in C, which is that of the routine when the declaration gives none. `vpiDPIPure` and `vpiDPIContext` tell the qualifier of an import, and are 0 for every other routine. An imported routine has io declarations, a size and a `vpiReturn` as any other, and no statement (added 2026-12-27).

**Expressions.** 37.59 leaves it to the implementation which operations have a typespec. In kirimasim these are casts and assignment patterns.

### Structures, unions and packed arrays

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), part V4). It adds to "Objects and iteration" and "Types".*

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| `vpiStructVar`, `vpiStructNet`, `vpiUnionVar`, `vpiUnionNet` | `vpiTypespec`, `vpiParent` | `vpiMember`, in the order of the declaration | 37.16, 37.17, 37.26 |
| `vpiPackedArrayVar`, `vpiPackedArrayNet` | `vpiTypespec`, `vpiParent`, `vpiLeftRange`, `vpiRightRange` | `vpiElement`, from the left bound; `vpiRange` | 37.16, 37.18 |
| `vpiArrayVar` | `vpiTypespec`, `vpiParent`, `vpiLeftRange`, `vpiRightRange` | `vpiVarSelect`, also of [containers](#elements-of-containers); `vpiRange` | 37.17, 37.22 |

**Members.** A member is a net or a variable of its own type, with a name, a full name such as `top.s.a`, a value, value-change callbacks and, in a variable, writes by `vpi_put_value`. `vpi_handle_by_name` finds it, also behind indices as in `top.a[1].b.c[0]`. A member without data (`void`) has no object. A scope does not list the members of its structures. The members of a union share their bits: a write to one changes the others, and a callback on each of them is called.

**Whole and parts.** A packed structure, union or array has a value, which is that of its bits. An unpacked structure or union has none: reading or writing it fails with a reason, and `vpiSize` is the number of its members (37.17, 37.26). A two-state member of a four-state packed structure reads X and Z as 0 (7.2.1). A structure and a member with the same bits are different objects for `vpi_compare_objects`.

**Elements of packed arrays.** A packed array whose elements are enumerations, structures or unions gives them one dimension at a time by `vpiElement` or `vpi_handle_by_index`. An element that is itself such an array is a `vpiPackedArrayVar` or `vpiPackedArrayNet` again.

**The parent (37.16, 37.17).** `vpiParent` of a member is its structure or union. That of an element is the largest packed array around it, and that of an element of an unpacked array the largest unpacked array. A declared object that is no part of another has none, arrays included; the relation gives NULL.

**Properties.** `vpiStructUnionMember` is 1 for a member. `vpiPackedArrayMember` is 1 for an element of a packed array that is an enumeration, a structure, a union or a packed array. `vpiPacked`, `vpiTagged` and `vpiSoft` describe a structure or a union; `vpiPacked` is 1 for a packed array and its elements. `vpiArrayType` gives the kind of an unpacked array. An enumeration is a scalar or a vector as its base type is, with the ranges of that type.

**Ranges.** A structure and a union have no range. The ranges of a packed array are its own dimensions, without those of its elements. For a dynamic array or a queue, the first range has the elements that it has now, 0 to size − 1. A range of size 0 with NULL bounds stands for a dimension without elements, for an associative array, and for any later dimension without fixed bounds.

**Unions that are neither packed nor tagged (approved 2026-12-25, [proposal](../notes/untagged-unions-proposal.md)).** Such a union, and a structure or an array in one, is found as in an unpacked structure: `vpiUnionVar` and `vpiStructVar` have no value and an array has elements. Their members lie in one storage (SIR_SPEC 4.5), so a write to one changes the others, and a callback on a member hears of every change of its value. `vpi_get_value_array` and `vpi_put_value_array` take an array of single values in a union. A value-change callback takes its elements one at a time and not the whole array.

### Elements of containers

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-values-proposal.md), part V8c). It adds to "Structures, unions and packed arrays" and "Parts of nets, elements and strengths".*

A container here is a dynamic array, a queue or an associative array (37.17, 37.22). Its elements are reached as those of an array of fixed size are:

| Way | Gives |
| --- | --- |
| `vpi_iterate(vpiVarSelect, array)` | Every element, in the order of the indices, through the containers and the fixed dimensions inside |
| `vpi_handle_by_index(array, i)` | The element at `i`; of an associative array with integral indices the entry of `i` |
| `vpi_handle_by_name("top.q[1].v[\"key\"]", scope)` | The element of this name. An index that is a string stands in quotation marks, and one of more than 64 bits as `<width>'h<digits>` |
| An argument of a system task, such as `q[i]` or `q[$]` | The element that the source names, as a `vpiVarSelect` |

An element that is not there gives NULL without an error, and asking for one never makes it. An index that is a string is found by a name and not by a number. One of any other type, such as an object, an unpacked structure or a queue, has no value in VPI, and the elements behind it are refused with a reason.

**What an element is.** It is a variable of the type of the element, with a name such as `top.q[1]`, a value, a typespec, its indices, and members, bits and elements of its own. An element that is an array is a `vpiArrayVar`, and its elements are asked in the same way. Its `vpiConstantSelect` is 0. The `vpiSize` of a container is the number of its elements, without those of the arrays inside. `vpiParent` of an element is the largest array around it (37.17).

**A handle stands for the place, not for what is there.** It keeps the indices, and each use looks for the element again:

```
q = '{7, 8, 9}          h = handle of q[1]          value 8
q.push_front(6)         q is '{6, 7, 8, 9}          value 7
q = '{5}                q[1] is not there           an operation on h fails with a reason
q = '{1, 2}             q[1] is there again         value 2
```

**Writes (38.34, 10.6.2).** `vpi_put_value` writes an element or a part of one that is a number or a string. Everything that waits for the container hears of it, as for an assignment. With a delay mode, the value is written when the time comes to what then stands at the indices, and nowhere when there is nothing. An element takes no force. An array or an unpacked structure as a whole takes no value: its elements and members do. A write never makes an element, and neither changes the size nor adds an entry.

**Callbacks (38.36.1).** `cbValueChange` on an element that is a number or a class variable, or on a bit, a part-select or a member of one, is called when the value at the indices changes, also because elements moved or the whole container was replaced. While the element is not there, nothing is told; when one is there again with another value than the last one told, this is a change. `cbSizeChange` watches a container, also one inside another. A callback on a string, on an array or on a structure as a whole is refused with a reason: its parts can be watched.

**Containers of a running activation.** The variables of a frame have their elements too ([threads and frames](#threads-and-frames)). These are read and written, take no delay mode and no callback, and end with the frame. An argument declared `const ref` is read and not written, whatever its type is.

**Limits.** An element of an associative array of structures is made before its members are written, so callbacks hear of the default values of a new entry first (7.8.7). An index with side effects gives an argument that has only a value. An element of an array of events is not an argument of a system task yet.

### Scopes

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), part V5, without classes and constraints). It adds to "Objects and iteration" and "The object model". Where they differ, this section holds.*

**Instances.** An instance of an interface is a `vpiInterface` and one of a program a `vpiProgram`; both were `vpiModule` before. All three are instances: `vpiInstance` gives them and the packages, and every relation that this document gives a module instance they have too. `vpi_handle(vpiModule, object)` gives the nearest module around an object, so an item of an interface at the top of the design has none.

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| A scope | | `vpiParameter`, `vpiTypedef`, `vpiLetDecl`, `vpiSequenceDecl`, `vpiNamedEvent`, `vpiNamedEventArray`, `vpiVirtualInterfaceVar`, `vpiAliasStmt`, `vpiClockingBlock`, `vpiGenScopeArray`, `vpiInterface`, `vpiProgram`, `vpiImport` | 37.10, 37.12 |
| An instance | `vpiDefaultClocking`, `vpiDefaultDisableIff`; `vpiGlobalClocking` of a module or an interface | `vpiSpecParam`; `vpiModport` of an interface | 37.5, 37.6, 37.9 |
| `vpiModport` | | `vpiIODecl` | 37.7 |
| `vpiInterface` | | `vpiInterfaceTfDecl` | 37.6 |
| `vpiInterfaceTfDecl` | `vpiTask`, `vpiFunction` | `vpiTask`, `vpiFunction` | 37.8 |
| `vpiClockingBlock` | `vpiClockingEvent`, `vpiInputSkew`, `vpiOutputSkew` | `vpiClockingIODecl`, `vpiSequenceDecl`, `vpiPropertyDecl` | 37.48 |
| `vpiClockingIODecl` | `vpiExpr`, `vpiInputSkew`, `vpiOutputSkew` | | 37.48 |
| `vpiAliasStmt` | `vpiLhs`, `vpiRhs` | | 37.76 |
| `vpiGenScopeArray` | `vpiGenVar` | `vpiGenScope` | 37.85 |
| `vpiGenVar` | | `vpiGenScopeArray` | 37.85 |
| `vpiGenScope` in an array | `vpiIndex`, `vpiGenScopeArray` | `vpiIndex` | 37.85 |
| `vpiNamedEventArray` | `vpiLeftRange`, `vpiRightRange` | `vpiNamedEvent`, `vpiRange` | 37.27 |
| `vpiVirtualInterfaceVar` | `vpiExpr`, `vpiActual`, `vpiTypespec` | | 37.29 |
| `vpiInterfaceTypespec` | `vpiParent` | `vpiParamAssign` | 37.30 |

**The scope of an object.** `vpiScope` gives the nearest scope that declares the object. This can be an instance, a package, a generate block, a task or function, a named block, an unnamed block that declares something, a clocking block or a modport. An object in a generate block, a clocking block, an interface, a modport or a program also gives that scope by its type. For example, `vpi_handle(vpiModport, io)` gives the modport that declares the `vpiIODecl` (37.7, 37.13). It gives NULL if the declaration belongs to another kind of scope.

**Clocking blocks.** One without a name (14.3) has no `vpiName` and no `vpiFullName`, and is found through its scope. `vpiInputSkew` and `vpiOutputSkew` give a delay control, whose `vpiDelay` is the constant as written; `#1step` has the constant type `vpiOneStepConst`. `vpiInputEdge` and `vpiOutputEdge` give the edge of a skew. They describe the declaration: a signal without a skew of its own gives NULL and `vpiNoEdge`, and the block gives its default. `vpiDefaultClocking` and `vpiDefaultDisableIff` give what holds in the instance (14.12, 16.15), and `vpiGlobalClocking` the clocking block that 14.14 finds, in the instance or above it.

**Generate blocks.** The blocks of a loop form a `vpiGenScopeArray`, whose `vpiSize` is their number. Each has `vpiArrayMember` 1 and its index. A loop that uses a declared `genvar` shares it with the other loops that do; a `genvar` in the loop's own header belongs to that loop. A block without a name has the name of 27.6 and `vpiImplicitDecl` 1.

**Virtual interfaces.** `vpiActual` is the instance that the variable holds now, or its modport when the type names one, and NULL while it is null. `vpiExpr` is the initializer of the declaration. `vpiIsModPort` tells whether the type names a modport. The typespec of a type with a modport has as `vpiParent` the typespec without it, and `vpiParamAssign` gives the parameters whose values differ from the defaults. As an expression, the name of an interface is the `vpiInterface`, and that of a modport, `bus.r`, the `vpiModport` (amended 2026-12-27). One that begins with a port of the module is a `vpiRefObj`, whose `vpiName` is as written and whose `vpiActual` is the interface, the element of the array or the modport that the name chooses.

**Tasks and functions that modules define for an interface (37.8; approved 2026-12-27 under the maintainer's standing approval).** An interface has one `vpiInterfaceTfDecl` for each task or function that it declares `extern` or that only the `export` of a modport declares. `vpiAccessType` is `vpiForkJoinAcc` for an `extern forkjoin` task and `vpiExternAcc` for the others. `vpi_iterate` with `vpiTask` or `vpiFunction` gives every definition, each a `vpiTask` or `vpiFunction` of the module that has it, and `vpi_handle` the first of them; without a definition both give NULL. The `vpiTask` or `vpiFunction` of a call is the definition that it runs, and NULL for a call that runs those of several modules, or that goes through a virtual interface to such a method, as no one routine is what the source names. The full name of a definition has the port, as in `top.mem.bus.read` (25.7.4).

**Net aliases (37.76).** `alias a = b = c` gives one `vpiAliasStmt` for each name but the last, `a = c` and `b = c`.

**Imports (37.12, detail 4).** `vpiImport` gives, by name, what the scope uses of the packages it imports from: parameters, variables, events, tasks, functions, typedefs, enumeration constants, `let` and sequence declarations. What an import only makes visible is not given.

**Packages and compilation units (3.12.1, 37.10).** Every package except `std` is an object, whatever it declares, and so is every compilation unit: a package with the name `$unit` and `vpiUnit` 1. `vpi_iterate(vpiInstance, NULL)` gives them after the top-level instances, a unit without declarations too; each file is a unit of its own, or all of them are one with `--single-unit`. A unit has the relations of a package, and the full names of what it declares begin with `$unit::` (detail 5). Two units can give one full name to two objects, so `vpi_handle_by_name` finds none of them without a scope; with a unit, or something in it, as the scope it finds what that unit declares.

**Not provided yet.** The static variables of a task or function that nothing calls have no object, as kirimasim lowers only the subroutines that are called.

### Classes and constraints

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), the second half of part V5). It adds to "The object model" and "Scopes". Where they differ, this section holds.*

**Two objects for a class.** A `vpiClassDefn` is a class as the source defines it, and a `vpiClassTypespec` is a class whose parameters have values. A class without parameters has one of each; a class with parameters has one definition and a typespec for each specialization that the design uses. `vpi_iterate(vpiClassDefn, scope)` gives the classes that a scope declares, and from NULL those of the whole design. Classes of `std` have no definition: the typespec of a `mailbox`, a `semaphore` or a `process` says so by `vpiClassType`.

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| `vpiClassDefn`, `vpiClassTypespec` | `vpiExtends` | `vpiVariables`, `vpiNamedEvent`, `vpiNamedEventArray`, `vpiMethods`, `vpiConstraint`, `vpiParameter`, `vpiTypedef`, `vpiInternalScope` | 37.31, 37.32 |
| `vpiClassDefn` | | `vpiClassTypespec`, `vpiDerivedClasses`, `vpiClassDefn` | 37.31 |
| `vpiClassTypespec` | `vpiClassDefn` | `vpiParamAssign`, `vpiVirtualInterfaceVar` | 37.32 |
| `vpiExtends` | `vpiClassTypespec` | `vpiArgument` | 37.31 |
| `vpiConstraint` | | `vpiConstraintItem` | 37.34 |
| `vpiConstraintOrdering` | | `vpiSolveBefore`, `vpiSolveAfter` | 37.34 |
| `vpiDistribution` | `vpiExpr` | `vpiDistItem` | 37.34 |
| `vpiDistItem` | `vpiValueRange`, `vpiWeight` | | 37.34 |
| `vpiImplication`, `vpiConstrIf`, `vpiConstrIfElse` | `vpiCondition` | `vpiConstraintExpr`; `vpiElseConst` of `vpiConstrIfElse` | 37.38 |
| `vpiConstrForEach` | `vpiVariables` | `vpiLoopVars`, `vpiConstraintExpr` | 37.38 |
| `vpiSoftDisable` | `vpiExpr` | | 37.38 |

**What a definition says.** The definition of a class with parameters describes its default specialization, or one that the design has when the parameters have no defaults. Its members have no values. The types that it gives are as the source writes them: a base `base#(N * 2)` has a `vpiParamAssign` whose right side is the operation `N * 2`, while the typespec of the specialization gives the base with its value. A class declared in a class with parameters has one definition too, and a typespec for each specialization around it.

**Members.** `vpiVisibility`, `vpiRandType`, `vpiConstantVariable` and `vpiAutomatic` tell how a property is declared, and `vpiVisibility`, `vpiVirtual`, `vpiMethod` and `vpiAccessType` a method. `vpiAccessType` is `vpiExternAcc` when the body is outside the class. The methods that a class has without a declaration are not given. `vpi_handle(vpiClassDefn, member)` and `vpi_handle(vpiClassTypespec, member)` give the class back. A static property of a specialization is the variable itself, with its value; one that is not static has a value only in an object.

**Names.** A method, a parameter, a constraint and a static property have the full name `<class>::<name>`. In a specialization the class is written with its values, as in `top.box#(7,byte)::one`. `vpi_handle_by_name` finds the members of definitions by the name without values, and the static properties of specializations.

**Constraints.** `vpiConstraint` gives the constraint blocks in the order of the source, an `extern` one at its prototype, and from NULL those of all definitions. The items are objects of the kinds above, distributions or plain expressions. `vpiSoft` is 1 of a soft one. An item of a distribution without a weight has the weight 1 and `vpiEqualDist` (18.5.3); its `default` has no `vpiValueRange`. A constraint `unique {…}` has no object, since clause 37 has none for it. In-line constraints are not given (37.31, detail 3).

**Allocation.** `vpiAllocScheme` of a variable outside classes is `vpiAutomaticScheme` when it is automatic and `vpiOtherScheme` when not (37.3.7).

The objects of classes, with the values of their members, are in "Objects of classes".

### Assertions

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), the static half of part V6). It adds to "The object model" and "Scopes". Where they differ, this section holds.*

| Object | One | Many | Clause |
| --- | --- | --- | --- |
| `vpiAssert`, `vpiAssume`, `vpiCover`, `vpiRestrict` | `vpiProperty`, `vpiPropertySpec`, `vpiPropertyInst`, `vpiClockingEvent`, `vpiClockingBlock`, `vpiStmt`, `vpiElseStmt` | | 37.50 |
| `vpiExpectStmt` | `vpiPropertySpec`, `vpiStmt`, `vpiElseStmt` | | 37.73 |
| `vpiPropertyDecl` | `vpiPropertySpec` | `vpiPropFormalDecl`, `vpiVariables` | 37.51 |
| `vpiPropertyInst` | `vpiPropertyDecl`, `vpiDisableCondition` | `vpiArgument` | 37.51 |
| `vpiPropertySpec` | `vpiClockingEvent`, `vpiDisableCondition`, `vpiPropertyExpr` | | 37.52 |
| `vpiClockedProp` | `vpiClockingEvent`, `vpiPropertyExpr` | | 37.52 |
| `vpiCaseProperty` | `vpiCondition` | `vpiCasePropertyItem` | 37.52 |
| `vpiCasePropertyItem` | `vpiPropertyExpr` | `vpiExpr` | 37.52 |
| `vpiSequenceDecl` | `vpiExpr` | `vpiSeqFormalDecl`, `vpiVariables` | 37.53 |
| `vpiSequenceInst` | `vpiSequenceDecl` | `vpiArgument` | 37.54 |
| `vpiPropFormalDecl`, `vpiSeqFormalDecl` | `vpiTypespec`, `vpiExpr` | | 37.51, 37.53 |
| An expression in a sequence, `vpiSequenceInst`, a formal argument | | `vpiMatchItem` | 37.54 |
| `vpiMulticlockSequenceExpr` | | `vpiClockedSeq` | 37.56 |
| `vpiClockedSeq` | `vpiClockingEvent`, `vpiExpr` | | 37.56 |
| `vpiLetDecl` | `vpiExpr` | `vpiSeqFormalDecl`, `vpiExpr` | 37.57 |
| `vpiLetExpr` | `vpiLetDecl` | `vpiArgument` | 37.57 |

**Which assertions (37.49, 39.3.1).** `vpi_iterate(vpiAssertion, NULL)` gives every assertion statement of the design, concurrent and immediate, and every instance of a property or a sequence that such a statement or an `expect` statement uses. An instance inside a declaration is not given, since it belongs to no assertion of its own. From a module, an interface, a program or another scope the iteration gives what is inside it, but not what is in the instances below it. `vpiConcurrentAssertion` gives the concurrent assertions that the scope itself has. An `expect` statement is a statement and no assertion. A label names an assertion, and `vpi_handle_by_name` finds it; it is not a scope. An assertion without a label has the name NULL. The assertions of checkers are not given yet.

**Places.** `vpiStartLine`, `vpiColumn`, `vpiEndLine` and `vpiEndColumn` tell where an assertion or an instance is written, from its label to its last character.

**The property.** `vpiProperty` is a `vpiPropertyInst` when the assertion has a declared property and nothing more, and a `vpiPropertySpec` otherwise. A `disable iff` belongs to the object that has it: the spec, or the instance whose declaration says so. A `default disable iff` is the `vpiDefaultDisableIff` of the instance.

**The clock.** `vpiClockingEvent` of an assertion is its leading clock, whether it is written in the assertion or in what it instantiates, or taken from the process or the default clocking. `vpiIsClockInferred` is 1 in the last two cases. `vpiClockingBlock` is the clocking block that the clock comes from. A `vpiPropertySpec` has a clocking event only when it begins with one. An event `@(cb)` is the clocking block.

**Operations.** A sequence and a property are operations with the `vpiOpType` of Annex M. `a ##1 b ##2 c` is the delay of `c` after the delay of `b` after `a`. The bounds of a delay or a repeat are operands after the others: the expression as written, one for a single number and two for a range; `$`, `*` and `+` give an unbounded constant for what has no end. `vpiOpStrong` is 1 for an operator or a sequence that is written as strong, and 0 for others, also where the statement makes a sequence strong or weak (16.12.2). An operation of sequences or properties has no `vpiDecompile`, and its operands have one when they are expressions.

**Several clocks (37.56).** A sequence that has clocks of its own is a `vpiMulticlockSequenceExpr` with one `vpiClockedSeq` for each part that has one clock, so one with a single leading clock has one part. The `##0` or `##1` between two parts is what joins them and has no object. A clock inside a property makes a `vpiClockedProp`.

**Match items and strength.** What an expression names is one object, wherever it is named. The items that a match executes and `vpiOpStrong` belong to one place, so the expression there is an object of its own that `vpi_compare_objects` finds equal to the named one.

**Declarations.** A declaration describes itself with its formal arguments in place of what an instance gives: an operand that names one is the `vpiPropFormalDecl` or the `vpiSeqFormalDecl`. The direction of an argument is `vpiNoDirection` unless it is a local variable argument. Its `vpiExpr` is the default. `vpiVariables` gives the variables of the body.

**Let (37.57).** The operand that uses a `let` is a `vpiLetExpr`. Its arguments are what the declaration's expression has in the places of the formal arguments, with defaults. When the expression does not name every formal argument there are no arguments. The value of a `vpiLetExpr` is that of its expression, so it needs part V8 when that is an operation.

### Callbacks and controls of assertions

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-object-model-proposal.md), the second half of part V6). It adds to "Assertions" and to "Assertion control" of [ASSERTION_COVERAGE_SPEC](ASSERTION_COVERAGE_SPEC.md).*

**Two ways to hear of assertions (39.4).** `vpi_register_assertion_cb` places a callback on one assertion statement. `vpi_register_cb` places one on the assertion system, with a reason of Table 20-8 whose name has `Sys`. Both return a handle for `vpi_remove_cb`.

| Reason of a callback on an assertion | When | `attemptStartTime` | Detail |
| --- | --- | --- | --- |
| `cbAssertionStart` | An attempt begins | yes | |
| `cbAssertionSuccess`, `cbAssertionVacuousSuccess` | An attempt succeeds, not vacuously or vacuously (16.14.8) | yes | |
| `cbAssertionFailure` | An attempt fails | yes | `failExpr` |
| `cbAssertionDisabledEvaluation` | `disable iff` ends an attempt | yes | |
| `cbAssertionStepSuccess`, `cbAssertionStepFailure` | An attempt whose steps are enabled goes on at a clock event; either reason places a callback on both | yes | `step` |
| `cbAssertionKill` | `vpiAssertionKill` or `$assertkill` ends an attempt, once for each | no | |
| `cbAssertionLock`, `Unlock`, `Enable`, `Disable`, `Reset` and the six of the actions | A control reaches this assertion by name | no | |

**Which objects.** Every concurrent and immediate assertion statement takes all of these. A `vpiPropertyInst` or a `vpiSequenceInst` takes the first, the success and the failure. It is supported where the instance is the whole property of an assertion, apart from its clock and its disable condition; then its attempts are those of the assertion. A vacuous success is not told to an instance, since it has no reason for it. An instance inside a declaration is accepted and never starts (39.4.2). One that is only a part of the property is refused with an error, since kirimasim gives it no attempts of its own.

**When a callback runs.** That of a concurrent assertion runs in the Observed region, before the actions of the attempts. That of an immediate assertion runs when the statement does, and that of a deferred one has its result when the report matures. A deferred result that is flushed (16.4.2) is not told. `cb_time` is the time of the event. For an assertion with a function of the next tick of the global clock, the callbacks run at that tick and `cb_time` stays the time of the event (39.4.2.1). A callback may do what a system task may, and may add and remove callbacks. One that is placed during an event hears of the next.

**The failing expression.** `failExpr` is the expression that did not match at the last clock event of the attempt. When the attempt reads several there, it is the last one that did not. When no single expression decides, as for a negated property, it is the last one that matched. Without any, it is the property.

**Steps.** `vpi_control(vpiAssertionEnableStep, assertion, start, vpiAssertionClockSteps)` enables the steps of the attempt that begins at `start`, before or after it begins. A step names the expressions that were read, the matched ones first, and after a failure the one that did not match last. The states are 0 for the origin, 1 for success, and other numbers for what is left of the attempt. The same rest has the same number during a run. The numbers say nothing more, and may change between versions. A clock event at which an attempt reads nothing and stays as it is gives no step.

**Controls (39.5).** Each one does what the control task of 20.11 does, and passes through the same place in the kernel.

| Control | One assertion | The assertion system | Task |
| --- | --- | --- | --- |
| Lock, unlock | `vpiAssertionLock`, `Unlock` | `vpiAssertionSysLock`, `SysUnlock` | `$assertcontrol` 1, 2 |
| On, off | `vpiAssertionEnable`, `Disable` | `vpiAssertionSysOn`, `SysOff` | `$asserton`, `$assertoff` |
| Kill | `vpiAssertionKill` with the start of the attempt | `vpiAssertionSysKill` | `$assertkill` |
| Actions | six, such as `vpiAssertionDisablePassAction` | six, such as `vpiAssertionSysDisablePassAction` | `$assertpassoff` and the others |
| Reset | `vpiAssertionReset` | `vpiAssertionSysReset` | none |
| End | none | `vpiAssertionSysEnd` | none |

- **Scope.** A control of the system takes NULL or a scope. A scope stands for the assertions in it and in the instances below it.
- **What it reaches.** The kinds of assertion that `$assertoff` without arguments reaches: concurrent, simple immediate and both deferred kinds, but no `expect` and no violation report.
- **Kill.** `vpiAssertionKill` ends one attempt and leaves the assertion on. `vpiAssertionSysKill` ends all and turns the assertions off, as `$assertkill` does.
- **Reset.** It discards the attempts without telling of them, and turns the assertion on with all its actions. That of the system also removes the callbacks on steps, of locked assertions too.
- **End.** It discards the attempts, removes every callback and leaves the assertions off; no later control has an effect. The end of a scope ends only the assertions there.
- **Locked.** A locked assertion ignores every control but unlock and end.
- **Too early.** A control of one assertion is refused with an error until `cbAssertionSysInitialized` has returned (39.5.2).

**Who hears of a control (Table 20-8).** A control of one assertion, or a control task with a list, tells each assertion that it reaches. A control of the system without a scope, or a control task without a list, tells the system once. `$assertkill` with a list tells an assertion of the attempts that it kills, then `cbAssertionReset`, then `cbAssertionDisable`.

**The run.** `cbAssertionSysInitialized` follows `cbStartOfSimulation`, and `cbAssertionSysOn` follows it unless the application turned the assertions off. `cbAssertionSysEnd` follows `cbEndOfSimulation`, unless `vpiAssertionSysEnd` came before. After it, a registration fails with an error.

**Not provided yet.** The assertions of checkers have no objects, and so neither callbacks nor controls by a handle.

### Callbacks on statements

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-running-objects-proposal.md), part V7a).*

`vpi_register_cb` takes these reasons of 38.36.1. The object of the call names the statements, which are chosen when the callback is registered. One callback stands for all of them, behind one handle.

| Reason | When | Object of the registration | `obj` in the call | `value` |
| --- | --- | --- | --- | --- |
| `cbStmt` | A statement is about to execute | A statement, a process, a scope or an instance | The statement | NULL |
| `cbForce`, `cbRelease` | A `force` or `release` has executed | The statement, a whole variable or net, a bit of a net, or NULL for all in the design | The statement | That of the left-hand side |
| `cbAssign`, `cbDeassign` | A procedural `assign` or `deassign` has executed | The statement, or a whole variable | The statement | That of the left-hand side |
| `cbDisable` | A `disable` has ended the activity of what it names | A named block, a task, a function, or the call of a system task or function inside one of these | The registered object | NULL |
| `cbValueChange` | An event has been triggered | A `->` or `->>` statement | The statement | NULL |

**What a scope holds (38.36.1.3).** A callback on a process or a scope hears of every statement in it, also in the blocks inside it. That on an instance does not hear of the instances below it. A routine or a class has its own statements, wherever it is called: a callback on a module hears of the call, and one on the routine of what the routine does. The statements of a class belong to its definition, and one callback hears of every specialization.

**Order.** A statement is told before the statements in it, and a callback runs in the process that executes the statement. A callback that is placed on a statement during a callback of that statement hears of the next execution. After a callback that ends the simulation or the process, the statement does not execute.

**Loops (Table 38-6).**

| Loop | Told |
| --- | --- |
| `while` | Before each evaluation of the condition |
| `for` | Before the header is evaluated, and then before the step of each iteration |
| `repeat`, `forever` | At the start, and before each later iteration |
| `do`-`while` | At the start, and before each evaluation of the condition (the table does not name it) |
| `foreach` | At the start only (the table does not name it) |

An assignment in the header of a `for` is a statement of its own.

**An event control that starts a process.** The `@` of `always @(posedge clk)` is a statement, and the process waits at it from the start of the simulation. A callback that is registered by then is called at the start, and again each time the process comes back to it.

**Left-hand sides.** A callback on a signal hears of the statements whose left-hand side has a bit in common with it. The value of a concatenation is that of all its parts. The format of the value follows the registration, as for `cbValueChange`. A force by `vpi_put_value` is no statement and is not told.

**What is refused.** The registration fails with a reason for an object of another kind, for a bit-select of a variable (38.36.1), and for a statement that never has the reason.

**The run.** Generated code does not stop at statements. The first of these callbacks therefore leaves the rest of the run to the VM, where only an instruction with a callback pays for it.

**Not provided yet.** The statements inside `randcase` and `randsequence` have no objects, and so no callbacks.

### Threads and frames

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-running-objects-proposal.md), part V7b).*

A thread is a process that exists now: an `initial`, `always` or `final` procedure, or a branch of a `fork` (37.44). A frame is a scope that a thread has entered and not left (37.43). An example, stopped at `$show`:

```
initial begin : main            thread ─ vpiOrigin ─▶ begin : main
  automatic int a = 1;            │
  t(a + 1);                       ├─ frame of the initial    vpiStmt ─▶ begin : main
end                               ├─ frame of main {a = 1}   vpiStmt ─▶ t(a + 1);
task automatic t(input int b);    └─ frame of t    {b = 2}   vpiStmt ─▶ $show;      (vpiActive)
  $show;
endtask
```

**What has a frame.** Every procedure, every activation of a task, function or method, and every block with a name or a declaration, including the scope of the variable of a `for` or `foreach`. A block with neither is no scope and has no frame, so a branch of a `fork` that is such a block, or one statement, is a thread without a frame until it enters a scope.

| From | Relation | Gives |
| --- | --- | --- |
| NULL | `vpi_iterate(vpiThread, …)` | All threads |
| NULL | `vpiFrame` | The innermost frame of the running thread, or NULL |
| Thread | `vpiParent`, `vpi_iterate(vpiThread, …)` | The thread that made it, while that one exists, and those that it made |
| Thread | `vpiOrigin` | The outermost statement of its body |
| Thread | `vpiFrame` | Its innermost frame |
| Frame | `vpiThread`, `vpiParent` | Its thread, and the frame around it |
| Frame | `vpiOrigin` | The call that activated it, the block, or for a procedure the instance or generate scope that has it |
| Frame | `vpiStmt` | The statement that executes in it or waits. For a frame with others inside it, that is the call or the block that activated the next one. While a frame begins or ends, it is the block, or NULL for a procedure or a routine |
| Frame | `vpi_iterate(vpiAutomatics, …)` | Its automatic variables, events and arrays of events, in the order of their declarations, with the arguments and the variable of a function's result |
| Automatic variable | `vpiFrame` | Its frame |

`vpiActive` is 1 for the running thread, and for the innermost frame of any thread.

**When threads exist.** The procedures are threads from the start of the simulation, before any of them executes. A `final` procedure is one from its execution on. The frame of a procedure begins with its execution, or at the start when the procedure first waits at its list of triggers. A branch is a thread from the execution of the `fork` on, and one of an ended thread has no parent.

**Automatic variables.** A variable of a frame has the type, name and properties of its declaration, `vpiHasActual` 1, and `vpiAllocScheme` `vpiAutomaticScheme`. Its value and its bits, elements and members can be read, and written with `vpiNoDelay`. A `ref` argument is the variable that it refers to. The declaration alone, as `vpi_handle_by_name` gives it, has no value (37.3.8). A value-change callback and a put with a delay are refused (37.43, details 2 and 3).

**Callbacks (38.36.1).** `obj` in the call is the thread or the frame, and `value` is NULL.

| Reason | When | Object of the registration |
| --- | --- | --- |
| `cbStartOfThread` | A thread has been made, before it executes | NULL |
| `cbEnterThread` | A thread goes on after it was suspended; its first execution is not told | NULL for all, or a thread |
| `cbEndOfThread` | A thread ends, after its frames | NULL for all, or a thread |
| `cbStartOfFrame` | The declarations of a scope are initialized, before its first statement | NULL |
| `cbEndOfFrame` | A scope is left; its variables can still be read | NULL for all, or a frame |
| `cbEndOfObject` | A thread or a frame ends, after the callback above | A thread or a frame |

When a jump, a `return` or a `disable` leaves several scopes, their frames end from the innermost out. A `disable` that ends threads ends the frames of each before the thread, and a thread before those that it made.

**Handles.** A thread and a frame have one handle each, also when they are reached in different ways. When one ends, its handle, those of its variables and of their parts, and the iterators over them become invalid, and an operation on one fails with a reason. The value of such a handle is not used again.

**The run.** Nothing is noted until an application asks for a thread or a frame or registers one of these callbacks. From then on the VM executes the rest of the run, as for the callbacks on statements.

**Not provided.** An automatic variable of an unpacked structure type is not listed. A `ref` argument that refers to an element of a dynamic array, queue or associative array or to a property has no value. An application that asks for the first time inside a value-change callback of the running thread learns the frames of this thread when the thread next stops. The activation of a user-defined resolution function has no frame.

### Objects of classes

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-running-objects-proposal.md), part V7c).*

An object of a class (`vpiClassObj`) exists from its construction until the memory manager reclaims it (37.33). An application reaches it through a class variable:

```
top.p (declared Packet) ── vpiClassObj ──▶ object ── vpiClassTypespec ──▶ LinkedPacket
   │                                         │
   └─ vpiClassTypespec ──▶ Packet            └─ vpiVariables ──▶ the members of Packet, then those of LinkedPacket
```

| From | Relation or property | Gives |
| --- | --- | --- |
| Class variable | `vpiClassObj` | The object that it refers to now, or NULL |
| Object, class variable | `vpiObjId` | A number that no other object has while this one lives; 0 for a variable that is null. `vpi_get` gives it while it fits in 32 bits, and `vpi_get64` always |
| Object | `vpiClassTypespec` | The class that it was created with |
| Object | `vpiVariables`, `vpiNamedEvent`, `vpiNamedEventArray`, `vpiMethods`, `vpiConstraint`, `vpiParameter`, `vpiInternalScope` | The members, static ones too. Those of the first base class come first. A method or constraint that a derived class declares again is given once, as the derived class has it (8.20, 18.5.2). A property that is declared again is another one, and both are given (8.14) |
| Object | `vpiVirtualInterfaceVar` | The virtual interfaces, each element of an array separately (37.33, detail 7) |

**Members.** A property that is not static is a variable of this object. It has the type, name and properties of its declaration, `vpiHasActual` 1, `vpiAllocScheme` `vpiDynamicScheme`, and no full name (37.17, detail 25). `vpiIsRandomized` tells whether `rand_mode` leaves it active (of an array, the mode of the array itself), and `vpiIsConstraintEnabled` of a constraint the same of `constraint_mode` (18.8, 18.9). Its value and its bits, elements and members can be read, and written with `vpiNoDelay` unless the property is `const`. A put with a delay is refused. A static property is the variable itself, with its full name.

**Names.** `vpi_handle_by_name` finds a member behind a class variable, as in `top.p.id` or `top.p.next.id` (37.33, detail 9). The class with which the variable is declared says what the name means (8.15). The member is that of the object to which the variable refers at the time of the call, and stays so when the variable changes. While the variable is null, there is none.

**Prefixes (37.61).** `vpiPrefix` gives the class variable, the virtual interface or the clocking block before a name in the source or in the name given to `vpi_handle_by_name`. It is NULL without one, and for a member that was reached from its object. Behind a class variable or a virtual interface, `vpiAllocScheme` is that of the prefix, and `vpiHasActual` is 1 while the prefix refers to something. `vpiParent` of such a member is the prefix too (37.17, detail 26). `vpiHasActual` is not provided behind an index that the run gives, as in `a[i].m`. A task or function that is called through a virtual interface is a `vpiTaskCall` or `vpiFuncCall` with this prefix, not a call of a method.

**Callbacks (38.36.1).** `obj` in the call is the object, and `value` is NULL.

| Reason | When | Object of the registration |
| --- | --- | --- |
| `cbCreateObj` | An object of the class has been constructed, after its constructor has returned, or copied by `new` with an object | A class typespec |
| `cbReclaimObj` | An object is about to be reclaimed; its members can still be read. `time` is NULL | A class typespec, or an object |
| `cbEndOfObject` | The same, after the callback above | An object |
| `cbValueChange` | A property has another value | A property with one value that is not a string, or a class variable in an object |

A class typespec stands for the objects created with exactly this class, and not for those of derived classes. A callback on one object, or on its property, ends with the object.

**When an object is reclaimed.** A handle does not keep an object (37.3.8). An object that the design no longer refers to is reclaimed at some collection, and by default a collection runs only when the memory has grown ([UNSPECIFIED_BEHAVIOR](UNSPECIFIED_BEHAVIOR.md), J10). A small design may therefore end before any object is reclaimed, and the objects that exist at the end of the simulation are not told. `--collect=every-safe-point` collects at each safe point, and an application then hears of an object soon after the design has lost it. When the callbacks have returned, the handles of the object, of its members and of their parts, and the iterators over them are invalid, and an operation on one fails with a reason. The value of such a handle is not used again.

**The run.** Nothing is noted until an application asks for an object or registers one of these callbacks. Generated code goes on executing.

**Not provided yet.** A property of an unpacked structure type is not listed. An expression with a prefix has no value where it stands in the source, only as an argument of a running call.

### Waiting processes

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-running-objects-proposal.md), part V7d).*

`vpi_iterate(vpiWaitingProcesses, …)` gives the threads that wait at a synchronization object at the time of the call, and `vpi_iterate(vpiMessages, …)` what a mailbox holds:

```
          vpiWaitingProcesses                      vpiMessages
event ──────────┐                        mailbox ─────────────▶ message 1, message 2, …
semaphore ──────┼──▶ thread, thread, …     (object)              in the order in which get takes them
mailbox ────────┘
```

| From | Relation | Gives |
| --- | --- | --- |
| Named event | `vpiWaitingProcesses` | The threads that the next `->` of the event would wake or whose condition it would look at: `@e`, `@(e or f)`, `@(e iff c)`, `wait (e.triggered)`, `wait_order`, an assignment with `@e`, and a procedure with `e` in its list of triggers (37.27, detail 1) |
| Object of a semaphore | `vpiWaitingProcesses` | The threads in `get` (37.33, detail 3) |
| Object of a mailbox | `vpiWaitingProcesses` | The threads in `get` and `peek`, and those in `put` while the mailbox is full (37.33, detail 3) |
| Object of a mailbox | `vpiMessages` | Its messages (37.33, detail 4) |

A thread is that of "Threads and frames" above. When no thread waits, when the mailbox is empty, when the event is null, and for an object that is neither a semaphore nor a mailbox, there is nothing to iterate and `vpi_iterate` gives NULL without an error. A thread that has been ended while it waits, by `disable` or by `process::kill`, waits no longer. What a nonblocking assignment with an event control waits for is not a thread. The threads that wait at one object are given in no fixed order.

**After an assignment to an event.** An event variable that has been given another event stands for that event (15.5.5.1), so both names give the same threads.

**Messages.** A message is a variable of the type that the mailbox was declared with. Its value, its typespec and its bits can be read. It has no name, no index and no parent, since the source names nothing that holds it. A handle stands for a place in the mailbox, counted from the one that `get` takes next. After a `get` it therefore gives the message that has moved to this place, and the default value of the type when there is none, as an element beyond the end of a queue does (7.4.5).

**Not provided yet.** Messages of a type that is not integral, such as class handles, strings, reals and unpacked structures, are refused with a reason. The mailbox needs the type of its messages, so that of an untyped `mailbox` is unsupported in the design itself. A message cannot be written and takes no value-change callback.

### Module paths, timing checks and their delays (P6 M7)

*Approved 2026-12-06 under the maintainer's standing approval of the recommended choices ([M7 proposal](../notes/p6-vpi-delays-proposal.md), sections 2 to 4, which give the full rules). Where this section and the proposal differ, this section holds. The objects are implemented in M7 step 1 and `vpi_get_delays` in step 2 (2026-12-06, [record](../notes/p6-vpi-delays-execution.md)); `vpi_put_delays` on module paths in step 3 and on timing checks in step 4 (same day, same record), which ends M7.*

**Objects.** With reflection on (a VPI library loaded, or a DPI context import), each module instance gives its path declarations by `vpi_iterate(vpiModPath, instance)` and its timing checks by `vpi_iterate(vpiTchk, instance)`, in source order (37.39, 37.40). One `vpiModPath` object stands for one declaration as written, with all its terminals: `vpiModPathIn`, `vpiModPathOut` and `vpiModDataPathIn` iterate its terminals of type `vpiPathTerm`. A `vpiTchk` gives its terms of type `vpiTchkTerm` by `vpiTchkRefTerm` and `vpiTchkDataTerm`, and its notifier by `vpiTchkNotifier`. A term gives by `vpiExpr` the net, or the one bit of it, that it names, and otherwise the expression as written, such as a part-select. The properties are those of the proposal's section 2: path type, polarity, data polarity, `vpiModPathHasIfNone` (1 for a path declared with `ifnone`), the direction and edge of a path term, the type of a check and the edge of its terms. The data source of an edge-sensitive path gives the direction of the port it names, and `vpiNoDirection` when it names a net that is no port or is an expression (decided with step 1 under the standing approval). `vpiCondition` gives the condition of a module path or of a term of a check; an unconditional or `ifnone` path has none. `vpiDelay` gives the delay as written, or the list of the delays, of a path, and the limits of a check. `vpi_iterate(vpiExpr, check)` gives the arguments of the check in order: its events as terms, and the others as expressions (37.40; these expressions since P5 V8d). Specify blocks in interfaces, `vpiName` and `vpiFullName` fail with a reason. With `--timing-checks=off` no check is lowered, so there are no check objects; with `--negative-timing-checks=on` a check's terms name the nets as written, not the delayed signals.

**Variable output at the root (O12, 38.10, 38.32).** A path ending at
a variable output applies its delays as the value leaves the instance.
At a top-level port without a receiving connection there is no such
transfer. When this leaves a path with no runtime rows, both delay
operations fail with a reason identifying the missing transfer. This
can happen even when the module drives the variable. The declared path
remains visible. A connected output and a net output retain their rules.

**`vpi_get_delays` and `vpi_put_delays`** (38.10, 38.32) on module paths and timing checks; [below](#delays) are the other objects and `mtm_flag`. `time_type` is `vpiScaledRealTime`, in the time unit of the object's module, or `vpiSimTime`, in ticks of the global precision. A path takes 1, 2, 3, 6 or 12 delays: reading *n* gives the first *n* of the twelve transitions in the order of 30.5.1, and writing *n* sets the twelve as a declaration with *n* values does, for every pair of the declaration's terminals. With `pulsere_flag`, each delay comes with its reject and error limits in ticks; a percentage reads as the least whole number of ticks not below it, and a write of delays alone keeps the limits as times. A check takes as many values as it has limits (one, or two for `$setuphold`, `$recrem`, `$fullskew` and `$nochange`, whose two are its offsets), read as written in the source, before O11 and O14 change them. A write accepts the values the run takes as written: non-negative ones, any start offset of `$nochange`, and, with `--negative-timing-checks=on`, any limit of a `$setuphold` or `$recrem` (since P6 M6 step 2b). A write to a check whose instance has delay lines (SIR_SPEC.md, P6 M6 step 2b) makes the kernel solve O14 again for that instance; if the solve passes the largest time, the write fails with a reason and changes nothing. A path whose output no driver in its module drives has nothing to delay (O12), so reading or writing its delays fails with a reason. A path's delays are given from the start of simulation, as the run makes the rows of paths after `cbEndOfCompile`; before, the call fails with a reason. A check's limits are given from the end of compilation (both decided with step 2 under the standing approval). `append_flag`, `vpiSuppressTime` and a write in `cbReadOnlySynch` fail with a reason; until P6 M6 step 2b, so did a write to a check whose delayed signals O14 had solved. Every check is made before anything is written or changed. A write applies to the path transitions scheduled after it and to the events that checks evaluate after it (UNSPECIFIED_BEHAVIOR M7).

**`vpi_user.h`** gains `s_vpi_delay`, `p_vpi_delay`, the two routines and the numbers of Annex K that M7 implements, written anew and checked at compile time against the standard, as in slice 3.

**Outside M7:** `append_flag`. The delays of other objects and `min:typ:max` came with P5 V8d ([below](#delays)), and the paths between modules with V7e ([below](#paths-between-modules)).

### Paths between modules

*Approved 2026-12-24 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-running-objects-proposal.md), part V7e).*

`vpi_handle_multi(vpiInterModPath, from, to)` gives the path from an output or inout port to an input or inout port that it is connected to (37.37, 38.22). Both can also be bits of ports. `vpi_iterate(vpiPort, path)` gives the two ports, and asking again for the same path gives the same handle.

```
   module a                 module top                module b
┌────────────┐                                     ┌───────────┐
│  output y ─┼──────────────── net n ──────────────┼─ input x  │
└────────────┘                                     └───────────┘
      from ──────────────  vpiInterModPath  ────────────▶ to
```

**Which ports have a path.** A path goes through ports and the nets and variables that they connect, up and down the hierarchy, and through nothing else: not through an assignment, a gate, a switch, an alias or a replication. Through a variable it goes only in the direction of the port. Each bit of `from` has to reach the bit of `to` at the same position. When a connection exchanges bits, the paths are those between the single bits.

| Question | Answer |
| --- | --- |
| The ports are not connected, or are the same port | NULL, without an error |
| `from` is an input, `to` is an output, or the widths differ | An error (38.22) |
| A port of an unpacked type | An error: such a port has no path of its own |

**Delays (38.10, 38.32).** A path takes 2 or 3 delays, rise, fall and turn-off, from the start of simulation. With `pulsere_flag` each comes with its reject and error limits. They are the same delays that `INTERCONNECT` and `PORT` of an SDF file write (32.4.4), and those of the ports inside `to` are written with it. The time unit is that of the module of `to`. A write without limits leaves the limits as they are, also as percentages.

| | Without `--vpi-delays` | With it, or in a design that calls `$sdf_annotate` |
| --- | --- | --- |
| `vpi_get_delays` | 0 for every path | The delays of the path |
| `vpi_put_delays` | An error that names the option | The delays count from the next change of the net |
| A three-state gate with a delay, beside other drivers on a net that an inout port joins | Drives nothing (z) until its first output, as the port is one net with the net outside | Drives x until then, as the two nets are a network (VALUE_SEMANTICS.md 5.3) |

With the option, `vpi_put_delays` still fails with a reason in these cases:

- Something inside `to` drives the net, so that the port is one net with the net outside (23.3.3).
- `to` is not a `wire` or `tri` net, is an array, is made of several names, or is connected to a concatenation.
- A switch joins the net to another one, or a net of another kind is one net with it.

When the bits of a path have different delays, reading the whole path is an error. The path between two bits of the ports gives the delays of each.

### Delays

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/vpi-values-proposal.md), part V8d).*

`vpi_get_delays` and `vpi_put_delays` (38.10, 38.32) know these objects:

| Object | Read | Write | Number of delays |
| --- | --- | --- | --- |
| Module path (37.39) | From the start of simulation | From the start of simulation | 1, 2, 3, 6 or 12 |
| Timing check (37.40) | Yes | Yes | The number of its limits |
| Path between modules (37.37) | From the start of simulation | With `--vpi-delays` | 2 or 3 |
| Input or inout port, or a bit of one (37.13) | From the start of simulation | With `--vpi-delays` | 2 or 3 |
| Primitive (37.35) | Yes | With `--vpi-delays`, from the start of simulation | Read 1 to 3, write 2 or 3 |
| Net, continuous assignment or a bit of one | Yes | No | 1 to 3 |
| Delay control | Yes | No | 1 |

A design that calls `$sdf_annotate` can write all of these without the option. Any other object fails with a reason.

**`mtm_flag` (11.11).** Each delay, reject limit and error limit takes three values, its minimum, typical and maximum. The run uses the one that `--mintypmax` selects, and a read without the flag gives that one.

| Written in the source | The three values |
| --- | --- |
| `1:2:3`, also in parentheses, behind the name of a parameter or `specparam`, or converted | 1, 2 and 3 |
| One value, also from a `defparam` | That value three times |
| An expression with such a delay in it, as `(1:2:3) * 2` | The value of the run, three times |

A write with the flag keeps the three values, and the run takes the selected one. A later write without the flag, or `$sdf_annotate`, gives all three the value that it writes. With both flags the order is that of Tables 38-2 and 38-4: the three delays, the three reject limits, the three error limits.

**Primitives.** The delays are rise, fall and turn-off (28.16). Without a third delay, the turn-off delay is the smaller of the two. A written delay counts from the next change of the output. Pull sources, `tran` and `rtran` take no delay, so they read 0 and cannot be written. Only paths and input ports have reject and error limits.

**Ports.** The delays are those of everything that goes through the port, from any source. They are 0 until something writes them. Reading a port whose bits or sources have different delays is an error, and the paths between its bits and the sources give each. A port that has no path of its own (above) reads 0 and cannot be written.

**Not provided yet.** `append_flag`; writing the delays of paths, ports and primitives before the simulation starts.

### Coverage

*Approved 2026-12-25 under the maintainer's standing approval of recommended options ([proposal](../notes/coverage-control-proposal.md), step 3; part V9 of the [object model plan](../notes/vpi-object-model-proposal.md)).*

An application reads and controls the code coverage of 40.5. The items and their counts are those of the [coverage functions](ASSERTION_COVERAGE_SPEC.md#the-coverage-functions-ieee-1800-2023-403-approved-2026-12-25), so an application, the design and the coverage file agree. `--code-coverage` chooses what is counted, and with `--vpi` it needs no `--coverage=<file>`. Every call reads the signals first, as the functions do.

**What an object holds.** `vpi_get` gives these properties:

| Object | `vpiCoveredMax` | `vpiCovered` | `vpiCoveredCount` | Kind |
| --- | --- | --- | --- | --- |
| A statement | The statements in it, and itself | How many of them have executed | The sum of their executions | `line` |
| A variable or net, a part or a bit of one | Its bits | How many have had both 0 and 1 | For each of these bits its rises or its falls, whichever are more, and at least 1 | `toggle` |
| A state machine | Its states | How many have been reached | How often, in all | `fsm` |
| A state | 1 | 1 when it has been reached | How often | `fsm` |
| An assertion | 1 | 1 when it has succeeded and never failed; for a `cover`, when it has matched | Its successes, without the vacuous ones | `assertion` |

An assertion has also `vpiAssertAttemptCovered`, `vpiAssertSuccessCovered`, `vpiAssertVacuousSuccessCovered`, `vpiAssertFailureCovered`, `vpiAssertDisableCovered` and `vpiAssertKillCovered`, the counts of 40.5.2.

- **Statements.** A block, a fork, a null statement and a declaration are no statements of their own, but a block has those in it. The assignments in the header of a `for` belong to the loop.
- **What is not counted.** `vpiCoveredMax` is there also without `--code-coverage`. When nothing of an object is counted, the other properties are `vpiUndefined` with an error that names the option. This holds also for the bits of arrays and of automatic variables, and for the statements of a class. When some of a statement's statements are counted, their sums are given.
- **Refused.** Reals, strings, containers and unpacked structures have no items. A count that does not fit in an `int` is an error.

**Instances.** `vpiAssertCoverage`, `vpiFsmStateCoverage`, `vpiStatementCoverage` and `vpiToggleCoverage` of a module, interface, program or package instance give how many items of the type are covered in it, without the instances below: what `` $coverage_get(type, `SV_COV_MODULE, instance) `` returns. They are 0 without coverage.

**State machines.** An application gets them with or without `--code-coverage`:

```
instance ── vpi_iterate(vpiFsm) ──▶ vpiFsm ── vpi_iterate(vpiFsmStates) ──▶ vpiFsmHandle: 00, 01, 10
                                      └────── vpiFsmStateExpression ──────▶ state, state[3:2] or {a, b}
```

The machines are those that `--code-coverage=fsm` can measure, from the code or from the [comments of 40.4](ASSERTION_COVERAGE_SPEC.md#state-machine-pragmas-approved-2026-12-25). `vpiName` is the name in the comment, or that of the variable, and `vpiFullName` has the path of the instance before it. The states come in ascending order, and `vpi_get_value` of one gives its encoding. The state expression is the variable, a `vpiPartSelect` or a concatenation, with its present value.

**Controls.**

| Call | Does |
| --- | --- |
| `vpi_control(vpiCoverageStart, type, handle)`, `vpiCoverageStop`, `vpiCoverageReset`, `vpiCoverageCheck` | What `$coverage_control` does for this one instance, or for this one assertion |
| `vpi_control(vpiCoverageSave, type, name)`, `vpiCoverageMerge` | `$coverage_save` and `$coverage_merge` |

`type` is one of the four coverage types, and for an assertion `vpiAssertCoverage`. The result is that of the function. Where the function returns `` `SV_COV_ERROR ``, the result is 0 and `vpi_chk_error` gives the reason.

**Not provided yet.** The statements in `randcase` and `randsequence` have no objects, so the handles of a scope can give fewer statements than `$coverage_get_max`, which counts them. Checkers have neither objects nor coverage.

### Sequential UDP instances

With reflection enabled, a named sequential UDP instance with a single scalar output driver is available by hierarchical name as `vpiUdp`. Its identity is separate from that of the output net and from other instances of the same definition. The instance refers to its own state and driver as established during elaboration. It does not expose the internal storage as a writable variable.

Under the usual simulation write permissions, `vpi_put_value` with `vpiNoDelay` updates the state and its output contribution immediately, including on an instance with a delay. The write leaves the previous input samples in place. The next input transition uses the new state and the normal instance delay. Net resolution and notification use the existing driver path. Other delay modes report a VPI error without changing the state, the output or pending events. IEEE 1800-2023 38.34 and 29, VALUE_SEMANTICS.md 5.9.

This scope excludes combinational UDPs, primitive terminals and table rows.
