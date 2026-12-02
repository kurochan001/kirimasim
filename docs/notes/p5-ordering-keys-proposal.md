# P5.1 proposal: ordering keys that call functions

[日本語](p5-ordering-keys-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `aee30b24`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends VALUE_SEMANTICS 7.9 as given in "Specification changes".

## Why

`sort`, `rsort` with a `with` key that calls a function or a method are reported as "ordering with an effectful or unverified-pure key": front cannot prove a call free of side effects, so every call counts. UVM sorts by `item.get_full_name()` in the phase hopper, which runs every phase, and in the command-line report; both are among the places its short sets reach.

## The rules

1800-2023 7.12: the `with` expression is evaluated with each element; if it has side effects, "the results may be unpredictable". The standard sets neither the number nor the order of the evaluations, nor what a key that changes the array does to the ordering. VALUE_SEMANTICS 7.9 already sets them for pure keys (once per element, in increasing cardinality order, before any value moves) and for the keys of `min`, `max` and the locator methods, whose effects follow that order.

kirimasim's rule, for every key: each key is evaluated once, in increasing cardinality order, before any value moves. The item of a key is the element at its position when that key is evaluated, so a key sees what the earlier keys did. Values then move, as for pure keys, among the positions the array had when the method began. If the keys changed the number of elements of a dynamic array or queue, no value moves: the array stays as the keys left it. A pure key cannot change the array, so this is the present rule for pure keys.

## Where it is implemented

- `front`: `Lowerer::lowerArrayMethod` no longer rejects such keys. The ordering reads each element for its key through the receiver captured at the start, and before moving values compares the number of elements with the number at the start.
- `sir`, `kernel`, `vm`: nothing.

## Specification changes

VALUE_SEMANTICS 7.9: "Effectful ordering keys remain an explicitly diagnosed initial limitation." becomes: "Keys with side effects, calls among them, follow the same order (approved 2026-12-02): the item of each key is the element at its position when the key is evaluated, so a key sees what earlier keys did; values then move among the positions the array had at the start; if the keys changed the number of elements of a dynamic array or queue, no value moves (the standard leaves the results of such keys unpredictable, 7.12)."

## Tests

The CLI test `tests/cli/run_array_ordering_key_tests.py` expected the diagnostic for calls in keys; it changes, in a commit of its own, to run the same 36 designs and check that each key is evaluated once and the order. A generated matrix (`tools/gen_ordering_key_matrix.py`, in `tests/suite/arrays/`): the array (fixed, dynamic, queue) × `sort`, `rsort` × the key (a counting function, a function that rewrites a later element, a function that adds an element, a method of the element's object) × where the sort is (a module process, a task through a `ref` argument). Mutants: no size check; keys read from the array as it was at the start.

## Recommendation

Implement as described.
