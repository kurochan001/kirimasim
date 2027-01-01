# FAQ

[Documentation guide](README.md) · [Project README](../README.md) · [日本語](FAQ.ja.md)

Before using a result as evidence, check the conditions in [open-source tools and approved uses](OPEN_SOURCE_TOOLS.md).


The [support inventory](P1_SUPPORT.md) lists the tested language forms and their limits. The [glossary](GLOSSARY.md) defines the terms used here.

- [Start and inspect a run](#start-and-inspect-a-run)
- [Coverage and comparison results](#coverage-and-comparison-results)
- [Values, scheduling and lifetime](#values-scheduling-and-lifetime)
- [Waveforms, limits and performance](#waveforms-limits-and-performance)
- [Development and contributions](#development-and-contributions)

## Start and inspect a run

### Can I use kirimasim on my project now?

Version 0.7.6 runs supported RTL and testbenches, including UVM, on a shared kernel. Start with the four-state VM. For eligible RTL, try `--tier=native`. Check the [user manual](USER_MANUAL.md), [language limits](P1_SUPPORT.md) and [UVM checks](notes/p5-uvm-bringup.md) against the features your design uses.

### What should I record when a result needs reproducing?

Keep the ordered inputs, top, working directory, options, seed, stdout, stderr
and exit code. Save both `git rev-parse HEAD` and the executable's `--version`:
the checkout can be newer than the binary. See [Validation](VALIDATION.md)
and [Debugging](DEBUGGING.md) for commands and minimal original examples.

### Why can parse succeed while simulation reports unsupported?

`parse` runs slang's preprocessing, parsing, type checking and elaboration.
Normal execution also lowers to SIR, verifies it and runs the supported
runtime subset. `--dump-sir` checks lowering/verification and prints SIR
without simulating; it is not a complete saved executable. Compare the
[three invocation modes](REFERENCE_MANUAL.md#invocation-and-notation).

### Why does it stop at an unsupported construct instead of skipping it?

Skipping a statement could produce a plausible wrong result. Ordinary
unsupported source is reported with its position and exit 2 before the design
runs. Frontend legality errors, unsupported forms and runtime design errors
can share exit 2, so retain the diagnostic too. An internal failure (exit 3)
is a separate problem to report. See [exit codes](REFERENCE_MANUAL.md#termination-and-exit-codes).

### Can I pass every slang option, including --compat?

No. The driver exposes the [listed input options](REFERENCE_MANUAL.md#input-options).
`-W<name>`, `-Wno-<name>` and `-Werror[=<name>]` pass frontend warning policy
through in the specified order. They do not turn off runtime errors or limits.
Direct `--compat=default|vcs|all` and the four elaboration limits are available.
The modes select pinned frontend profiles; strict is the default. Frontend
acceptance can still lack executable support: relaxed source-driver conflicts
are compile errors, not successful simulations or hidden verifier failures.
See [mode differences](notes/compatibility-execution.md). Unlisted standalone
slang options are not automatically exposed by the driver.

### Why is a header, module or data file not found?

Include paths (`-I`, `+incdir+`), module-library paths (`-y`, `--libdir`) and
runtime file names serve different purposes. Paths in a `-f` list and names
passed to `$fopen`/`$readmemh` are relative to the working directory, not the
file list's directory. See [input lookup](USER_MANUAL.md#choose-inputs-and-execution-modes).

### Where do design output, statistics and diagnostics go?

Design output and the final `--stats=json` summary go to stdout; diagnostics
and informational messages go to stderr. With statistics enabled, stdout is
not necessarily one JSON document or just design text. Capture the streams
separately and parse the final summary line. The driver inserts a newline
before that JSON object when necessary:

```sh
build/dev/src/driver/kirimasim --stats=json demo.sv > run.out 2> diagnostics.log
tail -n 1 run.out
```

See [output and statistics](USER_MANUAL.md#collect-output-and-statistics).

## Coverage and comparison results

<a id="document-states"></a>

### Does an approved specification mean that a feature works now?

No: **proposed** asks for a decision, **approved** records the agreed contract,
**implemented** identifies executable support within stated limits, and **validated**
describes checks at a recorded revision. Use [P1 Support](P1_SUPPORT.md) to check
availability and the [Validation
Guide](VALIDATION.md#keep-the-kinds-of-evidence-separate) to interpret the evidence; a
dated note or an approved future interface alone establishes neither current support nor
P1 completion. The four states in order:

```mermaid
flowchart LR
    proposed["proposed<br/>asks for a decision"] --> approved["approved<br/>records the agreed contract"]
    approved --> implemented["implemented<br/>runs within stated limits"]
    implemented --> validated["validated<br/>checked at a recorded revision"]
```

An arrow does not imply the next step happened; each step needs its own record.

### Is P1 complete now that the numerical gates pass?

P1 was judged complete on 2026-11-15, at commit `241e6aaf`
([M8 report](notes/p1-m8-report.md)). The numbers alone were not enough: P1 ends at the closed exit list of [P1_SCOPE](spec/P1_SCOPE.md): besides those
numbers, the fixed probes against Icarus 13.0, the named mechanisms, a stated ground
for each differing probe and the M8 report, while preserving the approved
value/scheduling rules. The human review is scheduled for P7 or later. Finite probes, the frozen 1,466-test population,
sv-tests counts and consecutive fuzz runs answer different questions. The [P1 criteria](../README.md#p1-exit-criteria)
and [remaining inventory](P1_SUPPORT.md#remaining-work-and-scope) still apply.

<a id="why-do-the-comparison-counts-change-from-95-to-131-to-145"></a>

<a id="why-do-the-comparison-counts-change-from-95-to-131-to-145-to-156"></a>

### Why do probe, CTest and population counts differ?

The November 19 [comparison](measurements/2026-11-19/slang-e81bcd25-probes.json) evaluated 187 of 188 fixed probes against Icarus 13.0. The excluded input uses the `wire real` extension.

At [`8ebbc67a0c9c`](VALIDATION.md#p7-checks), CTest ran 23,991 tests in each of dev, ASan and UBSan, and 23,992 in Release. The fixed P1 population contains 1,466 inputs. A CTest entry can run several source files, and sv-tests uses another corpus. The [validation counts](VALIDATION_COUNTS.md) give each denominator and its measurement date.

<a id="what-are-the-five-gaps-in-the-latest-finite-inventory"></a>

<a id="what-are-the-three-gaps-in-the-latest-finite-inventory"></a>

### Which remaining raw gaps are required for P1?

There were **zero required gaps** at the P1 exit revision and on the November 19 pin. At P1 exit, the dense UDP input timed out in the frontend and qualified for a source-specific exception. With slang `e81bcd25` it passes. Only `real_net` remains excluded, and the 25 reference mismatches are recorded separately. [Exit evidence](notes/p1-m8-report.md) · [Pin comparison](measurements/2026-11-19/slang-e81bcd25-probes.json)

The [145-probe](measurements/2026-11-01/icarus13-port-effective-kinds.json), [156-probe](measurements/2026-11-01/icarus13-converting-ports.json) and [171-probe](measurements/2026-11-01/icarus13-partial-inout-ports.json) records preserve the earlier port results.


### My design prints something different from Icarus Verilog or Verilator. Which is right?

Keep the written expectation and consult the standard and approved project
contract. A [reference mismatch](GLOSSARY.md#reference-mismatch) is different
from a [passing-reference gap](GLOSSARY.md#passing-reference-gap). Several
outputs can be legal where ordering or optional port collapse permits a
choice. The fixed probe list records the grounds for each of the 25 reference mismatches. [Reference mismatch review](notes/p1-reference-mismatch-grounds.md)

### How does it differ from Icarus Verilog and Verilator?

kirimasim targets the approved four-state and full-region scheduling contract
through a shared kernel, with tier 1 interpreting SIR and tier 2 compiling eligible RTL to C++. Other simulators are comparison evidence, not
oracles. Feature and speed comparisons apply to the exact builds, inputs and
options in [the recorded measurements](BENCHMARKS.md); they are not blanket
claims about every design or today's other tool releases.

### How does it differ from Lyra?

The [recorded Linux comparison](BENCHMARKS.md#development-versions-on-linux-wsl2-2026-10-25)
uses Lyra `63922502ff0a` and the kirimasim revision stated there. Treat its
backend, build coverage and timings as observations of those versions.
Lyra's current release/features were not remeasured in this documentation
update. For migrating a command, use the [Porting Guide](PORTING.md), whose
external-tool examples also state their own evidence and limits.

### Do you check against commercial simulators?

The project does not hold licenses for commercial SystemVerilog simulators.
We have not verified kirimasim with them and will not run or compare them for
this project. The project also does not reverse engineer, decompile or inspect
the internals of commercial simulators. Third-party commercial simulator
outputs and diagnostics are also excluded from test expectations and
implementation decisions. Keeping results private does not by itself
establish that their use is permitted. Expectations follow IEEE 1800-2023
and the approved project contracts, with independent reference models and
the documented comparison environments.

A public example is the [Synopsys Cloud Service Agreement 2024](https://www.synopsys.com/cloud/service-agreement.html):
sections 9.3.2, 9.3.5 and 9.3.7 restrict reverse engineering, use to develop or
enhance competing products, and benchmarking or disclosure of benchmark
results. On 2026-11-01, that public page could be read without login or product
license authentication. Reading public contract text is separate from holding
a product license; this example does not indicate that the project has entered
into that agreement or that the agreement applies to it.

Terms vary by product, contract and jurisdiction. We do not claim that every
ordinary verification run is prohibited or constitutes reverse engineering.
The decision not to use commercial simulators is this project's operating
policy. Commercial-tool execution compatibility and matching results remain
unconfirmed; see the [posting policy](#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue).

### Does it support class objects, or only static properties?

Both. [Class objects](P1_FEATURES.md#class-objects-and-virtual-dispatch) support typed fields,
staged construction, inheritance, direct and virtual methods, waiting tasks,
shallow copies and retained receivers. Each specialization shares its own static properties.
You can update a selected bit of a property, pass a supported property to a function
by `ref`, trigger a scalar event field and wait for `obj.ready` in a procedure.
The [class limits](P1_SUPPORT.md#class-static-properties-and-remaining-object-boundary) include nonblocking assignments to event and container properties and to whole arrays and structures in objects,
and `@*` and continuous assignments that depend on object state. They may read a handle itself, as `h == null` does.

### Can an explicitly clocked process use class objects?

Yes. Ordinary `always @(posedge clock)` and `always_ff` bodies can use supported
property operations, method calls and allocation. A property read can supply
the captured RHS of an ordinary NBA to a static variable. A process with
`always @(obj.v)`, `always @(posedge obj.clk)` or `always @(obj.e)` also runs when the
property changes or the event triggers. An `always_ff` on a property, an `iff` that reads a
property in an `always`, and `@*` over properties remain unsupported. A null receiver
still causes a positioned runtime error. See the [scope and checks](notes/class-clocked-execution.md).

### Can a wildcard function read a queue internally?

Yes. Under the [argument-only rule](notes/wildcard-function-dependencies.md), changing a queue read
only inside the function does not wake `always @*`. When a scalar argument changes,
the function reads the current queue. For a [static integral queue](notes/implicit-container-execution.md)
`q`, both a direct read (`q.size()`) and passing the queue to a function (`length(q)`)
can wake `always @*` when the queue changes. `always_comb` and `always_latch`
have separate rules for reads in the function body.

### Can comb/latch bodies use class operations?

Yes, within the [implemented subset](notes/class-implicit-execution.md). Ordinary
argument expressions contribute implicit sensitivity; receiver/property changes
and instance/constructor body reads do not. The body still runs at time zero,
and a later ordinary argument change reads the current object. Static methods
keep ordinary-function read rules. Actual object-dependent explicit observers
and `@*` retain their boundaries. The two legacy unit migrations are approved
and applied, with unfiltered dev passing 12,140/12,140.

### Does it run UVM?

Yes, since 0.5.0, within the [P5 limits](notes/p5-exit.md#left-for-later). Use [Accellera UVM 2020.3.2](COMPATIBILITY.md) for new checks. If you compile UVM with DPI-C enabled, run with `--uvm-dpi` for command-line, regular-expression and HDL-access functions ([reference manual](REFERENCE_MANUAL.md#dpi-c-function-imports)).

The [P5 checks](notes/p5-uvm-bringup.md) used UVM 2020.3.1 with `-DUVM_NO_DPI`. The 31 short-set tests of kirimasim-uvm-tests matched at seeds 1 and 73 on both tiers on macOS and Linux arm64.

### Does it support VPI, DPI-C or cocotb?

Yes, from 0.5.0. `--vpi=<file>` loads VPI libraries, which can include kirimasim's
`vpi_user.h` and `sv_vpi_user.h`: objects and iteration with the types of Annex M,
values with the delay modes of `vpi_put_value`, force and release, and callbacks in
every region of a time slot ([VPI_SPEC](spec/VPI_SPEC.md)). `parse` and `--dump-sir`
execute compiletf but not calltf. `-sv_lib`, `-sv_root` and `-sv_liblist` load DPI-C
libraries: function and task imports, tasks that wait included, and exports
([reference manual](REFERENCE_MANUAL.md#dpi-c-function-imports)). cocotb 2.1.0 tests run
against kirimasim through `tools/run_cocotb_checks.py`, which compares them with
Icarus 13.0 ([user manual](USER_MANUAL.md#use-a-c-plugin-through-vpi)). The forms
left for later are in the [P5 exit record](notes/p5-exit.md#left-for-later).

[Next-time callbacks](notes/vpi-next-time-callback.md) observe the next actual time
slot, including when registered from a read-only callback; their descriptor selects
the reported format and its numeric payload is ignored.

### Does a VPI bit selection inherit its parent's sign?

No. [Packed-bit views](notes/vpi-packed-bit-values.md) are unsigned. Selecting
a 1 from a signed vector returns integer/real/decimal 1, while the whole
parent retains its signed interpretation. Argument handles, name lookup and
callbacks share that selected type. This does not enable additional net-write
or force targets.

### Can a VPI plugin select bits of an automatic variable?

Yes, for [supported whole integral arguments](notes/vpi-argument-declarations.md).
The argument retains its declared bounds, including ascending and negative
indices. Bit/parent views capture that invocation; an expired view reports a
VPI error even if its frame is reused. Immediate writes retain const-ref and
other access checks. `vpi_handle_by_name` finds such a variable too. Read its value through a [frame](spec/VPI_SPEC.md).

### How do VPI net deposits differ from force/release?

A supported point-net deposit changes the public snapshot without changing the
drivers. Any actual committed driver-contribution change on that physical net
clears the deposit across the whole declaration, even if ordinary resolution
would stay the same. Repeating an identical contribution does not clear it.

Force holds the value while drivers continue updating. Release exposes the
current drivers; a deposit made under force does not survive release. HDL and VPI
share per-bit force ownership. Whole-vector commits precede callbacks, which may
perform another supported write. See the [scope and checks](notes/vpi-net-write-execution.md).

### Is slang modified?

Yes. The fork carries 88 bug fixes that wait for upstream.
The [ledger](notes/slang-patches.md) gives the ground, the test and the upstream report of each.
The [fork policy](notes/slang-fork-proposal.md) sets the conditions for removing a patch. A frontend source-processing
limit is distinct from a kernel execution limit; use `parse` when narrowing
one down. A newer upstream revision passing a case does not establish that
the repository's pinned build passes it. Record the exact versions.

## Values, scheduling and lifetime

### Which version of the standard does it follow?

IEEE 1800-2023, selected with slang's `--std=1800-2023`. There is no public
language-version switch. Strict frontend diagnostics remain the default;
[Unspecified Behavior](spec/UNSPECIFIED_BEHAVIOR.md) records reviewed choices.
This is the target contract, not a claim that every standard feature is implemented.

### Is there a two-state mode for speed?

Version 0.7.6 accepts `--state=2` for two-state approximation in either tier. X and Z can affect real designs, including reset and edge behavior. Use the default `--state=4` when checking four-state results. See [value types](spec/VALUE_SEMANTICS.md#12-4-state-and-2-state-types).

### Can I replace unknown initial values without changing explicit initializers?

`--init-values=x|zero|one|random` selects eligible uninitialized four-state
variables. It does not replace explicit initializers, net resolution or
all typed defaults. Random initialization uses `--seed` for reproduction.
It changes initial values and can hide a missing reset, so record the choice;
see [initial-value scope](P1_FEATURES.md#source-initial-values).

### Why does display after a nonblocking assignment show the earlier value?

An NBA schedules an update; a following statement in the issuing process can
run before that update. Program work uses Re-NBA rather than ordinary NBA.
Choose an observation point that follows the intended update; `#0` does not
mean “after every NBA.” See [scheduling terms](GLOSSARY.md#scheduling) and the
[reactive-set example](P1_FEATURES.md#programs-and-the-reactive-region-set).

### Can always_ff wait on a computed expression or runtime index?

Yes, within the [explicit expression-event subset](P1_FEATURES.md#expression-events-in-always_ff).
It uses typed watches, supports integral expressions/runtime selections and
mixed fixed items, and keeps the single-writer and timing restrictions.
Registering the initial baseline does not execute the body. Class/event
observation combinations and extra body waits remain restricted.

### Does changing an iff condition wake the process by itself?

No. `iff` is checked when its event occurs; it is not a replacement for
`wait (condition)`. The expression's edge/change and its guard are separate.
Functions used by the event/guard must respect the existing external-write
restrictions. See [watch behavior](notes/always-ff-expression-execution.md).

### What does disabling a named fork cancel?

`disable workers` targets the relevant named parallel scope and its retained
child activity, including children that remain after `join_none` or a returned
call. It preserves unrelated activity, already scheduled NBAs and confirmed
reports while canceling the targeted waits. This differs from assuming every
process with the same spelling is one target. See [the example and limits](P1_FEATURES.md#disable-of-a-named-fork).

### Are copying a class handle and copying an array the same operation?

No. A handle assignment aliases the same object; a shallow object copy creates
another object while retaining nested object handles. Supported dynamic-array
and queue value assignments copy their owned values under their typed rules.
`ref` aliases caller storage instead of taking a value snapshot. See
[storage/lifetime terms](GLOSSARY.md#storage-objects-and-lifetime).

### Why can differently numbered fixed-array ports share elements?

Compatible dimensions correspond in declaration order: the left end matches
the other left end, even with reversed numeric bounds. Each source declaration
keeps its own query/indexing view. Eligible static element/packed-part/concat
input/output ports preserve physical strengths and now apply
[effective wired/pull/supply kinds per bit](notes/port-kind-execution.md).
[Converting integral ports](notes/converting-port-execution.md) instead use
directed strong carriers. [Static partial inout](notes/partial-inout-port-execution.md)
uses identity. Nonintegral inout conversions and force-observable identity connections
retain limits. See [the two port forms](P1_FEATURES.md#fixed-array-ports).

### Why does a width-changing net port use strong strength?

A conversion is a value operation. Under the approved port contract it uses a
directed implicit continuous assignment, so the converted contribution enters
the destination at ordinary strong strength. Local drivers do not flow back
through that assignment. Same-type eligible structural ports instead retain
physical origins through identity. Explicit casts, including nested casts and
casts with the same final width, remain value operations. See the
[execution note](notes/converting-port-execution.md).

### Does a partial inout port create two value drivers?

Eligible static net-net inout bits use identity and share physical origins.
The port adds no value carrier or root, even when there is no drive on either
side. A supply retains its strength across that identity; a cast on an ordinary
input/output port instead uses its documented strong value conversion.
[The partial-inout note](notes/partial-inout-port-execution.md) covers static
array elements, kinds, cycles and remaining legality boundaries.

## Waveforms, limits and performance

### Can it write waveforms?

Yes, four-state VCD through design dump tasks or `--wave=<file>.vcd`.
Native FST is selected explicitly by `--wave=<file>.fst`, sharing the same
static selection, aliases, slot timing, glitch mode and controls. Without
`--wave`, a source `$dumpfile("name.fst")` still writes VCD. FST `$dumplimit`
is a soft compressed-block limit: hierarchy, a block and finalization can make
the final file larger. Reader-based checks pass; viewer interoperability and
performance remain unconfirmed; M1 of the approved [P13 plan](notes/p13-waveform-viewer-plan.md)
checks them with the reader of the Surfer viewer. See [waveform options](REFERENCE_MANUAL.md#waveform-options)
and [execution evidence](notes/fst-execution.md).

### Why is a signal or transition missing from VCD?

Check the selected scope/depth, `--wave-scope`, dump on/off state and whether
the value changed. Ordinary output coalesces committed changes within a
slot; `--wave-glitches` retains supported intermediate changes. Unpacked
arrays and class/object observations have separate unsupported boundaries.
See [VCD limits](USER_MANUAL.md#record-vcd-waveforms) rather than assuming
that execution support also enables waveform tracing for every type.

### How do I stop a run that does not end?

`--max-time` limits design time (exit 4, or 0 with `--max-time-ok`);
`--max-wall-time` limits elapsed simulation execution, excluding compilation
(exit 4). Zero-time limits catch work that never advances design time (exit 5).
Ctrl-C requests an orderly stop (130). `--max-time-ok` does not waive
wall-clock, zero-time, resource or design errors. Compile-time hierarchy,
generate and constant-evaluation limits are separate frontend options
([reference](REFERENCE_MANUAL.md#frontend-elaboration-limits)); they reject with
exit 2 before simulation, and zero is not unlimited. See [run limits](USER_MANUAL.md#control-execution-and-resource-limits).

### Why can a process limit be reached with few initial blocks?

`--max-procs` counts unfinished runtime children, including queued and waiting
forked work, not just source initial blocks. Ended children return capacity
even if a retained record is still needed by descendants. This is different
from a memory/stack or instruction-count limit. See [the process-limit example](P1_FEATURES.md#live-runtime-process-limits).

### Does exit 0 prove my self-check passed?

No. It can mean ordinary finish, quiescence or an allowed time limit; the
harness must check expected output too. `$error` alone does not make this
simulator's OS exit code nonzero. Use an appropriate failing self-check such
as `$fatal`, and retain stderr. See [termination](REFERENCE_MANUAL.md#termination-and-exit-codes).

### How fast is it?

Read the dated [benchmark records](BENCHMARKS.md). Design size, frontend work,
execution, output, build mode and tool versions affect elapsed time.
`--stats=json` and PerfCount measure operation counts, not elapsed speed.
See the [SPI UVM timings](BENCHMARKS.md#p7-g6), the [Ibex and CVA6 comparison](BENCHMARKS.md#p15-coremark-2026-12-13) and the [25 fixed workloads](BENCHMARKS.md#p7-daily-2026-12-12).

### When should I try native C++?

Start with the VM for short feedback loops. Try `--tier=native` when long runs
or repeated tests can reuse a compiled design. Measure the first run and a
warm-cache run, and inspect `--report-tier` to see which processes ran generated
C++. [Native workflow](USER_MANUAL.md#native-workflow) · [Read the tier report](USER_MANUAL.md#read-the-tier-report)

### Does it use more than one thread?

By default one thread runs the simulation. With `--tier=native --sim-threads=4`, up to three workers may evaluate independent parts of eligible static islands. The simulation thread commits the results in order. The VM, tier checking and work with dependencies stay serial. A higher limit does not guarantee a speedup. [Parallel execution](notes/p6-parallel-execution-plan.md#implementation)

### Which platforms does it run on?

The repository targets Linux and macOS; the [build instructions](USER_MANUAL.md#build-and-version)
and committed CI/nightly workflows identify the supported compiler/configuration
checks. Windows support is unconfirmed. Do not substitute a host used for one
measurement for the complete supported-platform list.

## Development and contributions

### Does checking mutation anchors prove the tests catch mistakes?

No. `tools/mutants.py --check` only checks that replacements apply.
Detection requires compiling each selected mutant and running tests that fail
for it, then restoring the source/build. Keep the selected tests and logs;
[Validation](VALIDATION.md) distinguishes applicability from detection.

### Is the code written by AI?

Most is generated with AI tools, including Claude Code, Codex and OpenCode.
Commits record the tool/model in `Assisted-by`. Humans hold the specifications,
test expectations and review decisions; [AI Policy](spec/AI_POLICY.md) explains
the boundaries. An `ai` test marker does not mean human review is complete.

### May I include commercial simulator output or diagnostics in an issue?

No. Keep them out of issue bodies, comments and discussions, including logs,
screenshots, waveforms, attachments and linked resources. Anonymized excerpts,
summaries and third-party results are also excluded. Do not run a commercial
simulator for a report, and do not request such a run from another contributor.

Describe expected behavior in your own words with IEEE 1800-2023 clause numbers
and a minimal example you wrote yourself. Any execution evidence must come from
kirimasim or the project's documented comparison environments, with versions,
commands and the source commit recorded. Do not copy standard text, others'
code or private information. If prohibited material is encountered, do not
quote, summarize or incorporate it; ask the author or maintainers to address it.

All four [issue forms](../.github/ISSUE_TEMPLATE/) display this policy and require
a posting confirmation. Blank issues remain disabled for ordinary contributors.
These controls do not inspect content or completely prevent maintainer blank
issues, API/CLI submissions, or later comments and attachments. See
[GitHub's template configuration](https://docs.github.com/en/communities/using-templates-to-encourage-useful-issues-and-pull-requests/configuring-issue-templates-for-your-repository).

### How can I help?

Submit original minimal bug reports, expectation concerns and specification
proposals through [Issues](https://github.com/kurochan001/kirimasim/issues);
questions and ideas belong in [Discussions](https://github.com/kurochan001/kirimasim/discussions).
Pull requests are currently disabled. Include reproducible inputs, the clause
or contract in question, versions and permitted streams; follow the
[posting policy](#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue) and avoid private design data.
See [Contributing](../CONTRIBUTING.md).

### Can I print an array or a structure with `%p`?

Yes, for the [supported typed subset](notes/source-pattern-formatting.md).
Use `%p` for named record members and `%0p` for positional records. Constant
and runtime formats, file/string targets and eligible postponed output share
the same behavior. [This runnable example](P1_FEATURES.md#assignment-pattern-formatting)
shows records and a dynamic array. For [class handles](spec/SYSTEM_TASKS.md#39-p-and-0p), `%p` prints
the object's class and creation number. Two handles to the first `Item` object
both print `Item@1`. A null class handle prints `null`.

### Why does `%v` show `631` when `%b` shows `1`?

`%b` is the four-state projection. `%v` preserves the complete captured
strength interval: `[3,6]` is a known 1 whose possible ranks span Weak through
Strong, so it prints `631`. A non-net integral expression uses Strong fallback.
Vectors join scalar tokens with `_`. Runtime formats preserve net provenance;
pinned slang still rejects literal field widths such as `%0v`. See the
[example](P1_FEATURES.md#captured-strength-output) and [scope](notes/strength-format-execution.md).

### Why can a short pulse disappear through a specify path?

The [first scalar implementation](notes/specify-execution.md) uses the approved default inertial rule. Returning to the committed contribution before the pending leading edge cancels that pulse. An identical pending contribution keeps its deadline. A force clamps the public net while these underlying updates continue; release reads the current committed contribution. A distributed functional delay and a path deadline combine by their maximum within one cell; distinct cascaded cells clock their paths from each preceding public arrival. [Simple conditional/fallback paths](notes/specify-state-execution.md) read their conditions at changed functional arrival: an LSB of 1/X/Z enables a path; 0 disables it. A condition-only change does not retime pending output. [P6](notes/p6-timing-plan.md) added vector paths, conditional edge-sensitive paths, pulse control and the timing checks.
