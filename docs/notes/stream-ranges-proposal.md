# Step 5 of the plan for Unsupported results: the order, and ranges in streams

[日本語](stream-ranges-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is the first part of step 5 of the [plan](unsupported-reduction-plan.md#steps): the order of the groups that are left, and the first of them.

## The order

The 548 tests that were Unsupported with 0.7.3 were run again on 2026-12-25 with the chain of changes up to the delays that VPI gives; 541 were still Unsupported. They are grouped by the first form that stops them. The order goes by the number of tests and by how much code the forms of a group share. VPI goes on beside it ([M8](vpi-values-proposal.md)).

| Order | Group | Clauses | Tests |
| ---: | --- | --- | ---: |
| 1 | Ranges of arrays in streaming concatenations (`with [...]`), this note | 11.4.14.4 | 73 |
| 2 | Values that variables cannot hold yet: keys of associative arrays that are events or containers (32), `std::weak_reference` (20), unpacked unions without tags (16), mailboxes without a type (15), `type(...)` as an operand (12), wildcard indices (12) | 7.3, 7.8, 8.30, 15.4, 6.23 | 107 |
| 3 | Constraints: `sum`, `product` and other methods, calls, `disable soft`, types of random variables | 18.4, 18.5, 18.8 | 64 |
| 4 | Covergroups: values that are not integral, inheritance, `with` and options | 19 | 42 |
| 5 | Nets of a `nettype` and of unpacked types (25), `interconnect` (19) | 6.6.7, 6.6.8 | 44 |
| 6 | `$dumpports` and the extended VCD (25), `$coverage_control` and the functions around it (27) | 21.7.3, 21.7.4, 40.3 | 52 |
| 7 | The forms of DPI-C that are left (18), prototypes in interfaces (9), `ref` ports (8), the methods of `process` (8) | 35, 25.7, 23.3.3, 9.7 | 43 |
| 8 | Forms with eight tests or fewer: the PLA tasks, `->>` with an event control, `$q_initialize`, annotation of `LABEL` in SDF and others | — | 97 |

19 tests of library maps and configurations need a setting of the runner first. The table is counted by the first form, so a test may stop again at a later one.

## Ranges in streams

`{>>{a with [2 +: n]}}` names some elements of a one-dimensional array. As an operand the elements are streamed; as a target they are written, and an array of a variable size grows to hold them. A packet whose length is one of its own fields is read in one statement:

```systemverilog
byte payload[];
bit [7:0] kind, length;
logic [15:0] check;
initial begin
    {>>{kind, length, payload with [0 +: length], check}} = 48'h01_02_aabb_1234;
    $display("%0d elements, check %h", payload.size(), check);  // 2 elements, check 1234
end
```

### Where the meaning is

`Lowerer::StreamRange` says which elements a range names: the index of the first one, how many there are, and the direction. Packing and unpacking ask it. `Lowerer::RangeTarget` writes them: it makes the array larger and gives the place of each element. No instruction was added to SIR.

### Rules

What the standard says is in 11.4.14.4, and [VALUE_SEMANTICS 8](../spec/VALUE_SEMANTICS.md#8-not-confirmed-to-be-written-later) has the whole rule. It leaves four things open, which are rules of this project:

| Question | Rule | Why |
| --- | --- | --- |
| A bound with X or Z, a negative index of an array of a variable size, a range that runs against a fixed-size array, a negative width | The run ends with a design error | The clause says that a range shall evaluate to indices of the array. A guess would hide the mistake |
| A reversed range of a queue or dynamic array, or a width of zero | No elements | As a queue slice (7.10.1). A packet with an empty payload is ordinary |
| Which bits `<<` reorders in a target when a range is known only at run time | All the bits of the source | The ranges are evaluated while the stream is taken apart, so the number of bits used is not known when they are reordered. When every range is constant, only the bits used are reordered, as without ranges |
| Fewer bits than a range needs | A design error, before the elements of that range are written | As for targets of a fixed size |

### Not supported

- A stream inside a target with ranges that are known only at run time, and nonblocking assignments to such targets. Both are reported, as for dynamically sized targets without ranges.
- A range of a slice that leaves the slice, such as `a[0:3] with [i:j]` with run-time bounds.
- The range is not an object of VPI: the operation has the array as its operand, and the standard has no relation for the range (37.59).

## Result, 2026-12-25

- `cli/stream_ranges` checks 155 designs, most of them made from two seeds: eleven places, seven kinds of arrays, elements of two and four states and structures, every form of range with constants, variables, `$` and fields of the same stream, in and outside the arrays, among other operands and streams; fourteen designs that end with an error, and one that shows when a range is evaluated. 4,215 designs of 60 seeds gave the same on the VM and in native execution.
- Of the 77 tests of streams among the 548, 73 pass. The other four stopped at other forms: untagged unions (done on 2026-12-25), class handles in streams, and arrays of a variable size inside structures as targets.
