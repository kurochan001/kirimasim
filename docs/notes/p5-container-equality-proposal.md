# P5.1 proposal: equality of queues and dynamic arrays

[日本語](p5-container-equality-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `a1d450b4`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends VALUE_SEMANTICS 3.14 as given in "Specification changes".

## Why

UVM's field macros compare queues and dynamic arrays with `!==` (`m_uvm_compare_begin`, through `uvm_field_queue_string` and its kin); one of the places the short sets reach is such a comparison, reported as "comparison of these types". kirimasim compares fixed unpacked arrays and structures (VALUE_SEMANTICS 3.14), not dynamic containers.

## The rules

1800-2023 7.4.6 and 11.2.2 allow the equality operators on arrays of equivalent types, which slang checks; 6.22.2 makes dynamic arrays and queues of one element type equivalent whatever their sizes. The standard does not say what two arrays of different sizes give. kirimasim's rule, for VALUE_SEMANTICS 3.14: the rule of fixed aggregates, element by element from index 0, and two arrays of different sizes are unequal (`==` and `===` give 0); two empty arrays are equal. Both operands are evaluated, left first, and captured before their elements are read.

## Where it is implemented

`front` only: `Lowerer::compareContainers`, which the binary operators reach for two queues or dynamic arrays, folds the pairs' comparisons with the same operator as `compareAggregates` does. Elements that are aggregates or containers, and associative arrays, stay unsupported.

## Specification changes

VALUE_SEMANTICS 3.14 gains: "**Queues and dynamic arrays (approved 2026-12-02):** the same rule, element by element from index 0; two of different sizes are unequal (`==` and `===` give 0), and two empty ones are equal. Both operands are evaluated, left first, and captured before their elements are read. Elements that are aggregates or containers, and associative arrays, are not supported yet."

## Tests

A generated matrix (`tools/gen_container_equality_matrix.py`, in `tests/suite/values/`): the element type (string, int, logic with X, class handle, real) × the container (queue, dynamic array) × the case (equal, one element different, different sizes, both empty). Mutant: arrays of different sizes that compare equal.

## Recommendation

Implement as described.
