# P1 supported features

**Implicit-container update (2026-11-06):** [Typed whole-value observers](notes/implicit-container-execution.md) now cover eligible static integral arrays/queues. The 596-source checks and separate migration of eleven old rejection judgments pass; selected, automatic/ref and other deferred forms remain work.

**Wildcard-function update (2026-11-05):** [Called container reads](notes/wildcard-function-dependencies.md) no longer cause false implicit-observer rejection in `always @*`. Four new Icarus-passing gaps close; actual container dependencies remained unsupported at that checkpoint.

**Comb/latch class update (2026-11-05):** [Argument-only implicit sensitivity](notes/class-implicit-execution.md)
now permits supported class operations in these bodies. Four new Icarus 13.0 gaps close;
the [separately approved migration](notes/class-implicit-expectation-migration.md) is applied as `4e177301`.
Unfiltered dev passes 12,140/12,140 with no failures/skips; external measurements retain their dates.

**Fixed probes (2026-11-19).** With slang `e81bcd25`, `dense_udp_coverage` passes. The dev comparison with Icarus 13.0 evaluated 187 of 188 inputs, excluded only `real_net` and found zero required gaps or independent failures. It retained 25 reference mismatches. [Probe results](measurements/2026-11-19/slang-e81bcd25-probes.json)


**Clocked class update (2026-11-04):** [Explicitly clocked object bodies](notes/class-clocked-execution.md) close three newly inventoried Icarus-passing gaps. The 180-probe inventory retains one required-scope gap, the independently failing dense UDP frontend timeout; full P1 coverage remains unconfirmed.

**State-dependent specify update (2026-11-03):** [Simple scalar `if`/`ifnone` paths](notes/specify-state-execution.md) now execute with functional-arrival condition snapshots, including X/Z enables and declaration-based fallback groups. P6 added conditional edge-sensitive paths.

**Scalar specify update (2026-11-02):** [module paths](notes/specify-execution.md) in the approved first scalar subset execute with fixed-strength functional drivers, delay selection, inertial filtering and force continuation. P6 completed the [timing features](notes/p6-timing-plan.md).

**November 4 checkpoint.** The [integration record](notes/main-integration-2026-11-04.md) gives the subsets and CI results for `91139559`.

[日本語](P1_SUPPORT.ja.md) · This English text is the main version.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](notes/phase-renumbering.md)).

The [approved P1 scope](spec/P1_SCOPE.md) runs its closed exit list and compares it
with Icarus Verilog 13.0 on 188 probes. Unsupported forms below remain unimplemented.
See the [comparison progress](notes/p1-icarus-progress.md) for measured gaps.
The remaining-work table separates P1 deferrals from support added in later releases.

The [source event-NBA stage](notes/event-nba-source-execution.md) `c4be8ade` adds
1,018 original designs, integrated with main fixes `9a81a55e` and `b91bd3d7`.
Historical rejection migration was approved and applied separately in `16c033a4`.
The [main-integration record](measurements/2026-10-27/nba-front-main-integration.json)
qualifies the pre-push checks; earlier measurements retain their original scope.

[Event-NBAs through fixed array refs](notes/event-nba-ref-arrays.md) now retain
formal dimensions, selectors and subarray base offsets through returned calls.
Whole-array updates share one countdown; invalid indices preserve the control.

[Packed-parent ref destinations](notes/event-nba-ref-windows.md) also retain the
parent offset and width, clipping runtime children inside that parent before
capturing their writes. Neighbouring fields and array elements remain outside
the write, including for invalid or partially valid child positions.

[Delayed whole-value NBAs through scalar refs](notes/delayed-ref-nba.md) now
capture static destinations through returned and forwarded calls, including
selected static array actuals and typed container snapshots (N01 scalar form).
[Selected ref destinations](notes/delayed-ref-selections.md) now also support
fixed-array elements/whole arrays, subarray forwarding and bounded packed
selections with captured indices and current-neighbour preservation.
The same selected destinations take NBAs without a delay (`nba.ref.elem`,
`nba.ref.bits`), applied in the NBA region of the issuing slot, or Re-NBA
from a program; `tests/cli/run_ref_nba_selection_tests.py` checks them.

This inventory includes main commits `a8bb17cc` (container conditionals) and
`7bc5fa85` (captured NBA payloads; source event-NBA was unfinished there), with an
[integration record](measurements/2026-10-27/conditional-nba-main-integration.json).

The October 27 tier 1 checkpoint included process-limit
implementation `624123b2` ([integration record](measurements/2026-10-27/process-limit-main-integration.json))
and class-static
implementation `9e6a149d` ([integration record](measurements/2026-10-27/class-static-main-integration.json)).
The earlier main baseline `ca72b91f` includes
[event initialization copies](notes/event-initializer-execution.md); main now also supports
[non-parameterized class static properties](notes/class-static-execution.md).
The supported range also includes automatic
scalar/fixed-array event defaults, retained task/fork extents, published
instruction-point event collection, fixed-array ports and element-wise net resolution, runtime array reduction/ordering/min/max, multidimensional integral
binary input, fixed-aggregate bit queries, heap-backed file-monitor lifetime checks, dynamic arrays
and queues, wide three-state masks, whole-aggregate blocking timing, value capture before target effects, repeated blocking
event controls, corrected integral `$fread`
copyback, delayed NBA snapshots,
bounded packed selections and mixed named-event waits. The strength-interval
API and [partial directed MOS source execution](notes/source-mos-execution.md)
and [source passive switches](notes/source-passive-execution.md) are documented separately;
[Registered-net force and captured strength formatting](notes/strength-format-execution.md) are connected; broader partial port identities remain work. Check `kirimasim --help` for a build's options and
`--version` for its revision. The [validation guide](VALIDATION.md) describes the test populations and how to reproduce each comparison.

The automatic-event implementation was [published on main as `304e1aec`](notes/automatic-event-main-integration.md); this is a dated checkpoint, not the latest source revision.

P1 was judged complete on 2026-11-15 at `241e6aaf` ([M8 report](notes/p1-m8-report.md)). “Supported” below means that the listed forms can be
lowered to SIR and run by the interpreter, with tests in this repository.
It does not promise every combination of those features. Acceptance by
`kirimasim parse` only establishes front-end acceptance, not execution
support. The [specifications](spec/SIR_SPEC.md) also describe planned work;
this document lists what is implemented now.

For runnable examples of recent additions, see [P1 features](P1_FEATURES.md).
For build instructions and completion criteria, see the [README](../README.md).

`string.atoreal()` reads one leading sign again (VALUE_SEMANTICS.md 7.6,
approved 2026-10-28); the four population tests that failed on `13fe2b65`
and in the [dependency comparison](notes/slang-e2d1021-update.md) pass.
`atoi`, `atohex`, `atooct` and `atobin` read a leading minus as slang does
(VALUE_SEMANTICS.md 7.6, amended 2026-10-28); the six population tests that
expected 0 for a negative string accept either reading since kirimasim-tests
`41085fe3`. String-method support below is a tested subset.

## Language and execution

| Area | Supported forms | Important limits |
| --- | --- | --- |
| Front end | Preprocessing, parsing, type checking and elaboration through pinned slang ([ledger](notes/slang-patches.md)) | slang accepting a construct does not make it executable in kirimasim |
| Hierarchy | Modules; `input`, `output`, `inout`, also of selected bits and of several signals, `.p({a, b[5:2]})` ([rules](notes/multi-signal-ports-proposal.md)); `ref` ports of every variable type, connected to a variable, an element or a member ([rules](spec/SIR_SPEC.md#35-collapsing-ports)); parameters, `localparam`, `defparam`; generate blocks; instance arrays; hierarchical names. An `input` port of a real, string, queue, dynamic array or unpacked-structure type declared with no `var` keyword runs as the variable that `input var` declares (rule approved 2026-11-12: 23.2.2.3 makes such a port a net, which 6.7.1 allows only for 4-state types; slang takes the declaration, and the port has one source, its connection) | `ref` ports of an array with other bounds than its variable, of an element whose index is not constant, and of a part of a variable of the module remain unsupported; static partial `inout` connections use the [documented physical-identity subset](notes/partial-inout-port-execution.md) |
| Shared declarations | Packages, imports, `$unit`, interfaces and modports | Virtual interfaces run since P5 ([exit record](notes/p5-exit.md)); source class objects and static properties, including those of parameterized classes, have the execution subsets below |
| Configuration and module timing | Source-level configs, top selection and bindings; specparams; the [first scalar specify module-path subset](notes/specify-execution.md), including edge qualification, twelve-transition delays and force continuation; [simple conditional/fallback paths](notes/specify-state-execution.md) | Vector and conditional edge-sensitive paths, pulse control, timing checks and [SDF annotation](notes/p6-sdf-execution.md) run within the P6 subset, also when other nets are [joined to a path's destination](notes/p6-acceptance-execution.md). Since 0.7.6, `--libmap` reads library map files and `-L` sets the search order ([CLI](spec/CLI.md)). |
| Integral values | Arbitrary-width 2-state and 4-state values, signed and unsigned arithmetic, X/Z propagation and conversions | Practical memory and execution limits still apply |
| Other scalar values | `real`, `shortreal`, `realtime`, `string`, named events, null and non-null `chandle` values exchanged with scalar DPI-C imports | DPI-C imports, exports and import tasks run since P5 ([reference](REFERENCE_MANUAL.md#dpi-scalar-imports)); the forms left for later are in the [P5 exit record](notes/p5-exit.md#left-for-later) |
| Aggregates | Packed/unpacked structures, packed unions, packed and unpacked tagged unions ([rules](notes/tagged-unions-proposal.md)), fixed unpacked arrays, multidimensional arrays, static and automatic arrays of structures, unpacked array parameters; slices of fixed-size arrays (`a[l:r]`, `a[b+:w]`, `a[b-:w]`) read, written, compared and passed to input/output/inout | Dynamic arrays/queues have the tested subset below; associative arrays run ([SIR_SPEC](spec/SIR_SPEC.md), [changelog](../CHANGELOG.md)); untagged unpacked unions run ([changelog](../CHANGELOG.md)); a slice is not taken as a `ref` actual, by array methods or as the target of a stream |
| Enumerations | Enum values and `first`, `last`, `num`, `name`, `next`, `prev` | Runtime `next(n)` / `prev(n)` counts are converted to 32-bit unsigned values; see the example guide |
| Expressions | Arithmetic, bitwise, logical, reduction and comparison operations; shifts; ternary expressions; concatenation, replication, casts, `inside`, wildcard equality, assignment operators, increments, assignment patterns, `tagged` expressions and `matches` in the conditional operator | A constant in a pattern must be integral (12.6) |
| Selections | Packed bit/part/indexed-part selects, packed dimensions, fixed unpacked-array indexing, structure members; runtime writes/compound reads inside a statically bounded packed member or part, including NBA/delayed NBA | When the parent is chosen at run time too, reads and writes of a bit or an element work, and so does a runtime part-select that is read. Writing a runtime part-select of such a parent, and a runtime select written in a constant parent outside storage, are unsupported |
| Streaming | `>>` and `<<` with constant slice sizes; operands of every bit-stream type, also with dynamically sized parts; unpacking into integral, fixed-array and structure targets, including widths above 64 bits, and into targets that contain streams, each reordering its own share; `with` ranges of dynamic arrays and queues, and strings as targets; blocking and nonblocking assignments, including delayed streaming NBAs | Automatic targets cannot receive an NBA |
| Branches and loops | `if`, `case`, `casez`, `casex`, `case inside`, `case … matches` and `matches` in `if`, `randcase`; `unique`, `unique0`, `priority` reports; `for` (including `for (;;)`), `while`, `do`, `repeat`, `forever`, `foreach`, `break`, `continue`, `return`; `wait_order`; `randsequence` with `rand join`, arguments, return values and recursion (P16 M7) | In `randsequence`: a `rand join` of a production with a `ref` argument or of itself; in a production that generates itself, a process that outlives it and uses an automatic variable around the statement, and, in a function, a `disable` of a block around the statement |
| Procedures | `initial`, `always`, `always_comb`, `always_latch`, `always_ff`, `final`; named programs and anonymous-program subroutines | Programs use Reactive/Re-Inactive/Re-NBA and program completion rules; `final` cannot wait |
| Assignment and delay | Blocking and nonblocking assignment; scalar and whole-aggregate blocking intra-assignment delay/event/repeat controls, `#` controls, time units/precision and rounding, min/typ/max selection; delayed NBAs to runtime fixed-array elements, packed bit/part selects and concatenations; fixed-array/unpacked-structure delayed NBA snapshots; NBAs with and without a delay through scalar/fixed-array refs to static storage, including packed selections; source event-NBA with retained values/count/targets, signal/named/expression controls and guards; NBAs to string characters with a delay, an event control or neither, through variables, string-array elements and `ref static` strings, written into the string held when they apply (SCHEDULER_SPEC.md 13); writes, plain or NBA, to a bit or element chosen at run time inside a packed element chosen at run time, an invalid index writing nothing | Event-NBA managed-event value forms remain unsupported or unconfirmed; automatic NBA targets remain illegal; a runtime part-select inside a packed element chosen at run time is unsupported |
| Event controls | Signal edges, integral expressions, `iff`, `wait (expr)`, named events mixed with signals/watches, per-item named-event `iff`, `->`, `->>` with a delay or an event control, `.triggered`; runtime fixed-array named-event selections; events as values: assignment, comparison, conditions, arguments, returned values, members of structures and classes, and `null` (15.5.5) | Existing variable-write restrictions on event/wait conditions remain. Integral computed/runtime-selected `always_ff` events use the typed-watch subset below. Events as elements of dynamic arrays, queues and associative arrays, `%p` of an event, and an event property of a class as a `ref` argument remain unsupported |
| Concurrency | `fork` / `join`, `join_any`, `join_none`, `wait fork`, `disable fork`, parent execution of fork-local declarations with shared static storage, shared lexical automatic capture, disable of named sequential/parallel blocks and tasks | Capture follows the typed subset below; object/event boundaries and automatic event limits remain as listed below. [Named-fork scope activity](notes/named-fork-disable-execution.md) retains descendants after scope/call exit |
| Subroutines | Static/automatic functions and tasks, recursion, default arguments, `input`, `output`, `inout`, `ref`, `const ref`; fixed-array, unpacked-structure and array-of-structures arguments/results, including `ref`/`const ref`/`ref static` structure arguments (one reference per member); [aggregate return variables follow the function lifetime](notes/static-aggregate-return-lifetimes.md); tasks that wait | No slice as a `ref` actual (whether 13.5.2 allows one is not confirmed) |
| Nets and resolution | `wire`, `tri`, `wand`, `wor`, `tri0`, `tri1`, `supply0`, `supply1`, `uwire`; multiple drivers and drive strengths | Nets of user-defined nettypes and of unpacked structures run too ([record](notes/nettypes-proposal.md)); so do `interconnect` nets ([record](notes/interconnect-proposal.md)); `trireg` runs since P6 M5 ([record](notes/p6-charge-storage-execution.md)). Eligible four-state input/output ports with matching width/signedness/domain use per-bit effective wire/tri, wired, pull or supply kinds, including fixed-array elements and static packed parts/concatenations ([scope](notes/port-kind-execution.md)). [Integral conversions](notes/converting-port-execution.md) use strong directed carriers, including explicit casts. [Static partial inout](notes/partial-inout-port-execution.md) uses physical identity too. Nonintegral conversions and force-observable identity connections retain limits. A `uwire` that is not merged with the net at the other side of a port gives a warning |
| Continuous drivers | Continuous assignments and their rise/fall/turn-off delays, including net declaration assignments | A delay on a net declaration such as `wire #5 n;` applies to the resolved net. [Net delays](notes/p6-module-paths-execution.md) |
| Primitives | Built-in logic gates and pulls; six directed MOS and six passive switch kinds on eligible fixed terminals; combinational/sequential UDPs | Switch support is partial: broader partial/retained ports remain; no UDP instances with unconnected ports |
| Net aliases | Whole nets, parts, concatenations and arrays of compatible nets | [P6 alias and port rules](notes/p6-charge-storage-execution.md) apply bit by bit. Incompatible net types remain errors. |
| Procedural drivers | `assign` / `deassign`, `force` / `release` on supported integral targets | No whole-unpacked-array target; constant array elements and nets connected through ports are supported |
| Assertions | Immediate `assert`, `assume`, `cover`; deferred immediate assertions (`#0`, `final`); [selective pending-report cancellation by label](notes/deferred-label-cancellation.md) | P5 added [single-clock concurrent assertions](spec/ASSERTION_COVERAGE_SPEC.md). In 0.7.1, sample histories accept event lists and `$past` accepts a gate. In 0.7.2, unary operators can be applied to sampled-value calls. Predicates also accept `$countones`, `$countbits` and automatic functions that compute integral results solely from integral value inputs and constants. A predicate can select a packed bit or a fixed unpacked array element with a [sampled run-time index](https://github.com/kurochan001/kirimasim/issues/228), including in `$past`. Since 0.7.4, a property may use any clocking event as its clock, and `#1step` inputs of a clocking block as operands ([example](P1_FEATURES.md#clocks-of-concurrent-properties)), procedures may contain concurrent assertions and `expect`, and wait for sequences ([example](P1_FEATURES.md#assertions-started-by-procedures)). Since 0.7.5, the clock may be any event control, and predicates read elements of queues, dynamic and associative arrays and call functions that keep no state. Since 0.7.6, operands may be `real`, predicates may call DPI-C functions imported with `pure`, and subroutines called by match items may have `ref` arguments. A deferred assertion action cannot call a task that may wait. |
| Scheduler | All time-slot regions and the reference scheduling algorithm. Clocking blocks support input, output and inout signals. | Clocking events accept `iff` and terms joined by `or` or a comma. Inputs can sample pure integral expressions, including hierarchical reads. Outputs accept a `#1step` skew. Edge skews remain unsupported. [Clocking and assertion limits](REFERENCE_MANUAL.md) |

The [NBA payload foundation](notes/event-nba-payload-foundation.md) adds
kernel-owned value capture, later readiness and common pending issue order.
Its 24 independent tests do not enable source event-controlled NBA. The
[concrete-control core](notes/event-nba-concrete-controls.md) adds persistent fixed-slot
and named-event subscriptions, full-width counts and retained callback origins.
The main [expression-monitor checkpoint](notes/event-nba-expression-monitors.md) adds
shared evaluation, retained dynamic dependencies and grouped heap/activation
notifications. That checkpoint preceded the typed SIR/VM work below.

The [typed SIR/VM checkpoint](notes/event-nba-sir-execution.md) `6f43e387` adds the typed
instruction/layouts, verifier/text and fresh callback bridge for original native
SIR. It did not enable source event-NBA. The [source stage](notes/event-nba-source-execution.md)
now exercises capture order and fresh callbacks with all 21 local CI checks passing;
see its remaining boundaries and unexplained reference observations.

### Class static properties and remaining object boundary

A [static property](GLOSSARY.md#class-static) belongs to shared class storage, while an
instance property belongs to an individual object; support for one does not imply
support for the other.

[Non-parameterized static properties](notes/class-static-execution.md) use ordinary
typed slots and pre-time-zero initialization, including unreferenced declarations.
Qualified/aliased/inherited access, hidden redeclarations and static methods share
the same lowering paths as other static variables. Supported types include packed
2/4-state values, real/shortreal, string, event, fixed arrays, supported unpacked
structures and integral queues/dynamic arrays. Waiting tasks, NBA, sensitivity and
argument directions retain the existing restrictions of each type.

Each [specialization of a parameterized class](notes/p5-generic-class-statics-proposal.md)
has separate storage for the static properties it declares. All instances of the same
specialization share those properties. Inherited names use the declaring class's storage.
Generic static methods can also run without an instance. [Source class execution](notes/class-source-execution.md)
supports canonical handle types/specializations, staged construction, typed
properties and fixed elements, inheritance, virtual/direct calls and waiting
tasks, interface views, covariant results, shallow copy, function-form casts,
object seeds and typed lifetime/GC through the shared VM.

[Explicitly clocked object bodies](notes/class-clocked-execution.md) now run
property reads/writes, calls, allocation and ordinary scalar/vector NBA payloads
under ordinary signal triggers, including supported guards and expression events.
Object-dependent trigger evaluators and implicit sensitivity remain bounded.

The following parts of the [class runtime contract](notes/class-runtime-proposal.md) apply to instance properties.

- A [`ref` or `const ref` argument of a function or task](notes/targets-proposal.md) can name a non-const integral, `real`, `shortreal`, `string` or container property, including fixed-array elements and structure members.
- Nonblocking assignments can update an instance property of an integral or real type, a string or a handle (class, interface class, `chandle`, virtual interface), including fixed-array elements, structure members and packed selections, and a whole fixed-size array or structure of these. With a delay or event control, the update [keeps the original object and indices](../tests/cli/run_sir_file_tests.py) and changes only the selected bits at delivery (8.29, 10.4.2). The object and a handle or string that waits to be written stay alive until then. Events, queues, and dynamic and associative arrays remain unsupported as nonblocking targets.
- Blocking writes can select bits, parts and packed members. For a fixed array of containers, `obj.pool[port].push_back(pkt)` changes only the selected queue. Bounded queues, dynamic arrays and associative arrays also support their corresponding methods on selected elements.
- Objects support `event` fields and arrays of them. A procedural `wait (obj.ready)` can resume when the field changes. [Ordinary observers](notes/class-independent-observers.md) include signal and event waits, monitors and eligible event-controlled NBAs. An `always @(...)` can wait for a property or an event of an object. An `always_ff` on a property, an `iff` that reads one in an `always`, `@*` and continuous assignments must remain independent of object state. All of these may observe a handle itself: `@h` waits until it names another object, and `assign idle = h == null;` follows it. References in observer evaluation and event-controlled NBA payloads remain restricted.
- Designs with objects can use `force` and `release` on nets and variables and procedural `assign` and `deassign` on variables. The override must be independent of objects, including functions called directly or indirectly by its right-hand side. Nonstandard `--init-values` overrides remain unsupported with objects.

The [46-program investigation](notes/class-execution-investigation.md) records earlier results.

A failed [task cast](notes/targets-proposal.md) reports a run-time error and leaves the destination unchanged. Execution continues.

### UDP input counts and compilation limits

The fixed 32-input evaluator/transport limit is removed. [106 original sources](notes/wide-udp-inputs.md)
cover counts through 257, and independent kernel/SIR tests cover wide terminal
matching, state order and operand validation. Direct kernel/reference checks
also use 65,537 inputs; source compilation at that count is unconfirmed.
The previously timed-out 33-input hold-row probe passes with [slang `e81bcd25`](notes/slang-e81bcd25-update.md). Larger dense tables have no measured compilation-time bound here.

### Aggregate assignment capture

Blocking and nonblocking aggregate assignments capture every RHS value
before runtime target selectors. Container leaves snapshot before later
pattern members can mutate their source. Whole fixed subarrays selected
at run time, including structure elements' array members, use the same
stores for ordinary assignment, NBA and delayed NBA. Automatic/static
functions can return structures with fixed-array members. Explicit automatic
structures now also support [fixed leaf-array members](notes/automatic-struct-array-members.md),
including nested records, typed copies and retained captures. Automatic arrays of
structures have a frame variable per member with the array's dimensions.
The [72 original source cases and verification](notes/aggregate-value-capture.md)
cover these forms. Another [74 original cases](notes/blocking-aggregate-timing.md) cover
whole-aggregate blocking delay/event/repeat, per-activation typed snapshots
and differing-bound structure copies. The event-NBA source stage is described above.

### Repeated blocking event controls

Blocking intra-assignment `repeat(count) @(...)` retains the RHS and count,
then chooses its target after waiting. Nonpositive/X/Z counts skip all event
waits, preserving count width and signedness. Named, mixed, watched and guarded
events use the existing wait machinery. The [75 original source cases](notes/repeated-event-controls.md)
include automatic targets, real/string values, packed concatenations and
container snapshots. Whole fixed arrays and unpacked structures now use the
same blocking timing rules. The event-NBA source stage is described above.

### Strength-resolution kernel

Three-state gates now carry their L/H side masks through wide vectors, including
unaligned 64-bit boundaries. Another [73 original cases](notes/wide-gate-strength.md)
match both measured Icarus versions. Masked and unmasked drivers share the
existing kernel resolver; this is not arbitrary MOS interval transport.
Delayed three-state outputs on resolved packed nets now propagate value and
both side fields as one owned state. Same-projection changes, cancellation,
equal pending deadlines, zero delay and short-circuit control blocks are covered
by [240 original sources and three direct tests](notes/delayed-gate-state-execution.md).
The exact expectation-only migration was separately approved and integrated;
all 21 local-CI checks now pass with zero failures and the same two known skips.

The shared kernel now exposes complete strength intervals before four-state
projection, following the approved VALUE_SEMANTICS 5.2–5.4 rule. Five added
unit tests compare full endpoints, including 158,400 interval pairs under
11 net kinds. Four compiled mutations pass the old value-only tests but
fail the new range assertions. See the [API and evidence](notes/strength-range-foundation.md).
This resolver is the foundation used by the complete-range publication,
SIR/VM transport and source MOS/passive-switch execution described below.
[Captured strength formatting and registered-net source force](notes/strength-format-execution.md) now use this interval transport.
The [MOS/switch investigation](notes/mos-switch-investigation.md) preserves
28 exploratory reference programs and the remaining semantic questions;
these observations are not additional implemented features or approved oracles.
The [complete execution contract proposal](notes/mos-switch-proposal.md) is
approved on 2026-10-25, including startup and full-strength timing decisions;
its full implementation remains work.

The [2026-10-30 force foundation](notes/strength-force-foundation.md) adds
native node-level force batches, virtual-root propagation and synchronous
release from current underlying contributions. Independent value and scheduler
tests cover the shared kernel. The [source/SIR force bridge](notes/strength-format-execution.md) is now connected. Existing rejection expectations have a [separate migration review](notes/strength-format-expectations.md).

The [pure MOS value-operation foundation](notes/mos-strength-operations.md) now
covers all six MOS kinds and signed identity/nonresistive/resistive transfers.
Ten new tests check all 120 intervals and 11,520 control/device combinations;
nine compiled faults are detected. This is a C++20 kernel/value-semantics
component. [Typed strength SSA execution](notes/strength-ssa-execution.md) now
connects make/MOS/projection through the VM, with 13 tests, 2,034 hand-built
VM designs and nine caught compiled controls. Full local CI passes all 21 checks.
[Complete net publication](notes/strength-store-publication.md) now stores
published intervals in each Context and commits all ranges/values before callbacks.
Nineteen new publication/width tests and sixteen compiled controls pass; full local
CI passes all 21 checks. [Physical origin execution](notes/strength-driver-execution.md)
now adds stable driver tables, per-scalar inertial updates, coalesced Active work
and independent-node resolution through that publisher. Sixteen new tests and
thirteen compiled controls cover complete ranges and timing. Full local CI passes all 21 checks.
[Declared-network SIR execution](notes/strength-network-execution.md) now connects
verified static nodes/origins, captured load, scalar drive/delay and separate
strength sensitivity through the VM to those shared kernel APIs. Nineteen new
tests include 13,465 hand-built SIR executions; sixteen compiled controls pass.
Full local CI passes all 21 checks.
[Directed MOS source execution](notes/source-mos-execution.md) now adds front
lowering, owned ordinary-driver import and separately captured controls. Its
154 new source designs and six boundaries pass, with eleven compiled faults
caught. Icarus 13.0 matches 113 complete designs; 41 observed index/startup/transition
differences are recorded. The historical nmos CLI rejection migration is applied separately on main
(`6f301460`). Registered-net force/release and full strength formatting are connected in the [later integration](notes/strength-format-execution.md); broader partial/retained port identity remains incomplete.
[Passive kernel execution](notes/passive-network-execution.md) now adds exact
physical-origin paths, uncertain-edge worlds and scalar conduction timing to
the real scheduler/publisher, with nineteen tests, 14,445 reference states and
28 compiled faults caught. [Passive-edge SIR execution](notes/passive-sir-execution.md)
now connects verified edge tables and owned scalar control/delay instructions
through tier 1, with seven tests including 4,560 independent reference designs.
[Source passive execution](notes/source-passive-execution.md) now lowers all six kinds,
including static selections/concatenations and 1/9/65/129-bit arrays. Its 143
original source designs pass, and nine compiled new/reused faults are caught.
Independent graph groups retain one atomic publication. Icarus 13.0 compiles
135 designs and matches 110; vector-control/startup/mixed-wired observations
remain recorded. The 87-probe gaps fall to eight against both references.
Historical tran rejection expectations were separately approved and migrated
in `77c9d188`, with all source inputs unchanged. The [October 26 integration record](notes/main-integration-2026-10-26.md) preserves the earlier switch results.

### Fork-local declarations

Declarations use the parent's lifetime/initialization path rather than becoming
children. Static storage is shared; uncaptured automatic initialization runs
per entry, including declaration-only forks. [Seventy-two source cases and limits](notes/fork-local-declarations.md)
cover eight contexts and typed storage. The subsequent source-capture work below
supports shared automatic variables. [Automatic scalar/fixed-array event
defaults](notes/instruction-event-execution.md) now construct fresh objects per
entry and preserve retained descendants. [Scalar/fixed-array event inputs](notes/event-input-execution.md)
share object identity across calls and retained descendants. [Declaration initialization](notes/event-initializer-execution.md)
also shares the object, including null and fixed-array patterns.
[Automatic structure event fields](notes/automatic-struct-events.md) now use the same typed storage,
including nested records, initialization and input copies, waits and retained descendants.

### Automatic-storage execution boundary

Each [activation](GLOSSARY.md#activation) owns one invocation’s automatic storage, and
retained references or fork captures can keep it alive after the original call returns.

Context-local generational scopes, shared bindings, leases, readonly rights
and typed roots have [14 original tests and a full kernel-storage generation probe](notes/automatic-storage-foundation.md).
The [wait-dependency connection](notes/automatic-storage-observation.md) adds
14 tests, [SIR metadata/verifier](notes/automatic-sir-metadata.md) 16,
[value transport](notes/automatic-vm-frame-access.md) seven,
[environment construction](notes/automatic-vm-environment.md) 21 and
[scoped references](notes/automatic-vm-scoped-refs.md) 11.
The [Interpreter adapter](notes/automatic-vm-execution.md) now executes valid
represented homes, scope entry/exit, shared fork environments, current-task
callbacks and immutable refs. Nineteen execution tests cover calls/copyback,
reentry, all joins, typed roots, cancellation, program completion and resource
failure; 14 compiled controls are detected. Ordinary frames share the layout
and value boundary without a mirrored scoped value.
Front now [lowers shared lexical capture from source](notes/automatic-front-capture.md):
186 new designs and a full-field/extent checker pass, and five compiled faults are
detected. At that capture checkpoint, the automatic-fork probe passed and the historical
Icarus-13-passing gap count was 21. The [current comparison](notes/icarus-13-comparison.md)
has seven gaps against each reference. The three historical rejection checks were migrated
separately in approved commit `11096dc3` without changing their source fixtures.
The [managed-event kernel checkpoint](notes/managed-event-registry.md) now supplies
generational identity, runtime pins and retained-scope event roots, with 20 tests
and a full 32-bit generation audit. The [runtime ownership checkpoint](notes/managed-event-runtime.md)
now supplies typed kernel wait/trigger/monitor operations and automatic pending-operation
pins, with 23 new tests and 16 caught compiled faults.
[Typed field providers](notes/event-activation-roots.md) and
[SIR event execution in the VM](notes/event-vm-boundaries.md) now connect typed
storage, waits/triggers and object-read capture at existing region/slot collection
boundaries. Ordinary/captured arrays and input/return transport are tested in
hand-built SIR. The subsequent [automatic-event checkpoint](notes/instruction-event-execution.md)
implements fresh scalar/fixed-array declaration defaults, complete native/SSA/transfer
publication for the currently supported event SIR, and collection before physical-row
growth. Twelve VM tests contain 32 verified designs; 176 new generated source designs
and 12 compiled controls pass. Container heap timing and final exclusions remain in
force. One [historical rejection-oracle migration](notes/automatic-event-expectation-migration.md)
was approved and applied in `4ba6b63d`. [Source event inputs](notes/event-input-execution.md) now use this typed transport,
including waiting calls and deferred snapshots. [Declaration initializers](notes/event-initializer-execution.md)
now use the same typed copy entry for scalar values and fixed-array patterns.
Automatic structure event fields now use the same typed capture/root path
([source checkpoint](notes/automatic-struct-events.md)); object/ref interfaces and the broader
event value model remain partial. Conservative SSA retention is bounded by typed
body words, not minimal last-use liveness. See the note for limits and measurements.

Source [runtime fixed-array event selections](notes/indexed-event-execution.md)
now pass 160 original designs and 16 strict policy boundaries, with four compiled
faults caught. This covers loaded named/mixed waits, delayed targets and explicit
`.triggered`; constant valid operands retain existing dumps. The historical CLI
input is preserved byte for byte. Its [separately approved migration](notes/indexed-event-expectation-migration.md)
adds one acceptance entry and removes six obsolete diagnostics. At that earlier
checkpoint all 14 CLI tests and all 21 local CI checks passed; dev/ASan/UBSan
passed 5,139/5,141 and release 5,140/5,142, with zero failures and two known skips
per preset. The later source-passive checkpoint has the two separate historical
tran-rejection failures described above.

### Fixed-array ports and net arrays

Whole fixed-unpacked input/output ports and compatible net inout connections
execute in declaration order, including differing bounds/directions and rank
two. Copies capture the complete RHS first. Typed alias views, element-wise
strength resolution, sparse private drivers, constant-element force/release
and inertial delay, unconnected defaults and pulls share the existing kernel.
Supported integral/real/shortreal/string values and program origin are retained.
See [implementation and 358-source validation](notes/fixed-array-port-execution.md).
`ref` ports came later (see "Hierarchy" above). Strict two-state-net/chandle-port diagnostics stay enabled.

### Program completion

Programs: initial procedures and continuous assignments use the reactive set,
and calls/forks inherit the caller's group and originating program.
`$exit` ends that origin's initial threads and descendants, and is ignored
outside a program-initial thread. Once all initials of a program end, its
remaining descendants end; after all programs with initials end, simulation
finishes and runs final procedures. Empty programs cause no automatic finish.
The [program matrix](../tools/gen_program_execution_matrix.py) covers 124
suite cases; seven kernel tests and a SIR test cover lifetime, reuse and
metadata. The CLI checks 15 illegal-input cases and two program identities.
Class combinations follow the [source subset](notes/class-source-execution.md).
Program completion adds no broader clocking or concurrent-assertion support.
VCD dumps program and interface instances as module scopes that count as
levels of instances (WAVEFORM 2).


### always_ff expression events

[Typed watches and limits](notes/always-ff-expression-execution.md) support a
leading explicit event control on computed expressions, runtime bit/array
selections and functions without writes to external variables or nets, mixed with fixed items, edges and iff. ff keeps
single-writer/no-additional-wait rules and helper frame ownership; watches arm
before the first initial. The 814 sources, ten units and twelve built mutation
controls cover four-state/wide values, private function locals and heap
rebinding. Existing class/event observation boundaries remain in force.



### Fixed-array element net ports

[Static physical mappings](notes/array-element-port-execution.md) now connect
eligible four-state input/output formals to fixed-array leaves, packed
selections and concatenations. Alias bounds map in source declaration order.
[Effective net kinds](notes/port-kind-execution.md) now include wired/pull/supply
kinds per connected bit, with one implicit root per identity component.
Strength origins and untouched elements/bits are preserved.
[Converting integral input/output ports](notes/converting-port-execution.md)
instead retain strong directed value carriers. [Static partial inout](notes/partial-inout-port-execution.md)
uses identity without value carriers. Force-observable
identity nets and array clocking sources retain their boundaries.


## Dynamic-container foundation

The [execution amendment](notes/dynamic-containers-proposal.md) was approved
on 2026-10-23. `Context::heap()` implements typed container storage, deep
copying, stable element cells, bounded queue mutation and exact tracing.
Allocation failures roll back new objects; reclaimed entries use generations
so stale tokens cannot name replacement values. These are kernel APIs,
covered by [15 original unit tests](../tests/unit/heap_test.cpp),
[16 conversion/snapshot/descriptor/observation tests](../tests/unit/heap_conversion_test.cpp) and an independent
[`valsem` container model](../src/valsem/include/kirimasim/valsem/containers.h).
The 100-sample check passed 2,520,000 operations; all six deliberate heap
mutations were caught. The heap matrix is included in nightly reference checks.

Copies now accept equivalent nested queue shapes with different capacities;
each retained level uses the destination capacity and propagates truncation
warnings. Shape equivalence is registered once without runtime allocation or
native recursion. `Heap::snapshot` preserves the actual source type/capacity.
The new tests cover 432 type/bound/value combinations, nine value-entry paths,
branching aggregates, 2,500 nested levels and allocation failure at every
stage of ten copy/mutation/snapshot paths. Six additional conversion mutations
were caught by actual heap assertions, and the restored baseline passes.

Typed container descriptors, receiver refs, 17 SIR operations (16 at the
2026-10-23 foundation, plus `container.swap.values` since 2026-10-25), verifier
and text support are implemented ([SIR_SPEC 5.8](spec/SIR_SPEC.md#58-typed-container-encoding-approved-contract-of-2026-10-23)).
Ten new SIR tests cover 96 positive type/bound combinations, 49 malformed
cases, argument bindings and fixed arrays of container receivers.
The VM now dispatches all 17 instructions to the shared heap. Its
[25 independent SIR tests](../tests/unit/vm_container_test.cpp) cover 216
element/bound/storage combinations, 72 ref-call combinations, selected fixed
arrays, detached cells across task waits, packed writes against `valsem`,
argument side effects, invalid indices, method warning positions and errors.
Actual variable types survive equivalent ref formals, empty values and
selection through forwarded array refs. Size errors and heap allocation
failure map to Error/ResourceLimit with source positions; method warnings
are given once per source position. Eight deliberate VM mutations were caught.

Automatic collection now runs at drained region/slot boundaries. Typed roots
cover slots and fixed arrays, live process/task activations, references to
detached cells, deferred call arguments, NBA snapshots, pending drivers and
held storage. Primitive words are never guessed to be handles. Tests exercise
24 repeated replacement/churn combinations, 12 NBA cases, eight fixed-array
cases, 16 deferred-call cases and root-only changes; pool tables stay bounded
over 100 rounds. Failed marking retains every value. No collection runs inside
a process callback, after termination is requested or during final cleanup.

The heap also exposes read/change hooks: container structure and individual
cell values have distinct identities; notifications follow committed changes,
while equal normalized writes, failed operations and invalid selections do not
emit changes. Five tests cover 40 write combinations, queue bounds, nested
values, failures and hook ownership/isolation. Eight observation mutations were
caught by actual assertions. The scheduler now captures typed heap reads during
monitor evaluation, keeps weak object/cell watch markers and queues notices in
the shared change order. Dependencies reattach after selection or binding
changes; detached cell refs retain their own identity. VM guard/watch calls and
forwarded refs use the same mechanism. Private containers of called functions
are excluded, while global and direct hierarchical reads remain dependencies.
Five new scheduler tests cover precise reevaluation, cancellation/reuse,
bounded lists, hook ownership and resource failures. VM tests add 16 private/
global/hierarchical cases, eight direct/called wait cases and four cleanup/
failure cases. Eight deliberate monitor mutations were caught.

Nonblocking assignment to a dynamically sized array element is illegal
(6.21, 10.4.2), including through a cell ref. Slang rejects direct source forms;
the VM gives the same reason for hand-built SIR. Element NBAs are not a missing
P1 feature. Whole-value NBAs to eligible static variables are a different case.

Front lowering now connects the shared heap to executable SystemVerilog.
The [original source matrix](../tools/gen_dynamic_container_matrix.py) has 240
cases: eight execution contexts, five integral widths (1, 4, 32, 65, 129),
two/four-state elements and additional mechanism combinations.
A [sequence matrix](../tools/gen_container_sequence_matrix.py) adds 256 cases
across the same eight contexts and six widths (also 64), for 496 source cases
in total. It checks fixed/dynamic/queue operands, returned arrays, nested
actual bounds, value independence, held refs and side effects. The
[CLI checks](../tests/cli/run_dynamic_container_tests.py) cover 11 positioned
errors. Existing source bodies and expectations are unchanged.

- Dynamic-array `new[size]`, optional fixed/dynamic initializers, resize,
  `size()` and `delete()`; queue patterns, scalar concatenation, indexing,
  `[$]`/`[$+1]`, delete/insert/push/pop methods and actual destination bounds.
- Integral, real, shortreal, string, null-chandle and nested-container values;
  fixed arrays and unpacked structures containing containers. Assignment,
  initialization, input/output/inout arguments and function returns copy values.
- Ref arguments retain actual bounds, including nested equivalent queue types.
  Waiting calls retain moved/detached element cells. Method receiver bindings
  precede argument evaluation; RHS snapshots precede target selectors.
- Whole-value NBAs to eligible static variables, delayed NBAs and blocking
  intra-assignment delays retain their captured values. Explicit `wait` and
  expression watches use typed heap dependencies, including an empty ref
  forwarded to a called function.
- Unpacked array concatenation (10.10) into fixed-size arrays, dynamic arrays
  and queues, also of unpacked structures. Its items are single elements and
  fixed, dynamic and associative arrays, queues, and slices of them, also from
  calls, typed patterns, conditionals and array methods. Each item is evaluated
  once, from the left, and all of them before anything is written. The
  [matrix of 164 cases](../tools/gen_array_concat_matrix.py) covers the kinds of
  items, element types, targets, forms, places and sizes.
- A queue or dynamic array can be assigned to a fixed-size array (7.6). When
  the number of elements differs at run time, kirimasim reports an error and
  assigns nothing, and the run goes on
  ([rule](spec/SCHEDULER_SPEC.md#162-kirimasims-rules)).
- An assignment pattern can be a target (10.9, A.8.5), with or without a type in
  front: `'{a, b, c} = arr`, `s_t'{a, '{x, y}} = s`. Its elements are variables,
  nets in a continuous assignment or port connection, selects, members,
  concatenations, whole arrays and structures, and nested patterns. It works in
  blocking, nonblocking, delayed and continuous assignments, as an output or
  inout argument and on an output port. Every value is read before any element is
  written ([rule](spec/VALUE_SEMANTICS.md#313-aggregate-assignment-unpacked-arrays-and-structures)). The
  [matrix of 183 cases](../tools/gen_pattern_target_matrix.py) covers the kinds of
  elements, types, sources, forms, places and orders.
- Still refused: nonblocking assignments to containers of structures, and items
  that are associative arrays of structures.
- A queue, a dynamic array or an associative array of structures can be a member
  of a structure and an element of a fixed-size array, at any depth, as in
  `struct {int k; item_t c[$];} p[2], q[$];`
  ([rule](spec/SIR_SPEC.md#42-aggregate-types)). The
  [matrix of 62 designs](../tools/gen_enclosed_struct_container_matrix.py) covers
  the containers, what they are in, and the places. Still refused: a fixed-size
  array between two containers, as in `struct {item_t r[2][$];} x[$];`, a declared
  default of such a member inside a container's element, and such a member as a
  random variable.
- A whole array, structure or container is the same value wherever it is held: in
  a variable, an object, a parameter, behind a virtual interface, or as an element
  of another array ([assignment](spec/VALUE_SEMANTICS.md#313-aggregate-assignment-unpacked-arrays-and-structures),
  [comparison](spec/VALUE_SEMANTICS.md#314-aggregate-comparison)).
  It can be copied, compared, chosen by `?:`, passed, and used as an initial
  value. Associative arrays are equal when their keys and elements are. An array
  of `byte` prints as text with `%s`, and `$swrite`, `$sformat` and `$sscanf` can
  write to it. The [matrix of 570 cases](../tools/gen_whole_value_matrix.py)
  covers the types, places and operations.
- A structure in a queue, dynamic array or associative array can have a
  one-dimensional fixed-size array of integers. The [tests](../tests/cli/run_struct_array_member_tests.py)
  cover element updates, copies and constant defaults such as
  `int a[2] = '{1, 2};`. Newly allocated rows and missing rows use the
  declared default (7.2.2, 7.4.5, 7.5.1). An invalid index within a row
  gives the element type's default. In queues and dynamic arrays, `%p` and
  `%0p` print the member elements in declaration order (21.2.1.6). The
  [format tests](../tests/cli/run_record_pattern_tests.py) cover 96 shapes,
  argument snapshots, `$monitor` and `$strobe`. Associative arrays print as
  `'{key:value, ...}`; the [matrix](../tools/gen_associative_pattern_matrix.py)
  covers the key and element types. Those with class keys remain unsupported.
- An element of a fixed-size row can be a `ref` or `const ref` argument.
  A waiting task keeps its reference even when the caller removes the
  element or resizes the array (7.10.3, 13.5.2).
- A row of a queue or dynamic array can be a `ref` argument and be sorted, as
  `q[0].sort()`. `$fread` into a row remains unsupported.
- Reading `q[low:high]` slices evaluates the queue once and snapshots its
  value before the bounds. Bounds are evaluated once left to right; `$`
  uses the captured source length. Negative lows and excess highs are
  clipped; reversed, X/Z and disjoint ranges return empty queues. Wide
  unsigned bounds retain an extra sign bit during normalization.
- `foreach` over named dynamic dimensions and mixed fixed/dynamic dimensions:
  fixed outer arrays of dynamic arrays or queues, followed by integral packed
  dimensions, in declared left-to-right order. Legal fixed/trailing omissions
  and omitted dynamic dimensions followed only by fixed dimensions are supported.
  Loop state survives waits; `break` exits the whole foreach and `continue`
  advances its innermost named dimension. See the [examples](P1_FEATURES.md#mixed-dimension-foreach).
  Array queries also accept runtime dimension expressions for fixed dimensions,
  dynamic arrays or queues with fixed element dimensions, and strings. See
  the [examples and remaining query boundaries](P1_FEATURES.md#runtime-array-query-dimensions).

The [conditional-container implementation](notes/container-conditional-execution.md)
adds `?:` for supported dynamic-array/queue representations: known conditions
evaluate one side, unknown conditions capture both left to right; unequal lengths
return empty and unequal/unknown-equal elements take their type default. Nested
elements compare contents and the result has independent storage. Its 351 source
cases span nine execution homes, refs, functions, delayed NBAs and explicit waits.
Unsupported element representations and mixed fixed/dynamic operand forms remain
unimplemented or unconfirmed. Fixed unpacked-array conditionals also compare
complete outer elements, including nested arrays and unpacked structures. An
unequal element takes its Table 7-1 default instead of merging individual bits
(IEEE 1800-2023 11.4.11, 7.4.5); this includes zero for `int` and X for
`integer` (6.11.2). Structure defaults retain declared member initializers
(7.2.2), including nested arrays and structures. The fixed-array regressions
cover 2-state/4-state integrals, wide values, reals, strings, member defaults,
side effects and independent operand snapshots.

Invalid queue-element writes leave storage unchanged and emit the required
warning once per source position, even with `--bounds-check=off`. This includes
packed selections and writes through forwarded or waiting references. Reads
and reference binding stay silent; valid detached element references remain
writable. Writing at the queue's current size still appends without an invalid-index
warning. The [CLI regressions](../tests/cli/run_queue_write_warning_tests.py)
check values, diagnostics and unchanged counters across bounds-check modes.

[Locator methods](spec/VALUE_SEMANTICS.md#79-runtime-array-methods-approved-2026-10-25) run on supported fixed arrays, dynamic arrays and queues. They also run on associative arrays, in the order of their keys. Supported element types include class handles in queues and unpacked structures for the operations listed in the specification.
Queue slice writes, runtime queries on types with inner variable-sized dimensions and some element types, including fixed unpacked arrays, remain outside this subset.
Pinned slang rejects a named dynamic foreach
dimension after an omitted dimension, and loop variables remain read-only. [Wildcard called-function bodies](notes/wildcard-function-dependencies.md) are excluded from implicit sensitivity and may read the supported containers internally. [Typed whole-value observers](notes/implicit-container-execution.md) now connect
eligible static integral containers to comb/latch, leading `always @*` and direct
continuous assignments. Dependencies are selected statically; equal copies
reattach without waking, while value changes retain X/Z and commit ordering.
Contributing comb/latch element selects, automatic/ref bindings, nested controls,
nonintegral/nested layouts and called-container-body continuous assignments
retain their diagnostics. Fork capture follows its existing SIR_SPEC 7.5 contract.
Complete container support and Icarus parity remain unfinished.

The [contract](notes/implicit-container-observers-proposal.md) and
[separate expectation migration](notes/implicit-container-expectation-migration.md)
were approved on 2026-11-06. The [validation](notes/implicit-container-execution.md#verification-and-limits)
records 584 executions, 12 retained frontend rejections and twelve compiled faults.

### Runtime array methods

Fixed arrays, dynamic arrays and queues support `sum`, `product`, `and`, `or`,
`xor`, `reverse`, `sort`, `rsort`, `min`, `max`, the locators and `map` through
one typed lowering path. Associative arrays support the same methods except the
ordering ones. `item.index` gives the index of the element in every `with`
clause (7.12.4). Integral reductions retain width/signedness from the element or `with`
expression; nonempty folds start at the first value, preserving singleton Z.
Empty product returns one, empty and all ones, and the other empty reductions
zero, under the approved project contract. Runtime call expressions follow
these rules; parameter forms folded earlier by slang remain a limitation.

Ordering supports integral, real/shortreal and string keys and stable ties.
Only definitely true comparisons move a value; X/Z/NaN comparisons retain
order. Existing element refs remain at their indices; refs inside nested owned
values move with those values. Pure ordering keys are evaluated once per
element before any movement. Effectful keys and calls to user functions whose
purity is unverified receive an explicit unsupported diagnostic.

Min/max return an independent unbounded queue: empty for empty input, exactly
one original element otherwise. They snapshot the receiver before evaluating
keys, including effectful keys, exactly once each. Declared traversal order
and the first tied/unknown candidate are retained. Named/nested `with` and
nested dynamic-container elements with scalar keys are tested.

`map` gives an array with the range, size or keys of its source (7.12.5), which
can be used wherever an array of its type can. Elements that are unpacked
structures, from a locator, `min`, `max`, `unique` or `map`, are taken by an
assignment only. These forms are still refused:

- `index` with a dimension other than 1, and `index` or an `_index` form for an associative array with structure keys;
- the ordering methods on one array of a container, as `q[0].sort`, with a clause that writes something;
- `sort` and `rsort` on a queue or dynamic array of structures;
- array methods other than `size`, `num` and `exists` in sampled values of assertions.

The [matrix of 169 cases](../tools/gen_array_map_index_matrix.py) covers the kinds
of arrays, key and element types, places, uses of the result and clauses that write.
The [270 original cases and four direct unit tests](notes/runtime-array-methods.md)
cover contexts, wide values, real/string/NaN keys, references and key effects.
The approved [reduction/ordering](notes/array-methods-proposal.md) and
[extrema](notes/array-extrema-proposal.md) decisions record reference differences.

## System tasks, functions and methods

The names in this table are grouped by purpose. For display/write/strobe/
monitor families, the `b`, `o` and `h` suffix variants are supported too,
including the file-output forms and `$swrite`.

| Purpose | Supported names / forms |
| --- | --- |
| Console output | `$display`, `$write`, `$strobe`, `$monitor`, `$monitoron`, `$monitoroff` |
| String output | `$swrite`, `$sformat`, `$sformatf`; `$psprintf` as an alias of `$sformatf` |
| Diagnostics and termination | `$fatal`, `$error`, `$warning`, `$info`, `$finish`, `$stop`, `$stacktrace` (task and function forms) |
| Time | `$time`, `$stime`, `$realtime`, `$timeunit`, `$timeprecision`, `$timeformat`, `$printtimescale` |
| Conversions | `$signed`, `$unsigned`, `$rtoi`, `$itor`, `$realtobits`, `$bitstoreal`, `$shortrealtobits`, `$bitstoshortreal` |
| Type and array queries | `$bits`, `$typename`, `$isunbounded`, `$dimensions`, `$unpacked_dimensions`, `$left`, `$right`, `$low`, `$high`, `$increment`, `$size` on supported types |
| Bit queries | `$countbits`, `$countones`, `$onehot`, `$onehot0`, `$isunknown` |
| Integer mathematics | `$clog2` |
| Real mathematics | `$ln`, `$log10`, `$exp`, `$sqrt`, `$pow`, `$floor`, `$ceil`, `$sin`, `$cos`, `$tan`, `$asin`, `$acos`, `$atan`, `$atan2`, `$hypot`, `$sinh`, `$cosh`, `$tanh`, `$asinh`, `$acosh`, `$atanh` |
| String methods | `len`, `getc`, `putc`, `toupper`, `tolower`, `compare`, `icompare`, `substr`, `atoi`, `atohex`, `atooct`, `atobin`, `atoreal`, `itoa`, `hextoa`, `octtoa`, `bintoa`, `realtoa`; character indexing |
| Plusargs | `$test$plusargs`, `$value$plusargs`; command-line `+name` / `+name=value` |
| File management/output | `$fopen`, `$fclose`, `$fflush`, `$fdisplay`, `$fwrite`, `$fstrobe`, `$fmonitor` |
| File input/position | `$fgetc`, `$ungetc`, `$fgets`, `$fscanf`, `$fread`, `$ftell`, `$fseek`, `$rewind`, `$feof`, `$ferror`; STDIN |
| String input | `$sscanf` |
| Memory files | `$readmemb`, `$readmemh`, `$writememb`, `$writememh`, including address ranges; the memory can be a dynamic array, a queue, an associative array with an integral index, or a row or slice of any array |
| Random numbers | `$random`, `$dist_uniform`, `$dist_normal`, `$dist_exponential`, `$dist_poisson`, `$dist_chi_square`, `$dist_t`, `$dist_erlang`; `$urandom`, `$urandom_range` with per-process generators seeded by `--seed` |
| VCD control | `$dumpfile`, `$dumpvars`, `$dumpoff`, `$dumpon`, `$dumpall`, `$dumplimit`, `$dumpflush`; module, interface and program instances are scopes |

Append output in `a`, `ab`, `a+`, `a+b` and `ab+` modes keeps `$ftell`,
relative `$fseek` and subsequent reads aligned with the end of the written
data, including after seeking beyond EOF or reading pushed-back input.
Consecutive writes retain buffering. New
[position regressions](../tests/suite/proc/file_append_positions.sv) cover
these cases and ordinary update-file controls; a
[FIFO check](../tests/cli/run_append_fifo_tests.py) preserves non-seekable output.

### Formatting and input limits

[Bit queries on fixed aggregates](notes/aggregate-bit-queries.md) use the
existing streaming conversion for integral-leaf fixed arrays, records and
arrays of records (136 new source cases). Supported automatic values,
array refs and aggregate-returning functions use that same lowering. This
does not enable unsupported aggregate storage or dynamic/string bit streams.

`parse`, compilation and `--dump-sir` reject `$bits` expressions that enclose
a function call with a dynamically sized return type (IEEE 1800-2023 20.6.2).
The [shared front-end check](notes/bits-query-validation.md) also covers
folded declarations, dimensions, generate conditions and size casts. Fixed
return types retain unevaluated query behavior, including calls with dynamic
variables or fixed handle values as arguments.

[Source `%p`/`%0p`](notes/source-pattern-formatting.md) now connects the shared
renderer and typed SIR for supported scalars, enums, fixed arrays/records and
dynamic arrays/queues. Literal and runtime formats, file/string targets and
eligible postponed calls share the implementation. [Class handles](spec/SYSTEM_TASKS.md#39-p-and-0p)
print the object's class and creation number, for example `Item@1`. Aliases print the
same identifier. A null class handle prints `null`. Associative arrays print in the order of
their keys. Limits remain for class keys and events.

A display monitor follows a value change in an existing queue cell, checked
with [original source and SIR](notes/pattern-sir-execution.md).
[Twenty source cases and scheduler failure/lifetime tests](notes/heap-file-monitor-lifetime.md)
also check heap-backed file monitors, container replacement, file closure,
descriptor reuse and callback termination. Reentrant callback registration
and full source-context coverage remain unconfirmed.

- `$strobe` and `$monitor` arguments cannot read automatic variables.
- Output conversions: `%b`, `%o`, `%h` / `%x`, `%d`, `%c`, `%s`, `%e`,
  `%f`, `%g`, `%t`, `%m`, `%l`, `%%`, with widths and supported flags.
  Precision and the `+`, space and `#` flags are for real conversions.
  `%u` and `%z` write raw 32-bit words in native byte order, least
  significant word first, with zero padding above the value's width;
  `%u` clears X/Z. Console, file, postponed and string-format output use
  the same implementation. Packed destinations retain NUL bytes; SV strings
  omit them. `%p`/`%0p` cover the documented typed subset; [`%v`](notes/strength-format-execution.md) preserves complete net intervals with Strong fallback for non-net integral values. Pinned slang rejects literal `%v` widths; runtime widths apply to the joined vector.
- `$sformat` and `$sformatf` accept runtime string or packed-integral
  formats. Missing or extra values warn and continue; X/Z bits in a packed
  format are not supported. Literal string values after the format remain
  values, even when they contain percent signs.
- `$sscanf` and `$fscanf` accept runtime formats: binary/octal/decimal/hex,
  character/string and real conversions, field widths, assignment suppression
  (`*`) and `%%`. Unformatted `%u`/`%z` (also uppercase) read complete
  native 32-bit words into integral/enum/packed targets. Omitted or zero
  width uses the destination bit width; explicit width sets transfer bits.
  Raw whitespace/NUL is payload, and short fields leave the target unchanged.
  `%t`, `%v` and `%m` read a time, a net strength and the scope of the caller. An X/Z packed format returns `-1` without reading input;
  insufficient output arguments warn and stop before that conversion.
- `$value$plusargs` accepts runtime formats with one conversion:
  `%d`, `%o`, `%h` / `%x`, `%b`, `%e`, `%f`, `%g`, `%s`, including uppercase
  and `%0` forms. The first matching argument wins. No match leaves the
  output unchanged. Multiple conversions, a leading `%%` prefix and X/Z
  packed formats are not supported.
- `$fread` supports scalar integral destinations and multidimensional fixed
  integral memories. On integral destinations, optional start/count values
  do not limit input; supplied expressions still run once left to right.
  Under SIR_SPEC 8, an integral actual is evaluated for copy-in and its
  destination is found again when a positive byte count is copied back.
  Direct heap-element expressions select the then-current container;
  actual refs retain their established reference semantics. Partial input
  retains unfilled copy-in bits; zero-byte input does not copy back. See the
  [oracle and implementation correction](notes/fread-copyback-correction.md).
  The
  [153-case matrix](../tools/gen_scalar_fread_matrix.py) covers eight widths,
  two/four states and nine execution contexts, plus argument/storage checks.
  Integral memories with two or more remaining dimensions use linear
  start/count positions, numerical low-to-high traversal and the rightmost
  dimension varying fastest. A selected prefix is captured before later
  arguments; one remaining dimension retains actual-index addressing.
  The [156-case matrix](notes/multidim-fread-execution.md) covers direction,
  partial input, counts and initial/automatic/ref storage. One-dimensional
  memories of unpacked structures may contain nested structures with integral
  leaves. Dynamic memories, array/real structure members, multidimensional
  structure memories and unpacked unions remain unsupported.
- Memory-file operations accept fixed memories passed through `ref`,
  including forwarding, waiting calls, automatic storage and references
  to array rows. Writemem also accepts `const ref`. See
  [system tasks](spec/SYSTEM_TASKS.md) and [examples](P1_FEATURES.md).

## Command line and waveforms

For option syntax, defaults and runtime outcomes, see the
[Reference Manual](REFERENCE_MANUAL.md#command-line-options).

| Purpose | Implemented interface |
| --- | --- |
| Run / inspect | `kirimasim [options] <files> [+plusargs]`, `kirimasim parse`, [`kirimasim inspect`](spec/INTROSPECTION_SPEC.md), `--help`, `--version` |
| Sources and tops | `-f <file>`, `--top=<name>` / `--top <name>` through slang |
| Include paths | `-I<dir>` / `-I <dir>`, `+incdir+<dir>`; local lookup first, then user-directory order |
| Macros | `-DNAME[=value]` / `-D NAME[=value]`, `+define+NAME[=value]`; omitted value `1`, explicit empty value preserved, first predefinition retained |
| Module libraries | `-y<dir>` / `-y <dir>`, `--libdir=<dir>`, `+libext+<ext>`; separate from include search |
| Time selection | `--timescale=<unit>/<precision>`, `--mintypmax=min\|typ\|max` |
| Live runtime processes | `--max-procs=<n>`; default 1000000, 0 disables. Counts unfinished runtime children, excluding static processes and retained ended records. Rejected children do not start; ends with `resource_limit` / code 6 and runs `final` ([evidence](notes/process-limit-execution.md)) |
| Simulation limits | `--max-time`, `--max-time-ok`, `--max-zero-delay`, `--max-slot-events`, `--max-steps`, `--max-call-depth` |
| Live output | `--autoflush` flushes stdout after each display/write/strobe/monitor, including file tasks directed to stdout; default off |
| Stop policy | `--stop=finish\|ignore\|error`; default `finish`; `ignore` resumes the caller, `error` ends with code 1 and reason `stop`; `$stop(2)` requests statistics at the eventual end |
| Wall-clock limit | `--max-wall-time=<seconds>`; whole seconds, 0 disables; compilation excluded; ends with code 4 / `wall_time_limit` and runs `final`; `--max-time-ok` does not apply |
| Random seed | `--seed=<n>` |
| Source initial values | `--init-values=x\|zero\|one\|random` (default `x`): select defaults for uninitialized four-state integral variables and fresh memory elements; explicit initializers and standard invalid-read values are preserved |
| Inspection | `--dump-sir`, `--dump-sir=1`, `--load-sir=<file>`, `--stats=json`, `--result=<file>`, `--coverage=<file>`, `--coverage-root=<dir>` and [code coverage](USER_MANUAL.md#code-coverage) |
| Bounds diagnostics (from `dec94ff`) | `--bounds-check=off\|warn` (default `off`): warn once per source position for invalid packed selections/fixed-array indices and print final access counts; normal read/write/NBA values are preserved |
| Removed-pulse diagnostics | `--report-pulses` (default off): report each pending transition removed by an inertial delay as a positioned note with the cancellation time; values, scheduling and counters are preserved |
| Condition diagnostics | `--cond-x=off\|warn\|error` (default `off`): report X/Z bits in `if` and `?:` conditions and `case` selectors. `warn` reports each source position once and counts evaluations; `error` raises a design runtime error. Values and branch selection are preserved |
| VCD output | `--wave=<file>.vcd`, `--wave-scope=<pattern>[,<pattern>...]`, `--wave-glitches`; 4-state waveforms, also controlled by the dump tasks above |

The common input forms are covered by 93 checks in `cli/common_input`, in both
execution modes. See the [runnable example](P1_FEATURES.md#common-input-options)
and [manual](USER_MANUAL.md#find-library-modules) for command-file paths,
quoting, macro values and library lookup.

Source warning options `-W<name>`, `-Wno-<name>` and `-Werror[=<name>]`
are passed to slang in order, in both parse and simulation. The generated
`cli/slang_warnings` matrix checks enabling, suppression, severity, ordering,
unknown names, argument files and source positions. This controls slang source
diagnostics; runtime diagnostics retain their documented controls.

[Compatibility profiles](notes/compatibility-execution.md) are available directly as
`--compat=default|vcs|all`, with pinned frontend behavior and strict executable
writer checks before lowering. Ordinary parse acceptance is distinct from execution.

The [four frontend elaboration limits](notes/elaboration-limits-execution.md) are forwarded to pinned slang for execution, parse and SIR output, with source compilation errors (exit 2) and unchanged defaults.

At P1 exit `--max-scc-iter` was reserved. P3 now enforces the island convergence limit on both tiers, with a default of 65,536 rounds.
Other options described in the [CLI specification](spec/CLI.md) are not
automatically implemented. Use `--help` to inspect a build.
See [initial-value examples](P1_FEATURES.md#source-initial-values) for
`--init-values`, including automatic lifetimes and independent seeded random bits.
[Native FST](notes/fst-execution.md) is selected by `--wave=<file>.fst` and shares VCD selection/timing and controls. Its `$dumplimit` is a soft compressed-block limit; viewer interoperability and performance remain unconfirmed. The wall-clock limit is checked before events
and at VM branches, including static initialization; it does not preempt
a blocking host operation. Final procedures finish without that deadline.

## Remaining work and scope

The [first scalar specify-path subset](notes/specify-execution.md) implements the
contract approved on 2026-11-01. Its 121-case native matrix and 82 unit checks
cover timing, contexts, force and observation; the frozen 102-case reference
inventory remains a separate record. The original `specify_path` probe now passes.
The [November 19 pin comparison](measurements/2026-11-19/slang-e81bcd25-probes.json) also records `dense_udp_coverage` passing and the `real_net` exclusion.

The approved [simple state-dependent specify contract](notes/specify-state-dependent-proposal.md)
is [implemented](notes/specify-state-execution.md). The original 40 inputs now
pass native oracles; the pre-implementation comparison retains its 32 Icarus
13.0 matches and eight X/Z condition differences. The expanded matrix has 322
source inputs and two additional FST observations. The separately approved
two-case rejection migration preserves all 121 original sources. P1 gate
denominators and the unconfirmed direct 2023 edition audit are unchanged.

| Status | Features |
| --- | --- |
| Deferred at P1 exit to P5 | Class and dynamic-container forms beyond the matrices, VPI beyond the first subset, remaining `%p` handle/storage forms, unsupported `$fread` shapes and the limits listed above |
| Deferred at P1 exit to P6 | Switch-level modeling beyond the matrices; remaining specify paths, pulse controls and timing checks |
| P1 container integration | Shared heap, typed SIR/VM, automatic collection and heap waits are connected to 496 source cases; remaining language forms are listed above |
| P2 (complete) | SIR format 1 and the shared runtime boundary in C ABI 0.5 use P1 exit commit `241e6aaf` as their baseline. [Exit results](notes/p2-runtime-review.md) |
| P3 (complete in 0.3.0) | Tier 2 C++ generation, static-island analysis and both Ibex/CoreMark targets. [Exit results](BENCHMARKS.md#p3-performance-targets) |
| P4 (complete in 0.4.0) | Mixed VM/native calls across waits, observability of intermediate combinational values and fused island evaluation. [Exit record](notes/p4-exit.md) |
| P5 (complete in 0.5.0) | UVM, DPI-C, constrained randomization, concurrent assertions and sampled-value functions, clocking blocks, virtual interfaces, functional coverage and the VPI that cocotb uses. [Exit record](notes/p5-exit.md) |
| P6 (complete in 0.6.0) | `trireg` nets, `alias`, `inout` connections joined bit by bit, delays declared on nets, module paths of every form with pulse control, the twelve timing checks with negative limits, VPI for module paths and timing checks, and `$sdf_annotate`. [Plan](notes/p6-timing-plan.md) · [Acceptance record](notes/p6-acceptance-execution.md) |
| P6 embedding (complete in 0.6.1) | `kirimasim lib-create`: a DPI-C library of a design, with a wrapper module that a SystemVerilog host compiles in place of the top, run by kirimasim and Verilator 5.054 as hosts, and a waveform file for each instance. [Embedding plan](notes/p6-embedding-plan.md) |
| Released in 0.6.2 | [Parallel execution](notes/p6-parallel-execution-plan.md#implementation) for eligible native code, static inspection, line, branch and toggle coverage, and [five UVM optimizations](notes/p7-uvm-baseline.md). [Current phases](../README.md#phases) |
| Broader later-phase plans | Support beyond the closed exit list and P5: the forms the [P5 exit record](notes/p5-exit.md#left-for-later) leaves for later |
| Extensions and external interfaces to inventory | Encrypted IP, legacy PLI and tool-specific extensions; compare original probes and define compatibility policy before claiming support |
| Outside the current language targets | VHDL/mixed-language and analog/mixed-signal designs |

The [approved scope](spec/P1_SCOPE.md) controls this classification. Other planned tooling includes an interactive debugger and a standalone Python API.

The VM executes the language subset in this inventory. With `--tier=native`,
eligible RTL runs as generated C++ and the other processes use the VM in the
same simulation. The [cocotb checks](../tools/run_cocotb_checks.py) exercise the VPI subset added in P5. [Execution modes](REFERENCE_MANUAL.md#p3-execution-options)

## First VPI execution subset

In 0.7.1, [VPI plugins](REFERENCE_MANUAL.md#traversing-vpi-scopes) can compare handles with `vpi_compare_objects`, select multiple dimensions with `vpi_handle_by_multi_index` and find the enclosing module with `vpi_handle(vpiModule, ...)`. [DPI-C imports](REFERENCE_MANUAL.md#dpi-scalar-imports) can query scope time, units and precision with `svGetTime`, `svGetTimeUnit` and `svGetTimePrecision`.

[Whole automatic integral arguments](notes/vpi-argument-declarations.md) preserve
declared ranges, scalar/vector and existing integer classification. Packed bit
views support reads and permitted immediate writes; saved parents capture the
original activation, and expired/readonly bindings remain checked. A lookup
by name finds an automatic variable, whose value is read through a
[frame](spec/VPI_SPEC.md).

[Next-time callbacks](notes/vpi-next-time-callback.md) validate the time format
while ignoring numeric payloads, including negative/nonfinite real fields. They
may be registered from read-only callbacks and observe the next actual time slot
without creating one. Ordinary timer delays keep their validation and rounding.

[Packed-bit views](notes/vpi-packed-bit-values.md) are unsigned even when
the parent vector is signed. Integer, real, decimal and callback values use
that selected type; the parent declaration and neighboring bits are preserved.

`--vpi=<file>` runs the [approved first subset](notes/vpi-execution.md): registered
tasks/functions, static numeric reflection, variable writes/force/release and
supported callbacks. [Whole-net writes](notes/vpi-net-write-execution.md) add
immediate point-net deposits and registered-net force/release. [Immediate and delayed deposits](spec/VPI_SPEC.md#values-delay-modes-and-scheduled-events-p56-slice-2)
apply to writable nets and, as force and release do, to their
[parts and elements](spec/VPI_SPEC.md#parts-of-nets-elements-and-strengths).
Passive deposits and additional API forms remain outside this subset. The VPI used by cocotb 2.1.0 runs since P5.

[Variable release results](notes/vpi-release-results.md) fill caller output after successful release. Supported whole-net release also returns the current value in the requested format.

For supported whole static numeric declarations and packed-bit handles,
[`vpiObjTypeVal`](notes/vpi-object-value-formats.md) selects scalar, integer, real
or vector output from declaration metadata in reads, callbacks and supported
release. One-bit packed declarations remain vectors. Full expression/selection,
aggregate and time-specific automatic classification remains work.

## Evidence and maintenance

- [Simulation suite](../tests/suite/): executable examples and expectations,
  grouped under `values`, `proc`, `sched`, `cont`, `nets`, `hier` and others.
- [Unit tests](../tests/unit/): value semantics, scheduler and runtime checks.
- [Unsupported-form matrix](../tools/gen_unsupported_matrix.py) and its
  [CLI fixtures](../tests/cli/unsupported_matrix/): specific rejected forms
  and source-position diagnostics. This is more precise than a keyword list.
- Mechanism matrices for [streaming](../tools/gen_stream_matrix.py),
  [enum steps](../tools/gen_enum_step_matrix.py),
  [runtime scans](../tools/gen_runtime_scan_matrix.py),
  [string formatting](../tools/gen_runtime_string_format_matrix.py),
  [plusarg formats](../tools/gen_runtime_plusargs_matrix.py),
  [structure memories](../tools/gen_fread_struct_matrix.py),
  [reference memories](../tools/gen_ref_memfile_matrix.py),
  [binary output](../tests/cli/run_binary_format_tests.py) and
  [bounds diagnostics](../tools/gen_bounds_check_matrix.py).
- Implementation: [lowering](../src/front/), [interpreter](../src/vm/),
  [runtime](../src/kernel/) and [driver](../src/driver/main.cpp).

When support changes, update both language versions, the README summary and
the relevant tests. Keep examples in `P1_FEATURES` and normative behavior in
`docs/spec/`; a planned specification item is not evidence of implementation.
