# P8 M1 proposal — inspect an elaborated design

Approved on 2026-12-13.

## Recommendation

Use the existing pinned slang revision `1340a98f`. Add a static
`introspect` target with a slang-free model header and a builder with a
private dependency on slang. The driver uses the existing front-end setup
for input options, library discovery, top selection, and diagnostics. A
private front-end entry supplies the elaborated AST while it is alive. The
driver invokes the builder through that entry and emits text or JSON after
it returns. No SIR lowering or executable-subset check runs for inspection.

The model uses owned strings and ordered vectors. Its types are
`Design` (ordered instances), `Instance` (path, definition data, ports and
parameters), `SourceLocation`, `Port` (tagged data, multi, null or interface),
`Connection` (text and optional object path), `Range`, `TypeSpec` and
`Parameter` (typed constant or a bound type). Keep member addresses, pointers
to slang nodes and mutable caches out of the model. The P8 M2 proposal can
choose how static values reach VPI after the model is available.

## Mapping checked at the pin

- Start with `RootSymbol::topInstances`, then traverse each
  `InstanceBodySymbol` in member order. Follow active
  `GenerateBlockSymbol`, `GenerateBlockArraySymbol::entries` and
  `InstanceArraySymbol` children. Form paths using the enclosing instance
  and scope path. Resolve each declared array index against the array's
  lower bound. The elements are indexed from the lower bound. Packed
  bitstream translation is unsuitable for an ascending instance array.
- Use `getPortList()` to keep ordinary ports, concatenations, null ports
  and interface ports in their original positions. Use `PortSymbol` for
  direction, net status and internal expressions. Read
  `MultiPortSymbol::ports` for each part and `InterfacePortSymbol::getConnection`
  for the target and modport. Use `InstanceSymbol::getPortConnection` for
  data connections, unwrapping an output assignment to get its destination.
  The source range of a synthesized low select can be empty. Take the
  declaration expression from the port's syntax in that case. Slang
  expands the high connection of a concatenated port to connections for
  its parts. Recover the parent expression through a part's synthesized
  selection and keep the written selection when one was given.
- Traverse `FixedSizeUnpackedArrayType` and `PackedArrayType` outermost first
  and record their bounds independently. Use a fixed type's bitstream width
  for a fixed unpacked data port. For a packed type use its bit width.
  Preserve typedef names before canonicalizing the type. Inspect the
  bound `TypeParameterSymbol::targetType` for the bound type spelling.
- Use `InstanceBodySymbol::getParameters` for declared order and
  `ParameterSymbolBase::isLocalParam` for local parameters. Use
  `isOverridden` for assignments. Collect `DefParamSymbol::getTarget` in
  instance order and match it by its full path, so a shared declaration
  does not mislabel a parameter in another instance.

## Acceptance

The existing P8 plan gives the primary fixture and expected values. The new
local fixture covers non-ANSI expressions and concatenation, a null port,
an interface port, unpacked and packed ports, generate blocks, descending and
ascending arrays, separate connections through shared instance bodies, local
parameters, type assignments and defparam overrides. Both settings of
slang's instance cache gave identical results. The fixture covers an explicit
`[3:2]` slice, a `[3:1]` array of 2-bit elements with 6 total bits, and
the path orders `bank[4], bank[3], bank[2]` and
`ascending[-1], ascending[0], ascending[1]`.

A second fixture preserves separate paths for the child `branch.dot` and the
escaped sibling `\branch.dot `, and for the array element `bank[1]` and the
escaped sibling `\bank[1] `. The escaped generate and object names also keep
their terminators. The two instance-cache settings produced identical paths
and high connections.

An owned-model prototype serialized selections after destroying the
compilation. Tests covered depth zero, overlapping selections, a missing
path, a 129-bit decimal value, an integral value containing X and Z,
a signed value, real and string values, a bound type, an assignment to
the default value, and a defparam. The selected output matched with the
instance cache enabled and disabled. It preserved a non-ANSI slice and
concatenation, resolved their high connections, and distinguished a scalar
from a one-bit vector. The prototype reported a direct bind and an
instance below it, using a fixture containing a mailbox outside the
simulation subset. The prototype's `-O0` and `-O2` builds returned
byte-identical JSON for these checks.

The proposal uses the project's clause references for port declarations
(23.2.2), parameter declarations (6.20), effective overrides (23.10) and
array ranges (7.4). The probe is evidence of slang's elaboration only.
In a separate fixture, Icarus 13.0 (`v13_0`) reports the same direction
and bit width for an input, output and inout port through its VPI.
The implementation checks the example against the rules for port kinds
(23.2.2.3), connections (23.3.2.2), packed arrays (7.4.1), parameters
(6.20.2–4), overrides (23.10.1–2) and generated instances (27.4).

The implementation checks identical JSON for dev and release and for
repeated invocations. It also checks cache on and off with the same
model input and checks output selection by path, depth zero and all,
union of overlapping selections, unknown paths, escaped names,
disconnected ports, four-state integral constants and diagnostics
separated from JSON. A fixture containing legal declarations outside the
simulator's execution subset stays inspectable.

## Decisions left to later milestones

M1b adds saved files, fingerprints and staleness checks. M2 adds stable
static VPI handles. M3 adds the Python view. P9 uses the model to map
hierarchical names when run-time value access is available.

## Implementation

Commit `a359e380` implements M1. Run this from the repository root to see the `defparam` override of `WIDTH` to 4 in `tb.u_dp`. The `din` port is four bits wide and `LP` is 8.

```sh
build/dev/src/driver/kirimasim inspect tests/cli/inspect/plan.sv --instance=tb.u_dp --format=json
```

The tests use six designs including the plan's example. Each design and format gave identical bytes in four runs, two each on dev and release, for both text and JSON. The unit test compares both formats with slang instance caching on and off. It releases the compilation before rendering either model. A separate check on the SPI AVIP and UVM inputs pinned for P7 produced identical JSON on dev and release for 11 instances and 76 ports.
