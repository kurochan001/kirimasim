# P5.0 proposal: one diagnostic per unsupported declaration

[日本語](p5-unsupported-declarations-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `8d255bf1`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is item 4 of the [P5.0 proposal](p5-uvm-inventory-proposal.md#what-is-still-missing), which needed a proposal of its own after two measurements; decision 4 of the [P5 plan](p5-plan.md#decisions) asked for it now. Nothing under `docs/spec/` changes.

## The problem

When making SIR meets an unsupported declaration while it discovers classes, the run reports one diagnostic and ends. On the UVM library every run therefore shows one blocker: the [bring-up ledger](p5-uvm-bringup.md#ledger-of-blockers-by-stage) can show only the first declaration that static storage reaches, and each fix reveals the next one.

## The rule and where it is implemented

**Rule.** CLI.md 5, "Unsupported constructs": when making SIR meets an unsupported construct, kirimasim gives a diagnostic at its position and ends with code 2; it is never ignored silently. The rule does not limit the run to one diagnostic. Procedures, static properties of classes, and module and package variables already recover after their diagnostic (each is a unit of recovery in `Lowerer`), so one run reports the unsupported constructs of several of them.

**The two places that do not recover.** `Lowerer::discoverClasses` calls `Lowerer::classOf` for every class type it meets, and `classOf` lowers the types of the instance properties. An unsupported property type throws out of both, past every catch, to the outer catch of `front::compile`, and lowering stops there. The proposal makes each discovered type and each instance property a unit of recovery, as the others are:

1. In `classOf`, an unsupported instance property is reported at its declaration and skipped; the other properties of the class are still lowered.
2. In `discoverClasses`, an unsupported class type is reported and discovery goes on with the next type. A built-in class (`process`, `mailbox`, `semaphore`) has no place in the source, so it is reported at the expression or declaration that uses it, as `typeOf` already does; today that path reports it at no place (`:0:0`).
3. A place and message already reported is not reported again (`Lowerer::report`). Without this, one declaration in a parameterized class is reported once for each specialization, and an array of instances once for each element.

After discovery, `lower` still stops when there are errors, as today. Nothing that was unsupported becomes supported, the exit code stays 2, and the first diagnostic, which the result file records as `first_error`, is the same.

## The two measurements

Measured on 2026-12-02 on the base, first with a prototype of items 1 and 2 and then with items 1 to 3 as implemented, each against the unchanged build. The numbers below are those of the implementation unless they say otherwise.

1. **Existing expectations that change: one line.** All 4,088 suite tests with `:expected_stderr:` or `:expected_error:` give the same result with the change as without it (one, `proc/random_seed_not_a_variable`, mismatches with both builds when run outside CTest, and passes under CTest), and so do the unit tests `class_front`, `inside_front` and `pattern_front`. Item 3 changes one line of `tests/cli/unsupported_matrix.stderr`: an array of two UDP instances with an unconnected port, `p row[1:0](ys, a, );`, gave the same diagnostic twice at one place, and gives it once. `tools/gen_unsupported_matrix.py` stated "one line per element" for it; its rule and that line change in a commit of their own, before the implementation (CLAUDE.md, "Changes of expected values go in separate PRs").
2. **Declarations the library reports.** With the prototype of items 1 and 2, the stage 0 test gave 48 diagnostics at 38 places instead of one, and the 31 short-set tests 83 distinct places in the library, some of them repeated for each specialization and some built-in classes at no place. With items 1 to 3 as implemented, the stage 0 test gives 44 diagnostics at 43 places, and the 31 short-set tests reach 176 distinct places in the library: 62 associative arrays, 92 uses of `std::process`, 8 of `std::semaphore`, 6 of `std::mailbox`, 5 event properties of classes, 2 unpacked structure types and 1 associative element type. Every run still ends with code 2 and gives the same first diagnostic. [Record of the places](../measurements/2026-12-02/uvm-unsupported-places.json)

## Tests

A generated matrix (`tools/gen_unsupported_declarations_matrix.py`, 57 designs), in tests/cli/ since the diagnostics of unsupported constructs are kirimasim's own rule (TEST_SUITE): several unsupported declarations reached in one run, by the place of each (an instance property of a class reached through static storage, an instance property of a class that is constructed, a package variable, a module variable, a local of a static method called from an initial procedure of its own: a subroutine is lowered inside the procedure that calls it, so the procedure is the unit there) × their number (one, two, three, in different classes and in one class) × the construct (an associative array, a `process`, a `mailbox`). Each run ends with code 2 and one diagnostic at each place, in source order, each once. With the change all 57 pass; the unchanged build passes 15, those with one declaration and the package and module variables of associative arrays. A mutant that stops at the first unsupported property of a class is caught.

## Recommendation

Implement items 1 to 3 with the matrix, and bring the ledger of the bring-up note up to date with the full list of what stage 0 meets.
