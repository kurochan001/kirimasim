# Proposal: the coverage functions of clause 40

[日本語](coverage-control-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is part of group 6 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results: 27 tests call these functions.

## What is missing

IEEE 1800-2023 40.3 lets a testbench read its own code coverage and stop when it is good enough:

```systemverilog
initial begin
  void'($coverage_control(`SV_COV_RESET, `SV_COV_TOGGLE, `SV_COV_HIER, dut));   // after the reset sequence
  do run_one_test();
  while ($coverage_get(`SV_COV_STATEMENT, `SV_COV_HIER, dut) * 100
         < 95 * $coverage_get_max(`SV_COV_STATEMENT, `SV_COV_HIER, dut));
  void'($coverage_save(`SV_COV_STATEMENT, "night"));
end
```

kirimasim counts code points since P12 (`--code-coverage`) and writes them at the end of the run. It reported the five functions `$coverage_control`, `$coverage_get_max`, `$coverage_get`, `$coverage_save` and `$coverage_merge` as unsupported.

## What counts

The functions read the points that `--code-coverage` already makes. Nothing is counted twice.

| Type of 40.3.1 | Kind of `--code-coverage` | Coverable item | It is covered when |
| --- | --- | --- | --- |
| `` `SV_COV_STATEMENT `` | `line` | a statement of a procedure, a task or a function | it has executed |
| `` `SV_COV_TOGGLE `` | `toggle` | a bit of a variable or a net | it has had the value 0 and the value 1 |
| `` `SV_COV_FSM_STATE `` | `fsm` | a state | the state variable has had its value |
| `` `SV_COV_ASSERTION `` | `assertion` (new) | an assertion statement | it has succeeded, and not vacuously |

| The scope argument | Selects |
| --- | --- |
| `` `SV_COV_MODULE ``, instance | that instance alone |
| `` `SV_COV_HIER ``, instance or `$root` | the instance and everything below it |
| `` `SV_COV_MODULE ``, `"name"` | every instance of the module, interface or program |
| `` `SV_COV_HIER ``, `"name"` | these and everything below them, each instance once |

## Questions

1. **Is coverage on without an option?** Counting costs time, and the standard leaves it to the tool which parts of a design have coverage.
   - **Recommended: no.** Without `--code-coverage` the functions run and say `` `SV_COV_NOCOV ``. An option that is given then needs no `--coverage=<file>` when the design calls the functions.
2. **What is partial coverage?** `` `SV_COV_CHECK `` must say `OK`, `NOCOV` or `PARTIAL`.
   - **Recommended:** `PARTIAL` when some instance of the scope is outside `--coverage-scope`, has signals that kirimasim does not measure (unpacked arrays and signals without storage), or is a checker, and others have items. An instance that has nothing to cover, such as one without an assertion, does not make its hierarchy partial.
3. **When are signals read?** Toggles and states are sampled at the end of each time step (SCHEDULER_SPEC).
   - **Recommended: also at each call**, before it does anything, so that a value set just before the call counts.
4. **Do a stop and a reset change the coverage file?**
   - **Recommended: yes.** There is one set of counts. `branch` and `expression` points have no type in 40.3.1, so no function reaches them.
5. **Where does `$coverage_save` write?**
   - **Recommended:** to `<name>.kirimacov`, a text file with one line per point and a part for each type. `$coverage_merge` adds the counts when every line names the same point of the design, and says `` `SV_COV_ERROR `` otherwise. The first save of a run under a name starts the file anew, and a later one replaces the part of its type.
6. **What of a string that names no module?** 40.3.2.1 asks for `` `SV_COV_ERROR ``.
   - **Recommended:** accept also the name of a package and the path of an instance, as slang refuses the instance name of an interface or a program. Everything else is the error.

## The design

- **SIR:** `$coverage.control`, `$coverage.items`, `$coverage.save` and `$coverage.merge`; a table of the definitions with their instances; and a table that joins the sites of assertions to their points.
- **Kernel:** `CoverageAccess` holds the items of each instance and does the work of all five functions. The VPI functions of 40.5 will ask the same class. `Coverage::hitCode` is the one place that knows of a stop.
- **Assertions:** `Scheduler::tell`, which tells VPI what assertions did, also counts it. The six counts are the ones 40.5.2 asks for: attempts, successes, vacuous successes, failures, disabled and killed attempts.

Without a stop, the cost for a run with `--code-coverage` is one comparison per count. A run without the option pays nothing.

## Steps

| Step | Content |
| --- | --- |
| 1 | The five functions, and the kind `assertion` |
| 2 | The pragmas of 40.4 (`/* tool state_vector … enum … */`), which name the state register, its next-state signal and the states |
| 3 | The VPI properties and controls of 40.5 (V9 of the VPI plan) |

`$load_coverage_db` (19.9), which loads functional coverage, is no part of this proposal.

## Tests

`tests/cli/run_coverage_control_tests.py` makes hierarchies with random statements, toggles, machines and assertions, and calls the functions with random scopes. It computes every answer from its own model of the run, in both tiers. Designs of their own look at the errors, at the file of `$coverage_save`, and at a merge of two runs.
