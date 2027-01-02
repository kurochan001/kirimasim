# kirimasim Reference Manual

[日本語](REFERENCE_MANUAL.ja.md) · The English version is authoritative when the versions differ.

This manual describes the command-line interface and runtime behavior of release 0.7.6. See the [P1 support inventory](P1_SUPPORT.md) for tested language forms.
For later fixes on `main`, see the [unreleased changes](../CHANGELOG.md#unreleased).
For installation and a guided first run, use the [User Manual](USER_MANUAL.md).

The command-line tables below list the accepted interface at this revision.
Detailed specifications also contain planned work; those entries are separated
under [unimplemented interfaces](#unimplemented-interfaces). Check `--version`
and `--help` when using a different build.

## Contents

- [Invocation and notation](#invocation-and-notation)
- [Command-line options](#command-line-options)
- [Language and execution reference](#language-and-execution-reference)
- [System tasks, functions and methods](#system-tasks-functions-and-methods)
- [Waveform reference](#waveform-reference)
- [Output, diagnostics and statistics](#output-diagnostics-and-statistics)
- [Termination and exit codes](#termination-and-exit-codes)
- [Unimplemented interfaces](#unimplemented-interfaces)
- [Command examples](#command-examples)
- [Sources and related documents](#sources-and-related-documents)

## Invocation and notation

```text
kirimasim [options] <file>... [+plusarg]...
kirimasim parse [options] <file>...
kirimasim inspect [input options] <file>... [--instance=<path>] [--depth=<n>|all] [--format=text|json] [--schematic]
kirimasim --load-sir=<file> [simulation options] [+plusarg]...
kirimasim lib-create [options] --out-dir=<dir> <file>...
kirimasim --help | -h
kirimasim --version
```

| Form | Action |
| --- | --- |
| No subcommand | Compile and verify the design, then run it on the selected tier. The default is the four-state VM. |
| `parse` | Preprocess, parse, type-check and elaborate; do not lower or simulate |
| `inspect` | Elaborate source and print the hierarchy without lowering to SIR or simulating. With no `--instance`, select all top instances. Repeat `--instance=<path>` to select several roots. `--depth=0` (default) shows the roots, `--depth=all` includes every descendant. Output defaults to text. `--format=json` writes [`kirimasim.introspect/1`](spec/INTROSPECTION_SPEC.md) to stdout. `--schematic` adds the [graph](spec/INTROSPECTION_SPEC.md#5-schematic-graphs) of every selected instance. It needs `--format=json` and a design that can be lowered to SIR. Run options and missing paths give exit code 2. For a non-top instance, `parentPath` identifies the enclosing instance even if it is outside the selection. For string parameters, decode `valueHex` when present to recover all original bytes, otherwise encode `value` as UTF-8. |
| `--load-sir=<file>` | Read and verify a [format-1 design](#saved-sir) in place of source files. |
| `--dump-sir` with no subcommand | Compile and verify SIR, print its text form and stop before simulation |
| `lib-create` | In a source build, compile one top module and write a DPI-C library of it into `--out-dir`: `<name>.sv`, a wrapper module that a SystemVerilog host compiles in place of the top, `<name>.h`, the shared library `lib<name>.so` (Linux) or `lib<name>.dylib` (macOS), and `lib<name>.a`. It takes the input options, `--state`, `--tier=vm\|native`, `--seed`, the waveform options and `--lib-name`, and no other run option. A construct that the library cannot hold is an error at its position, exit code 2 ([CLI.md 1](spec/CLI.md), [LIB_EXPORT_SPEC](spec/LIB_EXPORT_SPEC.md)) |
| `--help`, `-h` | Print usage and accepted options to stdout; no input required |
| `--version` | Print version, source commit and compiler identification to stdout; no input required |

Put `parse` before input options and source paths. Its success establishes
frontend acceptance, not executable support for every construct. Simulation
options have no runtime effect when the design is not simulated. With `parse`,
`--dump-sir` does not replace parsing with SIR generation.

Put `lib-create` first as well. A host compiles the wrapper `<name>.sv` with
its own sources, in place of the top's sources, and loads the shared library
as a DPI-C library; kirimasim as the host takes it with `-sv_lib <dir>/lib<name>`.
Each instance of the library writes its waveforms to a file of its own
([WAVEFORM 8](spec/WAVEFORM.md)).

In this manual, `<name>` is a placeholder and `a|b` denotes alternative
values; do not type the brackets or a literal pipe. The short options `-I`,
`-D`, `-y` accept attached or separate operands. `-f` takes a separate operand;
`--top` accepts either `--top=name` or `--top name`. Other value-taking long
options below require `=`.

Quote each shell argument containing spaces, quotes or wildcard characters.
Unknown options and malformed operands are input errors, normally exit 2.
The `--` end-of-options separator is not implemented; use a path such as
`./-design.sv` for a source filename beginning with `-`.

Unless stated otherwise, numeric limits and seeds are decimal integers in
`0` through `18446744073709551615`. Signs, fractions, units and separators
are not accepted for these integer operands. `--max-time` uses its own
time-valued syntax.

## Command-line options

### Input options

| Syntax | Default | Meaning |
| --- | --- | --- |
| `-f <file>` | None | Read frontend arguments from a command file |
| `-I<dir>`, `-I <dir>` | No added user paths | Add an include search directory |
| `+incdir+<dir>` | No added user paths | Existing frontend spelling for include directories |
| `--isystem=<dir>`, `--isystem <dir>` | None | Add a directory that `` `include <file> `` searches (22.4) |
| `--keywords=<version>[+<pattern>,...]` | `1800-2023` | Default set of keywords (22.14) of all files, or of those that match, as in `--keywords=1364-2005+*.v` |
| `-D<name>[=<value>]`, `-D <name>[=<value>]` | No added macros | Predefine a macro; omitted value is `1` |
| `+define+<name>[=<value>]` | No added macros | Existing frontend spelling for macro definitions |
| `-y<dir>`, `-y <dir>`, `--libdir=<dir>` | No added library paths | Search for unresolved definitions in library files |
| `+libext+<ext>` | `.v` and `.sv` | Add a library filename extension, for example `+libext+.custom` |
| `--libmap=<file>`, `--libmap <file>` | None | Read a [library map file](spec/CLI.md) (33.3); repeat for several maps |
| `-L<library>`, `-L <library>` | Order of the maps | Search a library before the others; repeat to give an order |
| `--top=<name>`, `--top <name>` | Automatic selection | Select a top module or source config; repeat for multiple tops |
| `-W<name>`, `-Wno-<name>`, `-Werror[=<name>]` | slang defaults | Pass frontend warning names/severity in order; does not disable runtime errors or limits |
| `--compat=default\|vcs\|all` | `default` | Select the pinned frontend profile; executable writer restrictions still apply |
| `--timescale=<unit>/<precision>` | `1ns/1ns` | Supply defaults for design elements without their own timescale |
| `--max-hierarchy-depth=<n>` | 128 | Frontend instance hierarchy depth limit |
| `--max-generate-steps=<n>` | 131072 | Frontend generate evaluation step limit |
| `--max-constexpr-depth=<n>` | 128 | Frontend constant-function call depth limit |
| `--max-constexpr-steps=<n>` | 1000000 | Frontend constant evaluation step limit |
| `--error-limit=<n>` | 20 | Number of frontend errors reported before the "too many errors" stop; 0 means no limit |
| `--single-unit` | Each file is its own compilation unit | Make all files of the command line, in order, one compilation unit |

These input options apply to both normal execution and `parse`.

**Paths and command files.** Paths in `-f` files are relative to the process's
working directory, not the directory containing the command file. The file
contains frontend arguments, not shell commands. Keep kirimasim's runtime
options and runtime plusargs on the actual command line. Runtime file tasks
also use the working directory; include paths do not redirect `$fopen` or
`$readmemh`.

**Include lookup.** The working directory is searched first (22.4), then user
include paths in their specified order, including when `-I` and `+incdir+` are
mixed, and last the containing source file's directory. `-I` does not add module-library paths. Missing/empty
directory operands are input errors.

**Macros.** `-DFLAG` means `-DFLAG=1`; `-DFLAG=` explicitly supplies an empty
replacement. `+` and additional `=` characters within a `-D` value are
preserved. Empty macro names are errors. The pinned frontend retains the
first predefinition of a repeated name, including when spellings are mixed.
For commands shared with other tools, specify the value explicitly, such as
`-DFLAG=1`; bare-definition defaults are not uniform across simulators.

**Libraries.** Library directories do not add include paths. For example,
an unresolved module `counter` can load `counter.sv` from a `-y` directory.
Library sources are not automatically instantiated as extra tops. The
existing frontend resolver and `+libext+` rules determine file lookup.
Adding an extension retains the built-in `.v` and `.sv` extensions.

**Top selection.** With no `--top`, one top source config (one that no other
config uses) is selected automatically; more than one requires an explicit
choice. `--top=<module>` uses the top config whose design statement names the
module, when exactly one does. Without a config, the frontend
selects modules not instantiated by other modules. Use `--top=cfg:config`
to select a config explicitly, including when a module has the same name.
Config selection and binding retain the frontend's restrictions.

**Language version.** The frontend is fixed to IEEE 1800-2023. There is no
implemented language-version switch. Source `timeunit`, `timeprecision` and
`` `timescale`` declarations take precedence over supplied timescale defaults.

### Frontend compatibility modes

`default` (also omission) retains strict IEEE 1800-2023 defaults. `vcs` and `all`
use the pinned slang profiles. Both also warn about an implicit static
initializer (6.21) and accept `$fatal("message")` at run time as
`$fatal(1, "message")` (20.10). Use `-Werror=explicit-static` or
`-Werror=finish-num` to reject the corresponding form.
They change frontend acceptance and diagnostics, not the language version or
runtime value/scheduler contract. `vcs` searches explicit include directories
before the source directory; `all` retains source-directory-first lookup.
Repeated modes keep the last enum value in both tested command/file routes.
A mode can accept a source for ordinary parse which the executable subset still
rejects. Relaxed driver conflicts are diagnosed before lowering (exit 2), and
genuine verifier errors remain internal errors (3). See the [complete profiles,
validated cases and boundaries](notes/compatibility-execution.md).

### Frontend elaboration limits

The four defaults above are those of the pinned slang revision. Options are
forwarded unchanged under CLI 2.1; numeric parsing and source-position diagnostics
belong to slang. They apply to execution, `parse` and `--dump-sir`, before any
simulation. A limit rejection is a compilation error (exit 2), independent of
runtime time/step limits. Zero is not an unlimited-mode spelling for these
budgets. Keep practical finite limits; the pinned frontend rejects a shallow
hierarchy with `--max-hierarchy-depth=4294967295` (an observed upstream boundary).
Repeated direct occurrences are errors; within a command file the first is
retained by the pinned frontend. See [scope, evidence and boundaries](notes/elaboration-limits-execution.md).

### Simulation time and value selection

| Syntax | Default | Meaning |
| --- | --- | --- |
| `--max-time=<time>` | No user time limit | End with `time_limit` after processing events at or before the boundary |
| `--max-time-ok` | Off | Map `time_limit` to exit 0 instead of 4 |
| `--mintypmax=min\|typ\|max` | `typ` | Select a branch of `min:typ:max` expressions, including delays |
| `--seed=<n>` | `0` | Default seed for `$urandom`, `$urandom_range`, `randcase`, `randsequence`, `shuffle` and the independent random initial-value stream |
| `--collect=pressure\|every-safe-point` | `pressure` | From 0.6.2 the VM normally collects when the heap grows to twice its size after the last collection. For debugging, `every-safe-point` collects at each safe point where roots or stores have changed. |
| `--init-values=x\|zero\|one\|random` | `x` | Defaults of uninitialized four-state integral source variables and fresh memory elements |
| `--stop=finish\|ignore\|error\|suspend` | `finish` | Select the behavior of `$stop` |
| `--autoflush` | Off | Flush stdout after each display/write/strobe/monitor task targeting stdout |
| `--logfile=<file>` | Off | Mirror simulation stdout, including VPI channel 1, to a new file. `--logfile <file>` also works. Flushes affect both copies. Existing files and stderr stay separate |

`--max-time` accepts a nonnegative decimal number, optionally fractional,
immediately followed by `s`, `ms`, `us`, `ns`, `ps` or `fs`. Examples are
`10us`, `1.5ns` and `0ns`. No separating space is allowed. The value is rounded
to the design's global precision, to nearest with ties away from zero;
overflow is an input error. `0ns` is a time boundary, not a disabled limit.
A design can finish or become quiescent before reaching the boundary.

`--max-time-ok` only changes the exit status for `time_limit`. It does not
change wall-clock, zero-time, resource or design-error outcomes.

`--stop=finish` ends the run with reason `stop`, exit 0. `ignore` returns to
the caller; `error` ends with reason `stop`, exit 1. `suspend` waits for a line
`continue` or `finish` on the standard input. The seed does not replace
explicit source seeds or the separate `$random` / `$dist_*` seed rules.

`--init-values` preserves explicit variable/member initializers, nets, two-state
variables and invalid-read / empty-pop / conditional fallback defaults. Static
storage initializes once; automatic locals initialize at their declaration, and
automatic outputs and function return variables initialize on each call.
Dynamic-array construction initializes only the fresh tail after any copied
prefix. Random initialization uses a dedicated SplitMix64 stream seeded by
`--seed`, without consuming `$random` or `$urandom`. Non-X modes print the
[specified note](spec/CLI.md#4-messages-of-kirimasim-itself) immediately after the version line.
`parse` only elaborates, and `--dump-sir` prints the initialization operations
without running them; neither prints that note.

### P3 execution options

The default is the four-state VM with static islands enabled. Source input and a saved SIR design use the same tier selection.

| Option | Effect |
| --- | --- |
| `--tier=vm`, `auto` or `native` | The VM interprets SIR. Both compiled modes generate C++ for eligible RTL and run unsupported bodies in the VM. Automatic mode can fall back to the VM if the compiler is missing and `--tier-check` is off. A native build or load error exits with code 2. |
| `--tier-check` | Check generated writes, queued nonblocking assignments and counted-slot effects against the VM in the same state mode. |
| `--state=4` or `--state=2` | Preserve X/Z by default. Select 2 for an explicit approximation. |
| `--disable-pass=islands`, `--enable-pass=islands` | Disable or enable island scheduling. The last explicit setting wins. |
| `--sim-threads=<n>` | Limit execution threads per simulation, including the simulation thread. Default 1, range 1–4294967295. Eligible independent work in native islands can run in parallel. VM execution and tier checking stay serial. Specify once on a source or saved-SIR run. [Thread rules](spec/CLI.md#211-simulation-threads-p7-parallel-execution-m1) |
| `--report-islands=<file>`, `--report-state-opt` | Write island membership and exclusion reasons to a file, or report storage decisions and island evaluation counts on stderr. |
| `--report-tier=<file>` | After simulation, write per-process generated C++ calls, VM entries, VM instructions and code generation fallback reasons to JSON Lines. `native_calls` counts actual generated calls. `fused_evals` counts evaluations inside a level function or a fused region, which `native_calls` leaves out. `check_native_calls` counts generated calls during `--tier-check`. [Reading the report](USER_MANUAL.md#read-the-tier-report) |
| `--report-fusion=<file>` | Write a versioned JSON report of fused regions and fallback after one simulation. Incompatible with parsing, SIR dumps and race exploration. |
| `--cxx=<executable>`, `--cache-dir=<directory>` | Select the native compiler and the generated-module cache. |
| `--public=<pattern>`, `--preserve=none`, `ports` or `all` | Mark matching names or select signals to retain. A force that C code makes of a net named by `--public` does not show on the net before its port. Apply `--preserve=ports` at source compilation so the saved SIR retains the marks. |
| `--race-check=<n>`, `--race-seed=<n>`, `--race-nba` | Explore alternative event orders, set the seed and optionally include NBA ordering. |

### Execution and resource limits

| Syntax | Default | Counted quantity / outcome |
| --- | --- | --- |
| `--max-zero-delay=<n>` | `1000000` | Moves into Active or Reactive within one time slot; `zero_time_limit`, exit 5 |
| `--max-slot-events=<n>` | `100000000` | Executed events across all regions of one time slot; `zero_time_limit`, exit 5 |
| `--max-steps=<n>` | `1000000000` | Consecutive tier 1 instructions in one process without waiting; `zero_time_limit`, exit 5 |
| `--max-procs=<n>` | `1000000` | Unfinished runtime child processes; `resource_limit`, exit 6 |
| `--max-call-depth=<n>` | `10000` | Nested task/function calls per process; `resource_limit`, exit 6 |
| `--max-wall-time=<seconds>` | `0` | Whole elapsed simulation seconds, excluding compilation; `wall_time_limit`, exit 4 |
| `--max-scc-iter=<n>` | `65536` | Maximum rounds for feedback inside an island on either tier. Zero disables this limit. Reaching it exits with code 5. |

Zero disables the first four count limits and the wall-clock limit.
`--max-call-depth` must be positive. Its requested stack size may also be
rejected at startup with exit 2; remaining runtime stack exhaustion is a
resource-limit outcome. `--max-steps` is not a whole-simulation instruction budget.

`--max-procs` counts live runtime children, including queued/waiting ones;
it excludes static elaborated processes and records retained after a child
ends. Exceeding it rejects the new child before it starts.

Wall-clock checks occur at simulation safe points, including static
initialization. They do not forcibly interrupt a blocked host operation;
`final` procedures finish without the expired wall-clock budget. Increasing
or disabling a limit does not supply an unimplemented language feature.

### Diagnostics and inspection

A frontend error, an unsupported lowering form and an execution failure arise at
different stages; the [Debugging Guide](DEBUGGING.md#locate-the-failing-stage) helps
locate the responsible stage.

| Syntax | Default | Meaning |
| --- | --- | --- |
| `--bounds-check=off\|warn` | `off` | Instrument invalid packed selections and fixed unpacked-array indices |
| `--cond-x=off\|warn\|error` | `off` | Instrument X/Z in runtime `if` / `?:` conditions and `case` selectors |
| `--report-pulses` | Off | Report pending transitions removed by inertial delays, and each pulse that a module path output rejects, cancels, filters to x or shows as x, as positioned notes |
| `--timing-checks=on\|off` | `on` | `off` runs without timing checks: none is evaluated, no notifier is written, and the delayed signals of `$setuphold` and `$recrem` follow their originals. `on` evaluates the checks and reports each violation ([P6 M3](notes/p6-timing-checks-execution.md)). See [CLI section 2.2](spec/CLI.md) |
| `--negative-timing-checks=on\|off` | `off` | `on` gives the negative limits of `$setuphold` and `$recrem` their delayed signals: each bit of their terminals is delayed by the least amount that the negative limits need, and the checks run on the delayed signals ([P6 M4](notes/p6-negative-limits-execution.md)). `off` uses negative limits as 0, with a warning that names this option. `--timing-checks=off` wins. See [CLI section 2.2](spec/CLI.md) |
| `--pulse-reject=<percent>`, `--pulse-error=<percent>` | `100`, `100` | The reject and error limits of each module path transition delay without a `PATHPULSE$`, as percentages of the delay: a narrower pulse is removed, or filtered to x. An error percentage below the reject percentage is an error ([P6 M2](notes/p6-pulse-control-execution.md)). See [CLI section 2.2](spec/CLI.md) |
| `--pulse-style=on-event\|on-detect` | The declarations | Every module path output filters pulses to x in this style, over its `pulsestyle_onevent` and `pulsestyle_ondetect` declarations. See [CLI section 2.2](spec/CLI.md) |
| `--show-cancelled=on\|off` | The declarations | Every module path output shows negative pulses as x, or cancels them, over its `showcancelled` and `noshowcancelled` declarations. See [CLI section 2.2](spec/CLI.md) |
| `--timing-violations=warn\|fail` | `warn` | Report each timing violation as a warning, or with `fail` as an error that makes an otherwise successful run end with exit code 1. See [CLI section 2.2](spec/CLI.md) |
| `-sv_root directory`, `-sv_lib stem`, `-sv_liblist file` | Current directory, no libraries | Load DPI-C shared libraries for simulation. Use extensionless library names. Bootstrap lists take precedence over direct entries. See [CLI section 2.2](spec/CLI.md#dpi-c-shared-libraries). |
| `--vpi=<file>` | Off | Load one or more plugins in the order given. See [VPI calls and object access](spec/VPI_SPEC.md) and [plugin setup](USER_MANUAL.md#use-a-c-plugin-through-vpi). |
| `--vpi-delays` | Off | Let a plugin write the [delays](spec/VPI_SPEC.md#delays) of input ports, paths between modules and primitives |
| `--dump-sir` | Off | Print verified SIR text to stdout instead of simulating |
| `--result=<file>` | Off | Write [result JSON](spec/CLI.md#28-the-result-file-approved-2026-11-29) at exit (`kirimasim.result/1`). Replaying an unmarked `$error` from legacy SIR sets `reports.assertion_failures` to `null` |
| `--coverage=<file>` | Off | Write bin hits and per-instance percentages to JSON. The result report lists the output in `files.coverage` |
| `--coverage-root=<dir>` | Working directory | Write names in `sources` relative to this directory. Specify one existing directory. Names outside it are empty. This option also applies when the design chooses the output file. |
| `--code-coverage=<kinds>` | Off | Use one comma-separated list of distinct kinds from `line`, `branch`, `toggle`, `expression`, `fsm` and `assertion`. Simulation requires `--coverage=<file>`, unless the design calls `$coverage_control` or one of its relatives. A source `--dump-sir=1` stores the instrumentation without writing counts. Replay with the same kinds and scope roots. |
| `--coverage-scope=<instance>` | All roots | Select the instance and its descendants. Repeat to combine subtrees. Requires code coverage and leaves functional coverage unchanged. [Example](USER_MANUAL.md#code-coverage) |
| `--randomize-fail=warn\|error` | `warn` | Warn on a failed solve. With `error`, end simulation with exit code 2 |
| `--assert-incomplete=ignore\|warn\|fail` | `ignore` | Report the number of open property attempts at exit. Select `warn` for a warning or `fail` to report an error and give an otherwise successful run exit code 1 |
| `--allow-system` | Off | Let `$system` run commands of the host. A call without it ends the run with exit code 2 |
| `--fail-on-error` | Off | Change exit code 0 to 1 when the run reported at least one `$error` |
| `--stats=json` | Off | Append counters as the final JSON line of stdout |

**Checking a result file**

1. If `first_error` includes a source position, open `first_error.file` at `first_error.line`. Both error and coverage locations count lines and byte columns from 1. Count each tab as one byte and each UTF-8 character by its encoded length. If `first_error.column` is absent, use the line alone. For a zero-based UTF-16 editor offset, count UTF-16 code units in the text before the indicated byte on that line.
2. When using `--result` with `--coverage`, compute SHA-256 over the exact bytes of the file named by `files.coverage[i]`, including the final newline. Compare the 64 lowercase hexadecimal digits with `files.coverage_sha256[i]`. A mismatch means the bytes differ from the recorded output. Older results and runs without successful coverage output can omit the digest array. In that case the result cannot verify file identity.

Bounds warnings are emitted once per source position, with access counts at
the end. They preserve read/write/NBA values and do not inspect every kind of
container operation. Invalid queue-element writes have their own mandatory
warning even with `--bounds-check=off`; storage is unchanged by an invalid write.

`--cond-x=warn` reports each source position once and counts evaluations;
`error` ends at the first report as a design runtime error, exit 2.
Instrumentation preserves expression values and branch selection.

`--report-pulses` emits one stderr note whenever a different reevaluation
cancels a pending inertial transition. This includes continuous assignments,
gates, UDPs, strength origins and delayed passive-edge conduction. The note
names the source position and exact cancellation time using the design precision;
`$timeformat` does not affect it. Identical pending values, delivered updates,
transport NBAs and simulation-end cleanup do not produce notes. Repeated
cancellations at one source position are all reported. `parse` and `--dump-sir`
accept the flag without running or reporting pulses.

<a id="saved-sir"></a>

### Saved SIR

`--dump-sir` and `--dump-sir=0` print diagnostic format 0. Use `--dump-sir=1` to write a verified design to stdout in format 1. `--load-sir=<file>` verifies the file and runs it in the VM by default. Use `--tier=native` to select native execution. Omit source files and elaboration options when loading. Counters measure the work of the selected mode.

Format 1 has three limits from 0.6.2 on.

- The entire input file, including whitespace and comments, may occupy up to 256 MiB.
- The elements of all lists together may occupy up to 256 MiB in memory on the target platform.
- Each process or subroutine may have up to 1,048,576 temporaries and 16,384 basic blocks.

A dump that exceeds a limit exits with code 2, reports the size and limit on stderr and writes no partial design to stdout. An unreadable, invalid or unsupported file also returns 2 before simulation. [CLI 2.3](spec/CLI.md) · [SIR format 1](spec/SIR_SPEC.md)

### Waveform options

| Syntax | Default | Meaning |
| --- | --- | --- |
| `--wave=<file>.vcd` or `--wave=<file>.fst` | No CLI-selected dump | Create VCD or binary FST from time zero using command-line selection |
| `--wave-digest=sha256` | Off | With `--result`, publish a regular waveform file at the end of a single simulation. Compare its SHA-256 with `files.waveforms_sha256[i]` for `files.waveforms[i]`. A missing field or `null` is unverified. Leave this off to read the dump while running |
| `--wave-scope=<pattern>[,<pattern>...]` | All eligible scopes | Select matching scope names and their descendants; repeatable |
| `--wave-glitches` | Off | Record intermediate changes within a time slot |

The waveform filename must have a nonempty stem and end in `.vcd` or `.fst`.
`parse` and `--dump-sir` accept these options but create no waveform file. Scope patterns use `*` for any characters and
`?` for one; empty patterns are input errors. Quote wildcard arguments.
Without `--wave`, scope/glitch options apply to the design's own dumping.
See [waveform reference](#waveform-reference) for supported data and controls.

### Runtime plusargs

`+name` and `+name=value` are passed in command-line order to the design's
`$test$plusargs` and `$value$plusargs`. The reserved frontend prefixes
`+incdir+`, `+define+` and `+libext+` are not runtime plusargs.

A plusarg neither defines a preprocessor macro nor overrides a module
parameter. `$value$plusargs` uses the first match and leaves its destination
unchanged when there is no match. The design must read and use the argument.
`parse` does not simulate these calls.

### Traversing VPI scopes

A plugin loaded with `--vpi=<file>` can include `<sv_vpi_user.h>`. Use `vpi_iterate(vpiInstance, NULL)` to list top-level modules and `vpi_iterate(vpiVariables, scope)` to list the directly reflected variables of a scope. Use `vpi_handle(vpiInstance, value)` to find the module containing a value. Call `vpi_release_handle(iterator)` when stopping an iteration early. A full iteration releases its iterator when `vpi_scan` returns NULL.

Use `vpi_compare_objects(a, b)` to ask whether two handles currently refer to the same object. For instance, a bit returned by iteration can match one found by indexing. Equal values alone do not give a match. An out-of-bounds argument does not match even itself.

For `logic [15:0] bank [3:1][-2:2]`, pass `{2, -1, 9}` as the index list to `vpi_handle_by_multi_index(bank_handle, 3, indices)` to obtain bit 9 of `bank[2][-1]`. Use a count of 2 for the whole element. `vpi_handle(vpiModule, bit_handle)` finds its enclosing module.

To transfer several elements at once, use `vpi_get_value_array` and `vpi_put_value_array`. The rightmost index moves first. [Example and order](USER_MANUAL.md#read-an-array-from-a-vpi-plugin)

<a id="dpi-scalar-imports"></a>

### DPI-C function imports

`import "DPI-C" c_name = function int read_value(input int key);` calls the C function `int c_name(int key)` in a library supplied with `-sv_lib`. Use the library name without its extension. Ordinary and `pure` functions accept bit, logic, signed and unsigned byte/shortint/int/longint, shortreal, real, string and chandle. The result can also be void. Output and inout arguments use C pointers. SystemVerilog copies string values and preserves chandle identity for the same C pointer. Calling an unresolved function reports its source location and exits with code 2.

Packed arrays, packed structs and packed unions can be input, output or inout arguments. On the C side, use `svBitVecVal*` for two-state values and `svLogicVecVal*` for four-state values, with `const` on inputs. The first 32-bit word holds the least significant bits. A one-bit packed array also passes by pointer. For example, `input logic [64:0] data` supplies three words to `const svLogicVecVal* data`.

Use the packed accessors in `svdpi.h` with **bit offsets from the least significant bit** for either range direction. For example, `svGetPartselLogic(&field, data, 29, 8)` reads bits 29 through 36 of the value into the low eight bits of one `svLogicVecVal`. A part select can span two words and has a width of 1 to 32. A read preserves the upper bits of the destination. Initialize the field to zero first if you need those bits clear. A write preserves the bits outside the selection. The caller supplies storage for the whole range.

For a function imported as `"DPI"` (deprecated), use `svBitPackedArrRef` or `svLogicPackedArrRef` for a packed argument. Access it during the call with the SV 3.1a routines such as `svGetLogicVec32` and `svPutPartSelectLogic`. Allocate `SV_CANONICAL_SIZE(width)` words for a whole value. Use one version string per C name. For task imports and exports use `"DPI-C"`.

When all unpacked ranges are specified on the formal, C receives a pointer to contiguous elements. For `input int a[3:-1]`, declare `const int *a` in C. C element `a[0]` corresponds to SV formal element `a[-1]`, and `a[4]` corresponds to `a[3]`. Each dimension runs from its lowest index upward, with the last dimension varying fastest. The SV copy between actual and formal follows declaration order. Output and inout copy back on return.

An unpacked structure passes by address in every direction. Declare the same members in C, in the same order: `typedef struct { int id; string name; logic [39:0] data; } item_t;` with `input item_t x` corresponds to

```c
typedef struct { int id; const char *name; svLogicVecVal data[SV_PACKED_DATA_NELEMS(40)]; } item_t;
void f(const item_t *x);
```

Structures may be nested, hold arrays, and be the elements of arrays. An array of strings is a `const char **`. An output starts at the default value of each member, and a string that C stores in an output or inout must have an address when the function returns; kirimasim copies it.

A fixed-size unpacked array, a one-dimensional dynamic array or a queue can bind to a DPI-C open array formal such as `input int data[]`. The C function receives an `svOpenArrayHandle`. Use `svLeft(data, 1)` and `svRight(data, 1)` to discover the original index range, and `svGetArrElemPtr1(data, i)` to address a one-dimensional element by its SV index. The handle is valid for the duration of the call. The elements may also be strings and chandles, and structures when the actual has a fixed size. A formal may also mix the two, as `input int a[][3:0]`; the queries give the actual's range where the formal has `[]`, and the formal's elsewhere. With `input logic [] v`, a vector of any width passes as a handle: `svSize(v, 0)` is the width, and `svGetArrayPtr(v)` the address of its words.

For a dynamic array or queue of length n, the indices run from 0 to n−1. An empty array has a valid handle with `svSize(data, 1)` equal to 0 and `svRight(data, 1)` equal to −1. C cannot change the length. Pass a fixed-size array to `output int data[]`. A dynamic array or queue is illegal there even when it has elements (7.7). Use `inout` to update a dynamic array or queue in place. A sized formal such as `output int data[3]` returns three elements even to an empty dynamic array. For a sized `input` or `inout`, match the length of the formal.

A `context` function can use `svGetScope()` for its SV declaration scope and `svGetCallerInfo` for its SV call site. Place `--run-args` after the design inputs to pass application arguments, including leading `-` and `+`, to the running program.

For a reflected module or generate scope, `svGetTimeUnit` and `svGetTimePrecision` report the exponents of the time unit and precision. Set the `type` of an `svTimeVal` before calling `svGetTime(scope, &t)`. With `sv_sim_time`, combine `high` and `low` to obtain the global tick count. With `sv_scaled_real_time`, read `real` in the scope's unit. For example, 500 ticks at 1 ps give 0.5 in a scope using 1 ns. A null scope uses the global precision. Check for a return value of 0 before using the result.

Implement an imported task that returns without suspending as a C function returning `int`. Return zero on normal completion. A nonzero status for an active SV process reports a fatal error at the call site and exits with code 1. Context, scalar and packed arguments, and fixed-size arrays passed to open array formals work as for imported functions.

An `export "DPI-C" function` declaration exposes its C linkage name. Call it from a C context import in the current scope, or select another instance with `svSetScope`. Exports accept scalar, packed, structure and fixed-size array input, output and inout arguments and return scalar values, including `string` and `chandle`. The C caller supplies writable output storage and passes packed vectors in 32-bit words, least significant first. On normal return, SV writes outputs back in formal declaration order.

A C context import task can call an `export "DPI-C" task` in the selected scope. When the SV task returns, it copies back its outputs and returns integer zero to C. The exported task may also wait, with a delay, an event control or `wait`: the C frame stays suspended with its locals while other processes run, and resumes in the calling process when the task returns. This works on macOS arm64 and on Linux x86-64 and arm64; elsewhere a call that needs to wait is a runtime error. A call from an imported function reports a runtime error.

If a `disable` or `process::kill()` ends the SV code around a suspended C import, the export returns 1 to C and `svIsDisabledState()` returns 1. C must then release its resources, call no other export, and return 1 from the import task. Otherwise the run ends with a fatal error. Disabling the exported task itself returns 0 to C, and C carries on. [IEEE 1800-2023 35.9; RUNTIME_ABI 9.6](spec/RUNTIME_ABI.md)

Use [Accellera UVM 2020.3.2](COMPATIBILITY.md) for new checks. To use its DPI-C functions, compile the UVM sources with DPI enabled and run with `--uvm-dpi`. kirimasim provides UVM argument enumeration, regular expressions and HDL access by path, including reads, writes, force and release. A symbol supplied by an explicit `-sv_lib` takes precedence.

Supply the libraries at execution for both source and saved SIR. Builds configured with `-DKIRIMASIM_WITH_DPI=OFF` can parse and save scalar imports and diagnose an executed call.

## Language and execution reference

The executable uses the SIR interpreter and a shared kernel. Supported
source forms are a subset of the frontend's accepted SystemVerilog. For
precise storage, argument and source-shape limits, consult [P1 Support](P1_SUPPORT.md).

### Values, expressions and aggregates

- Integral values can be signed/unsigned and wider than 64 bits. Four-state
  values preserve 0, 1, X and Z; two-state conversions clear X/Z bits.
- Uninitialized supported four-state integral variables start as X;
  two-state variables as zero, reals as 0.0 and strings as empty. Ordinary
  undriven wire nets resolve to Z, subject to net kinds and other drivers.
  Eligible event declarations create synchronization objects.
- `real`, `shortreal`, `realtime`, strings, enums, packed/unpacked structures,
  packed unions and fixed multidimensional arrays have implemented subsets.
- Arithmetic, logical, bitwise, reduction, comparison, shift, conditional,
  concatenation, cast, `inside`, assignment-pattern and selection operations
  use typed widths and state rules. Case equality is distinct from ordinary
  equality; `case`, `casez`, `casex` and `case inside` have different matching rules.
- Fixed-aggregate copies, comparisons and streaming work for supported
  representations. A stream takes any bit-stream value, also with dynamically
  sized parts. Slice sizes are constant. `with` ranges, string targets and
  streams inside a target run. A slice of an array as a target remains unsupported.

See [value semantics](spec/VALUE_SEMANTICS.md) for operator-specific rules.
Specification entries for unimplemented representations are not support claims.

### Hierarchy, procedures and scheduling

Modules, packages, supported interfaces/modports, generate constructs,
parameters and source configs are elaborated by the pinned
frontend. Broad parameterized or object-based language support is not implied.

Implemented execution forms include `initial`, `always`, `always_comb`,
`always_latch`, `always_ff`, `final`, named programs, static/automatic tasks
and functions, and supported `input`/`output`/`inout`/`ref`/`const ref` arguments.
`final` procedures cannot wait. Loops and branches include `for`, `while`,
`do`, `repeat`, `forever`, `foreach`, `break`, `continue`, `return`,
`unique`/`unique0`/`priority`, `randcase` and `randsequence` in their
supported forms.

Module processes use the Active evaluation set; program processes use the
Reactive set. Delays, event waits, nonblocking assignments and forked work
retain their documented scheduling/lifetime rules. Reporting in Observed
and output in Postponed are distinct from evaluating an assertion or RHS.
Zero-delay controls do not advance simulation time. Design-local time units
and the global finest precision determine scheduling and rounding;
`$timeformat` only changes presentation.

![With q=0 and d=1, q <= d captures 1. Setting d=0 afterward leaves $display seeing q=0 in Active. NBA updates q, and $strobe sees q=1 in Postponed.](diagrams/nba-observation.svg)

The supported concurrency subset includes `fork` / `join` / `join_any` /
`join_none`, `wait fork`, `disable fork`, named events and supported named
block/task disable. Clocking blocks on static integral storage take
`@(cb)`, inputs with `#1step`, `#0` and `#d` skews, outputs and inouts with
`#1step` and `#d` skews, and synchronous drives with an intra-assignment `##n` to
variables and nets (SCHEDULER_SPEC, "Approved clocking blocks"). `##n` as a
statement waits for events of the scope's `default clocking`; through a
virtual interface, `@(v.cb)`, reads of `v.cb.x` and drives of `v.cb.x` use
the block of the instance the handle holds, also when a modport names the
block. A block can wait for a change, `posedge`, `negedge` or `edge` on one
static signal or fixed packed range. In `clocking cb @(edge clk iff en);`
each rising or falling edge counts only if `en` is true at that change.
A later change to `en` alone has no effect. The condition can combine
integral variables and nets, also of other scopes, constants, and selections with
run-time indices with pure operators.

Join events with `or` or a comma, as in
`clocking cb @(posedge clk iff en or negedge rst_n);`. A falling reset
edge counts even when `en` is false. A single change matching several
terms advances the block by one cycle. Separate changes can advance it
twice at the same time. All terms use the same samples and pending drives.

An input can use a pure integral expression over static packed values
(14.5, 14.13). They can include signals in different instances, as in
`input choice = a.bus[b.index];`. For example, `input #0 flag = bus[i];`
reads both `bus` and `i` in Observed, after nonblocking updates.
With `input flag = bus[i];` the default `#1step` takes both values at
the start of the time slot. You can also use sums and concatenations
such as `{bus[1], bus[3]}`. Calls and writes are outside this subset.

An output may drive another bit of the variable that supplies the clock
or even the clock bit itself. A change to that bit can trigger a new event.
An output skew of `#1step` delays the update by one tick of the global
precision. With 1 ps precision in the declaring module and 1 fs in
another instance, that delay is 1 fs. Edge skews remain unsupported.

An event control on a clocking input or inout reads the samples from the
block. In `q <= @(negedge cb.bus[i]) d;` the assignment takes the value
of `d` and chooses bit `i` when issued. Changing `i` later leaves the
choice intact. A falling edge of that sampled bit schedules the update,
even after the issuing task has returned. A repeat count of zero skips
the event control, so its index expression is never evaluated (14.15).

[Named-fork disable](notes/named-fork-disable-execution.md) retains the target
scope’s descendants after parent scope/call exit. [always_ff expression events](notes/always-ff-expression-execution.md)
use integral typed watches and optional iff while retaining ff writer/timing
restrictions; initial arming does not execute the body.

In addition to immediate and deferred assertions, `assert property`, `assume property`,
`cover property`, `cover sequence` and `restrict property` in a module, interface,
program, checker or procedure accept any clocking event, written in the property,
in a named property, or given by `default clocking`; `default disable iff` applies too.
Sequences take delays and ranges, the repetitions `[*]`, `[->]` and `[=]`, `and`, `or`,
`intersect`, `within`, `throughout` and `first_match`; properties take `not`, `and`, `or`,
`implies`, `iff`, the implications and followed-by operators, `if`/`else`, `case`,
`nexttime`, `always`, `eventually`, the `until` family and `sync_accept_on`/`sync_reject_on`,
with their strong forms; named sequences and properties take arguments.
The clock may be any event control: an edge of a signal or of an expression, a
named event, a clocking block or the end of a sequence, alone or in a list. Operands
may read variables, elements and sizes of arrays, queues and associative arrays, and
call functions that are automatic or keep no value between calls; a `const'` cast gives the current value. `$rose`, `$fell`,
`$stable`, `$changed` and `$past(e, n)` use the property's clock or the inferred
procedural clock unless an explicit clock is given. In 0.7.1,
a history clock can watch a packed signal or fixed range for a change,
`posedge`, `negedge` or `edge`. A change watches the whole range. An edge
uses its low bit. Join terms with `or` or a comma and qualify each with `iff`.
In `$past(d, 1, en, @(posedge a or negedge b))`, `en` gates both terms.
For example, `$past(d, 2, enable, @(posedge clk iff ready))` looks back two
qualifying times. Both `enable` and `ready` must be true at the edge. The data
comes from the start of that time slot. Use pure integral conditions over
static packed values. Events at the same time contribute at most one sample.

With `$past(d, 1, en, @(cb))`, the clocking block publishes its inputs in
Observed before the history tests `en`. A nonblocking update to `en` after
the underlying edge can therefore affect this test. The sample of `d`
still comes from the start of the slot. A statically bound block can
also be one term in a list or supply the clock in `always @(cb)`.

In an `always` or `always_ff` procedure with one event control and no
other blocking timing, a unique eligible edge in the list can supply
the clock (16.14.6). For example, in
`always_ff @(posedge clk or negedge rst_n) if (!rst_n) q <= 0; else q <= $past(d);`
the body tests `rst_n`, so the rising edge of `clk` advances the history.
The order of the events does not matter. When no unique procedural
clock can be inferred, the event of a `default clocking` in scope applies.
If there is no such default, supply the clock explicitly.

Named sequences and properties may declare integral local variables, with or without an
initial value, and take `local input`, `local output` and `local inout` arguments; match items assign them (`(a, x = d)`,
`n += d`, `n++`) and call void functions, tasks that do not wait and system tasks, which run
in Reactive at each end point. `triggered` and `matched` read the end points of a named
sequence, `matched` also those on another clock. Properties can use several clocks,
`accept_on` and `reject_on`, and recursion. [ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.md)
lists what is diagnosed.
Operands use Preponed samples, `disable iff` reads current values, and actions run in
Reactive. The `assertion.*` counters in `--stats=json` report attempts, nonvacuous and
vacuous successes, failures, disabled attempts, and attempts still open at the end. See the [scheduler](spec/SCHEDULER_SPEC.md)
and [clocking subset](notes/clocking-input-1step-proposal.md).

When an `int` formal of a sequence or property receives `int q[$]`, the cast uses the queue sampled at the clock. The queue must contain one element. An empty or longer queue raises a size error when the cast is evaluated. Changing `q[0]` later in that time slot leaves the sample intact. This also works for one-dimensional dynamic arrays and other integral elements as wide as the target.

The assertion control tasks of 20.11 (`$assertcontrol`, `$asserton`, `$assertoff`,
`$assertkill` and the six action tasks) turn assertions and the reports of `unique`,
`unique0` and `priority` off and on, kill pending attempts, and enable or disable pass and
fail actions, selected by assertion type, directive type, levels and a list of scopes or
assertion labels, as [ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.md#assertion-control-p54-approved-2026-12-05)
gives it. A call with an invalid value does nothing and warns.

### Dynamic containers, classes and nets

Copying a class handle shares an object, whereas copying a container value creates
independent elements; the [copying
FAQ](FAQ.md#are-copying-a-class-handle-and-copying-an-array-the-same-operation) explains
the distinction.

Supported dynamic arrays and queues have construction, deep value copies,
indexing, references, explicit waits and eligible assignment/NBA paths.
Queue methods include `size`, `delete`, `insert`, `push_front`, `push_back`,
`pop_front` and `pop_back`; dynamic arrays include `size` and `delete`.
Supported associative arrays accept indexed reads and writes, `num`, `size`, `exists` and `delete`.
Their index can be of any type that has no real numbers: integers, strings, class handles,
events, structures, fixed-size arrays, dynamic arrays, queues and associative arrays, or the
wildcard `[*]`. `foreach` visits the keys in [one fixed order](notes/associative-keys-proposal.md#rules).
The method table below lists traversal and locator methods by receiver.
An unpacked array concatenation such as `{q, 1, a[0:1]}` joins elements and whole
arrays for a fixed-size array, a dynamic array or a queue. A queue or dynamic
array can also be assigned to a fixed-size array. If the number of elements
differs at run time, kirimasim reports an error, leaves the target as it was and
goes on; `--fail-on-error` counts the error.
An assignment pattern can also be the target of an assignment, an output or inout
argument, or the connection of an output port: `'{a, b, c} = arr` gives each
element of `arr` to the variable at its position. Every element needs a bit-stream
type with as many bits as the value it takes.
A cast between bit-stream types takes the bits of a value and groups them anew:
`packet_t'(bytes)` makes a structure from a dynamic array of bytes, and
`bytes_t'(packet)` gives them back. Structures, arrays, queues and strings can be
cast in both directions, and associative arrays can be the source. If the number
of bits does not fit at run time, kirimasim reports an error and ends the run.
`$bits` of such a value gives the number of bits that it has at that moment.
Whole arrays, structures and containers can be copied, compared, passed and
chosen by `?:` wherever they are held, also in objects and behind virtual
interfaces. Two associative arrays are equal when they have the same keys with
equal elements. An array of `byte` takes a string literal from its left element
on: the rest of the elements become 0, and characters that do not fit are dropped.
`%s` prints such an array as text, and `$swrite` and `$sformat` can write to it.
[Implicit observation](notes/implicit-container-execution.md) covers eligible whole static integral containers.
Queue slice writes and some element and sensitivity forms remain unsupported.

Static properties and methods are available without constructing an object.
Each specialization shares its own declared static properties among its instances.
[Class objects](notes/class-source-execution.md) support staged constructors, typed fields,
inheritance, direct and virtual methods, waiting tasks, shallow copies and retained receivers.
Blocking writes can select bits, parts and packed members. You can call container
methods on a fixed array element such as `obj.pool[port]`. An eligible property without
fixed dimensions can be passed to a function by `ref` or `const ref`.
Nonblocking assignments reach integral and real properties, and not strings, handles, containers or structures.
Procedural overrides can coexist with objects if the override and its callees are independent
of object state. See [class property limits](P1_SUPPORT.md#class-static-properties-and-remaining-object-boundary).

A `weak_reference #(T)` finds an object without keeping it: `get()` gives the object, or null
after `clear()` or once a collection has reclaimed it ([rules](notes/weak-reference-proposal.md#rules)).

[Explicitly clocked bodies](notes/class-clocked-execution.md) may use supported
object operations. An `always @(...)` can also wait for a property or an event of an object;
`always_ff` on a property, `iff` conditions of an `always` that read a property, and `@*` cannot.
`@h` on a handle waits until it names another object, or none; `always_ff @(h)` and
`assign idle = h == null;` work too.

Supported nets include ordinary resolved nets, wired nets, pulls and strengths;
gates, UDPs, six directed MOS and six passive switch kinds execute on documented
terminal forms. Eligible same-kind four-state input/output net ports preserve physical strengths
through static bit/part/concat mappings, including fixed-array elements
([scope](notes/array-element-port-execution.md)).
`trireg` nets hold charge, decay and share charge through switches, and `alias`
joins parts, concatenations and arrays of nets bit by bit, as an inout connection
that is not collapsed joins its bits from the least significant end; a net with a
delay of its own takes part in such networks with its undelayed value, and only its
readers see the delayed one ([P6 M5](notes/p6-charge-storage-execution.md)).
Broader port/alias/force forms, unconnected UDP ports and
the remaining specify forms stay limited or unsupported.
[Scalar paths](notes/specify-execution.md), including [simple `if`/`ifnone`](notes/specify-state-execution.md),
execute through the shared scheduler, and so do edge-sensitive paths with a condition,
an `ifnone` beside them, and the `edge` keyword ([P6 M1a](notes/p6-checks-off-execution.md)).
An `ifnone` beside an unconditional simple path for the same input and output is an
error (IEEE 1800-2023 30.4.4.4). Path conditions written with `===` or `!==`, as in
the GF180 cell models, are outside Table 30-1; `-Wno-error=specify-condition-expr`
accepts them. The twelve timing checks of 31.3 and 31.4 run, and report each
violation ([P6 M3](notes/p6-timing-checks-execution.md)); `--timing-checks=off` turns
them off. Their delayed signals are copies of their originals (31.9.4), unless
`--negative-timing-checks=on` gives negative limits of `$setuphold` and `$recrem` their
delays (31.9, [P6 M4](notes/p6-negative-limits-execution.md)). Module paths of every form run ([P6 M1](notes/p6-module-paths-execution.md)):
vector and select terminals, `inout`, interface-port and variable destinations, any drivers
inside the cell, and paths declared twice; so do delays declared on nets (28.16). Pulse
control runs at module path outputs: `PATHPULSE$`, the pulse styles, `showcancelled` and
the options above (30.7, [P6 M2](notes/p6-pulse-control-execution.md)). `$sdf_annotate` reads SDF files
(IEEE 1497-2001) into the delays of module paths, cells and load points and the
limits of timing checks ([P6 M6](notes/p6-sdf-execution.md), SYSTEM_TASKS 16).
Passive paths remain work. The dense 33-input UDP probe passes with [slang `e81bcd25`](notes/slang-e81bcd25-update.md).

## System tasks, functions and methods

This index names implemented families. Argument types and combinations remain
limited by [P1 Support](P1_SUPPORT.md#system-tasks-functions-and-methods) and
[System Tasks](spec/SYSTEM_TASKS.md). A name in a specification alone does not
establish source support.

### Output, formatting and reporting

| Family | Names / behavior |
| --- | --- |
| Immediate console output | `$display`, `$write` |
| Postponed output | `$strobe`, `$monitor`, `$monitoron`, `$monitoroff` |
| File output | `$fdisplay`, `$fwrite`, `$fstrobe`, `$fmonitor` |
| String output | `$swrite`, `$sformat`, `$sformatf`, `$psprintf` (alias of `$sformatf`) |
| Severity | `$fatal`, `$error`, `$warning`, `$info` |
| Execution control | `$finish`, `$stop`, `$exit`, `$stacktrace`, `$system` (with `--allow-system`) |

Display/write/strobe/monitor families support `b`, `o`, `h` suffix variants,
including the file forms and `$swrite`. `$strobe` and `$monitor` arguments
cannot read automatic variables. Runtime string/packed format expressions
are supported in the documented forms.

| Output conversion | Purpose |
| --- | --- |
| `%b`, `%o`, `%h` / `%x`, `%d` | Integral binary, octal, hexadecimal and decimal |
| `%c`, `%s` | Character and string |
| `%e`, `%f`, `%g` | Real formatting |
| `%t` | Time formatted by `$timeformat` |
| `%m`, `%l` | Hierarchical scope and library/cell name |
| `%p`, `%0p` | Supported typed assignment patterns; named or positional records |
| `%v` | Captured strength intervals; non-net integral expressions use Strong formatting |
| `%u`, `%z` | Raw 32-bit words, low word first, native byte order; `%u` clears X/Z |
| `%%` | A literal percent sign |

Widths and supported flags apply as documented. Real precision and flags do
not imply the same flags work on integers. Packed binary destinations retain
NUL bytes; strings omit them. Source `%p`/`%0p` support the [documented typed values](notes/source-pattern-formatting.md)
in constant/runtime formats and eligible postponed calls. [Resolved-strength `%v`](notes/strength-format-execution.md)
preserves supported nets' complete strength intervals. The remaining pattern
handle/storage forms are still unimplemented.

Use `$fatal` to end the simulation at a failed check. With `--fail-on-error`, `$error` lets subsequent checks and `final` run and changes a successful exit to code 1. Warnings alone leave the exit code unchanged.
The argument of `$finish` / `$stop` is a reporting level, not an OS exit code:
0 suppresses their termination reports, 1 is the default, and 2 also requests
counter JSON on stderr. `$exit` terminates the originating program's work;
with no program origin it is ignored.

### File and memory operations

| Family | Names |
| --- | --- |
| Open, close, flush | `$fopen`, `$fclose`, `$fflush` |
| Character/string input | `$fgetc`, `$ungetc`, `$fgets` |
| Scanning | `$fscanf`, `$sscanf` |
| Binary input | `$fread` |
| Position and status | `$ftell`, `$fseek`, `$rewind`, `$feof`, `$ferror` |
| Memory files | `$readmemb`, `$readmemh`, `$writememb`, `$writememh`; also for dynamic arrays, queues, associative arrays with an integral index, and a row or slice of an array |

File descriptors include supported standard-input/output forms. Relative
filenames use the process's working directory. Append-mode output goes to
the end of the file even after a seek; seekable-file positions track the
written data. Memory operations support documented fixed integral memories,
multidimensional forms and ref forwarding; the
memory file tasks also take dynamic arrays, queues and associative arrays, while
`$fread` takes fixed memories only.

Scanning supports documented integer/string/real conversions, widths,
assignment suppression and raw `%u` / `%z` words. `%t` reads a time in
the unit of `$timeformat`, `%v` a net strength, and `%m` gives the scope of the
caller. `$fread` has distinct integral-target and memory-target
rules for counts, indexing and copyback; use the detailed task reference
before relying on a partial read or an effectful destination.

### Queries, mathematics and random values

| Family | Names |
| --- | --- |
| Time | `$time`, `$stime`, `$realtime`, `$timeunit`, `$timeprecision`, `$timeformat`, `$printtimescale` |
| Conversions | `$signed`, `$unsigned`, `$rtoi`, `$itor`, `$realtobits`, `$bitstoreal`, `$shortrealtobits`, `$bitstoshortreal` |
| Types and dimensions | `$bits`, `$typename`, `$isunbounded`, `$dimensions`, `$unpacked_dimensions`, `$left`, `$right`, `$low`, `$high`, `$increment`, `$size` |
| Bit properties | `$countbits`, `$countones`, `$onehot`, `$onehot0`, `$isunknown` |
| Integer math | `$clog2` |
| Real math | `$ln`, `$log10`, `$exp`, `$sqrt`, `$pow`, `$floor`, `$ceil`, `$sin`, `$cos`, `$tan`, `$asin`, `$acos`, `$atan`, `$atan2`, `$hypot`, `$sinh`, `$cosh`, `$tanh`, `$asinh`, `$acosh`, `$atanh` |
| Legacy random | `$random`, `$dist_uniform`, `$dist_normal`, `$dist_exponential`, `$dist_poisson`, `$dist_chi_square`, `$dist_t`, `$dist_erlang` |
| Process random | `$urandom`, `$urandom_range`, `randcase`, `randsequence`, `shuffle`; CLI default seed from `--seed` |
| Runtime arguments | `$test$plusargs`, `$value$plusargs` |

Queries apply to supported types/dimensions. Real/integer conversion rounding,
unknown bits, wide operands and random distribution ranges have specific rules;
they are not interchangeable casts or host-library calls.

### Built-in methods

| Receiver | Implemented method subset |
| --- | --- |
| String | `len`, `getc`, `putc`, `toupper`, `tolower`, `compare`, `icompare`, `substr`, `atoi`, `atohex`, `atooct`, `atobin`, `atoreal`, `itoa`, `hextoa`, `octtoa`, `bintoa`, `realtoa`; character indexing |
| Enum | `first`, `last`, `num`, `name`, `next`, `prev` |
| Dynamic array / queue | The construction, sizing and mutation subset described above |
| Supported fixed array / dynamic array / queue / associative array | `sum`, `product`, `and`, `or`, `xor`, `min`, `max`, `map`, with supported `with` expressions |
| Supported fixed array / dynamic array / queue / associative array | `find`, `find_index`, `find_first`, `find_first_index`, `find_last`, `find_last_index`, `unique`, `unique_index` |
| Supported fixed array / dynamic array / queue | `reverse`, `shuffle`, `sort`, `rsort` |
| The iterator of a `with` clause | `index`, the index of the element: the declared index, the position, or the key (7.12.4) |
| Supported associative array | `num`, `size`, `exists`, `delete`, `first`, `last`, `next`, `prev` |
| Named event | `.triggered`, the documented trigger/wait forms and `wait_order`. An event variable holds a reference to an event or `null`: assignment, `==`, `!=`, conditions, arguments and returned values use the reference |

Ordering is stable for supported keys and does not accept every effectful or
unverified-pure key function. Min/max return a separate queue with at most one
original element. An empty receiver gives an empty result. The [array methods](spec/VALUE_SEMANTICS.md#79-runtime-array-methods-approved-2026-10-25)
visit an associative array in the order of its keys, and a method that returns a value uses the
array as it was when the call started. `shuffle` draws from the random number
generator of the calling process, like `$urandom`.

## Waveform reference

VCD control tasks are `$dumpfile`, `$dumpvars`, `$dumpoff`, `$dumpon`,
`$dumpall`, `$dumplimit` and `$dumpflush`. `$dumpvars(0, scope)` selects that
scope and its descendants. CLI `--wave` sets the file and initial selection;
design `$dumpfile` / `$dumpvars` calls then warn and are ignored, while the
other controls still act.

Supported static nets and variables are recorded with four-state values.
By default, the settled value at a time-slot boundary is recorded;
`--wave-glitches` also records intermediate transitions. Files are flushed
and closed at termination, including cut-short runs and final procedures.

Unpacked arrays, automatic variables and dynamic data such as strings and
queues are omitted. Supported static interface/program signals are emitted
under VCD module scopes.
FST uses the same static selection, aliases, timing and controls. It stores
full-width four-state values and binary-double reals; glitch mode preserves
same-time changes and event occurrences. Its `$dumplimit` is a soft
compressed-block limit, including possible overshoot by hierarchy, a block and
finalization; zero disables it. `$dumpflush` requests a flush, with a readable
file guaranteed after close. Without `--wave`, source filenames ending in
`.fst` still produce VCD. Viewer interoperability and performance remain
unconfirmed ([evidence](notes/fst-execution.md)).
`$dumpports` and its control tasks write extended VCD files of the ports of
instances, whatever `--wave` says. Failure to open a dump file produces
a warning and does not itself fail simulation; verify that the file exists.
Output paths are relative to the working directory and an existing file is
overwritten when dumping begins. See [Waveform](spec/WAVEFORM.md).

## Output, diagnostics and statistics

| Destination | Content |
| --- | --- |
| stdout | Design output directed to stdout; SIR with `--dump-sir`; final counter line with `--stats=json` |
| stderr | Version/seed/argument banner for normal simulation, diagnostics, severity reports and termination reports |
| Named files | File-task output and waveform data |

Typical positioned diagnostics identify a file, line and column. Unsupported
source constructs normally produce a positioned `error: unsupported:` and
exit 2. Warnings alone are not proof that every requested output was created.

`--stats=json` appends one JSON object as the last stdout line, after inserting
a newline if necessary. Earlier design or SIR output remains, so the whole
stream is not a JSON document. Ordinary counters are unsigned counts;
`sim.end_reason` is a string. Available keys depend on the execution mode.

| Counter family | Interpretation |
| --- | --- |
| `front.*` | Frontend activity and diagnostics; inspect keys for the current mode |
| `sir.*` | Lowered design size, including slots, processes, blocks and instructions |
| `sched.events.<region>`, `sched.time_slots` | Executed events by region and time slots |
| `proc.*` | Process creation, completion, wakeups and retained records |
| `slot.*`, `nba.*`, `wait.*`, `vm.instrs` | Value updates, pending updates, subscriptions and interpreted instructions |
| `sim.end_time`, `sim.end_reason` | End time in global-precision ticks and termination reason |

These are operation counts, not CPU time, elapsed seconds or RSS. Preserve
the source revision, options and seed when comparing them. The detailed
counter contract is in [Performance](spec/PERFORMANCE.md).

## Termination and exit codes

| Code | Reason / interpretation |
| --- | --- |
| `0` | `finish`, `quiescent`, normal `stop`, successful inspection, or `time_limit` with `--max-time-ok` |
| `1` | `fatal`, `stop` with `--stop=error`, or an otherwise successful run with `--fail-on-error` and one or more `$error` reports |
| `2` | Invalid input/CLI, unsupported source or a design runtime error |
| `3` | Internal compiler/runtime failure, including a verifier failure |
| `4` | `time_limit` or `wall_time_limit` |
| `5` | `zero_time_limit` |
| `6` | `resource_limit`, including call/stack and runtime-child limits |
| `130` | SIGINT interruption |

An empty event queue ends as `quiescent`. Supported orderly simulation endings
run `final` procedures; those procedures cannot wait. Compilation/input failures
and abrupt process termination do not provide that simulation cleanup guarantee.

During simulation, a first SIGINT requests an orderly stop at a safe point;
a second ends the process immediately. During compilation, SIGINT has the
operating system's ordinary behavior. Reason names and OS exit codes are
different interfaces: `--max-time-ok` changes the code, not `sim.end_reason`.

## Unimplemented interfaces

An interface can have an approved specification before it is available in the
executable; see [document states](FAQ.md#document-states) when following a specification
link.

The following are not accepted public driver options at this revision, even
when present in detailed plans or supported by standalone slang:

- Specified but unfinished options: `--log`, `--diag-format=json`.
- Unlisted frontend aliases such as `-U` are not enabled.
- Compiled-model subcommands `build` and `run <model>` are planned
  interfaces, not current subcommands.

Passive module paths and the forms that the [P16 exit record](notes/p16-exit.md) lists
remain unsupported, and kirimasim reports them as unsupported. The command below compares clock and reset behavior, synchronization callbacks, parameters, memory and force/release with Icarus 13.0 through cocotb 2.1.0. Required Icarus-supported
mechanisms still belong to P1 under [P1 Scope](spec/P1_SCOPE.md); phase labels
do not remove those requirements. Full IEEE/Icarus feature equivalence remains
unconfirmed; the [remaining inventory](P1_SUPPORT.md#remaining-work-and-scope)
and [exit-criteria audit](history/P1_CRITERIA_GAPS_2026-10-28.md) give the dated evidence.

Select the Python environment containing cocotb 2.1.0 and the two executables from Icarus 13.0.

```sh
python3 tools/run_cocotb_checks.py --kirimasim build/release/src/driver/kirimasim \
  --python .venv/bin/python --iverilog /path/to/iverilog --vvp /path/to/vvp --json cocotb.json
```

## Functional coverage

Call `sample()` to count integral and real bins and crosses of coverpoints. An integral point without explicit bins uses up to 64 bins by default, or one per enumerator for an enum. `get_inst_coverage(n, total)` returns the instance percentage and writes covered and defined bin counts. With the default unmerged calculation, `group_type::get_coverage(n, total)` returns a weighted mean across instances and adds their counts.

With `type_option.merge_instances=1`, add the hits from each instance of the same type before comparing each bin with its threshold. For example, if two instances each hit a bin once and the threshold is two, the bin is covered in the type score. Set `option.get_inst_coverage=1` to obtain individual instance scores. Module, interface and embedded class covergroups accept explicit samples, including arguments declared by `with function sample`. A group can also sample on an event, and each occurrence samples the values of its instant, including several in the same simulation time.

Integral `wildcard bins` accept either known bit at an X, Z or ? pattern position. A sample containing X or Z misses the wildcard bin. Values in `ignore_bins` and `illegal_bins` are removed from regular bins and their crosses. When an enabled sample matches an illegal bin, the simulator reports its name and exits with code 2 before updating any counter for the sample.

A bin may be `default`, which counts known values that no other bin of the point declares, or an array of them; take its values from a `with` clause or a set expression, both evaluated at elaboration; read an `iff` condition when sampled; or name a value with X or Z, which matches only the same bits. Transition bins count sequences of samples joined by `=>`, with `[*m:n]`, `[->m:n]` and `[=m:n]` repetitions, alternatives, bin arrays of transitions, transition `ignore_bins` and `illegal_bins`, and `default sequence`. A transition does not continue across `stop()`, and a sample that the point's `iff` rejects leaves it as it was. Default bins and `default sequence` stay out of the percentages; the coverage file lists them as `coverpoint-default-bin` rows. Default and transition bins need a coverpoint of at most 64 bits. A bin value that the coverpoint's type cannot hold takes no part, with a warning ending in "(19.5.7)": a negative value on an unsigned point, a value that the type would change, or a value with X or Z on a two-state point. A range keeps only the values that the type holds, and `$` as a bound stands for the type's lowest or highest value.

A cross may take any number of coverpoints or variables and declare bins of its own: `bins b = binsof(cp) intersect {[0:3]} && binsof(cq.hi);`, with `!`, `||`, a `with (expression)` clause over the values of the points, optionally `matches n` or `matches $`, or a queue of value tuples. `ignore_bins` of a cross removes its tuples from every bin of the cross, and `illegal_bins` also stops the run when a sample hits them. Every tuple that no bin of the cross chooses keeps an automatic bin; the cross's own bins come first. kirimasim computes these bins when it lays out the cross, so `with` clauses and queues read only constants, constants of the enclosing object and constructor arguments, and a cross with bins of its own has at most 1,048,576 tuples.

A covergroup may sample on any event control, as `covergroup cg @(posedge clk iff en or done);`: edges of expressions, `iff`, `or`, named events or a clocking block. It samples at the instant the event occurs, as if the process that made it called `sample()`. A covergroup may take `input` and `ref` arguments, as `covergroup cg(ref int v, input int lo);`: coverpoints and guards read any of them, and bins, `with` clauses and set expressions read `input` arguments whose actuals are constant, each construction laying out its own bins. `start()` and `stop()` apply to a point or cross as well as the group, and `set_inst_name()` names the instance. The options of 19.7 (`weight`, `goal`, `at_least`, `comment`, `name`, `auto_bin_max`, `detect_overlap`, `cross_num_print_missing`, `cross_retain_auto_bins`, `per_instance` and `get_inst_coverage`) are read and written per instance, as `g.option.at_least = 2;` or `g.cp.option.weight = 0;`, and the type options `weight`, `goal`, `comment` and `merge_instances` as `cg::cp::type_option.weight`. `detect_overlap = 1` warns about value bins that share values. The coverage file keeps the current `at_least` and `weight` of each instance, and `name`, `goal`, `comment` and `cross_num_print_missing` when they differ from their defaults. A covergroup may also sample where a named block, a task, a function or a method begins or ends, as `covergroup cg @@(begin run or end run);`. With `type_option.strobe = 1` a clocking event takes one sample at the end of the time step, and with `type_option.distribute_first = 1` the values of a fixed array of bins are shared out before its `with` clause. In a class, `covergroup extends g;` extends a covergroup of a base class.

`$get_coverage()` returns the overall coverage of the covergroup declarations that have instances, weighted by their `type_option.weight`. `$set_coverage_db_name("file.json")` names the coverage file when `--coverage` is not given: the last name given wins, and an empty name writes none. The coverage file also records each concurrent `cover property` and `cover sequence` statement in its `directives` array, with its attempts and its successes and vacuous successes, or its matches. `$load_coverage_db("file.json")` adds the covergroup counts of a coverage file, which an earlier run or `tools/merge_coverage.py` has written for the same design, to those of the run: later queries and the file that the run writes include them.

Combine files for the same design with `python3 tools/merge_coverage.py -o total.json run1.json run2.json`. The command adds the hits of corresponding bins and the counts of corresponding cover statements, then calculates each instance's percentage using bin thresholds and coverpoint and cross weights. [Coverage specification](spec/ASSERTION_COVERAGE_SPEC.md)

## Command examples

Run from the repository root after a development build. The supplied example
has 1 ns units and 1 ps precision. Full setup is in the [User Manual](USER_MANUAL.md).

### Includes, macros, libraries and runtime arguments

```sh
build/dev/src/driver/kirimasim --top=tb \
  -Idocs/examples/user_manual/include -DCOUNTER_WIDTH=8 \
  -y docs/examples/user_manual docs/examples/user_manual/tb.sv +cycles=6
```

The header is `width=8 cycles=6`; samples run from `t=20 ns q=1` through
`t=70 ns q=6`, exit 0. `counter.sv` is resolved through the library path.

### Frontend-only checking

```sh
build/dev/src/driver/kirimasim parse --top=tb \
  -f docs/examples/user_manual/files.f
```

Success returns 0 with no design output.

### Verified SIR output

```sh
build/dev/src/driver/kirimasim --dump-sir --top=tb \
  -f docs/examples/user_manual/files.f > counter.sir
```

This creates a diagnostic SIR dump, not a reusable executable.

### Time limit and machine-readable counters

```sh
build/dev/src/driver/kirimasim --max-time=25ns --max-time-ok --stats=json \
  --top=tb -f docs/examples/user_manual/files.f > bounded.out 2> bounded.log
```

The exit code is 0; the final JSON line has `sim.end_reason` equal to
`time_limit` and `sim.end_time` equal to `25000` ticks. Earlier stdout contains
the design header and the 20 ns sample.

### Scope-filtered waveform

```sh
build/dev/src/driver/kirimasim --wave=counter.vcd '--wave-scope=tb.dut' \
  --wave-glitches --top=tb -f docs/examples/user_manual/files.f
```

This selects the counter instance's eligible signals. Quote the full option
when using a wildcard, for example `'--wave-scope=tb.dut*'`.

## Sources and related documents

- [User Manual](USER_MANUAL.md): building, guided examples and troubleshooting.
- [P1 Support](P1_SUPPORT.md) and [P1 Features](P1_FEATURES.md): implemented
  source forms, restrictions and runnable examples.
- [CLI](spec/CLI.md), [Value Semantics](spec/VALUE_SEMANTICS.md),
  [Scheduler](spec/SCHEDULER_SPEC.md), [System Tasks](spec/SYSTEM_TASKS.md),
  [Waveform](spec/WAVEFORM.md), [Performance](spec/PERFORMANCE.md): detailed
  contracts, including explicitly planned sections.
- [Driver](../src/driver/main.cpp): accepted argument forms, defaults and exits;
  [common-input CLI tests](../tests/cli/run_common_input_tests.py) and
  [general CLI tests](../tests/cli/run_cli_tests.py): independent checks.

When reporting an issue, include the exact `--version`, command, working-directory
layout, self-written minimal source, expected/actual output, stderr and exit
status. Record timescales and seeds where relevant. Use the repository's Issue
forms and omit private designs, standard text and commercial-simulator output.
