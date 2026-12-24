# Tagged unions and pattern matching — proposal

[日本語](tagged-unions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `21e56734d`. Status: **approved on 2026-12-24** as recommended, with the rest of the [order of work](feature-gaps.md#order-of-work). Implemented; see the [result](#result).

## Summary

- **What is missing.** Only packed tagged unions could be declared, and only constant functions could match them against patterns. `tagged M value`, `case … matches`, `matches` in `if` and `?:`, and every unpacked tagged union were reported as unsupported. 94 tests of kirimasim-tests need them.
- **What was unsafe.** A member of a packed tagged union could be read although the tag named another one. The standard asks for a check (11.9).
- **Proposed.** An unpacked tagged union is stored as a structure of its tag and its members, so everything that works for structures works for it. Patterns are matched in one function for every construct.

```systemverilog
typedef union tagged {
  void Idle;
  int  Num;
  struct { bit [7:0] lo, hi; } Pair;
} item_t;

case (item) matches
  tagged Num .n &&& n < 0 : $display("negative %0d", n);
  tagged Pair '{.lo, 0}   : $display("only lo: %0d", lo);
  default                 : $display("%p", item);
endcase
```

## Storage

| Union | Where the tag is | Where the member is |
| --- | --- | --- |
| Packed (7.3.2) | The upper bits of the vector; no bits when there is one member | The lower bits. The bits between are undefined: x, or 0 in a two-state union |
| Unpacked | A leaf of its own in front, always four-state | Every member has its own leaves, as in a structure. A `void` member has none |

- **At first** the tag of an unpacked union is x, so no pattern matches and every member access is an error (11.9: an uninitialized union is undefined).
- **`tagged M v`** stores the tag and the member, and sets the leaves of the other members to 0, `""` or null. So `==` and `!=` compare two unions leaf by leaf, as structures.
- **The cost** is the sum of the members' sizes instead of the largest one. An overlay would save memory, but strings, queues, classes and reals cannot share bits.

## Member access

A read or a write of `u.M` first compares the tag. If it names another member, the run ends with a run-time error and exit code 2, as for a null class handle:

```
item.sv:14: error: the tag of the union does not name its member 'Num' [top @ 20ns]
```

This is also the rule for a packed union, and for a continuous assignment at time 0. A pattern reads a member without the danger, because it looks at the tag itself.

## Patterns

| Case | Rule |
| --- | --- |
| The value | Evaluated once, before the first pattern |
| Tag | Compared with `===` in `case`. `casez` and `casex` ignore the same bits as without `matches` (12.6.1) |
| Constant | Must be integral (12.6); another type is an error in the design |
| Name `.n` | A variable of the matched part's type. It gets its value after the whole pattern has matched |
| `&&&` | Left to right, until one clause is not true. That clause gives the result: 0, or x |
| `?:` with an x result | Both sides are merged (11.4.11). The names of patterns that were not reached have their type's default value |
| `unique`, `priority` | The same violation reports as without `matches` (12.5.3) |

`%p` prints `tag:value` in the braces of an assignment pattern (21.2.1.6): `'{Num:-5}`, or `'{Idle}` for a `void` member. A tag that names no member prints as `x`. The first version printed `Num:-5` without the braces. In a structure that gave `'{it:Num:-5}`, which is no assignment pattern, so it was changed on the same day.

## Where it is decided

- **`Record`** (`lowerer.h`) says what parts a structure or a tagged union has, in which order. Assignment, arguments, containers, comparison and random access all go through it.
- **`matchPattern`** matches one pattern. `checkTag` guards one access. Both are in `lower_match.cpp`.
- **The kernel** prints a union by its run-time tag; two new kinds of layout, `tagged` and `packed-tagged`, describe it (SIR_SPEC.md 5.9). They are added to format 1 by the rule of its section 1.

**Amendments:** SIR_SPEC.md 4.2 and a new 4.4 (storage, access, patterns), 5.9 (the two layouts); SYSTEM_TASKS.md 3.9 (`void` members and undefined tags); WAVEFORM.md 2 (left out).

## Tests

- `tools/gen_tagged_union_matrix.py` makes two matrices. **Patterns:** union × construct (`case`, `if`, `?:`) × place (8). **Storage:** union × holder (13) × access (write and read, wrong read, wrong write).
- `tests/cli/run_composition_tests.py` gets four selections: a member of a tagged union and a part of it, unpacked and packed, in all 32 places and with every statement.
- Tests by hand for `casez`/`casex`, `unique`/`priority`, x in `&&&`, members of dynamic types, and unions in containers with `%p`.

## Not included

- **Untagged unpacked unions** (7.3.1) stay unsupported. They need shared storage, which is another mechanism.
- **Waveforms** leave tagged unpacked unions out, as other types that a VCD cannot describe.
- **A tagged union as the key** of an associative array stays unsupported when it is unpacked.

## Result

Done on 2026-12-24. The names of the parts are those of [Where it is decided](#where-it-is-decided).

| Check | Result |
| --- | --- |
| Generated and hand-written suite tests | All 129 pass. The VM, native code and a run from saved SIR print the same |
| `%p` (`tests/cli/tagged_union_pattern`) | All 28 designs print the expected tokens |
| Composition test with the four new selections | 11,057 combinations run, 2,607 are illegal SystemVerilog, none is refused, none fails |
| kirimasim-tests that need tagged unions or patterns | 89 of 94 pass, 2 are not run here, 3 stay unsupported |

The tests that stay unsupported need an untagged unpacked union (7.3.1) or a random unpacked structure, which are other mechanisms.

Two things turned out differently from the proposal:

- **Reading a union that was never written** is also an access with a wrong tag, since the tag is x. A continuous assignment that reads a member at time 0 therefore ends the run, unless the union has an initial value.
- **The unused bits** of a packed four-state union are x, so two unions with the same member can compare as x with `==`. Compare them with `===`.
