# P5.1 proposal: `$typename` of class types

[日本語](p5-typename-class-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `567b10cd`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends SYSTEM_TASKS 8 as given in "Specification changes".

## Why

Eight of the places that UVM's short sets reach are `$typename` of a type parameter that a specialization binds to a class (`` `uvm_typename(T) `` in `uvm_resource`, the configuration and resource databases, and the data access policies). kirimasim names built-in, user-defined and array types (SYSTEM_TASKS 8), and reports class types.

## The rules

1800-2023 20.6.1 builds the string from the resolved type, with user-defined type names prefixed by their defining package or scope (step f), and says nothing more of classes. 6.22 and 8.25 make each class and each specialization a type of its own. The suite checks only that one type gives one string and different types different strings (SYSTEM_TASKS 8).

kirimasim's rule: a class type is named by its hierarchical name, its package or the instance it is declared in, then the classes around it, and for a specialization of a parameterized class the parameter values as slang writes them (`p::box#(p::base,5)`, `top.u.local_c`, `p::outer::nested`); a class of a compilation unit gets `$unit::` in front (`$unit::top_c`), as the other user-defined types of a compilation unit do. Two uses with the same parameter values, the defaults included, name one specialization and so give one string. Other tools' strings are not confirmed.

## Where it is implemented

`front` only: the class case of `typeName` (`src/front/type_name.cpp`).

## Specification changes

SYSTEM_TASKS 8, the `$typename` item, gains: "A class type is named by its hierarchical name: its package or the instance it is declared in, the classes around it, and for a specialization the parameter values as slang writes them; a class of a compilation unit gets `$unit::` (rule of this document, approved 2026-12-02)."

## Tests

A generated matrix (`tools/gen_typename_class_matrix.py`, in `tests/suite/values/`): where the classes are declared (package, compilation unit, module) × the comparison (a class and its typedef, a handle and its class, a base and a derived class, an outer and a nested class, two specializations by a value parameter, two by a type parameter, the default specialization and the same values written out, a type parameter inside the specialization and the actual type outside). Mutant: a specialization named without its parameters.

## Recommendation

Implement as described.
