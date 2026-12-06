# P6 M6: SDF back-annotation runs

[日本語](p6-sdf-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-sdf-proposal.md), M6 of the [P6 timing plan](p6-timing-plan.md), step by step (section 14 of the proposal). Step 1 and the first part of step 2 are done; the rest will be added here as it lands.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. The reader and module paths | `fca67a2f` and the commit of this note | `$sdf_annotate` with all its arguments, on both tiers. The whole syntax of IEEE 1497-2001 Annex A is read and its rules on the file are checked before anything is annotated. Cells are located by `INSTANCE` paths, `*` and the scope. `IOPATH`, `COND`, `CONDELSE`, `PATHPULSE` and `PATHPULSEPERCENT`, under `ABSOLUTE` and `INCREMENT`, annotate the delays and pulse limits of module paths, row by row. Values are selected and scaled by `mtm_spec`, `scale_factors` and `scale_type`, and rounded to the precision of the cell's module. Warnings and the log file follow SYSTEM_TASKS.md 16 |
| 2a. Timing checks | `30da5744` and the commit that adds this row | `TIMINGCHECK`: each SDF check sets the limits of the checks that Table 32-2 gives it, found by their ports by role, edges, conditions (`COND`, `SCOND`, `CCOND`) and bits, with values selected, scaled and rounded as delays are. A negative limit that a check cannot take is 0 with O11's warning; a negative end offset of `$nochange` is warned and not annotated (M3) |

- **What stays an error until its step:** a located cell with `DEVICE` (step 3), `PORT`, `INTERCONNECT` or `NETDELAY` (step 4) is the run-time error `unsupported: SDF <keyword> (not implemented yet)` at that item, before anything is annotated. The whole file is still read and checked. With `--negative-timing-checks=on`, a `TIMINGCHECK` item that names a check whose delayed signals O14 solved is the error `unsupported: SDF limits of a timing check whose delayed signals --negative-timing-checks=on solved (not implemented yet)` in the same way, until step 2b moves the solve to the kernel.
- **The native tier:** a process that calls a system task stays in tier 1 (`analysis`), so the call runs in the VM in either tier; it writes the shared kernel's paths, which generated code then uses.

## Where the rules live

- **The reader:** `kernel::sdf::read` (`src/kernel/sdf_reader.cpp`), the one reader of the file. It gives a model of the file (`kirimasim/kernel/sdf.h`) or the first error with its line and column.
- **The annotator:** `kernel::sdf::annotate` (`src/kernel/sdf_annotate.cpp`). It locates every cell and checks what is not supported yet first, then applies each item in file order: `Annotator::rowsFor` picks the rows by ports, bits, edge and condition (section 6), `Annotator::conditionMatches` compares condition trees (section 9), `Annotator::delays` and `Annotator::pulses` make the new delays and limits (section 5), and `Scheduler::writeModulePathDelays` writes them, refusing an error limit below its reject limit. `kernel::sdf::readOptions` reads `mtm_spec`, `scale_factors` and `scale_type` (section 2).
- **The twelve transitions:** `kernel::spreadTransitions` (`kirimasim/kernel/module_path.h`), shared with the delays that declarations and `vpi_put_delays` give (M7); it now takes empty values.
- **Limits kept as percentages:** `Scheduler::pulseLimitsOf` gives the kind of each limit on its own, so a reject limit in ticks and an error limit as a percentage (or the reverse) can stand together. `Scheduler::modulePathLimits` reads them back for the annotator.
- **The model of the design:** the front writes, for each path declaration, the names and declared indices of its terminals and its condition as a tree (`Lowerer::writtenTerminal`, `Lowerer::conditionTree` in `src/front/lower_module_path.cpp`; the SIR records `conditionNode` and the new fields of `pathDeclaration`, `modulePath` and `timingCheck`, SIR_SPEC.md). They are kept only when the design calls `$sdf_annotate`, so the SIR of other designs does not change. The VM builds the annotator's model from them once (`sdfDesign` in `src/vm/sdf_interpreter.inc`).
- **Timing checks (step 2a):** `Annotator::checksFor` finds the checks an item names: by the tasks of Table 32-2 (`Annotator::assignments`), by ports in their roles (`Annotator::dataFirst`, and `Annotator::reversedSkew` for a negative `SKEW`), and by edges (`Annotator::edgeMask`), bits and conditions. `Annotator::applyCheck` makes the new limits from those in force, which `Scheduler::timingCheckLimits` reads back, and writes them with `Scheduler::writeTimingCheckLimits`, the entry that `vpi_put_delays` uses (M7). The front keeps the conditions of each check as written (`src/front/lower_timing_check.cpp`), and `sdfDesign` adds the checks to the model in the order that `configureTimingChecks` takes them, so a check's place in the model is its place in the kernel.
- **The call:** the front checks the scope and passes `--mintypmax`, `--pulse-reject` and `--pulse-error` as operands (`src/front/lower_system.cpp`); `verifySyscall` checks them; `sdfAnnotate` in the VM reads the file, reports, and writes the log.

## Readings made in step 1

The proposal left these open; each follows from the rules it states, and none changes a rule.

- **`INCREMENT` with fewer than twelve values:** the increments are spread to twelve by Table 32-4 first, so an x transition's increment is the least or most of its two, and each is then added to its transition's delay. An increment of a transition that an empty value gives is none.
- **A delay alone** sets the limits to the `--pulse-reject` and `--pulse-error` percentages of the new delay, kept as ticks, rounded up as M2 rounds a percentage. **An empty limit** keeps the current one as it is, a percentage staying a percentage, so `((8) () ())` after `PATHPULSEPERCENT` keeps limits that follow the new delay.
- **The limits of the x transitions** are the least or most of their two transitions' limits, as the delays are; if either of the two keeps its limit, so does the x transition.
- **`INCREMENT` of limits** adds to the current limit in ticks of the delay before the item.
- **`PATHPULSEPERCENT`** is selected by `mtm_spec` and not scaled, as a percentage is not a time, and is rounded to a whole percentage, half away from zero.
- **Mixed limits:** a reject limit in ticks and an error limit as a percentage are compared as ticks of the new delay.
- **Ports through an instance below the cell** (1497 A.1.3): both ports must name the same instance; otherwise, or if the instance is not there, the item gets a warning.
- **Too large:** a delay or limit of 2^64 ticks or more gets a warning, and the item is not annotated.

## Readings made in step 2a

- **Bits:** a port of a check that gives bits names a check whose terminal has exactly those bits, in either order; a port without bits names the checks on any bits of its name. So a bit of a vector does not name a check written on the whole vector.
- **Edges by their transitions:** `posedge` and `negedge` name a check whose edge has their transitions, so also one written `edge [01, 0x, x1]`, which 31.5 counts the same; `01` and the others name an edge-control specifier of exactly that transition, z standing as x (31.5).
- **The sign of `SKEW`** is that of its value after selection and scaling, before rounding.
- **O11's warning** comes once for each check whose limit an item made 0, at the item, with the words the front uses for the same limit in the source.
- **Too large:** a limit of 2^63 ticks or more gets a warning, and the item is not annotated (limits are signed).
- **No `INCREMENT`:** 1497's `TIMINGCHECK` has no `ABSOLUTE` or `INCREMENT` (5.5), so each value replaces its limit.
- **Conditions SDF cannot write:** the condition of a timing check in SDF has only the forms of 1497 A.1.6 (a signal, its inversion, or its comparison with a constant), so a check whose condition is another expression is named by items without `COND` only.

## Tests

`cli/sdf` runs `tools/gen_sdf_matrix.py` on `--tier=vm` and `--tier=native`: 170 cases, 340 runs (114 and 228 at step 1). Each case is a design, its SDF file and the call, and the runner compares the exit code, standard output, the warnings and the log file. The expected log lines and warnings come from `tools/sdf_reference.py`, a plain reference annotator written from sections 2 to 10 of the proposal and Table 32-4. It works with exact fractions, takes items as data, not text, and shares no code with the kernel.

- **Values:** 1, 2, 3, 4, 6, 7 and 12 values; empty values; fractions and rounding; one, two and three values in a delval, empty limits; negative results; `INCREMENT` on its own and after `ABSOLUTE`; a percentage kept across a new delay; `--pulse-reject` and `--pulse-error`; an error limit below its reject limit.
- **Members:** `mtm_spec` of each kind, `TOOL_CONTROL` with `--mintypmax`, `scale_factors` × every `scale_type` × two members, `TIMESCALE` of 10 ns down to 1 ps, and a cell whose precision is coarser than the top's.
- **Matches:** every path form of M1 (parallel, full, vector bits and parts, a select in the declaration, `posedge` and `negedge` paths, conditions beside `ifnone`) against whole ports, bits, parts, edges, `COND` with the same, a re-spelt, an equivalent, another and a different-operator expression, `b0` for a constant, and `CONDELSE`; `RETAIN`, `LABEL`, `PATHPULSE` and `PATHPULSEPERCENT` with and without ports.
- **Scopes:** an `INSTANCE` path, a generate element, a deeper instance, the scope argument, the scope itself, `*` from the top and from a scope, missing instances, the divider `/`, and ports named through an instance below the cell.
- **Errors:** each argument, a missing file, a syntax error, a sign, mixed numbers and triples, a percentage above 100, a cell type that differs, and an item before its step (`DEVICE`).
- **Timing checks (step 2a):** a cell with a check of each task, conditions on events and of `$setuphold`'s timestamp and timecheck, edge-control specifiers, a whole vector and a bit, and a condition that SDF cannot write. Against it: each SDF check, ports by role, `posedge`, `negedge`, `01`, `10` and `z1` against keywords and edge-control specifiers, no edge, `COND` on either event, `SCOND` and `CCOND`, a whole vector, a part in either order and a bit, a port that is not there, empty values, negative values (O11, a negative `SKEW`, both offsets of `$nochange`), rounding, a limit too large, triples with `mtm_spec` and with `scale_factors` and `scale_type`, several items in turn, ports through an instance below the cell, and `--negative-timing-checks=on` with checks that O14 solved and one it did not. Three runs whose limits, annotated at 1 ns, decide the violations that follow; their expected reports come from `tools/timing_check_reference.py`, with the annotation as a write, and the expected limits from `tools/sdf_reference.py`, which gained Table 32-2.
- **Runs:** four cases whose annotation, made at 1 ns, then delays and filters a waveform; their expected output comes from `tools/module_path_reference.py` with the annotation as a write.

Unit tests: `tests/unit/sdf_reader_test.cpp`, 11 tests of the reader (the header and its rules, comments, escapes, every kind of item, values and their rules, conditions by the precedence of A.1.10, labels and timing environments). Step 2a added one test of reading a check's limits back to `tests/unit/timing_check_test.cpp`.

Fuzzing: `kirimasim_fuzz_sdf` (`tests/fuzz/fuzz_sdf.cpp`) reads each input and annotates it against a small design with a real kernel row. The test `fuzz_sdf_matrix` runs the matrix's SDF files through it, then 50,000 mutated inputs from a fixed seed. A local run of three minutes (1.9 million inputs) found nothing. Step 2a gave the design a `$setuphold` and a conditional `$nochange`, real checks of the same scheduler; a local run of two minutes (1.36 million inputs) found nothing.

`tools/mutants.py` gained 22 mistakes in the reader and the annotator, each caught when it was added. Eight existing mistakes were moved to follow the code that step 1 changed (the limits now have a kind each, and the twelve transitions are spread in one template). Step 2a added 18 mistakes in matching checks, Table 32-2, roles, signs, warnings, reading limits back, the front's conditions and the model; each is caught by `cli/sdf` or the unit test.

## Cross-checks with other simulators

Icarus 13.0 (`-gspecify`; 2026-12-06), on a cell with a conditional and an `ifnone` path:

- `IOPATH` without a condition: the same as kirimasim, both paths annotated.
- `COND` and `CONDELSE`: Icarus leaves the delays unchanged, with no warning; kirimasim annotates the matching path, as section 6 says.
- `PATHPULSE`, `PATHPULSEPERCENT`, and limits in an `IOPATH` value: Icarus keeps its limits (for the last, with the warning that limits are ignored); kirimasim filters pulses by the annotated limits.
- The time of the first change after time 0 can differ, as the order of the call and the first evaluation of the cell at time 0 is not fixed (4.7).

Timing checks (2026-12-06): Icarus 13.0 warns that timing checks are not supported and that `TIMINGCHECK` is not supported, and Verilator 5.054 ignores the specify block and `$sdf_annotate` with a warning, so neither gives anything to compare.

## Not yet

- The limits of checks whose delayed signals O14 solved, with the solve moved to the kernel (step 2b), `DEVICE` and gate delays (step 3), load points (step 4), and `INTERCONNECT` with several sources, the Icarus comparison over cell libraries and M6's end (step 5).
- SDF from an open flow for sg13g2 (M8).
