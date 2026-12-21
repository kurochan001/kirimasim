# P5.1 proposal: `$cast` to enumerated types

[日本語](p5-enum-cast-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `2d29573a`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends VALUE_SEMANTICS 7.4 as given in "Specification changes".

On 2026-12-22, [#335](https://github.com/kurochan001/kirimasim/issues/335) revised the enum membership rule in this proposal. The current rule in [VALUE_SEMANTICS 7.4](../spec/VALUE_SEMANTICS.md) accepts an exact match to a declared item, including its X and Z bits.

## Why

Four of the 61 places that UVM's short sets reach are `$cast` as a function to an enumerated type, all in the report handler, message and server: `if ($cast(l_verbosity, m_max_verbosity_level))`, an `int` checked against `uvm_verbosity`. kirimasim implements `$cast` for class handles (8.16) only.

## The rules

What the standard says (1800-2023 6.24.2): `$cast` assigns the source expression to the destination variable when the assignment is valid. Called as a function it returns 1 then, and otherwise returns 0 and leaves the destination unchanged, with no error; called as a task, an invalid assignment is a run-time error. For an enumerated destination the assignment is valid when the source's value lies within the enumeration's values.

kirimasim's reading, for VALUE_SEMANTICS 7.4: the source's value is compared as a number with the value of each item, so both are extended by their own signedness to one bit more than the wider of the two; a value with an X or Z bit is no item's value. Thus `4'b1110` is not the item `-2` of a signed 4-bit enumeration, while `4'sb1110` is, and `64'd4294967296` is not the item `0` of an `int` enumeration. The destination is captured before the source is evaluated, as for class casts (class contract 5).

## Where it is implemented

`front` only: `Lowerer::lowerEnumCast` compares the source with each item by case equality at the common width and stores the converted value through the captured reference when one matches. No SIR, kernel or VM change.

What stays unsupported, with a diagnostic: `$cast` to an enumeration called as a task (its run-time error), a destination that is a class property (as for class casts), and sources that are not integral.

## Specification changes

VALUE_SEMANTICS 7.4 gains, after "Casts to enumerated types": "**Dynamic casts to enumerated types (`$cast`, 6.24.2; approved 2026-12-02):** the cast is valid when the source's value equals the value of one of the items, compared as numbers (both extended by their own signedness to one bit more than the wider); a value with X or Z is never valid. The function form then assigns the value converted to the enumeration and returns 1, and otherwise returns 0 and leaves the destination unchanged."

## Tests

A generated matrix (`tools/gen_enum_cast_matrix.py`, in `tests/suite/values/`): the enumeration (`int` base with consecutive items, a two-state base with sparse items, a four-state base, a signed base with a negative item) × the destination (module variable, automatic variable, element of an unpacked array, member of an unpacked structure). Each design casts items, values that are no item, values that are an item only after truncation, values that differ only in sign, and values with X or Z bits, and uses `$cast` as a condition. Mutant: a cast that compares at the enumeration's own width (truncating the source).

## Recommendation

Implement as described.
