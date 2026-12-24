# INTROSPECTION_SPEC: inspect an elaborated design

[日本語](INTROSPECTION_SPEC.ja.md) · The English text is the primary version.

Approved for P8 M1 on 2026-12-13. Positions were added for P14 M1 and
approved on 2026-12-24, and so was section 5.

## 1. Model

The inspection model represents the elaborated module, interface and program
instances and their ports and parameters. A source location consists of a
file and a line. Preserve the definition's kind, location, source library,
timescale and bind provenance when available.

Build the model from slang's elaborated instance tree before SIR lowering.
The model owns its strings and arrays and does not store AST pointers. Text,
JSON, and later consumers use that model. The operation does not start
simulation.

A hierarchical path identifies an instance. Walk each instance through its
own declaration, including intervening generate scopes and every declared
dimension of an instance array. Skip inactive generate branches. Preserve
declaration order in the result, including left-to-right order in declared
array ranges. Instances with identical parameters still have separate paths
and port connections. An instance selected by more than one query appears
once.

Use the SIR spelling of hierarchical names, including the backslash and
terminating space of an escaped name. A dot or bracket inside that name is
part of the identifier. Selection and depth use the instance tree's
parent-child relationships.

A position consists of a file, a line and a column. The column counts bytes
and starts at one. Text expanded from a macro has the position of the
outermost invocation, by the rule of [SIR](SIR_SPEC.md#1-design-principles).
Every instance below a top has the position of its name in the
instantiation. The elements of an instance array share one. A bound
instance has the position in its bind directive. A top instance has none.

## 2. Ports and types

Port indices in the model start at zero and follow declaration order. Keep a
null port in its original place. Give a null port no direction, width,
type, connection or position. An interface port records the interface instance, modport
when present and declared interface ranges. It has no scalar direction or
bit width.

A data port records its direction, name when present, type, dimensions and
the known size in bits. Integral types retain their signedness and state
domain. A fixed unpacked array records its total bit width when its fixed
shape and element type have a bitstream width. Keep packed and unpacked
dimensions separately with evaluated, signed left and right bounds.
Distinguish a scalar from a packed vector of size one. Keep the typedef name
when it appears in the declared type, including at an inner dimension.

The low connection is a net, variable or internal port expression. A
concatenated port retains the ordered parts and each part's direction
and low connection. The high connection carries expression text and an
object path for a simple bound name. A missing connection has no high
connection. For an output, take the destination from the elaborated
assignment. Preserve source expression spelling where a valid source range
exists. For an implicit simple connection, use the bound name.

A port has the position of its name in the declaration that gives its
direction or its interface. With an ANSI header that is in the header, and
otherwise in the body (IEEE 1800-2023, 23.2.2.1 and 23.2.2.2). A port written
as `.name(expression)` has the position of that name in the header. A port
without a name has the position where its expression starts there. Each part
of a concatenated port has the position of its own declaration.

## 3. Parameters

Keep value and type parameters in declaration order, including body
parameters and local parameters. Record the bound type for a type
parameter. Record whether the effective value or type came from a parameter
assignment, a defparam or the declaration. Resolve defparam directives to
their actual instance and parameter, including a defparam whose target is
not flagged as overridden by slang. A parameter assignment to the default
value still counts as an assignment.

An integral parameter value carries its width-preserving binary text and,
when it is known, its decimal text. Preserve both X and Z in binary text.
Real values carry the shortest round-trip decimal text. String values carry
their exact text.

## 4. JSON

The top object contains `schema: "kirimasim.introspect/1"`, `tool`, and
`instances`. `tool` records the name, version and slang revision of the
build. Each instance contains its path, kind, definition, ports and
parameters. The model writes optional information only when it exists.

| Object | Fields |
| --- | --- |
| Instance | `path`, optional `parentPath`, `kind`, `definition`, `ports`, `parameters`, available definition metadata and `instanceLocation` below a top |
| Port | `index`, `name` when present, `kind`, `direction`, `size`, `vector`, `type`, `lowConnKind`, `lowConn`, `highConn`, ordered `parts` where applicable and `location` except on a null port |
| Position | `file`, `line` and `column`, in `instanceLocation` and in the `location` of a port |
| High connection | `text` and `object` when a simple name denotes a bound object |
| Interface port | `interface` with the bound instance path and optional modport, plus the declared dimensions |
| Type | `text`, optional `size`, optional `signed` and `fourState`, `packed` and `unpacked` ranges and any typedef name |
| Range | `left` and `right` as signed integers |
| Parameter | `name`, `kind` (`value` or `type`), `local`, `override` (`assignment`, `defparam` or `none`), and `type` or `constType` and `value`, with `valueHex` for non-UTF-8 strings |

The `location` of an instance belongs to its definition and holds a file and
a line. `instanceLocation` is where the instance itself is written. Text
output shows no positions of ports or instances.

For a simple low connection, `lowConn` is the object path. For an explicit
low expression, it is expression text and `lowConnKind` is `expression`.
Keep an empty name on an unnamed port out of the output. For integral
constants, `value` is an object with optional `dec` and required `bin`.
The real and string forms use string values. Stable output contains no
AST addresses or elapsed times. A reader ignores fields it does not
recognize. An incompatible change increments the schema version.

For every non-top instance, emit `parentPath` from the model's parent
link. It names the nearest enclosing instance, skipping generate scopes.
Keep it when the parent is outside the selection. Omit it on top instances.
Do not split a path at dots or brackets to find a parent.

String parameters must round-trip as bytes (IEEE 1800-2023, 6.16). For
valid UTF-8, encode the decoded `value` as UTF-8 to recover the bytes.
Otherwise keep the existing display `value` and also emit `valueHex` with
two lowercase hex digits per byte of the entire original string in order.
Readers use `valueHex` when present for reconstruction and comparison.
For example, the single byte `ff` and the two bytes `c3bf` both display as
`ÿ`. Only the former carries `valueHex`. Older output cannot recover this
distinction.

Validate every selected path before writing anything. Streaming preserves
declaration order and the single JSON document.

## 5. Schematic graphs

`--schematic` adds to each selected instance a graph of its module: what is
written there, and which value depends on which. The hierarchy, the ports
and all positions come from the model of section 1, the logic from SIR
after lowering. The graph says nothing about time, strength or the order of
execution.

With the option, the top object also has `graphs`, an array, and every
instance has `graph`, an index into it. Equal graphs appear once. They are
numbered from zero in the order in which the selected instances first use
them. Names are relative to the instance, so instances of one definition
usually share a graph. They do not when parameters or outside connections
make a difference inside.

| Object | Fields |
| --- | --- |
| Graph | `definition`, `nodes`, `edges` and `omitted` |
| Node | `kind`, `name`, `location` where the source has one, `direction` of a port, `definition` of an instance, `value` of a constant and `incomplete` when true |
| Edge | `from` and `to` as indices into `nodes`, `fromPin`, `toPin`, `signal`, `select` and `width`. The pins, the selection and the width appear only when they apply |
| Omitted | Counts of the processes and switches without a node, by reason |

### 5.1 Nodes

First come the ports, then the child instances, each in declaration order,
then the logic in the order of SIR, then the nets, and at the end the signals
that only appear as sources, both again in declaration order.

| `kind` | Stands for | `location` |
| --- | --- | --- |
| `port` | A data port of the module | The port |
| `interface` | An interface port. Its pins are the members that the module uses | The port |
| `instance` | A child instance. The name includes generate scopes and array indices | `instanceLocation` of the child |
| `assign` | A continuous assignment, a gate, a MOS switch, a user-defined primitive or an expression in a port connection | The assignment, gate or expression |
| `comb` | `always_comb`, `always @*` or an `always` with a list of signals and no edge that writes the target for all known values of its conditions | The first write of the target |
| `latch` | `always_latch`, or a process like those of `comb` that leaves the target unchanged for some known value | The first write of the target |
| `register` | `always_ff`, or an `always` that starts with an event list with an edge and has no other wait | The first write of the target |
| `process` | Any other `always` | The first write of the target |
| `net` | The bits of a net where several assignments and instances of this module meet | The declaration |
| `signal` | A value that nothing in this graph drives, such as a variable of a package or one that only an `initial` sets | The declaration |

A process has one node for each place that it writes, named by the variable
and the selection (IEEE 1800-2023, 9.2.2 and 10.3). An assignment to `q[7:4]`
and one to `q[3:0]` are two nodes. Places that overlap share a node for all
that lies between their ends. `value` is present when the target gets only
one integral constant or a part of it, in the form `4'ha`, or in binary with
X or Z.

A `case` or a chain of `if` that names every known value of what it tests
writes on all of them, even without a default (12.4 and 12.5). A loop is taken
to run at least once, and to write all of a variable that it writes at an
index that is not constant.

Code that a constant switches off has no node and no edge. A variable that a
block or a static function or task declares has a node only when something
can read what an earlier run or call left in it. Otherwise its value is
followed to its sources.

A `net` stands between its drivers and all that reads these bits. An `inout`
port of an instance counts as a driver. A port of the module itself does not
make a `net`, but goes through it.

A connection that only passes signals to a port, alone or in a concatenation,
is an edge and has no node. A constant in it is an `assign` of its own.
Storage that lowering adds, such as the state of a primitive, never appears.
What reads it depends on what its writer reads. Strengths, net delays, module
paths and SDF annotation do not change the graph, with one exception. Ports
of an instance that are connected to one net appear inside it as one signal
with one of their names, unless a delay keeps them apart.

`omitted` counts processes by these reasons: `initial`, `final`,
`declaration` (an initializer), `override` (`assign` or `force` in a
procedure), `postponed` (`$strobe` and `$monitor`), `forked` and `no_output`
(a process that writes no variable, such as one that only displays). It also
counts under `switch` the bidirectional switches of the module, `tran`,
`rtranif1` and the others of 28.8. They have no direction, so no edge shows
what they connect.

### 5.2 Edges

An edge leads from the node that drives a signal to a node whose value
depends on it. That includes conditions, indices and selectors. A variable
that a process sets and then reads is followed to its sources. A register
or latch that keeps its value has no edge to itself for that. A node that
reads its own previous value, such as a counter, has one.

`signal` is the name as this module sees it, and `select` the bits or
elements in the numbers of the declaration, such as `[15:12]` or `[3][1]`
(IEEE 1800-2023, 7.4 and 11.5). An index that is not constant selects
everything that it can reach. `width` counts the bits. The connection of an
interface has no width.

`fromPin` and `toPin` name the port of an instance or the member of an
interface. What the event list of an `always` waits for ends at the pin
`event`, with what its `iff` conditions read. In a list without an edge, that
is only what the process does not read itself.

Functions and tasks belong to the process that calls them. In a process with
a loop that is not unrolled, a wait or an operation that is not followed,
every written place depends on everything that the process reads. These
edges can be too many, never too few, and the nodes have the position of the
process. A process that uses class objects has
`incomplete` on its nodes, because fields and virtual methods are not
followed and edges can be missing.

The same inputs, options and version give the same bytes.

## 6. M1 boundary

M1 writes text or JSON to standard output. Saved design databases, input
fingerprints, C++ reads of saved files, VPI object handles and run-time
values belong to later milestones.
