# Unpacked unions that are not tagged

[日本語](untagged-unions-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is the last part of group 2 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results.

## What was missing

A packed union is a vector, and a tagged one a structure with a tag ([proposal](tagged-unions-proposal.md)). A union with neither word was reported as unsupported wherever it was declared:

```systemverilog
typedef union {
    int                               i;
    struct { byte a; shortint b; }    s;
    logic [7:0]                       v[0:2];
    shortreal                         r;
} word_t;

word_t u;
initial begin
    u.r = 1.0;
    $display("%h", u.i);        // 3f800000
end
```

## What the standard says

IEEE 1800-2023 7.3 gives such a union one storage that each member reads and writes, and sets few rules on what a member reads after another was written:

- Structures that begin with the same members can read these through each other.
- The value at the start is the default of the first member.
- Strings, chandles, handles, events and dynamic arrays can be members of tagged unions only, so all members have a fixed number of bits.

It leaves the rest open: the order of the bits, and what the bits outside a shorter member hold. A design that puts a number in and takes its parts out depends on these choices, so kirimasim sets them.

## Choices

| Question | Choice | Why |
| --- | --- | --- |
| What holds a union? | One vector, as wide as the widest member. It has four states if a member has, else two | Every place that can hold a vector can then hold a union: variables, arrays, queues, properties, arguments, messages, delayed assignments |
| Where is a member? | At bit 0 | As in a packed union of members of one size (7.3.1), and the same for every member, however wide |
| Where are the parts of a member? | A structure's members follow one another from the lowest bit, in the order of the declaration, without gaps. An array's elements do so from its left bound | Structures that begin alike have these members at the same bits, as 7.3 asks |
| What are the bits of a `real` and a `shortreal`? | Those of IEEE 754, 64 and 32 | Those that `$realtobits` and `$shortrealtobits` give |
| What does a two-state member read from x and z? | 0 | 6.11.2, as in a packed structure |
| What does writing a member do to the bits above it? | Nothing | The storage is one; the member names a part |
| What is there at the start? | The default of the first member, with the initial values it declares. The bits above it have the default of the vector: x, or 0 in two states | 7.3, 7.2.2 |

Two other layouts were looked at. Storage for each member apart, as tagged unions have, needs every write to be converted for all the others, or a note of the last one written. The layout of C, with its padding, differs between hosts, and is of no use since a union cannot cross DPI-C (35.5.6).

The bits of `word_t`:

| Bits | `i` | `s` | `v` | `r` |
| --- | --- | --- | --- | --- |
| 31 to 24 | `i[31:24]` | | | sign, exponent |
| 23 to 16 | `i[23:16]` | `s.b[15:8]` | `v[2]` | exponent, fraction |
| 15 to 8 | `i[15:8]` | `s.b[7:0]` | `v[1]` | fraction |
| 7 to 0 | `i[7:0]` | `s.a` | `v[0]` | fraction |

## Where a union has one value and where it does not

| Construct | What it takes | Ground |
| --- | --- | --- |
| Assignment, argument, result, message, element of a container | The whole storage | 7.3 |
| `%p`; `%u`, `%z` and `$fread` | The first member | 21.2.1.6, 21.2.1.1, 21.3.4.4 |
| Streaming | The first member | 11.4.14.1 |
| A waveform | One vector `[width-1:0]` of the storage | Rule of kirimasim: Table 21-11 has no unions |
| VPI | `vpiUnionVar`, without a value of its own. Its members have one | 37.17, 37.26 |
| `==` and its like; a key of an associative array | Reported as unsupported | The standard does not say which member they compare |

slang refuses such unions where an integral value is asked for, in DPI-C and for `rand`.

## Where the meaning is

`src/front/lower_union.cpp` has all of it. `overlaidBits` gives the width of a type and `overlaidStart` the place of a member; every read and write of a part goes through `overlaidPart`. A union reaches SIR as a vector, and a member as a select of one, so neither the VM nor the generated code knows of unions. Only `%p` needs a name for the members and has the new layout `overlay` ([SIR_SPEC](../spec/SIR_SPEC.md) 4.5, 5.9).

## Limits

- A `ref` argument cannot name a member of a union or a part of one, as a reference names a variable or an element and not bits of one. The union itself can be the actual.
- `u.v[i][j +: 4] = x`, with `i` and `j` known only at run time, is reported as unsupported, as it is for packed arrays.
- Comparisons and keys, as in the table above.
- A value-change callback takes an element of an array in a union, not the whole array.

## Checks

- `cli/untagged_unions` checks 24 fixed designs and random ones, on the VM and in native execution. Each random design makes a union of up to three levels and a model of its bits, and writes and reads it in one of 17 places: variables, arrays, containers, properties, arguments, ports and others. 340 random designs gave what the model gives.
- `cli/composition` has six selections of a union in 32 places with every statement.
- Of 521 external tests that name a union, 498 pass. 20 stop at other things that are not supported, half of them at nets of unpacked types. The three failures are about force, enumerations and typespecs in VPI.
- An `always_comb` that reads a member is sensitive to the bits of that member only.
