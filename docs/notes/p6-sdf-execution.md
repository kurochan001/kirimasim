# P6 M6: SDF back-annotation runs

[日本語](p6-sdf-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved proposal](p6-sdf-proposal.md), M6 of the [P6 timing plan](p6-timing-plan.md), step by step (section 14 of the proposal). Step 1 is done; steps 2 to 5 will be added here as they land.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. The reader and module paths | `fca67a2f` and the commit of this note | `$sdf_annotate` with all its arguments, on both tiers. The whole syntax of IEEE 1497-2001 Annex A is read and its rules on the file are checked before anything is annotated. Cells are located by `INSTANCE` paths, `*` and the scope. `IOPATH`, `COND`, `CONDELSE`, `PATHPULSE` and `PATHPULSEPERCENT`, under `ABSOLUTE` and `INCREMENT`, annotate the delays and pulse limits of module paths, row by row. Values are selected and scaled by `mtm_spec`, `scale_factors` and `scale_type`, and rounded to the precision of the cell's module. Warnings and the log file follow SYSTEM_TASKS.md 16 |

- **What stays an error until its step:** a located cell with `TIMINGCHECK` (step 2), `DEVICE` (step 3), `PORT`, `INTERCONNECT` or `NETDELAY` (step 4) is the run-time error `unsupported: SDF <keyword> (not implemented yet)` at that item, before anything is annotated. The whole file is still read and checked.
- **The native tier:** a process that calls a system task stays in tier 1 (`analysis`), so the call runs in the VM in either tier; it writes the shared kernel's paths, which generated code then uses.

## Where the rules live

- **The reader:** `kernel::sdf::read` (`src/kernel/sdf_reader.cpp`), the one reader of the file. It gives a model of the file (`kirimasim/kernel/sdf.h`) or the first error with its line and column.
- **The annotator:** `kernel::sdf::annotate` (`src/kernel/sdf_annotate.cpp`). It locates every cell and checks what is not supported yet first, then applies each item in file order: `Annotator::rowsFor` picks the rows by ports, bits, edge and condition (section 6), `Annotator::conditionMatches` compares condition trees (section 9), `Annotator::delays` and `Annotator::pulses` make the new delays and limits (section 5), and `Scheduler::writeModulePathDelays` writes them, refusing an error limit below its reject limit. `kernel::sdf::readOptions` reads `mtm_spec`, `scale_factors` and `scale_type` (section 2).
- **The twelve transitions:** `kernel::spreadTransitions` (`kirimasim/kernel/module_path.h`), shared with the delays that declarations and `vpi_put_delays` give (M7); it now takes empty values.
- **Limits kept as percentages:** `Scheduler::pulseLimitsOf` gives the kind of each limit on its own, so a reject limit in ticks and an error limit as a percentage (or the reverse) can stand together. `Scheduler::modulePathLimits` reads them back for the annotator.
- **The model of the design:** the front writes, for each path declaration, the names and declared indices of its terminals and its condition as a tree (`Lowerer::writtenTerminal`, `Lowerer::conditionTree` in `src/front/lower_module_path.cpp`; the SIR records `conditionNode` and the new fields of `pathDeclaration`, `modulePath` and `timingCheck`, SIR_SPEC.md). They are kept only when the design calls `$sdf_annotate`, so the SIR of other designs does not change. The VM builds the annotator's model from them once (`sdfDesign` in `src/vm/sdf_interpreter.inc`).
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

## Tests

`cli/sdf` runs `tools/gen_sdf_matrix.py` on `--tier=vm` and `--tier=native`: 114 cases, 228 runs. Each case is a design, its SDF file and the call, and the runner compares the exit code, standard output, the warnings and the log file. The expected log lines and warnings come from `tools/sdf_reference.py`, a plain reference annotator written from sections 2 to 10 of the proposal and Table 32-4. It works with exact fractions, takes items as data, not text, and shares no code with the kernel.

- **Values:** 1, 2, 3, 4, 6, 7 and 12 values; empty values; fractions and rounding; one, two and three values in a delval, empty limits; negative results; `INCREMENT` on its own and after `ABSOLUTE`; a percentage kept across a new delay; `--pulse-reject` and `--pulse-error`; an error limit below its reject limit.
- **Members:** `mtm_spec` of each kind, `TOOL_CONTROL` with `--mintypmax`, `scale_factors` × every `scale_type` × two members, `TIMESCALE` of 10 ns down to 1 ps, and a cell whose precision is coarser than the top's.
- **Matches:** every path form of M1 (parallel, full, vector bits and parts, a select in the declaration, `posedge` and `negedge` paths, conditions beside `ifnone`) against whole ports, bits, parts, edges, `COND` with the same, a re-spelt, an equivalent, another and a different-operator expression, `b0` for a constant, and `CONDELSE`; `RETAIN`, `LABEL`, `PATHPULSE` and `PATHPULSEPERCENT` with and without ports.
- **Scopes:** an `INSTANCE` path, a generate element, a deeper instance, the scope argument, the scope itself, `*` from the top and from a scope, missing instances, the divider `/`, and ports named through an instance below the cell.
- **Errors:** each argument, a missing file, a syntax error, a sign, mixed numbers and triples, a percentage above 100, a cell type that differs, and a timing check before step 2.
- **Runs:** four cases whose annotation, made at 1 ns, then delays and filters a waveform; their expected output comes from `tools/module_path_reference.py` with the annotation as a write.

Unit tests: `tests/unit/sdf_reader_test.cpp`, 11 tests of the reader (the header and its rules, comments, escapes, every kind of item, values and their rules, conditions by the precedence of A.1.10, labels and timing environments).

Fuzzing: `kirimasim_fuzz_sdf` (`tests/fuzz/fuzz_sdf.cpp`) reads each input and annotates it against a small design with a real kernel row. The test `fuzz_sdf_matrix` runs the matrix's SDF files through it, then 50,000 mutated inputs from a fixed seed. A local run of three minutes (1.9 million inputs) found nothing.

`tools/mutants.py` gained 22 mistakes in the reader and the annotator, each caught when it was added. Eight existing mistakes were moved to follow the code that step 1 changed (the limits now have a kind each, and the twelve transitions are spread in one template).

## Cross-checks with other simulators

Icarus 13.0 (`-gspecify`; 2026-12-06), on a cell with a conditional and an `ifnone` path:

- `IOPATH` without a condition: the same as kirimasim, both paths annotated.
- `COND` and `CONDELSE`: Icarus leaves the delays unchanged, with no warning; kirimasim annotates the matching path, as section 6 says.
- `PATHPULSE`, `PATHPULSEPERCENT`, and limits in an `IOPATH` value: Icarus keeps its limits (for the last, with the warning that limits are ignored); kirimasim filters pulses by the annotated limits.
- The time of the first change after time 0 can differ, as the order of the call and the first evaluation of the cell at time 0 is not fixed (4.7).

## Not yet

- Timing checks (step 2), `DEVICE` and gate delays (step 3), load points (step 4), and `INTERCONNECT` with several sources, the Icarus comparison over cell libraries and M6's end (step 5).
- SDF from an open flow for sg13g2 (M8).
