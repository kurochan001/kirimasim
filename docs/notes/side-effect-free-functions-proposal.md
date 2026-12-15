# Functions without side effects — proposal

[日本語](side-effect-free-functions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-16. Base `d1bd5549` (after the [package-order and covergroup-read checks](front-order-and-bin-checks-proposal.md)). Status: **approved on 2026-12-16** under the maintainer's standing approval of recommendations, with one condition: a caller of section 3 is turned on only after the scan of section 5 shows that it rejects nothing legal in the suite and in the UVM tests.

`ch19/test_illegal_cg_function_side_effect` of the test repository calls, in a covergroup expression, a function that writes a variable outside itself. 19.5 forbids that, and slang accepts it. Five clauses put the same kind of restriction on the functions that some contexts call, and slang checks only the part about argument directions, and only for two of them. This note gives one analysis of what a subroutine does besides computing its result, and one caller per clause.

## 1. The rules

- **6.6.7.** The resolution function of a user-defined nettype is automatic or keeps no state, has no side effects, and neither resizes nor writes its input array.
- **16.6.** A function called in an expression of a concurrent assertion has no output, inout or ref argument (const ref is allowed), is automatic or keeps no state, and has no side effects. The subroutine calls of a sequence's match items are not such expressions (16.11).
- **17.8.** The right side of an assignment to a checker variable may call functions under the restrictions of 16.6.
- **18.5.11.** A function called in a constraint has the restrictions of 16.6. In addition, it does not change the constraints, for example with `rand_mode` or `constraint_mode`. 18.5 also bans operators with side effects in constraints, which slang already checks.
- **19.5.** A function called in a covergroup expression has the restrictions of 16.6. In addition, it reads no variable outside its own scope that is not a constant, and it calls only constant system functions (11.2.1).

slang reports the output, inout and ref arguments of such functions in assertions (`AssertionFuncArg`) and in constraints (`OutRefFuncConstraint`). It checks none of the rest.

## 2. The one place: `SubroutineEffects`

`SubroutineEffects` (`src/front/subroutine_effects.cpp`) gives, for a subroutine, a summary of what it does besides computing its result. It records the first place of each kind of effect:

- an output, inout or non-const ref formal;
- a write to storage that is not its own:
  - a variable or net that it does not declare;
  - anything written through a class handle, including the properties of `this`;
  - a nonblocking assignment;
  - a built-in method that changes such storage, such as `push_back` or `delete`;
- state kept between calls: a local of static lifetime that the subroutine writes, and reads before a plain assignment at the top of its body has assigned it at that call;
- a system task or function with an effect:
  - output, and file input and output;
  - the random generators;
  - run control and severity tasks;
  - `randomize`, `srandom`, and the setters `rand_mode` and `constraint_mode`;
- an event trigger, or a `fork`;
- a call to an imported function that is not declared `pure` (35.5.1.3, 35.5.2);
- a call to a method of the built-in classes of `std` (`process`, `mailbox`, `semaphore`);
- for 19.5 only, a read of a variable or net outside itself that is not `const`, and a call of a system function that is not one of the constant system functions of 11.2.1;
- for 6.6.7 only, a write to one of its own input arguments.

A call inside the body adds the callee's summary. An output or ref argument also counts as a write to the actual argument. A summary is memoised, except one computed while one of its callees was still being computed, which happens in a recursive cycle. Such a summary is computed again when it is next asked for, so no cycle hides an effect. A virtual call counts the method it is bound to, not its overrides.

## 3. One caller per clause

Four callers are in the same file, and `checkElaboratedDeclarations` calls them, so `kirimasim parse` reports them as a run does. The fifth, for 19.5, is in `Lowerer::checkCoverageDeclaration`, which already decides what a covergroup expression is and which names it may read; like the rest of that check, a run reports it and `kirimasim parse` does not. Each caller looks only at calls of user subroutines and imported functions. A system function is judged where it is called, by the effects above.

| Clause | Caller | Calls it looks at | Effects it reports |
| --- | --- | --- | --- |
| 6.6.7 | `checkResolutionFunctions` | the resolution function of each user-defined nettype | state, writes, other effects, writes to its input |
| 16.6 | `checkAssertionCalls` | calls in concurrent assertions, except in match items | output arguments, state, writes, other effects |
| 17.8 | `checkCheckerCalls` | calls on the right side of an assignment to a checker variable | the same as 16.6 |
| 18.5.11 | `checkConstraintCalls` | calls in constraint blocks and inline constraints | the same, plus `rand_mode` and `constraint_mode` |
| 19.5 | `Lowerer::checkCoverageDeclaration` | calls in covergroup expressions | the same as 16.6, plus reads outside and system functions that are not constant |

**Diagnostic.** One error at the call, with a note at the effect:

`error: function 'f' is called in a constraint but writes 'count', which is outside it (IEEE 1800-2023 18.5.11)`

**Option.** None. A caller that the scan does not clear is not committed, and the note records it with the scan's numbers.

## 4. What it would reject

- a function that counts its calls in a module, package or static class variable;
- a function that prints with `$display`;
- a function that draws with `$urandom`;
- a function that calls an imported function that is not `pure`;
- a function that pushes onto a queue it does not own;
- for 19.5, a function that reads a module or class variable that is not `const`.

The first is the target test.

## 5. The scan before any caller is turned on

A scratch build turns all five callers on. It runs `kirimasim parse` on three sets of tests, and also `--dump-sir` on those that declare a covergroup, since only lowering reaches the caller of 19.5:

- every test of `tests/suite`;
- the 23,214 files of the test repository, with the files, include directories, defines and top that each header names;
- the 2,826 UVM tests with uvm-core 2020.3.2, through the UVM runner's command line.

It counts, for each caller and each kind of effect, the tests rejected, and tells legal tests from illegal ones by their headers. A caller is turned on only if it rejects no legal test of the suite and no UVM test. The results are in section 6.

## 6. Scan results

The scratch build had all five callers on (base `118785f6`).

| Set | Tests | Scanned | Legal tests rejected | Illegal tests rejected |
| --- | --- | --- | --- | --- |
| `tests/suite` | 20,784 | 3,753 | 0 | 0 |
| test repository | 23,135 files with a header, of 23,214 | 1,862 | 0 | 10 |
| UVM tests, uvm-core 2020.3.2 | 2,826 | 536 | 0 | none expected |

"Scanned" counts the tests whose own sources mention one of the contexts; the others cannot reach a caller. For the UVM tests, one test that mentions none was also run, for uvm-core itself, and a copy of a UVM test whose constraint calls a function that logs with `` `uvm_info `` was rejected, which shows that the summary follows calls into uvm-core. 22 UVM tests stop at slang's own errors before the callers, on the unchanged build too.

No caller rejects a legal test, and none of the three sets calls `$display` or another acting system task in a function that a constraint calls, so all five callers are on. The ten rejected tests of the test repository are its tests of these clauses: 6.6.7 three (two write the input array, one a module variable), 16.6 two, 17.8 two, 18.5.11 two (one calls `rand_mode`) and 19.5 one, `ch19/test_illegal_cg_function_side_effect`. All ten pass with the callers; without them, nine stop as unsupported later and one fails.
