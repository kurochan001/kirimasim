# RUNTIME_ABI: the boundary between the execution kernel and generated code

[日本語](RUNTIME_ABI.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** An [ABI](../GLOSSARY.md#abi) defines calls and data at a binary
boundary, whereas the [SIR format version](../GLOSSARY.md#format-version) identifies a
text representation.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**P2 runtime boundary (2026-11-22)** uses P1 exit commit `241e6aaf` as its baseline. Section 4 specifies C ABI 0.5, its 18 versioned services and the model and frame layouts and lifetimes. The VM call inventory identifies operations provided by the host or inlined through public C++20 headers. The release 0.3.0 model uses ABI 0.5 with versioned service lookup. Signal service 10 offers versions 1 and 2 in that release. The [ABI 1.0 review criterion](../notes/sir-v1-proposal.md#d4-complete-c-boundary-preserve-tier-1s-direct-c-path) remains part of the boundary proposal. [Operation inventory and exit checks](../notes/p2-runtime-review.md)

Priority: P0. Status: **approved (amendment approved 2026-10-15)**. The points of an independent review were applied to the version approved on 2026-10-14. On 2026-10-18 a diagram of the chain of frames was added to 4.3 (approved). The same day, the functions the kernel calls for waits were added to 5 (approved), where SIGINT is checked to 4.4 (approved), and the thread of the simulation and its stack to 5 (approved). On 2026-10-19, sizing the stack of the simulation thread by `--max-call-depth` was added to 5 (approved). The same day, a main thread that waits with a deadline for `--max-wall-time` was added to 5 (approved). The same day, three items were added to 8 (approved). On 2026-10-20, 9 (state and Contexts) was added, with 1 pointing to it (approved). The same day, 9.3.9 was brought up to date after the table of exit codes moved to the driver, and the colour flags that slang's `Driver` writes, with `front_parallel`, were added to 9.7 and 9.8 (approved). On 2026-10-21, where STDIN reads was added to item 10 of 9.3 (approved). The same day, slang's threads and the stack left were added to 5 (approved). On 2026-10-22, 9.7 was brought up to date: slang's colour flags are atomic, so front runs on several threads (approved). P1 checks draft execution semantics; P2 finalizes the shared boundary before P3 under the approved amendment above.

This document sets the boundary between the execution kernel (`kernel`) and tier 1 (the VM), tier 2 (generated C++) and a future tier 3 (a JIT), and how its version is managed. P1 checks tier 1 execution, P2 fixes the common boundary from the commit that judges P1's exit (amended 2026-11-07), and P3 validates tier 2 against it. Outstanding detailed contracts and corrections require human approval.

## 1. Purpose and principles

- **Every tier registers in the same form:** a process is registered with the execution kernel as "a pointer to a resume function, and a frame". The kernel cannot tell whether what is inside is the interpreter or generated code. So tiers can be mixed process by process (SCHEDULER_SPEC.md; SIR_SPEC.md 7).
- **The boundary is a table of C functions:** generated code is built into a shared library (`.dylib` on macOS, `.so` on Linux) that the driver loads. The boundary is expressed only by a versioned table of C functions and C structures. No C++ type (classes, templates, exceptions, RTTI) crosses the boundary.
- **No global state:** all state is in the Context (`kernel::Context`). One process can hold several Contexts and several kirimasim libraries of different versions (the design specification's "isolation"). The rules are in 9.
- **No exception crosses:** errors are returned as values. Generated code uses no exceptions (the design specification's C++ rules).
- **Prefix of the boundary's names:** the names of the boundary's C types and functions start with `kirima_`, and the names of its constants and macros with `KIRIMA_`. They are linked into the same executable as the user's design and DPI-C code, where a short prefix easily collides with other libraries, so the prefix is a longer one taken from the project's name (decided by a human, 2026-10-16).

## 2. Version

- The **ABI version** is kept separate from the version of kirimasim itself (semantic versioning). It consists of two integers, `(major, minor)`.
  - major: raised by incompatible changes (removing or reordering fields of the function table, changing the layout of a structure, changing a meaning).
  - minor: raised by compatible additions (adding fields at the end of the function table).
- Generated code returns the ABI version it was made with from its loading entry function. The driver checks it when loading, and does not load it if major differs. As for minor, it loads the code if the code's value is at most the kernel's.
- The key of the cache of generated code contains all of the following. If any one differs, the code is made again (the design specification's rules for tier 2).
  - A hash of the content of the generated C++
  - The compiler's name and version
  - The target (OS and CPU)
  - The compile options
  - The ABI version
  - A hash of the content of `kernel`'s public headers

For fused models the cache key also covers the canonical SIR digest,
deterministic analysis/emitter identity and options, physical layout,
required service versions, state mode and check mode. Runtime
pointers and observation generations stay out of generated bytes and
cache keys and are validated at load or borrow time.

## 3. Public headers

- Generated code reads only the public headers in `src/kernel/include/kirimasim/kernel/`. They are written in a conservative part of C++20, without exceptions or RTTI (the design specification's C++ rules; `tests/unit/kernel_headers_cxx20.cpp` checks that they compile as C++20).
- The public headers hold only these:
  - The representation of values (`W4` and the like), and fast versions of operations that may be inlined (`and4` and the like).
  - Declarations of the boundary's C structures and function table.
  - Helpers that keep generated code from undefined behaviour (width masks, safe shifts and division).
- The content of the public headers bears directly on the meaning of generated code, so when it changes, the ABI version is reviewed.

## 4. Form of the boundary

### 4.1 Entry of generated code

For ABI 0.5, the single public symbol of a model is
`kirima_get_module_table(uint32_t major, uint32_t minor)` in `model_abi.h`.
It returns an immutable descriptor version 1, or null on an incompatible
kernel. The host owns the dynamic library handle and keeps it loaded until
all model resumes, callbacks and Context-owned references have ended.

The model identity records SIR version, the SHA-256 of canonical SIR bytes,
and the 64-bit target layout revision. The host compares it with its own
verified Design, negotiates each required service at its exact version and
compares each declared body and frame field with its own ordered descriptors
before calling a resume. Field IDs select the SIR declaration, encoding, root
and activation owner. Byte offsets, extent, element count and stride describe
the physical payload; UINT64_MAX denotes a field held in an activation.
A process or subroutine row has a kind, a Design row ID and a resume function.
The payload is separate from tier-private control storage. Exported calls use
the target's native C calling convention and the fixed-width integer types in
the header. The fixture exercises a dynamically loaded module on supported
POSIX targets. Enabling Windows AOT requires a separate MSVC load/run result.

The host owns the `kirima_model_activation` and its aligned payload. It initializes the continuation to zero and private state to null. If the model supplies a disposer, the host calls it once after the scheduler releases its last use, including on kill.

- DPI-C exports (P5) need symbols of functions called from C to be visible, which does not fit "one symbol". In P5 this is reviewed so that only the symbols of exports are made visible in addition.

### 4.2 The kernel's function table

The kernel gives separately built generated code (tiers 2 and 3) a table of function pointers (`kirima_kernel_api`). Tier 1 calls the C++ API directly, as specified below. Generated code calls kernel functions only through this table (it does not link to them by symbol). The table provides the following groups of operations.

| Group | Content |
| --- | --- |
| Waits and scheduling | Waits for time, waits for events (subscriptions and monitor records), the condition of `wait`, triggering named events, scheduling NBAs, fork and join, disable |
| Writing values | Writing a slot and announcing its change (including the check of slots marked by force) |
| Time and ending | The current time, requests of `$finish`, `$stop` and `$fatal`, the check points for stopping |
| System tasks | Display and files, `$readmem` and so on (heavy ones live in the kernel; generated code only calls them) |
| Objects | Allocation, GC safepoints (P5) |
| Reports | Adding to the pending queues of unique, priority and deferred assertions (SCHEDULER_SPEC.md 15) |

- **Mixed waits (added 2026-10-18, approved):** the wait of one event control asks, in one call, for slot-subscription items and monitor-record items mixed (`wait_any`). A monitor-record item can have an `iff` function, as a subscription item can. The layout of existing structures does not change, and the function is added at the end of the table, so the ABI minor is raised (2).
- **Named mixed-wait items (implementation extension, 2026-10-23):** ABI 0.3 appends `wait_mixed` and introduces `kirima_named_wait_item` without changing existing field offsets or structures. It registers named event IDs with their optional guard/frame alongside slot and monitor items in one kernel wait generation. False guards retain their items; the first satisfied item cancels the rest. The old ABI 0.2 `wait_any` entry remains unchanged. This implements existing SCHEDULER_SPEC 9.5 and SIR_SPEC 7.2 semantics through the compatible-addition rule of section 2.
- Tier 1 (`vm`) is built together with `kernel`, so it calls `kernel`'s C++ API directly, not through this table (rule of this document; `vm` may depend on `kernel`; ARCHITECTURE.md). Only generated code built separately and loaded (tiers 2 and 3) goes through the table. The table's functions and the C++ API call the same implementation, though; there are not two meanings.
Ordinary generated bodies borrow slot words through `slot_words` and publish
effects through `write` and `schedule_nba`. The versioned descriptors
identify and verify slot layouts and encodings.

Fused evaluation uses an additional service negotiated at an exact version
via `query_service`. The host grants an invocation-scoped view after validating
slots, bounds, alignment, encoding, single ownership and the observation
generation. The model retains no pointer across suspension, reentry,
observation registration changes or Context boundaries. Flush the ordered
effect and logical-counter prefix before entering the kernel. After a
callback, proceed only if the view can safely be reacquired. If the service
or layout is unavailable, or borrowing and grouped publication would change
scheduler order, use the ordinary path.

Preserve the ABI 0.5 table prefix and existing services. Prefer a new
versioned service for compatible additions. Append a new table field with
a minor bump, or bump major for an incompatible layout or semantic change.

The approved P2 direction groups missing operations into typed services and
checks each VM API reference against that boundary. The [coverage inventory](../notes/sir-v1-proposal.md)
is the starting point; service names/prototypes/count and host/inline exceptions
remain subject to detailed review. The first storage queries are specified below.

ABI 0.5 appends `query_service(id, version)` to the 0.4 prefix. An exact
known pair returns a process-lifetime pointer to its immutable typed C table.
Unknown pairs return null. Service 1, version 1, is `kirima_value_api` in
`kernel/value_abi.h`. It operates on caller-owned little-endian arrays of
64-bit four-state cells. Each cell contains unsigned words a then b. Spans
supply the pointer, bit width and cell count. Width is positive, count is
exactly ceil(width / 64), and unused high bits of inputs are zero. Output
buffers are independent of input buffers. Callers own their bounds and storage.

The value table groups bitwise, arithmetic, comparison and reduction operations
by operand shape. It also provides signed and unsigned shifts, resizing, bit
windows, conditional selection, index conversion, text conversion and real
conversion through the same operations used by tier 1. A status distinguishes
success, invalid operands, insufficient output capacity and allocation failure.
A valid SystemVerilog X result is a successful value. A position outside signed
64-bit range or containing X/Z has a separate known flag. Text output reports
the exact number of bytes and supports a size query. No C++ object crosses
the table. The existing 0.4 slot queries and older offsets stay available.

Service 2, version 1 (`io_abi.h`) exposes the Context's file descriptors,
output and formatted input. Its file calls cover open (MCD and FD), capture,
write, live, close, flush, flush-all, get/unget, read-line, read-bytes,
scan, tell, seek, end-of-file and error. A destination snapshot holds the
originating live Context, stdout/stderr/invalid flags and at most 30
(row, opening serial) pairs. Read and write it only in that Context.
Reopening a row does not redirect postponed writes. A snapshot expires when
the Context is destroyed. Text is a byte pointer and count, with no terminator.
Read-line, read-bytes and error deliver their bytes during the call to a
caller-supplied sink. The sink must consume or copy the view before returning
and must not reenter the Context. Read calls do not need a second read to size
the output. File results, including EOF, a bad open mode and an unopened
descriptor, are separate from an invalid ABI argument or resource failure.
Offsets, byte counts and file positions are 64-bit.

File and string scanning use the same checked format plan and target descriptors
(two/four-state integral width, real, shortreal or string). A scan reports a
missing target, format diagnostic, or number assigned. Invalid formats consume
no input. Once per assigned target, in order, a synchronous sink receives the
index and final cells, including signed decimal extension, two-state conversion,
real bits or a Context string handle. A borrowed cell span expires on callback
return. The sink stores or copies it before a collection or Context reentry.
The model supplies fixed-width operands for output writes, error writes,
messages, flush and the start-of-line query. The kernel owns output ordering.

ABI 0.4 appends two read-only storage queries to the function table.
`slot_layout(ctx, slot, out)` copies the domain, width, element count,
words per element and domain-relative word offset to caller-owned storage.
It returns 1 on success or 0 for an invalid slot or missing argument.
`domain_words(ctx, domain, count)` returns a borrowed base pointer and the
word count. An invalid or empty domain has a null pointer and zero words.
The view expires when that domain grows or the Context is destroyed. Use
scheduler writes to publish changes. A strength net's logic value occupies
its ordinary slot. Strength data remains kernel-owned.

`kirima_query_kernel_api(major, minimum_minor)` returns the table only for
the same major and a supported minimum minor, otherwise a null pointer.
Callers check before reading any fields beyond the version prefix.

Service 3, version 1 (`reference_abi.h`) defines a live reference cell on
64-bit targets: an opaque originating Context pointer at byte 0, and an
unsigned 64-bit ticket at byte 8; size 16, alignment 8. The pointer selects
the issuer and never addresses a frame or a cell. Neither word is serialized.
A model may pass a cell between callbacks within the issuing Context's lifetime.
Zero is invalid. Each ticket is issued once in that Context; exhaustion is a
resource error. Releasing a copied ticket twice cannot release another owner.
A different live Context rejects it. All cells expire when their Context is
destroyed; a model must discard them before destruction.

The first entries create typed lexical layouts and activations and bind,
select, retain, release, read and write field views. A layout belongs to its
Context. The kernel validates field type, packed width, unpacked dimensions
and class view. A view identifies an element range and a packed window.
Indices are zero-based storage offsets in declaration order. Subselection
can only narrow a window; read-only rights cannot be upgraded. A borrowed
view expires with the last activation lease. Retaining a lease or a view
creates a distinct owning ticket and preserves its rights. Live activations
publish typed heap, event and string roots through the existing store.
Read and write use caller-owned W4 cells. Neither an invalid window, stale
ticket nor failed allocation changes a destination or publishes a ticket.
Return statuses distinguish invalid layout, invalid handle, bounds,
read-only, invalid value and resource failure. The native activation region
and change hooks apply to generated code as well. Other reference origins
and deferred writes require their own entries and tests before the v1 freeze.

Service 4, version 1 (`process_abi.h`) handles process registration, deferred
reports and termination. A process handle contains the live Context, process
row and its 64-bit creation serial. The row can be reused after release.
The handle remains stable across waits and fails after release, row reuse or
a call in a different Context. An active or reactive procedure, net resolver,
program initial or fork child is registered with a C resume function and its
model frame. Program identity, child-group inheritance and resource limits use
the same scheduler paths as tier 1. A model can start a process, cancel its
wait, kill it, exit its program, and query completion and retained callbacks.
Release requires a finished process outside its resume callback, with no
pending report or callback origin. A busy result leaves the process intact.
An end notification identifies the exact process until its record is released.

Deferred text is copied on enqueue. On successful callback enqueue, the
scheduler owns the model token until it calls the supplied function once with
run or drop. On failed enqueue the model retains the token. Flushing a process's
pending assertions or canceling a static assertion uses the native scheduler's
confirmation rules. The model keeps its callback frame alive until delivery.
The service exposes the current end reason, level, time, collection eligibility,
interrupt and overflow checks, and the kernel's error text and end note.
Diagnostic views expire on return from the synchronous sink. Invalid handles,
a busy process, allocation failure and termination during cancellation have
distinct statuses. User code must not throw across a C callback.

Service 5, version 1 (`scalar_task_abi.h`) exposes string handles, typed
string roots and random functions. A string belongs to its Context; handle
zero is empty. Model code can intern bytes, copy the current text through a
synchronous sink, get or replace a byte, take a substring, change case, compare
and parse integral or real text. Input and formatted SV strings discard NUL
bytes by the shared assignment rule. Queries specify whether an index is known.
Borrowed bytes expire when the sink returns. The Context host starts collection
with all typed roots, marks further handles and finishes or cancels the pass.
A failed mark prevents sweeping. Statistics expose live strings, entries,
bytes and pressure. Models must publish their transient roots before collection.

The random operations take the full 64-bit per-process generator state for an
initial seed, child creation, drawing, reseeding or an inclusive range. The
signed distribution call takes a resolved distribution kind, an explicit
32-bit in/out seed or the Context's default signed seed, and signed arguments.
It returns the native result and identifies an out-of-range SV argument
separately from invalid ABI arguments. All draws consume exactly the same
state updates as direct kernel calls.

Service 6, version 1 (`presentation_abi.h`) formats captured typed arguments
and parses memory-file text. Formatting uses the kernel format parser, time
scale and time format. Integral cells, raw string and pattern bytes, real
values and optional strength ranges are explicit inputs. The sink receives
the formatted byte string or a diagnostic, with a separate argument-mismatch
flag. Memory loading takes the declared dimensions, bit width, radix,
optional address bounds and permitted enum values. It delivers words in
native read order and the kernel's range, count or input diagnostics.
The dump-order entry returns element indices in write-memory order. Pointers
are borrowed only during the call; the model copies every result it retains.

Service 7, version 1 (`container_abi.h`) operates on the Context's native typed
heap. Layout and container type registration preserve flattened word masks,
initial values, four-state domains and typed string, nested-container and
object edges. Type and layout IDs are local to the Context that registered
them. A live container or cell token records its originating Context and
generation. Zero denotes an empty value. A token alone does not root a value.

Construction, copy, snapshot, indexed reads and writes, stable cell access,
queue edits, nested storage, sorting swaps and associative key lookup use
the same transactions, defaults, warnings and notifications as the VM.
Optional indices distinguish an unknown index from a known signed value.
The construct entry can request fresh words through a synchronous callback
after allocations succeed. Model buffers and callbacks live only during the
call. ABI argument errors are distinct from a native heap error or warning.

At a permitted safe point the model publishes its complete typed roots. The
collection entry includes retained lexical activation roots and the native
heap's object pins. An optional synchronous string visitor participates in
marking; failure cancels the heap sweep. Graph queries are read-only.

Service 8, version 1 (`object_abi.h`) registers immutable class descriptors
and uses the native heap for construction, shallow copy, field reads and
writes, dynamic dispatch, casts, object identity and weak references.
Field selection captures the receiver, declaring class, own field index and
a flattened word or bit window. Reads and writes validate the receiver's
generation, layout and rights. A constructor stage grants native
initialization rights only to its corresponding invocation. Finishing or
dropping the stage consumes it once. Pins keep an unpublished receiver alive;
copying a ticket does not acquire a pin. Pin acquisition or stage creation
reserves the result ticket before the native operation changes state.

Service 9, version 1 (`event_abi.h`) creates permanent named events and
managed event values, retains/releases runtime pins and supports event-valued
waits, triggered tests, immediate and delayed triggers. A model value carries
the originating Context; a managed value also carries its native generation.
Unknown/unrepresentable delays retain the kernel's distinct overflow handling.
A live subscription or pending trigger retains the event independently of the
model's pin. Collection at a permitted safe point consumes complete model
roots plus the Context's retained activation roots. The native backend owns
row reuse. The stats entry reports live and allocated objects and reuse state.

A nonzero pin or stage ticket belongs to one live Context and resource kind,
is never reissued during that Context's lifetime, and expires on release or
destruction. The model must release tickets before destroying their Context.

Service 10, version 1 (`signal_abi.h`) uses checked slot-element/bit ranges,
native domain words, process tickets and per-Context driver identifiers.
It applies procedural assignment and force holds, releases and held writes
through the scheduler, including the native underlying-value restoration and
observer notifications. Delayed drivers retain rise, fall and turn-off delays
and owned scalar side outputs. Sampled inputs, optional previous samples and
clocking blocks use the same pre-slot snapshots and event delivery as the VM.
Direct and delayed slot updates and string-character NBAs copy the model input
during the call. The model may enumerate pending slot values to publish typed
roots using its verified Design. No operation retains pointers into a model
word buffer.

Signal service 10, version 2 appends counted-slot operations to the version 1
prefix. Lookup of version 1 returns the existing table. A model may query
version 2 and select ordinary writes if the service is unavailable or a
preparation is declined.

~~~c
typedef struct kirima_counted_slot {
    const kirima_context* owner;
    uint64_t serial;
} kirima_counted_slot;

typedef struct kirima_signal_api_v2 {
    kirima_signal_api v1;
    uint32_t (*prepare_counted_slot)(kirima_context*, uint32_t process_row,
                                     uint32_t slot, kirima_counted_slot*, kirima_w4* initial);
    uint32_t (*commit_counted_slot)(kirima_context*, kirima_counted_slot, kirima_w4 final_value,
                                    uint64_t writes, uint64_t changes);
    uint32_t (*check_counted_write)(kirima_context*, kirima_counted_slot, kirima_w4 value);
} kirima_signal_api_v2;
~~~

The process row uses kernel numbering. Prepare returns success or a decline
before the generated body starts. Invalid requests are errors. A valid commit
for an accepted preparation does not decline after the body has begun.

Preparation validates the current generated process activation and a whole
32-bit four-state variable slot proved eligible under CODEGEN_SPEC.md. It
returns the stored initial value and an activation-bound token. The token
expires when that activation returns and permits one commit. A declined
preparation leaves the Context unchanged.

A commit takes the token, a final a/b pair and the logical numbers of writes
and value changes. The kernel validates the token and counts before
publishing. On success it stores the final value and accounts for the supplied
logical counts once, including any ordinary write used for publication. The
model commits after its last effect and before returning with recorded writes,
including a return taken at a stop or interrupt checkpoint. A body that issued
no logical write leaves the slot and counters unchanged.

The tier-check view of the service additionally receives each logical write
in its original source order. It compares the ordered effect trace and derives
the final value and counts independently from the VM trace and its initial
slot snapshot. It checks the requested commit without publishing effects to
the running Context. The normal kernel leaves this diagnostic callback absent.

Service 11, version 1 (`task_abi.h`) exposes waveform setup and controls,
source-file reads, plusargs and routed display output. The waveform descriptor
preserves the ordered scopes and variables, declared types and ranges, physical
slot identities, aliases, scope filters, glitch policy and explicit format
selection from the wave filename. Setup is called once before execution. File
and dumpvars calls report the native late/command-line disposition. Console
and file-monitor output use the destination captured by the scheduler.
Plusargs are supplied in command-line order; the first matching prefix is
used with the shared scan plan and typed assignment. File loading distinguishes
failure to open from an error during a read.

Service 12, version 1 (`observation_abi.h`), registers typed expression
watches, mixed waits, prepared slot waits, display monitors and captured NBAs.
A watch can name fixed slot ranges, permanent or managed event values, lexical
sensitivity ranges, and executed heap or activation reads. Implicit container
sensitivity identifies the declared handle slot and container type. The kernel
owns the subscriptions and retained generations. Evaluation, guard and optional
heap-filter callback state must remain live until the native registration ends.
Prepared waits use Context-owned tickets for immutable unguarded slot sets.
Capturing an NBA copies each ordered value or string-character update. A separate
registration binds an independent arbitrary-width signed or unsigned repeat to
ordered slot, named-value or expression alternatives. Rejected registrations
leave callback ownership with the caller. Accepted registrations invoke cleanup
exactly once, including immediate completion. Payload and control tickets are
different kinds and cannot be reused after consumption. The native scheduler
decides event delivery, countdown, cancellation, queue order and retirement.

Service 13, version 1 (`net_abi.h`) registers and evaluates strength networks,
scalar module paths and user-defined primitive tables. It retains both signed
endpoints of every strength interval, scalar origins and switch conduction.
Immediate and inertial changes, strength-only waits, display reads and selected
packed ranges use the native kernel. A path records each of its twelve
transition delays, including an unrepresentable delay, its declared endpoint
identities, group, condition and edge. The condition callback is borrowed until
detachment. The model can compile a complete UDP table into a Context ticket
and evaluate it with stable, synchronous port readers. Previous and current
inputs are observed in the same port order as the VM, including Z-to-X
normalization. Releasing the ticket invalidates subsequent evaluations.

Service 14, version 1 (`text_abi.h`), exposes parsed format pieces, static
scalar display conversion, aggregate pattern rendering and packed scan formats.
The kernel parses a source specifier before passing an approved floating-point
conversion to the formatter. An empty specifier selects the default display
conversion. Static time inputs are already expressed in global ticks. A pattern
uses a counted array of nodes, child and key ranges, declaration-ordered field
names, enum values and display ordinals. Cycles and invalid shapes return a
diagnostic without partial text. Binary output preserves NUL bytes until
assignment to a SystemVerilog string. Result views are borrowed during the
callback. The kernel also supplies the shared time-format and distribution
diagnostics and distribution name lookup.

Service 15, version 1 (`foreign_abi.h`), connects the verified Design and
generated model to the Context's VPI host. It describes declarations, physical
slots, generated-frame accessors, dimensions and per-invocation arguments
using value records. A transient accessor retains its owner's generation and
selection and is detached before its owner dies. Net write capability denotes a
verified whole physical net. A borrowed callback cannot grant the capability to
a selection. Registered routine signatures, compile and call phases, control
requests and diagnostics come from the same VPI host as tier 1. The driver
owns plugin loading and startup. Model-facing callbacks and result views must
not outlive the call, except the explicitly retained binding adapter.

Service 16, version 1 (`place_abi.h`), describes a reference by its physical
origin, element and bit window, local or external provenance, read permission
and actual container type. A one-cell model token identifies the originating
Context and a non-reused ticket. Generated code never decodes VM-private tags.
Slots use the scheduler's physical storage. Ordinary fields addressed across a
call use a generation-checked frame provider, which resolves the current cells
for each access and pins the frame while an owning view is live. A lexical
view retains its native activation. A stable heap cell retains its exact layout
and is published as a collection root. Class-field views hold an object pin and
preserve field selection and native write restrictions. Narrowing an existing
view cannot add write rights. The constructor stage remains a separate
capability. Releasing the final view removes its retention. Root visitation
must include retained frames and native pending values before collecting.
The model can attach and detach safe-point and pulse callbacks for its run;
nested registrations restore the preceding host hooks in reverse order.

Service 17, version 1 (`run_policy_abi.h`), provides per-run warning and
source-position counts, heap and object status dispositions, value defaults,
string replication and string conditional selection. Models identify an
instruction independently of its source position. Bounds and conditional-X
summaries retain both the total number of occurrences and the count of
distinct positions. Invalid replication warns once per run. An unknown
conditional preserves the chosen string handle when both strings have equal
contents, and otherwise yields the empty string. Source initialization consumes
the run's initialization RNG only in random mode. Memory-file writes report a
failure to open separately from a failure to write or close. The native kernel
and the VM use the same dispositions and file operations.

Service 18, version 1 (`execution_abi.h`), exposes the native real system
functions, four-state logical operators, real conditional selection and file
descriptor diagnostics. Resolve a math name to its row and arity before
execution. Both tiers use the same host math function and preserve the bits of
the selected real or shortreal operand. On an unknown condition, numerically
equal alternatives select the first operand, including its sign of zero.
Unequal alternatives yield positive zero. File diagnostics distinguish the
input-only fd requirement, closed handles, and an unknown descriptor.

The public C++20 helpers in `process_control.h` and `disable_plan.h` determine
call/step budgets and the affected call depths, scope and child births of a
disable. Generated code supplies its own frame rows and executes the resulting
kernel actions. The verified SIR provides the same monitor reads and formal
argument directions to all tiers.

#### Optional bounded combinational evaluator (service 19, version 1)

The unchanged descriptor-version-1 table is the prefix of an optional
tail containing an exact service requirement and one fusion body, in that
order. Inspect the tail only if table_bytes covers it and query_service(19,1)
returns a non-null capability. Ordinary resume entries have no such
requirement. ABI 0.5 continues to apply. All records use the platform C ABI.

* The capability starts with a uint32_t byte size. It has no callbacks.
* A slot descriptor contains uint32_t slot, width, planes. A body contains
  uint32_t slot_count, member_count, followed by pointers to constant slot
  descriptors, constant uint32_t process rows in evaluation order and
  void evaluate(kirima_context*, kirima_fusion_batch*).
* The batch contains, in order, a pointer to a volatile const sig_atomic_t
  interrupt flag, two uint64_t domain base pointers, pointers to constant
  uint64_t offsets and constant steps, then uint64_t ready, visited, writes,
  changes. A step contains a uint64_t consumer mask, a pointer to constant
  pairs of uint64_t changed-bit mask and consumer mask, and a uint32_t count.
  All pointers expire on return. Only validated scalar words may be written.
  Poll after each completed member and return the completed prefix on an
  interrupt. The host publishes that prefix before taking the interrupt.
* A final optional batch pointer selects an isolated check trace. The trace
  contains a pointer to caller-owned records and uint64_t capacity and count.
  A record holds uint32_t member rank and physical slot, followed by uint64_t
  old_a, old_b, new_a, new_b. Record each attempted full scalar write,
  including unchanged values, in order. Saturate at capacity and report
  overflow with count greater than capacity. A null trace disables recording.
  A check evaluates a private copy; only the reference updates live state.
  Neither normal nor checking evaluation can reenter the host during a borrow.

* The host bounds capacity below UINT64_MAX and checks allocation arithmetic
  before entering the shadow. Filling the last cell succeeds. On the first
  excess write, keep count at capacity+1, never store past capacity, and
  discard the incomplete trace. Do not report equality or replay live
  effects. A host receiving count > capacity reports a failed check, never a pass. If isolation or sufficient space cannot be established before
  executing the reference, use ordinary tier checking. Unexpected overflow
  after the check has begun is an internal check error (exit 3).
* Select the recording variant when generating the checking module. The
  normal generated store adds no trace-pointer test, trace counter, capacity
  check or record write. The two modules have distinct section 2 cache keys,
  even when they produce identical output. A trace pointer is not a key.
* The host checks the current observation generation immediately before a
  borrow (section 4.2). On a stale or exhausted generation, take the ordinary
  path. Release all borrowed pointers on return. Publish completed writes,
  logical counters and wait re-registrations in order, then consume SIGINT.
* For acceptance, inspect normal generated store code with and without
  tracing support and measure both warm native binaries on the same host,
  saved SIR, state and compiler flags (at least five alternating runs).
  Record medians, dispersion, host load, and actual fused calls in a separate
  diagnostic run. Report code generation and cold build separately from
  execution. A target which never enters fusion is a control only.

#### Optional clock-domain evaluator (service 19, version 2, P15 M2)

Keep version 1 and the service 20 prefix unchanged. Version 2 is a
separate optional capability with a uint32_t table byte size. A module
can append to `kirima_site_module_v1` a service requirement (19, 2),
a uint32_t domain count and a pointer to constant domain descriptors.
Zero the fields of unused optional services. Only inspect a complete tail.
Check the service, layout, design identity and every descriptor against
the verified design. Decline the extension when those checks fail.
Keep the ordinary entries available.

Each descriptor lists the clocked process rows, NBA destinations and
combinational process rows in reference order, with uint32_t counts and
constant array pointers, and an evaluation function. The host validates
the exact edge, order, ranges, observer exclusions and safe points
before entry. A call evaluates only private scalar storage for one
closed edge. Stage the active values, one ordered record per NBA and
the ordered fan-out trace in preallocated host-owned scratch. A record
keeps the process, physical slot, range and both value planes. Never
call back, borrow a live writable slot or retain pointers. Bounds,
arithmetic, generation or interrupt failures discard the uncommitted
result. Run the reference path if the full effect sequence cannot be
proved before publication. Keep the versioned requirements and
evaluation mode in the cache key.

Publish effects once through the kernel at the reference positions.
For checking, compare the isolated trace against the reference and
publish only the reference. Keep the ordinary path for unsupported
bodies, event or delayed NBAs, ambiguous ranges, observable interleaving
or unavailable verification. Verify negotiation, old modules, short
tables, trace overflow and an interrupted call.

#### Ordinary equal variable stores (service 20, version 1)

**Bind once at load/setup.** The loader negotiates the optional capability
`query_service(20, 1)` and validates a deterministic module-wide site list
against the verified design: process row and store ordinal, alias, variable
kind, fixed element, slice, width, domain and state conversion. Descriptors
use explicit positive widths. The VM/kernel setup resolves physical addresses
and the slot.writes counter once per (Context, loaded design). Publish only
after ordinary initialization and slot-table catch-up. Until ready, use the
canonical entry; the optimization must not move first-write initialization.
A shared library contains only immutable descriptors and entry points.

```c
#define KIRIMA_SERVICE_VARIABLE_SITE 20u
#define KIRIMA_VARIABLE_SITE_VERSION 1u
typedef struct kirima_site_v1 {
    uint32_t process_row, store_ordinal, sir_slot, element;
    uint32_t lsb, width, element_width, domain;
} kirima_site_v1;
typedef struct kirima_site_binding_v1 {
    uint64_t generation, bound_generation;
    const uint64_t *const *elements;
    uint64_t *logical_slot_writes;
} kirima_site_binding_v1;
typedef kirima_status (*kirima_site_resume_v1)(kirima_context *, void *frame,
                                               const kirima_site_binding_v1 *);
typedef struct kirima_site_module_v1 {
    kirima_fusion_module prefix;
    kirima_service_requirement site_service;
    uint32_t site_count;
    const kirima_site_v1 *sites;
    const kirima_site_resume_v1 *entries;
} kirima_site_module_v1;
typedef struct kirima_site_api_v1 { uint32_t table_bytes; } kirima_site_api_v1;
```

- **Entry selection.** The existing module descriptor starts at offset zero
  in prefix. Its table_bytes covers the whole extension. Preserve the service
  19 layout, zero its optional requirement/body when fusion is absent, then
  append the exact (20,1) tag. Probe only a sufficiently sized descriptor and
  capability table. A missing/truncated/unsupported optional extension uses
  the base resumes; an invalid design/layout/site identity fails validation.
  Do not list optional accelerators as mandatory services. Entries parallel
  the base body table; null means canonical. Site indices address the
  module-wide descriptor order. Select the bound resume and stable binding
  pointer during setup. At dispatch pass the pointer as the third argument
  of the already required body call. Preserve the activation payload and
  private_state. There is **no per-resume query, bind, borrow, release or
  descriptor walk**. Tear down once after active frames finish and before
  releasing storage or unloading the module.
- **Descriptor version coupling.** Service 20 v1 embeds the frozen service 19 v1 descriptor at offset zero. Changing that prefix layout for service 19 v2 also requires a new service 20 version and a separately negotiated descriptor. A loader must verify the prefix tag (19,1), or its absent zero tag, before interpreting the v1 tail. Size alone cannot identify it.
- **One Context generation.** The host owns a stable binding header and
  element-pointer array. An initially ineligible site gets a null element.
  At a store, first compare the live generation with the nonzero bound
  generation; then inspect the site pointer. A mismatch or null goes straight
  to canonical write. Only on a match may generated code read the element
  and increment the live counter with ordinary unsigned-64 semantics.
  Compare/increment in one segment with no host call; repeat this guard after
  any call before the next access. Never read a retired element or counter to
  check validity. On a difference do not modify either value before fallback.
- **Invalidation.** Before any slot addition/table lag, storage or counter
  relocation, state-mode/layout change, or newly marked hold/strength ownership
  that could invalidate a published site, revoke the Context header. The
  conservative v1 policy latches it invalid for the rest of that binding's
  lifetime (zero is permanently invalid; no wrap or reuse). This permits
  setup only once and makes even late ownership changes safe. Merely changing
  observers, or ordinary writes changing signal contents, does not revoke it.
  A synchronous observer that changes storage or ownership uses the same
  mutation hooks. A resumed or nested call sees the current header. No raw
  element value survives an intervening write.
  V1 deliberately keeps W disabled for all remaining sites after a runtime slot addition or a newly acquired hold invalidates the binding. Before P5, review rebinding or site-local invalidation using measured revocations and subsequent fallback writes.
- **Checking and lifetime.** Normal execution and each independently active
  checker use separate backing. Reuse the once-validated immutable site map.
  A check entry receives a binding for its own snapshot and counter; the
  checker prepares/invalidates its addresses when it creates/resets/grows a
  snapshot and never points it at live words or a nested checker's storage.
  Checker-only snapshot preparation and attempted-write recording are charged
  to check mode. Ordered effects are published once as specified in CODEGEN_SPEC.
  W-only keeps the existing post-write ending call, including on equality.
- **Cache.** Apply §2 even without fused islands. Include the site emitter
  revision, canonical SIR/schema, verified layout, analysis identity/options,
  descriptors, exact service versions, state mode, bounds/limits, options
  affecting emitted code and explicit execute/check. Preserve target,
  compiler/version/flags, public-header and source hashes, and ABI identity.
  Exclude live pointers, generation *values* and current observation state.
  Exercise old/absent capability, both cache-mode orders, two Contexts sharing
  a module, reentry, invalidation and teardown.
- **Frequency acceptance.** Instrument setup, site validation, invalidation,
  fallback and teardown outside timed runs. Repeated ordinary resumes must
  show one published binding per ready Context/design and zero resume-time
  binding/validation calls. Report setup and dispatch costs separately from
  instructions per attempted store; a cold or invalidated run may save less.

For the Ibex reference, 24,684,622 CombAt calls / 433,198 cycles = 56.98
resumes/cycle. The 16–32 instruction allowance applies only to each fixed
store attempt. In the cost model subtract a separate 56.98 × measured extra
dispatch instructions and amortize the one-time setup/teardown over 433,198
cycles. Verify zero ordinary resume-time service calls. Report any instructions
and lost fast-path coverage from invalidation separately.

#### Run-time severity reports (service 21, version 1)

A generated body that emits a report declares (21, 1) in the required services of its module.
The loader negotiates the pair before the first resume (4.1). Models that leave severity tasks
to the VM need no such entry. The ABI 0.5 kernel table and module descriptor retain their
existing layouts. The requirements in generated content participate in the section 2 cache key.

```c
#define KIRIMA_SERVICE_SEVERITY 21u
#define KIRIMA_SEVERITY_VERSION 1u

enum kirima_report_kind {
    KIRIMA_REPORT_INFO = 0, KIRIMA_REPORT_WARNING = 1,
    KIRIMA_REPORT_ERROR = 2, KIRIMA_REPORT_FATAL = 3,
    KIRIMA_REPORT_DEFAULT_ASSERT_ERROR = 4, KIRIMA_REPORT_RUNTIME = 5
};
typedef struct kirima_report_site {
    kirima_bytes file, scope;
    uint32_t line, column;
} kirima_report_site;
typedef struct kirima_severity_api_v1 {
    uint32_t (*report)(kirima_context*, uint32_t kind, uint32_t fatal_level,
                       kirima_report_site site, kirima_bytes message);
} kirima_severity_api_v1;
```

The caller evaluates the arguments once and passes the user message after SV formatting,
without a diagnostic prefix, scope suffix or newline added by the simulator. The kernel gets
the time in ticks from the scheduler at the call and uses the running design's precision.
The byte views use the service 2 representation, are borrowed through return, and may
have a null pointer only at zero length. An empty file and zero coordinates represent an
unavailable position. Present line and column numbers start at one. A column requires a line,
and a line requires a file. An empty scope denotes an unavailable scope.
The column counts source bytes as in SIR_SPEC 1, including one byte for a tab.
For a fatal report the level is its evaluated finish number (0, 1 or 2). For all other kinds
the caller passes zero.

Tier 1 calls the kernel operation directly. The C entry invokes that same operation.
The operation preserves scheduler execution order, including reports during final blocks.

- Each executed severity task adds one to its own unsigned 64-bit Context count.
  `DEFAULT_ASSERT_ERROR` denotes the implicit failure action of an assert or assume with
  no else. It increments both error and `assertion_failures` and prints the ordinary error
  line. An explicit `$error` with identical text increments only error. For a deferred
  action, count at execution in its assigned region. A queued action discarded before
  execution contributes zero. Elaboration diagnostics and settled unique/priority
  violations follow their own reporting paths.
- Retain the first `ERROR`, `DEFAULT_ASSERT_ERROR` (both kind error), `FATAL` (kind fatal)
  or design run-time error (kind runtime) in execution order. Copy its message, available
  position and scope, and capture its time. Later errors leave the first record intact.
  `RUNTIME` contributes zero to the severity-task counts. Kernel-originated design errors,
  including those from VPI, use the same first-error recorder at the point of failure,
  preserving their existing diagnostic destination and termination behavior.
- Emit the severity line once through the Context's diagnostic output (SYSTEM_TASKS 10.1).
  `FATAL` then requests the existing fatal end with its level. `RUNTIME` invoked by the
  model uses the design-error diagnostic and termination of SCHEDULER_SPEC 16.2.
  `ERROR`, `DEFAULT_ASSERT_ERROR`, `WARNING` and `INFO` return to the calling process.
  The driver reads the Context's counts and owned first record after simulation, including
  final blocks. CLI 2.2 and 2.8 govern exit codes and JSON. These counts are independent
  of PerfCount and `--stats=json`. A new Context starts with zero counts and no first error.
- The C entry returns `KIRIMA_VALUE_OK` for an accepted report, including one that requests
  termination. A null Context, invalid kind, byte view, position or level returns
  `KIRIMA_VALUE_INVALID` before publication. If storage for the line or retained record
  cannot be obtained, return `KIRIMA_VALUE_RESOURCE` before output, count or termination
  from this report. The caller takes the existing resource-limit path. No exception crosses
  the ABI. In `--tier-check` only the committed execution publishes diagnostic effects.

Verify the C entry with a calling module and the direct VM path with the same report
sequence. Include an earlier error followed by a fatal, equal messages from explicit and
implicit errors, a cancelled deferred action, a design error, two independent Contexts
and invalid arguments. Check stderr, first error, counts, final execution and end reason.

#### Line and branch coverage (P12 M2, service 23, version 1)

`query_service(23, 1)` returns an immutable C table
`kirima_code_coverage_api_v1` with `uint32_t table_bytes` followed by
`kirima_status (*hit)(kirima_context*, uint32_t point)`. Keep the ABI 0.5
table unchanged. Require this version only in modules emitting probes.
Validate the service, table size, function and SIR identity on load.
Include required services and instrumented SIR in the cache key.

`point` is a zero-based measured index in the verified design. Increment
the current Context's counter once with saturation and return
`KIRIMA_DONE`. A check replay adds only to its isolated record. For an
invalid index or unmeasured target return `KIRIMA_ERROR` without a hit.
Do not advance time, schedule events, look up names or expose pointers
to counters.

#### Expression coverage (P12 M4, service 23, version 2)

Version 2 appends
`kirima_status (*expr)(kirima_context*, uint32_t expression, const uint64_t* states)`
to the version 1 prefix. `states` packs two bits per term from the least
significant end: 0 false, 1 true, 2 unknown; the value for a term that
was not evaluated is ignored. The kernel classifies and increments with
saturation, and returns `KIRIMA_DONE`, or `KIRIMA_ERROR` without a count
for an invalid index. Require version 2 only in modules emitting
`code.expr`. A check replay adds only to its isolated record.

#### Level functions of a static island (P15 M1, service 24, version 3)

```c
#define KIRIMA_SERVICE_LEVEL 24u
#define KIRIMA_LEVEL_VERSION 3u
#define KIRIMA_LEVEL_KERNEL 0u
#define KIRIMA_LEVEL_UNWATCHED UINT32_MAX
#define KIRIMA_LEVEL_QUEUED (UINT32_MAX - 1u)
enum kirima_level_kind { KIRIMA_LEVEL_PLAIN, KIRIMA_LEVEL_CLOCKED, KIRIMA_LEVEL_CYCLIC };
typedef struct kirima_level_nba_v3 {
    uint64_t a, b;
    uint32_t slot, elem, lsb, width;
} kirima_level_nba_v3;
typedef struct kirima_level_api_v3 { uint32_t table_bytes; } kirima_level_api_v3;
typedef struct kirima_level_batch_v3 {
    uint64_t *domains[2];
    const uint64_t *offsets;
    const uint32_t *direct;
    uint64_t *ready;
    uint64_t writes, changes;
    kirima_context *ctx;
    const kirima_kernel_api *kernel;
    uint32_t island, member;
    uint64_t window, done;
    kirima_level_nba_v3 *nbas;
    uint64_t *words;
    uint64_t nba_count, word_count;
} kirima_level_batch_v3;
typedef struct kirima_level_function_v3 {
    uint32_t island, level, member_count, kind;
    const uint32_t *members;
    uint64_t (*evaluate)(kirima_level_batch_v3 *, uint64_t members);
    uint32_t nbas, words;
} kirima_level_function_v3;
typedef struct kirima_level_mark_v3 {
    uint64_t bits, members;
    uint32_t function;
} kirima_level_mark_v3;
typedef struct kirima_level_module_v3 {
    kirima_clock_module_v2 prefix;
    kirima_service_requirement service;
    uint32_t function_count, slot_count;
    const kirima_level_function_v3 *functions;
    const uint32_t *first;
    const kirima_level_mark_v3 *marks;
} kirima_level_module_v3;
```

An optional tail after the version 2 clock descriptor, whose fields and
those before it are zero when unused. Do not list it as a mandatory
service. An old module, a short table or an unsupported version uses the
ordinary entries. Version 2 (2026-12-26) adds feedback loops, and version 3
(2026-12-26) clocked members. A host runs only the functions of its own
version.

- **Functions.** Each lists the process rows of at most 64 members of one
  island and level, in process order. `kind` is `KIRIMA_LEVEL_CLOCKED`
  when they wait for edges, `KIRIMA_LEVEL_CYCLIC` when they belong to
  feedback loops, and `KIRIMA_LEVEL_PLAIN` otherwise; a function holds no
  mixture. The functions of an island are adjacent and ordered by level,
  then `kind`, then their first member. `evaluate` runs the members named by its bits,
  in row order, and returns those that completed. It returns at once when
  `kernel->ending` is true after a write through the kernel.
- **Loops.** A cyclic function ignores its argument. It goes once through
  its members in row order and runs each whose bit is set at that moment
  in both its word of `ready` and `window`. It puts the row in `member`
  before, and clears the bit in `ready` and sets it in `done` after. It
  returns `done`. The host zeroes `done` before the call, and may take
  bits out of `window` during a write through the kernel.
- **Clocked members.** A clocked function writes no slot. For each
  nonblocking assignment it puts an entry at `nbas[nba_count]` and adds
  one to `nba_count`, in the order of the statements. `slot`, `elem`,
  `lsb` and `width` name the target as in `schedule_nba`, whose rules for
  the value apply: `a` and `b` hold it, or for more than 64 bits `a` is
  its place in `words`, laid out as in the slot, and the function adds its
  words to `word_count`. `nbas` and `words` of the function table are the
  most entries and words that one call adds; the host provides room for
  them. Clocked members have no marks.
- **Marks.** `first` has `slot_count` + 1 entries, indexed by kernel slot.
  The marks of a slot name, for a change in `bits`, the `members` of a
  `function` that it wakes. At setup the host compares them with the
  registered waits, and the rows with the members' islands, levels and
  order. It declines the island when they differ. A slot wider than 64
  bits or with several elements has no marks, as every changed value of it
  goes through the kernel, which finds the members from their waits.
- **Stores.** `domains` and `offsets` locate the words of a slot. `direct`
  holds, by slot, `KIRIMA_LEVEL_KERNEL`, `KIRIMA_LEVEL_UNWATCHED` when
  nothing waits for the slot, or the number of the only island whose
  level functions wait for it, plus one. `island` holds the number of the
  running island plus one while the Active queue is empty, or while a
  later batch of the island takes the marks (CODEGEN_SPEC). It holds
  `KIRIMA_LEVEL_QUEUED` otherwise. A store with an unchanged value adds
  one to `writes`. A changed value is stored directly when `direct` is
  `KIRIMA_LEVEL_UNWATCHED` or equals `island`: it adds one to `writes` and
  `changes` and sets the marks in `ready`, one word per function. Any
  other changed value is passed to `kernel->write`, which counts it and
  may change `island` and `ready`. For an acyclic function, `ready` can
  name the marks of the later batch; a cyclic one always has its own.
- **Own stores.** A member keeps its bit in `ready` until it has run, so
  its own stores do not wake it. The host clears the bits of an acyclic
  function after the call.
- **Lifetime.** All pointers are borrowed for the call. The host arms the
  members again after the call, or before the next write through the
  kernel when a member of a loop shares a slot with another observer.

### 4.3 Resume functions and frames

```c
/* Resume function signature */
typedef kirima_status (*kirima_resume_fn)(kirima_context* ctx, void* frame);
```

- Frames have two levels.
  - **The process frame:** holds the thread set (active or reactive), the pending report queues, the head of the chain of calls, and the process's own resume position and automatic variables.
  - **The call frame:** one is allocated each time a task containing a wait is called, and they are chained. Each frame holds its own resume position (the number of a basic block), automatic variables and arguments, temporaries that live across waits, and a reference to the caller's frame. In recursion of automatic tasks, the length of the chain is decided at run time (SIR_SPEC.md 7.4).
- Resuming continues from the deepest frame of the chain. When a task returns, its frame is taken off and execution goes back to the caller's resume position.

The chain of frames while a process is inside task B, which task A called (where the diagram differs from the text, the text holds):

```mermaid
flowchart LR
    pf["process frame<br/>thread set, pending report queues,<br/>its own resume position and automatic variables,<br/>head of the call chain"]
    ta["call frame of task A<br/>resume position, automatic variables<br/>and arguments, values across waits"]
    tb["call frame of task B<br/>the deepest frame:<br/>resuming continues here"]
    pf -->|"calls A, which may wait"| ta
    ta -->|"calls B, which may wait"| tb
    tb -.->|"caller"| ta
    ta -.->|"caller"| pf
```

- A call of a function with no wait is an ordinary C call (not pushed on the chain). The layout is decided from the SIR and is the same whatever the tier. So a process that ran on tier 1 up to some wait can run on tier 2 from then on (whether to use this is decided in P3).
- A resume function runs until it enters the next wait or ends, and returns. Its return value (`kirima_status`) tells apart: it entered a wait; it ended normally; **it ended by kill or disable** (when it `kill()`ed itself, or `disable`d a block containing itself); an error; a request to stop was received.
- C++20 coroutines are not used (the design specification's rules for tier 2).

The shared frame descriptor is computed from the ordered SIR frame table on
64-bit targets. Offsets and sizes are bytes, alignment is 8 and a payload cell
occupies 16 bytes. Each integral element uses ceil(width/64) cells, least
significant cell first. Other scalar values and reference bindings use one
cell. The row's SIR type identifies its encoding and root kind. The first
segment assigns cells in row order, reserving one position for every fixed
unpacked array. The second segment holds these arrays in the same row order,
rightmost dimension fastest. A reference to an array stores one binding.
Ordinary rows have physical offsets. Scoped and captured rows have activation
bindings. Logical addresses cover all rows so a reference can identify a
sibling across an activation. The descriptor checks all size arithmetic before
publishing any row. An overflowing design fails verification. A reference's
cell size establishes its storage footprint. Operations that resolve its
identity and permissions belong to the owning runtime.

#### Violations of unique and priority (P15 M3, service 25, version 1)

```c
#define KIRIMA_SERVICE_VIOLATION 25u
#define KIRIMA_VIOLATION_VERSION 1u
typedef struct kirima_violation_api_v1 {
    uint32_t table_bytes;
    kirima_status (*report)(kirima_context* ctx, uint32_t process,
                            uint32_t site);
} kirima_violation_api_v1;
```

Approved on 2026-12-26. A module whose bodies report violations of unique,
unique0 or priority requires `{25, 1}`, and no other module does. The loader
checks the version, the table size and the entry. `process` is the number of
the verified SIR process that runs. `site` is the place of the
`report.defer` among all of the design: those of the processes first, then
those of the subroutines, each in the order of the design.

The host queues the report for the kernel process that runs this SIR
process, at the present time, and returns `KIRIMA_DONE`. It returns
`KIRIMA_ERROR` for a number out of range, and `KIRIMA_STOP` when memory runs
out. The call does not advance time, write a slot or schedule another event.
A check replay records the violation and queues nothing.

#### Bodies shared with the VM (P15 M3, service 26, version 1)

```c
#define KIRIMA_SERVICE_SHARED_BODY 26u
#define KIRIMA_SHARED_BODY_VERSION 1u
typedef struct kirima_shared_activation {
    kirima_model_activation base;
    uint64_t budget;
    uint64_t steps;
} kirima_shared_activation;
typedef struct kirima_shared_body_api_v1 {
    uint32_t table_bytes, activation_bytes;
} kirima_shared_body_api_v1;
```

Approved on 2026-12-26. A module with a body that generated code and the VM
run in turns (CODEGEN_SPEC.md, "Ordinary bodies that wait in generated code")
requires `{26, 1}`, and no other module does. The service has no function. It
tells the loader the size of the record that the host gives each activation of
such a body, which begins with `kirima_model_activation`.

Before each call the host clears `steps` and sets `budget`. The body adds the
SIR instructions that it ran to `steps` before it returns. It hands over by
returning `KIRIMA_DONE` with one plus the block to go on at as its
continuation: always at a block that the VM runs, and at the head of a loop
once it has run `budget` instructions. With a continuation of zero
`KIRIMA_DONE` ends the process, as before. `KIRIMA_WAITING` keeps its meaning.

#### Generated caller entering a waiting VM task (service 22, version 1)

```c
#define KIRIMA_SERVICE_WAITING_TASK 22u
#define KIRIMA_WAITING_TASK_VERSION 1u
typedef struct kirima_waiting_task_api_v1 {
    uint32_t table_bytes;
    kirima_status (*call)(kirima_context* ctx, uint32_t process,
                          uint32_t call_block, const kirima_w4* inputs,
                          uint32_t count);
} kirima_waiting_task_api_v1;
```

A module using this entry declares `{22, 1}` in the existing required-service
list. The loader verifies the exact service version, table size, non-null
entry, SIR identity and caller frame layout before the first effect. An
unavailable service or an unsupported body selects compatible execution at
load/bind time. ABI 0.5 and the module descriptor keep their existing layouts.
For mixed modules the section 2 key also includes the canonical SIR digest,
generator revision, frame layout, required service versions, state and
execute/check mode. Context pointers and process instances are runtime data.

The caller saves its live values in its activation and sets its continuation
to one plus the verified SIR return block (zero denotes initial entry). Only
encodable targets are eligible. `process` identifies the currently running
kernel process in this Context. `call_block` is the block in its verified
caller body ending in `call.task`; this terminator determines the callee,
parameter types and return target. The host checks the running activation,
site, token, parameter count and absence of an outstanding transfer from
this caller. Inputs are converted once in SIR order. Each packed integral
input of 1–64 bits occupies one width-masked `kirima_w4` in formal order,
under the caller's state mode. For zero inputs the pointer may be null.
The VM copies the cells into a new automatic call frame before executing
the task. The pointer is borrowed only until that copy finishes.

The Context dispatches the service to the VM which owns the process. The
host keeps one activation per live invocation, including its continuation
and payload. On synchronous return the service reports `KIRIMA_DONE` for
the callee and the generated caller continues immediately. If the task
suspends, the service and caller return `KIRIMA_WAITING` only after the VM
registered the actual wait. On wake the host resumes the deepest frame.
When that frame returns it runs the generated continuation in the same
process, thread set and scheduler dispatch, with its original NBA origin.
It consumes the saved return token once. No extra process, wake or Active
queue entry is created by this transfer.

Kill or disable unwinds affected activations and cancels their waits before
disposal; a disposed activation cannot be resumed. Propagate
`KIRIMA_KILLED`, `KIRIMA_ERROR` and `KIRIMA_STOP` at their existing
boundaries. Invalid input or identity fails before the new frame is
published. Allocation, depth limits and interruption retain the VM's
existing diagnostic and cleanup paths. A failure after an effect never
restarts the caller at its entry. The host calls a registered disposer
once after the last use, including on cancellation. Neither a VM frame
pointer nor a process from another Context is an argument to this service.

#### Generated bodies that enter their own waits (P4)

A generated resume function of a mixed module may enter a wait itself:
it calls the table's `wait_delay` or `wait_event` once, just before it
returns `KIRIMA_WAITING` (4.2). Its continuation then holds one plus the
SIR block at which it resumes, the encoding of the service 22 return
token; zero denotes the entry. The host accepts `KIRIMA_WAITING` without
an outstanding task call only with such a token of a verified wait,
records that block as the process's resume position, and fails the run on
any other token. Right after the return it takes the kernel's
delay-overflow mark and, if set, reports the VM's design error at that
wait. Under `--tier-check` the committed VM decides the position and the
host stores the token from it. The table's `wait_event` registers through
the same scheduler entry as the VM's event control, including the
cancellation when the run is ending and the resource-limit path on
allocation failure. The host may run some entries of the same activation
on the VM (CODEGEN_SPEC, entries). It calls the generated function only
with the token of an entry the model generated, and runs every other entry
on the VM from the recorded block; both share the frame and the resume
position. The host takes the generated entries from the model it built
the module from. A token the generated function returns at a verified
wait is accepted even when its continuation runs on the VM. No service,
table field or descriptor changes.

### 4.4 Errors and stopping

- The boundary's functions return errors as values. The details of an error (ID, message, source position) are put in the Context, where the driver takes them out.
- Requests to stop (SIGINT, and the limits on runs where time does not advance) are checked by looking at a flag in the Context: in tier 1 at the back edges of loops, in tier 2 at the back edges of loops and every so many instructions (SCHEDULER_SPEC.md 16.2). The kernel also looks at the SIGINT request before each event it runs, and tier 1 at each branch (approved 2026-10-18). The flag of SIGINT is the one variable outside the Context (CLAUDE.md): the driver's signal handler sets it, and the Context holds a pointer to it.

## 5. Rules of threads and calls

- One simulation thread owns all scheduling and visible effects. VPI and DPI-C calls are made synchronously from the execution kernel's thread. They cannot be called from other threads (a rule of the design specification).
- **The thread of the simulation (approved 2026-10-18):** the driver compiles and runs the design on one thread of its own, with a stack of 512 MiB, and the main thread only waits for it. Tier 1 runs a call that does not wait on the C++ stack, and lets the calls of one process nest 10000 deep (SCHEDULER_SPEC.md 16.2). Calls nested 10000 deep took about 11 MiB of memory in release, 20 in dev and 68 in asan (measured 2026-10-19), more than the 8 MiB a main thread often has.
- **The main thread and `--max-wall-time` (approved 2026-10-19):** instead of only waiting, the main thread waits for the simulation thread with a deadline. When the deadline passes, it sets a flag that is not a global variable (an atomic the Context points to) and waits again. The kernel and the VM read no clock; they look at the flag at the check points of SIGINT (4.4; SCHEDULER_SPEC.md 16.2).
- **Size of the stack (approved 2026-10-19):** with `--max-call-depth=<n>` (CLI.md 2.7), the stack is 512 MiB × n / 10000, keeping the ratio of the default, and never less than 512 MiB, as compiling runs on the same thread. If the thread cannot be made with that stack, kirimasim writes one line on standard error saying so and ends with code 2.
- **slang's threads (added 2026-10-21, approved):** front has slang do all its work on the calling thread (slang's `--threads=1`). Otherwise slang does part of the compilation on a thread pool whose threads have the system's default stack, 512 KiB on macOS, and statements or expressions nested about 1000 deep, which slang accepts, run out of stack there (#35). Measured on 2026-10-21 on a generated design of 2000 modules (1.3 MB), compiling and running took the same time either way (0.73 to 0.79 s, dev). On Linux, glibc gives a new thread the stack of `ulimit -s` (8 MiB on the machine checked), and those designs pass there with the pool too.
- **The stack left (added 2026-10-21, approved):** the count of nested calls (10000, SCHEDULER_SPEC.md 16.2) is the limit of the design; besides it, kirimasim stops before the stack of the thread it runs on runs out, on whatever thread that is and in every build (#38). When a Context starts running a design, and when front starts, the range of the current thread's stack is read once (on macOS with `pthread_get_stackaddr_np` and `pthread_get_stacksize_np`, on Linux with `pthread_getattr_np`) and kept in the Context or in front's state, not in a global. Each call of the design (the VM's synchronous calls, the calls the kernel makes for waits, and deferred calls) and each step of front's recursion over the syntax first checks that more than 1 MiB is left. If not, the VM ends the run with resource_limit (code 6), with the line of SCHEDULER_SPEC.md 16.2 saying `the stack of this thread is nearly used up`, and front stops with the diagnostic `<file>:<line>:<column>: error: nested too deeply for the stack of this thread` (code 2). Where the stack cannot be read, only the count applies.
- Generated code is built (the C++ compiled) in a process separate from the simulation.
- **Worker boundary (P7 M1).** Only certified computation inside static islands may run on workers (SCHEDULER_SPEC 3, CLI 2.11). The Context owns the workers, wait state and scratch space. Concurrent Contexts do not share these. A worker may read stable inputs and write its own reserved scratch. It cannot call the live kernel, mutate the simulation heap, wait on a simulated event or call foreign code. Use the existing generated interface only if all effects can be confined to private records. Otherwise use the serial path. The external ABI and service versions stay unchanged.
- The simulation thread owns all task lifetimes. Before a slot closes, before a pause or snapshot, and before releasing model storage or destroying the Context, join outstanding work and drain or discard its records in reference order. Park workers without locks needed by a snapshot child. If this cannot be guaranteed, refuse the in-process snapshot. Stop and join workers before teardown. An embedded model starts no workers on its own.
- **Functions the kernel calls for waits (added 2026-10-18, approved):** the eval and guard functions of waits (the expressions of monitor records, and `iff`) may write the variables of the subroutines they call and trigger events, as the SystemVerilog they come from may; front rejects other writes (SCHEDULER_SPEC.md 9.5). The kernel calls them while it walks its lists of waiters and monitor records, so it keeps such a change or trigger and announces it, in the order made, when the outermost walk ends, in the same time slot. These functions do not wait, and do not call the table's functions that run processes.

## 6. Typed heap, GC and safepoints (P1 amendment approved 2026-10-23)

**Implicit integral-container observation (approved 2026-11-06):** the
[observer contract](../notes/implicit-container-observers-proposal.md) adds static
typed bindings to the shared kernel. Snapshots contain length and normalized raw
integral words, with weak structure/cell markers; they are neither language
container copies nor GC roots. Snapshotting invokes no heap read/allocation observation hooks
or source evaluator. Equal copies retain ordinary cell-identity semantics and
reattach observation to the replacement. Cancellation and teardown invalidate
notices without allocation. Registration and snapshot replacement are
transactional; resource failures use code 6, malformed descriptors retain their
existing fault classification. No external C ABI version change is made.

The [approved container amendment](../notes/dynamic-containers-proposal.md)
defines the execution contract for dynamic arrays and queues (7.5, 7.10,
13.5.2). The Context owns typed containers and stable element cells. Kernel
layout descriptors contain no slang or SIR types. Handle 0 denotes empty.
A container holds cell tokens, rather than addresses into a growing vector.
Insertion preserves retained cells; deletion and replacement detach old cells.
Active references keep detached cells alive and writable. Whole-value copies,
including nested containers, allocate independent cells before replacing the
destination. Size/byte overflow and allocation failure return `resource_limit`
(exit code 6); no allocation exception crosses the kernel boundary and a
failed operation leaves the destination unchanged.

The C++ heap registers immutable element shapes without source-language types.
Equivalent nested queue shapes may have different capacities (6.22.2);
the tier still checks language type compatibility. Every retained nested
value is copied using its destination type and capacity, and any truncation
propagates `BoundExceeded` to the caller. Shape equivalence is computed at
registration so validation requires neither allocation nor native recursion.
`Heap::snapshot` instead copies using the actual source type and capacities,
as required by SIR's `container.snapshot`; empty remains handle 0. A tier
must retain the actual variable type in its reference binding even when its
value is empty or the ref formal has a different equivalent queue bound.

The VM's variable refs retain that actual type alongside slot/frame identity;
cell refs hold generation-checked cell tokens and their registered layout.
Read-only descriptor queries return copies rather than addresses that later
registration could invalidate. `Heap::storeNested` transports an already-owned
value into a one-container cell without another copy; its type must exactly
match the actual destination. Language assignments still use the explicit
copy operation first. A Context may receive an allocation source for its heap,
which must outlive it, so adapter failures can be checked deterministically.

Container-heap collection traces exact typed roots supplied by each tier: slots,
process and call frames, temporaries, retained reference cells, pending writes and events,
reports and callbacks. It follows nested containers and reachable detached
cells. Collection runs between time slots, at region boundaries, or at the
completed-instruction safepoints specified below, with all temporaries
registered and no DPI call in progress. A suspended DPI task still counts as
a call in progress. An incremental implementation may defer
collection to such a boundary; it must not collect with missing roots or claim
unbounded scalability from deferred collection. Unreachable table entries may
be reused, but stale tokens must never name a different value. Collection and
mutation report allocation failure without a partial replacement.

**Managed-event exception (approved 2026-10-26):** the managed-event registry
may additionally collect at a VM instruction boundary, including inside a
synchronous function or guard evaluation, when the complete event root set has
been published and every in-flight kernel operation retains its concrete event
pins. Collection executes no source callbacks, creates no simulated event and
changes no scheduling region or simulation time. Collector reentrancy and
collection during a partially published event store, argument/return transfer
or registration are forbidden. A DPI call, including a suspended task, still
forbids collection. Missing or unsupported event root providers forbid both
collection and enabling source execution that needs those providers; failure
must not sweep a partial root set. The container heap retains the boundary-only
rule above. Termination and `final` retain SCHEDULER_SPEC 16.2's deferred cleanup;
this exception adds no collection there. The container restriction above is
extended only by the separately approved transient-value amendment below.

**Containers held by objects as receivers (approved 2026-12-02):** a class
field of container type is a heap cell holding the container's handle. SIR's
`object.ref` names that cell with a cell reference of the kind `container.cell`
gives, so a receiver operation changes the container the field holds as it
changes a nested one (SIR_SPEC 5.8). The reference is a typed temporary, published
as a root like any reference, and lives only within the process step that makes
it. Class handles in associative keys and elements are object words of the cell
layout, traced as the elements of queues are; class keys compare by object
identity ([proposal](../notes/p5-associative-class-handles-proposal.md)).

**Event fields of objects (approved 2026-12-02):** an object field of event type
is a typed event word of its cell (`HeapWord::event`). The roots of the event
registry include the event words of every cell of the heap
(`Heap::visitEventWords`), a superset of those that reachable objects hold, so
an event lives at least as long as an object that holds it. Collecting the heap
frees no event; the next collection of the event registry frees the events that
no root names any more ([proposal](../notes/p5-event-properties-proposal.md)).

**References into a cell (approved 2026-12-02):** a cell reference may name a word
inside its cell where its target starts, such as the element of an associative
entry after the key words (SIR_SPEC 5.8, `assoc.cell`). The VM keeps the word in
the reference; every existing reference names word 0. `Heap::storeNested` gains a
form that stores into a given nested word; the existing form keeps its
single-word rule. A reference is still published as the root of its whole cell
([proposal](../notes/p5-associative-entry-references-proposal.md)).

**Transient-value amendment (approved 2026-10-27):** the container heap and
interned string table may additionally collect between completed VM
instructions, including within zero-time loops and synchronous functions.
Collection does not advance simulation time, change scheduling regions, or
invoke source callbacks. Existing termination and final-cleanup rules remain.

The complete typed roots include constants, slots and fixed-array elements,
active and retained activations, typed SSA regions and block/call arguments,
references and detached cells, pending writes and reports, event/NBA monitors
and callbacks, and unpublished native argument/return/capture transport.
Container descriptors identify string-valued leaves. Numeric and opaque words
are never guessed to be handles. Missing providers forbid collection.

Collection is non-reentrant and forbidden during partially published kernel
mutations, observer walks, argument/return/capture transport and active or
suspended DPI calls. Reentrant native paths retain their typed in-flight
values or suppress collection until publication completes. Allocation pressure
and thresholds are deterministic and proportional to the previous live set.
A bounded live set in an ordinary zero-time loop must not retain one
iteration's unreachable values per iteration. Large live values may determine
the retained size; allocation failure reports ResourceLimit (exit code 6).

Publish all roots and complete marking before sweeping either value table.
Root-publication or marking failure must not sweep a partial root set or
partially replace an assigned value. Required checks cover bounded zero-time
queue/string memory, nested functions, refs, detached cells, pending writes,
monitors, callback reentry, allocation failure, stale tokens and live string
interning. Existing outputs, scheduler order, expectations and PerfCount
budgets remain unchanged.

Before enabling this exception or source automatic-event construction, publish
typed slots, ordinary/scoped/captured fields, input values, every active SSA
region across nested/reentrant calls and callbacks, deferred arguments and
unpublished transfer values. Retain runtime wait/trigger/monitor pins; never
infer event handles from numeric, real, string or reference encoding bits.
Before `event.new` requires physical growth, allow complete-root collection;
any batching overhead must be bounded by retained roots and pending operations.
Clear inactive roots on every unwind/return/disable/completion/failure, preserve
retained descendants and pending operations, and restore prior hooks on every
exit. Do not retry source side effects. The [approved event amendment](../notes/managed-event-safepoints-proposal.md)
defines the required nonwaiting-loop, reentry, recursion, transfer, array, guard,
cancellation, delayed-target and allocation-failure matrix, physical-row bounds,
compiled omitted-root/premature-reuse controls and ordinary-path measurements.
Implementation status (2026-10-26): the [instruction-event checkpoint](../notes/instruction-event-execution.md)
connects typed SSA regions, pinned call payloads and native activation publication
to pre-growth event collection and scalar/fixed-array automatic declaration
defaults. Its tests include nonwaiting loops, recursion, callbacks, arrays,
delayed targets, cancellation, final exclusion and failure/reuse. Source event
value/formal/structure coverage remains partial; one historical rejection-oracle
migration was separately approved and applied in `4ba6b63d`. SSA regions retain all typed body words
conservatively rather than using minimal last-use liveness. The implementation
note records the evidence and unconfirmed scratch-allocation audit; approval
alone and finite tests do not establish full P1 completion.
It adds no dependency, C function-table ABI version, option, hidden knob,
performance-budget change or permission to change existing expectations.

Container implementation status (2026-10-24): the interpreter installs a scoped
`SafePointHook` when it first uses the container heap, and restores the prior
hook on every exit. The scheduler calls it after an outer region drains and
after the time-slot NBA arena is cleared, outside process and guard callbacks.
It does not call it after termination is requested or during `final` cleanup;
remaining allocations are released with the Context. This preserves the final
termination policy of SCHEDULER_SPEC 16.2. No simulated event is added.

The interpreter publishes container-typed slots (including static parameters
and fixed-array elements), live process/task frame fields, frame references,
retained cell references and deferred report arguments. Kernel-ended
activations are not roots unless reached through a live reference. Traversal
of activation references is iterative. `Scheduler::visitPendingValues` exposes
owned immediate/delayed NBA snapshots, pending drivers and held base/override
values; the interpreter filters them by their destination slot's type before
interpreting any bits. Numeric, real and other opaque words are never guessed
to be handles. SSA temporaries cannot cross a wait (SIR_SPEC 5.1), and
container-heap collection in a native process or synchronous call requires
the complete instruction-safepoint roots of the transient-value amendment.

The heap records committed graph mutations. Under `--collect=every-safe-point`
the interpreter also compares the typed root set, so dropping the last reference
triggers collection without another heap write, and repeated mutations of the
same handle are collected.
Root-publication or marking allocation failure reports ResourceLimit; no
partial root set is passed to collection and failed marking sweeps nothing.
Tests distinguish assignment failure (the old destination remains) from
collection failure after assignment committed (both complete values remain).
This implements roots for the current container SIR, not future class/DPI/VPI
providers. Front lowering executes the tested subset of dynamic containers
(P1_SUPPORT.md, "Dynamic-container foundation"); the other forms are not
lowered yet.

**Collection at safe points (P7 W2, approved 2026-12-12):** at the scheduler's
safe points the VM collects the container heap, the strings and the event
registry when the heap or the strings are under pressure (`Heap::underPressure`,
`Strings::underPressure`). The thresholds are those of the transient-value
amendment: deterministic, and twice the previous live set with a fixed
minimum. The event registry also collects before physical growth, as before.
Under `--collect=every-safe-point` (CLI.md 2.2) the VM collects at every safe
point whose roots or stores changed, as it did before this amendment. A
Context records the mode it was given, and the driver gives it the option's
value. A heap allocation that fails reports ResourceLimit at its instruction
without collecting first, in both modes. The grounds and the measurements are
in the [proposal](../notes/p7-w2-collection-pressure-proposal.md).
Implementation status (2026-12-12): implemented in `Interpreter::collectSafePoint`,
`Context::setCollection` and the driver. The unit tests that check the roots of
every safe point set `every-safe-point`.

The heap observation foundation is implemented with `Heap::setReadHook` and
`setChangeHook`. Hooks exchange their previous owner and stay within one
Context. A read records a nonempty container's element sequence/size or a
particular cell's value. Copying, snapshots and construction observe source
cells as they read them. Unknown/out-of-range selections record the container
structure without inventing a cell. Generation-checked observations do not
keep objects alive. Value notifications compare normalized words and run only
after a successful commit; queue insertion/removal reports structure changes.
Failed/no-op operations emit no changes. A clear or replacement changes a
variable binding, not the old object's contents; its slot/frame publisher must
supply that dependency. Observer callbacks must not throw, mutate or collect
the heap. `MonitorSpec::heap` captures reads under a scoped hook on every
evaluation. The scheduler keeps weak watch counts on objects/cells and records
matching monitor IDs with their serials in the shared ordered change queue.
Tiers call `flushHeapChanges` after publishing a mutation and before their next
instruction; native process returns and wait boundaries also drain it.
During a guard/monitor walk, draining waits for its outermost end. Stale notices
cannot reach reused records. Read sets are replaced only after complete capture;
allocation failure reports ResourceLimit without accepting an incomplete set.
Hook ownership is restored when the last heap monitor is removed.

The VM uses SIR types and actual refs for guard/watch operands, including reads
inside callees. A read-only, iterative `Heap::reaches` query filters the current
private-container graph of called functions (SCHEDULER_SPEC 9.5); global and
hierarchical reads remain dependencies. Graph queries emit no read observations
and create no GC roots. Monitor metadata uses the heap's Context-local allocation
source, allowing deterministic capture/notice failure tests. The VM diagnoses
these limits at the responsible instruction and detaches waits before its
callback frames expire. Public C++ metadata is extended; C ABI 0.3 is unchanged.
Front lowering of source-language containers covers the tested subset only (P1_SUPPORT.md).

Class, mailbox and weak-reference semantics extend the root descriptors when
those mechanisms are implemented. Weak references are not marking edges;
unreachable referents become null. `collect` notes the live references it
cleared and calls no hook for them; `announceCleared` reports each as a change
of the reference object, so a caller tells waits after the collection and
outside it (approved 2026-12-25, [proposal](../notes/weak-reference-proposal.md)).
The kernel's scheduler drains these notices at the end of the safe point.

### Array value exchange (approved 2026-10-25)

The [approved ordering contract](../notes/array-methods-proposal.md) adds the
C++20 `Heap::swapValues(type, actualContainer, first, second)` operation.
Validate both indices/type/handle before commit; invalid/equal indices do
nothing. Exchange normalized cell contents, preserving each cell identity,
container size and nested owned values. Allocate no new heap object.
Notify only changed cells after commit and update tracing bookkeeping for
nested values. Observer-metadata allocation failure follows the existing
positioned ResourceLimit policy; do not accept incomplete notifications.
Tier 1 still uses the C++ kernel API directly. No external function-table
entry, C ABI change, new dependency or exception across the boundary is added.

## 7. Libraries embedded in other simulators (P6)

Approved on 2026-12-06 ([P6 embedding M0](../notes/p6-embedding-m0.md), proposal B). Implemented in 0.6.1. [Embedding results](../notes/p6-embedding-m4-execution.md)

A library made by `kirimasim lib-create` holds the kernel, the VM and a verified design, and its C entries are those of LIB_EXPORT_SPEC 5. Only those entries are visible symbols: on Linux through hidden visibility and a version script, on macOS through hidden visibility and an export list. No C++ type, exception or object of the standard library crosses them. Each instance owns one Context, set as the current Context around each entry (9.6), so instances of libraries made from different designs, or by different kirimasim versions, live in one process. The shared library links the C++ runtime of the platform as a shared library; the static library is one relocatable object with only the entries global. Whether both keep two versions apart in one process is checked in M1.

## 8. Work in later phases

Section 4 and the public C headers specify ABI 0.5 status values, errors, ownership, frames and services. Process exit codes follow [CLI](CLI.md). The ABI 1.0 review uses the emitted-model criterion in the boundary proposal. Windows AOT requires loading and running a model built with MSVC.

- Class/mailbox/weak-reference GC extensions, fibers and DPI-C tasks;
  the dynamic-container heap and collection contract is specified in section 6.
The approvals below use the phase labels in effect before the November 26 revision. Consult the [current roadmap](../notes/p3-p7-roadmap-revision.md) for the mixed-execution work in P4, broader testbench work in P5 and parallel execution in P7.

- (Approved 2026-10-19.) The frame of a parent that a child process refers to is kept until the child ends, as a root of GC (P4; 6).
- (Approved 2026-10-19.) `$finish` called inside a DPI-C export is marked and returned to C, and the run starts to end at the end of the SystemVerilog statement; `svLogicVecVal` arguments and the storage of open arrays are valid only during the call (P4).
- (Approved 2026-10-19.) Only static islands with no side effects run in parallel; processes with `$display`, DPI-C, random numbers or `$finish` run on the main thread in the default order, so that results do not change with the number of threads (P5).

## 9. State and Contexts (approved 2026-10-20)

### 9.1 Purpose

- Separate Contexts can run in one process, one after another, or at the same time on separate threads.
- The same input gives the same output, whatever the order of the runs, whatever ran before in the same process, and whatever other Contexts run at the same time.
- Parallel execution within one simulation is covered by the worker boundary in section 5 and [CLI 2.11](CLI.md#211-simulation-threads-p7-parallel-execution-m1). It remains outside this section.

### 9.2 Terms

- **Context:** `kernel::Context`, the owner of the run-time state of one simulation (1). Today it holds the scheduler, the slot store, the strings, the counters (PerfCount), the output, the files, the waveform dump, the heap, the activations and the range of the stack.
- **Global state:** a non-const variable at namespace scope, a non-const static data member, a non-const static variable in a function, a `thread_local` variable, and a function (`instance()`, `get()` and the like) that returns one of them.
- **Immutable global data:** `constexpr` (and `constinit` const) tables and string literals. They are set before `main` and never change.

### 9.3 Rules

1. **No global state** in all of `src/` (front, sir, analysis, valsem, kernel, vm, codegen, driver), except what 9.4 lists.
2. **State in arguments:** a function that uses state takes the parts it needs (the scheduler, the slot store, the strings, the counters, the state of random numbers and the like) as arguments, or is a member of an object that holds references to them. It takes the whole Context only where the whole is needed: the entries from the driver, the start of a run, the calls of resume functions across the C boundary, which get the handle of the whole Context (4), and the conversion to that handle (`toC`).
3. **No "current Context"** is taken from a global or `thread_local` variable, except at the entries of VPI and DPI-C (9.6).
4. A Context can be **neither copied nor moved**.
5. **Nothing is shared between Contexts** but immutable data and the const input (the SIR of a design while no one changes it). A Context holds no reference into another Context. The exception is the flag of SIGINT (9.4), which every Context of the process sees, as a signal reaches the whole process.
6. **One thread at a time** uses a Context.
7. **Variables of static or thread storage duration:** non-const ones are banned, except what 9.4 lists. Const ones with dynamic initialization or a destructor that is not trivial (a `static const std::set` in a function, for example) are banned too: such a table becomes a `constexpr` one, or moves into the Context. This leaves no order of initialization or of destruction at exit to think about, and a compiler warning can check it (decided by a human on 2026-10-20, of two choices; the other allowed them, as a static variable in a function is initialized safely between threads since C++11 and does not change afterwards).
8. **Outside inputs** (environment variables, the time of day, random seeds from outside, the locale) are read by the driver only and given to the Context when it is made, or to the run as options. The kernel, the VM and front read none of them (CLAUDE.md: no environment variables during execution). A library of `lib-create` has no driver: its core reads the time of day once, when it makes the model, and gives it to the Context for the header of the model's dump; it reads no other outside input, and the library's other options come from `lib-create` (WAVEFORM.md 8; amended 2026-12-07 with P7 embedding M4, approved).
9. **Ending:**
   - `$finish`, `$fatal`, reaching a limit and the like are returned as the state of the Context (the reason and level of the end that the scheduler holds). The driver holds the table from reason to exit code (CLI.md 5) and turns them into the exit code; the kernel returns the reason only (decided by a human on 2026-10-20; the table is the driver's `exitCode` since #31). A library embedded in another simulator (7) has no exit code.
   - `exit`, `_Exit` and `quick_exit` are called only in the driver (now only `std::_Exit(130)` for the second SIGINT; CLI.md 5).
   - `abort` and `std::terminate` are not called. A broken internal invariant (a bug of kirimasim) is returned as the reason internal (`Scheduler::fail`), or, outside the kernel's boundary, thrown and caught by the driver, which reports `internal error` with exit code 3 (1: no exception crosses the boundary).
10. **The output** (the design's output and the diagnostics) goes where the Context says: the Context is given its output destinations when it is made (standard output and standard error by default). What a design reads from STDIN (`32'h8000_0000`; SYSTEM_TASKS.md 6.3) comes from where the Context says too: the Context is given the stream when it is made. A Context made with no destinations reads standard input; one made with its output destinations and no stream reads nothing from STDIN, and a read of it fails (added 2026-10-21, approved).

### 9.4 Exceptions

Only the following are allowed. The two mutable ones are each listed in `tools/global_state_allowlist.txt` with the file, the name, the item of this list and the reason; immutable global data (9.2) needs no entry.

1. `constexpr` tables (and `constinit` const ones).
2. String literals.
3. The one `volatile std::sig_atomic_t` flag of SIGINT, which only the driver holds (CLAUDE.md).
4. The "current Context" at the entries of VPI and DPI-C: one `thread_local` pointer (9.6; P5).

A table that interns strings belongs to the Context (now `kernel::Strings`).
Under the transient-value amendment in section 6, unreachable strings may be
reclaimed. Handle 0 remains empty; equal simultaneously live strings share
one handle. Reused entries have a new generation, so a stale token cannot
name another value. String views are borrowed until the next mutation or
collection; native code retaining a value across reentry must own its bytes
or pin its handle and reacquire the view afterward.

### 9.5 What the standard tends to make global

- All of these belong to the Context: the state of `$random` (with the implicit seed when no seed is given), of `$urandom` and of the random generator of constrained randomization; the counts of severity tasks if they are kept; the state of `$finish` and `$stop`; PerfCount; the plusargs (now given with each run in `vm::RunOptions`, which is the same).
- The limits (`--max-*`) are given with each run (now `vm::RunOptions` and the scheduler), not held globally.
- No initial seed is made from the time of day or the process ID.

### 9.6 VPI and DPI-C (the policy for P5)

- Handles, callbacks, the registrations of `systf` and `svScope` belong to the Context.
- The "current Context" (9.4) is set just before the kernel enters C code, and just before it resumes a suspended import task; it is put back when the C code returns, and when the task is suspended. It must be right even if a task is resumed on another thread (a fiber resumed there, for example).
- There is no global default Context.
- `vlog_startup_routines` are called once for each Context.
- In P5, Contexts that use VPI or DPI-C are guaranteed to run one after another in a process, not at the same time.
- Global state in the user's C code is outside what kirimasim guarantees.

#### DPI-C scalar and packed values

The public C header `svdpi.h` uses the C representations in IEEE 1800-2023 H.7 and H.8. The same declarations can be included from C11 and C++20. C++ callers use C linkage for imported and exported functions.

- `svScalar`, `svBit` and `svLogic` are unsigned eight-bit types. The codes `sv_0`, `sv_1`, `sv_z` and `sv_x` are 0, 1, 2 and 3. A two-state scalar uses the first two codes.
- `svBitVecVal` is an unsigned 32-bit word. `svLogicVecVal` is the same type as `s_vpi_vecval`. Its two unsigned 32-bit members `aval` and `bval` begin at byte offsets 0 and 4. Both headers share the `VPI_VECVAL` guard in either include order. Word zero carries the least significant 32 bits. `SV_PACKED_DATA_NELEMS(w)` gives the number of words for a positive packed width. VALUE_SEMANTICS section 1 defines padding at the kernel boundary.
- A SystemVerilog `byte`, `shortint`, `int` or `longint` maps to C `char`, `short`, `int` or `long long` respectively. An unsigned declaration uses the corresponding unsigned C type. The bits of a signed byte are preserved on hosts where plain C `char` is unsigned. A `shortreal` uses `float`, a `real` uses `double`, a `chandle` uses `void *`, and a `string` uses `const char *`.
- Scalar inputs and scalar function results cross by value. An output or inout scalar crosses by address. Packed inputs use a pointer to const canonical words. Packed outputs and inouts use writable canonical words even at width one. The SV declaration distinguishes a scalar from a packed array of the same width. An imported function can return the scalar types of H.8.9 or have a void result.
- Each call owns its temporary canonical words and string argument storage through nested calls. On return the kernel copies string results and changed string arguments into SV storage. C retains ownership of its buffers. A returned chandle preserves C pointer identity and can be null. VM and native selections use the same boundary.

C callers pass packed input vectors by the address of the first canonical 32-bit word. Output and inout formals receive writable storage owned by the caller. The export reads all inputs and inouts before executing the SV body and writes outputs and inouts in formal order on normal return. It ignores unused high input bits and clears them on output. A null address for a required argument is a runtime error at the import call site. A null chandle value is valid. Returned strings and strings assigned through an output pointer belong to the simulation and remain readable through the enclosing C import call. Foreign code that retains one beyond that call must copy its contents. IEEE 1800-2023 35.5.5, 35.6.2 and H.8.2–H.8.10.

An ordinary or pure scalar function import uses the first matching C linkage name in the run’s ordered library list. Executing a call to an unresolved function reports a runtime error at the call site. The VM owns each call’s argument storage and copies outputs and inouts back in declaration order. The driver uses the pinned libffi to apply the host C calling convention.

A context DPI-C import enters its declaring scope and records the SV call site for the duration of the call. Returning restores the previous scope and caller location. `svGetScope`, `svSetScope`, `svGetNameFromScope` and `svGetScopeFromName` use stable opaque handles owned by the active simulation Context. Unknown names and foreign handles yield null. `svGetCallerInfo` reports the SV source file and line when available. `svPutUserData` and `svGetUserData` associate a C pointer with a scope and user key for the life of that simulation. A successful put returns zero and an invalid scope or null data returns -1. The canonical vector ABI reports `1800-2005` through `svDpiVersion`. IEEE 1800-2023 H.9.3, H.10.1.3 and Annex I.

C functions supplied with `-sv_lib` can query the running tool name, version and command-line arguments with `vpi_get_vlog_info`. A context import can also use the supported VPI hierarchy, value and callback services. A design containing a context import retains the same static reflection information used by a VPI plugin, including in saved SIR. Each foreign call uses the invoking simulation Context; only a context import installs an SV declaring scope and caller location.

Time queries (H.13, Annex I) share the VPI time record and clock.
For a reflected module or generate scope, `svGetTimeUnit` and
`svGetTimePrecision` return its time exponents. With a null scope
both return the global simulation precision. `svGetTime` returns
the current 64-bit tick count for `sv_sim_time` and a real scaled
to the selected unit for `sv_scaled_real_time`. A null scope uses
the simulation unit. These operations return 0 on success and -1
without changing the output for a missing destination, invalid
format, missing Context or scope with no live time information.
A selected scope does not replace an explicit argument.

The public `svdpi.h` provides the word macros of H.10.1.2 and Annex I.
The include guard is `INCLUDED_SVDPI`. Both `SV_PACKED_DATA_NELEMS`
and `SV_CANONICAL_SIZE` round up a bit width to a word count, with
zero words for zero bits.
For a width from 0 through 32, `SV_MASK` sets that many low bits and
`SV_GET_UNSIGNED_BITS` keeps them. For widths below 32,
`SV_GET_SIGNED_BITS` fills the remaining bits from bit **at** the
width (bit zero is the low bit), as specified in the header. Both
extractions keep all 32 bits at width 32. The macros use unsigned
arithmetic. An application's `DPI_EXTERN` qualifies the public
functions at inclusion time. The header removes it afterwards.
On macOS and Linux the DLL import and export annotations are empty.

By default, define `XXTERN` as `DPI_EXTERN DPI_DLLISPEC` and
`EETERN` as `DPI_EXTERN DPI_DLLESPEC` within the Annex I.3
prototype guard. Simulator function declarations use `XXTERN`.
If either name was already defined without the guard, leave the
name alone and use the import qualifiers directly.
A caller supplying the prototype macros of Annex I with
`DPI_PROTOTYPES` selects `XXTERN` for simulator declarations.
`DPI_EXTERN` defaults to an empty qualifier in either case. Remove
the temporary prototype macros after the declarations.

The packed access functions of H.11.5 and the SV 3.1a utilities of
H.14.2 share one normalized bit index. The low bit has index zero.
A part select transfers 1 to 32 bits. A get replaces just that
many low bits in the destination word and preserves its upper bits
in both planes. A put preserves all bits outside the selected range.
The by-value result of `svGetBits` starts at zero. The 32- and 64-bit reads also start at a bit index. The caller
provides the entire selected range. Null buffers, negative indices,
and invalid part widths return zero for a scalar result and leave
destination memory untouched.

For these utilities the native buffer uses the same 32-bit word order
as DPI-C. `SV_CANONICAL_SIZE` counts words. A two-state word uses four
bytes. A four-state word uses eight, with `svLogicVec32.c` and `.d`
carrying the `aval` and `bval` planes respectively. Size queries give
the byte count, or zero for nonpositive widths. A whole-vector copy
clears unused high bits. Both generations of open-array vector
accessors use the same handles, bounds and element layout.

For a function imported with the deprecated "DPI" spelling, C receives
an opaque packed buffer reference (H.14.1, H.14.2). The reference
points at call-owned storage in the word layout above. Input and inout
values are copied in before the call. Only output and inout values
are copied back. The upper padding is ignored. An open unpacked
array uses the ordinary open-array handle with the same element
layout. This step covers function imports. It does not add legacy
task imports or exports. All declarations of one C linkage name must use the same version string (35.4).

A fixed-size unpacked actual can bind to a DPI-C formal with unsized unpacked dimensions and a scalar bit/logic, byte, shortint, int, longint, shortreal, real or fixed-width packed integral element. C receives an opaque `svOpenArrayHandle` in all three directions, valid through that invocation. Queries at dimensions 1 through the rank report the actual unpacked ranges. Dimension 0 describes the normalized packed width. The last unpacked index varies fastest, with the lowest index of each dimension at its C offset zero. The whole-array pointer and byte size describe contiguous C storage. Element pointers and canonical bit/logic copy functions accept SV indices. A null handle or an out-of-range index produces an empty result. Outputs start at the SV element type's default value and copy back on return. IEEE 1800-2023 20.7, 35.5.6, H.7.6, H.8.6 and H.12.

A one-dimensional dynamic array or queue of the same element types binds to an open array formal only for `input` and `inout`. An `output` formal with an unsized dimension requires a fixed-size actual (7.7). For length n at argument evaluation, dimension 1 has left and low 0, right and high n−1, and increment −1 even for a singleton. An empty array has a valid handle, right and high −1, zero elements and bytes, and null array and element pointers. The fixed range `[0:-1]` still has two elements. C cannot resize the array. An `inout` copies back the number of elements captured at the call. IEEE 1800-2023 7.5, 7.10, 20.7, 35.5.6.1 and H.12.

When the DPI-C import fixes every unpacked bound, C receives a pointer to contiguous elements of the same types as above. Copy in and out in declaration order. Within the C buffer use the formal ranges, with offset zero at the lowest numerical index of each dimension and the last dimension varying fastest. This holds for either direction of each range, including negative bounds. The buffer lasts through the call. Input changes in C are discarded. Output starts at the element default, and output and inout copy back in formal order. IEEE 1800-2023 35.5.6, H.7.6, H.8.7 and H.8.8.

A formal with sized and unsized unpacked dimensions together is an open array (approved 2026-12-27). A dimension that the formal leaves open has the range of the actual, and a sized one that of the formal, in the queries as for the indices of the access functions. An unsized packed dimension, `bit []` or `logic []`, also makes the formal an open array, with or without unpacked dimensions: dimension 0 is then `[n-1:0]` for the n bits of the actual, whatever its own packed dimensions are (H.12.1), and with no unpacked dimension `svGetArrayPtr` gives the canonical words of the value.

An unpacked structure, or an array of structures, passes by address in every direction, laid out as the host's C compiler lays out the corresponding `struct` (approved 2026-12-27; H.7.8). Each member has the C type that it has as an argument: a `real` is a `double`, a scalar `logic` an `svLogic`, a packed vector an array of `svBitVecVal` or `svLogicVecVal` of its canonical words, a `string` a `const char *`, a `chandle` a `void *`, a structure a nested `struct`, and an unpacked array an array with its lowest index first. Members stand in declaration order at the next offset that fits their alignment, and the size is a multiple of the largest alignment, on every platform that the releases support. Strings may also be the elements of an array, `const char **` in every direction (H.8.10.1). A string that C receives lasts through the call, and one that C leaves in an output is copied when the call returns. Every value that C can write is read before the first one is written to SystemVerilog, so a string without an address changes nothing and is a run-time error. An output starts at the default value of each of its members. The same holds for exports, with C's own objects in place of the buffers: an exported subroutine takes structures and arrays whose dimensions are all sized, and reads only inputs and inouts from them.

With the UVM provider selected, the three `uvm_dpi_get_*` entry points enumerate the original arguments and identify the tool. The `uvm_re_*` entry points compile and execute POSIX extended regular expressions and implement UVM's simplified notation. Slash delimiters select regular expressions. Simplified patterns match the whole string, and only `*`, `+` and `?` are metacharacters. Compiled expressions and the argument cursor belong to the run. The six `uvm_hdl_*` entries for checking a path, reading, depositing, forcing, releasing and releasing with readback act on the actual reflected object. Vector transfer uses the width of the SV formal and preserves X and Z. Access failures return zero. IEEE 1800.2-2020 19.6.2 and F.3.3.1; IEEE 1800-2023 35 and 38.

A DPI-C import declared as a task calls a C entry returning `int`. For a call that returns without suspending or being disabled, that result must be zero and output and inout arguments then copy back. A nonzero return while the SV process is active is a fatal disable-protocol violation at the import call site. Scalar, packed and open array arguments use the same representations as imported functions. A context task exposes its declaration scope and SV call site during the call. IEEE 1800-2023 35.9 and Annex H.

A DPI-C function export dispatches by its C linkage name and the currently selected SV declaration scope. A `context` import starts in its declaration scope and can select another instance with `svSetScope`. Each call runs the SV function synchronously in the same simulation. Nested imports and exports restore the enclosing activation and scope on return. Calling an export from an ordinary import, or selecting a scope without that export, reports a runtime error at the SV import call site. Numeric scalar inputs and return values, and void functions, use the same C representations as imports. IEEE 1800-2023 35.4, 35.5.3, 35.7 and Annex H.

An exported SystemVerilog task with no timing controls may run synchronously when called by a C implementation of a `context` imported task. Its C prototype returns `int`; a normal return reports zero after copying back output and inout arguments. An imported function cannot call an exported task, including through a nested context function. An ordinary imported task cannot call any export. Check the current import before entering the SV body. The call uses the selected SV scope and the same argument representations as function exports. IEEE 1800-2023 35.8, 35.9 and H.8.

DPI task suspension uses a private stack on the simulation thread. kirimasim preserves the nonvolatile registers and floating-point environment of the host ABI and switches sanitizer stacks when instrumentation is active. The initial targets are Linux x86-64 System V, Linux AArch64 and macOS arm64. Each live foreign call owns its stack until C returns. The current Context and selected DPI scope belong to the resumed call during a handoff. Returning to the caller restores its previous Context and scope. The host may resume a suspended stack on another thread after the previous handoff has completed. A stack allocation failure is a resource failure. During a normal C return, all output storage remains live until writeback completes.

An exported SV task can delay or wait on an event in the calling process. Its C caller suspends with its arguments and locals live. After a normal SV return, C sees status zero and the exported outputs. On disable, C receives status one and may query `svIsDisabledState()`. A disabled imported task returns one. A disabled imported function calls `svAckDisabledState()` before returning. Calling another export while disabled, a wrong task return status, or a missing function acknowledgement is fatal. IEEE 1800-2023 35.8–35.9.

Disabling the exported task itself does not disable its importing task: C sees status zero, and `svIsDisabledState()` returns zero. No output of a disabled export or a disabled import is copied back; the standard leaves those values undefined. A C frame still suspended when the simulation ends, after `$finish`, a run limit or the last event, stays suspended while final procedures run. When the Context is torn down, each such frame resumes in the disabled state with status one, so that C can release its resources; the protocol checks of a disable do not apply then, and no output is copied. The standard does not say how a simulation ends with live foreign frames. IEEE 1800-2023 35.9.

### 9.7 slang

- front makes slang's `Driver`, and with it the `SourceManager` and the `Compilation`, anew for each run, and shares none of them (now `src/front/front.cpp`, `src/front/lower.cpp`).
- slang itself holds process-wide mutable state (checked at b7f11c1 on 2026-10-20): the table of built-in functions (made once under a `std::once_flag`), the default diagnostic formatters, the capture and callback of its `OS` output, the time-trace profiler, a default `SourceManager`, and `thread_local` variables of its thread pool. kirimasim uses neither the `OS` capture and callback, nor the time trace, nor the default `SourceManager`. Of that state it changes only two flags: slang's `Driver` writes the colour flags of its `OS` output (`OS::showColorsStdout`, `OS::showColorsStderr`) each time it is made, and front makes one for each run. They are atomic since slang's main of 2026-10-21, so two `Driver`s writing them at once are not a data race.
- front can run on several threads at once: with those two flags atomic, `Driver`s made at the same time no longer race (found at ThreadSanitizer on 2026-10-20, gone from the nightly runs of 2026-10-21 on; #32). `front_parallel` (9.8) checks it in CI and in the nightly. Contexts whose designs were compiled before also run on several threads at once (`context_parallel`).

### 9.8 Tests

The tests that keep these rules are required tests (TEST_SUITE.md, "List of required tests"): running designs one after another in one process, at the same time on separate threads under ThreadSanitizer, and made and destroyed many times under AddressSanitizer, and the unit tests in a shuffled order in one process. `front_parallel` runs front on several threads at once under ThreadSanitizer (9.7); it is in the list but not a P1 condition (decided 2026-10-20). In P5 a test is added that resumes a suspended import task on another thread and checks the "current Context".

## Approved P1 execution amendments (2026-10-25)

The following operative contracts are normative amendments to the sections
identified in each contract. They supersede earlier incomplete or excluded
forms only as explicitly specified. Evidence sections retain their original
provenance and do not claim implementation. The
[approval record](../notes/p1-execution-contracts-2026-10-25.md) fixes scope and
preserves existing expectations and external ABI versions.

- [Shared automatic activations, captures and automatic events, sections 1–8](../notes/automatic-capture-proposal.md).
- [Event-controlled NBA: scheduler, lifetime and SIR/kernel boundary contracts](../notes/event-nba-proposal.md).
- [Delayed three-state side propagation: the Proposed amendments section](../notes/delayed-gate-side-proposal.md).
- [Class identity, initialization, ownership and execution, sections 1–10](../notes/class-runtime-proposal.md).
