# P5.1 proposal: `%p` of class handles

[日本語](p5-pattern-handles-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `1e3a534a`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It adds a layout kind to SIR format 1 by the rule of SIR_SPEC 1 and amends SIR_SPEC 5.9 and SYSTEM_TASKS 3.9 as given in "Specification changes".

## Why

Six of the places that UVM's short sets reach format a value of a type parameter with `%p` or `%0p` (`uvm_resource#(T)::m_value_as_string`, the data access policies, `uvm_queue#(T)::convert2string`), which a class handle binds in UVM's own uses. SYSTEM_TASKS 3.9 already gives the form of a class handle, `<class name>@<number>`, but SIR_SPEC 5.9 has no layout for it, and the shape check of class execution refuses any layout over objects.

## The rules

1800-2023 21.2.1.6 leaves the form of a class handle to the implementation, except that a null handle prints `null`. kirimasim's form (SYSTEM_TASKS 3.9): the name of the object's own class, `@`, and the number of the object among the objects of that class, counted from 1 in the order they were made (a shallow copy is made too); the same input gives the same numbers. The name is the class's name in the class table: a package class with its package's name (`p::item`), a specialization with its parameter values.

## Where it is implemented

- `sir`: the layout kind `handle` (`PatternLayout::Kind::Handle`), one value of a class type; the text form and the format-1 schema name it; `validatePatterns` checks the class type; `classExecutionShapeSupported` accepts handle layouts and containers of them.
- `vm`: the renderer gives the kernel's existing handle view the class name and the object's ordinal (`Heap::objectInfo`), or null; an element read from a container is converted from the heap's form first.
- `front`: `patternLayout` gives a class type the handle layout.
- `kernel`: nothing; its pattern renderer already prints a handle view.

`%p` of a null literal, of chandles, events and virtual interfaces, and of associative arrays stays unsupported.

## Specification changes

- SIR_SPEC 5.9 gains: "A `handle` layout holds one value of a class type and prints the object's class name and its ordinal among the objects of that class, or `null` (SYSTEM_TASKS 3.9); it is added to format 1 by the rule of section 1 (approved 2026-12-02)."
- SYSTEM_TASKS 3.9, the class-handle item, gains: "The class is the object's own class, named as the class table names it (a package class with its package's name), and the number counts from 1 (approved 2026-12-02)."

## Tests

A generated matrix (`tools/gen_pattern_handle_matrix.py`, in `tests/suite/values/`): the value (a handle of a package class, of a compilation-unit class, of a derived object through a base handle, null, a queue of handles, a dynamic array of handles with null) × the format (`%p`, `%0p`, `$sformatf`). Mutants: an ordinal that counts every object instead of those of the class, and the static class's name instead of the object's.

## Recommendation

Implement as described.
