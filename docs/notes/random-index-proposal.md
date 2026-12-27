# Proposal: a random variable as the index of an array in a constraint

[日本語](random-index-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-28. Status: **approved on 2026-12-28** under the maintainer's standing approval of recommended answers. Issue [#397](https://github.com/kurochan001/kirimasim/issues/397).

## Summary

Traffic for a memory controller is aimed at its state: the row that is open in a bank, a free entry of a table, an address in one of several regions. A constraint such as `row == open_row[bank]` says this in one line, with `bank` and `row` both random. Today it is refused, at compile time or in the middle of the run. This proposal lets the solver choose the index and the element together.

| Form, with `bank` random | Today | In this proposal |
| --- | --- | --- |
| `row == open_row[bank]`, a fixed-size array, a dynamic array or a queue of the state | error of the run | yes |
| the same with several dimensions, or a member of a structure: `open[rank][bank].row` | error of the run | yes |
| the same with an associative array with integral keys | error of the compilation | yes |
| `v[pick] == 9`, an array whose elements are random | error of the run | yes |
| `is_open[bank]`, `table[8 * bank +: 8]`, a part of a packed value | error of the compilation | yes |
| the array is a variable of a module, or of another object | error of the compilation | yes |
| `std::randomize(bank, row) with {row == open_row[bank];}` | error of the compilation | yes |
| `unit[bank].busy == 0`, an array of handles | error of the run | yes |
| `lists[bank].size() == 2`, the size of an array that the index selects | error of the run | no: reported as unsupported |

## The rule

IEEE 1800-2023 18.3 lets a constraint be any expression over integral and real operands, and asks for values under which all constraints hold. A select is such an operand. Only 18.5.7.1 speaks of index expressions, for `foreach`, where it names loop variables, constants and the state. No clause says what a random index outside the array means.

- **The value.** For each value of the index, the select has the value of the element that the index names. The solver chooses the index and what the constraint compares with it together.
- **An index outside the array** is no solution where the constraint needs the element. The select would read x, and no constraint takes an x (18.3). So `row == open_row[bank]` keeps `bank` in the array without a constraint of its own, and with an associative array `bank` takes one of its keys. If nothing is left, `randomize()` returns 0 as for any other contradiction.
- **Where the element is needed** follows the rule for guards (18.5.12), for each choice of values: not behind an implication or an `if` whose condition is false, not in the arm that `?:` leaves out, and not in an operand of `&&` or `||` when the other one decides. A negation needs what its operand needs: `!(row == open_row[bank])` keeps `bank` in the array too.
- **An index that is known** before the solver runs keeps its rule: outside the array it fails the call (#211), as the user has to exclude it with a predicate (18.5.7.1).
- **A soft constraint** with such an index is not met by an index outside the array, and gives way as any other.
- **A null handle** on the way to the element, as in `unit[bank].busy`, is as an index outside the array: `bank` names one of the objects.
- **An element with x or z bits** is an error of the run, `kirima-constraint-unknown`, as other values of the state are, also when a different element could be chosen: 18.3 makes such values an error.
- **The choice of values (K7).** The index, and the random elements of the array, are in one group with the other variables of the constraint. `solve bank before row` chooses the index first.

## Limits

- The random indexes of one call select from 1,048,576 elements at most, all together. More is an error of the run with the tag `kirima-constraint-unsupported`.
- Other uses of such an index, as the size of an array that it selects, a loop over one, or `solve a[i] before b`, stay unsupported. An error at run time now has the tag `kirima-constraint-unsupported` (K4) too. It cannot be found at compile time, as `rand_mode(0)` makes a random variable a value of the state.
- A function with a random index in its argument keeps its rule: the arguments are chosen first (18.5.11), so an index that is outside the array then fails the call.

## Changes of the specifications

- **RANDOMIZE_SPEC**: a section "Random indexes" with the rule and the limits; the sentences that call such an index an error go.
- **UNSPECIFIED_BEHAVIOR**: a row K14 for the index outside the array.
- **SIR_SPEC 5.11**: a row `Reduce` can join the elements by the new operation `Select`: it gives the value of the element whose index equals a value from outside the loop, and has none when no index does. The loops are those of `foreach` and of `inside {array}`, so every array that these can go through can be selected from.

## Other ways that were looked at

- **Choose the index first**, as if it were of the state, and solve for the rest. It is cheap, and it fails calls that have solutions: with `row == 7` fixed, only the banks with row 7 are possible. 18.3 asks for a solution when one exists.
- **One implication for each element**, as the `foreach` form of the issue does. It gives the same solutions. The rows of the constraint would then depend on the size of the array, and the index outside it would be free instead of excluded.
- **Arrays in the solver.** The solver knows them, but kirimasim's own search, which answers most calls, does not. Choosing from a list serves both.

## Checks

A matrix of tests goes over the kind of array (fixed, two dimensions, dynamic, queue, associative, packed vector, member of a structure), whose it is (the state of the object, random, of a module, of another object, of the caller), where the constraint stands (a class, `with`, `std::randomize`, `foreach`) and the form around it (alone, behind an implication, negated, `soft`, `dist`, an index of an index). Each test counts over many calls that every index inside the array occurs and none outside it, and small cases are compared with the list of all solutions.
