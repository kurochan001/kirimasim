# P5.1 proposal: `%p` and the locator methods of containers of structures

[日本語](p5-struct-container-values-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `88e1434e`. Status: **approved by the maintainer on 2026-12-02**, as recommended below. It amends VALUE_SEMANTICS 7.9, SIR_SPEC 5.9 and SYSTEM_TASKS 3.9 as given in "Specification changes".

## Why

The last two P5.1 places that UVM's short sets reach use a queue of unpacked structures as a value ([ledger](p5-uvm-bringup.md)):

- `uvm_factory.svh:2260`: `type_alias_inst = m_inst_aliases.find(i) with (...)`, a locator method on a class property that is a queue of structures, assigned to an automatic queue of structures.
- `uvm_queue.svh:233`: `$sformatf("%p", queue)` in `uvm_queue #(T)` with a structure `T`.

Both are reported as unsupported: a container of structures is laid out as one container per member (SIR_SPEC 4.2), so it is not one value that a method can return or that `%p` can take.

## The rules

- **Locator methods (7.12.1; VALUE_SEMANTICS 7.9).** The approved rules apply unchanged: the receiver is captured once; each element's `with` value is evaluated once, from index 0 upward (from the last for `find_last` and `find_last_index`); the first and last forms stop at the element they take. With a structure element, `item` is the element, and `item.m` its member `m`. `find`, `find_first`, `find_last` return a queue of structures; the `_index` forms return a queue of `int` as for any array.
- **`%p` (21.2.1.6; SYSTEM_TASKS 3.9).** A queue or dynamic array of structures prints as an array of structures: `'{'{a:1, b:2}, '{a:3, b:4}}`, the positional form for `%0p`.

kirimasim's choices for its layout:

- A locator result of structures is used as an assignment to a container of structures, which takes it member by member; any other use of such a result stays unsupported for now, with a diagnostic.
- A pattern layout of a container may have a structure as its element; it then takes one operand per member container, in the leaf order of 4.2, and the element at index `i` is the record of the members' elements at `i`. Associative arrays under `%p` stay unsupported, as they are for any element type.

## Where it is implemented

- `front`: the locator lowering (`Lowerer::lowerArrayMethod`) binds `item` to the element's storage (the member containers with the index), as it already does for fixed arrays of structures, and gathers the taken elements into one buffer per member; the assignment of such a call to a container of structures stores each buffer into its member. `capturePatternArgument` gives a container of structures as its member containers.
- `sir`: SIR_SPEC 5.9's container layout gains a structure element with one operand per member container; the verifier checks that the operands are containers of the same kind whose elements match the record's leaves.
- `vm`: the pattern walker reads the record of index `i` from the member containers. `kernel`: nothing.

## Specification changes

- VALUE_SEMANTICS 7.9, locator methods: "On a container of unpacked structures (approved 2026-12-02), `item` is the element; `find`, `find_first` and `find_last` give a queue of structures, which an assignment to a container of structures takes member by member; other uses of that result are not supported yet."
- SIR_SPEC 5.9: "A container layout whose element is a record of single values (approved 2026-12-02) takes one operand per member container, in the leaf order of 4.2; the element at index `i` is the record of the members' elements at `i`."
- SYSTEM_TASKS 3.9, implementation status: queues and dynamic arrays of structures are printed.

## Tests

Two generated matrices. Locators (`tools/gen_struct_locator_matrix.py`, `tests/suite/arrays/`): the container (queue, dynamic array) × the method (`find`, `find_first`, `find_last`, `find_index`, `find_first_index`, `find_last_index`) × the key (a member, a nested member, a call taking a member) × where the receiver is (a module variable, an automatic variable, a class property) × the target (a module queue, an automatic queue). `%p` (`tools/gen_struct_container_pattern_matrix.py`, CLI token comparison as for other `%p` forms): the container (queue, dynamic array, empty) × the structure (flat, nested, with a string and a class handle) × the place (module, automatic, class property) × `%p`, `%0p`, `$sformatf`. Mutants: `item` bound to the wrong index; a member read from the wrong member container.

## Recommendation

Implement as described.
