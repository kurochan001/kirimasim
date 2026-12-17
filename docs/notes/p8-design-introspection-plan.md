# P8 plan: design introspection through a Python library

[日本語](p8-design-introspection-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `c502ebf9`. The plan and items 1–4 for M1 were approved on 2026-12-13. Specifications for M1b and later milestones need separate approval. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this plan needs" and are made only after a person approves them.

## Purpose

P8 lets a user ask questions about an elaborated design without running a simulation. For any instance, the user can read:

- each port's name, direction, kind (net or variable), width, and declared ranges: every packed and unpacked dimension, with the evaluated left and right bounds in the order written, so that `[31:16]`, `[15:0]` and `[0:15]` stay distinct;
- what each port connects to inside the instance (the low connection) and, where there is one, the expression connected outside (the high connection);
- each parameter's effective value after overrides (ordered and named parameter assignments, and `defparam`), including `localparam`, `string`, `real` and type parameters, and how it was overridden.

The result can be saved to a file and read again later, so that scripts which ask many questions do not elaborate the design each time.

Users write scripts for this in Python. kirimasim does not embed Tcl or any other interpreter.

## Decisions

1. Python is the scripting interface. Verification scripts are commonly written in Python, the repository's tools are already Python, and Python tests run with the standard library's `unittest` as the existing Python tests do. Embedding an interpreter would link it into the `kirimasim` binary and add a dependency; a Python library calls kirimasim instead, so the binary stays as it is.
2. Meaning is decided in one place. A C++ introspection core builds one model of the elaborated design. Every output (the `inspect` command's text and JSON, the VPI static objects of M2, and the Python library) is a view of that model and holds no rules of its own. This follows "Decide meaning in one place, and do not fix by the shape of the symptom" in `CLAUDE.md`.
3. The source is slang's elaboration result, not SIR. SIR folds the ports that join two nets into one net (SIR_SPEC 3.5), so the low and high connections and the declared ranges cannot be recovered from SIR. Parameter values are decided by slang in any case. SIR is used only later, when a handle must be mapped to run-time storage for value access ([P9](p9-simulation-control-plan.md)).
4. The vocabulary follows the object model of IEEE 1800-2023 clause 37 (ports, low and high connections, ranges, typespecs, parameters, and properties such as size, direction, vector, local parameter and constant type). Using the standard's names lets M2 serve the same model through VPI, and it ties kirimasim to the standard rather than to any tool's interface. kirimasim does not copy the scripting interface of any commercial tool.
5. The first Python library is pure Python over the JSON of `kirimasim inspect`, using only the standard library (`subprocess`, `json`, `dataclasses`). No native extension module is planned: access during simulation goes through the control protocol of [P9](p9-simulation-control-plan.md).
6. What is saved is the introspection model, not slang's AST. slang's `--ast-json` only writes; the pinned slang (`8970e0b1`) has no way to read an AST back into a `Compilation`, and kirimasim uses slang unmodified. The model is also what every query needs, so saving it is enough.

## Layers

![One introspection model, built from slang's elaboration; inspect, the saved database, the Python library and the VPI static objects are views of it.](../diagrams/p8-design-model.svg)

The model's types do not mention slang. A builder fills them from slang's symbols. This keeps the model usable by the kernel's VPI host in M2, as `kernel` must not depend on slang (`CLAUDE.md`, "Rules of library dependencies"). How M2 hands the model to the kernel (for example, a kernel-side table that the driver fills) is decided in the M2 proposal.

## Scope

### Objects

| Object | Notes |
| --- | --- |
| Instance of a module, interface or program | Including instances in generate blocks and instance arrays |
| Generate scope | As a step in the hierarchy |
| Port | ANSI and non-ANSI ports, explicit port expressions such as `.a(x[3:0])`, concatenated ports such as `.b({p, q})`, null ports, interface ports |
| Low-connection object | The net or variable inside the instance, or the port expression |
| High connection | The connected expression as text, and the object when it is a simple name |
| Range | One per dimension, outermost first |
| Typespec | Bit, logic, the predefined integer types, packed arrays, typedef names, packed structs and unions, enums (name and width in M1; members and literals in M5), `real`, `string` |
| Parameter | Value parameters, including `localparam` and parameters declared in the body |
| Type parameter | The bound type, with its typespec |

### Properties and relations

- Common: name, full hierarchical name, definition name (for instances), source file and line.
- Instance: where its definition came from: the definition's kind, source file and line, source library, and time scale (`DefinitionSymbol::definitionKind`, `sourceLibrary`, `timeScale`), and whether the instance was made by a `bind` directive, directly or through a parent (`InstanceFlags::FromBind`, `ParentFromBind`). With `-y`, `--libdir` and configs this shows which file a module really came from, and it lists the checkers that `bind` added.
- Port: direction (`input`, `output`, `inout`, `ref`), size in bits, scalar or vector, port index, whether the port is explicitly named, net or variable kind of the low connection.
- Range: the evaluated left and right bounds in the order written (signed integers), from which the user reads the direction.
- Parameter: local or not, how it was overridden (by a parameter value assignment, by `defparam`, or not), constant type (integral, real, string), value as decimal text and binary text for integral values (binary keeps X and Z), shortest round-trip decimal text for `real`, the text for `string`.
- Type parameter: the bound type as text, its size when it has one, and its typespec.

### Out of scope

- Tcl, and command names compatible with any commercial tool.
- Drivers, loads and primitives, and netlist queries beyond the port chains of M7. [P14](p14-integrated-debug-plan.md) (proposed 2026-12-01) adds drivers, loads and schematic graphs to the saved database through its own proposals.
- Values that change during simulation, callbacks and waveforms (these are [P9](p9-simulation-control-plan.md)).
- Class, covergroup and assertion objects.
- Members of unpacked structs and unions in M1 (reported by name and width only; M5 adds them).
- Writing to the design.
- Comparing results with commercial tools (`CLAUDE.md`, "What must not go in the public repository").

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M1 | The introspection model and its builder from slang; `kirimasim inspect` with text and JSON output; INTROSPECTION_SPEC | The test design below gives every expected value of its table; the JSON schema and the CLI amendment are approved; the output is identical across runs and across the dev and release presets |
| M1b | The saved design database: `--depth=all -o <file>` writes the whole hierarchy with a fingerprint of the inputs; the Python library opens it and elaborates again only when the fingerprint does not match | A changed input file, option, kirimasim version or slang pin is detected in every case of the fingerprint's test matrix; elaboration time, load time and file size are measured on Ibex and CVA6 and recorded, and the file format is confirmed or changed from those measurements |
| M2 | VPI static objects served from the model: iteration over ports, parameters and ranges, the low and high connections, typespecs, and `vpi_get_value` on parameters | A C plugin prints the same information as `inspect` for the test design; the same handles stay valid when the simulation runs. The scope is settled with P5's "remaining VPI" before M2 starts |
| M3 | The Python library `kirimasim.introspect`: a high-level layer (`Design`, `Instance`, `Port`, `Range`, `Parameter`), a low-level layer with the clause 37 vocabulary (`handle_by_name`, `iterate`, `get`), and `open` with the cache of M1b | Example scripts that list ports and parameters, show one instance in detail, and diagnose one port all run; `unittest` tests compare the library with the JSON of M1 |
| M4 (moved to P9) | Access during simulation: values, writes and breakpoints, through the control protocol of [P9](p9-simulation-control-plan.md) rather than a native extension module | See P9 |
| M5 (separate proposal) | Types in depth, packages and internal signals | See "Further milestones for design and verification" |
| M6 (separate proposal) | Comparing two databases, and parameterization summaries | As above |
| M7 (separate proposal) | Connections through ports, and a connection report | As above |
| M8 (separate proposal) | Generators and waveform decoding in Python | As above |

M1 depends neither on SIR nor on the execution tiers, so it can start in parallel with P4. M2 overlaps P5's remaining VPI: either P5 takes M2's objects, or M2 is done first and P5 builds on it. M1b needs M1, and M3 needs M1 (its cache uses M1b). M5 and M7 need M1, M6 needs M1b and M3, and M8 needs M3 and M5. The model's C++ interface becomes part of what P6's `lib-create` may expose, which is one more reason to keep slang's types out of it.

## The `inspect` command (proposed CLI amendment)

```text
kirimasim inspect [input options] <file>...
    --instance=<hierarchical path>   repeatable; without it, every top-level instance
    --depth=<n>|all                  levels of child instances to include (default 0)
    --format=text|json               default text
    -o <file>                        write to the file instead of standard output (M1b)
```

- The input options are those of CLI.md 2.1, as for `parse`, so a design elaborates under exactly the same conditions as when it is simulated.
- With `--format=json`, standard output carries only the JSON document; diagnostics go to standard error.
- An instance path that does not exist is an input error (exit code 2) with a diagnostic naming the path.
- No other option changes the output, following "No hidden knobs".

## Saved design database (M1b)

**Proposal revised after the 2026-12-18 review.** M1 writes to standard output. File output with `-o`, cache reuse and indexing remain proposals for M1b and later. Amendments to the [CLI](../spec/CLI.md) and [introspection](../spec/INTROSPECTION_SPEC.md) specifications need separate approval before implementation.

### Saving and reuse

- Save one self-contained JSON document with `kirimasim inspect --depth=all --format=json -o design.json`. Python reads it without a C++ JSON reader. Stream to a temporary file in the same directory. Replace the destination only after a successful write and close. Test interruption and lack of disk space with a valid previous file.
- Record the selection in `database`. Only all tops with depth all and no `--instance` qualify as a complete cache. Retain the selection on partial exports. M3's `ki.load` reads the saved selection. `ki.open` checks completeness and freshness, elaborating again for an obsolete format, damage, missing evidence or `refresh=True`.
- Record ordered input options, the base for relative paths, nested `-f` lists, sources and the actual include and library resolutions. The driver hashes the contents used with the existing SHA-256 implementation. Python verifies them with `hashlib`. Distinguish the kirimasim version, slang pin and different builds of the same version. The current `--version` omits the slang pin. Hashing the executable is one option.
- Recheck earlier candidates that were absent. With `-Ifirst -Ilast`, adding `first/cfg.svh` ahead of `last/cfg.svh` changed a width from 8 to 16 with every previous input hash unchanged. Test changes of search order and new candidates with `-y`, `--libdir` and `+libext+` too. Decline reuse when the resolution cannot be verified.
- In M3, build a path index once per loaded design. In M6, compare string parameters by the byte recovery rule in the [introspection specification](../spec/INTROSPECTION_SPEC.md). Use `parentPath` for hierarchy.

### Measurements and partial reads

| Input | Instances | JSON (MB) | inspect (ms) | Load (ms) | RSS (MiB) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 33 | 0.306 | 48.3 | 2.8 | 12.8 |
| CVA6 | 332 | 3.290 | 1164.7 | 17.2 | 20.5 |
| generate | 10,001 | 27.662 | 509.2 | 420.8 | 171.0 |
| generate | 50,001 | 138.622 | 2331.3 | 2220.7 | 818.8 |

Medians of five runs after one warm-up on Linux x86-64 with kirimasim 0.6.2 and Python 3.12.16. The 37 Ibex files and 165 CVA6 synthesis files matched the SHA-256 digests in the [input record](../measurements/2026-11-27/p4-coremark-profile.json). Both omit the CoreMark adapter. The generated designs repeated just `u_core` below in a generate loop with its two outputs open, six ports and six parameters per child.

`inspect` includes redirecting the whole hierarchy as JSON to a file. Loading includes `json.load`, building a path dictionary and retrieving the last instance. RSS covers the Python process. Timings exclude Python startup and fingerprint checks. In M1b include UVM and measure initial save, fingerprint verification, full load, first lookup and peak RSS separately.

On the 50,000-child design we tried mapping paths to byte offsets and lengths in the same JSON file. Fetching the last instance took 28.37 ms with a prebuilt JSON index and 0.51 ms with a prebuilt SQLite index. Scanning the file to build the JSON index afterwards took about 1.16 s. Lookup times exclude construction and consistency checks.

For partial reads of large designs, consider an optional index recording UTF-8 byte positions during output. Check the generation of the document and index, the bounds and the retrieved path. Discard a damaged or mismatched index and rebuild it from the document. Keep SQLite optional. Measure M5 internal signals, M7 connections and P14 child enumeration and reverse driver/load queries separately.

## JSON schema (draft)

Excerpt from a partial export. Some fingerprint fields are omitted.

```json
{
  "schema": "kirimasim.introspect/1",
  "tool": {"name": "kirimasim", "version": "0.6.2", "slang": "6a300f10"},
  "database": {
    "selection": {"depth": "all", "instances": ["tb.u_core"], "complete": false},
    "args": ["--top=tb", "core.sv", "tb.sv"],
    "files": [{"path": "core.sv", "sha256": "…"}, {"path": "tb.sv", "sha256": "…"}]
  },
  "instances": [
    {
      "path": "tb.u_core",
      "parentPath": "tb",
      "kind": "module",
      "definition": "core",
      "parameters": [
        {"name": "WIDTH", "kind": "value", "local": false, "override": "assignment",
         "constType": "integral", "value": {"dec": "16", "bin": "00000000000000000000000000010000"}},
        {"name": "T", "kind": "type", "local": false, "override": "assignment",
         "type": {"text": "logic [7:0]", "size": 8}}
      ],
      "ports": [
        {"name": "din", "index": 0, "direction": "input", "lowConnKind": "net",
         "size": 16, "vector": true,
         "type": {"text": "logic [31:16]", "packed": [{"left": 31, "right": 16}], "unpacked": []},
         "lowConn": "tb.u_core.din", "highConn": {"text": "bus", "object": "tb.bus"}}
      ]
    }
  ]
}
```

- Additions keep the schema number; removing a field or changing its meaning raises it.
- Readers ignore fields they do not know.
- Order is declaration order. Nothing that varies between runs (addresses, timings) is written.
- The `tool.version` above is an example; the real value is the binary's version. The `database` header is written with `-o`; paths are as slang resolved them, relative when they were given relative.

## Test design

The test design is written anew for this plan (the rule "Tests are treated the same way" in `CLAUDE.md`, "Code under the GPL or LGPL, and where ideas may come from"):

```systemverilog
typedef logic [7:0] byte_t;

module core #(
  parameter int    WIDTH = 8,
  parameter int    BASE  = 0,
  parameter string NAME  = "x",
  parameter real   R     = 1.5,
  parameter type   T     = logic [3:0]
) (
  input  logic [BASE+WIDTH-1:BASE] din,
  input        [31:16]             a_implicit,
  output logic [3:0][7:0]          pk,
  output byte_t [3:0]              pk_td,
  input  logic [0:7]               asc,
  input                            s
);
  localparam int LP = WIDTH * 2;
endmodule

module tb;
  logic  [15:0]     bus;
  wire   [31:16]    ai;
  logic  [3:0][7:0] pk_o;
  byte_t [3:0]      pk_td_o;
  logic  [0:7]      a8;
  logic             s1;

  core #(.WIDTH(16), .BASE(16), .NAME("one"), .R(2.25), .T(logic [7:0])) u_core (
    .din(bus), .a_implicit(ai), .pk(pk_o), .pk_td(pk_td_o), .asc(a8), .s(s1));
  core u_def ();
  core u_dp ();
  defparam u_dp.WIDTH = 4;
  for (genvar g = 0; g < 2; g++) begin : gen
    core #(.BASE(g * 8)) u_g ();
  end
endmodule
```

Expected values, derived by hand from the rules of the standard. The M1 proposal checks each row against the clauses named (port declarations 23.2.2, value and type parameters 6.20, parameter overrides 23.10, packed arrays 7.4.1); those clause numbers are not confirmed against the text of the standard yet.

| Object | Expected |
| --- | --- |
| `tb.u_core.din` | input, a net (an `input` with a data type and no net type is a net of the default net type), `[31:16]`, size 16 |
| `tb.u_def.din` | input, `[7:0]`, size 8 |
| `tb.u_dp.din` | `[3:0]`, size 4 (by `defparam`) |
| `tb.gen[0].u_g.din`, `tb.gen[1].u_g.din` | `[7:0]` and `[15:8]`, size 8 |
| `a_implicit` | input, a net, `[31:16]`, size 16 |
| `pk` | output, a variable, packed `[3:0][7:0]`, size 32 |
| `pk_td` | output, a variable, packed `[3:0][7:0]` (the inner range comes through `byte_t`, which the typespec names), size 32 |
| `asc` | input, a net, `[0:7]` (ascending kept), size 8 |
| `s` | input, a net, scalar, size 1, no range |
| `LP` | local; 32 in `u_core`, 16 in `u_def`, 8 in `u_dp` |
| How `WIDTH` was overridden | by assignment in `u_core`, by `defparam` in `u_dp`, not in `u_def` |
| High connections of `u_core` | `bus`, `ai`, `pk_o`, `pk_td_o`, `a8`, `s1` |
| `NAME`, `R`, `T` in `u_core` | `"one"`, 2.25, `logic [7:0]` with size 8 |
| `NAME`, `R`, `T` in `u_def` | `"x"`, 1.5, `logic [3:0]` with size 4 |

Further cases for M1: a non-ANSI module, an explicit port expression, a concatenated port, a null port, an interface port with a modport, an instance array, an unpacked array port, and a port of a packed struct type.

slang shares the bodies of instances with equal parameters (instance caching, on by default; `CompilationFlags::DisableInstanceCaching` turns it off). kirimasim does not turn it off. The builder therefore walks `InstanceSymbol`s and forms every path from that walk, never from symbols inside a shared body. A unit test builds the test design with and without caching and compares the models; this is a test of the builder, not a user option.

## How expected values are checked

- The standard decides. Every expected value names its clause.
- slang's `--ast-json` with `--ast-json-scope` and `--ast-json-detailed-types` shows what the front end decided. It is not an independent reference, as kirimasim uses the same front end.
- Icarus Verilog 13.0, already used by the project as a reference, can be run through its VPI for port directions and sizes. Only the results of running it are used (clean room). Where it disagrees with the standard, the case is excluded from the comparison and the reason recorded.
- Surelog and UHDM (Apache-2.0) would be an independent reference. Installing them is a new tool and needs a person's approval first; until then they are not used.
- Commercial tools are not used.

## slang members the builder will use

Checked in the headers of the pinned slang, `8970e0b1` (`include/slang/ast/symbols/PortSymbols.h`, `InstanceSymbols.h`, `ParameterSymbols.h`, `include/slang/ast/types/Type.h`, `AllTypes.h`, `include/slang/numeric/ConstantValue.h`, `include/slang/ast/Compilation.h`, `include/slang/ast/Symbol.h`):

| Need | slang |
| --- | --- |
| Instances | `InstanceSymbol::body`, `getDefinition()`, `isTopLevel()`, `getPortConnection()`; `InstanceArraySymbol`; `Symbol::getHierarchicalPath()` |
| Ports | `InstanceBodySymbol::getPortList()`; `PortSymbol::direction`, `internalSymbol`, `getInternalExpr()`, `getType()`, `isNullPort`, `isAnsiPort`; `MultiPortSymbol::ports`, `direction`; `InterfacePortSymbol::interfaceDef`, `modport`, `isGeneric`, `getDeclaredRange()`, `getConnection()` |
| Parameters | `InstanceBodySymbol::getParameters()`; `ParameterSymbolBase::isLocalParam()`, `isPortParam()`; `ParameterSymbol::getValue()`, `isOverridden()`; `TypeParameterSymbol::targetType`, `getTypeAlias()`, `isOverridden()`; `DefParamSymbol::getTarget()`, `getValue()` |
| Types | `Type::getCanonicalType()`, `getBitWidth()`, `hasFixedRange()`, `getFixedRange()`, `isPackedArray()`, `isUnpackedArray()`, `isSigned()`, `isFourState()`; `PackedArrayType::elementType`, `range`; `FixedSizeUnpackedArrayType::elementType`, `range`; `ScalarType::scalarKind`; `PredefinedIntegerType::integerKind`; `TypeAliasType`; `ConstantRange::left`, `right` |
| Caching | `CompilationFlags::DisableInstanceCaching` |

Checked by elaborating the test design with pyslang 12.2.0, the Python binding of slang 12.2.0 (the pin is a later master commit, so M1 checks these again at the pin):

- Every expected value in the table above holds, with instance caching on and off.
- `isOverridden()` is false for a parameter set by `defparam` (`u_dp.WIDTH`), although its value is 4. The builder therefore finds `defparam` overrides from `DefParamSymbol::getTarget()`; that is why the model records how a parameter was overridden rather than a single flag.
- The implicit net of `input [31:16] a_implicit` is a net with type `logic[31:16]`.
- Paths in generate blocks have the form `tb.gen[1].u_g`.
- slang represents the connection of an output port as an assignment expression; the high connection is its left-hand side.
- slang prints the type of `pk_td` as `logic[3:0][7:0]`, without the alias, so the model takes the alias name from the element type.
- The instances other than `u_core` leave their ports unconnected on purpose, so slang warns about them (`-Wunconnected-input-port`, `-Wunconnected-output-port`); the test compares standard output only.

Not confirmed yet: non-ANSI ports, explicit port expressions, concatenated ports, interface ports and instance arrays (the further cases of M1).

## Python library (M3)

Proposed location `python/kirimasim/introspect/`. Python 3.10 or later, as the repository's requirement. Whether and how it is packaged for `pip` is decided in the M3 proposal, as a build backend would be a new tool. The kirimasim executable is passed as an argument or found on `PATH`.

```python
from kirimasim import introspect as ki

design = ki.elaborate(["core.sv", "tb.sv"], top="tb")
core = design.instance("tb.u_core")
for port in core.ports:
    print(port.name, port.direction, port.size, port.packed)  # din input 16 [(31, 16)]
print(core.parameters["WIDTH"].value, core.parameters["LP"].local)  # 16 True

design = ki.load("saved.json")  # read JSON written earlier by kirimasim inspect

# elaborate only when core.sv, tb.sv, the arguments or kirimasim changed (M1b)
design = ki.open(["core.sv", "tb.sv"], args=["--top=tb"], cache="design.json")
```

The low-level layer uses the names of clause 37, so a script written for a VPI-shaped interface maps onto it one call at a time:

```python
h = design.handle_by_name("tb.u_core")
for p in design.iterate("vpiPort", h):
    print(design.get("vpiName", p), design.get("vpiSize", p))
```

## Further milestones for design and verification

Each of these needs its own proposal and approval; this plan records why they are wanted and what they build on. All of them are views of the same model, so none of them decides meaning of its own (decision 2), and all of them add fields to the schema without changing existing ones.

### M5: types in depth, packages and internal signals

- Members of packed structs and unions with their bit offsets and widths (`FieldSymbol::bitOffset`), and of unpacked ones with their types.
- Enum literals with their values (`EnumType`, `EnumValueSymbol::getValue()`).
- Packages: their parameters, localparams and typedefs (`Compilation::getPackages()`), so that a script reads configuration such as `XLEN` from the package the RTL uses instead of copying it.
- Interfaces: modports and the direction of each modport port (`ModportSymbol`, `ModportPortSymbol::direction`).
- Nets and variables declared inside an instance, not only its ports (`--what=signals`), with the same type information as ports.

Uses: decoding buses and state machines in waveforms and logs, checking a struct or register layout against its specification, finding the full name and width of an internal signal for `force`, VPI probes or a `bind` target.

### M6: comparing designs, and parameterization summaries

- `diff` between two saved databases (M1b): instances added or removed; ports added, removed, or changed in direction, kind, range or type; parameters whose effective values changed. The text and JSON forms list each difference with both sides.
- For each definition, the distinct sets of effective parameter values and the instances that use each set.
- Implemented in the Python library, since kirimasim has no JSON reader in C++; `python3 -m kirimasim.introspect diff a.json b.json`. Whether a difference changes the exit code is decided in the M6 proposal.

Uses: a CI check that a block's interface did not change between two RTL drops; comparing two configurations of the same design (other `-D` values or tops); listing the parameterizations that the verification plan must cover.

### M7: connections through ports, and a connection report

- From any port, follow the connection up through high connections and down through low connections, giving the chain of hierarchical names with the bit range at each step. The chain follows simple names and constant bit and part selects, and stops at any other expression (a concatenation, an operator, a function call), saying where and why it stopped.
- For each instance, a report of unconnected ports and of connections whose width differs from the port. This is data for scripts; slang's own warnings stay the diagnostics, and nothing here loosens or repeats them.

Uses: integration checks of an SoC top, finding where a top-level pin reaches, choosing the right hierarchical path for probes and `bind`. Drivers and loads inside a module remain out of scope.

### M8: generators and waveform decoding in Python

- Example scripts under the Python package's examples, built on M3 and M5: an instantiation template of a module with its effective parameters, a SystemVerilog interface for a module's ports, a `bind` template for a checker, and a cocotb test skeleton. They only write text; the simulator knows nothing of them, so "Do not treat libraries specially" is untouched.
- Decoding a VCD file that kirimasim wrote, with the model: enum names, struct fields and declared ranges for each signal. VCD first, as Python reads it with the standard library; FST would need a reader library, which is a new dependency.

Checked with pyslang 12.2.0 on a small design written for this plan: a packed struct's fields report bit offsets 4, 3 and 0 for widths 4, 1 and 3; enum literals report their values; a package parameter reads as its value; an internal variable reports its type and width; and an instance made by `bind` appears in the hierarchy under its target. `InstanceFlags::FromBind` and `DefinitionSymbol::sourceLibrary` were checked in the pinned headers only, as pyslang does not expose them.

## Preparation in earlier phases

Some of what P8 needs is cheaper to do while P4–P7 build the parts it touches: a complete name table under island fusion, the front end's time on Ibex and CVA6, the division of static VPI objects with P5, one elaboration shared by SIR, VPI and introspection, `cbEndOfCompile`, parameter values through VPI, the interface of `lib-create`, and the saved database in the compiled model's directory. They are proposed, phase by phase, in [Preparing P4–P7 for P8](p8-preparation.md).

## Approvals this plan needs

1. This plan, and the P8 row of the README's phase table.
2. A new library `introspect` in `CLAUDE.md`'s dependency table (it depends on slang; `driver` uses it).
3. The `inspect` command in CLI.md (M1).
4. A new specification, `docs/spec/INTROSPECTION_SPEC.md` with its Japanese version: the model, the mapping from slang, and the JSON schema (M1).
5. The VPI_SPEC amendment for static objects, and how M2 and P5 divide the work (M2).
6. The Python package's location, and any packaging tool (M3).
7. The saved database: its fingerprint, the `-o` option and the `database` header in CLI.md and INTROSPECTION_SPEC, and any change of format the measurements call for (M1b).
8. Any new dependency or tool: Surelog/UHDM as a reference, compression or a database library for M1b, and an FST reader for M8.
9. Each of M5 to M8, by its own proposal.

## First request to Claude Code

```text
Write the proposal for P8 M1 only; do not implement.
Read docs/notes/p8-design-introspection-plan.md first.
Create docs/notes/p8-m1-proposal.md (English, main) and .ja.md with:
- the model's C++ types (no slang types in them) and the builder's walk over
  InstanceSymbol, with the slang members it uses, checked in the pinned headers;
- the draft of docs/spec/INTROSPECTION_SPEC.md and the CLI.md amendment for
  `kirimasim inspect`;
- the JSON schema kirimasim.introspect/1 with its stability rules;
- the test design and expected-value table of the plan, each row with the
  clause of IEEE 1800-2023, plus the further cases the plan lists;
- how the cases marked "not confirmed" in the plan are checked;
- the change to CLAUDE.md's dependency table.
Do not read GPL or LGPL source code. Do not use output of commercial tools.
Stop and wait for a person's approval when the proposal is written.
```
