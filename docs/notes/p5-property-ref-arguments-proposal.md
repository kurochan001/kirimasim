# P5.1 proposal: class properties as `ref` arguments of functions

[日本語](p5-property-ref-arguments-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `152daebe`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends SIR_SPEC 5.8 (`object.ref`) as given in "Specification changes".

## Why

Four of the places that UVM's short sets reach pass a class property to a `ref` formal: `uvm_callbacks#(T, CB)::get_first(m_i, m_obj)` and `get_next` with the iterator's `int m_i` (`uvm_callback_iter`), `uvm_spell_chkr#(T)::check(rtab, s)` with the pool's table, and a dynamic-array property of a register item. kirimasim reports "a ref argument of this actual" and "reference to a class property": `object.ref` gives a reference to a container field only as a container receiver within one statement, because a reference must not outlive what it names.

## The rules

1800-2023 13.5.2: a `ref` formal refers to the actual variable, here a property of an object, for the duration of the call; writes through it change the property at once. The object is alive for the call: the caller holds the handle it named the property through, and the collector's roots include the references a frame holds (RUNTIME_ABI 6).

kirimasim's boundary: a function never waits, so a reference it receives ends with the call. A class property may therefore be the actual of a `ref` or `const ref` formal of a function (also a method called as a function); for a task, which may wait while the object is dropped, it stays unsupported. The property is a variable field without fixed dimensions, of an integral, real, string or container type; class-handle and event properties stay unsupported, as the other references to class-typed storage do.

## Where it is implemented

- `sir`: `object.ref` also names an integral, real or string field, with the result `ref` (its target the field's type), and its result may be an actual of `call`, `object.call` and `object.call.direct`, besides a container receiver and `load.ref`; the verifier checks both.
- `front`: `Lowerer::lowerCallTo` makes `object.ref` for a class property given to a `ref` formal of a function.
- `kernel`: `Heap::objectCell` gives the cell of a scalar field too, not only of a container field.
- `vm`: nothing; `object.ref` already gives the heap reference of the field's cell, and `load.ref` and `store.ref` already go through heap references.

## Specification changes

SIR_SPEC 5.8, the `object.ref` paragraph, gains: "It also names an integral, real or string field, with the result `ref`; and its result may be an actual of `call`, `object.call` and `object.call.direct` (a function never waits, so the reference ends with the call), which `front` makes for a class property given to a `ref` or `const ref` formal of a function (approved 2026-12-02)."

## Tests

A generated matrix (`tools/gen_property_ref_matrix.py`, in `tests/suite/proc/`): the property type (int, logic vector, string, real, queue of int) × the call (a module function, a static method, an instance method of the same object, an instance method of another object) × how the property is reached (unqualified, through a handle). Each function reads the property through the reference, writes it, and the caller sees the write and a second call sees the new value. Mutant: `object.ref` of a scalar field that refers to the first field of the object instead.

## Recommendation

Implement as described.
