# INTROSPECTION_SPEC: inspect an elaborated design

[日本語](INTROSPECTION_SPEC.ja.md) · The English text is the primary version.

Approved for P8 M1 on 2026-12-13. Positions were added for P14 M1 and
approved on 2026-12-24.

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

## 5. M1 boundary

M1 writes text or JSON to standard output. Saved design databases, input
fingerprints, C++ reads of saved files, VPI object handles and run-time
values belong to later milestones.
