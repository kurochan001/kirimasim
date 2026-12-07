# Names through a handle in `randomize() with` — proposal

[日本語](randomize-handle-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Base `8ad9ec92`. Status: **proposed, not approved**: the maintainer chose reading (b) on 2026-12-07 (question 2 of [the UVM workloads](p7-uvm-workloads.md)), and this note gives the rule, its first slice and the change of RANDOMIZE_SPEC. The specifications change only after the maintainer approves the words below.

## What the code shows

- In `obj.randomize() with {...}`, the block's `this` is the object: `lowerRandomize` binds `extra->thisVar` to the object, and `constraintName` takes the block's `this` and paths through `rand` handles as the object's fields. Every other handle is a value of the state: "another handle's fields are values of the state" (`src/front/lower_random.cpp`, whose source line names 18.4.1).
- A value of the state in an inline block is captured after `pre_randomize`. So `req.randomize() with { req.cs[0] == 0 }` compares `cs` as it was before the call, and when it was 1 the constraint has no solution. That is the `UVM_FATAL` of `spi_avip`'s `SpiSimpleFd8BitsTest`.
- 18.7 says where such a name resolves, not whether the field it reaches is a random variable. The AVIP and the tools that run it read `req.cs` as the object's `cs`.
- Comparing two class handles is an operation the VM runs today (`a == b` and `a == null` give the values the language asks), so the run-time match of the handle against the object needs no new SIR instruction.

## The rule: reading (b)

A property reached through a handle that holds the randomized object, or an object of one of its `rand` handles (18.4.1), when the call starts, is that property of the object: a random variable when the property is `rand`, and a field of the object otherwise. A property through any other handle is a value taken when the call starts (18.5.11).

## The first slice

The front end compares the base handle of the member access with the object when the call starts, after `pre_randomize`, where the state values are taken. When they are equal the property is the object's; when not, the field's value at that moment is used, as today. This covers the object named by a local variable, a class property, `this.h`, or an alias of the object.

Not in this slice: a handle to an object of one of the object's `rand` handles. Matching it needs a search of the object tree at the call, which is a later slice; such a name stays a value of the state.

## How it is lowered

- `ConstraintScope` gains the object and, per distinct base handle, one 1-bit argument. The argument is the equality of the handle and the object, computed after `pre_randomize` with the existing equality instruction.
- `constraintName` returns the field path together with the handle; `constraintRow` makes `Select(flag, Random(path), value)`, where the value is the state row that the name makes today, captured after `pre_randomize`.
- The rows are the ones `?:` already makes: no new SIR row kind, and no change of the kernel, the VM or the solver. A guarded name inside a guard is classified as reading a random variable; the solver sees the flag and decides the guard with it, so the compile-time omission of a body only waits for the flag (18.5.12).
- A null handle takes the value branch, which reports the null access as it does today.

## The change of RANDOMIZE_SPEC

**1.** In "The constraints supported", after the bullet "Calls", a new bullet:

> - **Names in a with block (18.7).** A property reached through a handle that
>   holds the randomized object, or an object of one of its `rand` handles
>   (18.4.1), when the call starts, is that property of the object: a random
>   variable when the property is `rand`, and a field of the object otherwise.
>   A property through any other handle is a value taken when the call starts
>   (18.5.11).

**2.** In "The execution of the first slice", a new subsection after "Constraint guards (18.5.12)":

> ### Names through a handle (18.7)
>
> The front end compares the handle with the object when the call starts, after
> `pre_randomize`, and constrains the property of the object when they are
> equal; otherwise the name is the field's value taken then. `req.randomize()
> with { req.cs[0] == 0 }` therefore constrains `req`'s `cs` whether `req` is a
> local variable, a class property or an alias of the object.
>
> A handle to an object of one of the object's `rand` handles is a value taken
> when the call starts until the next slice, which needs the object tree at the
> call.

## Tests

- A generated matrix, `tools/gen_randomize_receiver_matrix.py` (VERSION 1), in `tests/suite/proc/`: the base handle (a local variable, a class property, `this.` property, an alias, a handle changed by `pre_randomize`, a handle to another object, null) × the field (a `rand` 2-state, a `rand` 4-state, a non-`rand`, a bit-select, a `rand` handle and then its property) × the call (a function outside the class, a method) × `rand_mode` and `constraint_mode`.
- Each test fixes the variable through the handle and prints it, so a name read as a value of the state prints the old value; the expected outputs are written from 18.4, 18.5 and 18.5.11, never from kirimasim's output. The alias and the null cases make the slice's boundary visible.
- A mistake in `tools/mutants.py` makes the equality always false, the old reading; the matrix catches it.
- Existing tests keep their expectations unless a name in them goes through a handle that holds the object at run time.

## Not confirmed

- Whether the standard intends the alias of the object to be the random variable; 18.7 does not say, and the slice makes any handle that holds the object behave as it.
- Whether every row of the matrix is inside SIR's 64-bit constraint values; a bit-select and a property of a `rand` handle are the cases to watch.
- Whether the exact enumeration and the Z3 adapter handle the select over a random branch as intended; the implementation checks it first.
- The `rand` handle's object, which needs the object tree at the call.

## Approvals this note needs

1. The rule and its change of RANDOMIZE_SPEC, in both languages (recommended).
2. The first slice: the object itself, and a `rand` handle's object later (recommended).
3. The matrix and the mistake (recommended).
