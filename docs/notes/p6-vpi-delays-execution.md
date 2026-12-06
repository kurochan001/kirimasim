# P6 M7: VPI for module paths, timing checks and their delays

[日本語](p6-vpi-delays-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This records steps 1 to 3 of the [approved proposal](p6-vpi-delays-proposal.md), M7 of the [P6 timing plan](p6-timing-plan.md). Step 1 gives the four objects, their properties and relations, read only, with the rows of SIR that reflect them (proposal sections 2, 6 and 8). Step 2 gives `vpi_get_delays` on paths and checks (section 3). Step 3 gives `vpi_put_delays` on paths, with pulse limits (section 4). Writing a check's limits comes with step 4.

## Step 1: the objects

### What runs

- **The objects** (37.39, 37.40). With reflection on, as for the other static objects (a VPI library, or a DPI context import), each module instance gives its path declarations by `vpi_iterate(vpiModPath, instance)` and its timing checks by `vpi_iterate(vpiTchk, instance)`, in source order. Another scope gives neither: the call fails with a reason. One `vpiModPath` is one declaration as written, with all its terminals.
- **Their properties and relations** are those of the proposal's section 2: `vpiPathType`, `vpiPolarity`, `vpiDataPolarity` and `vpiModPathHasIfNone` of a path; `vpiDirection` and `vpiEdge` of a path term; `vpiTchkType` of a check and `vpiEdge` of its terms; `vpiLineNo` and `vpiFile` of all four. A path gives its terms by `vpiModPathIn`, `vpiModPathOut` and `vpiModDataPathIn`, a check by `vpiTchkRefTerm` and `vpiTchkDataTerm`, and its notifier by `vpiTchkNotifier`; `vpiModule` and `vpiInstance` give the instance, and a term gives its path or check. A term gives by `vpiExpr` the net, or a `vpiNetBit` for a bit-select.
- **What fails with a reason:** `vpiName` and `vpiFullName`, `vpiCondition`, `vpiDelay`, the `vpiExpr` iteration of a check, `vpiExpr` of a part-select terminal or of a data source that is an expression, `vpi_get_value` and `vpi_put_value`, and properties outside the table.
- **A reading the proposal left open,** decided under the maintainer's standing approval: the direction of the data source of an edge-sensitive path. The proposal gives a path term the declared direction of the port it names; a data source may name a net that is no port, or be an expression, and then gives `vpiNoDirection`.
- **With `--timing-checks=off`** no check is lowered, so the instances give no check objects; their paths are still given. **With `--negative-timing-checks=on`** a check's terms name the nets as written, not the delayed signals that the run reads (O14).
- **On either tier** the VM registers these objects (`prepareVpiTiming`), and the native tier changes nothing for them (proposal section 6).

### Where the rules live

- **Front:** `Lowerer::writtenTerminal` (`src/front/lower_module_path.cpp`) records a terminal as written: its declaration and the bits it names, whole, one bit, a part, or an expression. `Lowerer::prepareModulePaths` makes one `PathDeclaration` per declaration, with the declared direction of each terminal's port and the data source's net, and makes its rows name it. `Lowerer::lowerTimingCheck` (`src/front/lower_timing_check.cpp`) keeps the limits as written, selected and scaled, before O11 and O14, and the terminals as written. `Lowerer::buildForeignReflection` drops both when reflection is off, so SIR without reflection is unchanged.
- **SIR:** `sir::PathDeclaration`, `sir::WrittenTerminal` and `sir::WrittenTimingCheck`, with the optional fields `Design::pathDeclarations`, `ModulePath::declaration` and `TimingCheck::written` of SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them. The verifier (`verifyModulePaths`, `verifyTimingChecks`, `writtenTerminalValid`) checks that the rows exist with reflection and only then, that sources are input or inout ports and destinations output or inout ports (30.4.2), that a data source belongs to an edge-sensitive path (30.4.3), and that a row's declaration and a check's terminals agree with the rows the run uses.
- **Kernel:** `Vpi::timingObject` holds an object and its terms; `timingHandle` and `timingProperty` (`src/kernel/vpi_api.cpp`) give their relations and properties, and the table of scope relations gains `vpiModPath` and `vpiTchk`. `vpi_user.h` gains the numbers of Annex K for them, written anew and checked against the standard in `tests/unit/vpi_abi.c`.
- **VM:** `prepareVpiTiming` registers the objects from the SIR rows, with the kernel rows of each declaration (one per pair of bits of each of its rows, in their order) and the index of each check, which steps 2 to 4 use. It maps SIR's values to VPI's numbers and decides nothing.

### Found during the implementation

- **A data source names its net by the slot that names it once every view is made.** A later terminal or path condition may make a view of a net that a port connects (`Lowerer::modulePathDeclaration`), so the front resolves data sources after all paths of the instance. The first version resolved them at once, and the verifier refused the rows of a nested instance.
- **When ports share their storage,** a terminal names the reflected object of its own instance: the VM prefers the object in the terminal's own scope among those with the same slot. Terminals get a view of their own, so only a data source that names a port no terminal names shares its net with the parent's; the matrix has one.
- **Icarus 13.0** makes one module path object per pair of an input and an output, without line numbers, and has no timing check objects (probe of 2026-12-06, in the proposal). Its results are compared in step 4, for the delays.

### Tests

- `tools/gen_vpi_timing_matrix.py`, run by `cli/vpi_timing` with the library `tests/probes/vpi/timing.c`, which walks every scope at the start of simulation: 5 designs and 614 expected lines. Each runs from the source, and again from the design saved as SIR format 1 and loaded.
  - Every path form: parallel and full with several terminals, both polarities, vector and bit-select terminals, a part-select terminal, an `inout` source, edge-sensitive paths with each edge, data sources with each polarity that name an input port, a port that no terminal names (whose net in an instance is the parent's), a net that is no port, and an expression, and a conditional path beside an `ifnone` path.
  - Every check kind, with and without a notifier and a data event, and an edge-control specifier.
  - Containers: a cell at the top, a nested instance, and a cell in a generate loop, whose generate scopes give no paths; `--timing-checks=off`; and negative limits with `--negative-timing-checks=on`.
- The expected lines come from a model of the declarations written from 37.39, 37.40 and Annex K in the generator, sharing no code with kirimasim.
- New unit tests: `ModulePathSir.PathDeclarationsPrintVerifyAndSurviveFormat1` and `ModulePathSir.MalformedPathDeclarationsFail` (13 malformed rows, and three valid data sources), `TimingCheckWritten.RowsKeepTheLimitsAndTerminalsAsWritten` and `TimingCheckWritten.VerifierRefusesRowsThatDisagree`.
- 19 new mutants, each caught by the tests above; two others follow the new code.

## Step 2: `vpi_get_delays`

### What runs

- **On a module path** (38.10, 30.5.1): `no_of_delays` is 1, 2, 3, 6 or 12, and the call gives the first that many of the path's twelve transition delays, in the order of 30.5.1 (`01`, `10`, `0z`, `z1`, `1z`, `z0`, `0x`, `x1`, `1x`, `x0`, `xz`, `zx`), as the run selects them. With `pulsere_flag`, each delay takes three elements: the delay, its reject limit and its error limit, in ticks. A limit from `PATHPULSE$` is its ticks; a percentage *p* of a delay *d* (`--pulse-reject`, `--pulse-error`) reads as the least whole number of ticks not below *p* × *d* / 100, which is the limit the run applies (O15 compares without rounding).
- **On a timing check:** `no_of_delays` is the number of its limits, one, or two for `$setuphold`, `$recrem`, `$fullskew` and `$nochange`; the limits read as written, before O11 and O14 change them. A negative limit reads negative as `vpiScaledRealTime`.
- **Time types:** `vpiSimTime` gives ticks of the global precision in `high` and `low`; `vpiScaledRealTime` gives `real` in the time unit of the object's module. Each element's `type` is set to the time type asked for.
- **What fails with a reason, writing nothing:** an object that is not a path or a check (an instance, a term), a path with nothing to delay or before the start of simulation (below), no descriptor or no array, `vpiSuppressTime` or another time type, `mtm_flag`, `append_flag`, a count that the object does not take, `pulsere_flag` on a check, a delay of 2<sup>64</sup> ticks or more, and a negative limit as `vpiSimTime`. Every check comes before the first element is written.

### Where the rules live

- **Kernel:** `vpi_get_delays` (`src/kernel/vpi_api.cpp`) reads the kernel's rows. A path's delays and limits come from the first kernel row of its declaration: all rows of one declaration share both, as M1 and M2 made them (`PATHPULSE$` naming a path applies to its whole declaration, [M2 proposal](p6-pulse-control-proposal.md) section 3). `Scheduler::modulePathAt` finds a row by its order as given, as `configureModulePaths` sorts the rows by destination and source and keeps where each went. `pulseLimitTicks` (`module_path.h`) gives a limit in ticks, beside `pulseBelow`, which the run uses. A check's limits as written come from the VPI object, which step 1 made from SIR.
- **`vpi_user.h`** gains `s_vpi_delay`, `p_vpi_delay` and `vpi_get_delays`, written anew; `tests/unit/vpi_abi.c` checks the field order of 38.10 and the size.
- Nothing changes in SIR, the front or the VM.

- **Two readings the proposal left open,** decided under the maintainer's standing approval:
  - a path whose output no driver in its module drives. M1 gives it nothing to delay (O12), so the run has no rows for it; reading its delays fails with a reason, and so will writing them;
  - when a path's delays are given. The proposal gives the objects from the end of compilation, but the run makes the rows of paths after `cbEndOfCompile`, with the network of strengths (`Interpreter::initializeStrengthNetwork` in `src/vm/vm.cpp`), so a path's delays are given from the start of simulation and a call before fails with a reason that says so. A check's limits come from SIR and are given from the end of compilation.

### Found during the implementation

- **The kernel's rows are not in the order given.** `configureModulePaths` sorts them, so the VPI object's list of rows needs the table from order to place. The matrix declares its paths so that the sort moves them; with the paths in the order of their outputs, the sort changed nothing and a lookup without the table would have passed.

### Tests

- `tools/gen_vpi_delay_matrix.py`, run by `cli/vpi_delays` with the library `tests/probes/vpi/delays.c`, which reads every path and check of every instance at the start of simulation: 8 designs and 1,290 expected lines, each run from the source and again from SIR format 1 saved and loaded.
  - Paths: the five counts declared × the five counts read × both time types × with and without `pulsere_flag`, in two timescales finer and coarser than the unit of the top, under the default limits, percentages that need rounding up, and `PATHPULSE$` for the module and for one path. Two paths to one output are declared against the order of their sources, so the kernel's sort moves them.
  - Checks: all twelve kinds in both time types; negative limits of `$setuphold`, `$recrem` and `$nochange` as written under `--negative-timing-checks=on`.
  - Errors: each form that fails, checked to leave the array untouched, a delay of 2<sup>64</sup> ticks or more, a path with nothing to delay, and at `cbEndOfCompile` a path, while a check reads there.
- The expected lines come from `tools/module_path_reference.py`, whose `table()` gives the twelve transition delays (Tables 30-2 and 30-3), and from section 3 of the proposal written in the generator.
- New unit test: `ModulePathPulses.LimitInTicksIsTheBoundaryThatPulseBelowApplies` checks `pulseLimitTicks` against the plain ceiling for every percentage and the delays up to 401, and against `pulseBelow` at the boundary for those and for delays near 2<sup>64</sup>.
- 18 new mutants, each caught.

## Step 3: `vpi_put_delays` on module paths

### What runs

- **Arguments and values** (38.32, proposal section 4): the arguments, counts and order are those of reading, and the `type` of each element is ignored, as `time_type` gives the form. `vpiSimTime` gives 64-bit ticks; `vpiScaledRealTime` gives `real` in the time unit of the path's module, rounded to ticks as a delay given to `vpi_put_value` is (SCHEDULER_SPEC 1).
- **Delays:** *n* values become the twelve transition delays as a declaration with *n* values makes them (30.5.1), for every row of the declaration, that is every pair of bits of its inputs and outputs.
- **Pulse limits:** with `pulsere_flag`, each delay comes with its reject and error limits, spread to the twelve transitions as the delays are. Without it, each transition keeps its limits as times: a percentage becomes the ticks of the delay before the write, the number that reading gave, and limits in ticks stay.
- **When:** from the start of simulation, as for reading, but not in `cbReadOnlySynch`, where the write fails as `vpi_put_value` does (A13). A transition of a path output scheduled after the write takes the new delays and limits; transitions already scheduled keep their times. A pulse is judged when the transition that ends it is scheduled, by that transition's limits, so a pulse that ends after the write is judged by the new ones.
- **What fails with a reason, changing nothing:** the forms that fail for reading; a value that is negative, not a number, infinite or of 2<sup>64</sup> ticks or more; an error limit below its reject limit; a write in `cbReadOnlySynch`; and a write to a timing check, which step 4 brings. Every check comes before anything changes.

### Where the rules live

- **Kernel:** `Scheduler::writeModulePathDelays` (`src/kernel/module_path.cpp`) writes the delays, and the limits when given, to every row of a declaration. It first checks every row and computes the limits to keep, so that a write that fails changes no row. Rows whose limits now differ by transition take the kind `ModulePathPulseLimits::Transitions`, with their limits in ticks in a table beside the rows (`modulePathTransitionLimits_`), so the rows of other declarations keep their form. `pulseLimitsOf` gives a row's limits for one transition to the run and to reading; the run's choice of a delay now keeps the transition it chose, and `modulePathTransition` numbers the twelve transitions once for both.
- **VPI:** `vpi_put_delays` (`src/kernel/vpi_api.cpp`) shares the checks of its arguments with `vpi_get_delays` (`delayRequest`), converts the values to ticks, spreads them with the kernel's `modulePathDelays`, and calls the kernel. A unit test checks that `modulePathDelays` agrees with `sir::normalizeModulePathDelays`, which the front uses, for each count.
- **`vpi_user.h`** gains `vpi_put_delays`. Nothing changes in SIR, the front or the VM.
- A delay of 2<sup>64</sup> ticks or more already ends the run with an error when a transition is scheduled with it, as for a delay declared so; a written delay meets the same check.

### Found during the implementation

- **What is a pulse.** The first unit test expected a pulse from two changes 7 ticks apart under a rise delay of 4: the rise is published before the fall comes, so there is no pulse, and the test was wrong, not the kernel. The test now uses a fall delay longer than the pulse, with limits kept from before that differ from percentages of the new delays.
- **The matrix must tell the readings apart.** Under `--pulse-reject=30 --pulse-error=70` and `PATHPULSE$`, the pulse widths of the first version gave the same output whether the limits were kept as ticks or taken again as percentages of the new delays. A width of 15 tells them apart, and the generator now checks, for every run case, that its expected output differs under the other reading.

### Tests

- `tools/gen_vpi_delay_write_matrix.py`, run by `cli/vpi_delay_writes` with the library `tests/probes/vpi/delay_writes.c`, which takes a script of writes and reads by the plusarg `+writes=<file>`: 13 designs and 1,390 expected lines, each run from the source and again from SIR format 1 saved and loaded.
  - Round trips: twenty paths, each written at the start of simulation with one of the five counts × both time types × with and without `pulsere_flag`, and read back as twelve with their limits; then each written again with one delay alone at time 5, which keeps the limits. In two timescales, under the default limits, percentages that need rounding up, and `PATHPULSE$` for the module and for one path.
  - The run: a path of one bit and a full path of two sources (two rows), written three times during the run (rise and fall alone; rise and fall with their limits as scaled reals; twelve values alone, which keep the limits written before), under each kind of limit; after the third write the input walks once through each of the twelve transitions, through `x` and `z`, so that each written value shows in the output of the path of one bit. The published changes come from `tools/module_path_reference.py`, whose `run()` now takes writes at times and limits by transition.
  - Errors: each form that fails, then a read that shows nothing changed; a write at `cbEndOfCompile`, in `cbReadOnlySynch` at two times, to a path with nothing to delay, and to a timing check. The `type` of each element written is the other time type, which the call ignores.
- New unit tests: `ModulePathWrites.KernelSpreadsValuesAsTheFrontDoes`, `ModulePathWrites.RefusedWritesChangeNothing` and `ModulePathWrites.LaterTransitionsTakeTheWrite`.
- 13 new mutants, each caught; the mutants of M2 and step 2 whose code moved were run again, and each is caught.

## Not yet done

- Step 4: `vpi_put_delays` on checks, the Icarus comparison and M7's end.
