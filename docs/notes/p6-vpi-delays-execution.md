# P6 M7: VPI for module paths, timing checks and their delays

[日本語](p6-vpi-delays-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This records step 1 of the [approved proposal](p6-vpi-delays-proposal.md), M7 of the [P6 timing plan](p6-timing-plan.md): the four objects, their properties and relations, read only, with the rows of SIR that reflect them (proposal sections 2, 6 and 8). `vpi_get_delays` and `vpi_put_delays` come with steps 2 to 4.

## What runs

- **The objects** (37.39, 37.40). With reflection on, as for the other static objects (a VPI library, or a DPI context import), each module instance gives its path declarations by `vpi_iterate(vpiModPath, instance)` and its timing checks by `vpi_iterate(vpiTchk, instance)`, in source order. Another scope gives neither: the call fails with a reason. One `vpiModPath` is one declaration as written, with all its terminals.
- **Their properties and relations** are those of the proposal's section 2: `vpiPathType`, `vpiPolarity`, `vpiDataPolarity` and `vpiModPathHasIfNone` of a path; `vpiDirection` and `vpiEdge` of a path term; `vpiTchkType` of a check and `vpiEdge` of its terms; `vpiLineNo` and `vpiFile` of all four. A path gives its terms by `vpiModPathIn`, `vpiModPathOut` and `vpiModDataPathIn`, a check by `vpiTchkRefTerm` and `vpiTchkDataTerm`, and its notifier by `vpiTchkNotifier`; `vpiModule` and `vpiInstance` give the instance, and a term gives its path or check. A term gives by `vpiExpr` the net, or a `vpiNetBit` for a bit-select.
- **What fails with a reason:** `vpiName` and `vpiFullName`, `vpiCondition`, `vpiDelay`, the `vpiExpr` iteration of a check, `vpiExpr` of a part-select terminal or of a data source that is an expression, `vpi_get_value` and `vpi_put_value`, and properties outside the table.
- **A reading the proposal left open,** decided under the maintainer's standing approval: the direction of the data source of an edge-sensitive path. The proposal gives a path term the declared direction of the port it names; a data source may name a net that is no port, or be an expression, and then gives `vpiNoDirection`.
- **With `--timing-checks=off`** no check is lowered, so the instances give no check objects; their paths are still given. **With `--negative-timing-checks=on`** a check's terms name the nets as written, not the delayed signals that the run reads (O14).
- **The native tier** declines designs with module paths or timing checks (proposal section 6), so these objects are always given by the VM.

## Where the rules live

- **Front:** `Lowerer::writtenTerminal` (`src/front/lower_module_path.cpp`) records a terminal as written: its declaration and the bits it names, whole, one bit, a part, or an expression. `Lowerer::prepareModulePaths` makes one `PathDeclaration` per declaration, with the declared direction of each terminal's port and the data source's net, and makes its rows name it. `Lowerer::lowerTimingCheck` (`src/front/lower_timing_check.cpp`) keeps the limits as written, selected and scaled, before O11 and O14, and the terminals as written. `Lowerer::buildForeignReflection` drops both when reflection is off, so SIR without reflection is unchanged.
- **SIR:** `sir::PathDeclaration`, `sir::WrittenTerminal` and `sir::WrittenTimingCheck`, with the optional fields `Design::pathDeclarations`, `ModulePath::declaration` and `TimingCheck::written` of SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them. The verifier (`verifyModulePaths`, `verifyTimingChecks`, `writtenTerminalValid`) checks that the rows exist with reflection and only then, that sources are input or inout ports and destinations output or inout ports (30.4.2), that a data source belongs to an edge-sensitive path (30.4.3), and that a row's declaration and a check's terminals agree with the rows the run uses.
- **Kernel:** `Vpi::timingObject` holds an object and its terms; `timingHandle` and `timingProperty` (`src/kernel/vpi_api.cpp`) give their relations and properties, and the table of scope relations gains `vpiModPath` and `vpiTchk`. `vpi_user.h` gains the numbers of Annex K for them, written anew and checked against the standard in `tests/unit/vpi_abi.c`.
- **VM:** `prepareVpiTiming` registers the objects from the SIR rows, with the kernel rows of each declaration (one per pair of bits of each of its rows, in their order) and the index of each check, which steps 2 to 4 use. It maps SIR's values to VPI's numbers and decides nothing.

## Found during the implementation

- **A data source names its net by the slot that names it once every view is made.** A later terminal or path condition may make a view of a net that a port connects (`Lowerer::modulePathDeclaration`), so the front resolves data sources after all paths of the instance. The first version resolved them at once, and the verifier refused the rows of a nested instance.
- **When ports share their storage,** a terminal names the reflected object of its own instance: the VM prefers the object in the terminal's own scope among those with the same slot. Terminals get a view of their own, so only a data source that names a port no terminal names shares its net with the parent's; the matrix has one.
- **Icarus 13.0** makes one module path object per pair of an input and an output, without line numbers, and has no timing check objects (probe of 2026-12-06, in the proposal). Its results are compared in step 4, for the delays.

## Tests

- `tools/gen_vpi_timing_matrix.py`, run by `cli/vpi_timing` with the library `tests/probes/vpi/timing.c`, which walks every scope at the start of simulation: 5 designs and 614 expected lines. Each runs from the source, and again from the design saved as SIR format 1 and loaded.
  - Every path form: parallel and full with several terminals, both polarities, vector and bit-select terminals, a part-select terminal, an `inout` source, edge-sensitive paths with each edge, data sources with each polarity that name an input port, a port that no terminal names (whose net in an instance is the parent's), a net that is no port, and an expression, and a conditional path beside an `ifnone` path.
  - Every check kind, with and without a notifier and a data event, and an edge-control specifier.
  - Containers: a cell at the top, a nested instance, and a cell in a generate loop, whose generate scopes give no paths; `--timing-checks=off`; and negative limits with `--negative-timing-checks=on`.
- The expected lines come from a model of the declarations written from 37.39, 37.40 and Annex K in the generator, sharing no code with kirimasim.
- New unit tests: `ModulePathSir.PathDeclarationsPrintVerifyAndSurviveFormat1` and `ModulePathSir.MalformedPathDeclarationsFail` (13 malformed rows, and three valid data sources), `TimingCheckWritten.RowsKeepTheLimitsAndTerminalsAsWritten` and `TimingCheckWritten.VerifierRefusesRowsThatDisagree`.
- 19 new mutants, each caught by the tests above; two others follow the new code.

## Not yet done

- Steps 2 to 4: `vpi_get_delays`, `vpi_put_delays` on paths with pulse limits, and on checks, with the Icarus comparison and M7's end.
