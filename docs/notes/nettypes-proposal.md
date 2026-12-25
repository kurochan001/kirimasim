# Nets of user-defined nettypes and of structures

[日本語](nettypes-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is group 3 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results (#274), without `interconnect`, which gets a part of its own.

## What was missing

Two kinds of nets were reported as unsupported wherever they were declared:

```systemverilog
typedef struct { real volts; bit driven; } level_t;

function automatic level_t mean(input level_t d[]);
    mean = '{0.0, 0};
    foreach (d[i]) if (d[i].driven) begin mean.volts += d[i].volts; mean.driven = 1; end
endfunction

nettype level_t wire_level with mean;    // 6.6.7: a nettype with a resolution function

wire_level bus;                          // a net of it
wire struct { logic [7:0] a; logic b; } pair;   // 6.7.1: a net of an unpacked structure
```

The first is how mixed-signal models write analogue values; the second carries several signals of a built-in kind of net under one name.

## What the standard says

| Topic | Rule | Clause |
| --- | --- | --- |
| Data type of a nettype | A 2- or 4-state integral type, `real`, `shortreal`, or an unpacked array, structure or union of a fixed size made of these | 6.6.7 |
| The net | It is atomic: it is driven, resolved and forced whole | 6.6.7, 10.3.1, 10.6.2 |
| Resolution function | Takes one dynamic array of the data type, with the value of each driver. It is called when a driver changes, in the Active region (Reactive for a program), and at least once at time 0, also for a net without drivers | 6.6.7 |
| Without a function | More than one driver is an error | 6.6.7 |
| Initial value | The default of the data type, with the initial values that its members declare. It is there before any `initial` or `always` runs | 6.7.3 |
| Delay | One delay, for every change | 10.3.3 |
| Ports | Nets of matching nettypes on both sides are one simulated net. With a nettype on one side alone, the port is a continuous assignment | 23.3.3 |
| Aliases of a nettype | `nettype a b;` is the same nettype by another name | 6.6.7 |
| Switches | `tran`, `tranif0` and `tranif1` can join nets of one nettype. There are no strengths, and a control of x or z turns the switch off | 28.8 |
| Net of a structure | Every member has a data type that a net can have (4 states). Each member is a net of the kind declared | 6.7.1 |

## Choices for nettypes

| Question | Choice | Why |
| --- | --- | --- |
| Where does the net live? | In slots of a kind of their own (`nettype`), of its data type, a slot for each member as for a variable | Reads, events, `%p`, ports and waveforms then need nothing new |
| How is it resolved? | Each driver writes storage of its own. One process reads them all, calls the function and writes the net | As the nets of built-in kinds, and in the region that 6.6.7 names |
| When does the net need that? | When its nettype has a function, when it is joined to another net, or when it has no driver | A sole driver of a nettype without a function writes the net directly |
| In which order does the function see the drivers? | In the order of the elaborated design | The standard does not say (UNSPECIFIED N11). A function should not depend on it |
| What does the function's own reading do? | Nothing: only a change of a driver calls it again | 6.6.7 |
| What is a net that a switch cuts off from every driver? | What the function gives for no drivers | It is a net without drivers then |
| Several delays along the way? | The delay of the outermost net counts | 23.3.3.7, as for built-in kinds |

How a net is resolved:

```text
assign bus = v1;      ──►  bus.$driver0 ─┐
output of an instance ──►  bus.$driver1 ─┼─►  bus.$resolve: mean('{…})  ──►  bus  ──►  readers
tranif1 to other nets ──►  (their drivers, while the switch is on) ─┘
```

A delay needs one new instruction. `drive.delay` replaces an event of the same bits (28.16) and knows vectors only. `drive.whole.delay` takes all members of a net at once: when it runs, an event of the net that is still due goes, and one with all the new values takes its place, unless the net has them already.

## Choices for nets of structures

- Each member has a slot of the kind of net declared, as a variable of the structure has. So a member resolves, is forced, is read with `%v` and takes a gate's output as any net does.
- A port between whole nets of one structure type merges member by member. Any other connection between nets, such as an element of an array of structures, a member, or a slice, is joined bit by bit where the drivers meet, as parts of vectors are. One function now finds the bits that an expression names, for aliases, clocking blocks and ports, for values of every type (`Lowerer::staticNetBits`).
- A three-state gate can drive an element of an array of nets that has other drivers. Its L and H (28.6) go through the array as they do through a single net.

## VPI

An application sees such nets as [VPI_SPEC.md](../spec/VPI_SPEC.md) says under "Nets of structures and of user-defined nettypes". A net of a nettype is written whole, by a deposit or a force, when it has one value; the members of a structure net are written as nets.

## Outside of this part

These are still reported as unsupported: `interconnect` (done later the same day, [record](interconnect-proposal.md)); a delay in the declaration of a net of a structure (done later the same day, UNSPECIFIED O13); a `force` on one net that a switch or a part of an array joins to another, or on an array of nets of a nettype; an `alias` of parts of a net of a nettype.

## What the tests found in slang

Four bugs of slang showed, with a patch each on the fork:

- The delay in `nt #3 a;` was parsed and then not given to the net (6.6.7).
- `nt #2 a[3:0];` was taken for an instance of a primitive (A.2.1.3, A.2.4).
- `assign (weak1, pull0) pair.b = v;` was refused as an assignment to a variable (10.3.4).
- `find` and its like on an associative array with a wildcard index were accepted, though 7.8.1 forbids them.

## Tests

- `tests/cli/run_nettype_tests.py`: random nets of eleven data types with and without functions, their drivers in every form, joined by ports, aliases and switches, delayed and forced, in both tiers. The expected values are worked out in Python.
- `tests/cli/run_structure_net_tests.py`: the same for nets of structures of nine built-in kinds, with 0, 1, x and z.
- The VPI matrices of structures (`tools/gen_vpi_aggregate_matrix.py`) and of writes (`tools/gen_vpi_write_matrix.py`) have rows for these nets.
- Unit tests of `drive.whole.delay` in the kernel, and rows in the matrix of the verifier.
