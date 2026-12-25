# `interconnect` nets

[日本語](interconnect-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is the second part of group 3 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results (#274); the first was [nettypes](nettypes-proposal.md).

## What was missing

A netlist can connect blocks without saying what the wires between them carry:

```systemverilog
module top;
    interconnect bus;                     // 6.6.8: a net without a type
    interconnect [3:0] lanes;             // four of them
    analog_source  s (bus);               // here the port has a nettype …
    analog_sink    k (bus);
    digital_block  d[3:0] (lanes);        // … and here it is a wire
endmodule
```

The same `top` serves a model with `logic` ports and one with ports of a nettype. Every declaration of such a net was reported as unsupported.

## What the standard says

| Topic | Rule | Clause |
| --- | --- | --- |
| The net | It has no type. A declaration can have dimensions and one delay | 6.6.8, 6.7.1 |
| Where it can stand | In connections to net ports and to terminals of primitives, and in an `alias`. Nothing can read, assign or force it | 6.6.8 |
| What it becomes | A port that connects it to a net makes one net of the two, of the type of the other. Two such nets make one without a type | 23.3.3.7.1 |
| None has a type | An error, once the design is elaborated | 23.3.3.7.1 |
| Terminals | It is a scalar `wire` there | 23.3.3.7.2 |
| Arrays of instances | Its width is the number of the instances | 28.3.6 |

## Choices

| Question | Choice | Why |
| --- | --- | --- |
| Where does the net live? | Nowhere: its name stands for the storage of the nets with a type that it connects | Then the kernel, both tiers and SIR need nothing new |
| When is that decided? | Once, after the instances are declared and before any process is made | A port deep below can give the type |
| How are the nets joined? | As `alias` joins them: bit by bit for the built-in kinds, whole for nettypes | One place already gives the kind of joined nets (Table 23-1) |
| How wide is an element without a packed dimension? | As wide as what is connected to it | 6.6.8 gives it no width |
| It connects only gates | It gets storage of its own, a `wire` | 23.3.3.7.2 |
| An expression at an input port that is such a net | A continuous assignment to the nets that the port reaches | 23.3.3.2 |
| Which nets show the delay of the declaration? | All that it connects | They are one net (UNSPECIFIED O13) |
| Nets of different types or widths | Reported as unsupported | slang accepts them, and what 23.3.3.7.1 wants of them is not confirmed |

How a name finds its storage:

```text
interconnect bus ──┬── port p of s ── interconnect inside ── port of a cell: wire logic [3:0] ─┐
                   ├── port p of k: wire logic [3:0] ──────────────────────────────────────────┼─► one net
                   └── alias, terminals of gates ──────────────────────────────────────────────┘
```

The whole of it is in `src/front/lower_interconnect.cpp`: it collects the connections, settles the widths, joins what is connected, looks for the type, and then hands every connection to the code that joins typed nets.

## Outside of this part

These are reported as unsupported: a delay on such a net when it connects a part of another net, nets of a nettype, or nets with delays of their own; nets of different types. In waveforms, a net that stands for a whole net has its name and value there. One that is made of parts of others, or that is connected to nothing, does not appear. VPI has all of them, as `vpiInterconnectNet` and `vpiInterconnectArray` ([VPI_SPEC](../spec/VPI_SPEC.md#connections)).

## Tests

`tests/cli/run_interconnect_tests.py` writes each random design twice, with `interconnect` and with nets of the type, and compares the output in both tiers: eight types, scalars, vectors and arrays, ports in both directions, levels of hierarchy, generate blocks, aliases and delays. Fixed designs cover gates and arrays of them, selects, members of structures, expressions at input ports, and what is reported. `tests/cli/run_vpi_interconnect_tests.py` compares what VPI gives of random designs with a model of the connections.
