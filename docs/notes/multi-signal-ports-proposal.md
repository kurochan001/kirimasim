# Ports made of several signals — proposal

[日本語](multi-signal-ports-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `40d591cf8`. Status: **approved on 2026-12-24** as recommended, with the rest of the [order of work](feature-gaps.md#order-of-work). Implemented; see the [result](#result).

## Summary

- **What is missing.** `module m(.p({a, b[5:2]}))` makes one port of several signals (23.2.2.1). kirimasim runs it only when every signal is `inout`. 68 tests of kirimasim-tests need the other directions.
- **What is wrong.** For `inout`, a narrow connection and an array of instances join the wrong bits, without a message ([#352](https://github.com/kurochan001/kirimasim/issues/352)).
- **Proposed.** Such a port connects as one port. slang's fork divides the connection correctly, and `front` then connects each signal as any other port.

```systemverilog
module alu(.in({a, b}), .out({carry, sum}));
  input  [3:0] a, b;
  output       carry;
  output [3:0] sum;
  assign {carry, sum} = a + b;
endmodule
```

## Rules

A connection of an input or output port is one continuous assignment (23.3.3), and the expression has the type and size it has in an assignment (23.3.3.8). So the whole port decides, and the signals then take their bits.

| Case, for a port `{a[3:0], b}` of 5 bits | Rule |
| --- | --- |
| Input, narrower connection, `x[2:0]` | `x` is extended to 5 bits by its own sign first. `b` takes `x[0]`; the extension goes to `a` |
| Input, wider connection | The high bits are dropped |
| Input, `p + q` of 4 bits each | The sum has 5 bits, so its carry reaches `a[3]` |
| Output, wider connection | Zeros fill the rest, because a concatenation is unsigned (11.8.1), even when `a` is signed |
| Output, narrower connection | The high bits of the port go nowhere |
| `inout` | Bits are joined from the right. Bits without a partner stay unconnected |
| Array of instances | Each instance takes its own 5 bits (23.3.3.5), or all take the same 5 bits |
| Signals of different directions in one port | Each signal connects its bits in its own direction |

A function call whose result goes to several signals is evaluated once for each of them. That shows only when the call changes something, such as a counter or `$random`. **Such a call stays an error,** "a call that changes something in the connection of a port made of several signals". A call whose bits all go to one signal runs.

## Where it is decided

- **slang** divides the connection (`PortConnection`). It selected bits past the end of a narrow connection, ignored the instance's place in an array, and took an expression's width from the expression alone. One held patch fixes the three, and `inout` ports with them. It changes no interface.
- **`front`** connects each part in `Lowerer::lowerPorts`, the function for all ports. The other places that read a module's ports (module paths, VPI, `--public`) take the list of signals from one function, `connectedPorts`.

**Amendment of SIR_SPEC.md 3.5,** a new item: "Ports made of several signals: a port that concatenates signals of the module (23.2.2.1) connects as one port of their total width. The value of an input connection is converted to that width, and that of an output is unsigned (11.8.1). Each signal then has a connection of its own to its bits, by the rules of this section. A call with side effects in a connection that is divided is reported as unsupported."

## Tests

`tools/gen_multi_port_matrix.py`: direction (input, output, `inout`, mixed) × width (one word, several words) × place (top module, `generate`, arrays `[1:0]`, `[0:1]`, `[1:0][0:1]`), with narrow, equal and wide connections of nets, variables, sums and signed values in each. Four more tests take unconnected ports, module paths, two levels of such ports and function calls.

One existing test expects "unsupported" for a port of mixed directions. It changes in a commit of its own.

## Not included

- **VPI:** `vpiPort` does not list these ports yet. That belongs to the VPI step.
- **`lib-create`:** a top module with such a port is still rejected with a message.
- **`ref` ports** made of expressions stay unsupported.

## Result

All 44 tests pass on the VM and with `--tier=native`. Of the 68 tests of kirimasim-tests, 66 pass in both; the other two need `$dumpports` and a `ref` port. The examples of #352 give the expected values.
