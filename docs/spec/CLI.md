# CLI: the command line

[日本語](CLI.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** This contract includes interfaces at different implementation
stages, so use the [Reference Manual](../REFERENCE_MANUAL.md#command-line-options) to
choose options accepted by the current driver.


**FST amendment (approved 2026-11-03):** [FST contract sections 1–8](../notes/fst-p1-proposal.md) define the `.fst` form in 2.2, including its native backend and separate CLI expectation migration. Native output and the separately approved one-case migration now have [execution evidence](../notes/fst-execution.md).

**Revision (2026-11-26):** P3–P7 roadmap update; old P4→P5 and old P5→P6 ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-29):** `--fail-on-error` (2.2), `--result` (2.3) and the result file (2.8) are added, the row of code 1 in 5 names the option, and the item on its name is removed from 6 (approved; [P10 M1 proposal](../notes/p10-m1-proposal.md)).

Priority: P1. Status: **approved (2026-10-15)**. On 2026-10-16 the form of `--max-time` and how it stops a run (2.5) and how times are written in the line of the reason for ending (4) were added (approved). The same day, the defaults of the limits on runs that do not advance time (2.6) and slang's language version (2.1) were added (approved). On 2026-10-18, code 2 was made to cover run-time errors of the design (5; approved). The same day, the example of the version line in 4 was made the present form, without the seed (approved). On 2026-10-19, `--max-slot-events` was added to the limits of 2.6 (approved). The same day, the limits on resources (2.2, 2.7) and exit code 6 (5) were added (approved). The same day, the limit on wall-clock time was added to 2.2, 2.7 and 5 (approved). The same day, `--stop` was added to 2.2 and 5 (approved). The same day, `--race-nba` was added to the options of P2 and later (2.3; approved). The same day, `--init-values`, `--cond-x` and `--bounds-check` were added to 2.2, and the line `--init-values` writes to 4 (approved). The same day, `--autoflush` was added to 2.2 (approved). The same day, `--mintypmax`, `--report-pulses` and `--wave-glitches` were added to 2.2 (approved). The same day, `--randomize-fail` and `--assert-incomplete` were added to the options of P2 and later (2.3; approved). The same day, the last process and the latest events in the report of a limit (2.6), and a scheme of names for diagnostics (6), were added (approved). The same day, 6 was made to point to the list of names in UNSPECIFIED_BEHAVIOR.md 7.3 (approved). The same day, slang's limits on elaboration were added to 2.1 (approved). The same day, the top taken from a config in the sources was added to 2.1 (approved). On 2026-10-21, `--seed` was set by SYSTEM_TASKS.md 13, and the seed was added to the version line (2.2, 4; approved). The same day, the stop before the stack runs out was added to 2.7 (approved). The design specification's draft of the "external interface" was arranged by implementation stage, and the points it left open (where output goes, `--dump-sir`, plusargs) were added.

This document sets the form of kirimasim's command line, its options, its exit codes, and the form of the messages kirimasim itself gives. The reasons for ending and the meaning of the codes follow SCHEDULER_SPEC.md 16, and the output of system tasks follows SYSTEM_TASKS.md.

## 1. Form of the command

```text
kirimasim [options] <file>... [+plusarg]...     compile and run (the default)
kirimasim parse [options] <file>...            only parse and elaborate
kirimasim inspect [options] <file>...          inspect an elaborated design
kirimasim --version | --help
```

- Without a subcommand, kirimasim compiles and runs.
- `parse` stays as it has been since P0 (the test suite's P0 checks use it).
- `build` and `run <model>` remain planned. To reuse generated code, use `--tier=native` with the native cache.
- `lib-create`, which makes a DPI library, shipped in 0.6.1 as part of P6 (the design specification's "external interface"; approved on 2026-12-06 as proposal C of [P6 embedding M0](../notes/p6-embedding-m0.md)). It writes the header and the two libraries with `--tier=vm` and `--tier=native` (embedding M1), and the wrapper `<name>.sv` (M2; the matrix of LIB_EXPORT_SPEC 7 runs with kirimasim as the host, and with Verilator 5.054 in M3), and keeps the waveform options for the dumps of its instances (M4):

```text
kirimasim lib-create [options] --top=<name> --out-dir=<dir> <file>...
```

- `lib-create` compiles one top module as a direct run does, checks it against LIB_EXPORT_SPEC 2, and writes `<dir>/<name>.sv`, `<dir>/<name>.h`, `<dir>/lib<name>.so` on Linux or `<dir>/lib<name>.dylib` on macOS, and `<dir>/lib<name>.a`.
- It takes the input options of 2.1, `--state`, `--tier=vm|native`, `--seed`, `--wave`, `--wave-scope`, `--wave-glitches`, and `--lib-name=<name>` (the top's name by default). The other options of 2.2 are not accepted, as there is no run. The library keeps the waveform options, and each instance dumps by them to a file of its own (WAVEFORM.md 8; added 2026-12-07, approved).
- The library runs as a direct run of its design without the options of a run other than the waveform options: the limits of 2.6 keep their defaults, and with `--tier=native` the library holds the generated code that a direct run with `--tier=native` would load; what is not generated runs on the VM, as in a direct run.
- Exit codes are those of a compile (section 5): 0 when the files are written, 2 for an error in the design or a construct that LIB_EXPORT_SPEC 2 refuses, with its position.
- A SystemVerilog host compiles `<name>.sv` in place of the top's sources and loads the shared library as a DPI-C library; kirimasim as the host takes it with `-sv_lib <dir>/lib<name>` (LIB_EXPORT_SPEC 3).
- The libraries hold kirimasim's own code, so `lib-create` builds them with the C and C++ compilers that built kirimasim, and with its flags that choose the C++ runtime and the sanitizers; it does not take `--cxx`. A program that links `lib<name>.a` links the C++ runtime, zlib and bzip2 as well.

For a simulation from source or saved SIR, `--run-args` ends simulator and frontend option processing. Put design inputs before it. Every subsequent token is application data, including tokens beginning with a dash. A token beginning with `+` is available to the plusarg system functions with its original spelling. VPI command-line information contains the original invocation in order, including the delimiter. The usual diagnostics for an unknown option still apply before the delimiter. IEEE 1800-2023 clauses 21.6 and 38.17 (application-specific command-line information).

## 2. Options

"Stage" is the order of implementation within P1 (M3a, M4, M7 and so on). Before its stage an option is not accepted (it is an error, as an unknown option).

### 2.1 Input (passed to slang as it is)

- **Common input spellings (approved 2026-10-29):** the user approved the
  [common-input amendment](../notes/cli-common-input-options-proposal.md).
  `-I` and `-D` supplement the existing plus forms; attached `-y` supplements
  the already specified library search. The exact rules below apply to both
  compile-and-run and `parse`.
- **Language version (approved 2026-10-16):** kirimasim always runs slang with the IEEE 1800-2023 version (slang's `--std=1800-2023`). slang's default is 1800-2017, which in places differs from the 2023 edition of the standard, for example by truncating an unsized decimal literal wider than 32 bits to 32 bits (5.7.1; checked with slang v12.0). There is no option to choose the version (CLAUDE.md: "no hidden knobs").

| Option | Meaning | Stage |
| --- | --- | --- |
| `-f <file>` | Read a list of files. A path may hold `*`, `?` and `...`, here and on the command line; its files come in the order of their names on every host (amended 2026-12-28, #449) | M3a |
| `+incdir+<dir>`, `+define+<name>[=<value>]` | Include directories and macro definitions | M3a |
| `-I<dir>`, `-I <dir>` | Add an include search directory, in user-specified order, including when mixed with `+incdir+`. `` `include "file" `` searches the working directory first, then these directories, and last, as an extension, the directory of the file that includes it (22.4; UNSPECIFIED_BEHAVIOR.md N14; the order added 2026-12-28 under the maintainer's standing approval, #459) | M3a |
| `--isystem=<dir>`, `--isystem <dir>` | A directory with files that the language standard defines (22.4): `` `include <file> `` searches only these, in the order given, and `` `include "file" `` does not search them. There is none by default, so that every `` `include <file> `` is an error (added 2026-12-28 under the maintainer's standing approval, #233) | — |
| `--keywords=<version>[+<pattern>[,<pattern>]...]` | The set of keywords (22.14) that a file has where no `` `begin_keywords `` is in force: `1364-1995`, `1364-2001`, `1364-2001-noconfig`, `1364-2005`, `1800-2005`, `1800-2009`, `1800-2012`, `1800-2017` or `1800-2023`, the default. It changes the keywords and nothing else of the language, as the directive does. With patterns only for the files that match one: `*`, `?` and `...` as in `-f`, a name without a directory for a file anywhere, as `*.v`, and any other from the working directory. An included file goes by its own name. The option may be given several times, and the first that matches a file holds (added 2026-12-28 under the maintainer's standing approval, #233) | — |
| `-D<name>[=<value>]`, `-D <name>[=<value>]` | Define a macro; omitted value means `1`, explicit empty value stays empty | M3a |
| `-G<name>=<value>`, `-G <name>=<value>` | Override a parameter of every top module that has it. The value is a constant expression; a string keeps its quotes. A name that no top module has, a `localparam`, a type parameter, a path or a repeated name is an error (exit 2) (approved 2026-12-24, [proposal](../notes/parameter-override-proposal.md)) | — |
| `--top=<name>` | The top module, or a config (`<name>:config` names a config that has the name of a module too). May be given more than once. A config that another config uses (`use <cell>:config`, 33.4.2) configures only a part of the design below its user; the other configs of the sources are the top configs (amended 2026-11-14, approved). `--top=<module>` takes the top config whose design statement names that module, when exactly one does, as putting a config among the sources gives it (33.5.4); when two or more do, an error at the second asks for `--top=<config>:config`; when none does, the module alone (amended 2026-11-14, approved). Without it: when the sources hold one top config, that config, whose design statement names the top cells (33.5.4; added 2026-10-19, approved); when they hold more than one, an error at the second asks for `--top`; otherwise slang chooses (the modules no other module refers to). Configs in files read as libraries are not counted. `--top <name>`, as two arguments, means the same (added 2026-11-11, approved: the driver, the manuals and a test already had it) | M3a |
| `-y<dir>`, `-y <dir>`, `+libext+<ext>`, `--libdir=<dir>` | Library search | M7 |
| `--libmap=<file>`, `--libmap <file>` | A library map file (33.3); may be given more than once, and the maps are read in the given order ("Library maps" below) (approved 2026-12-28, #231) | — |
| `-L<library>`, `-L <library>` | A library to search before the others, in the given order, when no config chooses the cells (33.8.1; "Library maps" below) (approved 2026-12-28, #231) | — |
| `--vpi=<file>` | Explicit shared-library path; repeatable, loaded in order under the [approved VPI contract](../notes/vpi-p1-proposal.md) | M7 |
| `--vpi-default=<edition>` | Compatibility mode for unversioned VPI calls. Specify at most once. Accepts `1364v1995`, `1364v2001`, `1364v2005`, `1800v2005`, `1800v2009`, `1800v2012`, `1800v2017` and `1800v2023` (default). An unknown or empty edition or a repeated option is an input error ([VPI_SPEC](VPI_SPEC.md), 36.12.2.2) | P5 |
| `--vpi-delays` | Lets `vpi_put_delays` write the delays of input and inout ports, of paths between modules, and of primitives ([VPI_SPEC](VPI_SPEC.md#delays)). The ports get delays of their own, 0 at first, and each primitive that can take delays gets a table for them. The simulation of such nets and primitives is slower. A design that calls `$sdf_annotate` has both without the option. Off by default (approved 2026-12-24, [proposal](../notes/vpi-running-objects-proposal.md); primitives 2026-12-25, [proposal](../notes/vpi-values-proposal.md)) | P5 V7, V8 |
| `-W<name>` | slang's warnings | M7 |
| `--compat=default\|vcs\|all` | The pinned slang compatibility profile, described below | M7 |
| `--max-hierarchy-depth=<n>`, `--max-generate-steps=<n>`, `--max-constexpr-depth=<n>`, `--max-constexpr-steps=<n>` | slang's limits on elaboration: the depth of the instance hierarchy, the steps of generate blocks, and the depth and the steps of constant evaluation. The defaults are slang's (UNSPECIFIED_BEHAVIOR.md 6.1, A11 and A12; approved 2026-10-19) | M7 |
| `--error-limit=<n>` | The number of errors slang reports before it stops with "too many errors"; that message names this option. The default is slang's, 20; 0 means no limit. The number is read by slang, which rejects one that is not a nonnegative integer (exit 2) (added 2026-11-13, approved) | M3a |
| `--single-unit` | Every file of the command line, in the order given, makes one compilation unit (3.12.1): a declaration or a macro outside every design element in one file is visible in the files after it. Without it each file is a compilation unit of its own, slang's default. Which of the two the standard makes the default is not confirmed (added 2026-11-13, approved) | M3a |
| `--timescale=<unit>/<precision>` | The default for files with no timescale (SCHEDULER_SPEC.md 1) | M4 |

kirimasim's default makes four of slang's errors warnings, because the standard allows the code they
reject: `index-oob` (7.4.5), `range-oob` (11.5.1; added 2026-11-12, approved), `string-int-concat`
(11.4.12.2) and `string-in-constraint` (18.3). `-Werror=<name>` makes one an error again (approved
2026-11-07). Under 1800-2023 clause 18.3, a string subexpression without random variables
produces no such warning. The warning controls still apply to a string-valued function call
whose argument is a random variable.

It also makes one of slang's warnings an error, because the standard forbids the code it reports, as
it does `constraint-solve-cycle` (18.5.9): `unsized-concat` (11.4.12: an unsized constant number,
`'0`, `'1`, `'x` and `'z` among them (5.7.1), is not allowed in a concatenation; VALUE_SEMANTICS.md
7.1). Likewise `negative-timing-limit` (Tables 31-1, 31-2, 31-4, 31-5 and 31-7 to 31-11: the limits
of `$setup`, `$hold`, `$removal`, `$recovery`, `$skew`, `$timeskew`, `$fullskew`, `$width` and
`$period`, and the threshold of `$width`, are non-negative constant expressions; added 2026-12-16,
approved; #200). `-Wno-error=negative-timing-limit` makes it a warning again, and the limit is then
used as 0 (UNSPECIFIED_BEHAVIOR.md O11). Likewise `invalid-clocking-delay` (14.3: a clocking skew is a
time literal or a constant expression that evaluates to a non-negative integer; 14.11: so is a cycle
delay), and `isunbounded-param-arg`, which slang leaves off and kirimasim turns on (20.6.3: the
argument of `$isunbounded` is a parameter name); added 2026-12-16, approved; #82, #195. Likewise
`format-multibit-strength` (21.2.1.4: each `%v` of a literal format takes a scalar reference;
SYSTEM_TASKS.md 3.10; added 2026-12-16, approved; #121), with which the vector extension of
SYSTEM_TASKS.md 3.10 applies. Likewise `explicit-static` (6.21: a variable declared with an
initializer in a static task, function or procedural block, where it could be declared automatic,
needs the keyword `static`; added 2026-12-16, approved; #82). Likewise `nonstandard-randomize` (18.12: the arguments of `std::randomize` are names of variables, and an element select or a member access is not one; step T).
`-Wno-error=<name>` makes each a
warning again. It turns on `unused-result`, which slang leaves off, because 13.4.1 asks for a warning when a
nonvoid function is called as a statement without a cast to `void`; this covers built-in methods
such as `pop_front` and `randomize`, and system functions. `-Wno-error=unsized-concat` and
`-Wno-unused-result` undo these (added 2026-12-15, approved). It drops slang's error for an `always`
procedure with no timing control, which has no option name: 9.2.2.1 describes such a procedure
without forbidding it, and UNSPECIFIED_BEHAVIOR.md A2 runs it (added 2026-12-15, approved; #130).
It turns off slang's `coverage-bin-value` warnings, which slang gives since the pin `ee345d42` for
the bin values of 19.5.7 b): kirimasim gives its own warning for each of those values, with what the
value does under UNSPECIFIED_BEHAVIOR.md L12. A value that the coverpoint type does not hold takes
no part, where slang's text says that it becomes another value, and an x or z digit written in a
bin that is not a wildcard bin matches by case equality without a warning (19.5.4).
`-Wcoverage-bin-value` turns them on again (added 2026-12-15, approved).
It turns off slang's `edge-path-no-data-source`, which slang makes an error since the pin
`ee345d42`: in 1800-2023, Syntax 30-4 (A.7.2) gives each edge-sensitive path a form without a data
source expression, and 30.4.3 calls that expression optional. `-Wedge-path-no-data-source` turns it
on again (added 2026-12-15, approved).

The existing compatibility delegation is implemented through the pinned slang
profiles. Omitted/`default` preserves strict defaults; `vcs` and `all` select
that revision's compilation and analysis flags and diagnostic baselines.
With either profile, kirimasim leaves `explicit-static` (6.21) at warning
severity and accepts a string literal as the first argument of a run-time
`$fatal` (SYSTEM_TASKS.md 10.1). Explicit warning options take precedence,
including `-Werror=explicit-static` and `-Werror=finish-num`. The final
profile after command-file expansion controls both extensions.
The [current pin inventory](../measurements/2026-12-18/compatibility-93c005b9-profiles.json)
includes dynamic-array writer relaxation in `vcs` and `all`; executable driver
reanalysis clears it under the existing source-writer restrictions. Since the pin
`ee345d42`, `vcs` and `all` also accept assignments between unpacked arrays whose
elements differ only in being two-state or four-state, converted element by
element, and a space between the grave accent and the name of a directive.
[Mode details](../notes/compatibility-execution.md) enumerate the relaxations,
including `vcs` include-directory-first lookup and later macro-continuation
whitespace handling; `all` does not enable those two defaults. For repeated `--compat` options, the last occurrence wins
with each command file expanded at its `-f` position. Empty or unknown names
are input errors even when followed by a valid mode. No language-version switch is added. Frontend acceptance does
not remove executable SIR restrictions: conflicting source drivers hidden by
relaxed diagnostics receive a position-bearing compile error (2); actual SIR
verifier failures retain internal-error classification (3).

The table above gives the order in which `-I` directories are searched
(amended 2026-12-28 under the maintainer's standing approval, #459: before,
the directory of the including file came first). `-I` does not add
module-library search directories. `-y` / `--libdir` use slang's library
resolver and the existing `+libext+` policy; they do not add include search
directories. Repeated directories preserve their user-specified order.

**Library maps (approved 2026-12-28, #231).** A map file holds `library`
declarations, `include` statements and configs (33.3.1, 33.3.2). Nothing is
read without `--libmap`, not even a `lib.map` in the working directory.

- The files that a `library` declaration names are read and belong to the
  library. They need not be on the command line; a file that is there too is
  read once, and its modules may be tops. A file that no map names belongs to
  `work`.
- Each file of a library is a compilation unit of its own, also with
  `--single-unit`, so directives do not pass between them (3.12.1), and a
  design with a `` `timescale `` in some files only needs `--timescale`.
- Paths are relative to the map that holds them. `*` and `?` match within a
  name, `...` any directories, and a trailing `/` every file of a directory;
  `$NAME` is replaced from the environment. The files of a wildcard come in the
  order of their names. A file name counts before a wildcard, and a wildcard
  before a directory; a file that two libraries name at one of these ranks is
  an error (33.3.1.1), as is a file name without a file.
- An instance takes its cell from the first library that has it: the libraries
  of `-L` in their order, then the others in the order of their declarations,
  then `work` (33.6.1; UNSPECIFIED_BEHAVIOR.md N13). With a config the order
  comes from the config, and `-L` has no effect. A name after `-L` to which no
  source file belongs is an error.
- `--top=<library>.<name>` names a module or config of a library; without the
  library it is one of `work`. A config in a map file is used only when `--top`
  names it.
Pass `-D` values intact, including `+` and additional `=` characters; the
driver must not translate them through the differently delimited `+define+`
form. Preserve valid directory operands containing spaces. A missing or empty
directory operand or empty macro name is an input error (exit 2). Keep
compile-time macros separate from runtime plusargs. `-f` paths remain relative
to the working directory. These spellings do not promise complete CLI parity:
for example, a bare `-DNAME` has different defaults in measured simulators, so
portable commands should specify the value, such as `-DNAME=1`.

### 2.2 Running

| Option | Meaning | Stage |
| --- | --- | --- |
| `--max-time=<time>` | Stop when this time is reached (reason time_limit, code 4). The time has a unit (for example `10us`). Its form and how it stops: 2.5 | M4 |
| `--max-time-ok` | Treat time_limit as code 0 | M4 |
| `--max-scc-iter=<n>`, `--max-zero-delay=<n>`, `--max-slot-events=<n>`, `--max-steps=<n>` | Limits on runs that do not advance time (reason zero_time_limit, code 5). Their meaning and defaults: 2.6 | M4 |
| `--max-procs=<n>`, `--max-call-depth=<n>` | Limits on resources (reason resource_limit, code 6). Their meaning and defaults: 2.7 (approved 2026-10-19) | M7 |
| `--max-wall-time=<seconds>` | A limit on wall-clock time (reason wall_time_limit, code 4). 2.7 (approved 2026-10-19) | M7 |
| `--stop=finish\|ignore\|error\|suspend` | What `$stop` does, and `vpi_control(vpiStop)` too (added 2026-12-05, approved; VPI_SPEC.md): end (the default), go on, end with code 1 (SCHEDULER_SPEC.md 16.2; approved 2026-10-19), or suspend the run until the standard input has a line `continue` or `finish` (added 2026-12-28 under the maintainer's standing approval, #233) | M7 |
| `--init-values=x\|zero\|one\|random` | The initial value of the 4-state variables and memories that have no initial value: x (the default, as the standard says), 0, 1, or random bits from `--seed` (VALUE_SEMANTICS.md 1.4; approved 2026-10-19) | M7; `random` after `--seed` |
| `--cond-x=off\|warn\|error` | Report the conditions of `if` and `?:` and the expressions of `case` that had x or z bits: `warn` once per place, with a count at the end; `error` ends the first time, as a run-time error of the design (VALUE_SEMANTICS.md 3.9, 4.1, 4.2; approved 2026-10-19). Default `off` | M7 |
| `--bounds-check=off\|warn` | Report indices and positions out of range at run time, once per place (VALUE_SEMANTICS.md 3.11; approved 2026-10-19). Default `off` | M7 |
| `--autoflush` | Write standard output out after every display task (SYSTEM_TASKS.md 2; approved 2026-10-19). Off by default | M7 |
| `--logfile=<file>` | Mirror the simulation's standard output to a new file, including VPI output on channel 1. The separated form `--logfile <file>` also works. A flush affects both copies. Diagnostics on standard error stay separate. Use one distinct path for a single run. An existing file is left intact and the option fails with exit code 2. | P5 |
| `--seed=<n>` | The default seed of `$urandom`, `$urandom_range` and `randcase`: a whole number below 2^64, 0 by default (SYSTEM_TASKS.md 13; added 2026-10-21, approved) | M7 |
| `--wave=<file>.fst\|.vcd`, `--wave-scope=<pattern>` | Waveform output and its scope (WAVEFORM.md 5; native VCD/FST, with nonempty basenames) | M7 |
| `--wave-digest=sha256` | For one simulation with `--result`, record the identity of the finalized waveform (2.8). Off by default. The destination appears or is replaced at the end of the run (WAVEFORM.md 5). | P10 |
| `--wave-glitches` | Record in the waveform every change within a time slot, not only the value at its end (approved 2026-10-19) | M7, with `--wave` |
| `--mintypmax=min\|typ\|max` | Which delay of `min:typ:max` to use. Default `typ` (SCHEDULER_SPEC.md 12; approved 2026-10-19) | M7 |
| `--report-pulses` | Report, as notes, the pulses that inertial delays remove (SCHEDULER_SPEC.md 12; approved 2026-10-19). At a module path output, each note names the outcome: a pulse rejected, cancelled, filtered to x or shown as x (P6 M2, approved 2026-12-06, [proposal](../notes/p6-pulse-control-proposal.md) section 6). Off by default | M7 |
| `--no-concurrent-assertions` | Omit concurrent checks when compiling source for a run or SIR dump. By default they run. Reject this option with `parse`, `inspect`, `lib-create` or `--load-sir`. Report the count once on stderr, including when running saved SIR with omissions (ASSERTION_COVERAGE_SPEC, “Omitting concurrent checks”). | P5 |
| `--timing-checks=on\|off` | Whether the timing checks of 31.3 and 31.4 run. `off`: no check is evaluated and no notifier is written; the delayed signals of `$setuphold` and `$recrem` are copies of their originals (31.9.4). `on`, the default: the checks are evaluated in the Pre-Postponed region of each time slot, and each violation is reported and toggles the check's notifier (UNSPECIFIED_BEHAVIOR.md O8 to O11). With the checks on, an undeclared name in a check's event or condition is an error: 6.10 declares no implicit net there, though slang makes one (amended 2026-12-05). Implemented in P6 M3 ([proposal](../notes/p6-checks-off-proposal.md), [M3 proposal](../notes/p6-timing-checks-proposal.md); approved 2026-12-05) | P6 |
| `--negative-timing-checks=on\|off` | Whether `$setuphold` and `$recrem` take negative limits (31.9). `off`, the default: a negative limit of theirs is used as 0, with the warning `kirima-negative-timing-limit`, which names this option, and the delayed signals are copies of their originals (31.9.4; UNSPECIFIED_BEHAVIOR.md O7, O11). `on`: each signal of their terminals gets the least delay that holds every check with a negative limit around its delayed reference, the delayed signals repeat their originals that much later, implicit delayed signals are made where a check names none, and every check but the skew checks reads the delayed signals with adjusted limits; an adjusted limit at or below 0, and limits with no solution, are warned of with the same tag (O14). With `--timing-checks=off` the delayed signals are copies whatever this option says. Read once at elaboration; the front groups the checks of each instance, and the kernel solves O14 at the start of the run and again when VPI or SDF writes a limit, warning of a later solve with the instance and the time ([M4 proposal](../notes/p6-negative-limits-proposal.md); approved 2026-12-06; the solve in the kernel since P6 M6 step 2b, [M6 proposal](../notes/p6-sdf-proposal.md) section 7) | P6 |
| `--pulse-reject=<percent>`, `--pulse-error=<percent>` | The reject and error limits of every module path transition delay that no `PATHPULSE$` sets, as integer percentages of that delay from 0 to 100; both default to 100, full inertial filtering (30.7.2). An error percentage below the reject percentage is an error (exit 2). P6 M2 (approved 2026-12-06, [proposal](../notes/p6-pulse-control-proposal.md) section 2; UNSPECIFIED_BEHAVIOR.md O15) |
| `--pulse-style=on-event\|on-detect` | When given, every module path output filters pulses to x in this style, over its `pulsestyle_onevent` and `pulsestyle_ondetect` declarations (30.7.4.1). Absent: the declarations decide, on-event where there is none. P6 M2 (approved 2026-12-06) |
| `--show-cancelled=on\|off` | When given, every module path output shows negative pulses as x (`on`) or cancels them (`off`), over its `showcancelled` and `noshowcancelled` declarations (30.7.4.2). Absent: the declarations decide, off where there is none. P6 M2 (approved 2026-12-06) |
| `--timing-violations=warn\|fail` | What a timing violation does to the run. `warn`, the default: each violation is a warning, `kirima-timing-violation`, one line at the check's position naming the instance, the check, both events with their times and the limit; the exit code does not change. `fail`: each is printed as an error, the run goes on, and a run that would have ended with code 0 ends with code 1, its reason unchanged. A nonzero count is printed once at the end and is available as `timing.violations`. With `--timing-checks=off` it changes nothing ([M3 proposal](../notes/p6-timing-checks-proposal.md) section 6; approved 2026-12-05) | P6 |
| `--allow-system` | Let `$system` (20.17.1) run commands of the host. Without it a call of `$system` ends the run as a run-time error of the design, code 2 (SYSTEM_TASKS.md 10.5; approved 2026-10-15 and 2026-12-28) | — |
| `--fail-on-error` | A run in which `$error` or a run-time error that does not end the run (SCHEDULER_SPEC.md 16.2) was reported at least once ends with code 1 when it would have ended with code 0. The run is not cut short, `final` runs, and the reason for ending does not change. An `assert` or `assume` with no else that fails counts, as it calls `$error` (SYSTEM_TASKS.md 10.1); reports of unique, unique0 and priority violations do not (SYSTEM_TASKS.md 10.4). Off by default | P10 |
| `--collect=pressure\|every-safe-point` | When the VM collects the heap: when it has grown to twice what survived the last collection (`pressure`, the default), or at every safe point whose roots or stores changed (`every-safe-point`, slower; for tests and for finding a missing root). RUNTIME_ABI.md 6 (approved 2026-12-12, [proposal](../notes/p7-w2-collection-pressure-proposal.md)) | P7 W2 |

Implementation status (2026-10-23): `--bounds-check=off|warn` is implemented
in tier 1 for packed selections and fixed unpacked-array accesses, including
automatic/ref storage and NBA writes. The end summary counts invalid read/write
accesses and source positions. See [VALUE_SEMANTICS.md 3.11](VALUE_SEMANTICS.md)
and the [example](../P1_FEATURES.md).

`--autoflush`, `--stop` and `--max-wall-time` are also
implemented in tier 1. Stdout flushing belongs to the Context's Output;
stop policy and wall-clock checks belong to its Scheduler. Wall-clock
expiration is checked at the SIGINT safe points, including during static
initialization, and does not interrupt final procedures. See the
[examples](../P1_FEATURES.md) and CLI tests for
[live output](../../tests/cli/run_autoflush_tests.py),
[stop policy](../../tests/cli/run_stop_tests.py) and
[wall-clock stopping](../../tests/cli/run_wall_time_tests.py).

#### DPI-C shared libraries

The run accepts the library switches of IEEE 1800-2023 Annex J. Each switch takes its argument in the next command-line word.

- `-sv_root directory` sets the base for relative paths that follow. The initial base is the current working directory. Resolve a relative root against the working directory. An absolute library or list path keeps its own root.
- `-sv_lib stem` names a library without its platform suffix. Append `.so` on Linux and `.dylib` on macOS. `-sv_liblist file` names a bootstrap file. Resolve its library entries against the root in force at that switch, including when the list resides in a different directory.
- The bootstrap header is `#!SV_LIBRARIES` (J.4.1). Horizontal whitespace between `#!` and `SV_LIBRARIES` is also accepted, as in Figure J.4. The following lines each contain one indented, extensionless library path, or a comment beginning with `#` after optional blanks. Ignore blank lines and accept LF and CRLF. A malformed entry identifies the file and line.
- Process libraries from all bootstrap files first, in list and line order, then direct library arguments in command-line order. Load one copy per file identity, including paths that are hard or symbolic links. Keep the first occurrence in that order for symbol lookup. All handles belong to the current simulation and remain valid through its callbacks and teardown.
- A missing command-line argument is a usage error. An unreadable bootstrap file, a malformed entry or an unavailable shared library is an input error. Loading takes place for a source or saved-SIR simulation. A parse, dump or build does not execute foreign initializers.

`--uvm-dpi` enables kirimasim's foreign functions for Accellera UVM in a DPI-enabled build. Use [UVM 2020.3.2](../COMPATIBILITY.md) for new checks. It works with source or saved SIR. Compile the user's UVM sources with DPI enabled. The command-line, regular-expression and HDL access functions have run-local state. The path of an HDL access function is the full name of a variable or a net, of an element, a member or a bit of one, also of a packed structure or union, or of a part-select `[<left>:<right>]` of a vector, within the declared bounds and in their order. Saved SIR has the members of structures when it was made with `--uvm-dpi`, `--dpi` or `--vpi` (added 2026-12-28 under the maintainer's standing approval, #457). Explicitly supplied shared libraries retain first choice for their own symbols. Other unknown imports follow the usual unresolved-symbol rules. The UVM library is supplied by the user.

### 2.3 Output and development

| Option | Meaning | Stage |
| --- | --- | --- |
| `--dump-sir` | Make SIR, pass it through the verifier, write it in the text form (SIR_SPEC.md 9) to standard output and end, without running. If the verifier finds an error, write it to standard error and end with code 3 | M3a |
| `--stats=json` | Write the event counters as JSON at the end of standard output when the run ends (PERFORMANCE.md). Not used when the test suite compares standard output | M3a |
| `--log=<file>` | Also write a copy of standard output to a file | M7 |
| `--diag-format=json` | Write errors and warnings to standard error as JSON with an ID and the clause of the standard | M7 |
| `--enable-pass=<pass>`, `--disable-pass=<pass>` | Turn an optimization pass on or off; the option may be given more than once. The one pass so far is `islands`, the static islands of CODEGEN_SPEC.md. Normal simulation enables islands by default following approval of stage 3 on 2026-11-23. The last explicit setting wins. An unknown pass is an error of the command line (code 2) (approved 2026-11-14) | P3 |
| `--report-islands=<file>` | After analysis, write to the file one line per process, naming its island or the reason codes that kept it out (CODEGEN_SPEC.md "Static islands"), then the number of islands, the number of members and the count per reason code. It does not change the run (approved 2026-11-14) | P3 |
| `--report-tier=<file>` | After simulation, write a JSON Lines file with one row per SIR process, in process order. Include its ID and name, island or static exclusion reasons, its first regular code-generation rejection when attempted, and the IDs of rejecting members when a rejection keeps the process on the VM. For a body that is generated in part, list in `vm_segments` each entry kept on the VM and each block where generated code hands over to the VM, with its first block and the reason, in block order; the list is empty otherwise (CODEGEN_SPEC, entries). Count actual generated-body calls, VM process entries and their SIR instructions. Count VM reference entries and generated comparison calls under `--tier-check` separately. In `fused_evals` count the evaluations of the process inside a fused or level function (CODEGEN_SPEC, P15 M1), which `native_calls` leaves out. Count static initialization and resumptions, including ordinary processes. Exclude independent guard and observer callbacks from the process instruction total. A VM-only run records no generation attempt. Opt-in for a single simulation, incompatible with parsing, dumping and race exploration. | P3 |
| `--report-fusion=<file>` | Write a versioned JSON report of fused-region execution and fallback after the run. Opt-in for a single simulation, incompatible with parsing, SIR dumping and race exploration. | P4 |
| `--coverage=<file>` | Write the functional coverage file at the end of a source or saved-SIR simulation, including a run that reaches a limit. Record the path in `files.coverage` of the result JSON after a successful write. A write failure is an input/output error (code 2 if the run otherwise succeeded). Parse and dump commands do not write coverage. From a source checkout, merge files with `python3 tools/merge_coverage.py -o output.json input.json [input.json ...]`. In an unpacked release, use `share/kirimasim/tools/merge_coverage.py` instead. Run the script with Python 3.12 or later. See [the functional file layout](ASSERTION_COVERAGE_SPEC.md#functional-file-layout-and-instance-identity). Without `--coverage`, a run whose design called `$set_coverage_db_name` writes the file that the call names, in the same way (ASSERTION_COVERAGE_SPEC, "Results of P5.5"). | P5.5 |
| `--coverage-root=<dir>` | The directory that the names of `sources` in the coverage file are written relative to (ASSERTION_COVERAGE_SPEC, "Source names in the coverage file"). The default is the working directory of the run. Accepted once, wherever `--coverage` is accepted. A missing directory, a path that is not a directory, an empty value or a second occurrence is an input error (exit 2). It changes only the names in `sources`. SIR, the design digest and the coverage rows stay the same. As with other options, the version line and `args` record the argument. The result's `files.coverage_sha256` covers the actual bytes written, including the names (section 2.8) | P12 K1 |
| `--result=<file>` | Write one JSON file about the run when it ends, schema `kirimasim.result/1` (2.8). The file is written also when the run ends before the simulation starts or at a limit. It does not change what the design prints, the waveforms or, once written, the exit code | P10 |
| `--tier=vm\|auto\|native` | Select VM execution, automatic use of generated islands, or an explicit native build. Automatic mode uses the VM if the compiler is unavailable. Native mode reports a compiler or loader failure with exit code 2. Unsupported islands use the VM in either mode. | P3 |
| `--cxx=<executable>`, `--cache-dir=<directory>` | Select one compiler executable (default `c++`) and the directory for generated modules. The default directory is `$XDG_CACHE_HOME/kirimasim` or `$HOME/.cache/kirimasim`. | P3 |
| `--tier-check` | With tier 2, compare every island evaluation of tier 2 with tier 1's island execution: the slots written, with their values, and the NBAs queued. A difference is reported in one line on standard error, naming the island, the member, the time and the slot, and the run ends with code 3, as an error of kirimasim itself (approved 2026-11-14) | P3 |

In a mixed static island (CODEGEN_SPEC, P15 M1), `--report-islands`
marks and counts `codegen-unsupported` only for members kept on the VM
by a rejection. In `--report-tier` a member with a usable regular entry
in the loaded module is `available` with an empty `blocking_members`.
Record `rejected` for a body that failed generation and `blocked-by-peer`
for an eligible body kept on the VM by a rejection in that island.
For both, list the rejecting member IDs in process order in
`blocking_members`. Execution counts reflect actual calls and entries.

Version 1 of `--report-fusion` has top-level `schema` and `regions`.
List candidate regions in deterministic ID order. Report physical
`fused_calls`, logical `fused_member_evals` within the fused function,
`direct_writes`, `observer_fallbacks`, `nba_runs` registered at issue,
`heap_pushes`, `heap_pops` and fallback counts by reason. A VM-only
run has zero generated calls. `--report-tier` counts actual
individual generated-body calls. A member inlined in a fused
function is counted in `fused_member_evals`. `--stats=json` and
PerfCount retain their logical counts.

For a candidate clock domain add `edge_slots`, `single_entry_slots`,
`edge_evals` and `single_entry_evals` to its region record. Count
distinct candidate edge time slots and logical member evaluations,
then the subsets served by a single generated entry. A slot qualifies
only if all candidate edges in it use that entry. Record fallback
reasons for checks of scheduling, observation, unsupported operations
and capacity. Omit these fields on other regions.

`--dump-sir=0` selects the same diagnostic output as `--dump-sir`.
`--dump-sir=1` writes a verified format-1 design to standard output.
`--load-sir=<file>` reads one such design and runs it on the selected execution tier (the VM by default).
It also accepts a dump option to inspect or canonicalize the saved design.
The input file is limited to 256 MiB (raised from 64 MiB by P7 W5, approved 2026-12-12,
[proposal](../notes/p7-w5-saved-sir-limit-proposal.md)). `--dump-sir=1` refuses a design
that the reader would refuse, with exit code 2 and a message naming the limit: the text
size, the list storage of SIR_SPEC, or the temps or blocks of a body. Implementation
status (2026-12-12): implemented. Unreadable, malformed, unsupported-version
and unverifiable input ends with exit code 2 before simulation.
Source files, elaboration options and the `parse` command cannot accompany
`--load-sir`. Combining a format-1 dump with `--stats=json` is an input error.
Simulation options and plusargs apply to the loaded design. To use condition
diagnostics, nonstandard initialization or VPI when loading, enable the
corresponding instrumentation when creating the dump. The saved design records
which of those three capabilities its producer enabled.

Both tiers accept `--state=4` (default) and the explicit approximation `--state=2`. `--report-state-opt` reports storage decisions and per-island evaluation counts. Race exploration uses `--race-check=<n>`, `--race-seed=<n>` and `--race-nba` (SCHEDULER_SPEC.md 11). `--public=<pattern>` and `--preserve=none|ports|all` select names or slots to retain. A net that `--public` names is kept apart from the net before its input or output port, so that a force from C code shows on it and after it alone (SCHEDULER_SPEC.md 14.4; approved 2026-12-28 under the maintainer's standing approval, #451); give the option when the source is compiled, as a saved design has its ports already. Apply `--preserve=ports` when compiling source so the saved design retains the marks.

P5 adds `--randomize-fail=warn|error` for failed randomization and `--assert-incomplete=ignore|warn|fail` for assertion attempts still pending at the end (approved 2026-10-19). Under `--randomize-fail=error` a failed `randomize()` ends the run as a run-time error of the design (exit code 2), as `--cond-x=error` does; under the default `warn` it warns, `kirima-randomize-failed`, and returns 0 (approved 2026-12-03; RANDOMIZE_SPEC.md). A call that fails at an evaluation error in its constraints (18.5.12) reports an error instead of the warning, counted by `--fail-on-error`, and returns 0 (SCHEDULER_SPEC.md 16.2; approved 2026-12-15).

At the end of simulation, report a nonzero count of pending concurrent property attempts once on stderr. The default `ignore` reports it as information, `warn` as a warning and `fail` as an error. With `fail`, an otherwise successful run exits with code 1. Preserve an earlier nonzero exit code and the simulation end reason. The count is available as `assertion.pending`. HDL severity reports and assertion failure counts retain their own totals. Omit the summary when the count is zero.

### 2.4 Plusargs

- An argument that starts with `+` and is not `+incdir+`, `+define+` or `+libext+` is a run-time plusarg. They are given, in the order written, to `$test$plusargs` and `$value$plusargs` (SYSTEM_TASKS.md 9).
- A plusarg is not taken as a file name.

### 2.5 The form of `--max-time` and how it stops a run (approved 2026-10-16)

- Form: a decimal number of 0 or more (a fraction is allowed) followed by one of the units `s`, `ms`, `us`, `ns`, `ps`, `fs`, with no space between (for example `10us`, `1.5ns`). Anything else is an error with code 2.
- The value is converted to steps of the design's precision (SCHEDULER_SPEC.md 1). If it is not a whole number of steps, it is rounded to the nearest step, half away from zero, as delays are (SCHEDULER_SPEC.md 1; code 2 if it does not fit in 64 bits).
- How it stops: every event at that time **or before** runs. When the next event is after that time, the time is set to the value of `--max-time` and the run ends with reason time_limit. `final` runs (SCHEDULER_SPEC.md 16.2).

### 2.6 Limits on runs that do not advance time (approved 2026-10-16)

| Option | What it counts | Default |
| --- | --- | --- |
| `--max-zero-delay=<n>` | Moves of events into the Active or the Reactive region within one time slot (the "moves" of SCHEDULER_SPEC.md 3; they grow with resumptions after `#0`, evaluations after NBA updates and the like) | 1000000 |
| `--max-slot-events=<n>` | Events run in one time slot, in any region (the events that `--stats=json` counts as `sched.events.*`). They grow with every resumption, update and evaluation, also when processes wake each other inside one region, which `--max-zero-delay` does not count (added 2026-10-19, approved) | 100000000 |
| `--max-steps=<n>` | Tier 1 instructions one process runs in a row without waiting (they grow in a loop with no wait, such as `forever begin end`) | 1000000000 |
| `--max-scc-iter=<n>` | Iterations of a strongly connected component inside a static island, on tier 1's island execution and on tier 2 (P3; tiers approved 2026-11-14) | 65536 |

- `0` means no limit.
- A settled feedback test with two members and a 4096-bit shift required 4097 rounds. The SCC limit allows more than fifteen times that measured depth. A round starts when evaluation returns to the same or an earlier member in the component.
- Grounds for the defaults (measured 2026-10-16):
  - Tier 1 in the release configuration ran about 350 million instructions a second in a loop with no wait. The dev configuration was about as fast, and the asan configuration about half as fast. Stopping at the default of `--max-steps` takes about 3 seconds in release and about 6 in asan.
  - A million resumptions after `#0` took about 0.04 seconds.
  - `--max-steps` is large so as not to stop, by mistake, a design that initializes a large memory in one loop in an `initial` (16 million words take about 100 million instructions).
  - `--max-slot-events` (measured 2026-10-19): two processes that wake each other reached the default in about 7 seconds in release, 8 in dev, 14 in ubsan and 32 in asan. The default leaves a margin of 100 times over a time slot of a million events, such as a design where a million processes wake on one clock edge.
- These defaults are reviewed in M6, when sv-tests and real designs are run. Changing them means changing this document, with a human's approval.
- When a limit is reached, one line says which, on standard error, before the line of the reason for ending (4). Forms:
  - `kirimasim: error: time did not advance: <n> moves into the Active region in one time slot (--max-zero-delay=<n>)` (`Reactive` for the reactive set)
  - `kirimasim: error: time did not advance: <n> events ran in one time slot (--max-slot-events=<n>)`
  - `kirimasim: error: time did not advance: process "<process name>" ran <n> instructions without waiting (--max-steps=<n>)`
  - The process name is the name of the SIR process (`top.initial0` and the like).
- **The last process and the latest events (approved 2026-10-19):** after that first line, whose form does not change, the report gives the last process that put an event in the time slot, and the latest events of the time slot, newest first, at most 32, each with its region, its process, its source position and what it does. For example:

  ```text
  kirimasim: error: time did not advance: 1000000 moves into the Active region in one time slot (--max-zero-delay=1000000)
    last process: top.u_ctl.always0 (always at ctl.sv:12)
    last events (newest first):
      Inactive  top.u_ctl.always0  ctl.sv:15  resume after #0
      Active    top.u_ctl.always0  ctl.sv:14  blocking assignment
  ```

  The added lines are indented and contain no `: error: `, so `:expected_stderr:` (TEST_SUITE.md) does not compare them.

### 2.7 Limits on resources and on wall-clock time (approved 2026-10-19)

| Option | What it counts | Default |
| --- | --- | --- |
| `--max-procs=<n>` | Processes made at run time (the children of `fork` and the like) that have not ended. The static processes that elaboration makes (continuous assignments, gates, `always`, `initial` and so on) are not counted: their number is fixed before the run, and a large gate-level design must not stop at the default | 1000000 |
| `--max-call-depth=<n>` | Calls one process has nested at once, the calls of tasks that wait and the others together (SCHEDULER_SPEC.md 16.2) | 10000 |
| `--max-wall-time=<seconds>` | Seconds of wall-clock time from the start of the simulation (compiling not counted), a whole number. The reason is wall_time_limit, code 4, the code of time_limit, as both cut a run short | None |

- `--max-procs=0` and `--max-wall-time=0` mean no limit, as in 2.6. `--max-call-depth=0` is not accepted (code 2): the stack of the simulation thread is sized by it (RUNTIME_ABI.md 5).
- `--max-procs` is checked when a process is made, `--max-call-depth` when a call is made, and `--max-wall-time` at the check points of SIGINT (SCHEDULER_SPEC.md 16.2). `--max-time-ok` does not apply to wall_time_limit.
- Grounds for the defaults: `--max-call-depth` keeps the depth measured with the present stack (RUNTIME_ABI.md 5). `--max-procs` was measured on 2026-11-13 (release build, macOS arm64, one process making its children with `fork ... join_none`): each live child takes about 1 KB, so the default stops a run that forks without end at about 1.0 to 1.2 GB, within 2 seconds. The default is kept; it is reviewed again when real designs are run, as 2.6 says. Whatever `--max-call-depth` is, the run also stops before the stack of its thread runs out (RUNTIME_ABI.md 5; added 2026-10-21, approved).
- Stage: M7, the stage of P1 left. The P1 plan gives no stage for these options; M7 is the only one left.
- When a limit is reached, one line says which, on standard error, before the line of the reason for ending (4). Forms:
  - `kirimasim: error: resource limit reached: <n> live processes made at run time (--max-procs=<n>)`
  - `kirimasim: error: wall-clock limit reached: <n> seconds (--max-wall-time=<n>)`
  - `kirimasim: error: the memory for the run ran out` (added 2026-11-12, approved): memory that could not be had, in the run or while compiling. It is no option's limit; the reason is resource_limit, code 6, also while compiling, where no line of the reason for ending follows.
  - The depth of calls keeps the form of a run-time error of the design, with the statement's position and the instance's hierarchical name (SCHEDULER_SPEC.md 16.2): `<file>:<line>: error: calls nested more than <n> deep (--max-call-depth=<n>) [<hierarchical name> @ <time>]`.

### 2.8 The result file (approved 2026-11-29)

`--result=<file>` (2.3) writes one JSON file about the run, schema `kirimasim.result/1`, so that tools read a documented file instead of the messages written for people. The grounds are in the [P10 M1 proposal](../notes/p10-m1-proposal.md).

**When it is written.** Once, as the last thing kirimasim does, on every way a run ends that returns through the driver: also when the run ends before the simulation starts, at a limit, or at the first SIGINT. Nothing is written while the run goes on.

**Stages.** The file names the last stage that ran. A run that ends where it was asked to (`parse`, `--dump-sir`) names the stage it reached, with exit code 0.

| `stage` | What ran | Exit codes it can end with |
| --- | --- | --- |
| `command_line` | Reading the options | 2 |
| `vpi_load` | Loading the files of `--vpi` | 2, 6 |
| `sir_load` | Reading a saved SIR (`--load-sir`) | 2 |
| `elaboration` | Parsing and elaboration by slang | 2 |
| `lowering` | Making SIR and verifying it | 2 for an unsupported construct, 3 for an error of the verifier |
| `dpi_load` | Opening the DPI-C bootstrap lists and shared libraries for simulation | 2 |
| `native_build` | Building or loading the native module | 2 |
| `simulation` | The run | Every code of 5 |

**Fields**, written in this order:

| Field | Content | Present |
| --- | --- | --- |
| `schema` | `kirimasim.result/1` | Always |
| `tool` | The name, the version and commit of the version line (4), and slang's pin | Always |
| `args` | The command line as given, in order, as the version line echoes it | Always |
| `seed` | The value of `--seed`, 0 when not given | Always |
| `stage` | The last stage that ran (table above) | Always |
| `exit_code` | The code the process ends with | Always |
| `end.reason` | A name of SCHEDULER_SPEC.md 16.2, the same as `sim.end_reason` | When `stage` is `simulation` |
| `end.time` | The final simulation time: the steps of the design's precision as a decimal string, the precision, and the text of 4 | When `stage` is `simulation` |
| `reports` | The calls of `$info`, `$warning`, `$error` and `$fatal` that ran, by severity, and `assertion_failures`; from P6 M3, `timing_violations`, the timing violations reported (approved 2026-12-05) | When `stage` is `simulation` |
| `diagnostics` | Errors and warnings of elaboration and of making SIR | When elaboration ran |
| `first_error` | The first error: `kind` is `error` or `fatal` for a severity task, `error` too for a run-time error of the design that does not end the run, `runtime` for one that does, `input` for a diagnostic of slang, `unsupported` for an unsupported construct, `command_line`, `native_build`, `limit` for a limit that ended the run, or `internal`. `message`; `file`, `line` and `column` when there is a position; `scope` and `time` for errors of the run | When there was an error |
| `error_places` | Errors in order of first report. Each entry has the fields of `first_error` and a positive integer `count`. See below. | When `stage` is `simulation`, possibly empty. Absent in older results. |
| `error_reports_omitted` | Number of reports from places beyond the first 100 | Only when nonzero |
| `files` | The waveform files of `--wave` and of `$dumpfile`, as the paths were given, and coverage files once they exist | Always, possibly empty |
| `files.coverage_sha256` | SHA-256 of each successfully written coverage file, in `files.coverage` order | When coverage was written, absent in older results |
| `files.waveforms_sha256` | SHA-256 or `null` for each path in `files.waveforms`, in the same order | Only with `--wave-digest=sha256` |
| `timing` | Wall-clock and CPU time of the process in seconds | Always |

**Error places ([#471](https://github.com/kurochan001/kirimasim/issues/471), approved 2026-12-30 under the maintainer's standing approval).** Group simulation reports of kind `error`, `fatal` and `runtime` by kind, file, line, column and scope, with missing coordinates equal only to missing coordinates. Keep the first message and time of each place. An assertion's default error counts as an error. Warnings, actions that report no error and termination reasons alone contribute no entry. Keep counting reports at the first 100 places after the limit is reached. Count every other report in `error_reports_omitted`, including repeats. This limit does not affect `reports`, `first_error` or the exit code.

**Source coordinates ([#279](https://github.com/kurochan001/kirimasim/issues/279)).** For both frontend diagnostics and runtime reports, `first_error.line` and `first_error.column` use the one-based line and byte column of [SIR_SPEC 1](SIR_SPEC.md#1-design-principles). Omit an unavailable coordinate. A line without a column locates only the line. Keep the existing macro and include location rules. To obtain a zero-based UTF-16 offset, count the UTF-16 code units in the source bytes preceding the indicated byte.

**Coverage file identity ([#280](https://github.com/kurochan001/kirimasim/issues/280)).** Keep `files.coverage` as an array of paths. For each successful output, entry *i* of `files.coverage_sha256` is the 64 lowercase hexadecimal digits of SHA-256 over the exact bytes written to path *i*, including the final newline. Use the bytes supplied to the writer, without reopening the path. Publish the path and digest only after the write succeeds. Omit the digest array when there are no successful outputs. The coverage format and design identity stay unchanged.

**Waveform identity ([#314](https://github.com/kurochan001/kirimasim/issues/314)).** With `--wave-digest=sha256`, keep `files.waveforms` unchanged in shape. The parallel array identifies the finalized bytes of VCD and FST files from `--wave` and VCD from `$dumpfile`, including headers and any final rewrites. Each available digest is 64 lowercase hexadecimal digits. A dump stopped by `$dumplimit` has a path and `null`. A file that cannot be opened or published has no entry in either array. A missing field (including older results) or `null` leaves the association unverified. If a digest differs, the summary still describes the run but the current waveform is not its recorded output.

Readers of `kirimasim.result/1` accept results without the array. A missing digest leaves the association unverified. If the bytes at a path do not match, the run summary remains usable, but the reader must not attribute those counts to this run.

```json
{
  "schema": "kirimasim.result/1",
  "tool": {"name": "kirimasim", "version": "0.3.0", "commit": "0123456789ab", "slang": "8970e0b1"},
  "args": ["--top=tb", "--seed=7", "--result=out/r.json", "core.sv", "tb.sv", "+mode=3"],
  "seed": 7,
  "stage": "simulation",
  "exit_code": 1,
  "end": {"reason": "fatal", "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}},
  "reports": {"info": 0, "warning": 2, "error": 1, "fatal": 1, "assertion_failures": 0},
  "diagnostics": {"errors": 0, "warnings": 3},
  "first_error": {
    "kind": "fatal", "message": "checksum mismatch",
    "file": "tb.sv", "line": 42, "scope": "tb.u_chk",
    "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}
  },
  "files": {"waveforms": ["out/w.fst"], "coverage": []},
  "timing": {"wall_s": 1.25, "cpu_s": 1.21}
}
```

- **Counting.** `assertion_failures` counts the failures of `assert` and `assume` with no else, each of which is also counted as an `$error` (SYSTEM_TASKS.md 10.1). A failing assertion that has an else is not counted. These counts are not event counters and are not in `--stats=json` (PERFORMANCE.md 3).
- **Replay of SIR without error origins.** In schema `kirimasim.result/1`, `reports.assertion_failures` is an integer whenever all executed `$error` calls have a recorded origin. If any executed `$error` has unknown origin (SIR_SPEC 9), emit JSON `null` for that field. An unexecuted call leaves the count exact. All severities, `first_error`, `--fail-on-error` and the process exit code retain their usual rules. Rebuilding the saved SIR from source restores an exact count.
- **What may differ.** `timing` is the only object that differs between two runs of the same input, options and seed. Apart from `timing` and `args`, the file is the same on tier 1 and tier 2.
- **Times.** The steps of a time are a string, because a time can exceed what a JSON number holds exactly.
- **Stability.** Readers ignore keys they do not know. A key is never removed and its meaning never changed under the same schema number; a new key keeps the number.
- **No identifiers of the machine.** kirimasim adds no host name and no user name. Paths appear as they were given.
- **Atomic write.** The file is written as `<file>.tmp` in the same directory and renamed to `<file>` when it is complete. A path whose directory does not exist or cannot be written is an error of the command line, found before the run starts (code 2).
- **When the file cannot be written at the end.** kirimasim writes `kirimasim: error: cannot write result file <file>` and ends with code 2, as for the other reports (2.3). When the run's own code is not 0, that code is kept.
- **No file** is written when the command line is wrong before `--result` has been read, on the second SIGINT (SCHEDULER_SPEC.md 16.2), and when the process is killed or crashes. A reader takes a missing file as a run that kirimasim did not finish.

### 2.9 Inspect an elaborated design (P8 M1, approved on 2026-12-13)

```text
kirimasim inspect [input options] <file>...
    --instance=<hierarchical path>
    --depth=<n>|all
    --format=text|json
    --schematic
```

Use the input options of 2.1 to elaborate. Inspection takes no run options.
Without `--instance`, select all top-level instances. `--instance` is
repeatable. The default depth is zero. The default format is text.
A nonexistent path or invalid option is an input error (exit code 2).
The text or JSON result goes to standard output and diagnostics go to
standard error. [INTROSPECTION_SPEC](INTROSPECTION_SPEC.md) defines
the result. Saved databases and `-o` belong to M1b.

`--schematic` (P14 M1, approved 2026-12-24) adds the
[graph](INTROSPECTION_SPEC.md#5-schematic-graphs) of each selected instance.
It needs `--format=json`. Without that format it is an input error. The
option lowers the design to SIR after elaboration, without starting
simulation. A design that cannot be lowered gives the diagnostics and the
exit code of a run (2) and nothing on standard output. Without the option,
inspection still ends after elaboration.

### 2.10 Code coverage (P12 M1–M5, P10 M2a)

`--code-coverage=<kinds>` selects one or more of `line`, `branch`,
`toggle`, `expression`, `fsm` and `assertion` in any order, separated by
commas. For example, `--code-coverage=line,toggle` selects statements and bit
transitions. M4 specifies `expression`, M5 specifies `fsm`, and
ASSERTION_COVERAGE_SPEC, "Assertion points", specifies `assertion`.
Reject empty, repeated or unknown
kinds and a second list. Each `--coverage-scope=<instance>` includes that
instance and its descendants by the hierarchy of `inspect` (2.9). Take
the union, or all roots when omitted. A missing instance, an empty path
or a scope without code coverage is an input error. Scope selection
affects only code points. These options do not change what `--coverage`
alone records.

For simulation require `--coverage=<file>`, unless the design calls one of the
coverage functions (SYSTEM_TASKS 15) or a `--vpi` library is loaded, as both can
read the counts during the run (amended 2026-12-25, approved). The check follows elaboration. For `--dump-sir=1` from
source, accept the selection without a file and save the instrumentation.
The selection on `--load-sir` must match the saved kinds and normalized
scope roots, including the absence of instrumentation. At M2 use the
ordinary tier, island, cache and fallback rules with or without coverage.
With `--tier-check` also compare code hits in order and number, and
expression probes in order, number and term states. Report the
first mismatch and the body and exit with code 3. With code coverage
reject other dump formats and non-simulation subcommands with exit code 2.
Input errors precede
simulation. Use the same output destination, result reporting, end
conditions and write errors as for functional coverage.

### 2.11 Simulation threads (P7 parallel execution M1)

`--sim-threads=<n>` sets the maximum number of execution threads in one
simulation, including the simulation thread. The default is 1. A larger
value permits the work defined in SCHEDULER_SPEC 3. It makes no promise
of worker use. Front-end compilation, native compilation and regression
concurrency are separate. Implemented in M2.

Accept a single nonempty string of decimal digits denoting 1 through
4294967295, on simulation from source or saved SIR. Reject a duplicate,
invalid value or use with a dump or other subcommand before simulation
with exit code 2. The count is a run setting. It changes neither saved
SIR nor native model identity. Never allocate workers in proportion to an
unchecked request. Bound the pool by available resources and certified
work. With no eligible work or an unavailable pool, run on the simulation
thread. The option cannot enable islands or change the selected tier.

## 3. Where output goes

- **Standard output:** only what the design prints (`$display`, `$write`, `$strobe`, `$monitor` and so on). The test suite compares standard output only (TEST_SUITE.md). The exceptions are the SIR of `--dump-sir` and the JSON of `--stats=json` (written last).
- **Standard error:** every message of kirimasim itself (diagnostics, the version line, the line of the reason for ending and so on; SYSTEM_TASKS.md 2). Standard output is flushed before anything is written to standard error.

## 4. Messages of kirimasim itself

- The form is `kirimasim: <kind>: <text>`, the kind one of `error`, `warning`, `note`, `info`, and `internal error` for a fault of kirimasim itself (code 3; RUNTIME_ABI.md 9.3). A message with a source position has the form of slang's diagnostics, `<file>:<line>:<column>: <kind>: <text>`. **Places in macro expansions (approved 2026-12-14):** a message of kirimasim's front names the place that slang names for its own diagnostics: out of every macro expansion, the invocation in the file for text of a macro body, and the place where an argument's text is written for text of an argument. `first_error` of the result file (2.8) records the same place. Run-time messages give SIR positions, which follow SIR_SPEC 1.
- **Version line:** at the start of a run, one line on standard error gives the version, the commit, the options and the seed (so that the same conditions can be reproduced later). Example: `kirimasim: info: kirimasim 0.1.0 (commit 0123456789ab) seed=0 args: --top=tb a.sv`. `seed=<n>` comes before `args:`, 0 when `--seed` is not given (corrected 2026-10-18, approved: the example had the seed before the option existed; the seed added 2026-10-21 with `--seed`, approved). It is not written to standard output, so the test suite has no need to remove it.
- **Initial values that are not the standard's (approved 2026-10-19):** when `--init-values` is not `x`, one more line follows the version line: `kirimasim: note: --init-values=<value>: 4-state variables with no initial value start as <value>, not x (VALUE_SEMANTICS.md 1.4)`. It is a line of its own, not part of the version line, so that it stands out. Like the version line, it goes to standard error and the test suite does not compare it.
- **Line of the reason for ending:** at the end, one line on standard error gives the reason and the time. Example: `kirimasim: info: finish at 120 ns`. It is not written for `$finish(0)` and `$stop(0)` (SCHEDULER_SPEC.md 16.2).
- **How times are written (approved 2026-10-16):** an integer and a unit separated by one space. The unit is the largest of `s`, `ms`, `us`, `ns`, `ps`, `fs` that gives the time exactly as an integer (for example, with a precision of 1ps, 120000 steps are `120 ns` and 1500 steps are `1500 ps`). Time 0 is written in the unit of the design's precision (`0 ps` for a precision of 1ps, `0 ps` for 10ps). Nothing is rounded, so the number of steps can be read back exactly.

## 5. Exit codes

The same as the table of SCHEDULER_SPEC.md 16.2. The names of the reasons go into `--stats=json` under the same names.

| Code | Reason | Meaning |
| --- | --- | --- |
| 0 | finish, quiescent, stop | `$finish`, no events left, `$stop`. time_limit with `--max-time-ok` is also 0 |
| 1 | fatal | `$fatal`. With `--fail-on-error`, one or more `$error` in a run that would have ended with code 0 (the reason stays what it was). `$stop` with `--stop=error` is also 1 (the reason stays stop; approved 2026-10-19) |
| 2 | error | An error in the command line or the input (syntax errors and unsupported constructs included), or a run-time error of the design (SCHEDULER_SPEC.md 16.2) |
| 3 | internal | An internal error of kirimasim (a failure of the SIR verifier and the like); never an error of the design |
| 4 | time_limit, wall_time_limit | `--max-time` reached; `--max-wall-time` passed (2.7; approved 2026-10-19) |
| 5 | zero_time_limit | A limit reached without time advancing |
| 6 | resource_limit | A limit on resources reached (2.7; approved 2026-10-19) |
| 130 | interrupted | SIGINT |

- **Unsupported constructs:** during P1 many constructs are not implemented yet. When making SIR meets one, kirimasim gives a diagnostic at its position and ends with code 2 (as row 2 of the design specification's table of exit codes says). It is never ignored silently.
- **Run-time errors of the design (added 2026-10-18, approved):** an error the design makes while it runs ends the run with code 2, with one line on standard error at the statement's position (SCHEDULER_SPEC.md 16.2). Code 3 is only for faults of kirimasim itself.

## 6. Not confirmed, to be written later

- The fields of `--diag-format=json` and the scheme of diagnostic IDs (M7; together with RUNTIME_ABI.md's `kirima_status`).
- **A scheme of names (approved 2026-10-19; fixed in M7):** kirimasim's own diagnostics are named `kirima-<words>`, in lower case with hyphens (for example `kirima-zero-time-loop`), in the form of slang's warning names. `-W<name>`, `-Wno-<name>` and `-Werror=<name>` (2.1) then take them as they take slang's, and the prefix keeps them apart from slang's. Run-time errors and limits cannot be turned off; a limit can only be raised. The names given so far, with the items they come from, are listed in UNSPECIFIED_BEHAVIOR.md 7.3.

When running a design with DPI-C exports and an external DPI library, the driver uses the host compiler selected by `--cxx` to prepare an adapter providing the design’s C linkage names. It loads that adapter before the external libraries. Both execution tiers use those entries. Reading a design or saving SIR requires no adapter compilation. Failure to build or load the adapter is an input error at the `dpi_load` stage (exit code 2).

The default front end treats slang’s `constraint-solve-cycle` diagnostic as an error under IEEE 1800-2023 18.5.9. Explicit warning options retain their command-line precedence. Execution also checks the combined ordering after dynamic class and inline constraints are bound.
