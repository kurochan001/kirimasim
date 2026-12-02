# P5.1 proposal: array locator methods

[日本語](p5-array-locators-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `7cc48723`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends VALUE_SEMANTICS 7.9 as given in "Specification changes".

## Why

Four of the places that UVM's short sets reach are array locator methods: `find` and `find_first_index` on queues of sequence requests and sequences, and `unique` on a queue of callbacks, each with a `with` clause that calls a method. kirimasim implements the reductions, `min`, `max` and the ordering methods (VALUE_SEMANTICS 7.9), not the locators.

## The rules

What the standard says (1800-2023 7.12.1): `find`, `find_index`, `find_first`, `find_first_index`, `find_last` and `find_last_index` take a mandatory `with` clause that evaluates to a Boolean value and return a queue of the elements, or of the indices, that satisfy it (one at most for the first and last forms, the element closest to the left or right bound); `unique` and `unique_index` return one entry for each distinct value of the `with` expression, or of the element without one. An empty queue comes back when nothing matches. Indices are `int` for every array but an associative one. The traversal order, and the order of `unique`'s result, are unspecified.

kirimasim's rules, for VALUE_SEMANTICS 7.9, as for `min` and `max`: the receiver is captured once; each element's `with` expression is evaluated once, fixed arrays from the left bound and dynamic arrays and queues from index 0 upward, and `find_last` and `find_last_index` from the last element down. The first and last forms stop at the element they take, so the later elements' expressions are not evaluated. An element satisfies the clause when the value is true in the sense of 12.4 (a known nonzero value; X is not true). `unique` keeps the first element of each distinct value in that order; two values are the same when they are identical (case equality, so one X value is one value; strings by their characters, class handles by object, reals by ==). Indices of a fixed array count from its left bound. Effectful `with` expressions are allowed and follow that order.

## Where it is implemented

`front` only: `Lowerer::lowerArrayMethod`, which already captures the receiver, binds the iterator and builds the queue of `min` and `max`, gets the locator branch. No SIR, kernel or VM change.

Associative arrays stay unsupported for the locators, with a diagnostic (their indices are of the index type and their order that of the keys).

## Specification changes

VALUE_SEMANTICS 7.9 gains: "**Locator methods (approved 2026-12-02, [proposal](../notes/p5-array-locators-proposal.md)).** The receiver is captured once; each element's `with` value is evaluated once, from the left bound or index 0 upward, or from the last element down for `find_last` and `find_last_index`; the first and last forms stop at the element they take. An element is taken when the value is true in the sense of 12.4. `unique` and `unique_index` keep the first element of each distinct value, in that order, values being the same when identical. Indices of a fixed array count from its left bound. Associative arrays are not supported yet."

## Tests

A generated matrix (`tools/gen_array_locators_matrix.py`, in `tests/suite/arrays/`): the method (the eight locators) × the array (a queue of int, a dynamic array of strings, a fixed array of int with a descending range, a queue of class handles with a `with` clause that calls a method). Each design checks found and not-found cases, the count of `with` evaluations, and X values. Mutants: a `find_first` that does not stop at the first element, and a `unique` that keeps every element.

## Recommendation

Implement as described.
