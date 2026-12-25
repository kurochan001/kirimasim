# Keys of associative arrays: values of any type, and the wildcard index

[日本語](associative-keys-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is the first part of group 2 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results: 44 tests.

## What was missing

An associative array took integers, strings, class handles and unpacked structures of integers and strings as its index. IEEE 1800-2023 7.8.5 allows any type, with a comparison that the user cannot choose, and 7.8.1 allows an index without a type, `[*]`.

```systemverilog
typedef struct { string name; int path[$]; } route_t;
typedef shortint point_t[1:0];
int  hops[route_t];      // a string and a queue
bit  seen[point_t];      // an array of a fixed size
int  waiting[event];     // a handle
int  sparse[*];          // any integral expression
initial begin
    hops['{"a", '{1, 2}}] = 5;
    foreach (hops[r]) $display("%s %0d hops, first %0d", r.name, hops[r], r.path[0]);
    sparse[8'hff] = 1;   // the same entry as sparse[255]
end
```

## Rules

| Question | Rule | Ground |
| --- | --- | --- |
| What is a key? | A list of single values: the members of a structure and the elements of an array of a fixed size in turn. A container, a string or a handle is one value | This project (SIR_SPEC 5.8) |
| When are two keys the same? | When all their values are: integers by value, strings by their bytes, containers element by element, handles when they name the same object or event | 7.8.5 |
| Which key comes first? | The first value that differs decides. Containers compare their elements from the first, and one that ends earlier comes before the longer one. Events, chandles and virtual interfaces have an order that is the same on every run of the same input, and null comes first | This project (UNSPECIFIED_BEHAVIOR J8). The standard asks for an order and leaves it open |
| When is a key invalid? | When any of its values has an X or Z bit, also inside a container | 7.8.6 |
| Does a later change of a container move its entry? | No. The key is a copy of the value that the container had | 7.8.5: the key is a value |
| What is a wildcard index? | The number that the expression gives, self-determined and unsigned: `w[4'd3]` and `w[32'd3]` are one entry, and `w[-1]` is `w[32'hffff_ffff]` | 7.8.1 |
| What does `%p` print? | The key as a value of its type. Keys with an event, a chandle or a class handle alone have no printed form, as before | 21.2.1.6 |

All wildcard arrays of a design have one index type: an unsigned number of two states, as wide as the widest index expression of the design and at least 64 bits. The front end finds it before it lowers the first of them. So such arrays can be assigned, compared and passed to each other, and the runtime needs nothing new.

## Where the meaning is

- `Lowerer::keyParts` says which values a key has, and `Lowerer::associativeKey` gives them for an index expression. Every use of an index goes through it: selects as sources and targets, `exists`, `delete`, patterns, arguments by reference, and containers of structures.
- `Lowerer::wildcardIndex` finds the type of a wildcard index.
- `Heap::locateKey` compares keys, for each search of the kernel and of the VM.
- `sir::patternKeyParts` gives the values of the key's layout, so that the verifier can check one against the other.

SIR has no new instruction. The key parts of a row may be of more types (SIR_SPEC 5.8).

## Not supported

- Real numbers in a key. The standard makes them illegal alone (7.8.5) and slang rejects them; inside a structure they are reported.
- Tagged and untagged unpacked unions, and containers of structures, in a key: they are reported.
- `foreach` over a wildcard array, its `first`, `last`, `next` and `prev`, and the methods that return indices are illegal (7.8.1), and slang rejects them. It still accepts `find`, `min`, `max`, `unique` and `map`, which the same clause does not allow; that is a bug of slang to be fixed on the fork.
- An assignment between two arrays whose keys have queues with different bounds: it is reported. The types are equivalent (6.22.2), but entries of one could be the same entry of the other.
- VPI reaches the entries of arrays whose key is one integer or one string, as before.

## Result, 2026-12-25

- `cli/associative_keys` checks 139 designs: ten places that hold the array, thirteen kinds of keys, elements that are numbers, strings, structures and queues, and every operation on them against a model in the script. Designs of their own look at `%p`, constants, events, bounds, unknown bits, packages, the time at which a key is evaluated, and what is reported. 1,300 more designs from ten seeds gave the same.
- Of the 44 tests of the group, 40 pass. Of the rest, two need forms of other groups (a random array in a task, `real` elements), one expects a value of `exists` that is one bit wide, which 7.9.3 makes an `int`, and one needs the fix in slang.
