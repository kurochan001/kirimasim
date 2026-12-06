# P6 M7: VPI for module paths, timing checks and their delays

[日本語](p6-vpi-delays-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `ece2f5fb`. Status: **approved on 2026-12-06** under the maintainer's standing approval of the recommended choices, all nine items of section 10. Steps 1 to 4 were implemented the same day, which ends M7 ([record](p6-vpi-delays-execution.md)). This is the specification proposal for M7 of the [P6 timing plan](p6-timing-plan.md), whose item 2 put VPI for paths, checks and delays in P6's scope (approved 2026-12-05). M7 needs M1 ([record](p6-module-paths-execution.md)) and M3 ([record](p6-timing-checks-execution.md)); P8 is not approved, so M7 does not wait for P8 M2's static objects. The clauses are 37.39, 37.40, 38.10 and 38.32 of IEEE 1800-2023, with 30.5.1, 30.7 and 31 for what the delays and limits mean and Annex K for the numbers; this text summarizes them and quotes none. With it, VPI_SPEC, SIR_SPEC 6 and UNSPECIFIED_BEHAVIOR (M7) record the approved rules, each saying that they wait for M7's implementation.

## 1. What it adds

- **Four objects:** the module path (`vpiModPath`), its terminals (`vpiPathTerm`), the timing check (`vpiTchk`) and its terminals (`vpiTchkTerm`), with the properties and relations of section 2 (37.39, 37.40).
- **`vpi_get_delays` and `vpi_put_delays`** on module paths and timing checks (38.10, 38.32): the twelve transition delays of a path and their pulse limits, and the limits of a check (sections 3 and 4).
- **`vpi_user.h`** gains `s_vpi_delay`, the two routines and the numbers of Annex K that M7 implements (section 6).

The P5 exit record lists `vpi_get_delays`, `vpi_put_delays` and timing checks among the VPI forms outside P5 ([record](p5-exit.md)). Section 9 lists what stays outside after M7.

## 2. Objects

**Where they are.** The module paths and timing checks of each module instance, from the end of compilation on, when a VPI library is loaded, as the other static objects (VPI_SPEC, "Objects and iteration"). Specify blocks in interfaces are outside, as interface scopes are (VPI_SPEC, slice 3).

**One module path object per path declaration.** The standard gives a module path its input, output and data terminals as iterations (37.39), so one object stands for one declaration as written, with all its terminals; `(a, b *> q, r) = 3;` is one object with two inputs and two outputs. A conditional path and an `ifnone` path are separate declarations and separate objects. Icarus Verilog 13.0 makes one object per pair of an input and an output instead (probe of 2026-12-06).

**Iteration.** New rows of the table of VPI_SPEC, "Objects and iteration":

| Parent | Relation | Gives |
| --- | --- | --- |
| A module instance | `vpiModPath` | Its path declarations, in source order |
| A module instance | `vpiTchk` | Its timing checks, in source order |
| A module path | `vpiModPathIn` | Its input terminals, as written, from the left |
| A module path | `vpiModPathOut` | Its output terminals, as written, from the left |
| A module path | `vpiModDataPathIn` | The data source of an edge-sensitive path (30.4.3); for another path nothing, NULL without an error |

**Handles.**

| Object | Relation | Gives |
| --- | --- | --- |
| Module path, timing check | `vpiModule`, `vpiInstance` | The module instance |
| Path term | `vpiModPath` | Its path |
| Path term, timing check term | `vpiExpr` | The net, or the one bit of it, that the terminal names: a net object or a `vpiNetBit` |
| Timing check | `vpiTchkRefTerm` | The term of its reference event |
| Timing check | `vpiTchkDataTerm` | The term of its data event; for `$width` and `$period`, NULL without an error |
| Timing check | `vpiTchkNotifier` | Its notifier variable; with none, NULL without an error |
| Timing check term | `vpiTchk` | Its check |

**Properties.**

| Object | Property | Value |
| --- | --- | --- |
| All four | `vpiType` | `vpiModPath`, `vpiPathTerm`, `vpiTchk`, `vpiTchkTerm` |
| All four | `vpiLineNo`, `vpiFile` | The position of the declaration (for a term, of its path or check) |
| Module path | `vpiPathType` | `vpiPathFull` for `*>`, `vpiPathParallel` for `=>` |
| Module path | `vpiPolarity` | `vpiPositive` or `vpiNegative` for a `+` or `-` before the connection, `vpiUnknown` with none (30.4.6) |
| Module path | `vpiDataPolarity` | The polarity written in the data source of an edge-sensitive path (`+:`, `-:`), `vpiUnknown` with none or for another path |
| Module path | `vpiModPathHasIfNone` | 1 for a path declared with `ifnone`, 0 otherwise |
| Path term | `vpiDirection` | The declared direction of the port it names: `vpiInput`, `vpiOutput` or `vpiInout` |
| Path term | `vpiEdge` | For an input of an edge-sensitive path: `vpiPosedge`, `vpiNegedge`, or `vpiAnyEdge` for `edge`; otherwise `vpiNoEdge` |
| Timing check | `vpiTchkType` | `vpiSetup`, `vpiHold`, `vpiPeriod`, `vpiWidth`, `vpiSkew`, `vpiRecovery`, `vpiNoChange`, `vpiSetupHold`, `vpiFullskew`, `vpiRecrem`, `vpiRemoval` or `vpiTimeskew` |
| Timing check term | `vpiEdge` | The transitions its event matches, as the bits `vpiEdge01` to `vpiEdgex0` (31.5, with z counted as x), so that `posedge` gives `vpiPosedge`; `vpiNoEdge` for any change |

**Not given.** `vpiCondition` and `vpiDelay` of a path, `vpiDelay` and the `vpiExpr` iteration of a check, and `vpiCondition` of a check term give expressions, and kirimasim reflects no expression objects: they fail with a reason, as relations outside the table do. A terminal that names a part-select, and a data source that is an expression other than a net or one bit of it, give no `vpiExpr`: the call fails with a reason, as part-selects are outside VPI (VPI_SPEC, slice 3). The objects have no name: `vpiName` and `vpiFullName` fail with a reason, as properties of no object do.

## 3. Reading: `vpi_get_delays`

**Arguments.** The object is a module path or a timing check, and `delay_p` and its `da` are not NULL; otherwise the call fails with a reason. Every check comes before anything is written: a call that fails writes nothing.

**Time types.** `time_type` selects the form of every value: `vpiScaledRealTime` gives `real` in the time unit of the object's module, `vpiSimTime` gives `high` and `low`, the upper and lower 32 bits of a number of ticks of the global precision. Each element also gets `type` set to `time_type`. `vpiSuppressTime` fails with a reason: there is no value to suppress.

**Counts.** `no_of_delays` is 1, 2, 3, 6 or 12 for a module path; for a timing check, the number of its limits:

| Check | Limits | In order |
| --- | --- | --- |
| `$setup`, `$hold`, `$recovery`, `$removal`, `$skew`, `$timeskew`, `$period`, `$width` | 1 | The limit; the threshold of `$width` is not a limit |
| `$setuphold`, `$recrem` | 2 | The setup (recovery) limit, then the hold (removal) limit |
| `$fullskew` | 2 | The first limit, then the second |
| `$nochange` | 2 | The start offset, then the end offset |

Another count fails with a reason.

**A module path's delays.** Element *i*, for *i* below the count, is the delay of the *i*-th transition in the order of 30.5.1: 0→1, 1→0, 0→z, z→1, 1→z, z→0, 0→x, x→1, 1→x, x→0, x→z, z→x. Reading the count that the declaration has gives the values written, selected by `--mintypmax` and scaled; reading more gives the delays that the declaration implies for those transitions; reading fewer gives the first ones. Every pair of terminals of a declaration has the same delays. Icarus 13.0 gives the same values on the paths of the probe of 2026-12-06 (three and six delays read from paths declared with two and three). A delay of 2^64 ticks or more, which kirimasim keeps as no value, fails with a reason.

**Pulse limits.** With `pulsere_flag`, each delay takes three elements: the delay, its reject limit and its error limit (Table 38-2). A limit is a whole number of ticks: the value of a `PATHPULSE$`, scaled; or, for a percentage *p* of a delay *d* (the `--pulse-reject` and `--pulse-error` options), the least whole number of ticks not below *p* × *d* / 100. A pulse narrower than that number of ticks is exactly a pulse narrower than the percentage, which O15 compares without rounding, so the reading names the limit that the run applies. On a timing check, `pulsere_flag` fails with a reason: checks have no pulse limits.

**`mtm_flag`** fails with a reason. kirimasim keeps only the value that `--mintypmax` selects: slang evaluates a specparam's `min:typ:max` value to the selected one, and the run needs no other. Reading the selected value in all three places would name a minimum and a maximum that the source may not have.

**A timing check's limits** are the values written in the source, selected and scaled, before O11 makes a negative one 0 and before O14 adjusts them for delayed signals. A negative one, which only `$setuphold`, `$recrem` and the start offset of `$nochange` can have, reads as negative with `vpiScaledRealTime` and fails with a reason with `vpiSimTime`, which holds no sign.

## 4. Writing: `vpi_put_delays`

**Arguments, counts and order** are those of reading. `type` in each element is ignored, as `time_type` gives the form. Every check comes before anything changes: a call that fails changes nothing.

**Values.** With `vpiScaledRealTime`, `real` in the time unit of the object's module becomes ticks rounded as a delay given to `vpi_put_value` is (SCHEDULER_SPEC 1); with `vpiSimTime`, the 64-bit number of ticks. A value that is not a number, infinite, of 2^64 ticks or more, or negative where section 3's table allows none fails with a reason. `vpiSuppressTime` fails with a reason.

**A module path's delays.** The values become the twelve transition delays as a declaration with that many values makes them (30.5.1), for every pair of bits of every input and output of the declaration. The kernel's `modulePathDelays` makes them; a unit test checks that it agrees with `sir::normalizeModulePathDelays`, which the front uses, for each count.

**Pulse limits.** Without `pulsere_flag`, each transition keeps the limits it had, as times (38.32): a limit given as a percentage becomes the ticks of section 3 for the delay before the write. With `pulsere_flag`, each transition takes the reject and error limits given with its delay, spread to the twelve transitions as the delays are; an error limit below its reject limit fails, as it does in a declaration.

**`mtm_flag` and `append_flag`** fail with a reason. The 2023 text gives `append_flag` no meaning beyond its name in Figure 38-3.

**A timing check's limits.** The values become the limits written for the check, and the run uses them as the check's own: non-negative values, and any value for the start offset of `$nochange`, the forms that the run takes as written. With `--negative-timing-checks=on`, a write to `$setuphold` or `$recrem`, or to a check one of whose terminals a delayed signal delays, fails with a reason: O14 solves those delays once, at elaboration. The threshold of `$width` keeps its value.

**When.** Any time from the end of compilation on, but not in a `cbReadOnlySynch` callback, where it fails as `vpi_put_value` does (A13). A transition of a path output that is scheduled after the write takes the new delay and limits; transitions already scheduled keep their times and what was decided about them. A check compares an event with the limits in force when it evaluates that event, also when the other event of the pair came before the write.

## 5. The row of UNSPECIFIED_BEHAVIOR

A new row M7 in section 6.13 (VPI and DPI): the readings of sections 2 to 4 that the standard leaves open. They are: one object per declaration; `vpiModPathHasIfNone`; the direction of a path term; the number of limits of `$width` and `$nochange`; the first *n* of the twelve transitions; percentages read as ticks; limits kept as times when the delays alone change; a check's limits as written; when a write takes effect; and the forms that fail (`mtm_flag`, `append_flag`, `vpiSuppressTime`, and writes that O14 forbids). Status: approved 2026-12-06, in force with P6 M7.

## 6. SIR, the kernel and the VM

- **SIR.** With reflection on (a VPI library given), each path declaration has a reflection row: its instance and position, `*>` or `=>`, its polarity and data polarity, whether it is `ifnone`, and its input, output and data terminals, each a declaration and the bits written, or an expression. Each module path row names the declaration it came from. A timing check row keeps the limits as written beside those the run uses. Without reflection, neither exists and SIR is as today. The verifier checks that a module path row's declaration is in the same instance, and that its terminals lie in the declaration's. SIR_SPEC 6 and the SIR v1 contract gain the optional fields, which keep the format.
- **Kernel.** The four objects, the two routines, and setters for the delays and limits of a set of module path rows and for the limits of a check. They are valid before and during the run, and check what configuration checks. Rows whose limits VPI has set to other values per transition keep them beside the rows, so that other rows and the run's paths do not change.
- **VM.** It registers the objects from the reflection rows, with the kernel rows of each declaration and the kernel index of each check.
- **Native tier.** Unchanged: for a design with module paths or timing checks, generated code runs as before, without the known-value model (`emitKnownModel`), and the kernel reads the tables when it uses them.
- **`vpi_user.h`** gains `s_vpi_delay` and `p_vpi_delay`, the two routines, and the numbers of Annex K for the objects, relations, properties and values of section 2. They are written anew and checked at compile time against the numbers of the standard, as in slice 3. `vpiCondition` and `vpiDelay` stay undefined, as kirimasim does not implement them.

## 7. Tests

- **A matrix generator** with a C plugin, run as the other VPI tests are:
  - Objects: iteration order, types, properties and relations of every path form (parallel, full with several terminals, edge-sensitive with a data source and polarity, conditional beside `ifnone`, vector and bit-select terminals) and of every check kind, in three containers (a cell at the top, a nested instance, a cell in a generate loop).
  - Reading: the five counts declared × the five counts read × the two time types × two timescales, with and without pulse limits (percentages and `PATHPULSE$`), against `module_path_reference`.
  - Writing: at the start of simulation and during the run, the counts × the pulse flag. The expected output comes from `module_path_reference` run with the new delays from the write on, and the limits after a write of delays alone. Checks of every kind, with violations after a write compared with `timing_check_reference`.
  - Errors: each failing form of sections 2 to 4 gives its reason and changes nothing.
- **Icarus 13.0** for the forms it has: the delays of paths with one input and one output, without flags, read and written, and the run after a write. It has no timing check objects, and ignores `mtm_flag`, `pulsere_flag` and `append_flag` (probe of 2026-12-06).
- Mutants for each rule.
- Exit: the matrix passes on both tiers, as in P5.6.

## 8. Steps

1. The objects, their properties and relations, read only, with the SIR reflection rows.
2. `vpi_get_delays` on paths and checks.
3. `vpi_put_delays` on paths, with pulse limits.
4. `vpi_put_delays` on checks, the Icarus comparison, the execution record and M7's end.

## 9. Outside M7

- Primitive objects and their delays: kirimasim reflects no primitives, and the delays of gates and switches are constants in process code.
- Intermodule paths, which come with SDF's `INTERCONNECT` (M6).
- Expressions: `vpiCondition`, `vpiDelay`, and the `vpiExpr` iteration of a check.
- `min:typ:max` values (`mtm_flag`) and `append_flag`.
- Specify blocks in interfaces, and part-select terminals.
- Writes that change the delayed signals of O14.

## 10. Approvals this proposal needs

1. **The objects, one per declaration, their properties and relations** (section 2).
2. **Reading the first *n* of the twelve transitions** (section 3).
3. **Pulse limits read as ticks, and kept as times when the delays alone change** (sections 3 and 4).
4. **`mtm_flag`, `append_flag` and `vpiSuppressTime` fail** (sections 3 and 4).
5. **The number of limits of each check, read as written** (section 3).
6. **The writes a check accepts, and the refusal under `--negative-timing-checks=on`** (section 4).
7. **When a write takes effect, and none in `cbReadOnlySynch`** (section 4).
8. **The row M7 of UNSPECIFIED_BEHAVIOR** (section 5).
9. **SIR, the kernel, the VM, the tests and the steps** (sections 6 to 8).

## Not confirmed

- What `append_flag` does. IEEE 1364 may define it; kirimasim holds no copy of 1364, so this is not checked.
- How other simulators read `vpiModPathHasIfNone`, the direction of a path term, and the number of limits of `$width` and `$nochange`. Icarus 13.0 implements none of them: its `vpi_user.h` defines no `vpiTchk`, `vpiPathType`, `vpiPolarity`, `vpiModPathHasIfNone` or `vpiCondition` (probe of 2026-12-06).
- Whether slang can give the minimum and maximum of a specparam's value after selection; this would decide whether `mtm_flag` can be added later.
- How tools that annotate through VPI use one object per declaration, when the path they annotate is one pair of a declaration with several terminals. SDF annotation in kirimasim (M6) works on the rows and does not go through VPI.
