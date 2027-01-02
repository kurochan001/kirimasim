# SIR_SPEC: specification of the intermediate representation SIR

[日本語](SIR_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** [SIR](../GLOSSARY.md#sir) is the typed representation used between
source processing and execution; the [dump
workflow](../USER_MANUAL.md#check-lowering-and-inspect-sir) explains what the current
diagnostic text can show.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Clocking-input amendment (approved 2026-10-29):**
[The approved contract](../notes/clocking-input-1step-proposal.md) adds typed
`ClockingBlock` descriptors: static clock range/edge, instance, event slot,
source ranges, distinct clockvar slots and location. Whole source ranges
retain signedness; packed selections are unsigned. The verifier checks bounds,
integral domains, matching widths/types, instance ownership and read-only,
disjoint destinations. The VM registers these with the shared kernel after
static initialization. Format 0 remains incomplete and does not print these
descriptors; complete SIR interchange must retain them. No ABI revision.

**Partial-port implementation of the approved MOS contract:**
[Section 4](../notes/mos-switch-proposal.md) permits structural partial net
connectivity. Static input/output connections between same-kind `wire` or
`tri` packed nets can use identity edges in the shared strength graph when
resolution requires them. Remove the directed value carrier for those
connections; retain each physical driver and its strength. Bit/part/concat
positions follow declaration order, including ascending and multidimensional
packed declarations. Mixed net kinds, force-observable endpoints, delayed
declarations, unpacked and dynamic partial connections remain unsupported
where shared driver resolution is needed. Older blanket partial-port
limitations are narrowed only by this implemented subset.

**SIR v1 (2026-11-22)** uses P1 exit commit `241e6aaf` as its baseline. Section 9 specifies the interchange grammar. Section 10 specifies the verifier shared by the reader and the front end. P3 takes a verified Design as its input for C++ generation. [P2 exit results](../notes/p2-runtime-review.md)

**Program execution amendment (approved 2026-10-23):**
[The approved program rules](../notes/program-execution-proposal.md) apply
to instance identity, reactive scheduling, inherited execution origin and
program completion. Implementation status is tracked separately.

**Phase scope amendment (approved 2026-10-23):** [P1_SCOPE](P1_SCOPE.md)
advances the Icarus-required subset of later-phase or out-of-scope work into
P1. Existing semantic rules remain; missing details need review before code.
The [P3–P7 roadmap](../notes/p3-p7-roadmap-revision.md) gives the current phase assignments for later work.

Priority: P0. Status: **approved (amendment approved 2026-10-15)**. The points of an independent review were applied to the version approved on 2026-10-14. P1 implementation checks draft language semantics; final SIR v1 interchange details are settled under the approved P2 amendment above. On 2026-10-18, what of 7.5 is not implemented yet was noted (approved). The same day, delay operands of any width were allowed (1, 7.2; approved). On 2026-10-19, the instruction `cond.x` for `--cond-x` was added to 5.2 (approved). The same day, 8 was made to point to how kirimasim applies 13.4.4 (approved). On 2026-10-20, what a `cont` process drives was set apart from what it writes (3.4, 5.6, 9, 10; approved). The same day, the write ranges were made to leave out what the tasks a process calls write (3.4; approved). The same day, they were made to leave out what the action of a deferred assertion writes too (3.4; approved). The same day, the slot that puts out the initial value of a delayed sequential UDP, and the names of the elements of arrays of UDPs, were added to 5.5 (approved). The same day, the descriptor of `$fstrobe` and `$fmonitor` was added to `strobe` and `monitor` (5.2, 7.1, 7.2; approved). On 2026-10-21, how `$readmemb`, `$readmemh`, `$writememb` and `$writememh` take their memory was added to 8 (approved). The same day, the dump table was added to 2 (WAVEFORM.md; approved). The same day, the operands of `$dumpfile` and `$dumpvars` were added to 8 (approved). The same day, the row of an enumerated type that `$readmem` takes was added to 8 (approved). On 2026-10-30, a ref or const ref argument of an unpacked structure type was made a ref argument per leaf (8; approved). The same day, automatic arrays of structures, arguments that are arrays of structures and functions that return them were given a frame variable, an argument and a `$return` per leaf (4.2, 8; approved). On 2026-10-31, slices as the actuals of array arguments were added to 8 (approved).

**Amendment of M3b (approved 2026-10-15):** in stage M3b of the P1 plan, instructions for merging values, values across waits, unpacked arrays, the type table, subroutines and process control were added, and the text form was changed to refer to things by number. The sections changed say "amendment of M3b".

**Addition on static initialization (approved 2026-10-16):** the process kind `static-init` was added to 7.1.

**Addition on where meaning is decided (approved 2026-10-16):** the principle that meaning is decided when SIR is made, and does not change with tier or container, was added to 1.

**Exceptions to slang's constant evaluation (approved 2026-10-16):** 6 gained the rule that expressions containing system functions with known errors in slang are computed at run time. On 2026-10-17, the conditional operator with patterns was added to the exceptions (approved). On 2026-10-18, the numbers of those slang issues were recorded (approved). The same day, it was recorded that both were fixed upstream, slang was raised, and they were removed from the list (approved).

**Addition of the instruction for pending reports (approved 2026-10-16):** `report.defer` was added to the table of 5.2.

**Addition of the design's precision (approved 2026-10-16):** that SIR holds the time precision of the whole design was added to the table of 2, the text form of 9 and rule 10 of 10.

**How nets that need resolution are represented (approved 2026-10-16):** the last paragraph of 3.5 was changed to represent them with driver slots and the `resolve` instruction.

**Collapsing ports, the scope of reports, package variables (approved 2026-10-16):** 3.5 was changed to collapse connections between nets whatever their direction (the same day, an error in the description of slang's warnings was corrected). `report.defer` in 5.2 gained a scope operand. 2, 3.3 and 7.1 gained where variables of packages and compilation units are placed and how they are initialized.

**Exception to the write restriction (approved 2026-10-18):** the slots of variables and arguments of static subroutines were excluded from rule 6 of 10.

**Expression items of event controls (approved 2026-10-18):** 7.2 gained, as events of `wait.event`, expression items represented by a function that returns the expression's value (kind `watch`).

**Constants where this document's reading differs from slang (approved 2026-10-18):** 6 gained, as things computed without slang's constants, conversion from real to integer and unary `+` of 4-state values. On 2026-10-28, the string conversions `atoi`, `atohex`, `atooct` and `atobin` were added (approved).

**When the copy back of an argument finds its target (approved 2026-10-18):** 8 says that the indices of an output or inout actual are evaluated on return, and those of an inout actual also at the call.

**Marking the conditions `--cond-x` reports (approved 2026-10-19):** 5.2 gains `cond.x`. Which conditions `--cond-x` reports (those of `if` and `?:`, and the expressions of `case`; CLI.md 2.2) is a decision about constructs, so `front` marks them when it makes SIR; a tier cannot tell them from the same instructions made for loops and waits, and a 1-bit condition has no `truth` instruction at all.

SIR (slot-indexed IR) is kirimasim's intermediate representation, made from the result of slang's elaboration. It is a form in which everything needed for execution is decided statically, and both tier 1 (the VM) and tier 2 (C++ generation) are made from the same SIR. The meaning of values follows VALUE_SEMANTICS.md, and events and time follow SCHEDULER_SPEC.md. The text of the standard (IEEE 1800-2023) is not copied; grounds are given by clause number.

Draft language semantics are checked during P1; P2 finalizes the SIR v1 interchange contract after P1 completes. Corrections and outstanding detailed contracts need human approval.

**Class task-cast execution (2026-11-03):** Under approved class contract 5,
`%r:class = object.cast.required value` uses the same typed source/destination
validation as `object.cast`, but an incompatible cast raises a design runtime
error before the destination store. [Implementation and limits](../notes/class-task-casts.md).

**Clocked class implementation (2026-11-04):** Under approved class contract 5–7, `ff`/`ff-plain` execute supported object bodies while their numeric triggers and guard/watch callback closures retain the observer boundary. Implicit-sensitivity bodies keep their prior limitation. No instruction, semantic contract or ABI changed. See [execution evidence](../notes/class-clocked-execution.md).

## 1. Design principles

- Nothing is looked up by name during execution. Signals and variables are referred to by slot number, functions by function number, and virtual methods of classes by table index. The name table is kept separately, only for VPI, waveforms, `$dumpvars`, `uvm_hdl_*` and diagnostics.
- The type of an expression (width, signedness, 2-state or 4-state) is decided statically. Width and signedness are slang's typing as it is, not computed again in SIR (VALUE_SEMANTICS.md 2).
- Every instruction carries a source position (file number, line, column). **Positions in macro expansions (approved 2026-12-14):** a position in text expanded from a macro, its actual arguments and the macros it invokes included, is the position of the outermost invocation, in the file where that invocation is written. A position in included text is in the included file. An expansion has no file number of its own. Every record of SIR that carries a position follows this rule, and so does every run-time message and coverage row that prints one.
- **Source coordinates ([#279](https://github.com/kurochan001/kirimasim/issues/279)).** Lines and columns start at one. A column counts bytes from the start of the line in the source file. In UTF-8 each byte of a multibyte character counts and a tab counts once. Zero means that the corresponding coordinate is unavailable. A line without a column identifies the line only.
- SIR made from the same input is the same every time, numbering included (NFR-6). Numbers are given by walking the tree slang elaborated in a fixed order (depth-first over the instance tree, in order of appearance in the source).
- **Meaning is decided when SIR is made (approved 2026-10-16):** decisions about the meaning of constructs are made by `front` when it makes SIR, and the meaning of SIR's instructions is set by this document, VALUE_SEMANTICS.md and SCHEDULER_SPEC.md. Tiers 1 and 2 only execute and translate SIR's instructions mechanically, and do not vary behaviour by anything but the kind of instruction and the types of operands. The same statement becomes the same sequence of instructions in whatever container it is (module procedures, class methods, automatic tasks, fork branches, interfaces, generate, packages); only the place (slot or frame) differs.
- System tasks, system functions and built-in methods (methods of strings and enumerated types and so on) are written by name in SIR. Each tier resolves names to numbers when it loads SIR, and does not compare names during execution (amendment of M3b).
- Results of analysis (that X never arrives, static islands and so on) are not written in SIR. `analysis` keeps them as separate tables indexed by SIR's numbers (amendment of M3b). This keeps SIR a form decided uniquely by slang's result, so that fixing an analysis does not change the text of SIR.
- Delay values are held in steps of the whole design's time precision. `front` converts from the module's time unit (7.2; amendment of M3b). **A delay operand (of `wait.delay`, `nba.delay`, `trigger.nb` and `drive.delay`) is an integral value of any width (approved 2026-10-18):** `front` counts the steps in as many bits as they need, and a value of 2^64 steps or more takes the time past the largest time, a run-time error of the design when it runs (SCHEDULER_SPEC.md 8). A constant delay that does not fit in 64 bits is such a value, not an unsupported construct.
- `sir::formatVersion()` returns 1. Changes to canonical bytes or their interpretation require a new integer version. Readers reject unknown versions before execution. Optional analysis tables have independent identity and invalidation rules.
- **Adding an instruction to format 1 (approved 2026-12-02):** an instruction may be added to format 1 when no existing document changes in its bytes or its interpretation. A reader that does not know it rejects the document before execution, as it rejects any unknown instruction. The first such additions are those of 5.8, "P5.1 associative arrays with integral and string keys".

## 2. Overall structure

The SIR of one design consists of the following.

| Element | Content |
| --- | --- |
| Time precision of the whole design | The smallest precision of all design elements (held as a power of 10 seconds). Delay values and times are counted in these steps (SCHEDULER_SPEC.md 1; added 2026-10-16) |
| Slot table | Where every signal and variable is placed, and its attributes (3) |
| Name table | Hierarchical name → slot (and aliases). Not used during execution |
| Instance table | Instance number, parent, definition (module × set of parameters), scope name. Packages and compilation units (`$unit`) that have variables or static subroutines also have one row each (kinds `package`, `unit`; approved 2026-10-16). With foreign reflection every package and every compilation unit has one (2026-12-24) |
| Type table | Layouts of packed and unpacked aggregate types, enumerated types and classes (4.3) |
| Process table | Each process's kind, starting condition, write ranges, table of frame variables, and sequence of basic blocks (7) |
| Subroutine table | Arguments of functions and tasks, return type, table of frame variables, sequence of basic blocks (8) |
| Constant table | Values of large constants, reals and strings (4-state included; 6) |
| Source table | File number → file path. One entry for each file buffer that `front` read, each inclusion of a file being a buffer of its own; a macro expansion adds none (1; approved 2026-12-14). A name that a `` `line `` directive gives the text after it is an entry of its own (22.12; 2026-12-24) |
| Dump table (added 2026-10-21, approved) | For WAVEFORM.md only: the scopes a dump can name, each with its hierarchical name, its kind (module, begin, fork, task, function) and the scope around it; and the variables, each with its scope, its name, its VCD type, width and reference range, and the slot (and the leaf of an unpacked structure) that holds it. front makes it from slang's model (WAVEFORM.md 2). It is read when dumping starts, to choose what to dump; nothing is looked up by name while the design runs (1). The arguments of `$dumpvars` that name scopes or variables are given to `syscall` as numbers of its rows. The current format-0 dump (9) leaves it out; the selected complete format 1 must preserve it |
| Port dump table (added 2026-12-25, approved under the maintainer's standing approval) | For WAVEFORM.md 9 only, in a design that calls `$dumpports`: the ports of the instances that the calls name, in the order of their rows of the dump table and of the module's port list. Each has its row, name, range and direction, the bits of the slots that hold it from the least significant one, or a whole real slot, and, for an `inout` port, the rows of `strengthOrigins` that drive each bit, with whether the driver stands in the instance or below it |

How the tables refer to each other:

```mermaid
flowchart LR
    proc["Process table<br/>kind, starting rule, write ranges,<br/>frame variables"]
    sub["Subroutine table<br/>arguments, return type,<br/>frame variables"]
    bb["basic blocks of instructions"]
    slot["Slot table"]
    inst["Instance table"]
    type["Type table"]
    const["Constant table"]
    src["Source table"]
    name["Name table<br/>not used while the design runs"]
    dump["Dump table<br/>for waveforms only"]
    proc --> bb
    sub --> bb
    bb -->|"read and write"| slot
    bb -->|"call"| sub
    bb -->|"types of values"| type
    bb -->|"large constants, reals, strings"| const
    bb -->|"source positions"| src
    slot -->|"owner"| inst
    name -->|"hierarchical name to slot"| slot
    dump -->|"variables to dump"| slot
```

## 3. Storage and slots

### 3.1 Slots

- A slot number (SlotId) is a 32-bit unsigned integer, the index into the slot table.
- Each row of the slot table holds:

| Item | Content |
| --- | --- |
| Area | 2-state, 4-state, real, handle (3.2) |
| Offset | The word offset within that area |
| Width and signedness | Bit width, whether signed |
| Kind | Variable, or net (kind of net: wire, tri, wand, triand, wor, trior, tri0, tri1, supply0, supply1, uwire, trireg; or nettype, for a net of a user-defined nettype, 3.6) |
| Array shape | For a fixed-size unpacked array, the range (left and right index) of each dimension. The whole array is one slot, with its elements placed contiguously in the slot (amendment of M3b; 4.2) |
| Flags | Observable, force target, multiple drivers, needs drive strength |
| Owner | Instance number (and the subroutine number for a variable of a static subroutine) |
| Name | A row of the name table. Used only for diagnostics and `--dump-sir` |

- There is no flag "proved never to receive X" (amendment of M3b; how results of analysis are treated in 1).

### 3.2 Areas

| Area | What it holds | How one value is represented |
| --- | --- | --- |
| 2-state | Values of 2-state types | A sequence of 64-bit words (1 word for widths up to 64) |
| 4-state | Values of 4-state types | A sequence of `(a, b)` pairs per 64 bits, a and b placed next to each other (VALUE_SEMANTICS.md 1.3) |
| Real | `real`, `realtime`, `shortreal` | `double` (`float` for `shortreal`) |
| Handle | Classes, strings, dynamic arrays, queues, associative arrays, events, chandles, virtual interfaces | An execution-kernel handle; dynamic containers use Context-local generation-checked tokens (RUNTIME_ABI 6). null is 0. Defaults in 3.2.1 |

- The area is decided by the declared type alone (amendment of M3b). Holding slots that analysis showed never receive X in 2-state form is something tier 2 does as its own layout (P3).

### 3.2.1 Defaults of the handle area

- Slots of type `event` each get one event object of the kernel, made at elaboration. The default is not null (checked: 6.8, Table 6-7). They become null when null is assigned (15.5.5) and when a null reference is copied into them. Reading an element of an array that does not exist gives null (Table 7-1) (P16 M2, approved 2026-12-19).
- The default of type `string` is the empty string. A handle of 0 is taken as the empty string (rule of this document), so that no object is allocated each time a string of length 0 is made. `len()`, concatenation and comparison treat 0 as a string of length 0.
- The default of classes, interface classes, chandles and virtual interfaces is null (0).
- The default of dynamic arrays, queues and associative arrays is empty (0 elements). A handle of 0 is taken as empty (rule of this document; dynamic arrays and queues are P1 under the amendment approved 2026-10-23).

### 3.2.2 Extra bits

- Extra bits above the width are always 0 (both a and b). The verifier and run-time checks check this.
- Packed structures and unions, and packed multidimensional arrays, are placed in one slot as a bit vector of the same width. The position of each field and element is held in the type table (6.11.1 of the standard makes these equivalent to simple bit vectors).

### 3.2.3 Virtual interface values in P2

The first execution subset of IEEE 1800-2023 25.9 covers scalar virtual interface variables in slots and automatic frames, assignment of a compatible concrete instance or handle, reassignment, comparison for equality or inequality (including null), and access to named packed integral data members. A compatible handle identifies the same elaborated instance after copying. The selected modport and actual type and value parameters participate in type checking by slang. The first subset uses unrestricted interface handles with static modport connections continuing under their existing rules. Virtual handles with a selected modport, calls through handles, and virtual clocking blocks are deferred.

SIR retains a distinct handle type with its interface specialization and a finite elaborated binding table. Null is zero. Every concrete value has a nonzero identity unique to its instance within the design. A data member has a numeric identity and its table associates each compatible instance with that member's typed static storage. Format 1 preserves the specialization, instance and member bindings. The verifier checks valid and distinct entries, matching types, and that each member binding belongs to the identified declaration or its verified storage alias.

Member reads and procedural blocking writes evaluate the receiver once and operate on the bound instance's real storage, including its existing event notifications. Selecting a member through null terminates the simulation with a positioned design runtime error. Comparing to null is valid. Deferred updates through a virtual receiver are diagnosed until the captured-target representation is available.

**P5.4 amendment (approved 2026-12-05; [proposal](../notes/p5-clocking-vif-proposal.md), slices 1 and 3).** A handle also lives wherever a class handle can: class properties (including a class's type parameter), elements of fixed, dynamic, queue and associative arrays, and arguments and results of subroutines, with the same value. A handle may select a modport; slang checks assignments and directions from its type, and the value and members are those of the instance. Members are every variable, net or named event of the instance whose type a static hierarchical reference supports. Reads, blocking writes, nonblocking assignments (with or without an intra-assignment delay), named-event waits and triggers, calls of the interface's tasks and functions, and clocking blocks (event controls, clockvar reads, synchronous drives) through a handle use the instance it holds when the call starts, or when the target's indices are decided: for a nonblocking assignment when it executes, before its delay (SCHEDULER_SPEC 13). Front lowers each of them as a branch on the handle over the type's binding table, with one static access or call per instance and the positioned fatal error for null; no instruction is added for them. Modport expressions stay outside P5.

### 3.3 Lifetimes and placement of variables

Rules of the standard (checked: 6.21, 13.3.1, 13.3.2, 13.4.2):

- Variables declared in a module, interface, program or checker, outside subroutines and processes, are static.
- Tasks and functions in a module, interface, program or package are static by default. Those marked `automatic`, or inside a module or the like declared `automatic`, are automatic. Tasks and functions in a class are always automatic.
- Variables in a static subroutine or block are static by default; variables in an automatic one are automatic by default. In either, an individual variable can be changed by marking it `automatic` or `static`.
- The variables of a static task, **arguments (input, output, inout) included**, are shared by all calls of the same task in progress at once, and keep their values between calls. They are held separately for each module instance, though.
- The variables of an automatic subroutine are allocated for each call, and initialized to their default initial values (output arguments included) each time the scope is entered. input and inout arguments are initialized with the values of the call's expressions.
- A fork-join block lives until every process it started has finished.

Placement in SIR (rule of this document):

| Lifetime | Place |
| --- | --- |
| static (module variables, variables and arguments of static subroutines, variables declared static) | Slots. Variables of a static subroutine get one per instance. Variables of subroutines of packages and compilation units get one for the whole design |
| Variables and nets of packages and compilation units (approved 2026-10-16) | Slots belonging to the row of that package or compilation unit. One for the whole design (checked: 26.2, 3.12.1). Their names in the name table are `<package name>::<name>` and `$unit::<name>` |
| automatic (variables and arguments of automatic subroutines, automatic variables of blocks within processes) | The frame of the call or process (7.4) |

NBAs to automatic variables and to elements of arrays whose size changes are forbidden by the standard (checked: 10.4.2). For variables of automatic tasks, procedural continuous assignments, references in event controls within NBA assignments, and tracing by `$monitor` and `$dumpvars` are also forbidden (checked: 13.3.2). They are reported as errors when SIR is made (how much slang detects is checked in P1).

### 3.4 Write ranges and sensitivity ranges

- Different processes may write different bit ranges of one slot. What counts as one target of a write is decided by the longest static prefix (checked: 11.5.3; the longest static prefix is the longest part of a select whose value is decided after elaboration).
- For each process and continuous assignment, SIR holds the set of ranges it writes (its write ranges). A range is a triple of slot, element range and bit range (amendment of M3b). With constant indices and selects it is the exact range; otherwise the whole of that dimension. Checks of multiple drivers (the restrictions of `always_comb` and `always_ff`, `uwire`, several continuous assignments to a variable) are done on these bit ranges.
- **Writes through calls (added 2026-10-20, approved):** a process's write ranges hold what its own instructions write and what the functions it calls write, and the functions they call; not what the tasks it calls write. The restrictions of `always_comb`, `always_latch` and `always_ff` cover what the block and its functions write, not its tasks (checked: 9.2.2.2, 9.2.2.4; SCHEDULER_SPEC.md 6.4), and the sensitivity of `always_comb` leaves out the same (SCHEDULER_SPEC.md 6.3). A write that another process makes through a task is slang's error since the pin `ee345d42`, before SIR is made (SCHEDULER_SPEC.md 6.4, amended 2026-12-15, approved); the write ranges stay as above.
- **Actions of deferred assertions (added 2026-10-20, approved):** what the function S of a deferred assertion's action (5.7) writes, with what it calls, is not in the write ranges of the process that runs the assertion, as what a task writes is not. S runs after the process, in the Reactive or Postponed region (checked: 16.4.1). So the restrictions of `always_comb`, `always_latch` and `always_ff` do not cover it, and the sensitivity of `always_comb` does not leave out what it writes as written by the block (SCHEDULER_SPEC.md 6.3, 6.4). A write that another process makes through the action of a deferred assertion it runs is not checked either, as one through a task is not (SCHEDULER_SPEC.md 6.4, changed 2026-10-25).
- **What a `cont` process drives (added 2026-10-20, approved):** a process of kind `cont` also holds the ranges it drives: what its own instructions write (the left side of its continuous assignment, the output of a gate or UDP, the inside of a port connection, the net of a resolution process). Its write ranges also hold what the functions it calls write, as any process's do, but those writes are procedural statements (checked: 6.5), not continuous assignments, and are not in what it drives. Several continuous assignments to a variable (10, rule 6) and a continuous assignment in effect on a variable (5.6) are decided on what `cont` processes drive.
- **Writes through virtual interfaces (added 2026-12-20, approved; #326):** a write through a virtual interface, in the process or in a function it calls, and what a function called through one writes, are in the write ranges for every instance that the handle can name, as the variable of any of them may change. The process also holds which of its write ranges it has only in this way (`through`). Each execution writes the variable of one instance, and which one is known only when it runs. So the checks of multiple drivers (10, rule 6) leave these ranges out, and the sensitivity of `always_comb` does not take them as written by the block for what is read by the name of an instance (SCHEDULER_SPEC.md 6.3, 6.4).
- **Writes of virtual methods (added 2026-12-20, approved; #327):** which override a call of a virtual method runs depends on the object that the handle holds (8.20). What each override that the call may reach writes, with the functions it calls, is in the write ranges, and those that the process has only in this way, or only through a virtual interface, are in `through`.
- Sensitivity is held as the same triple (slot, element range, bit range) too. A process is woken only when a bit range it subscribes to changes (SCHEDULER_SPEC.md 9.5).

### 3.5 Collapsing ports

The standard takes a connection between a parent's and a child's ports as an implicit continuous assignment (input and output) or as a bidirectional connection that does not weaken strength (inout) (checked: 4.9.6). For ports connecting nets to nets, the two sides may be merged into one net (checked: 23.3.3.7).

- **Connections collapsed (approved 2026-10-16):** a connection where both sides are whole nets with the same width, signedness and 4-stateness shares the same slot between parent and child, whatever the direction (input, output, inout). The drivers of both sides are resolved in that slot (VALUE_SEMANTICS.md 5.3, 5.5). input and output with drivers on both sides may be changed to inout by the standard (23.3.3.1; slang warns), and by this rule they are treated the same as inout.
- **Kind of a collapsed net:** the outer (parent's) or inner (child's) kind of net, by the rules of Table 23-1 (checked: 23.3.3.7). The nets on both sides of a port that a `force` keeps apart take that kind too (SCHEDULER_SPEC.md 14.4). For combinations where the table asks for a warning, slang warns (`-Wnet-inconsistent`; the 56 cases of 8 kinds of net were checked on input and output ports; slang v12). Connecting a `uwire` to an inout port is an error in slang. The standard only asks for a warning when a port connected to a uwire is not collapsed (23.3.3.6), and does not call it an error. slang's diagnostics are not loosened (CLAUDE.md), so it is an error in kirimasim too (correction approved 2026-10-16). A directed port that connects a net to a net, a whole one or a select of one, with a uwire on either side, and that is not collapsed by the rules here (a different width, signedness or 4-stateness, a select, or a net with a delay of its own) gets the lint warning `kirima-uwire-not-merged` at the expression of the connection (23.3.3.6; added 2026-12-15, #167). A port whose other side is a variable or an expression connects no two nets and gets none.
- **Delay of a collapsed net (amended 2026-12-15, #207):** an inout connection between whole nets that are not arrays, of the same width, signedness and 4-stateness, collapses them even when either has a delay of its own. The collapsed net takes the delay of the dominating net, the one whose kind Table 23-1 gives (the external net when the table gives the external kind), and the delay of the other net is not used (23.3.3.7); with no delay on the dominating net, the collapsed net has none. Ports through several levels collapse one at a time, from the outermost (`Lowerer::mergePorts`). An input or output connection to or from a net with a delay of its own stays a continuous assignment (UNSPECIFIED_BEHAVIOR.md O13), and an inout connection to a select of a net, or between arrays, stays a join (O16). In a design that calls `$sdf_annotate`, an inout port is a load point (5) only when neither net has a delay of its own. A net has the delay of the net that it is collapsed into, whatever its own declaration says, and the rules of this item, of O13 and of O16 ask for that delay: a port or an `alias` next to a net without a delay of its own meets a net with one when an inout port above, beside or below has collapsed it with such a net (`Lowerer::delayOf`; clarified 2026-12-24, #367).
- Collapsing input and output is optional in the standard (23.3.3.7). With implementations that do not collapse (Icarus 13.0 does not collapse input ports), values of nets of different kinds can differ. In that case the test suite allows both results (`:nondeterministic: yes`).
- **When not to collapse (used in P5):** when `--public` names the net, as C code may then force it (`vpi_put_value`, `uvm_hdl_*`; #451), and when collapsing would change how force and release are seen (SCHEDULER_SPEC.md 14.4, which names the ports that a `force` statement keeps apart; those between nets are then connections not collapsed, below).
- **Connections not collapsed:** input and output connections not covered above (those connected to variables or expressions, to parts of nets or concatenations, or to nets of different width or signedness) are placed in SIR as processes of continuous assignment. Their strength is (strong1, strong0) (VALUE_SEMANTICS.md 5.3). However, when such a net is resolved with other drivers and the other side of the port is a net, the strength cannot be carried, so for now it is reported as unsupported. An input or output port between bits of nets that a `force` keeps apart (SCHEDULER_SPEC.md 14.4; approved 2026-12-28, #450) carries the strength of each bit one way where a strength shows, that is where one of the nets has other drivers, a switch or a value of its own, or is read with `%v`: its process publishes the strengths, as the process between the two nets of a net with a delay does, and joins nothing. The own supply of a net behind such a port is an origin of pull strength, as the value of the net before it, which has the supply too, or a value forced there comes first. P6 M5 (approved 2026-12-06, [proposal](../notes/p6-charge-storage-proposal.md) section 5, UNSPECIFIED_BEHAVIOR.md N7): such an inout connection joins each bit of the port to its bit of the connection by an identity strength edge, pairing bits from the right end whatever the signedness, and leaves unpaired bits unjoined; a forced bit and a port expression are joined the same way. The members of an `alias` that do not share a slot are joined the same way (section 6 of the proposal). A `trireg` slot (3.1) carries its size and its decay time as optional fields of SIR v1, which the verifier checks; they are in SIR v1 since step 1 of M5 ([record](../notes/p6-charge-storage-execution.md)). The members of an `alias` are joined so since step 3, except where a net is forced, which stays unsupported. inout connections are joined so since step 4; an array of nets that such a connection does not collapse stays unsupported. A net with a delay is joined, by an inout connection that does not collapse it ("Delay of a collapsed net" above), an `alias` or a switch, through the private net that its drivers drive (P6 M1), since step 5 (O16).
- **Ports made of several signals (approved 2026-12-24, [proposal](../notes/multi-signal-ports-proposal.md)):** a port that concatenates signals of the module (23.2.2.1) connects as one port of their total width. The value of an input connection is converted to that width, and that of an output is unsigned (11.8.1). Each signal then has a connection of its own to its bits, by the rules of this section (`Lowerer::lowerPorts`). A call with side effects in a connection that is divided is reported as unsupported.
- **Ports with an expression in the header (approved 2026-12-25 under the maintainer's standing approval):** a port `.p(expression)` (23.2.2.1, 23.2.2.2) connects the bits that its expression names and no others, in a header with directions as in one without. One that names a whole net or variable connects as a port of that name does. A port of a part of a net is never collapsed with the net outside; between nets of the same width, signedness and 4-stateness its bits are joined where a strength shows, as those of a port connected to a part are (`Lowerer::connectPartialNetPorts`). An open input port is pulled in those bits alone (22.9).
- **`ref` ports (approved 2026-12-27 under the maintainer's standing approval):** a `ref` port passes no value: its name is a second name of the variable that the instance connects (checked: 23.3.3.2). A port connected to a whole variable has the slot of that variable, or its slots, with an entry of its own in the name table (3.1), as a collapsed net has (`Lowerer::joinReference`). So has a port connected to a member that has a slot of its own (4.2). A port connected to an element of an array, or to a member of one, has no slot and no entry: where the source names it, the element is meant (`refPart`), whatever the number of instances between them. The index of such an element is constant. What a port stands for never changes while the design runs, so both cost nothing more than the variable itself. Reported as unsupported: an array whose bounds differ from those of its variable, an element whose index is not constant, and a `ref` port of a part of a variable of its module, `.p(x[3:0])`.
- Collapsing removes the process of the port's continuous assignment, and the child's net changes in the same evaluation as the parent's net. Only the order within the Active region of the same time changes, and the standard does not set that order (4.7).

Nets that need resolution (VALUE_SEMANTICS.md 5.5) are laid out as follows (approved 2026-10-16).

- For each driver of the net (continuous assignments, net declaration assignments, ports, gates, `pullup` and `pulldown`), one 4-state slot of the same width as the net (a driver slot) is placed. The driver's process writes the driver slot instead of the net.
- A driver slot holds the driver's strength (s1, s0) as a static attribute.
- A driver for which one side of the strength becomes highz depending on the value (L and H of three-state gates; VALUE_SEMANTICS.md 5.8) has, besides its driver slot, one 2-state slot of width 2w (a side slot; approved 2026-10-17). Each of the low w bits means "drive the 1 side", and each of the high w bits "drive the 0 side". The gate's process writes both value and side in one run.
  - Splitting into two slots, "a driver that drives only 1" and "a driver that drives only 0", is not taken: for an x with s1 and s0 different (for example an x of (strong1, weak0)), the result of resolution would differ from that of one driver.
- Instances of built-in gates and UDPs are processes of kind cont, like continuous assignments (7.1; approved 2026-10-17). When the output net does not need resolution (VALUE_SEMANTICS.md 5.5), they write the net directly, writing L and H as x.
- Only the resolution process (kind cont) writes the net's slot. The resolution process has the driver slots as its sensitivity, computes the value with the `resolve` instruction and writes the net.
- `resolve type, kind of net, (driver value, s1, s0)...`: returns a 4-state value by the rules of VALUE_SEMANTICS.md 5.4. For a driver with a side slot the tuple is (driver value, s1, s0, side), and the strength of each bit is that with the side whose side bit is 0 made highz (approved 2026-10-17). Implicit drivers (the pull and supply of `tri0` and the like) follow from the kind of net and are not written as operands. The meaning is set by the reference implementation in `valsem`.
- **Initial value of nets (approved 2026-10-17):** net slots and driver slots start the bits within the write ranges (3.4) of cont processes as x, and the other bits as the default value of the kind of net (VALUE_SEMANTICS.md 1.4, 5.4; z for driver slots) ("initial value of drivers" in VALUE_SEMANTICS.md 5.3).
  - Tiers find this initial value from SIR's write ranges. No separate item is added to SIR. How it is found is set by one function of `sir`, which the tiers use.
  - The resolution process writes the whole net, so a net that needs resolution starts all x. When the resolution process runs at time 0, the net takes the value resolved from its drivers.

When collapsed, the name table keeps both the parent's and the child's names as aliases of the same slot.

- **`alias` statements (approved 2026-10-17):** if both sides are whole nets of the same type, they are merged into one slot as when collapsing ports, and the name table keeps both names. Since P6 M5 step 3 (approved 2026-12-06, [proposal](../notes/p6-charge-storage-proposal.md) section 6), other members, parts, concatenations, arrays of nets of one shape, nets of different signedness or charge size and nets that other aliases joined apart, are joined bit by bit by identity strength edges, from the least significant bit, and arrays element by element from their left bounds. A forced net among such members, parts of `uwire` nets and arrays of different shapes stay unsupported: an identity edge does not make a force override the drivers of every name of the bit, `uwire` keeps its one-driver rule per net, and how elements of different shapes overlay is not set. In the standard, alias connects named nets (or their bits) bidirectionally, both sides must have the same kind of net, and variables and hierarchical names cannot be used (checked: 10.11). Illegal combinations are reported by slang.
- **Parts of nets of any type (approved 2026-12-25, [proposal](../notes/nettypes-proposal.md)):** the bits of nets that a connection, an `alias` or a clocking block names are found in one place for every type (`Lowerer::staticNetBits`): a vector from its least significant bit, an array element by element from its left bound, a structure member by member in the order of the declaration. So a connection between nets that names an element, a slice, a member of a packed or an unpacked structure or a pattern of these is joined bit by bit like one to a part of a vector.
- **Nets of unpacked structures and unions (approved 2026-12-25, [proposal](../notes/nettypes-proposal.md)):** each member of a net whose data type is an unpacked structure has a slot of its own, as in a variable (4.2), of the kind of net declared (6.7.1); an untagged union has one slot (4.5). Each such slot is resolved, forced and merged as a net of its own. A connection between whole nets of one structure type is collapsed member by member.
- **Three-state gates on arrays of nets (approved 2026-12-25, [proposal](../notes/nettypes-proposal.md)):** a driver of one element of an array of nets has a side slot as a driver of a single net has, and the resolution of the array takes it for that element. The element must be known at elaboration.

### 3.6 Nets of user-defined nettypes

Approved 2026-12-25 ([proposal](../notes/nettypes-proposal.md)).

- A net of a nettype (checked: 6.6.7) has the slots that a variable of its data type has (4.2), of the kind `nettype`. They start with the default of the data type and the initial values that its members declare, set in static-init (checked: 6.7.3).
- The net is atomic (checked: 6.6.7, 10.3.1): every write takes all its slots. An unpacked dimension of the declaration makes an array of such nets, each written alone.
- **When the net has a resolution process:** when its nettype has a resolution function, when a port, an `alias` or a switch joins it to another net, or when it has no driver. Otherwise its one driver writes the net itself. (Two drivers without a function are an error of slang's, 6.6.7.)
- **Drivers:** each `cont` process that drives the net writes slots of its own in place of the net, of the same types and kind (`<net>.$driver<n>`).
- **The process** (`<net>.$resolve`, kind `cont`) has the slots of the drivers as its sensitivity. It puts the value of each driver into a dynamic array in the order of the processes (UNSPECIFIED_BEHAVIOR.md N11), calls the function (`call`) and writes the net. It runs at time 0 as every `cont` process does, so the function is called at least once, also without drivers. What the function itself reads is not in the sensitivity.
- **Joined nets:** nets of matching nettypes on both sides of a port, and the members of an `alias`, are one net: one process gives the same value to the slots of all of them (checked: 23.3.3, 10.11). With a nettype on one side alone, the port is a continuous assignment (3.5).
- **Switches** (`tran`, `tranif0`, `tranif1`; checked: 28.8): nets that a switch without a control joins are one net. With a control, one process stands for all the nets that switches can join, reads a two-state slot per switch that is 1 while it is on (0 for a control of x or z), and calls the function for each net with the drivers of the nets that are one with it now.
- **Delay:** the delay of the outermost of the joined nets, when its declaration has one, is that of the writes of the process, by `drive.whole.delay` (5.4).
- **Force and release** name the whole net (checked: 10.6.2) and take all its slots (5.6). `force` on one of several nets that are joined other than as wholes, or on an array of nets, is reported as unsupported.

### 3.7 `interconnect` nets

Approved 2026-12-25 ([proposal](../notes/interconnect-proposal.md)).

- An `interconnect` net (checked: 6.6.8) has no storage. After the instances are declared and before any process is made, `front` goes once through the port connections, the `alias` statements and the terminals that name such nets, and finds the nets with a type that each bit of them connects. The name stands for the slots of those.
- An element without a packed dimension is as wide as what it is connected to.
- **What is connected is one net** (checked: 23.3.3.7.1): nets of built-in kinds are joined bit by bit, with the kind of Table 23-1, and nets of matching nettypes as wholes (3.6), both as the members of an `alias` are. When no net has a type, that is an error, given once for all that is connected. Nets of different types or widths are reported as unsupported.
- **Terminals of primitives** take a scalar `wire` (checked: 23.3.3.7.2), a bit for each instance of an array (checked: 28.3.6). Nets that connect terminals alone have a `wire` slot of their own.
- **An expression** at an input port that is such a net is a continuous assignment to the nets that the port reaches (checked: 23.3.3.2).
- **Delay:** every net with a type that the net connects has the delay of the declaration (UNSPECIFIED_BEHAVIOR.md O13).
- A net that stands for one whole net is a second name of its slot in the table of names, so waveforms show it there.
- **For VPI**, the foreign object row of such a net has no slot. It has `places`: for each run of bits that lie together, the element, the least significant bit, and the slot range. Its type is `interconnect`, or `interconnect vector` when it is declared with packed dimensions. `dims` are the unpacked dimensions of the declaration, and `packedRanges` the packed ones, or, for a net without dimensions, those of the type that it is connected to. The text form writes `foreign.places "<name>"`, the unpacked dimensions, and `<element>.<bit>=<slot range>` for each place. The verifier checks that the places ascend without overlapping, lie in the declaration and in slots of nets, and belong to such rows alone.

## 4. Types

### 4.1 Value types

| Notation (text form) | Meaning |
| --- | --- |
| `i2<w>`, `s2<w>` | 2-state, w bits (`s` is signed) |
| `i4<w>`, `s4<w>` | 4-state, w bits (`s` is signed) |
| `real`, `shortreal` | Reals |
| `string` | String (a handle) |
| `handle<class number>` | Class handle |
| `chandle`, `event` | chandle, named event |
| `dynarray<!T>`, `queue<!T>` | Typed container handles; !T is the descriptor row (5.8) |
| `ref`, `ref<!T>` | Variable references; !T qualifies a container target (5.8) |
| `assoc<key type, element type>` | Planned associative-array handles, under P1_SCOPE |

- A signed `i4<w>` in the design specification's notation is written `s4<w>` (draft).
- Enumerated types are handled as values of the base integral type, with the table of names and values in the type table (methods such as `name()` look up the table).
- The type of an instruction is only a value type; enumerated types, packed structures and unpacked arrays are held separately as type-table numbers (4.3). For example, the result type of a `load` that reads a value of an enumerated type is the base type `i4<w>`, and the instruction that calls `name()` has the type-table number as an operand (amendment of M3b).

### 4.2 Aggregate types

Amendment of M3b:

- **Packed aggregate types:** placed in one slot as a bit vector, with the bit positions of fields and elements in the type table (3.2.2).
- **Fixed-size unpacked arrays:** the whole array is one slot, with the range of each dimension in the slot table. Elements are placed contiguously in the slot, the rightmost dimension changing fastest. The size of one element is the size of one value in the area of the element type (3.2). The element type is a packed type, a real or a handle. Elements are read and written with `load.elem` and the like (5.3).
  - Before the amendment, the draft placed consecutive slots per element. That was dropped so that reads and writes with indices decided at run time can be expressed by one slot and a position computation, and so that the slot table of large memories is smaller.
- **Unpacked structures:** a slot per member, gathered by the type table. Assignment and comparison of whole structures are unfolded by `front` into instructions per member.
- Details of unpacked structures (approved 2026-10-17):
  - The name of a member's slot is `<variable name>.<member name>`. Nested structures join names with `.`, with a slot for each innermost member.
  - An automatic variable gets a frame variable per member (as the rule of 3.3 says, only the place differs). A member that is an unpacked array, and every member of an automatic array of structures, gets a frame variable with those dimensions, as other automatic arrays do; events in such arrays are reported as unsupported for now (amended 2026-10-30, approved).
  - A member's default (7.2.2) is put in only when the variable's declaration has no initial value (checked: 7.2.2). static variables get it in static-init, automatic variables when the declaration runs, and a class property that is a structure when the object is constructed, before the constructor's body runs (8.7; amended 2026-12-12, approved, [proposal](../notes/struct-container-defaults-proposal.md)). Members with no default start from the default initial value of their type (Table 6-7).
  - What treats a whole structure as a value (subroutine arguments and return values, ports, nets of unpacked structures, `%p`) is decided in the stage that implements each. Until then they are reported as unsupported.
- **Fixed-size arrays whose elements are unpacked structures (approved 2026-10-17):** one slot with the array's dimensions for each innermost member (held as an array per member), or one frame variable with them when the array is automatic (3.3). `a[i].x` is element `i` of member `x`'s slot, and the index computation is the same as for arrays whose elements are not structures. If a member is an unpacked array, the slot is multidimensional, with the member's dimensions after the array's (`a[i].b[j]` is element `(i, j)`). Assignments of whole elements and whole arrays are unfolded into assignments per member and per element (VALUE_SEMANTICS.md 3.13). An assignment of a whole element with an index decided at run time (`a[i] = s`) evaluates the index expression once and does `store.elem` per member with that value. The slot's name is `<array name>.<member name>`.
- **Dynamic containers whose elements are unpacked structures (approved 2026-12-02, [proposal](../notes/p5-struct-containers-proposal.md)):** one container per innermost member, of the same kind, bound and keys, nested as the declared containers are; the member containers of one variable always hold the same indices or keys. `c[i].m` is element `i` of member `m`'s container. Reads create no associative entry; writes through a select create it in every member container (7.8.7). Methods that change the container apply to every member's container; the others answer from the first member's. **Member defaults (approved 2026-12-12, [proposal](../notes/struct-container-defaults-proposal.md)):** the container of a member that has a default (7.2.2), or that lies inside a member that has one, carries that default as the element default of its innermost row (4.3), at every nesting. An element that the container makes without a given value takes it: those of `new[n]` and the padding of `new[n](a)` (7.5.1), and an associative entry made by a write through a select or by a read-modify-write (7.8.7). A read of an element that does not exist takes it too: an invalid index (7.4.5), a missing associative entry (7.8.6) and a pop of an empty queue (7.10.2). Values written into the container keep theirs. A string member with a nonempty default uses a string constant. The runtime keeps its handle live while the layout exists, even when the container has no elements.
- **Such containers inside fixed-size arrays and structures (added 2026-12-28, approved under the maintainer's standing approval, #299):** a structure may have such a container as a member, a fixed-size array may have such containers as elements, and both may be inside further structures, arrays and containers. There is still one slot, frame variable or class field per innermost member. It has the dimensions of the fixed-size arrays around the outermost container, and its type nests every container from that one inwards. With `typedef struct {int k; struct {int a; string s;} c[$];} part_t;`, `part_t p[2];` gives `p.k`, `p.c.a` and `p.c.s` with one dimension, the last two of queues, and `part_t q[$];` gives `q.k`, a queue, and `q.c.a` and `q.c.s`, queues of queues. The containers of one level hold the same indices or keys in every innermost member of that level's structure: what creates an element of `q` creates it, with an empty queue, in `q.c.a` and `q.c.s` too. A fixed-size array between two containers, as in `struct {part_t r[2];} x[$];`, and a declared default of a container member inside a container's element are not supported.
- **Unpacked unions:** a tagged one is stored as a structure of its tag and its members (4.4). One that is not tagged is a single vector (4.5; approved 2026-12-25).
- **Classes:** the layout of fields and the table of virtual methods (indexed by number) are held in the type table. A parameterized class becomes a separate class for each specialization slang made, with static properties of its own, initialized as UNSPECIFIED_BEHAVIOR J5 says (approved 2026-12-02, [proposal](../notes/p5-generic-class-statics-proposal.md)).

### 4.2.1 Dynamic containers (approved 2026-10-23)

The [approved amendment](../notes/dynamic-containers-proposal.md) governs
construction, deep copying, methods, invalid indices, bounds, argument
evaluation and stable element references. `dynarray<T>` and `queue<T>` are
typed handles into the Context heap (RUNTIME_ABI 6). Their type descriptions
retain the element layout and queue bound. Typed construction, copying,
length, element read/write/reference, mutation and traversal operations must
be checked by the verifier and represented in the text form. The front end
selects the type and target; execution tiers pass operands and roots to the
shared kernel. An implementation may report an unfinished form as unsupported;
that is a remaining P1 gap, rather than a change to this contract. Negative or
unknown construction sizes give design runtime error (code 2); allocation or
size/byte overflow gives resource_limit (code 6), without partial replacement.

### 4.3 Type table

Amendment of M3b. Each row of the type table is referred to by its number (TypeId).

| Kind | What it holds |
| --- | --- |
| Enumerated type | Name, base value type, sequence of members (name and value, in declaration order) |
| Packed structures and unions | Name, value type of the whole, sequence of fields (name, position of the least significant bit, width, type number of the field). For unions every field starts at position 0 |
| Unpacked structure | Name, sequence of members (name, type number) |
| Unpacked array | Type number of the element, range of each dimension |
| Dynamic array or queue | Element value type; queue capacity (0 means unbounded); nested descriptors precede parents (5.8) |
| UDP (approved 2026-10-17) | Name, number of inputs, whether sequential, sequence of table rows (each row: the symbol for each input, the symbol of the present state if sequential, the symbol of the output), initial value (sequential UDPs) |
| Class | P5 |

- The slot table and the tables of frame variables hold the type number of the declaration (not for those where the value type suffices).
- The values of members of an enumerated type are held as constants matching the width and signedness of the base type.
- **Element defaults (approved 2026-12-12):** a dynamic-array, queue or associative-array row whose element is not a container may hold an element default, a constant of its element value type (integral, real, shortreal or string), that a new or missing element takes instead of its type's default (4.2). It is held only where it changes an element: when it differs from the type's default, or when the element is four-state, since `--init-values` does not replace a declared default. Two rows are the same only with equal defaults, and equivalent element types (5.8) have equal defaults at every level. Format 1 has it as the optional field `elementDefault` (section 1); the text form writes ` default=<constant>`.
- **Default for a missing key (7.8.6, 7.9.9, 7.9.11; amended 2026-12-24, approved, [proposal](../notes/uvm-library-forms-proposal.md)).** The default belongs to the array, not to its row. An assignment pattern with `default` sets it, and a pattern without one takes it away, so that the array has the default of its element type again (Table 7-1). Another array gives only its entries: the target keeps its own default, and a new variable, such as an `input` argument, has none. Arrays that are elements are copied with their defaults when the array around them is copied. A nonblocking assignment uses the default that its target has when the statement runs. `delete` keeps the default, and a reference names the array itself with its default. The default is no entry: reading a valid missing key returns it without a warning or an insertion, and a write to a member or a `ref` to a member first creates the entire element with it (7.8.7). A container of unpacked structures has one default in each member container. Format 1 keeps the optional flag `userDefault` on associative rows (text ` user-default`, false when absent) for saved documents: an array of such a row that has no default of its own reads the row's element default without a warning. `front` no longer writes the flag.

### 4.4 Tagged unions and pattern matching (approved 2026-12-24)

Ground: the [proposal](../notes/tagged-unions-proposal.md). One function in `front` unfolds each rule into the ordinary instructions of section 5.

- **Packed (7.3.2):** one vector, as other packed types. The tag is in its upper bits, ceil(log2(members)) of them, and is the member's place in the declaration, from 0. The member is in the low bits. The bits between are x, or 0 in a two-state union, as in slang's constants.
- **Unpacked:** the leaves of a structure whose first member is the tag, named `<variable name>.$tag`, and whose other members are the members that are not `void`. The tag is an unsigned four-state value of max(1, ceil(log2(members))) bits, and is x at first, so an uninitialized union is undefined (checked: 11.9). Every rule of 4.2 for structures holds: slots, frame variables, properties, arrays and containers of them.
- **`tagged M v`** gives the tag of M and the value v, converted to M's type. The leaves of the other members get 0, an empty string or container, or null, so that 3.14 of VALUE_SEMANTICS.md compares two unions leaf by leaf.
- **Access to a member (checked: 11.9):** the tag is compared with that of the member, by `===`, before each read and each write. When it differs, the run ends with the design error `the tag of the union does not name its member '<member>'`. A read of the member reads the tag as well, for the implicit sensitivity; a write does not.
- **Patterns (checked: 12.6):** a match gives one two-state bit. The value is evaluated once, before the patterns. A tag and a constant are compared as the items of the same kind of `case` (VALUE_SEMANTICS.md 4.2); in `if` and `?:`, as those of `case`. A constant that is not integral, or stands for a part that is not, is an error in the design. The names of a pattern get their values after the whole pattern has matched, and each execution of the statement has its own.
- **`&&&` (checked: 12.6.1 to 12.6.3):** the clauses are evaluated from the left, until one is not true. That one gives the predicate its value: 0, or x when an expression gave x. A case item matches only when its filter is true. When the predicate of `?:` is x, both sides are evaluated and merged (VALUE_SEMANTICS.md 3.9); a name whose pattern was not reached then holds the default of its type (rule of this document).

### 4.5 Unpacked unions that are not tagged (approved 2026-12-25)

Ground: the [proposal](../notes/untagged-unions-proposal.md). The standard gives such a union one storage and leaves the place of the bits open, except for structures that begin alike (checked: 7.3). The rules here are those of this document. One file of `front`, `lower_union.cpp`, unfolds them.

- **Storage:** one unsigned vector, as wide as the widest member, of four states if a member has four states and else of two. A slot, frame variable, property, array or container holds it as any other vector, and an argument, a result, a message or a delayed assignment carries it so. No other part of this document knows of the union.
- **Places:** every member begins at bit 0. In a member that is a structure, the members follow one another from the lowest bit in the order of the declaration, without gaps. In one that is an array, the elements do so from the left bound, the rightmost dimension changing fastest. A packed type keeps its own order of bits, and a union inside begins at one place with all its members. Two structures with the same first members so have them at the same bits.
- **Reals:** a `real` member has the 64 bits and a `shortreal` one the 32 bits of its IEEE 754 value. X and Z bits read as 0 there.
- **Access:** a member, and any part of one, is a select of the storage at a constant or run-time position. A read converts the bits to the type of the part, so that a two-state one reads x and z as 0 (6.11.2). A write changes the bits of the part and no others. An index outside an array reads and writes as in VALUE_SEMANTICS.md 3.11.
- **A structure or an array in a union, read as a whole,** is a copy of its parts. An assignment to one writes its parts, after all values are computed (VALUE_SEMANTICS.md 3.13).
- **First value:** the default of the first member, with the initial values that it declares (7.3, 7.2.2). The bits above it have the default of the vector. An index that names no element of an array of unions gives this value too.
- **Constants:** a parameter has the bits that its value gives the member written last. A constant expression that reads another member is evaluated at run time.
- **Reported as unsupported:** comparisons of such unions, unions as keys of associative arrays, a `ref` argument that names a part of one, and a write to a part-select at a run-time position in an element chosen at run time (5.3).

## 5. Expressions and instructions

### 5.1 Form

- Inside a basic block is a sequence of typed SSA (static single assignment) instructions. Values go into temporary names (`%t0` and so on).
- A basic block ends with a branch, a wait or a return. Wait instructions are placed only at the end of a block (7.2).
- Each instruction has the type of its result and of its operands. Types are not examined at run time.
- **Merging values (amendment of M3b):** basic blocks can have typed arguments (block arguments). Values where control flow merges are passed as arguments to the destination block by branch instructions (`br`, `br.if`). No φ functions are placed.
- **Temporaries do not cross waits (amendment of M3b):** temporaries and block arguments cannot be used across wait instructions (7.2) or `call.task` (8). The continuation block of a wait instruction has no arguments. Values that live across a wait are written to a frame variable (`%f0` and so on; 7.4) with `fstore`, and read after the wait with `fload`. `front` makes this form.
  - This way, the layout of frames is decided by SIR alone and is the same whatever the tier (RUNTIME_ABI.md 4.3). Where temporaries that do not cross waits are placed is left to each tier's implementation.

### 5.2 Kinds of instruction

| Group | Instructions (examples) | Grounds of meaning |
| --- | --- | --- |
| Reads and writes | `load`, `store` (blocking assignment), `nba`, `nba.delay`, `load.elem`, `store.elem`, `nba.elem`, `store.bits`, `nba.bits` (5.3), `fload`, `fstore` (7.4) | SCHEDULER_SPEC.md 5, 13 |
| Arithmetic | `add`, `sub`, `mul`, `div`, `mod`, `pow`, `neg` | VALUE_SEMANTICS.md 3.2 |
| Relational | `lt`, `le`, `gt`, `ge` (signed and unsigned) | 3.3 |
| Equality | `eq`, `ne`, `ceq` (`===`), `cne`, `weq` (`==?`), `wne` | 3.4 |
| Logical | `lnot`, `land`, `lor`, `limp`, `leqv`, `truth` (conversion to a truth value) | 3.5 |
| Bitwise | `and`, `or`, `xor`, `xnor`, `not` | 3.6 |
| Reduction | `rand`, `ror`, `rxor` (and negations) | 3.7 |
| Shifts | `shl`, `shr`, `ashr` | 3.8 |
| Conditional | `select` (the conditional operator; combines both sides when the condition is unknown) | 3.9 |
| Membership and matching | `inside`, `match.mask` (masked comparison of `casez`, `casex`, `==?`) | 3.10, 4.2 |
| Selects | `bitsel`, `partsel`, `idxpartsel` (including out-of-range and x/z indices) | 3.11 |
| Concatenation | `concat` (one or more operands), `repl` (the multiplier is a constant written in the instruction; an operand for string replication) | 7.1 to 7.3 |
| Conversion | `zext`, `sext`, `trunc`, `to2` (x and z to 0), `to4`, `itor`, `rtoi`, `rconv` (between `real` and `shortreal`), `itos`, `stoi` (between integers and strings) | 1.2, 1.5, 2, 7.4 |
| Reals | The arithmetic and relational instructions used with real types (bitwise and reduction cannot be used) | 7.5 |
| Strings | The equality and relational instructions used with string types. `str.get` (`s[i]`) | 7.6 |
| Events | `trigger` (`->`), `trigger.nb` (`->>`; may have a delay operand). `->>` with an event control is an `nba.event` whose layout has a `trigger` target, the captured event, in place of a write (added 2026-12-25, approved). `eq` and `ne` take operands of type `event` and compare references (P16 M2, approved 2026-12-19) | SCHEDULER_SPEC.md 9.4 |
| Process control | `fork`, `wait.fork` (a wait; 7.2), `disable`, `disable.fork` | SCHEDULER_SPEC.md 10 |
| Calls | `call` (functions, and tasks with no wait), `call.task` (tasks that may wait; a terminator), `syscall` (system functions and tasks), `builtin` (built-in methods) | 8 |
| Delayed writes (approved 2026-10-17) | `drive.delay`, `drive.whole.delay` (5.4) | SCHEDULER_SPEC.md 12 |
| UDPs (approved 2026-10-17) | `udp`, `udp.seq` (5.5) | VALUE_SEMANTICS.md 5.9 |
| Procedural continuous assignments (approved 2026-10-17) | `override.start`, `override.stop`, `store.override` (5.6) | SCHEDULER_SPEC.md 14 |
| References (approved 2026-10-17) | `ref.make`, `load.ref`, `store.ref`, `nba.ref`, `load.ref.elem`, `store.ref.elem`, `store.ref.bits` (8) | 8 |
| Delayed display and monitoring (approved 2026-10-17) | `strobe @P`, `monitor @P`, and `strobe @P, d`, `monitor @P, d` with a descriptor (`postponed` of 7.1; the descriptor added 2026-10-20, approved) | SYSTEM_TASKS.md 4, 6.2 |
| Blocks that are targets of disable (approved 2026-10-17) | `scope.enter #n, exit`, `scope.leave #n`, `disable.scope #n`, `disable.task @T` (7.2) | SCHEDULER_SPEC.md 10.4, 10.7 |
| Pending calls (approved 2026-10-17) | `report.call "#0"\|"final", @S, args...` (5.7) | SCHEDULER_SPEC.md 15.2 to 15.4 |
| Pending reports (approved 2026-10-16; the scope operand added the same day) | `report.defer "<construct>", "<content>", "<scope>"`: puts a violation of unique, unique0 or priority on the pending queue of the running process. The position of the report is the instruction's source position, and the hierarchical name is `<scope>` (the hierarchical name of the scope containing the statement, including named blocks and subroutines). `<construct>` and `<content>` are the strings of SYSTEM_TASKS.md 10.4 | SCHEDULER_SPEC.md 15 |
| Checks of conditions (approved 2026-10-19) | `cond.x "<construct>", <value>`: placed by `front` right after the condition of an `if` or a `?:`, or the expression of a `case`, is evaluated; `<construct>` is `if`, `?:` or `case`, and the value is integral. It has no result and changes nothing. When `--cond-x` is not `off`, a tier reports it if the value has x or z bits, once per instruction (its source position is the place); otherwise it does nothing, and tier 2 may leave it out | VALUE_SEMANTICS.md 3.9, 4.1, 4.2; CLI.md 2.2 |

- **There are no short-circuit instructions.** The short-circuit evaluation of `&&`, `||`, `->` and `?:` is expressed with branches between basic blocks (VALUE_SEMANTICS.md 3.1). This way, the form of SIR guarantees that the side effects of the side not evaluated do not happen.
- **Instructions that can make x** (`div`, `mod`, `pow`, selects and `load.elem` that may read out of range, reads of associative arrays with keys that do not exist, taking from an empty queue) are flagged. Analysis (X-reachability analysis) and tier 2's switching between two versions use this flag.
- **Comparison masks:** x, z and ? in the constant items of `casez`, `casex`, `==?` and `inside` are held not as values but as comparison masks. `casez` and `casex` also ignore z on the expression's side (and x too for `casex`), so the 4-state version's masks are made from both the expression and the item (VALUE_SEMANTICS.md 4.2).
- **Constants that a comparison looks for (approved 2026-12-24):** `--state=2` turns the x and z of data into 0. A constant expression says what to look for, and keeps its x, z and ?, as an item of `casez`, `casex` or `inside`, on the right of `==?` and `!=?`, on either side of `===` and `!==`, as the expression or an item of `case`, and as a control bit of `$countbits`. So a known value never equals a constant with x or z, and `$isunknown` is 0. An operand that is not constant as a whole, such as `{v, 1'bx}`, is data.
- The 4-state meaning of each instruction is set by the reference implementation in `valsem`. The 2-state version gives the same result as the 4-state version when its inputs have no x or z.
- **Reals and strings (amendment of M3b):** operations on reals and strings use the same instruction names as integers, told apart by the types of the operands. An operation mixing integers and reals is placed after `front` converts to real with `itor` (VALUE_SEMANTICS.md 7.5). String concatenation is expressed by a `concat` whose result type is `string`.

### 5.3 Array elements, and writes of parts decided at run time

Amendment of M3b.

| Instruction | Meaning |
| --- | --- |
| `load.elem type, slot, index...` | Reads an element of an unpacked array. One index per dimension. With an invalid index (out of range, containing x or z), the default value of the element type (VALUE_SEMANTICS.md 3.11). Flagged as an instruction that can make x |
| `store.elem slot, index..., value` | Writes an element. Does nothing with an invalid index (likewise) |
| `nba.elem slot, index..., value` | NBA to an element. The indices are decided by their values when the instruction runs (7.3) |
| `store.bits slot, [index...,] position, value` | Writes, in the slot (or the element of an array), as many bits as the value's width starting at bit `position`. `position` is a run-time value. Out of range and x/z are handled as in VALUE_SEMANTICS.md 3.11 |
| `nba.bits slot, [index...,] position, value` | The NBA version of `store.bits` |
| `nba.elem.delay slot, index..., value, delay` | `nba.elem` with an integral delay in design-precision ticks (7.3). Capture indices and value when issued |
| `nba.bits.delay slot, [index...,] position, value, delay` | `nba.bits` with the same delay. Capture and clip the target range when issued |
| `writes.begin ["nba"[, delay]]`, `writes.end ["nba"[, delay]]` | The writes between the two are those of one assignment (below). Added 2026-12-25, approved |

- A write with constant indices and position is expressed by an ordinary `store` or `nba` with the slot's bit range (`%s3[7:4]` and the like) and constant element indices.
- A read of a part decided at run time reads the whole with `load` or `load.elem`, then selects with `idxpartsel`.
- The first operand can be, instead of a slot, a frame variable that is an array (7.4) (approved 2026-10-17).
- The delayed forms lower the existing delayed-NBA rule of SCHEDULER_SPEC 5 and 13 for runtime targets; they add no value or scheduling choice. Like the other NBA forms, they require static storage. Invalid indices write nothing and partially valid bit ranges update only their valid bits (VALUE_SEMANTICS 3.11). The shared kernel keeps the captured range/value until its NBA or Re-NBA update; returning from the issuing task or fork does not re-evaluate or discard it.

**The writes of one assignment (approved 2026-12-25 under the maintainer's standing approval).** An assignment to an unpacked structure or array, or to a concatenation, writes several slots or parts of them (10.4, 11.4.12), and so does the write of a net of a user-defined nettype (6.6.7). `writes.begin` and `writes.end` stand around these writes, in one block, with no wait between them and never one pair inside another. No `iff` condition, watch or `wait` condition is evaluated between the writes, so none sees a target of which only a part is written (9.4.2; SCHEDULER_SPEC.md 9.5). Without an operand the writes are immediate. With `"nba"` they are nonblocking updates, all with the delay that follows, and the pair is scheduled with them. `front` leaves the pair out where no condition or expression that is waited on reads two of the places written, so it changes nothing else. A body with a pair runs on tier 1.

For bit-write instructions, the first operand's bit range can bound a
statically selected packed parent. This applies to slot and frame operands,
including `store.ref.bits` on a ref frame variable. The position is relative
to that parent; clip inside it before adding the storage offset. Width 0
retains the whole-element form. Reads for a compound assignment select the
same parent before applying the runtime child position. This lowers the
existing 7.4.5/11.5.1 and VALUE_SEMANTICS 3.11 rules, with no new value choice.
The verifier checks bounds and write sets, and text prints parent ranges on
frame operands too. A bit or element chosen at run time inside a parent
chosen at run time needs no parent range: front adds the child's position
to the parent's and makes it x, which selects nothing, when the child lies
outside the parent (implementation status, 2026-10-31). The same lowering
can handle an indexed part-select when the front end proves that every
known child position selects a range wholly inside or wholly outside the
parent. For example, an eight-bit part starting at a multiple of eight in
a 32-bit packed parent has this property. An unknown position selects
nothing on a write. The parent and child indices are each evaluated once.
A runtime
part-select inside a runtime-position parent, which can lie partly outside
it, and out-of-storage constant parents are not enabled by this
implementation.

### 5.4 Writes of continuous assignments with delays

Approved 2026-10-17.

- `drive.delay target, value, rise, fall, turn-off`: a write of a continuous assignment, gate or UDP output with a delay. Used only by processes of kind cont. The kernel carries out the procedure of SCHEDULER_SPEC.md 12 (cancelling the scheduled event and scheduling a new one), keeping one scheduled event per instruction. How the delay is chosen follows the same section.
- `drive.whole.delay target, value, delay, (target, value)...`: a delayed write of a net of a user-defined nettype (3.6), with all the slots, or elements of slots, that make it (approved 2026-12-25, [proposal](../notes/nettypes-proposal.md)). One event per instruction stands for the whole net. When it runs, an event that is still due and has the same values stays; any other is cancelled, and one with the new values is scheduled after the delay unless the net has them already (SCHEDULER_SPEC.md 12). Reals are compared by their bits. The slots change together, before any process that waits for them runs.
- A write with no delay is expressed by `store` as before.

### 5.5 UDP instructions

Approved 2026-10-17.

- `%r = udp !table, input...`: a combinational UDP. Returns the output of the row matching the input values (VALUE_SEMANTICS.md 5.9).
- `%r = udp.seq !table, state, previous input..., present input...`: a sequential UDP. Returns the state after applying, one at a time, the changes from the previous inputs to the present inputs by the rules of VALUE_SEMANTICS.md 5.9.
- `!table` is the UDP row of the type table (4.3; the number `!N` of a row of the type table in the text form; changed from `@table` on 2026-10-17, since `@N` is used for numbers of processes and subroutines). An instance of a sequential UDP keeps its state and previous inputs in slots per instance (`<instance>.$state`, `<instance>.$prev`). The initial value of the state slot is put in by static-init (the initial value of VALUE_SEMANTICS.md 5.9). An instance with an initial value and a delay has a third slot, `<instance>.$started` (two-state, 0 at the start): the first time its process runs, it writes the state to the output with `store`, without the delay, and sets the slot, so that only the later changes take the delay (VALUE_SEMANTICS.md 5.9; added 2026-10-20, approved). `<instance>` of an element of an array of instances is the array's name with the element's indices, `<array>[i]` (added 2026-10-20, approved).

Implementation status (2026-10-24): the former 32-input lowering/verifier and
transport limits are removed. `udp.seq` operand counts are checked in 64-bit
arithmetic; the kernel evaluates wide input/state views without allocating a
fixed input array. The [source and independent SIR evidence](../notes/wide-udp-inputs.md)
retains the existing UDP meaning. With the November 19 slang pin, the dense 33-input source also passes. [Probe comparison](../measurements/2026-11-19/slang-e81bcd25-probes.json)

### 5.6 Instructions of procedural continuous assignments

Approved 2026-10-17.

- `override.start "assign"|"force", @P, target...`: applies to the targets (ranges of slots of the left side; several for a concatenation), at that level (assign or force), the value of process P (kind `override`; 7.1), and runs P once. If another process of the same level is applied to the same target, that one is stopped first (checked: 10.6.1, 10.6.2).
- `override.stop "assign"|"force", target...`: removes the application at that level and restores the value by the rules of SCHEDULER_SPEC.md 14 (a variable keeps its present value until the next procedural assignment if neither a continuous assignment, that is a `cont` process that drives it (3.4), nor an active assign applies; if one does, it is evaluated again. A net takes the value decided by its drivers).
- `store.override "assign"|"force", target, value`: used only by override processes. It wins over writes at lower levels.
- The targets may have the type `real` or `shortreal` as well as an integral one (amended 2026-12-25, approved). A real is overridden whole.
- Slots that may be overridden get the force-target flag (3.1) (SCHEDULER_SPEC.md 14.4). For flagged slots, the kernel keeps a mask of bits per level (which bits are overridden now). Ordinary writes (`store`, `nba`, cont writes, resolution processes) do not change masked bits. The force mask is stronger than the assign mask.
- A net that a `force` statement names may be one with others through ports: only through ports for which the force looks the same as when they are not collapsed (SCHEDULER_SPEC.md 14.4; approved 2026-12-28, #450).

### 5.7 Pending calls

Approved 2026-10-17.

- `report.call "#0"|"final", @S, args...`: the action of a deferred immediate assertion (SCHEDULER_SPEC.md 15.2). front wraps the one call of the action block (`$error` for the failure of an assert or assume with no else) in a function S that only takes the arguments and makes the call. By-value arguments pass their values at the time the expression is evaluated (checked: 16.4). The kernel puts it on the pending queue of the running process, and once it is settled calls S in Reactive for `#0` and in Postponed for `final`.
- ref actual arguments (static variables only; checked: 16.4) use their values at the time S is called.
- When the action block is a task that may wait, and deferred assertions written as module items (16.4.3), are reported as unsupported for now.

- **Statement-tagged calls (approved 2026-11-03):** `report.call.named "#0"|"final", #N, @S, args...` has the legacy wrapper/argument contract plus a static assertion identity in the `numScopes` namespace. `report.cancel #N` cancels only pending calls of that identity (SCHEDULER_SPEC 15.2–15.4); it does not unwind scopes. Neither instruction has a result. Verify ID kind/range, region, wrapper and argument shape/types. The front resolves the label semantically; VM forwards identity to the kernel. Legacy `report.call` is unchanged.

### 5.8 Typed container encoding (approved contract of 2026-10-23)

This encoding implements the [approved amendment](../notes/dynamic-containers-proposal.md).
A value of `dynarray<!T>` or `queue<!T>` has width zero and refers to its
container descriptor row `!T`; that row holds the element value type and,
for queues, `capacity` (maximum element count, zero meaning unbounded).
Nested descriptors precede their parents. Producers canonicalize identical
element/bound descriptors. The current encoding admits integral, real,
shortreal, string, chandle and nested-container elements. Fixed aggregate,
event and class element representations remain implementation work.

A `ref<!T>` names one variable of that container type, including a selected
element of a fixed array of containers. Referring to the whole fixed array
uses the existing unqualified ref form; it cannot be used as a single
container receiver. Other scalar/aggregate refs retain their existing form.
The verifier checks descriptor kind, target, operand count, element and
result types, index types and argument bindings. Ref arguments use equivalent
value types (6.22.2, 13.5.2): differing queue capacities, including nested ones,
do not make the types inequivalent. A callee's logical ref descriptor may
therefore differ from the actual variable's descriptor. Transport must retain
the actual binding and capacity, even when the variable's handle is zero.

| Instruction | Operands and result |
| --- | --- |
| `container.new` | Result is a dynamic-array value; operands are a signed four-state 64-bit size and a container initializer of the same element type |
| `container.copy` | Result is the destination container type; source has an equivalent element type; copying applies destination bounds and makes independent cells |
| `container.snapshot` | One container value; preserves its logical result type and copies the actual source value/bounds without conversion |
| `container.assign` | `!T`, captured `ref<!T>` and a source container with an equivalent element type; copies into the actual target variable, applying its bounds; no result |
| `container.pack` | Result is the container type; operands are zero or more values of its element type |
| `container.size` | One container value; result is `i2<64>` (front converts to the language query's type) |
| `container.read` | Container value and integral index; result is the element type |
| `container.cell` | `!T`, captured `ref<!T>`, integral index; result is an element ref, qualified by the element descriptor when it is itself a container |
| `container.write` | `!T`, captured `ref<!T>`, integral index and element value; no result |
| `container.clear` | `!T` and captured `ref<!T>`; no result |
| `queue.insert` | Queue `!T`, captured `ref<!T>`, integral index and element value; no result |
| `queue.push.front`, `queue.push.back` | Queue `!T`, captured `ref<!T>` and element value; no result |
| `queue.pop.front`, `queue.pop.back` | Queue `!T` and captured `ref<!T>`; result is the element type |
| `queue.erase` | Queue `!T`, captured `ref<!T>` and integral index; no result |

Changing operations read the receiver variable's then-current handle through
the captured reference, after all argument operands have been computed. This
keeps receiver binding separate from value evaluation. For method calls,
front captures the receiver binding before evaluating arguments under the
approved rule; for assignments it captures the RHS before target selectors
under 7.3. Operand position does not replace this explicit SSA evaluation
order. Raw load/store, frame and call/block-argument
transport moves handles. Front uses `container.snapshot` to capture a value
before later side effects, `container.copy` for a fresh value of a specified
destination type, and `container.assign` for language assignments to variables.
Assignment and queue mutations must use the actual target's capacity, not a
possibly different ref formal's capacity. An empty container constant has handle zero
and is printed `empty`. Nonempty container constants are invalid.

The VM's dispatch and reference transport are exercised by independent SIR
inputs. Typed root publication and automatic collection for the currently
implemented container SIR are described in RUNTIME_ABI 6. This does not
alone establish language support. As of 2026-10-24, front lowering and
240 core source cases, 256 sequence cases and 11 CLI diagnostic cases cover the
[tested language subset](../P1_SUPPORT.md#dynamic-container-foundation);
remaining forms and complete coverage still require implementation under P1_SCOPE. C ABI 0.3 is
unchanged by this internal SIR encoding. As section 3.3 already requires,
nonblocking assignment to a dynamic-array/queue element is illegal (6.21,
10.4.2), including through a cell ref. This is not a missing execution feature.
Slang rejects direct source forms; the VM diagnoses a hand-built cell-ref NBA
as an illegal operation. This does not prohibit whole-value NBAs to eligible
static container variables.

#### Array-method encoding amendment (approved 2026-10-25)

VALUE_SEMANTICS 7.9 and the [approved method contract](../notes/array-methods-proposal.md)
add `container.swap.values !T, ref<!T>, first, second`: no result; integral
indices retain their widths. Exchange values in existing actual-receiver
cells without resizing, copying nested owned values or changing cell identity.
Invalid/equal indices are no-ops. The verifier checks descriptor/ref
equivalence and integral indices. VM forwards to `Heap::swapValues` using
existing wide-index decoding. Front emits reduction/ordering/locator loops
and shared comparisons; [min/max](../notes/array-extrema-proposal.md) need no
new opcode. At the time of this October 25 amendment the format was 0 and the C ABI was 0.3.

#### P2 dynamic arrays of fixed unpacked rows

IEEE 1800-2023 7.4.5, 7.5 and 7.6 apply when each element of a dynamic array is itself a fixed unpacked array. The first subset covers one dynamic outer dimension, one fixed inner dimension and packed integral leaves. The outer array starts empty. Each newly allocated row contains the default value of its leaf type in every position. Resizing with an initializer and assignment between arrays of the same type copy rows by value. The fixed dimension retains its declared left and right bounds, including negative and descending ranges.

Format 1 stores the element's fixed-array descriptor, including both bounds and the leaf value type. A row belongs to its outer element. Reading or writing a leaf applies both dimension checks. An invalid index returns the leaf type default on read and leaves the array unchanged on write. Copying or resizing one variable preserves the contents and bounds of another variable previously assigned from it. The verifier checks the referenced descriptor and leaf type, and validates size calculations before allocation. Allocation limits use the existing container resource-limit path.

Since P17 M5 (approved 2026-12-20) a queue can have such a row as its element too. Its descriptor then has `fixedRow`, which is written only when it is present, so that files without it keep their text and their digest.

Since 2026-12-27 (approved) the same holds for an associative array. An entry is one cell. A missing entry reads as the default of the leaf in every position, or as the array's own default (7.8.6, 7.9.11), and a write to one leaf of a missing entry makes the entry with that value first (7.8.7).

The element of any of the three may also have several fixed dimensions, as in `int q[$][2][3]` (approved 2026-12-27). It is still one cell, with the leaves in declaration order and the last dimension varying fastest, as in the multidimensional member below. Its `fixedRow` counts the leaves from 0 and has the optional `dims`, the dimensions from the left, which is written only for more than one dimension. The verifier checks that their sizes multiply to the number of leaves. They describe the element for VPI; a selection uses the bounds of the source's type. Two descriptors that differ in their bounds only are assignment compatible, as before.

An element that is a fixed-size array of anything else, as in `string q[$][3]`, `real m[string][2]`, `item_c d[][4]` or `int q[$][2][$]`, does not fit in one cell (added 2026-12-28 under the maintainer's standing approval, #412). It is a container of its own: a dynamic array whose descriptor has the optional `fixedSize`, the number of its elements. Such an array always has that many. A value of it that holds none yet, as in an element that `new[n]` or a missing entry gives, reads as that many defaults of the element type, and gets them when one of them is written. An element of several dimensions is one such array in the other, the outer dimension outside. The bounds of the source's type stand in no descriptor: the selection counts from the left bound, and an index outside the bounds reads the default and writes nothing (7.4.5). The verifier checks that `container.pack` gives such an array all its elements, that nothing makes one with `container.new` and that it has no `fixedRow`. What changes the size of a dynamic array does not exist for it in the source. Arrays of unpacked structures, unions and events as elements, a whole such array as the actual of a `ref` argument, and a declared default of such an array as a member are not supported.

An array method (VALUE_SEMANTICS 7.9) whose elements are such arrays reads the cell and gives the `with` clause an array of its own with the element's bounds. A method on one array in a container walks a copy of its cell. `sort`, `rsort`, `reverse` and `shuffle` then write the cell once, through a receiver that was captured before; such a call with a `with` clause that may write something is not supported.

A `ref` or `const ref` to a whole fixed row (13.5.2, amended 2026-12-22) carries the cell from `container.cell` or `assoc.cell`. This includes a fixed row held in a member column of a record. The formal supplies the bounds and leaf type. Each access selects the leaf's bit range in the current cell in declaration order, with the first leaf in the high bits. Passing the row on, or passing a leaf of it, keeps the same cell. A queue insertion preserves a reference to a surviving element (7.10.3). Binding a missing associative entry follows the entry rule below (7.8.7).

For a fixed multidimensional member with packed integral leaves, one column still holds the entire member. Its leaves occupy a single cell in declaration order with the last dimension varying fastest (7.2.2, 7.4.5). For queues and dynamic arrays the column's `fixedRow` describes the linear leaf range beginning at zero. Each selection uses the original bounds. A reference to a subarray starts at its first leaf and retains the remaining ranges on the formal. Writes after a wait still use the same cell (13.5.2).

#### P2 associative arrays with structure keys

IEEE 1800-2023 7.8.4 through 7.8.7 and 12.7.3 apply to indexed assignment, lookup and foreach. The first subset covers packed integral structure keys, including nested packed fields, and unpacked structure keys with packed integral or string fields. Values are packed integral or string. Default construction yields an empty array. A valid write inserts or replaces a value. Every insertion retains an independent copy of the typed key. A missing read returns the element type default and issues a warning. A key containing X or Z in any field gives a warning and a default result on read, or a warning and no update on write. An empty string is valid. For the constant default of an unpacked structure see 4.3. Other user-defined default values and operations beyond this subset receive a positioned diagnostic.

Packed keys follow signed or unsigned numeric order according to their declared type. For unpacked structure keys, kirimasim chooses lexicographic order by field declaration order, using signed or unsigned numerical comparison for integral fields and unsigned byte order for strings. Length distinguishes a string from a longer string beginning with the same bytes. Foreach binds the original key value with its declared type. Break and continue use the normal loop rules. A loop body may change the key set; `foreach` then follows J9, given below.

Format 1 retains the key's declared type, the element value type and the operations that construct, read and traverse keys. Unpacked field types and boundaries are recoverable after serialization, including adjacent or empty string fields. The verifier checks descriptor identity, key and result types and iterator bindings. Runtime storage belongs to the simulation context. Equality and iteration use key contents independently of the address or identifier of a source variable.

#### P5.1 associative arrays with integral and string keys (approved 2026-12-02)

IEEE 1800-2023 7.8.1, 7.8.2, 7.8.4 and 7.9.1 through 7.9.8 apply, as the [P5.1 associative-array proposal](../notes/p5-associative-arrays-proposal.md) gives them. Besides the structure keys above, a key may be of any integral type (two-state or four-state, signed or unsigned, including enumerations, compared by value) or `string`, with the order and validity rules above. The built-in methods `num`, `size`, `delete` with and without an index and `exists` apply to every key kind, and `first`, `last`, `next` and `prev` to every key kind but unpacked structures. `front` lowers them from `container.size`, `container.clear`, the key read of `container.read` and these instructions:

| Instruction | Operands | Result and effect |
| --- | --- | --- |
| `assoc.find` | associative value, key parts | `s2<64>`: the position of the entry with this key, or −1 |
| `assoc.next` | associative value, key parts | `s2<64>`: the position of the first entry whose key is greater, or −1 |
| `assoc.prev` | associative value, key parts | `s2<64>`: the position of the last entry whose key is less, or −1 |
| `assoc.erase` | `!T`, captured `ref<!T>`, integral position | removes the entry at the position; a position that is no entry's does nothing |
| `assoc.default` | `!T`, captured `ref<!T>`, an element or nothing | makes the array the value of an assignment pattern: a missing key reads the element, or without it the default of the row (4.3). Assigning the array then sets the target's default (added 2026-12-24, by the rule of section 1) |

The key parts have the types of the row's key parts. A 2-state integral key part also takes a 4-state operand of its width and sign, so that a key keeps the X and Z bits of its index expression: a 4-state index expression with X or Z is invalid before its cast to the index type (7.8.4), and `front` gives a key whose conversion casts such bits away as all x (amended 2026-12-15, #155, approved). A key with X or Z gives −1 from the three searches, with the warning of a read: kirimasim's rule, as the standard specifies such keys only for reads (7.8.6). `exists` is 1 when `assoc.find` is not −1, and `delete(index)` erases the position `assoc.find` gives. `first`, `last`, `next` and `prev` assign the key at the position they find to the index variable and return 1, or return 0 and leave it unchanged when there is no such entry; an integral variable narrower than the key receives the truncated key and the method returns −1 (7.9.8). The verifier checks the value or `ref` type, the key parts and the result type. Bodies with these instructions stay on tier 1.

**Class handles and containers held by objects (approved 2026-12-02).** As the [slice 2 proposal](../notes/p5-associative-class-handles-proposal.md) gives it, a key part and an element may also be a class handle. A class key is a handle of the index class or of a derived class, and null is valid (7.8.3); the three searches compare class key parts by the identity of their objects, the order in which they were created, with null first (UNSPECIFIED_BEHAVIOR J8). A missing class-handle element reads as null.

**Keys of any type, and the wildcard index (approved 2026-12-25).** As the [proposal](../notes/associative-keys-proposal.md) gives it, a key is a list of single values, one key part each: the members of a structure and the elements of an array of a fixed size in turn (7.8.5). A key part may be of an integral type, a string, a class handle, an event, a chandle, a virtual interface, or a dynamic array, queue or associative array, whose row comes before the row it is the key of. Containers are compared element by element from the first, an associative one's key before its element, and one that ends earlier comes before the longer one; the other handles are compared by the value they hold, with null first (UNSPECIFIED_BEHAVIOR J8). A key with X or Z in any value, also in one that a container holds, is invalid. `front` copies a container before it uses it as a key part, so that a later change of the variable leaves the entry as it was. The row's key layout (5.9) has the same single values in the same order, which the verifier checks. A key of one class handle, and one with an event or a chandle, has no layout. `first`, `last`, `next`, `prev` and `foreach` take every key kind.

An array with a wildcard index (7.8.1) is a row whose one key part is `u2<n>`. `n` is the width of the widest index expression that the design uses on such arrays, and at least 64, so all of them have one index type. `front` takes an index expression as self-determined and unsigned and extends it with zeros. The type has no instruction and no flag of its own.

For an associative array of any index type, `foreach` starts at the least key present. After each iteration it selects the least key currently present that is greater than the key just visited, in the order of its keys: the order above for integral, string and structure keys, and that of J8 for class keys. Deleting a visited key does not change the comparison point. Inserting a key ahead of that point makes it eligible to be visited. The loop ends when no greater key is present. IEEE 1800-2023 12.7.3 leaves the result undefined when a dynamically sized array changes dimensions during iteration. J9 specifies this choice for kirimasim (approved for class keys on 2026-12-02, and for every index type on 2026-12-14, #224). In a `foreach` over nested dimensions, an inner dimension ends when the body removes the entry of an outer dimension that holds it, and the loop checks the holding entries before each step of the inner dimension (J11, approved 2026-12-15, #238).


`object.ref` names a variable field `K` of class `N` in a compatible receiver. The verifier checks the receiver, field, indices, result type and uses. A `const` field cannot be the target. Format 1 includes this instruction under the rule of section 1.

- For a container field of type `!T`, `%r:ref<!T> = object.ref !cN.fieldK, <receiver>, <index>...` takes one integral index per fixed dimension. The result refers to the heap cell holding the selected container, as for `container.cell`. For an integral, `real`, `shortreal`, `string`, `chandle` or virtual interface field (the last two added 2026-12-27, approved) the result type is `ref`, with one integral index per fixed dimension. For a field that is a class handle it is the class reference of section 8 (amended 2026-12-25). An index outside the dimension gives a reference through which writes are ignored and reads give the element's default.
- The result is an ordinary reference (section 8). It may be an argument of a task that waits, and be held in a frame variable of type `ref`. It names the object that the receiver held when the instruction ran, and keeps that object while it is held (step T).

**Entries that hold containers, and entries by reference (approved 2026-12-02).** As the [entry-reference proposal](../notes/p5-associative-entry-references-proposal.md) gives it, an element may also be a dynamic array, a queue or an associative array; a missing entry reads as an empty container, with the warning of 7.8.6. It may be a `real`, a `shortreal` or a `chandle` too (added 2026-12-25, approved). `%r = assoc.cell !T, <receiver ref>, <key parts>...` gives a reference to the element of the entry with the key, with the result type `container.cell` has for that element type, after creating the entry with the element's default when it is missing (7.8.7); a key with X or Z creates nothing, gives the warning of 7.8.6 and a reference through which writes are ignored. Through a receiver that may only be read (a `const ref` argument, a container that one holds, or a constant variable) no entry is created either: for a missing one the result refers to an element of its own that holds what a read gives, with the warning of 7.8.6 (UNSPECIFIED_BEHAVIOR J15), and what `assoc.cell` and `container.cell` give through such a receiver may only be read (amended 2026-12-28, approved under the maintainer's standing approval, #444). `front` makes it wherever a reference to an associative element is needed: the receiver of a select or a method of the container it holds, a partial write and a `ref` actual. `foreach` over an associative array of containers binds each dimension's loop variable from the container of that level, read again inside the loop. A reference to an element that is a class handle has the class reference type of section 8, from `container.cell`, `assoc.cell` and `object.ref` alike: a cell holds the object with its owner, and `load.ref` and `store.ref` give and take the handle that the reference names, as `container.read` and `container.write` do (amended 2026-12-25). Unpacked-structure elements or their members as `ref` actuals follow section 4.2; read-modify-write operators on entries follow the next paragraph. `assoc.cell` is added to format 1 by the rule of section 1.

**Read-modify-write of entries, and associative arrays as values (approved 2026-12-02, [proposal](../notes/p5-associative-values-proposal.md)).** An increment, a decrement or a compound assignment of an element makes a missing entry first with `assoc.cell`, whose reference it does not keep, and then reads and writes the element through its key (7.8.7). A whole associative array is assigned with `container.assign` and passed to a `ref` formal with `ref.make`, as the other containers are (7.9.9, 7.9.10). `front` builds the value of an assignment pattern (7.9.11) in a variable of its own, after the values of the pattern: an empty array, one `container.write` for each entry, then `assoc.default`.

### 5.9 Typed assignment-pattern execution encoding (2026-10-24)

This encodes the existing value/output rules of SYSTEM_TASKS 3.9; it selects
no new formatting policy. `Design::patterns` has PatternIds distinct from
TypeIds. Layouts describe integral/real/string/enum values, records, packed
records, fixed arrays, first-member unions, selected tags and typed dynamic
arrays/queues. Names, escaping, packed offsets, enum constants, child layouts,
counts and value types are explicit. The graph must be acyclic, with checked
references, types and size arithmetic; tiers do not infer source types.

`%r = pattern.format !pN, "named" | "positional", <value>...` returns string.
Unpacked records/fixed arrays consume scalar payloads in declaration order;
packed shapes consume one vector, and containers one typed handle. The
verifier checks mode, count and types. The VM builds borrowed views for the
shared renderer, using Context resources and existing failure rules. This
neither provides display identities nor enables an unimplemented source type.

A `handle` layout holds one value of a class type and prints the object's class name and its ordinal among the objects of that class, or `null` (SYSTEM_TASKS 3.9); it is added to format 1 by the rule of section 1 (approved 2026-12-02, [proposal](../notes/p5-pattern-handles-proposal.md)). It may also hold a virtual interface value, and then prints the interface's name and the instance's place in the binding table of its specialization (3.2.3), or `null`; the layout's form does not change (approved 2026-12-05).
A `tagged` layout describes an unpacked tagged union and a `packed-tagged` layout a packed one (4.4; approved 2026-12-24, [proposal](../notes/tagged-unions-proposal.md)); they are added to format 1 by the rule of section 1. Both list every member in declaration order, a `void` one without a layout. `tagged` takes the tag as its first operand, an unsigned four-state value of max(1, ceil(log2(members))) bits, then the operands of every member that has a layout. `packed-tagged` takes one vector, with the tag in its upper bits. The member that the tag names is printed (SYSTEM_TASKS 3.9). A container of `tagged` elements has one column for the tag and for each member, as one of `record` elements does.
An `overlay` layout describes an unpacked union that is not tagged (4.5; approved 2026-12-25, [proposal](../notes/untagged-unions-proposal.md)); it is added to format 1 by the rule of section 1. It takes one vector, the storage of the union, and lists its first member alone, whose bits begin at 0. The verifier checks that the layout of that member fits the vector.
A `container` layout whose element is a `record`, or a `container` of records at any depth, (approved 2026-12-02, [proposal](../notes/p5-struct-container-values-proposal.md); depth and members that are containers amended 2026-12-25) takes one operand per member container, in the leaf order of 4.2. Each operand is a container of the same kind and keys, nested as the layouts are, whose innermost element type is that leaf's. A leaf is one value, a fixed integral array, or a container of anything but records. The element at index `i` is made of the members' elements at `i`: a record, or a container that is described the same way. The first member's size counts the elements.

A fixed integral array member consumes one column, including for multiple dimensions. The array layouts describe the nesting and leaf count within the cell. For an associative array of records the columns share the same key shape. Each key precedes the value in its cell. The formatter takes one key from the first column and the corresponding values from all columns in key order, without inserting entries. The key layout supplies the type for both `%p` and `%0p` (21.2.1.6).
A one-dimensional fixed array of integral elements in this record
occupies one member column (4.2, 4.3). Its `array` layout must agree with
the column's `fixedRow` in element type and count. Read the single cell
from high to low in declaration order and present each element through
its child layout (SYSTEM_TASKS 3.9, IEEE 1800-2023 21.2.1.6). An ordinary
fixed array outside such a record keeps one payload per element.
Front now connects literal/runtime source `%p`/`%0p` for the
[documented typed subset](../notes/source-pattern-formatting.md). Runtime
`$sformatf.runtime.pattern` transports original-value PatternId, raw scalar
(or empty aggregate marker), named string and positional string per argument;
the verifier checks the prefix and complete typed quartets. The existing
[checkpoint](../notes/pattern-sir-execution.md) retains its original date and scope.

### 5.10 Design errors decided by front (approved 2026-12-02)

As the [dynamic streaming proposal](../notes/p5-dynamic-streaming-proposal.md) gives it, `design.error "<text>"` has no result and one string operand. It ends the run with a design error at its position, reported as other design errors are (a null handle access, a failed required `$cast`), with the text as the message. `front` emits it where the meaning of a construct makes a condition known only at run time an error, behind the branch that tests the condition; the first user is streaming with dynamically sized data (VALUE_SEMANTICS 8). It is added to format 1 by the rule of section 1. The verifier checks the one string operand. Bodies with it stay on tier 1.

### 5.11 Constrained randomization (approved 2026-12-03)

As the [proposal](../notes/p5-randomization-sir-proposal.md) gives it for RANDOMIZE_SPEC's first slice, added to format 1 by the rule of section 1:

- **Random variables.** A class field may have the flag `rand`: in the first slice a field of an integral type (packed vector, enumeration, packed structure) with no dimensions, or a handle of class type.
- **Modes.** A class that declares random variables or constraint blocks has two hidden fields, `$rand_mode` with one bit per random variable it declares and `$constraint_mode` with one bit per block it declares, all ones when the object is made; `rand_mode` and `constraint_mode` are ordinary reads and writes of them. A block hidden by one of the same name in a derived class shares the bit of the first declaration of that name in the chain, so the mode of `obj.c` is the same through a handle of any class of the chain (approved 2026-12-03).
- **Modes of elements (added 2026-12-28 under the maintainer's standing approval).** For each random array with positions (of fixed size, dynamic or a queue) the class has a hidden field `$rand_mode.<index>`, an unbounded queue of `i2<1>`, and the constraint set an entry for it in the optional list `elementModes`: one entry per random variable, `kNone` for one that is no such array. The k-th bit of the queue, in the order of the elements, is 1 when the mode of the element is not that of the array in `$rand_mode`; a bit that is not there is 0. Three instructions work on it: `object.elementmode` gives the mode of an element; `object.elementmode.set` sets those of all elements that its indices name, and without an index gives every element the mode of the array again, which `front` emits after each write of the bit of the array; `object.elementmode.resize` comes before `new[]` stores an array of another size, and says whether the elements that stay are those from before. `object.randomize` changes the modes in the same way when it changes a size.
- **Static random variables (added 2026-12-28 under the maintainer's standing approval).** A static property that is random keeps its value in its slot, as every static property does; no object has a field for it. The set of its class has an entry for it, or for each random member of a static structure, in the optional list `statics`: the `slot`, a scalar of an integral type; `offSlot`, a slot of `i2<1>` that is 1 while the variable is not active; for a `randc` variable `cycleSlot`, the first of two slots, which hold what the hidden history fields of an instance variable hold, with the same types up to eight bits and `i2<2<<n>` itself above; and `domain`, as for an instance variable. A slot is in the list of one class. An inline set of a call with names has in `statics` the entries of the static variables that the call names, equal to those of their class; one that is not declared `rand` has an entry only there, without `offSlot`. A row of kind `slot` names the variable, whatever the spelling in the source. `randomize` takes each entry of the classes of the objects that it reaches once, however many of the objects have it, and writes the values as `store` does. The slots are in the write sets of the methods of the class that take the values of the state before the solve, `$pre_randomize_all` and `$randomize_state`, and those that a call names in the write set of the body that contains it.
- **Expressions.** A design-wide table of typed rows: a constant; a random variable (a path of `rand` handle fields from the randomized object, then the field; or the k-th referenced variable of `randomize.vars`); a state value (a field of the object tree that is not random, or the k-th extra operand of the instruction); the slot of a static random variable, which is a random variable in the calls that reach it and a state value in the others; or an operator with operand rows: arithmetic, bitwise and shifts, the six comparisons, `&&`, `||`, `!`, `->`, the conditional, part selection, concatenation, zero and sign extension, `inside` (values and closed ranges) and `dist` (values or ranges with `:=` or `:/` weights). Every width and extension is explicit; no row converts implicitly. In a class's blocks, a part that reads no random variable and is not a plain field of the object tree is computed into a hidden field `$stateN` of the block's class by that class's `$pre_randomize_all`, after `pre_randomize` and the `rand` handles' hooks; in `with` and `std::randomize` it is an extra operand, which the caller computes after `$pre_randomize_all` (approved 2026-12-03).
- **Sets.** A class with random variables or blocks has a constraint set: the class, its base's set, the mode fields, its random variables and its blocks in declaration order. A block has a name, its mode bit and items (an expression row, a `soft` flag and a priority, later items winning); `solve ... before` is a list of pairs of random variables. A derived class's block hides a base block of the same name when a chain is gathered. Each `randomize() with` has an inline set with no class, whose items follow the object's. A set also has `domains`, per random variable a condition row that holds while the variable is active (an enumeration's named values, 18.3), and a variable set `variableTypes`, the types of its referenced variables, which references do not carry (approved 2026-12-03).
- **Instructions.** `%r:s2<32> = randomize !kInline, <class value>, <state operands>...` randomizes the object's dynamic class, its chain and its `rand` handles' objects, without the variables and blocks whose mode bits are off, with the inline set (`!k-` for none), and gives 1, or 0 leaving everything unchanged; a null handle is a run-time error. When the inline set is `named`, only the object's variables in `fields` are random (added 2026-12-24, below). `%r:s2<32> = randomize.vars !k, <ref>..., <state operands>...` is `std::randomize` of the referenced variables. Bodies with them stay on tier 1.
- **Hooks.** `pre_randomize` and `post_randomize` are not part of the instructions: `front` gives each class with random variables or `rand` handles the virtual methods `$pre_randomize_all` and `$post_randomize_all`, which call the class's hook and then those of the non-null `rand` handles' objects, and calls the first before `randomize` and the second after it when the result is 1. `obj.rand_mode(b)` and `obj.constraint_mode(b)` call the virtual methods `$rand_mode_all` and `$constraint_mode_all`, which set every mode bit of the object's class chain. Each of the four has one virtual slot per root of a class chain, which every class of the chain implements (approved 2026-12-03). A call through a handle of an interface class uses a slot that this interface class declares, and every class that implements it fills the slot with the same method (8.26.9; approved 2026-12-27).
- **Streams of objects (approved 2026-12-27; VALUE_SEMANTICS 8).** `front` makes three more virtual methods the same way, for the chains of the classes whose handles a stream, a bit-stream cast or `$bits` takes: `$pack` appends the bits of the object to a queue of `u4<1>`, `$stream_size` adds what the object needs as a target to a count of bits and keeps the width of the elements of the first dynamically sized item, and `$unpack` takes the bits from a queue, with the next position and the bits that are left over as `u2<64>` references. Each calls that of the base class first, directly. No instruction is added.
- **Covergroups that extend others (approved 2026-12-27; ASSERTION_COVERAGE_SPEC, "Covergroups that extend others").** When a covergroup of the design extends the one of a name in a base class, the classes with a covergroup of that name share its field, and `front` makes virtual methods the same way for what depends on the class of the object: one that constructs the instance, one that samples it, and one for each query or access of the type. A covergroup that nothing extends is constructed and sampled in place, as before. No instruction is added.
- **Verifier.** Rows are typed and acyclic and their operands have the widths their operators need; random-variable paths follow `rand` handle fields to `rand` fields of the slice; state operands exist with the row types; a set's base is the set of its class's base; mode fields have the right widths; the instructions name sets of the right kind and give `s2<32>`.
- **Text form.** Format 1 has records for expression rows and sets and the field flag `rand` (section 9). The new fields of existing records (`constraintExprs` and `constraintSets` of the design, `random` of a class field, `constraints` of a class) are optional: written only when they differ from their defaults (empty, false, none), so no existing document changes in its bytes, and a reader that does not know them rejects a document that has them (section 1). `docs/spec/sir-v1-contract.txt` marks them with `?`.

- **Random arrays (18.4, 18.5.7.1).** A random field can also be a one-dimensional unpacked array, dynamic array or queue. A `Size` row names a dynamic array or queue by its field path. An `Element` row names the array and an index row. A `Loop` row gives the signed int index of an enclosing `foreach`, numbered from the outside starting at zero. An item carries its enclosing loops in that order, each naming a one-dimensional array by path. For a loop-dependent state member in a class block, the pre-randomize method saves the values in a hidden queue in iteration order. For a state member reached through an indexed class handle, an optional second operand of its `Element` row reads a state bit recording whether every receiver was present. Binding reports a null-handle access only when a constraint reads that element.

- **Guarded state (18.5.12).** A new constraint operation `CheckedState` carries the typed snapshot value and a one-bit validity operand. The front end records a failed receiver or index check without dereferencing it and preserves the logical operations of a guard. The VM binds the validity together with the value and sifts the result by RANDOMIZE_SPEC. A missing receiver on an otherwise unused path does not end the simulation while taking the snapshot. Existing format-1 rows keep their meaning; new source compilations emit the new operation where a guarded access needs it.

For an integral uniqueness constraint (18.5.4), use pairwise `Ne` predicates. Array operands add the existing `ConstraintLoop` and `Element` rows. For pairs within an array, compare distinct indices once in signed index order. Constant slices restrict the index before reading the element. These forms round-trip in format 1.

A class constraint set with cyclic fields carries the optional `cycleStorage` list. Each entry is the index of the first of two hidden instance fields for the corresponding random variable, or `kNone` for an ordinary variable. The first field, `$randc.<index>`, holds two 256-bit sets of used and feasible values. For a variable of w bits, w from 9 to 16, it is a queue instead, empty until the first draw makes its one element of two sets of 2^w bits; the values not yet refused by the constraints can then stand for the feasible ones (added 2026-12-24). Its following string field, `$randc.constraints.<index>`, preserves the full bound description of the connected constraint group for the next solve. The verifier checks both fields, their types, their association with an eligible variable and their isolation from the mode fields. An omitted list denotes an ordinary set, including saved format-1 designs from before this addition.

**Calls that name their variables (18.11, approved 2026-12-24, [proposal](../notes/uvm-library-forms-proposal.md)).** An inline set has two optional fields: the flag `named`, and `fields`, the class fields that the call names, each once. For the object of the instruction, they replace the `rand` flags and the mode bits: exactly these fields are random, and with none `randomize` only checks the constraints. The objects of named handles take part, and there the mode bits hold as usual. `domains` then has one entry per entry of `fields`, and only for a field without the flag `rand`, as the set of the class has the others. A path of a random variable or through a handle can go over a field that some set names, as over a `rand` field. The verifier checks that the fields can be random and belong to the class of the operand or its bases.

The hooks of such a call are three virtual methods more, made only where a call names variables: `$pre_randomize_own` and `$post_randomize_own` call the hook of the object alone, and `$randomize_state` computes the fields `$stateN`. `front` calls `$pre_randomize_own`, then `$pre_randomize_all` of the objects of the named handles, then `$randomize_state`; and after a result of 1 `$post_randomize_own`, then `$post_randomize_all` of those objects.

**More forms of constraints (approved 2026-12-25, [proposal](../notes/constraint-forms-proposal.md)).** For the forms that RANDOMIZE_SPEC lists under this name:

- **`Reduce`** is a row with an array's path, an operator (`Add`, `Mul`, `And`, `Or` or `Xor`), the number of a loop and one operand. The operand is a row that is read once for each element with its index in the `Loop` row of that number, which is the first one that no `foreach` or reduction around it has; the results are joined by the operator at the row's type. No element gives the operator's identity.
- **`dist`** has a third kind of item: `default`, whose bounds are those of the type. Its values are those in no other item's range.
- **An item** has two optional fields. `guards` counts the implications around a soft item's own expression, outermost first. `disables` is a row of a random variable, an element or a size, and makes the item a `disable soft`: its expression is the condition under which the soft items of lower priority that name the row are dropped. Such an item is not soft and constrains nothing.
- **A block** has the optional field `offSlot`: a static slot of one bit, which is 1 while the block is off for all objects. The mode bit of a static block stays 1. The slot is written by `store` and read by `load` as any other.
- **Orders** are pairs of rows of random variables, sizes or elements at constant indices.

**Functions in constraints (approved 2026-12-27; RANDOMIZE_SPEC under this name).** The row `Call` has the optional field `subroutine` and gives what this function returns for its operands, which are the function's input parameters in order. An operand is a row of an integral value, or one that only a call can have: an `Argument` of any type that a frame variable can hold, or a `Field` without a path, which is the object of the block. `front` makes one function for each expression with calls, `$constraintN`: the inputs are the object or the receiver of the caller, and then the random variables, the loop variables and the variables of the caller that the expression reads; the function computes the rest. The validity of a `CheckedState` can be a call too, of a function that checks the handles and indices of the expression. The verifier checks that the subroutine is a function whose parameters and result have the types of the operands and of the row, and that no other row has a subroutine or such operands.

The verifier checks the operator and the types of `Reduce`, the loops that a row can read, that a `dist` has one `default` at most, with constant bounds, that only a soft item has `guards` and that they are implications, that `disables` is a random row without `soft`, and the type of `offSlot`. The fields are written only when they are set, so existing documents keep their bytes.

**Random arrays of any shape and structures (approved 2026-12-27; RANDOMIZE_SPEC under this name).** A random field can have any number of dimensions, or be an associative array with one key part, a string or an integral value of at most 64 bits. A member of a structure is a field as any other (4.2) and has the flag `rand` by itself.

- **Places.** An `Element` row has an index row for each dimension. A path can go through arrays of handles: then the optional field `selects` of a `Random`, `Field`, `Size` or `Element` row gives, for each field of the path, how many of the operands, in order, are its indices. An index of an associative array has the type of the key. The verifier checks the number and the types of the indices, and that each field on the way holds handles that can be random.
- **Loops.** A loop of an item names an array of one dimension, a container or an associative array, or has instead of the path the optional row `count`, of type `s2<32>`: the loop then runs from 0 below it. The row can read the loops outside its own, and the size of a random array. `front` writes the loops over the dimensions of other arrays so, and computes each index from the bound on the left. `Reduce` can have the count as a second operand in place of its path. A `Loop` row has the type `s2<32>`, or that of the key.
- **Lists (approved 2026-12-27).** A `Reduce` row with the operator `Concat` lists the elements of an array for an `Inside` row. It stands only as both bounds of an item there, or as the first operand of another such row, for the next dimension, and every element is an item with that value as both bounds.
- **Selections (approved 2026-12-28; RANDOMIZE_SPEC, "Random indexes").** A `Reduce` row with the operator `Select` has the value of one element of its loop. Its operands are a row of the element and one of its key, which are read once for each element, and the key looked for, which is outside the loop; a count in place of a path comes last. The two rows of keys have one type. When the key looked for is known, the VM binds the element with this key alone, and it is an evaluation error if there is none. When a random variable decides it, the row has a condition beside its value: that an element has this key, and that the element has a value itself. The condition goes up through the operators as the errors of guards do (18.5.12), and a constraint holds only together with it. The validity of a `CheckedState` that a random variable decides is such a condition too, except in a call.
- **`randomize.vars` (approved 2026-12-27).** Its items can have loops, and its rows `Loop` and `Reduce`, all with a `count`: without an object there is no path.
- **Strings** stand only as the indices of an associative array, given by a `Loop` or a `Call`, and as operands of a `Call`.
- **Domains.** The condition of a variable that is an array reads the indices of the element as the `Loop` rows from 0.
- **Cyclic history.** The two hidden fields of an array of fixed size have its dimensions. Those of a dynamic array or a queue are queues with the history and the text of each element, and those of an associative array are associative arrays with its key.

The fields `selects` and `count` are written only when they are set, so existing documents keep their bytes.

**Values of more than 64 bits (approved 2026-12-28; RANDOMIZE_SPEC, "Random values of more than 64 bits").** Every row of a constraint has 64 bits at most. A row `Constant`, `Random`, `Argument`, `Field` or `Element` that reads a wider value gives one word of it, and its optional field `word` is the number of the word, counted from the lowest one. The type of the row is that of the word: 64 bits, unsigned and with the states of the value, or for the last word the bits that are left with the sign of the value. `front` writes an operator over wide values as rows over their words. The verifier checks the number and the type of the word. The other kinds of rows have no `word`, and the field is written only when it is not 0. A reference of `randomize.vars` to a value of more than 64 bits names a variable of the frame.

### 5.12 Assertion sites (approved 2026-12-05)

The sites of the assertion control tasks (ASSERTION_COVERAGE_SPEC, "Assertion control"), added to format 1 by the rule of section 1:

- **The table.** The optional design field `assertionSites` holds records `assertionSite type directive scope`: the assertion type of Table 20-6 (1, 2, 4, 8, 16, 32, 64 or 128), the directive type of Table 20-7 (1, 2 or 4) or 0 for an `expect` (type 16) and a violation report (types 32 to 128), and a row of the dump table or `kNone`. Operands name a site by its index as a `u2(32)` constant.
- **`%r:u2<4> = syscall "$assert.site", site`** gives the site's state when it runs: bit 0 on, bit 1 the pass action of a nonvacuous success enabled, bit 2 that of a vacuous success, bit 3 the fail action.
- **`syscall "$assert.result", site, kind[, scope], passed`** gives VPI the result of an immediate assertion (approved 2026-12-24, [VPI_SPEC](VPI_SPEC.md#callbacks-and-controls-of-assertions)): `kind` is the text `simple`, `#0` or `final`, `scope` the identity that `report.cancel` takes, and `passed` a `u2(1)`. Front writes it only with reflection on. The kernel queues the result of a deferred one with the reports and flushes it with them.
- **`syscall "$assertcontrol", control, types, directives, levels, (kind, item)...`** runs one call of `$assertcontrol` with four integral values of at most 64 bits; each list item is `"scope"` and a row of the dump table as `$dumpvars` names it (`kNone` for a scope outside the table), or `"site"` and a site (`kNone` for an assertion without one).
- **Optional site operands.** `report.call` and `report.call.named` may have a site constant right after the timing; `report.defer` may have one as a fourth operand; the concurrent property descriptor may end with one after its predicates. The kernel drops the queued reports of a site that Kill reaches, adds no violation report for a site that is off, and reads the descriptor's site at each clock event.
- **Assertions started by procedures (P16 M3, approved 2026-12-24).** The descriptor `$assert.property` has five more kinds. `queued assert`, `queued assume` and `queued cover` begin attempts with the instances that `syscall "$assert.queue", site[, scope], (local, value)...` queues: `site` names the property, `scope` is the identity that `report.cancel` takes, and each pair gives a local variable of the property, by its index, the value that the attempt begins with. `expect` begins them with the processes that wait in `wait.expect site, (local, value)..., bbPass, bbFail, bbNone`, which go on at the block of the result; its two actions are `none`. `detect` takes a sequence program and, in place of the pass action, a static event slot that each match triggers; it has no fail action and no site.
- **Verifier.** Types and directives agree with the tables, scopes are rows of the dump table, site operands name rows of the site table. The local of a pair is a constant index, and its value is integral.

### 5.13 Clocking block outputs and skews (approved 2026-12-05)

The descriptor fields and the instruction of the P5.4 clocking amendment (SCHEDULER_SPEC, "Approved clocking blocks (2026-12-05)"; [proposal](../notes/p5-clocking-vif-proposal.md)), added to format 1 by the rule of section 1:

- **Input skews.** `ClockingInput` has an optional `skew` in ticks of the design precision: absent for `#1step`, 0 for `#0`, d for `#d`. Saved SIR without the field loads as before.
- **Outputs.** `ClockingBlock` has an optional list `outputs` of records `clockingOutput target skew loc`: the range the update writes and the skew in ticks. Outputs are numbered in declaration order; an inout is an input and an output. A variable is its own target. A net's target is a private variable `<block>.<clockvar>.$drive` of type `u4`, all z after static initialization, which a continuous process drives onto the net with strength (strong0, strong1).
- **`clocking.drive event, output, value, cycles[, position]`** is one synchronous drive: `event` is the block's event slot, `output` an index into its outputs as a `u2(32)` constant, `value` an integral value in the target's domain and not wider than the target (exactly as wide without a position), `cycles` the count as `u2(64)`, and `position` the lowest selected bit relative to the target's lowest bit, as an integral value. The position comes last so that the number of operands says whether it is present. Front evaluates the right side, the selects and the count when the drive executes, and puts the positioned design error (5.10) before the drive for a count with x or z bits or below zero, unless the count is a known constant (UNSPECIFIED_BEHAVIOR B7). A position with x or z bits drops the drive, and bits outside the target are not written. `Scheduler::driveClocking` decides maturity, merging and the update for both tiers.
- **Verifier.** Output targets are static integral variable storage that is neither a clockvar nor a sample; the event operand is the event slot of a block; the output index, the value's domain and width, and the types of the count and the position are as above.

### 5.14 Hierarchical names in operands (approved 2026-12-06)

The operand kind of embedding M1 step 1b ([note](../notes/p6-embedding-m1-names.md)), added to format 1 by the rule of section 1, so that the root of the design's names can be renamed in one place (LIB_EXPORT_SPEC.md 4, rule 8) without touching the user's text:

- **`name "<text>"`** is an operand that holds a hierarchical name of the design, which front writes. Format 1 writes it as the kind tag `name` with the field `text`; a reader that does not know the tag rejects the document (section 1). It is used where a text operand would be, and is never a language value.
- **Which operands are names.** The calling scope of the severity tasks (also the implicit failure of an assertion), of `$stacktrace`, of `report.defer`, of `$sformatf.runtime.*`, of `$sscanf.caller` and `$fscanf.caller`, and of `$vpi.call`; the covergroup name of `$coverage.new`; the declaring scope of a context DPI-C import; and the values of `%m` below. A scope of code in a package or in `$unit` stays a text: its bare name is not a hierarchical name, and a package can have the top's name. Every other operand stays a text.
- **`%m` of a constant format.** Front writes `%s` in place of each `%m`, whatever its flags and width, and puts a name of the calling scope among the values at that place (in a package or in `$unit`, the scope's text as a string value); `$printtimescale` writes `%s` for its instance's name in the same way. The VM prints a name as its text, so the output is what the scope's text written into the format printed. `%l` stays in the format as the text of SYSTEM_TASKS.md 3.8.
- **Verifier.** Front writes the operands above as names. Where a scope stands, the verifier takes a name or a text, so that SIR saved before this amendment, with texts there, loads and runs as before; a format's values may be names.

## 6. Constants

**Array reduction exception (approved 2026-10-25):** VALUE_SEMANTICS 7.9's
empty-input identities also apply when a method expression could be folded
by slang. Front lowers reduction call expressions through its runtime rules
rather than accepting slang's conflicting empty product/and result. Parameter
forms not yet lowered through this exception remain an explicit limitation.

A container constant is only the empty handle zero, printed `empty`. A chandle
constant is null, printed `null`. Nonempty container values are made by the
typed instructions of 5.8 rather than embedded heap objects.

- Small constants are written directly as operands of instructions; large ones are placed in the constant table.
- Constants are the results of slang's constant evaluation. They are not computed again in SIR.
- **Known errors of slang's constant evaluation (approved 2026-10-16; a second added and approved 2026-10-17):** expressions containing the following do not use the constants slang folded; they are placed as instructions and computed at run time. When slang fixes one, it is removed from the list when raising to that version. Parameter values are decided by slang, so this exception does not fix them.
  - None now. On 2026-10-18 slang was raised to main commit b7f11c1, and the two, negative values of `$rtoi` (slang issue #2023) and folding of the conditional operator with patterns (likewise #2029), were removed.
- **Constants where this document's reading differs from slang (added 2026-10-18, approved):** where the wording of the standard can be read two ways, and this document's reading (VALUE_SEMANTICS.md) differs from slang's constant evaluation, the constants slang folded are not used either; they are placed as instructions and computed. Parameter values are decided by slang, so this exception does not fix them.
  - Conversion from real to integer (VALUE_SEMANTICS.md 7.4: NaN and infinities).
  - Unary `+` of 4-state values (3.2 of the same: any x or z bit makes every bit x; slang returns the value as it is).
  - The string conversions `atoi`, `atohex`, `atooct` and `atobin` (7.6 of the same: an underscore before the first digit is read like the others; slang needs a digit first) (added 2026-10-28, approved).
- When an unpacked-array parameter (`parameter`, `localparam`) is read with a run-time index, front places a slot holding its value (named `<scope>.<name>`, a variable) and fills it in static-init. Nothing else writes it. Elements with constant indices use slang's constants as they are (approved 2026-10-17).
- specparams are read as constants, like parameters (checked: 6.20.5). specify blocks are out of scope for now (a rule of the design specification). However, a specify block holding only specparam declarations does nothing, so it is skipped. One with module path delays or timing checks is reported as unsupported (skipping it would change delays) (approved 2026-10-17).

  The [first scalar module-path contract](../notes/specify-p1-proposal.md) sections 1–8 were approved on 2026-11-01 and override the blanket exclusion within that first subset. [Source execution](../notes/specify-execution.md) is connected; the historical rejection input was migrated after separate approval. The [simple state-dependent contract](../notes/specify-state-dependent-proposal.md) sections 1–8 were approved on 2026-11-03 and govern the additional condition/fallback subset, including its typed evaluator and grouping. [Execution is connected](../notes/specify-state-execution.md); the exact two-case expectation migration was separately approved and committed. Other timing and pulse constructs remain rejected.

  `module-path !pN` rows retain the module instance, normalized scalar source/destination/private functional ranges, original physical strength origin, functional process owner, edge and twelve selected delays. An absent delay value denotes positive overflow, checked when selected. The verifier checks ownership, the single functional writer/publisher, complete original origin identity and duplicate bindings before VM allocation. From P6 M8 step 1 (approved 2026-12-06, [M8 proposal](../notes/p6-acceptance-proposal.md) section 3) a destination may belong to a strength component with edges: the network resolves the path's origin with the other drivers. Mutable clocks/generations stay in the Context. Public-net VPI references use the existing `foreign` marker and may only occupy a net-binding position of `$vpi.call`; every SSA use is checked, so the capability cannot become a writable language ref or foreign variable. No public C ABI or SIR v1 grammar is frozen by this addition.

  The approved state-dependent bridge adds enable kind, numeric group and an optional `path-condition` subroutine ID. `sourceDeclaration` and `destinationDeclaration` bind logical terminal declarations separately from physical `SlotRange` storage: two ports sharing a physical net retain distinct fallback groups. Declaration aliases must resolve to the corresponding physical terminal within the same instance. That role returns an `u4<1>` LSB with no user frame or arguments; only verified static integral reads/value operations and acyclic expression control flow are admitted. A collapsed local net declaration may use a scalar `viewOf` alias with the same shape and an earlier public physical net, just as array views share physical storage; no new driver/storage is created. Local binding, public-root ownership and teardown are verified independently of evaluator dispatch. The kernel filters conditions/fallback before the existing clock/delay selection; VM only transports static evaluator results.

  P6 M1a (approved 2026-12-05, [proposal](../notes/p6-checks-off-proposal.md) section 5): a conditional path may be edge-sensitive (30.4.4.3), and its edge is tested before its enable. The fallback (`ifnone`) stays a simple path, and its group may hold conditional edge-sensitive paths of the same pair (30.4.4.4). A fallback beside an unconditional simple path of the same pair is illegal, and the front end reports it as an error of the design; an unconditional edge-sensitive path may stand beside it and does not turn it off (P6 M1, UNSPECIFIED_BEHAVIOR.md O12). The verifier and `Scheduler::configureModulePaths` hold the same rule.

  P6 M3 (approved 2026-12-05, [proposal](../notes/p6-timing-checks-proposal.md) section 8): one `timing-check !cN` row per timing check and instance, beside the `module-path` rows. It holds the kind, the reference and data terminals as slot ranges, the two edge sets over the six transitions of 31.5, the two condition evaluator IDs with their modes (deterministic or not, 31.7), for `$setuphold` and `$recrem` the timestamp and timecheck conditions of 31.9.2 in the same form (amended 2026-12-05), the selected limits, threshold, offsets and flags, the notifier variable if any, and the source position with the text a report names. The condition evaluators have the same role and restrictions as `path-condition`. The verifier checks that terminals are nets or variables of the instance (a port may be a variable, 23.2.2.3; approved 2026-12-28; the grammar names a port, 30.3, but a terminal that names another net or variable of the instance is taken in the same way and not reported), that each kind has its arguments, that `$width`, `$period` and `$nochange` have an edge and `$nochange` only `posedge` or `negedge`, that the notifier is a one-bit variable, and that delayed signals stay as P6 M3a made them. The kernel holds each check's state in the Context and its rule in one place for both tiers; the VM and native code only transport condition values. No SIR v1 grammar is frozen by this addition.

  P6 M1 (approved 2026-12-05, [proposal](../notes/p6-module-paths-proposal.md) section 8): a `module-path` row names one pair of terminals as written, with source and destination ranges of any width, the connection (parallel or full) and the bit on which an edge is detected. Its destination is a net, whose drivers inside the cell are resolved on a private node of the strength network and published as one driver, or a variable's port. The scalar, single-functional-writer and duplicate-binding rules above give way to these. `net-delay` rows give a net, its three selected delays, the private net that its drivers drive instead, and the relay that publishes that net's resolved value bit by bit through consecutive origins on the net, which the kernel delays (O13). A path whose destination has a delay publishes onto that private net. The verifier checks that parallel rows have equal widths, that ranges lie within their slots, that terminals belong to the instance, the destination kinds, that an edge-sensitive parallel row has a one-bit destination, and that a net with a delay is a whole physical net that no strength edge joins, whose only process drivers are its relay's origins: since P6 M5 step 5 a network joins the private net instead (O16), and a `trireg` with a delay runs since its step 1. M1 is implemented ([record](../notes/p6-module-paths-execution.md), 2026-12-06). Since 2026-12-25 (approved the same day, O13) the net can be an array: its private net has the same dimensions, and the relay publishes element by element, each from its least significant bit. A member of a structure net (3.5) is a slot with a row of its own. No SIR v1 grammar is frozen by this addition.

  P6 M4 (approved 2026-12-06, [proposal](../notes/p6-negative-limits-proposal.md) section 7): with `--negative-timing-checks=on`, a `timing-check` row names the delayed signal of each terminal that has one, carries the adjusted limits, and gains `referenceDelay` and `dataDelay`, the delays of its two terminals in ticks, from which a report gives the original times and limit. The two are optional fields, 0 when absent, and the text form shows them as `delays=(r,d)` when either is not 0. A terminal whose bits have different delays has the smallest of them; `$width` and `$period` have two equal delays, and the skew checks none. A delayed signal with a delay is ordinary SIR: for each delay of a net's bits, a private variable that a `comb` process writes with `nba.delay`, and a `cont` copy to a private net, the delayed signal, that takes each bit from its variable, or from the original when its delay is 0. The verifier checks that a terminal names its declaration's storage or, except in the skew checks, a delayed signal of it (a net of the instance with the type of that storage); that a delay other than 0 comes with a delayed signal; that `$width` and `$period` have equal delays; and that the delays do not pass the largest time. Implemented in P6 M4 ([record](../notes/p6-negative-limits-execution.md)). No SIR v1 grammar is frozen by this addition. Since P6 M6 step 2b the kernel solves O14, and the rows carry what the solve needs instead of its results (the M6 step 2b paragraph below).

  P6 M2 (approved 2026-12-06, [proposal](../notes/p6-pulse-control-proposal.md) section 7): a `module-path` row gains optional pulse fields: `pulseLimits` (percentages or ticks) with `pulseReject` and `pulseError`, the percentages 100 and 100 when absent, shown as ` pulse=(r%,e%)` or ` pulse=(r,e)` when not the default; and `onDetect` and `showCancelled`, false when absent, shown as ` on-detect` and ` showcancelled`. The front folds the options of CLI.md into them. The verifier checks that percentages are at most 100, that the error limit is not below the reject limit, that ticks do not pass the largest time, and that the rows of one destination bit agree on both flags. Implemented in P6 M2 ([record](../notes/p6-pulse-control-execution.md)). No SIR v1 grammar is frozen by this addition.

  P6 M7 (approved 2026-12-06, [proposal](../notes/p6-vpi-delays-proposal.md) section 6): with reflection on (a VPI library or a DPI context import), each path declaration of each instance has a reflection row: its instance and position, the connection, its polarity and data polarity, whether it is `ifnone`, and its input, output and data terminals, each a declaration with the bits written, or an expression. Each `module-path` row gains an optional field naming that row, and each `timing-check` row optional limits and terminals as written, beside those the run uses. Without reflection neither exists, so SIR without a VPI library is as before. The verifier checks that a `module-path` row's declaration row is in the same instance and that its terminals lie in the declaration's, that sources are input or inout ports and destinations output or inout ports, that a data source belongs to an edge-sensitive path, and that a check's terminals as written name its events' declarations and its notifier. Implemented in M7 step 1 (2026-12-06): the text form is `path-declaration !qN inst=… inputs=(…) outputs=(…) polarity=+|-|? [data=… data-polarity=…] [full] [edge=…] [ifnone|conditional] ; loc`, with ` declaration=!qN` on `module-path` and ` written=(a,b) written-reference=… [written-data=…] [written-notifier=…]` on `timing-check`; SIR v1 has the records `pathDeclaration`, `writtenTerminal` and `writtenTimingCheck` and the optional fields `pathDeclarations`, `declaration` and `written`, in the reviewed contract. Step 4 (2026-12-06) added the optional field `solved` of `writtenTimingCheck`, written ` written-solved`, which marked the checks whose limits VPI could not write because the front had solved O14 for them; P6 M6 step 2b removed it, as the kernel now solves O14 again for such a write.

  P6 M6 (approved 2026-12-06, [proposal](../notes/p6-sdf-proposal.md) section 11): a design that calls `$sdf_annotate` has reflection on, as with a VPI library, so that the rows of M7 exist. Each condition of a path declaration and of a timing check event, timestamp or timecheck condition gains an optional expression tree beside the subroutine that evaluates it: operators, signals with their bits, and constants, which the kernel compares with SDF conditions (UNSPECIFIED_BEHAVIOR.md O17). In such a design, gates that drive a module output take their delays from a kernel table instead of constants, and input ports with no driver inside are lowered as load points: a private inside net with a relay from the outside net, as M1 lowers delayed nets. The fields are optional, so SIR without `$sdf_annotate` is as before. Step 1 (implemented 2026-12-06): `$sdf_annotate` is a `syscall` whose operands after the name are the scope instance, the member that `--mintypmax` chooses (0, 1 or 2 for minimum, typical and maximum), the percentages of `--pulse-reject` and `--pulse-error`, all constants, and the six strings of 32.9, empty when absent; `writtenTerminal` gains `name`, `msb` and `lsb` (the declaration's name and the declared indices of the bits it names); `modulePath` gains `input` and `output` (the terminals of its declaration that the row pairs); `pathDeclaration` gains `condition`; `writtenTimingCheck` gains `referenceCondition`, `dataCondition`, `timestampCondition` and `timecheckCondition`, written from step 2. A condition is a list of `conditionNode` in prefix order (`kind`, `op`, `operands`, and for a signal `name`, `select`, `msb` and `lsb`, for a constant `value` and `known`); an empty list with a condition means one that SDF's syntax cannot write. The front keeps them only when the design calls `$sdf_annotate`. The gates and load points wait for steps 3 and 4.

  P6 M6 step 2b (approved 2026-12-06, [proposal](../notes/p6-sdf-proposal.md) section 7): the kernel solves O14, at the start of the run and again when VPI or SDF writes a limit, so the rows carry what the solve needs instead of its results, and this replaces the delays, the adjusted limits and the delayed terminals of the M4 paragraph above. With `--negative-timing-checks=on` and timing checks on, each net or variable that a terminal of a `$setuphold` or `$recrem` of an instance names has one `delay-line !lN` row, whose queue and delayed signal have four states also when a variable has two (approved 2026-12-28): the instance, the original net, and four private slots. The queue is a variable of the net's type that a `comb` process, run by the original's changes, writes bit by bit with `nba.delay` after the bit's delay when its mask bit is 1; the delays are a two-state variable of 64 bits per bit, bit *b*'s delay in ticks at bits 64*b* to 64*b*+63; the mask is a two-state variable of one bit per bit, 1 where the bit goes through its queue; and the delayed signal is a net that a `cont` process makes by taking each bit from the queue where the mask has 1 and from the original elsewhere. Only the kernel writes the delays and the mask. A `timing-check` row keeps its terminals on their declarations' storage and its limits as written; every check but the skew checks names the line of each terminal's net, if it has one (`referenceLine` and `dataLine`; `$width` and `$period` only the first), and then the source positions of its limits (`limitLocs`, one per limit), where the solve's warnings point. An explicit delayed net (31.9.4) of a net with a line is the line's delayed signal while some bit of the mask is 1, and the original otherwise, so that a design whose delays are all 0 gives the same deltas as before. `referenceDelay`, `dataDelay` and `writtenTimingCheck.solved` are removed. The text form adds ` lines=(!lA,!lB)` (with `-` for none) and ` limit-at=(L:C,L:C)` to a `timing-check` row with a line, and the rows `delay-line !lN inst=… original=%sA queue=%sB delays=%sC mask=%sD delayed=%sE ; loc`. The verifier checks that a line's slots are whole slots with these types, its original and delayed signal being nets and the others variables; that the four slots the line adds are of its instance, while its original, the storage of its terminal's net, may be of another instance, as a terminal's may, when a port shares the net of its connection (23.3.3; amended 2026-12-14, #234); that a terminal names its declaration's storage; that a check's line is that of its terminal's net and no skew check has one; that a `$setuphold` or `$recrem` with one line has both, and a check of one signal no data line; that the limit positions are there exactly when a line is; and that a limit below 0 is that of a `$setuphold` or `$recrem` with lines, or the start offset of `$nochange`. SIR v1 has the record `delayLine` and the optional fields `delayLines`, `referenceLine`, `dataLine` and `limitLocs`, in the reviewed contract. Implemented 2026-12-06 ([record](../notes/p6-sdf-execution.md)).

  P6 M6 step 3 (approved 2026-12-06, [proposal](../notes/p6-sdf-proposal.md) sections 6 and 11): in a design that calls `$sdf_annotate`, each gate, MOS switch, UDP and `tranif` or `rtranif` instance has a table, a private two-state variable `<gate>.$delays` of 195 bits: its rise, fall and turn-off delays in ticks, 65 bits each at bits 0, 65 and 130, a delay of 2^64 being one past the largest time, as in section 1. Pulls, `tran` and `rtran`, which take no delay, have none. The instance's static initialization writes the delays as written into the table when one of them is not 0; a gate written without a delay has three 0s. The gate's process reads the table with `load` and `partsel` where it took constant delays, and the table's changes run nothing; so a gate written without a delay writes with `drive.delay`, `strength.drive.delay` or `strength.edge.delay` too, and a `tranif` takes the first two delays as its turn-on and turn-off delays. Each table has one `gate-delay !gN` row: the gate's name (empty for a gate without one), its primitive (a UDP's name for a UDP), the instance, the process, the table, `delayed` when the gate is written with a delay, and `drives`, the ports that the gate's outputs are, each as (instance, port, msb, lsb): an output or inout port whose net an output terminal is, whole or by a constant select, and, up through each port's connection while that is a net or a constant select of one of the same width, the ports above whose nets the connection is. While a row is not `delayed` and the kernel has not written its table, the delayed writes of its process take effect at once, as `store`, `strength.drive` and `strength.edge` do, so that the gate keeps the deltas of a gate without a delay; once the table is written, they take its delays, an annotated 0 acting as a written `#0`. Only the kernel writes a table after the static initialization. These processes stay in tier 1, as generated code has no delayed writes. The text form adds the rows `gate-delay !gN "name" "primitive" inst=I process=P table=%sT`, then ` delayed` and one ` drives=(I,"port",M:L)` per port when there are any, and ` ; loc`. The verifier checks that a row has a source location and a primitive; that its process is a `cont` process of its instance, with no other row, and has a delayed write; that its table is its own, a whole two-state variable of its instance holding three delays; and that each drive names an instance and a port. SIR v1 has the records `gateDelay` and `gateDrive` and the optional field `gateDelays`, in the reviewed contract. Implemented 2026-12-06 ([record](../notes/p6-sdf-execution.md)).

  P6 M6 step 4 (approved 2026-12-06, [proposal](../notes/p6-sdf-proposal.md) section 8): in a design that calls `$sdf_annotate`, an input port of an instance whose net inside is a whole `wire` or `tri` net, not an array, connected to a whole net outside of the same shape that is not a `uwire`, is not merged with the net outside. If something inside drives the net inside, at any depth (a continuous assignment, a gate or pull, a switch, an alias, a port out of an instance, or such a port inside whose own net is driven so), the port joins the net outside by identity edges as a collapsed port does, and a force on either net shows as in a design without the call (SCHEDULER_SPEC.md 14.4). Otherwise each of its bits is a load point: its carrier becomes a relay, a `cont` process with one `strength.load` of the bit outside all load points (the root) and one `strength.drive` of the bit inside, under a strength trigger on the root. Each bit outside the load points that has load points on it has one `interconnect-net !cN` row: the bit, and the names that meet it, each as (instance, name, declared index, direction): the nets declared in an instance, with direction none, and the ports of instances, with input, output or inout. Each load point has one `load-point !lN` row: the instance, the port and the bit's declared index; the bit inside (`load`); the interconnect net (`net`); the relay and its strength origin for that bit; the load point that encloses it, if any (`parent`); the pulse limits of `--pulse-reject` and `--pulse-error`, and the `on-detect` and `showcancelled` setting of the design's options. The kernel takes each load point as a module path row from the root to the origin, after the rows of `module-path`, with delays 0, and publishes the relay's value at once until a delay is written to it or to an enclosing load point; a load point takes the delays written to the nearest enclosing load point until it is written itself, and its own delays count from the root. The text form adds the rows `interconnect-net !cN <bit>` with ` net=(I,"name",N)`, ` input=…`, ` output=…` or ` inout=…` for each name, and `load-point !lN inst=I "port"[N] load=<bit> net=!cN relay=@P origin=!dO`, then ` parent=!lM` when there is one, ` reject=R% error=E%`, ` ondetect`, ` showcancelled` and ` ; loc`. The verifier checks that an interconnect net's bit is one bit of a four-state net, and its names those of instances; that a load point has a source location, an instance and a port; that its load is one bit of a `wire` or `tri` net, of no other row; that its interconnect net exists, reads another net, and names its port as an input with its index; that its relay is a `cont` process that owns its origin, of no other row; that its parent comes before it, on the same net; and that its limits are percentages with the error limit at least the reject limit. SIR v1 has the records `interconnectNet`, `interconnectName` and `loadPoint` and the optional fields `interconnectNets` and `loadPoints`, in the reviewed contract. Implemented 2026-12-06 ([record](../notes/p6-sdf-execution.md)).

  P6 M6 step 5 (2026-12-06, the proposal's section 8, several sources): the relays leave. A load point's carrier is emptied as a joined port's is (a process with only `ret`), and each row's strength origin has the new kind `load`, with no owner; the kernel drives it. Whenever the root's component resolves, or a force or deposit reaches it, the kernel publishes on each row the root's value, or, for a row of a source, the resolution of its `drivers` by the root's net kind (the root's forced or deposited value when it has one). An interconnect net counts its `sources`: the instances of its output and inout ports, an instance with another inside it standing for that one. On a net with two or more sources, or with one and drivers behind none, whose root is a node that no strength edge joins, of a `wire` or `tri` net driven only by processes, each load bit has one row for each source with a driver on the root, in the order of the net's names, whose `drivers` are the root's origins made inside that source (each behind the innermost source around the process that makes its value: the origin's owner, or the writer of the driver slot that a resolving process reads), and one more row for the drivers behind no source (`source` rest), each row with a `load` origin of its own on the bit. An enclosing row is the parent of the row of the same source. Any other bit has one row, of the whole net. The `load-point` row loses `relay` and gains `source` (an index of its net's names, or whole or rest) and `drivers`; the text form writes ` origin=!dO`, then ` source=K` or ` source=rest` and ` drivers=!dA,!dB…` for a row of a source, and `interconnect-net` ends with ` sources=N`. The verifier now checks that a row's origin is a `load` origin of its load bit, of no other row; that a whole row has no drivers and another names an output or inout port of its net, or is the rest; that its drivers are origins of the root that are not `load` ones, of no other row of the bit; that a parent has the same source; that a bit has one whole row, or rows of distinct sources, each with drivers, on a net with two or more sources or with one and two rows, whose root no strength edge joins; and that each `load` origin has no owner and belongs to a row. SIR v1's `StrengthOriginKind` gains `Load`, `loadPoint` loses `relay` and gains `source` and `drivers`, and `interconnectNet` gains `sources`, in the reviewed contract.

  P6 M8 step 2 (approved 2026-12-06, [proposal](../notes/p6-acceptance-proposal.md) section 4): a load point's connection may also be a constant bit-select or part-select of a net outside, of the port's width, whose net is not a `uwire` and has no delay of its own; each bit of the port is a load point whose root is that bit outside (in the front, `Lowerer::mergePorts`, then `Lowerer::connectPartialNetPorts` and `Lowerer::makeLoadPoints`, as for a whole net). A select whose index is not constant, a concatenation, and a port with a driver inside stay as before. The names of an interconnect net include those of the bits that ports not collapsed join to it, at any depth (an output port on a select). A bit's root may be joined to other nodes by identity edges: a row of a source then publishes drivers on any node that identity edges join to the root, at any distance, provided those nodes are all of `wire` or `tri` nets and meet no other edge; they are one net. A strength component is not a net: it may hold several bits of one vector, so the drivers of another bit are none of this net's, even when a cell reads one bit and drives another. The verifier checks this in place of a root that no strength edge joins, and the kernel's `Scheduler::configureLoadPoints` refuses rows apart otherwise. SIR v1's records are unchanged. Implemented 2026-12-06 ([record](../notes/p6-acceptance-execution.md)), and corrected the same day: the first implementation took the root's whole component.

  P7 (approved 2026-12-15, #220 and #221; UNSPECIFIED_BEHAVIOR.md O17): in a design that calls `$sdf_annotate`, an inout port whose net inside is a whole `wire` or `tri` net, not an array, connected to a whole net outside of the same type that is not a `uwire` and has no delay of its own, is lowered as such an input port is (`Lowerer::mergePorts`, `Lowerer::lowerPorts`): a driver inside joins it to the net outside as before, and otherwise each of its bits is a load point, whose port the interconnect net names as an inout. The verifier accepts a load point's port named as an input or an inout. A load point no longer takes the delays of the one around it until it is written itself: `Scheduler::writeLoadPoint` writes the one load point, `Scheduler::loadPointsInside` gives the load points just inside it, and SDF annotation writes an item to each load point inside the one it names, each from its own values. A row's delays count from the change of the value it publishes (`Scheduler::publishLoadPoints` sets its path's source event then), not from the root's last change, which a row of a source need not follow. SIR v1's records are unchanged.
  Amended 2026-12-28 (approved, #450; SCHEDULER_SPEC.md 14.4): a force on the net of a load point stands between the root and the load points inside that one. While it lasts, they publish its value, each after its own delays (`Scheduler::publishLoadPoint`). A port whose two nets are one net that a `force` statement names, an inout port or one with a driver inside, is joined to the net outside and is no load point.
  P5 V7e (approved 2026-12-24, [proposal](../notes/vpi-running-objects-proposal.md)): the option `--vpi-delays` gives a design load points as a call of `$sdf_annotate` does, and since V8d the tables of gate delays too. The nets that a port of several names is made of (23.2.2.1) are ports in the names of an interconnect net too, so a whole net among them is a load point under its own name (`Lowerer::finishLoadPoints`). A net inside that a port below has made one net with a net of another kind has that kind (23.3.3.7), so its port is no load point and joins the net outside as if something inside drove it (`Lowerer::connectPartialNetPorts`, #373). Amended 2026-12-28 under the maintainer's standing approval (#450, #458): this holds for each bit, so the kind may also come from a port of a part of the net inside, through any number of ports. Where a force keeps such a port apart (SCHEDULER_SPEC.md 14.4), it stays apart as in a design without load points, and carries the value one way.

  P5 V8d (approved 2026-12-25, [proposal](../notes/vpi-values-proposal.md)), delays with min:typ:max: a design runs with one of the three values of a `min:typ:max`, and VPI can ask for the others (38.10). With reflection on, `delayMember` tells which one the design runs with: -1, 0 or 1 for minimum, typical and maximum, 0 when absent, shown as a line `delays min` or `delays max`. A record `delayChoice` holds `min`, `typ` and `max` in ticks, shown `min:typ:max`. These optional fields hold them, only where one of the delays has three values that differ, so that a design without `min:typ:max` is as before:

  | Field | Content | Text form |
  | --- | --- | --- |
  | `delays` of a row of the object model | The delays of a primitive, a net, an assignment or a delay control | ` delays=(a:b:c,…)` |
  | `delays` and `limits` of a path declaration | Its delays; the reject and the error limit of the `PATHPULSE$` that it takes | ` delays=(…) limits=(…)` |
  | `choices` of a timing check as written | Its limits | ` written-choices=(…)` |

  A path declaration, a timing check as written and a gate delay also name their row in the object model (`object`, shown ` object=N`), which the kernel gives its handle. The verifier checks that this row has the right type (`vpiModPath`, `vpiTchk`, a primitive), that no two gates share one, that the numbers of delays and limits are those that the object can have, and that the selected values are those of the `module-path` and `timing-check` rows. One function, `Lowerer::delayMember`, finds the three values of an expression.

- Constants of reals (`real` is a 64-bit and `shortreal` a 32-bit IEEE 754 value) and strings (sequences of bytes) can be placed too (amendment of M3b).
- Constants containing x and z (`'x`, `8'b1z0x` and so on) can be represented. x and z used as values are distinguished from x, z and ? as comparison masks (5.2).

## 7. Processes

### 7.1 Kinds

| Kind | Source construct | Starting rule (SCHEDULER_SPEC.md) |
| --- | --- | --- |
| `cont` | Continuous assignments (including the implicit ones of ports), built-in gates, UDP instances (approved 2026-10-17) | When an operand of the right side changes. Once at time 0 (5, 6.1, 12) |
| `comb` | `always_comb` | Once at time 0, and on changes of the implicit sensitivity (6.2, 6.3) |
| `latch` | `always_latch` | The same as `comb`; distinguished as a latch |
| `comb-at` | `always @*` or `always_ff @*` with a statement that never waits (any other `@*` is a `wait.event` on what its statement reads, SCHEDULER_SPEC 9.2) | Not started at time 0, except with `--state=2` (SCHEDULER_SPEC 6.1). Sensitivity by the rules of 9.2 |
| `ff` | `always_ff` | Waits for an edge. The restrictions of 9.2.2.4 (no other process writes, exactly one event control) apply |
| `ff-plain` | An ordinary `always` that starts with only an edge wait and has no other wait. Excluded if it calls a task that may wait (then `general`) | Waits for an edge. The restrictions of 9.2.2.4 do not apply (ordinary `always` has none; 9.2.2.1) |
| `initial`, `final` | `initial`, `final` | 6.2 |
| `general` | Other `always`, statements in fork | General processes |
| `postponed` (approved 2026-10-17) | One per `$strobe`, `$monitor`, `$fstrobe` or `$fmonitor` statement. Its body evaluates the arguments and prints (the same syscall as `$display`). Contains no wait | Runs only in the Postponed region (SCHEDULER_SPEC.md 2.1). `strobe @P` schedules P to run once in the Postponed region of the present time slot. However many times it runs at one time, it prints that many times (checked: 21.2.2). `monitor @P` replaces the active monitor with P (checked: 21.2.3); P runs once in the Postponed region of the time it was called, then once in the Postponed region of each time slot in which a slot read by its arguments changed. **With a descriptor (`$fstrobe`, `$fmonitor`; added 2026-10-20, approved):** `strobe @P, d` and `monitor @P, d` take the value of d when they run, and what P prints goes to the files d names then, not to standard output. `monitor @P, d` adds a file monitor and replaces none; `$fclose` takes the files it closes out of the pending runs and the file monitors (SYSTEM_TASKS.md 6.2) |
| `override` (approved 2026-10-17) | One per procedural `assign` or `force` statement. Computes the right side and writes the left side with `store.override` | Starts with `override.start` and stops with `override.stop`. In between, like cont, it starts on changes of what the right side reads (SCHEDULER_SPEC.md 14; 5.6) |
| `static-init` (approved 2026-10-16) | Initial values in declarations of static variables (module variables, static variables inside procedural blocks and subroutines; static properties of classes, also of each specialization of a parameterized class, UNSPECIFIED_BEHAVIOR J5) | Runs exactly once at time 0, before any other process starts (step 1 of SCHEDULER_SPEC.md 6.1) |

- **Form of `static-init` (approved 2026-10-16):** one per instance, named `<hierarchical name of the instance>.$static`. Its body is a sequence of instructions that evaluate initial-value expressions and write slots, covering the static variables with initial values in declaration order within the scope (SCHEDULER_SPEC.md 3). It contains no wait instruction. Tiers run every `static-init` in the order of SIR's process numbers, on the spot without scheduling them as events, and start the other processes after they finish. Nothing is waiting yet, so no process is woken by these writes. static variables with no initial value keep the default value of their area (VALUE_SEMANTICS.md 1.4).
- **`static-init` of packages and compilation units (approved 2026-10-16):** packages and compilation units also get one `static-init` each if they have variables with initial values, named `<package name>::$static` and `$unit::$static`. They are placed in source order, before the `static-init` of instances (rule of this document). The standard only says that initial values of static variables are set "before any initial or always starts" (checked: 6.8, 10.5), and does not set the order between variables. A package must be compiled before the scopes that import it (checked: 26.3), so in source order, variables of another package read by a package's initial-value expressions already have their initial values.
  - Compilation units are one per file, as slang's default (slang splits by file when `--single-unit` is not given; whether to add an option to CLI.md is decided together with an amendment of CLI.md). When there are two or more compilation units, from the second on they are numbered, as `$unit#2` (the names are only for diagnostics, the name table and reflection). The rows of reflection name what a unit declares, at any depth, by the name of the unit, `::` and its path, as `$unit#2::f.x`, so that two units never share a row (2026-12-24).
  - A package cannot contain nets with implicit continuous assignments (checked: 26.2). Package nets start from the default initial value (VALUE_SEMANTICS.md 1.4) and, like other nets, are driven by continuous assignments of modules and the like.
- Sensitivity information (slot, bit range, kind of edge, `iff` expression) is held in the process table. The implicit sensitivity of `comb`, `latch` and `comb-at` is computed by the rules of the standard when SIR is made.
- To implement SCHEDULER_SPEC.md 15.3 and 15.4, a procedure or fork process whose outermost named block is a disable target also has an optional numeric `outermostScope` association. Leading timing controls do not introduce another scope. This association persists after a block activation ends: applying `disable.scope` to that number discards only the process's unconfirmed deferred assertion calls, including final calls, even when no activation remains to unwind. It preserves unique and priority reports and already confirmed calls. An inner named block is not associated this way. The verifier requires an in-range scope number and a matching `scope.enter` in the process body.
- Synthetic net-resolution processes carry `netResolver`, independently of
  the instance declaring the net. They are top-level `cont` processes. Startup
  is Active; subsequent driver changes wake resolution in the changing
  evaluation set, as required by the approved program amendment (24.3.2).
  This tag does not change an ordinary user process's thread set. The current
  partial format-0 dump omits it; the future complete format must preserve it.
- Telling `ff` from `ff-plain` by whether `always_ff` was written is to apply the restrictions of the standard to exactly the right range. Optimization (static islands) may treat `ff-plain` the same as `ff`.
- Whether a called task's body has a wait is decided when SIR is made, by examining the task's body. Functions contain no waits, so function calls do not affect the kind.
- Candidates for static islands (among `cont`, `comb`, `latch`, `ff` and `ff-plain`, those with no delays, no event controls in the middle and no calls with side effects) are decided by analysis. A top-level `comb-at` may also be a candidate under the conditions of CODEGEN_SPEC. It does not run at time zero, except with `--state=2` (SCHEDULER_SPEC 6.1; amended 2026-12-23, approved). SIR does not flag candidates (they are held separately as results of analysis).

**Typed implicit containers (approved 2026-11-06):** the process table also carries
`implicitContainers`, each naming one static scalar container slot and its exact
type-table row. These whole-value dependencies are separate from ordinary trigger
ranges and expression watches; a binding must not also have a token-word trigger.
Only top-level comb/latch/comb-at/cont processes and integral-element dynamic
arrays/queues are admitted. Verify kind, slot, type, shape and uniqueness before
runtime allocation. Format 0 prints these as `implicit-container=%sN:!tT` and
preserves dumps without the metadata. Selection, exclusions and execution follow
the [approved contract](../notes/implicit-container-observers-proposal.md#1-first-executable-subset).

**Two-state parts (approved 2026-12-26 under the maintainer's standing approval; #384):** a
trigger of a `comb` or `latch` process may carry `twoState`. Its range is then a
part of two states in a four-state slot: x and z of the range read as 0, and only
a change of what is read wakes the process (SCHEDULER_SPEC.md 6.3). The trigger
has no edge, guard or watch. Format 0 prints `any(%s0[3:0] two-state)`. Format 1
writes the field only when it is set, so that other designs keep their text.

**Triggered states (added 2026-12-28 under the maintainer's standing approval; #463):** a
trigger of a `comb`, `latch`, `comb-at` or `cont` process may carry `triggered`.
Its range is then of an event variable, or of elements of an array of events,
whose `triggered` the process reads (15.5.3). An assignment to the range wakes the
process, as without the field, and so does each trigger of an event that the range
holds when the process begins to wait. A null event has none. The trigger has no
edge, guard or watch, and the process no strength triggers. Format 0 prints
`any(%s0 triggered)`. Format 1 writes the field only when it is set.

### 7.2 Wait instructions and basic blocks

- A sequence of procedural statements becomes a sequence of basic blocks cut at the points of waits. A wait instruction ends a basic block and points to the basic block that continues after the wait (the continuation block). Continuation blocks have no arguments (5.1).
- Wait instructions (the amendment of M3b made the destinations and `iff` clear):

| Instruction | Meaning |
| --- | --- |
| `wait.delay d, cont` | A wait for time. d is a value in steps of the whole design's time precision (SCHEDULER_SPEC.md 1), of any width (1). If d has x or z bits, 0; if negative, a large unsigned value (8 of the same); 2^64 or more, past the largest time |
| `wait.event events, cont` | An event control (with edges, `iff` and `or`). Fixed signals are slot subscriptions; compound expressions are monitor records |
| `wait.cond condition function, cont` | `wait (expr)`. The expression is represented by a function that receives the frame of the waiting process. If true, it proceeds without waiting |
| `wait.named slot, cont` | Waits for a named event (`@ev`) |
| `wait.order events, done, failed` | `wait_order` (P16 M2, approved 2026-12-19). One or more operands of type `event`, taken when the instruction runs. Goes to `done` when they trigger in order and to `failed` otherwise (SCHEDULER_SPEC.md 9.4). Neither block has arguments |
| `fork children, kind of join, cont` | Makes child processes (7.5). Acts as a wait for `join` and `join_any`, and proceeds to the continuation at once for `join_none` |
| `wait.fork cont` | Waits until all direct children have ended |
| `wait.dpi "$dpi.call", name, signature, actuals..., scope, continuation` | Call a context imported task in a design with a waiting task export. The signature starts with `T`. The scope and arguments follow the existing DPI call encoding. The argument-free continuation runs after normal return and copy-out. |
| `call.task subroutine, args..., cont` | Calls a task that may wait (8). When the task returns, proceeds to the continuation |

For example, this procedure becomes three basic blocks, cut at its two waits:

```systemverilog
initial begin
  a = 1;
  #5;
  b = 2;
  @(posedge clk);
  c = 3;
end
```

```mermaid
flowchart LR
    b0["bb0<br/>a = 1<br/>wait.delay d, bb1<br/>d: the delay of 5 units, in steps"]
    b1["bb1<br/>b = 2<br/>wait.event posedge clk, bb2"]
    b2["bb2<br/>c = 3<br/>the process ends"]
    b0 -->|"after the delay"| b1 -->|"on the edge"| b2
```

- **`iff`:** each event of `wait.event` can have an `iff` condition. The condition is represented by a function with no waits (placed in the subroutine table) that receives the frame of the waiting process, and it is evaluated **only when that event occurs** (checked: 9.4.2.3). Rewriting it as a loop that "waits, then checks the condition and waits again if false" would check the condition also when another event listed with `or` occurs, which is wrong.
- **Named event items:** a `wait.event` slot operand of event type denotes one named-event object and may have its own `iff` guard. It has no edge or packed range. Slot subscriptions, expression watches and named-event items register in one kernel generation. A false guard retains its item; the first satisfied item invalidates all other items. Preserve the compact `wait.named` spelling for a single unguarded named event. Guard-local writes and event triggers follow the existing callback rules in RUNTIME_ABI 5.
- **Expression items (added 2026-10-18, approved):** an event of `wait.event` is either a slot range or an expression item. An expression item is represented by a function returning the value of the event's expression (placed in the subroutine table, kind `watch`), an integral value, a string or a virtual interface (strings added 2026-12-25, virtual interfaces 2026-12-27, approved). This function receives the frame of the waiting process, contains no waits, and writes no variables or nets (as `iff` conditions). It takes an edge as an operand and can be followed by `iff`. In text it is written `wait.event posedge @E iff @G, bb2`. Tiers make it a monitor record whose dependencies are the slots and events the function reads. The previous value compared against is the value when the wait started, and edges are decided on the least significant bit of the value (SCHEDULER_SPEC.md 9.1, 9.5). Fixed signals (including elements, bits, ranges and members at constant positions) are expressed as slot ranges as before.
- **Converting delays:** constant delays are converted by `front` from the time unit of where they are written to steps of the precision, with rounding (SCHEDULER_SPEC.md 1). For delays that are not constant, `front` places conversion instructions (real multiplication and rounding, or integer multiplication) before the wait.
- `disable name`, `disable fork` and event triggers (`->`, `->>`) are ordinary instructions, not waits.
- **Blocks that are targets of disable (approved 2026-10-17):** named blocks that are targets of disable are numbered, with `scope.enter #n, exit block` at the entry and `scope.leave #n` at the exit. front also places `scope.leave` on the other ways out of the block (break, continue, return, a disable of an outer block).
  - `disable.scope #n`: ends the present activity of every process in the block with that number. Each process discards the task calls made within the activity (without copying back output and inout), ends the child processes forked within the activity, drops its wait, and continues from the exit block (SCHEDULER_SPEC.md 10.4, 10.7). If the process that ran the disable is within the activity, it goes to the exit on the spot.
  - `disable.task @T`: ends every call of task T in the same way, each continuing after the statement that called it.
  - Disabling, from inside a function, a block or task outside that function is a run-time error (SCHEDULER_SPEC.md 10.4).
  - A block that is not inside a subroutine or fork, is not disabled from outside the block, and within which no process can start (no fork, no task call, no call of a function that forks) may be expressed by a `br` to the exit as before (it means the same). Processes started within a block have to be ended by the disable (checked: 9.6.2) (condition added 2026-10-17, approved).
- **Monitor processes (approved 2026-10-17):** the body of the `postponed` process of a `monitor` compares the argument values with their previous values (frame variables of P), and prints if any differs or on the first round. Arguments `$time`, `$stime` and `$realtime` are not compared (SYSTEM_TASKS.md 4). `$monitoron` and `$monitoroff` stay syscalls, and do not affect file monitors (SYSTEM_TASKS.md 6.2). The order within Postponed is as in SYSTEM_TASKS.md 4 (monitors first, `$strobe` in the order called). When an argument of `$strobe` reads an automatic variable, it is reported as unsupported for now (P cannot read the calling process's frame). An automatic variable in `$monitor` is an error (checked: 13.3.2).

### 7.3 NBA

- `nba target, value` holds the target of the update (slot and bit range, with indices at their values when it runs) and the value. With a delay it is `nba.delay target, value, delay` (SCHEDULER_SPEC.md 5, 13).
- The right side is evaluated first and the left side's indices after (the rule of SCHEDULER_SPEC.md 13). The order of SIR's instructions follows this too.

### Aggregate delayed-NBA lowering

Implementation of the existing 7.3 and VALUE_SEMANTICS 3.13 rules: fixed
arrays and unpacked structures capture every leaf value before emitting
any delayed update. Ordinary aggregate assignment and delayed NBA use the
same typed storage traversal. Runtime prefixes of array members of
structures are retained once; remaining dimensions are copied from each
side's own left bound. Each captured leaf then uses the scalar/element
NBA delay instructions of 5.3/7.3. This introduces no new scheduling or
value choice. Blocking aggregate intra-assignment timing and aggregate
event-controlled NBAs remain unimplemented.

### 7.4 Frames

- The state of a process (automatic variables, values across waits, the resume position, the pending queues of unique, priority and deferred assertions) is placed in its frame. The layout of frames is the same whatever the tier (RUNTIME_ABI.md 4.3).
- **Table of frame variables (amendment of M3b):** each process and subroutine has a table of frame variables. Each row holds a number (`%f0` and so on), a type, and a name (the declared name for an automatic variable; empty for a value across waits made by `front`). The position within the frame is decided in table order by the rules of size and alignment of types (the rules are set in RUNTIME_ABI.md). Reads and writes are done with `fload` and `fstore`.
- Automatic variables get, with `fstore`, their default initial value or the value of their initializer each time the scope is entered (3.3). `front` places these instructions.
- A frame variable may be a fixed-size unpacked array (approved 2026-10-17). Its row holds the range of each dimension like a slot, and its elements are ordered with the rightmost dimension changing fastest (4.2). Elements are read and written by writing the frame variable as the first operand of `load.elem`, `store.elem` and `store.bits` (5.3; NBA to automatic variables is an error, checked: 10.4.2). Each time the scope is entered, every element is set to its default initial value (3.3).
- Calling a task that may wait pushes a frame per call on top of the process's frame. If that task calls another task, another is pushed. In recursion of automatic tasks, the depth is decided at run time (checked: 13.3.1, 13.3.2). The process's frame holds the head of this chain of calls (RUNTIME_ABI.md 4.3).
- Temporaries do not cross waits (5.1), so temporaries are not placed in frames.

### 7.5 fork and child processes

Amendment of M3b.

- Each executable statement of a fork is a separate row of the process table (kind `general`), holding the number of its parent process (or subroutine). The `fork` instruction holds the sequence of the child processes' numbers. Declarations are handled by the parent, not included in that sequence.
- Block item initializations of a fork are done by the parent before the `fork` instruction (checked: 9.3.2). Automatic variables of the fork block that children refer to are frame variables of the children, initialized by the `fork` instruction with the parent's values.
- A child inherits its parent's thread set (active or reactive).
- **Implementation status (2026-10-24):** fork declarations now use the existing parent/lifetime rules: shared static slots initialize before time zero and uncaptured automatic declarations initialize in the parent on entry. A declaration-only fork emits no wait or child. [Original execution evidence](../notes/fork-local-declarations.md) covers the source path. Automatic variables of the fork block or enclosing activation read/written by children remain unsupported (CLI.md 5); the planned capture form above is not enabled. Shared identity and retention beyond the parent's return still need the detailed frame contract (6.21). P1_SCOPE advances that required work without defining its missing details.

### 7.6 Program execution (approved 2026-10-23)

A named program has instance kind `program`; packages and compilation units
still contain anonymous-program declarations without an additional instance.
Program initial procedures and continuous assignments use the reactive set.
For an implicit input connection from a design instance into a program,
the design instance owns the assignment. Its input value propagates in the
active set before a program initial procedure awakened in Reactive reads
it, including after a design NBA. For an implicit output assignment driven
by the program, the program owns the assignment in the reactive set. Apply
the direction rule to scalar, selected and aggregate values. Collapsed net
connections preserve their shared identity and the resolver's region.
This refines the program-port rule of the fixed-array port contract (4.9.6,
23.3.3, 24.3.2).
Dynamic subroutine calls and forks inherit their caller's thread set and
originating program. Static initialization remains before process execution.
The kernel counts each program's root initial procedures and owns completion,
descendant termination and `$exit`; tier adapters supply instance/process
metadata. An initial process that describes a concurrent property (5.12)
is no initial procedure: it is reactive, belongs to no thread of the
program, and the end of the program does not wait for it (24.3, 2026-12-27). See the approved amendment for 24.3, 24.3.1, 24.3.2, 24.6 and 24.7.


Implementation status (2026-10-23): `program` instance rows select reactive
root execution. The kernel registers root initials separately from fork
children and owns dynamic origin, completion and `$exit`. The
[program matrix](../../tools/gen_program_execution_matrix.py) checks these
rules across scopes, placements, entries and widths.

**Checkers (P16 M4, approved 2026-12-24).** A checker instance has instance kind
`checker`, below the instance that holds it, with its own variables, functions
and processes. All its processes and those they start use the reactive set
(17.7.3), its continuous assignments and the assignment of each output argument
included. They have no originating program and take no part in its completion.
The deferred assertions that are items of a checker belong to the nearest
instance around it that is not a checker (17.3). Checkers have no code points
and no foreign objects.

The free variables of a checker instance that take new values during the run
(17.7.2) are given by `syscall "$checker.free"`, alone in a static `initial`
process of the instance, as `$assert.property` is. Its operands are slot
operands, each naming whole elements of an integral variable, and then the
`u2<32>` constants of the assertion sites of the instance's assume set, which
may be empty. Each site is that of an `assume` or `queued assume` property. The
runtime writes these elements; no process does.

### 7.7 The process class (approved 2026-12-02)

As the [process-class proposal](../notes/p5-process-class-proposal.md) gives it (SCHEDULER_SPEC 10.6), `std::process` is a class descriptor with no fields that only the runtime constructs, and its built-in methods are these instructions, added to format 1 by the rule of section 1 (`process.suspend`, `process.suspend.other` and `process.resume` on 2026-12-27, approved):

| Instruction | Operands and result |
| --- | --- |
| `process.self` | none; result: a handle of the process class, of the process that runs, or null outside a process |
| `process.status` | handle; result `s2<32>`: FINISHED 0, RUNNING 1, WAITING 2, SUSPENDED 3, KILLED 4, the positions in the standard's enumeration |
| `process.kill` | handle; ends the process and its descendants |
| `process.await` | handle, continuation block; a wait until the process ends |
| `process.randstate` | handle; result `string`: the state of its generator |
| `process.randstate.set` | handle, `string`; sets the state from such a string |
| `process.srandom` | handle, an integral seed; sets the state from the seed's low 32 bits |
| `process.suspend` | handle, continuation block; suspends the process. A wait: when it is the process that runs, that one goes on at the block when it is resumed |
| `process.suspend.other` | handle; the same in a body that cannot wait (a function, or a process of a kind that section 10, rule 5 names), where suspending the process that runs is a run-time error |
| `process.resume` | handle; resumes the process |

A null handle is a run-time error (UNSPECIFIED_BEHAVIOR J2). The verifier checks that each handle operand has the process class and the result types. Bodies with these instructions stay on tier 1.

### 7.8 Semaphores and mailboxes (approved 2026-12-02)

As the [semaphore and mailbox proposal](../notes/p5-semaphore-mailbox-proposal.md) gives it (15.3, 15.4; SCHEDULER_SPEC 10.7), `std::semaphore` and each `std::mailbox #(T)` are built-in class descriptors constructed through their `new`; a mailbox has one field, a queue of `T` holding its messages, which `front` changes with the queue instructions. When `T` is an unpacked structure, it has a field for each queue that a queue of `T` has (section 4.2). A fixed-size array, as `T` or as a member of it, is one row of its queue (approved 2026-12-28); one that no row holds, such as an array of strings, of structures or of containers, stays unsupported. These instructions, added to format 1 by the rule of section 1, give the rest:

| Instruction | Operands and result |
| --- | --- |
| `semaphore.new` | handle, integral keys; sets the keys of a new semaphore |
| `semaphore.put` | handle, integral n; returns n keys and serves waiting `get`s in order |
| `semaphore.tryget` | handle, integral n; result `s2<32>`: 1 when n keys are there and no `get` waits (taking them), else 0 |
| `semaphore.get` | handle, integral n, continuation block; a wait until n keys are given to it, in queue order |
| `mailbox.new` | handle, integral bound; sets the bound of a new mailbox (0: none) |
| `mailbox.bound` | handle; result `s2<32>`: the bound |
| `mailbox.wait` | handle, continuation block; a wait until the next `mailbox.notify` of the mailbox |
| `mailbox.notify` | handle; wakes the processes waiting on the mailbox |

A null handle is a run-time error (UNSPECIFIED_BEHAVIOR J2). The verifier checks the classes of the handles and the result types. A mailbox without a type parameter (15.4.9, amended 2026-12-25, [proposal](../notes/untyped-mailbox-proposal.md)) is one class, `std::mailbox#(untyped)`. Its first field is a queue of `s2<32>` with a number for each message, that of the message's type, or −1 for `null`; after it come the queues of each type, as in a mailbox of that type. `front` gives one number to all equivalent types (6.22.2), compares the number of the first message before it takes the message, and uses no further instruction: a mismatch is `design.error` in `get` and `peek` and the result −1 in `try_get` and `try_peek`. Bodies with these instructions stay on tier 1.

### 7.9 Weak references (approved 2026-12-25)

As the [proposal](../notes/weak-reference-proposal.md) gives it (8.30), each `std::weak_reference #(T)` is a built-in class descriptor without fields whose `weakTarget` is the descriptor of `T`. These instructions, in format 1 since its first version, give its methods:

| Instruction | Operands and result |
| --- | --- |
| `object.weak.new` | a handle of `T` or of a class derived from it, or null; result: the new weak reference |
| `object.weak.lock` | handle; result: the referent as a handle of `T`, or null once the reference is cleared. It is a read of the heap: a wait whose expression runs it is evaluated again when the reference is cleared |
| `object.weak.clear` | handle; clears the reference |

`get_id` is `object.id` of its argument, whose value is the same for every class of the handle and 0 for null. A collection clears the references whose referents it does not reach otherwise (UNSPECIFIED_BEHAVIOR J6) and then tells the waits, at the safe point at which it ran. A null handle of a weak reference is a run-time error (J2). An event control on an expression that gives a class handle watches the identity of the object: the event is a change to another object or to null (9.4.2). A class derived from a weak reference stays unsupported. Bodies with these instructions stay on tier 1.

## 8. Subroutines

- **Subroutine table (amendment of M3b):** each row holds a number, a name, a kind (function or task), a lifetime (static or automatic), whether it may wait, a sequence of arguments (direction, type, place: a slot if static, a frame variable if automatic), the return type (functions; `void` included), a table of frame variables, and a sequence of basic blocks.
- **Call instructions:** functions and tasks with no wait are called with `call` (an ordinary instruction placed in the middle of a basic block). Tasks that may wait are called with `call.task` (a terminator; 7.2). Whether it may wait is decided by `front` by examining the body and the tasks it calls (7.1).
- **Methods that modules define for an interface (25.7; approved 2026-12-27 under the maintainer's standing approval):** a task or function that an interface declares `extern`, or that only the `export` of a modport declares, has no row of its own. Each definition, `task port.name`, is a subroutine of the module that has it, with that module's scope and names, and a call through the interface, a port, a modport or a virtual interface is a call of it; omitted arguments take the defaults of the declaration in the interface, not those of the definition. A call of an `extern forkjoin` task is a `fork` of the kind `join` with one branch for each definition, in the order in which elaboration meets the instances, each of which calls its definition with the same arguments and copies its outputs back when it ends (25.7.4). The name through the port of a module that has a definition, as `m.b.t` or `b.t` inside that module, is a call of that one alone. SIR keeps none of these forms: `definitionsOf` and `definitionThrough` in `src/front/extern_methods.cpp` are the one place that knows which definitions a name stands for, for calls, `disable`, the ranges of reads and writes, and VPI. Without a definition, a call of an `extern forkjoin` task is the run-time error of SCHEDULER_SPEC.md 16.2; another method without one is an error of elaboration, or, when the call goes through a virtual interface, a run-time error that ends the run. A modport that imports such a method gives its full prototype; the name alone is an error (25.7; added 2026-12-28 under the maintainer's standing approval, #468).
- **System functions with output arguments (approved 2026-10-17):** for the output arguments of `$sscanf`, `$fscanf`, `$fgets`, `$value$plusargs`, `$ferror` and so on, front provides a frame variable of the argument's type and passes it as an operand of `syscall` (a frame-variable operand of a syscall denotes an output). The syscall writes a value there and says by its return value what it wrote. After the syscall, front copies the written frame variables to the targets the user wrote, as blocking assignments (the same form as copying back output arguments of subroutines; checked: 4.9.7 on output arguments; when outputs of system functions are assigned is not written in the standard, so it is a rule of this document).
- **Names of `syscall` and `builtin` (approved 2026-11-08):** the first operand of `syscall` is a name of the table in `src/sir/include/kirimasim/sir/systasks.def`, and the instruction has at least the operands the table gives for that name; the first operand of `builtin` is a method of the same file. The table is the one place that says which names SIR has: the verifier rejects any other, and the VM decides only how each one runs. The names that only front makes (`$vpi.call`, `$sformatf.runtime`, `$sformatf.runtime.pattern`, `$sformatf.runtime.strength`, `$strength.format`) are in the table too. Format strings are still checked when the VM loads the design.

Format 1 gives every syscall handler a result role, a positional prefix and a
tail rule in [task_signatures.def](../../src/sir/include/kirimasim/sir/task_signatures.def).
The name-specific minimum includes the name. Fixed prefixes reject extra
arguments. Formatting admits literal text and printable SSA or constant values.
Scan outputs and random seeds identify typed frame cells. A memory operation
names an integral array (or reference to one), its optional matching enum row
and up to two signed address operands. Time-format arguments appear together.
VPI calls, pattern/strength formatting and dump-table rows also pass their
record-specific checks. These checks apply to lowered and loaded designs.

  For each built-in method, the same table specifies its result, receiver and argument types in order. The verifier requires the exact operand count, an SSA value or constant at every value position, and the specified result type. The subscript of a string character write may be any integral value.
- **The unit of the time functions (added 2026-11-12, approved):** the second operand of `$time` and `$realtime` is the number of ticks in the caller's time unit, by which the time is divided. It is a constant with no x or z bits that is not zero, and the verifier rejects any other operand.
  - `$sscanf` and `$fscanf` return the number of items matched and assigned, in the order of the format. What they assign is, among the conversions without `*`, the leading ones up to the return value, and front copies only those. The other targets are not changed (checked: 21.3.4.3; that the targets of items not read do not change is not written in the standard, so it is a rule of this document).
  - Among combinations of conversion and target type, reading into an integral type with `%f`, `%e` or `%g` is reported as unsupported for now (the standard does not say how a real is put into an integral type). `%t` and `%m` take the scope and the time unit of the call: a call whose format has one of them, or is known only at run time, uses `$sscanf.caller` or `$fscanf.caller`, whose operands start with the calling scope (as for `$sformatf.runtime`) and the ticks in the caller's time unit (added 2026-12-27, approved; SYSTEM_TASKS.md 6.3). Binary `%u`/`%z` scanning is approved by SYSTEM_TASKS.md 6.3 (2026-10-23); implementation uses shared kernel scanning with output widths supplied by SIR.
- **Memories of `$readmem` and `$writemem` (added 2026-10-21, approved):** `$readmemb`, `$readmemh`, `$writememb` and `$writememh` take the memory as an operand of `syscall`: its slot, or its frame variable with dimensions (including a ref frame variable; implementation status updated 2026-10-23). The kernel reads the file, its words and addresses, and decides which elements get which words, in one place (SYSTEM_TASKS.md 7). The `$readmem` syscall writes those elements as `store.elem` writes an element, so that what waits on them wakes; front counts the whole memory as written (3.4). The `$writemem` syscall only reads it. For a memory of an enumerated type, the type-table row of the enumeration (4.3) follows the memory in the `$readmem` syscall, and the kernel takes only its items' values (SYSTEM_TASKS.md 7.1; added 2026-10-21, approved). For a fixed memory of enum elements the storage declaration (slot or frame, including a ref target) records the element’s nominal enum row in `declType`. A read-memory call must name that exact row. Width or item-value equality between two declarations does not make them interchangeable. A write-memory call has no enum-row operand. Both calls take the whole array; loading requires writable storage.
  - **Every kind of memory (amended 2026-12-27, approved under the maintainer's standing approval):** a memory that is not a whole slot or frame variable is what a `ref` argument of it would be. A row or a slice of a fixed-size array, and an array that an object, a structure or a container holds, is a frame variable of type `ref` that holds a reference to its first element, and whose dimensions are those of the row or slice. A dynamic array, a queue or an associative array is a reference to the container (`ref !T`, an SSA value), whose elements are integral or rows of integral elements, and whose index, when it is associative, is one integral value of at most 64 bits. The bounds are then the size of the container at the call, and an address of an associative array is an index. The enumeration row of `$readmem` follows as above; the type of a container does not name an enumeration, so the verifier checks the row's base type only. The `$readmem` syscall changes a container in place and stores it once, so that what waits on it wakes. A reference to nothing takes no words.
- **Operands of the dump tasks (added 2026-10-21, approved):** `$dumpvars` takes its levels, then, for each scope or variable it names, the word `"scope"` or `"var"` and a constant: the row of the dump table (2), or `0xffffffff` for what the table leaves out (an unpacked array, for example), which adds nothing (WAVEFORM.md 4). front makes the table after the design is lowered and fills these constants in then. `$dumpfile` takes the call as written in the source, for the `$version` of the VCD (WAVEFORM.md 3), then the name, if given. `$dumpports` takes the call as written, the name of the file, then `"scope"` and a row for each instance; its control tasks take the size, if any, and the name, if given (added 2026-12-25, approved under the maintainer's standing approval).
- **Functions:** contain no waits. Variables of static functions are placed in slots, those of automatic functions in frames (3.3). Functions may do `fork-join_none`, NBAs and event triggers. But those that schedule events after the function returns are allowed only when called from threads made by `initial`, `always` or a fork within them (checked: 13.4.4). front reports a call from anywhere else at compile time (SCHEDULER_SPEC.md 6.5; approved 2026-10-19).
- **Tasks:** may wait, so a frame is allocated per call. Variables and arguments of static tasks are placed in shared slots and shared by calls at the same time (3.3).
- **Passing arguments:** by-value arguments are copied at the call, and output and inout are copied back on return. Copying back is the same as a blocking assignment (checked: 4.9.7). Like a blocking assignment, the copy back finds its target when it runs: the indices and part-select positions of an output or inout actual are evaluated on return, and those of an inout actual also at the call, to read its value, so a function called in them runs each time (added 2026-10-18, approved; interpretation: 4.9.7 gives the copy back as a blocking assignment and says no more of when its target is found; for reference, checked 2026-10-18, Icarus 14.0 devel does the same, and Verilator 5.053 devel finds the target on return but evaluated a function in an inout actual's index once). `ref` and `const ref` pass a reference (the next item).
- **ref arguments (approved 2026-10-17):** a ref or const ref formal argument is a frame variable of the callee whose type is a reference (`ref`; the handle area). The caller makes the reference with `%r = ref.make source, [index...]` and passes it as an operand of `call` or `call.task`. The source is a slot (a static variable) or a frame variable (an automatic variable). The indices select an element of an array or of an array of structures, and are evaluated when the reference is made. A reference to a structure points to its first leaf (the leaves follow; 4.2). A last operand `"const"`, for a whole container only, says that the source is a constant variable, so that the reference may only be read (5.8; added 2026-12-28, approved under the maintainer's standing approval). The body that makes a reference to a net whose strength shows only reads through it: it keeps it in frame variables that nothing but `fstore`, `load.ref` and `load.ref.elem` uses, as with the reference to a net that is a member of a virtual interface (25.9; added 2026-12-28, approved under the maintainer's standing approval, #452). Indices that name no element of the array give a reference to nothing: a read through it gives the default of the element's type, a container's being the empty one, a write is ignored, also a nonblocking one and that of a method of a container, and nothing that waits on it is woken (7.4.5; added 2026-12-25, approved).
  - A ref or const ref argument of an unpacked structure type is split, like the other structure arguments, into a ref argument per leaf (named `<argument>.<member>`, in the leaf order of 4.2), each a reference to one leaf of the actual: the caller makes them with one `ref.make` per leaf, and the indices that choose the actual (an element of an array of structures, for example) are evaluated once, at the call. A leaf that is a fixed-size unpacked array is referred to as a whole, as by a ref array argument. Each leaf is then read and written through its own reference like a ref argument of the leaf's type, so front makes no reference to a whole structure, and k below is 0 (amended 2026-10-30, approved: one reference stepping from leaf to leaf one word at a time could not reach a leaf that is an array or wider than 64 bits).
  - An argument whose type is a dynamic container of unpacked structures (4.2) is split the same way (approved 2026-12-02, [proposal](../notes/p5-struct-container-arguments-proposal.md)): one argument per member container, named `<argument>.<member>` in the leaf order of 4.2, with the formal's direction and the member container's type; a `ref` or `const ref` one is a reference to each member container of the actual. Function results of such types are returned as the item on aggregate return values below says (amended 2026-12-28, #442).
  - Reads and writes through a reference are `load.ref %r, +k`, `store.ref %r, +k, value`, `nba.ref %r, +k, value` (k is the number of the leaf within the structure; omitted if 0), and `load.ref.elem`, `store.ref.elem`, `store.ref.bits` for array elements and bits. A write is the same as a write to the source, and wakes waiting processes (checked: 13.5.2 says a write through a reference is seen by the caller at once).
  - A reference is valid until the call that received it returns. A reference to a frame variable of the caller is valid too, since the caller's frame lives for the whole call (the same for tasks that wait; 7.4). Inside fork-join_any and fork-join_none, ref formal arguments can be referred to only in block item initializers (checked: 9.3.2), so no child process uses a reference longer than the call.
  - Write ranges (for computing sensitivity, and the check of writers of always_comb; 3.4): a call that may write a ref argument is treated as the caller writing the range of the actual argument (except for const ref).
  - In the standard, ref can be used only for automatic subroutines, and what can be passed is variables, class properties, members of unpacked structures and elements of unpacked arrays, not nets or selects (checked: 13.5.2). `ref static` (13.5.2) and references to class properties are P5.
- **Fixed-size unpacked array arguments (approved 2026-10-17):** a by-value array argument is written as an operand of `call` and `call.task` as the whole array (a slot or frame variable with dimensions). At the call it is copied element by element, and on return output and inout are copied back element by element (as 4.9.7). If the actual argument is an expression such as an assignment pattern, front computes it into an array in the caller's frame before passing it.
  - A slice of a fixed-size unpacked array (VALUE_SEMANTICS.md 3.13) can be the actual of an input, output or inout array argument, or of a structure array argument: front passes an array of the caller's frame, copied from the slice at the call for input and inout, and copied back into the slice element by element on return for output and inout, its run-time position found as the indices of an output or inout actual are (above) (added 2026-10-31, approved). Whether a slice can be the actual of a ref argument is not confirmed (13.5.2 names elements of unpacked arrays; the pinned slang accepts a slice); it is reported as unsupported for now.
- **Structure arguments, and aggregate return values (approved 2026-10-17):**
  - An unpacked structure argument is split into an argument per leaf (named `<argument>.<member>`, in the leaf order of 4.2).
  - A function whose return value is an unpacked array or structure, or a dynamic container of unpacked structures, returns it in a hidden output argument (named `$return`; per leaf for a structure, as the array for an array, per leaf, each an array, for an array of structures, and per member container for a container of structures, added 2026-12-28, #442), and the function's return type becomes void. A virtual method's slot lists these arguments after its other parameters, as output parameters, so that every override has them (approved 2026-12-02, [proposal](../notes/p5-struct-containers-proposal.md)).
  - The caller writes the receiving place (a frame variable) as an operand, and after the call copies it to the user's target as an aggregate assignment (VALUE_SEMANTICS.md 3.13).
  - An argument that is a fixed-size array of structures is split the same way, into an argument per leaf, each an array with the argument's dimensions in front of the leaf's own (4.2): an input, output or inout one is copied element by element as a fixed-size array argument is, the elements of arrays of different bounds matched from the left bound (7.6), and a ref or const ref one is a ref argument per leaf, as for a structure (amended 2026-10-30, approved; it was reported as unsupported). A ref or const ref structure argument is a ref argument per leaf (the ref arguments item above; amended 2026-10-30).
- **disable:** disabling tasks and blocks follows SCHEDULER_SPEC.md 10.4.

Implementation note (2026-10-23): a runtime `$sformat`/`$sformatf` uses the
`$sformatf.runtime` syscall. Its operands after the name are the scope (a name,
5.14), cell text, the caller-to-global tick scale, the format value, then raw typed values.
An empty text operand among those values denotes an empty argument. The kernel
interprets the format and conversions; the VM marshals the values and reports
the returned error or count-mismatch warning. The result type is that of
`$sformat`'s destination, or string for `$sformatf`. Integral destinations
retain raw zero bytes; string results remove them (VALUE_SEMANTICS.md 7.6).
This needs no new SIR opcode.

## 9. Text form (interchange format 1 and diagnostic format 0)

The [reviewed contract inventory](sir-v1-contract.txt) records all opcode metadata, ordered fields, record variants and call signatures. CI compares its contents byte for byte with the definitions compiled into the verifier.

`--dump-sir` and `--dump-sir=0` produce the diagnostic text illustrated below.
`--dump-sir=1` and `--load-sir=<file>` use the interchange grammar in D1 of the
[P2 proposal](../notes/sir-v1-proposal.md#d1-text-grammar-parser-and-version).
The authoritative record tags, members and canonical member order are
[records.def](../../src/sir/include/kirimasim/sir/records.def).
Each record includes every applicable field exactly once. A type-table row and an
operand use their kind's tag and fields. The `derived` slot offset is recomputed.
Opcode spellings come from [ops.def](../../src/sir/include/kirimasim/sir/ops.def)
and other enum atoms use the names in [the scalar schema](../../src/sir/text_v1_schema.h).
The canonical file begins with `sir 1 design{`, uses no whitespace inside that
record and ends with one LF. Lists preserve order. The reader accepts reordered
fields, between-token whitespace and line comments. Decimal integers must fit
the field. The writer uses the shortest decimal spelling. Strings carry arbitrary
bytes, escaping quote and backslash and writing other nonprintable bytes as
lowercase two-digit hex escapes. Floating constants carry their bit patterns.
A missing ID is `none`; the reserved numeric ID is rejected. The reader verifies
the design before returning it. On the running target, vector elements may occupy
at most 256 MiB in total (raised from 128 MiB by P7 W5, approved 2026-12-12; implementation
status 2026-12-12: implemented), and each body has at most 1,048,576 temps and 16,384 blocks.
The text limit and instrumentation capabilities are specified in [CLI 2.3](CLI.md).
The fixed population of 1,466 designs and 29 diagnostic fixtures exercise this roundtrip.

- The first release of format 1 includes enough execution support to lower and run all ten designs that the frozen P1 population recorded as unsupported at P1 exit. This adds to the P2 work the required subsets of sampled-value functions, randsequence, virtual interfaces, associative arrays with structure keys, dynamic arrays of fixed unpacked arrays, and ordering of fixed arrays of unpacked structures. Each mechanism follows its approved execution rules. New serialized state requires a reviewed representation and a verified roundtrip before format 1 freezes. The frozen population and its expected outputs are the acceptance inputs.
- It is written in a fixed order (number order), and the same SIR gives the same text.
- **Referring by number (amendment of M3b):** slots are referred to as `%s<number>`, temporaries `%t<number>`, frame variables `%f<number>`, processes and subroutines `@<number>`, the type table `!<number>`, and basic blocks `bb<number>`. Names are written only on declaration lines, in quotes. This is because SystemVerilog names include ones that, as they are, would be confused with separators, such as escaped identifiers (`\a+b `).
- **Block arguments:** declared like `bb3(%t5: i4<8>):` and passed like `br bb3(%t9)`.
- **What a `cont` process drives (added 2026-10-20, approved):** written as `drives=` after `writes=`, only when it is not the same list as the write ranges (3.4).
- The current partial format-0 dump omits the optional `outermostScope` association (7.1), the net-resolver flag of a process (`netResolver`) and the clocking blocks (`clockingBlocks`), preserving existing goldens. A complete interchange format must preserve all three (added 2026-11-08: the latter two).
- For format 1, preserve `Design.clockingBlocks` in vector order. Each `clockingBlock` has the fields `clock, edge, event, instance, inputs, outputs, loc, condition, alternatives` in that order. Omit empty `outputs` (5.13) and omit `condition` for an unguarded event. `condition` names a `ClockingSource` subroutine of the same instance, described below for the inputs, that returns the four-state truth value of the entire `iff` expression as `u4<1>` (amended 2026-12-24; it was a `PathCondition`, which cannot read other instances or select with a run-time index). The verifier rejects a different evaluator kind or instance and reads of private sample storage. The first term uses the block’s own clock, edge and optional condition. For each further term in source order the optional list `alternatives` holds a `clockingEvent` with fields `clock, edge, condition`. Apply the same verification and omission rules to every term. Omit an empty list so single events keep their original bytes. The clock is a `range`, the event is a slot ID and the instance is an instance ID. Each input is a `clockingInput` with a source `range`, target clockvar slot ID and optional skew and expression, in the order `source, target, skew, expression` (P16 M1). Omit `expression` for a direct range. An expression input has a source with no slot and zero coordinates and names a `ClockingSource` subroutine. It belongs to the block's instance and obeys the purity and control flow rules of a `PathCondition`. It may read public static integral signals in other instances through resolved hierarchical names (14.5). A packed selection may use an index evaluated at the sampling time, or for a condition when the clock changes. Private samples, frame data and driver storage are never sources. The result of an input has the exact integral type of the clockvar. It has no arguments or frame and only the scheduler may invoke it. Each output is a `clockingOutput` in the order `target, skew, loc`. Preserve the order of the inputs, each range’s slot, element interval and bit interval, and the source location. The roundtrip must distinguish two designs that differ only in which slot a clockvar samples, including when the source changes by NBA on the clock edge.
- For format 1, the `type` record has the fields `kind, width, detail, object, readOnlyRef` in that order. Preserve the container type ID (`detail`), the class descriptor ID (`object`) and the read-only permission of a class-variable reference (`readOnlyRef`). The roundtrip must distinguish two static class views and must preserve whether a reference permits writes. Apply the existing verifier rules for the combination of these fields.
- **The precision line (added 2026-10-16):** the line after the leading `; sir format 0` gives the time precision of the whole design in the form `precision 1ns` (the unit is a combination of `1`, `10` or `100` with `s`, `ms`, `us`, `ns`, `ps` or `fs`).
- Example of the notation (not fixed):

```text
; module counter: always @(posedge clk) if (!rst_n) q <= '0; else q <= q + 1;
slot %s0 "counter.clk"   : i4<1> var inst=0 flags(observable)
slot %s1 "counter.rst_n" : i4<1> var inst=0 flags(observable)
slot %s2 "counter.q"     : i4<8> var inst=0 flags(observable)

process @0 "counter.always0" kind=ff-plain inst=0 trigger=posedge(%s0) writes=%s2 {
bb0:
  %t0 = load i4<1> %s1
  %t1 = lnot i4<1> %t0            ; !rst_n (x if rst_n is x)
  %t2 = truth i4<1> %t1           ; truth value of 1 bit (1 / 0 / x)
  br.if %t2, bb1, bb2             ; bb1 if true, bb2 if false or unknown (the rule of if)
bb1:
  nba %s2, const i4<8> 8'h00
  ret
bb2:
  %t3 = load i4<8> %s2
  %t4 = add i4<8> %t3, const i4<8> 8'h01
  nba %s2, %t4
  ret
}
```

- An example of merging values, and of values across waits:

```text
; initial for (int i = 0; i < 3; i++) #5 q = i;   (i is automatic; 12.7.1)
process @1 "counter.initial0" kind=initial inst=0 writes=%s2 {
  frame %f0 "i" : s2<32>
bb0:
  fstore %f0, const s2<32> 32'h00000000
  br bb1
bb1:
  %t0 = fload s2<32> %f0
  %t1 = lt i2<1> %t0, const s2<32> 32'h00000003
  br.if %t1, bb2, bb4
bb2:
  wait.delay const i2<64> 64'd5, bb3   ; the value converted to steps of the precision
bb3:
  %t2 = fload s2<32> %f0              ; read again after the wait (%t0 cannot be used)
  %t3 = trunc i2<8> %t2             ; conversion of the assignment (to the left side's width and sign)
  %t4 = to4 i4<8> %t3
  store %s2, %t4
  %t5 = add s2<32> %t2, const s2<32> 32'h00000001
  fstore %f0, %t5
  br bb1
bb4:
  ret
}

; a loop with no wait (inside a function and so on) merges values with block arguments
bb0:
  br bb1(const s2<32> 32'h00000000)
bb1(%t0: s2<32>):
  %t1 = lt i2<1> %t0, const s2<32> 32'h00000004
  br.if %t1, bb2, bb3
bb2:
  %t2 = add s2<32> %t0, const s2<32> 32'h00000001
  br bb1(%t2)
bb3:
  ret
```

- `br.xfalse` (branch taking x as false) in the design specification's example was split into converting to a truth value with `truth`, then branching with `br.if` (draft). This gathers in one place (`br.if`) the rule that conditions of `if` and of loops such as `while` take unknown as false. The truth of the conditions of `for`, `while` and `do...while` too is decided by the same rule as `if` (checked: 12.7.1, 12.7.4, 12.7.5). The n of `repeat (n)` is evaluated once before the loop, and is 0 times if negative, x or z (checked: 12.7.2).
- Changing the text form to refer by number changes how the expected values of `tests/dump_sir/` are written. Changes of expected values go in a commit separate from the implementation (the rules on expected values in CLAUDE.md).

The final column of each opcode row records its Postponed-region effect.
A local operation can run there. External writes, event scheduling, fork and
disable are forbidden. A slot/place write is local only for frame or
subroutine storage. Reference writes consult the provenance of operand 0,
or operand 1 for a container receiver. Both tiers derive that classification
from the verified instruction and use the same region rule.

#### Origin of a run-time error task (P10 M1)

A newly lowered `syscall "$error"` carries an `errorOrigin` field on its instruction.
Its value is `Explicit` for a source call, including a call in an assertion's else action,
and `DefaultAssertion` for the implicit failure action of an assert or assume with no else.
Lowering sets the field on the actual call, including calls in deferred-action wrappers.
The operands, instruction count, time and region of execution stay the same.

In format 1 the field follows the instruction's location in canonical output.
It is optional on `syscall "$error"` so existing files can still be read.
Absence means that the producer did not record the origin. Preserve absence on roundtrip.
The reader and verifier reject any other value and any use on another instruction.
The origin is part of the canonical SIR digest. An older reader without this field can
reject a newly written file containing it. Original SV sources can always be lowered again.

## 10. Verifier

The front runs the SIR verifier on every Design it makes, in every build; the VM checks some parts again on load (P2 makes these one gate; sir-v1-proposal M4). The verifier checks the following.

1. **Type consistency:** the types of each instruction's operands and result fit the instruction's definition. Mixing 2-state and 4-state goes through explicit conversion instructions.
2. **Slot ranges:** referenced slot numbers are within the slot table, and bit ranges within the slot's width.
3. **Shape of control flow:** each basic block ends with exactly one of a branch, a wait or a return. The destinations of branches and waits are blocks within the same process or subroutine. The number and types of arguments a branch passes match the destination block's arguments. Continuation blocks of waits have no arguments (amendment of M3b). There are no unreachable blocks (unreachable code left in slang's result, such as statements after `return`, `disable` or `forever`, or the branch of `if (0)`, is dropped by `front` when making SIR).
4. **SSA:** each temporary is defined exactly once, and its definition comes before its uses (dominance). From a use of a temporary or block argument back to its definition, no wait instruction is crossed (amendment of M3b; 5.1).
5. **Position of waits:** wait instructions (everything in the table of 7.2, `call.task` and a `fork` with `join` or `join_any` included) are not in `cont`, `comb`, `latch`, `ff`, `ff-plain`, `final`, functions, or tasks taken to have no wait (except the leading edge wait of `ff` and `ff-plain`). An `ff` has exactly one event control.
6. **Write restrictions:** the bit ranges written by `comb`, `latch` and `ff` (`always_ff`) are not written by any other process (SCHEDULER_SPEC.md 6.4). Not applied to `ff-plain` (ordinary `always`). The same for `uwire` and for several continuous assignments to a variable, which are decided on what `cont` processes drive, not on what the functions they call write (3.4; added 2026-10-20, approved). Only `cont` processes drive, and each range a process drives is one of its write ranges. Slots of variables and arguments of static subroutines are excluded (added 2026-10-18, approved). The write that copies values into arguments at a call is not the left side of an assignment in the procedure or the functions it calls, so it is not under the restriction of the standard. Overlaps among what assignments in functions write are reported as errors by slang's analysis stage (SCHEDULER_SPEC.md 6.4).
7. **Restrictions on automatic variables:** no reference falls under the prohibitions of 3.3.
8. **Extra bits:** values in the constant table have 0 above their width.
9. **Source positions:** every instruction has a source position.
10. **Consistency of tables (amendment of M3b):** type-table numbers, frame-variable numbers, and numbers of subroutines and processes are within their tables. A frame variable is used only within the process or subroutine that has it. Values of members of enumerated types fit the base type, and fields of packed types are within the whole width. The number and types of arguments of `call` and `call.task` match the subroutine's arguments. The time precision of the whole design is between 1fs and 100s (added 2026-10-16). A row of an unpacked structure, an unpacked array or a UDP holds only what 4.3 lists for its kind, and no value type (added 2026-11-08).
11. **Array indices:** the number of indices of `load.elem`, `store.elem` and `nba.elem` equals the number of dimensions of the slot (amendment of M3b).

6 and 7 are implemented in M3b (until then only 1 to 5, 8 and 9).

## 11. Coverage and future extensions

The [front-to-SIR inventory](../notes/p2-runtime-review.md) identifies the lowering for hierarchical names and slots, streaming, assignment patterns and unsupported constructs. Frame and reference layouts and lifetimes follow [RUNTIME_ABI section 4](RUNTIME_ABI.md). Future work includes constrained randomization, concurrent assertions, coverage and class or dynamic-data features beyond the implemented subsets. Extensions affecting the saved representation follow the version rule in section 1.

## Approved P1 execution amendments (2026-10-25)

The following operative contracts are normative amendments to the sections
identified in each contract. They supersede earlier incomplete or excluded
forms only as explicitly specified. Evidence sections retain their original
provenance and do not claim implementation. The
[approval record](../notes/p1-execution-contracts-2026-10-25.md) fixes scope and
preserves existing expectations and external ABI versions.

- [Fixed array ports and element-wise resolution, sections 1–6](../notes/fixed-array-ports-proposal.md).
- [Shared automatic activations, captures and automatic events, sections 1–8](../notes/automatic-capture-proposal.md).
- [Event-controlled NBA: scheduler, lifetime and SIR/kernel boundary contracts](../notes/event-nba-proposal.md).
- [Delayed three-state side propagation: the Proposed amendments section](../notes/delayed-gate-side-proposal.md).
- [Full-strength MOS and passive networks, sections 1–9](../notes/mos-switch-proposal.md).
- [Class identity, initialization, ownership and execution, sections 1–10](../notes/class-runtime-proposal.md).

Implementation checkpoint (2026-10-26): the approved MOS/switch contract's
static edge/control binding is represented by `strength-edge !eN` rows,
per-process `strength-edge-write` declarations and `strength.edge` /
`strength.edge.delay` instructions. Their exact operand/ownership checks,
format-0 text and shared-kernel execution are recorded in
[passive SIR execution](../notes/passive-sir-execution.md). This connects the
existing approved contract; it does not enable source switch lowering or
freeze the P2 text grammar.

Source integration checkpoint (2026-10-26): [passive source execution](../notes/source-passive-execution.md)
connects the approved scalar edges to static terminals, arrays, controls and
conduction delays. Independent potential graphs are solved separately before
the existing complete component publication. This is implementation of the
approved MOS/switch contract, with source force/retained ports/formatting still
incomplete; no format-1 or C ABI change is selected.

### Functional covergroup records in format 1

A `$coverage.new` syscall produces an unsigned 64-bit instance handle. Its operands after the syscall name are the optional class receiver, the covergroup declaration name as a name (5.14), and the point and cross records in declaration order. Each record has the item label as text, followed by eight unsigned 32-bit constants: source file index, line, column, regular bin count, threshold, weight, left point index and right point index. A regular point uses the maximum unsigned 32-bit value for both point indices. A cross refers to two earlier regular points and uses their Cartesian product in left-major order. The verifier checks the static records before simulation. Only a construction that gives the ordinal and the weight of its declaration may have no record (added 2026-12-27). The instance site in the coverage file is the location of this construction instruction in the verified body, independent of instruction addresses and runtime handle values.

Sampling uses `$coverage.sample` with the instance handle followed by one group of operands per item: a constant bin-match count, a one-bit sampling guard, and that many one-bit match results. A cross carries its guard and zero matches. The runtime combines the admitted component bins. The instance methods use the same handle for enabling sampling and reading counts and percentages. An embedded covergroup retains the object that supplies its member expressions.

A void `$coverage.watch` immediately following construction binds a handle to an edge. Its operands after the name are the handle, the text `posedge` or `negedge`, the clock binding, and one record per declared item. A record holds a guard binding, a subject binding and an unsigned 32-bit constant bin count. Each bin has an unsigned 32-bit constant range count followed by inclusive low/high constant pairs of the subject type. A cross carries a zero subject and zero bins. A binding denotes a whole integral slot, an integral field of the construction receiver or a typed integral constant. The clock must be a one-bit storage binding, and a guard is one bit. The verified records bind within the simulation Context. The scheduler takes an atomic sample of the current inputs for each matching committed edge and uses the ordinary coverage counters.

A wildcard singleton uses two operands in place of a low/high pair. The first is the text `wildcard`. The second is an unsigned four-state constant of the subject width. A sample containing an unknown bit misses. X and Z bits in the pattern match either known bit value.

After an item’s regular bins, each illegal bin may append the text `illegal`, a nonempty bin name, and its condition. In `$coverage.sample` the condition is one match bit. In `$coverage.watch` it is a positive unsigned 32-bit range count followed by the usual range pairs. Illegal bins do not enter the constructor’s regular bin count. A point with zero regular bins retains two `UINT32_MAX` cross target ordinals.

A typed constructor adds two unsigned 32-bit constants after its group name, the declaration ordinal and the nonnegative group weight. Earlier records with an item label immediately after the group name continue to describe instance coverage. Declaration ordinals identify elaborated types across construction sites in a design. For `$coverage.type_percent` and `$coverage.type_count`, the first two arguments are constant unsigned 32-bit declaration and item ordinals. The maximum item ordinal selects the whole group for instance and type queries. The count selectors use a final bit, zero for covered bins and one for defined bins. The results are real percentages or signed 32-bit counts.

A typed constructor may append, after the group weight, an unsigned 32-bit flags constant and the group's unsigned 32-bit type weight (`type_option.weight`). Bit 0 of the flags merges the instances (`type_option.merge_instances`) and bit 1 makes the instance query of a merged declaration return individual coverage (`option.get_inst_coverage`); other bits are invalid. Append the unsigned 32-bit type weight of the item to each item record in this form. The front writes it when the declaration merges its instances or when the group or an item has a type weight other than 1 (P5.5, approved 2026-12-05); the original nine-operand item records follow directly when the flags are absent, and the type weights are then 1. Constructors of one declaration agree on the flags and the group's type weight, and those of a merged declaration on the items; their bins may differ if every one of them has a name (`bin names`; amended 2026-12-27). Clocked sampling uses the same constructor layout.

**Bins the kernel matches (P5.5, approved 2026-12-05).** A coverpoint's item record may end with groups, each starting with a text operand that contains a space, so that it cannot be the next item's label. A range list is an unsigned 32-bit range count followed by range pairs as in `$coverage.watch`, where the first operand may also be the text `exact` before a four-state constant of the point's width that a sample matches by case equality. All bounds of one item are known constants of one integral type of at most 64 bits, the type of the value sampled for it. A guard is an unsigned 32-bit index, or `UINT32_MAX` for none; the item's guard count is the one that `bin guards` gives, and without it one more than the largest index, and every index below it appears.

- `transition set` and a nonempty range list: the next value set of the item, numbered from 0.
- `value bin`, a guard and a set number: a counted value bin, which matches the values of that set; `illegal bin`, a nonempty bin name, a guard and a set number: an illegal value bin. When an item has them, its counted ones are all its value bins, as many as the constructor's bin count, in order. The front writes them for the coverpoints of a covergroup with constructor arguments (19.3).
- `transition bin`, a guard, an alternative count and the alternatives: a counted bin. Each alternative is a positive step count followed by four unsigned 32-bit constants per step: the set, the kind (0 consecutive, 1 goto, 2 nonconsecutive), and the minimum and maximum repetitions, with 1 ≤ minimum ≤ maximum. An alternative may match a single sample, as one of an array over `(v [*1:3])` does (amended 2026-12-28, #439).
- `ignored transition` and alternatives, or `illegal transition`, a nonempty bin name, a guard and alternatives: excluded sequences, whose steps are all consecutive.
- `default bin`, a guard and a range list, possibly empty, of the values that the point's other bins declare; `illegal default`, a name, a guard and such a list; `default bins`, a guard, a positive bin count and that many nonempty range lists of known values; `default sequence` and a guard; `illegal default sequence`, a name and a guard (added 2026-12-15, #193).
- `declared bins`, at most once: the declarations of the bins of a coverpoint some of which read values of the run, which the construction lays out (ASSERTION_COVERAGE_SPEC, "Bins that read values of the run"; added 2026-12-28, #433). Its operands are a constant of the coverpoint's type; an unsigned 32-bit constant whose bit 0 tells whether overlapping bins are reported and whose bit 1 is `type_option.distribute_first`; an unsigned 32-bit count of the constants of the type if it is an enumeration, and for each the constant and its name; and a positive unsigned 32-bit count of declarations. A declaration is a text with its kind (`bins`, `ignore_bins`, `illegal_bins`, `transitions`, `ignored transitions`, `illegal transitions`, `default`, `illegal default`, `default sequence` or `illegal default sequence`), its name, three unsigned 32-bit constants with its source, line and column, a guard, and an unsigned 32-bit form: 0 for one bin, 1 for an array with a bin for each value, 2 for an array of a fixed size, whose size operand follows. Only `bins`, `default` and `transitions` can be arrays, the last not of a fixed size. A declaration of values then has a list of entries, an unsigned 32-bit count and that many entries, and an unsigned 32-bit constant that is 1 if a `with` clause selects from them; after a 1 stands a queue or a dynamic array of `u2<1>` with one element for each value of `$coverage.members` of the same list, 1 for a value that the clause keeps. Another number of elements is a run-time error. One of transitions has a positive unsigned 32-bit count of alternatives; each is a positive unsigned 32-bit count of items, and an item is the kind of its repetition as in a `transition bin`, two operands of any integral type with the smallest and the largest number of repetitions, and a list of entries. Arrays, `ignored transitions` and `illegal transitions` have consecutive repetitions only. An entry is a range of constants of the coverpoint's type as in a range list, where the first operand may be `wildcard` or `exact`, too; or the text `value`, `range`, `pattern`, `elements` or `pattern elements`, the source, the line and the column, and one operand, for `range` two, of any integral type, a constant or a temporary, as the source writes it, before a conversion to the coverpoint's type. The operand of `elements` and `pattern elements` is a queue or a dynamic array of an integral type; each of its elements is a `value` or a `pattern`. An item with this group has a bin count of 0 in the constructor, no names of bins and no other group of bins but `bin guards`. The construction makes the item that a record with constant bins has: its value bins, its transitions with their sets, the default bins and the names of all. `$coverage.watch` cannot have it, and a cross over such a coverpoint has bins of its own only as a `declared cross`.
- `bin guards` and a positive count, at most once: the guards of the item, of points and crosses alike. The front writes it when a bin that is left without a value, a transition or a tuple, which has no record, has a guard that no other bin of the item has (added 2026-12-25, #395).

A coverpoint of a real expression is recorded and sampled as one of a signed 64-bit integer, the place of the number in the order of its type `real` (ASSERTION_COVERAGE_SPEC, "Coverpoints of real expressions"): the front computes the place of a sample from its bits (`$realtobits`), so that no record and no part of the kernel knows of real points (added 2026-12-25).

A coverpoint of more than 64 bits with groups is recorded and sampled by its sets (added 2026-12-28, #349): the sampled value has one bit for each range list of the groups, in the order of the record from the lowest bit, which is 1 when the value is in the ranges that the bins declare, and each range list is one wildcard pattern with its own bit 1 and the other bits x. All bits are x for a value with x or z bits. The front compares the value with the declared ranges at each sample, as it does for the bins without groups.

A transition set precedes the steps and value bins that name it. The item's counted bins are its value bins, which the constructor's bin count gives, then its transition bins in group order; its default counters follow, one for `default bin` and `default sequence`, one per bin of `default bins`, and none for `illegal default` and `illegal default sequence`. For an item with groups, `$coverage.sample` appends, after its illegal groups, the text `value`, the sampled value, an unsigned 32-bit guard count and that many one-bit guards; `$coverage.watch` may give the text `iff` and a one-bit binding before the range count of a value or illegal bin, and appends the text `guards` and one one-bit binding per guard. Without groups, records are as before.

**Crosses (P5.5, approved 2026-12-05).** A cross's record may end with groups of its own; without them it counts the counted bins of its two points as before. A box is, for each point of the cross in order, an unsigned 32-bit range count and that many inclusive pairs of the point's counted-bin ordinals, low not above high and both below the point's counted bins; it holds the tuples whose bins lie in those ranges.

- `cross points`, a count of 3 to 64 and that many distinct item ordinals of coverpoints of the covergroup, the first two equal to the record's left and right points: the points of a cross of more than two. It precedes the cross's bins.
- `cross bin`, a guard, a box count and that many boxes: a counted bin; `ignored cross`, a box count and boxes; `illegal cross`, a nonempty bin name, a guard, a box count and boxes.
- `declared cross`, at most once and in place of the groups of `cross bin`: the declarations of the bins of a cross some of which depend on values of the run, which the construction makes after the bins of the points (ASSERTION_COVERAGE_SPEC, "Bins that read values of the run"; added 2026-12-28, #433). Its operands are, for each point of the cross in order, a constant of the point's type, and a positive unsigned 32-bit count of declarations. A declaration is a text with its kind (`cross bin`, `ignored cross` or `illegal cross`), its name, three unsigned 32-bit constants with its source, line and column, a guard, and an unsigned 32-bit count of steps and that many steps, which are the select expression in postfix order: each step takes the sets of tuples of as many steps before it as it needs and gives one, and one set is left. A step is a text and its operands, in which a point is its unsigned 32-bit ordinal in the cross. `all` gives every tuple; `not` the complement of one set; `and` and `or` the intersection and the union of two. `ordinals`, a point, an unsigned 32-bit count and that many pairs of unsigned 32-bit constants, inclusive ranges of the ordinals of its counted bins, gives the tuples with one of these bins; the bins of the point stand in the record. `bins`, a point, the unsigned 32-bit ordinal of a declaration of its `declared bins` or 4294967295 for all its bins, and an unsigned 32-bit constant that is 1 if a list of entries as in `declared bins` follows, gives the tuples with a bin of that declaration one of whose values the list holds. `with` takes one set and keeps the tuples of which enough value tuples satisfy a clause (19.6.1.2): an unsigned 32-bit count and that many ascending points, which the clause reads; an unsigned 32-bit constant that is 1 if a number of value tuples follows, an operand of any integral type, and 0 if all of them must; and a queue or a dynamic array of `u2<1>` with one element for each value tuple of `$coverage.tuples` for the same points and steps, 1 for one that satisfies the clause. `values` gives the tuples that hold enough of the value tuples of a set expression (19.6.1.4): a number as in `with`, and for each point a queue or a dynamic array of the point's type, which together have the value tuples. `with` and `values` need points of integral types of 1 to 64 bits. A cross with this group has no names of bins; the construction makes the boxes and the names of all. Arrays with too few elements are a run-time error. `$coverage.watch` cannot have it.

A cross with bins of its own has at most 2^20 tuples. Its counters are its counted bins that keep a tuple, in group order, and then one per tuple that no bin of it holds, in tuple order (ASSERTION_COVERAGE_SPEC, "Crosses of P5.5"). For a cross with guards, `$coverage.sample` appends the text `guards`, an unsigned 32-bit guard count and that many one-bit guards after its sampling guard; `$coverage.watch` appends the text `guards` and the bindings as for a point.

**Sampling, arguments and options (P5.5, approved 2026-12-05).** These syscalls carry ASSERTION_COVERAGE_SPEC, "Sampling, arguments and options of P5.5".

- `$coverage.sampler`, the handle and a process: void, right after the construction of a covergroup with a sampling event that the kernel watch does not take. The process is a `General` child of the constructing body's owner with no captures. The construction runs it up to its first wait, so that it waits from then on; that wait names each item of the sampling event, and each item's `iff` guard samples the instance and returns 0, so the process never resumes. A guard subroutine of the process reads its instance with `$coverage.self`, which has no operands and gives the unsigned 64-bit handle; only such a guard or watch, run in that process's frame, or the process itself, may use it. A class covergroup reads its members through `$coverage.owner` of that handle.
- `$coverage.strobe`, the handle and a `Postponed` process: void, in place of the sample in a guard of a covergroup with `type_option.strobe` (added 2026-12-27). It asks for one sample of the instance in Postponed of this time step, where the process runs; asking again in the same step changes nothing. In that process `$coverage.strobed`, which has no operands, gives the unsigned 64-bit handle of the next instance that asked, in the order of asking, and 0 when none is left.
- A field of a class can have the mark `uncopied` (`?uncopied` of the contract; added 2026-12-27): `object.copy` gives the new object the default of the field's type there, and not the value of the original. The field holds an unsigned 64-bit covergroup handle, that of an embedded covergroup (8.12), or an event. A method that a covergroup of its class samples at (`@@(begin run)`) triggers such an event of its object, which the construction makes as it makes every event property.
- `$coverage.members`, a constant of a coverpoint's type of 1 to 64 bits and a list of entries as a declaration of values in `declared bins` has it: a queue of that type with the values of the list that the coverpoint holds, in order and with repeats, and without a warning for the others (added 2026-12-28, #433). A `with` clause that reads values of the run is evaluated for each of them before the construction. More than 65,536 values are a run-time error.
- `$coverage.tuples`, an unsigned 32-bit count of 2 to 64 points of a cross, a constant of the type of each, of 1 to 64 bits, an unsigned 32-bit count and that many ascending ordinals of these points, a count of steps and the steps of a select expression as in `declared cross`, and the record of each point as in `$coverage.new` without a type weight: a queue of `u4<64>` with the value tuples of each bin tuple that the expression selects, in the order of the bin tuples and, in each, with the values of the last point fastest. A value tuple has one element for each of the listed points, or one of value 0 in all if there is none; a bin tuple with a bin that has no values has none (added 2026-12-28, #433). A `with` clause of a cross that reads values of the run is evaluated for each value tuple before the construction. More tuples than the limits for crosses are a run-time error.
- `$coverage.bind`, the handle and the actuals: void, at a construction with arguments, before the bins are laid out. Each actual is an integral value of at most 64 bits, a `real` or `shortreal` value, or a ref. `$coverage.argument`, the handle and an unsigned 32-bit constant index, gives the value of that formal of the instance, of one of these types (real ones added 2026-12-25).
- `$coverage.option`, the handle, an unsigned 32-bit item ordinal (`UINT32_MAX` for the group) and the text of the member, gives the instance option: a signed 32-bit value, or a string for `name` and `comment`. `$coverage.set_option` adds the value and is void. The members are `weight`, `goal`, `at_least`, `auto_bin_max`, `cross_num_print_missing`, `cross_retain_auto_bins`, `detect_overlap`, `per_instance`, `get_inst_coverage`, `name` and `comment`. After a construction with options that are not constants, the front writes them with `$coverage.set_option`, after the watch or the sampler.
- `$coverage.type_option`, an unsigned 32-bit declaration ordinal, an item ordinal, the text of the member and the value that the declaration gives, gives the type option as last written, or that value: a signed 32-bit value, or a string for `comment`. `$coverage.set_type_option` takes the written value in place of the declared one and is void. The members are `weight`, `goal`, `comment`, `strobe`, `merge_instances` and `distribute_first`.
- `$coverage.item_enable`, the handle, an item ordinal and one bit: void, `start()` (1) or `stop()` (0) of a point or cross.
- A cross record may hold the group `without automatic cross bins`, with no operands: the cross has no automatic bins (`cross_retain_auto_bins = 0`). Only a cross takes it.
- A coverpoint record may hold the group `only in crosses`, with no operands: a coverpoint that a derived covergroup overrides and a cross of the base still takes. It matches its bins for the crosses, and is no item of the coverage of the instance or of the type, of the bin counts or of the coverage file. Only a coverpoint takes it. The front places such records after the crosses, so that the ordinals of the other items are those of the covergroup; the points of a cross may therefore be any coverpoints of its covergroup (added 2026-12-27).
- An item record may hold the group `bin names`, at most once: the names of its bins (ASSERTION_COVERAGE_SPEC, "Names of bins"; added 2026-12-27). An unsigned 32-bit positive count of runs follows, and for each run a nonempty text and an unsigned 32-bit count. With the count 0 the run is one counter, whose name is the text. Otherwise two signed 64-bit constants follow, the first number and a positive size, and the run is that many counters: `text[n]`, with successive numbers, when the size is 1, and otherwise `text[low:high]`, with successive ranges of that size. The number after the last one is one of 64 bits too. For a coverpoint the runs give its counted bins and then its default counters, in the order of the counters; for a cross they give its `cross bin` groups, those without a tuple too, and the names of its automatic bins follow from those of its points. The counters that they name must be as many as the item has. A record without the group has no names.

**Results (P5.5, approved 2026-12-05).** `$coverage.overall`, with no operands, gives the `real` of `$get_coverage` (ASSERTION_COVERAGE_SPEC, "Results of P5.5"). `$coverage.database`, with one string operand, is void and names the coverage file as `$set_coverage_db_name` does. `$coverage.load`, with one string operand, is void and adds the counts of a coverage file as `$load_coverage_db` does (approved 2026-12-28).

A module-scope concurrent property is described by a void `$assert.property` syscall at the entry of a dedicated initial process ending in `ret`. It binds a clock, which is a static one-bit slot with the edge name `posedge` or a whole static event slot with the text `event` (P16 M1), then the text `assert`, `assume` or `cover` (or a kind of 5.12), a program, an optional disable guard, optional pass and fail functions, and one or more predicate guards. Absent guards or actions are the text `none`. All guards are verified guard subroutines of that process. Actions are argumentless automatic void functions. Clock and disable bindings are installed during simulator setup. A property on several clocks (16.13) names the others, at most 63, at the end of the operands, after the optional site: a pair of a slot and `posedge` or `event` each, as the first two (P16 M5, approved 2026-12-24). A property that reads the next tick of the global clock (16.9.4) has after them the text `future`, the static event slot of that clock, and a pair of slots for each sample that it keeps: a slot of a sampled input or of its history, and private storage of the same integral type and dimensions, which no other property has and which the predicates read in place of the first. The predicates read the next values from the sampled inputs themselves. `expect` and `detect` have no such operands (P16 M5, approved 2026-12-24). Each process provides one stable property identity. A predicate reads Preponed sampled inputs and local variables; besides the integral operations it may use the operations on `real` and `shortreal` values, their conversions, `$realtime`, and the functions of 20.5 and 20.8, and a function that it calls may do so too; it may call an imported function that takes and gives only values (`$dpi.call` without a scope or a frame operand), which `front` admits when the import is `pure` (added 2026-12-28 under the maintainer's standing approval, #465). It may also read a target of an input of a clocking block, whose value at the evaluation it takes (P16 M1). A term of a sample history may name any whole static event slot, without an edge (P16 M1).

A predicate can call an automatic integral function with integral value inputs. The guard evaluates its arguments with the sampled bindings. The callee uses only integral operations, bit counts, local frame reads and writes, coverage counters and calls meeting the same requirements. Validate every reachable callee, including those reached through another function. No callee may read live slots, write slots, take references or suspend. This rule does not apply to Reactive actions. A guard itself may also read the `$time` system function, except in a descriptor with `future` (#355).

The program is a text (P5.4, approved 2026-12-05). The timing words of the first form stay valid: `now` stands for a chain of overlapped implications over the predicates in order, the last being the consequent (one predicate is a Boolean property), and `next` for one nonoverlapped implication between two predicates. Any other program is in prefix form, `(word argument...)`, over the predicate indices `K` (from 0, in the order of the guards), bounds `M` and `N` (`$` for unbounded where allowed) and child nodes:

- Sequences: `(b K)`, `true`, `(delay M N S S)` (`##[M:N]`, `$` allowed; a leading `##[M:N] R` is `(delay 1 1 (rep M N true) R)`, as F.3.4.2.2 defines it), `(rep M N S)` (`[*M:N]`, `$` allowed), `(goto M N K)` and `(ncons M N K)` (`[->M:N]` and `[=M:N]`, `$` allowed), `(and S S)`, `(or S S)`, `(isect S S)`, `(within S S)`, `(thru K S)`, `(first S)`.
- Properties: `(weak S)`, `(strong S)`, `(not P)`, `(pand P P)`, `(por P P)`, `(implies P P)`, `(iff P P)`, `(ovl S P)`, `(novl S P)`, `(fol S P)`, `(nfol S P)`, `(if K P)`, `(ifelse K P P)`, `(next N P)`, `(snext N P)`, `(always M N P)` (`$` allowed), `(salways M N P)`, `(event M N P)`, `(sevent M N P)` (`$` allowed), `(until P P)`, `(suntil P P)`, `(untilw P P)`, `(suntilw P P)`, `(accept K P)`, `(reject K P)`, `(aaccept K P)`, `(areject K P)`, `(prop N P)`, `(rec N)`.

`(clk N X)` is `X` on clock `N` of the descriptor, where 0 is the first clock and the pairs at its end follow from 1 (P16 M5, approved 2026-12-24). It is allowed wherever `X` is, and reaches every word in `X` up to another `clk`. A program begins on clock 0. The [assertion specification](ASSERTION_COVERAGE_SPEC.md#several-clocks-p16-m5) says how a word waits for its clock. With one clock front writes no `clk`, so that the program is as before.

`(aaccept K P)` and `(areject K P)` are `accept` and `reject` whose condition `K` is read in every time step (16.12.14). A program with one of them has no text `future` in its descriptor. `(prop N P)` is `P`, and `(rec N)`, allowed only inside it, is the same property begun again (16.12.17, F.7). Its predicates are those of `P`, and it starts with the locals of the place where it stands. A program has one `prop` for each `N`. A `rec` must begin at least one tick after its `prop`: the verifier adds up, along the way to it, the ticks of the shortest match of each antecedent (one fewer for `ovl` and `fol`) and the lower bounds of `next`, `snext`, `always`, `salways`, `event` and `sevent` (P16 M6, approved 2026-12-24).

The root of an `assert` program is a property; the root of a `cover` program is a property, or a sequence for `cover sequence`. The verifier parses the program and checks each predicate index, the order of each pair of bounds, the kind of each child, and that the sequence of `weak`, `strong`, `ovl` and `fol` can match nonempty (16.12.22). Programs nest at most 256 deep.

**Local variables (P5.4 slice 2, 16.10, 16.11, 16.13.6).** After the predicate guards and items, the descriptor may name the property's locals, one `Slot` operand each, before the optional constant site: a whole slot of the process's instance, of an integral type, `real` or `shortreal` (amended 2026-12-28 under the maintainer's standing approval, #465), with no unpacked dimension, which the front names `$local.N`. The locals are numbered from 0 in that order, at most 64; the end points of sequence methods count among them. The index `K` of a word also counts the items, which are subroutines among the guards, and `L`, `T` and `M` are local indices:

- `(assign K L)` is a sequence of one clock event that matches at every event and gives local `L` the value of item `K`, a watch of the process that returns the local's type. Only such a watch may return a `real` or a `shortreal` (added 2026-12-28 under the maintainer's standing approval, #465).
- `(call K)` is a sequence of one clock event that matches at every event and calls item `K`, an argumentless automatic void function of the process that cannot wait, in Reactive, with the locals of the thread at that point loaded into their slots.
- `(scope L L S)` is `S` in a named instance that declares the locals from the first `L` to the second: they are unassigned when it begins, and at each match they take back the values they had before it (F.5.5).
- `(detect T M S X)` is allowed only at the root or as the last child of another `detect`. It declares a detector of the sequence `S`, begun at every clock event with no locals assigned and stepped whether the property is disabled or off, and goes on with `X`, the rest of the program. Locals `T` and `M`, one bit each, read whether `S` matched nonempty at this event and at the previous one. `S` holds no `call`. `(detecton R T M S X)` is the same with `M` read on clock `R`: whether `S` matched at the previous tick of `R` or after it, and before this one (16.13.5, P16 M5). In `detect` this is the clock of the place it stands in, 0.
- `(ends L)` is a sequence of one clock event, allowed only in the rest `X` of the `detect` whose `T` or `M` is `L`. It has one match for each distinct valuation, among the matches of that detector's `S` that end at this event (`T`) or ended at the previous one (`M`), of the locals that flow out of `S` (F.5.4); each match gives those locals the values of its valuation and keeps the other locals of the thread. With no such match it does not match (16.10; amended 2026-12-15, #191).

Guards, items and the arguments of calls may read the locals with `load`. The verifier checks the slots, that each guard or item has one role (a predicate, the value of one local, or a call), the type of each assigned value and of each end point, and that the local of each `ends` is an end point of a detector.

### VPI argument evaluation (36.4, 37.3.5, 37.42)

The five operands of each `$vpi.call` argument remain its value, binding,
offset, name and access kind. The existing encodings keep their meaning.
For an unbound value the kind can also identify a `string-literal`,
`parameter`, `system-function`, `function`, `operation` or `select`.
The name preserves the declared path or routine name where applicable.
An integral string literal retains its bytes and has constant kind
`vpiStringConst`. A number is a `decimal-literal`, `binary-literal`,
`octal-literal`, `hex-literal`, `real-literal` or `time-literal`, whose
constant kind VPI_SPEC.md gives under "Constants" (2026-12-27). The kind
`value` of older designs reads as a binary or a real one. A `container` argument may describe a string, queue
or dynamic array as an object without a packed value. The value operand of
one of an activation or of an object is the container itself, which stays
the actual until the call is over (2026-12-25). An `object`
argument (2026-12-24) names a static array, structure or string and is
the reflected object of that name, also a static event, class variable,
virtual interface or `chandle` (2026-12-27). An `empty` argument was left out of the call and a
`null` one is the null handle; both have a one-bit constant as value
operand and no other data. A `variable-value` is a variable without a
binding, as a property of an object, an element of a container or an
automatic string, and a `parameter-value` a string parameter
(2026-12-24). A request for an
unsupported value conversion reports a VPI error.

The value operand may instead name a `vpi-argument` subroutine, with
`frameOf` the process or subroutine owning the call. Like a watch, it
uses that live frame. It cannot wait, has no formal parameters and returns
the argument's value, which is integral, real, shortreal (2026-12-27) or a string. The value of a
`variable-value` and a `parameter-value` is always one, and the
declaration row of the argument gives the bounds and the kind of an
integral `variable-value`. Unlike a watch it can have side effects. Each
request for the value invokes it once, including repeated requests in
one call. Registration, metadata queries and a refused write do not
invoke it. A selection with a side effect in its index has no writable
binding. A direct binding reads its current value.

The verifier checks kind, result type, ownership, binding and the absence
of waits. The evaluator cannot be invoked by an ordinary call or outside
the active VPI call. Format 1 preserves this representation and keeps
older argument encodings readable. It serializes no host pointer.

### DPI-C scalar function calls

A `$dpi.call` syscall carries the C linkage name and a signature as text, then one operand per formal in declaration order. The signature starts with the result type, followed by a direction/type pair per argument. Directions are `i` for input, `o` for output and `m` for inout. Type codes are `v` for a void result, `b/l` for bit/logic, `c/h/i/j` for byte/shortint/int/longint (uppercase for unsigned), `f/d` for shortreal/real and `s/p` for string/chandle. An input is a value. An output or inout is a writable frame variable of the formal type. The verifier checks arity and types. Saved SIR contains the linkage name and the run resolves it against its own libraries.

Packed DPI-C arguments use `B` for two-state values and `L` for four-state values. The same codes apply to functions imported as "DPI" after the front checks version consistency by C name (35.4). The native layout of an opaque packed reference is the canonical layout here (RUNTIME_ABI, H.14). The operand or destination frame type supplies the width. A one-bit packed array also uses this representation. Packed structures and packed unions have the C representation of a packed vector of the same width and state domain. All calls to one C linkage name agree on packed argument widths. Neither code is valid as a function result.

A context function import appends one operand to `$dpi.call` after all arguments. It names the fully elaborated declaring scope: a name (5.14) for an instance's scope, and a text for a package or `$unit`. The argument count still comes from the signature. The verifier accepts exactly that many arguments and at most one nonempty, NUL-free scope name. Caller file and line come from the instruction source location.

An uppercase direction `I`, `O` or `M` in a DPI signature denotes an input, output or inout open array. The type code describes one element. The operand is an entire fixed-size array frame with its element type and actual ranges. For a one-dimensional dynamic array or queue the operand instead names a whole scalar frame variable holding that container. Match the code and packed width against its element type. Only `I` and `M` accept this container frame. Preserve its length at argument evaluation. An unsized `O` requires the fixed-size frame (7.7). This excludes associative arrays, fixed rows and nested containers. Matching declarations of a C symbol agree on rank, element code and the width of a sized packed element. Unpacked bounds can change between calls. Lowering snapshots inputs when evaluating arguments and copies back writable arrays in formal order. Directions `i`, `o` and `m` keep their scalar or packed ABI.

For an imported DPI-C subroutine with all unpacked dimensions fixed, `r`, `w` and `u` denote input, output and inout arrays (2026-12-22). The operand is an entire array frame with the formal ranges. The same element codes and copy rules apply as for open arrays. For a given C symbol the rank, extent of each fixed dimension, element code and packed width must agree. The driver passes the address of the first element of the normalized data buffer. See RUNTIME_ABI 9.6.

Aggregates (approved 2026-12-27; 35.5.6, H.7.8). Where a type code stands, a signature may have the members of an unpacked structure in parentheses, in declaration order. A member is a type code or another structure, after one `[` for each unpacked dimension of the member: `i([(ic)L)` is an input structure of an array of structures with an `int` and a `byte`, and of a four-state vector. Such a formal has one operand for each value inside it, in the same order, instead of one: a frame variable for every direction, with the dimensions of the argument, then those of the arrays of members around the value, from the outside in. Values that are in the same array agree on its dimensions. The verifier checks this, and that all calls of a C name agree on the dimensions of members too. The codes `P` and `Q` are those of an unsized packed dimension, `bit []` and `logic []`. They stand for a vector whose width the operand gives, call by call, and only with the directions `I`, `O` and `M`; such a formal need not have an unpacked dimension. `s` and `p` may be the elements of arrays. A frame of an open array has the ranges of the actual in the dimensions that the formal leaves open, and those of the formal in the others. An export takes the directions `r`, `w` and `u` and structures too, but no open array (35.5.6.1).

The scope kind of a named foreign object row tells an instance of an interface or a program from one of a module by `Interface` and `Program` (2026-12-24). Older rows give `Module` for all three. An array of events is a slot of event type with dimensions, as before. A row can stand for a slot of type `chandle` too (2026-12-27).

Reflected value parameters carry the identifier of their elaborated constant and a localparam flag in their named foreign object row. They have neither a storage slot nor a scope kind. Older format-1 rows that omit the two fields retain their original meaning.

<a id="object-model-rows"></a>
**Object model rows (2026-12-24).** With reflection on, a design carries the list `objectModel` for VPI ([VPI_SPEC](VPI_SPEC.md#the-object-model)). A row has a type, numbers, texts and links, each keyed by a number of Annexes K and M. It may also have a name, the path of the declared object that it describes, the row of its scope, a constant, and the number of the `$vpi.call` site that it stands for. `reads` names the row whose value the object has, and `overrides` the override processes of a `force` or procedural `assign`, which tell whether it is in effect. `asserts` names the sites of an assertion, each with the rows of the expressions that the predicates of its property stand for. `evaluator` names the function that computes the value of a row that is an expression: an automatic function without arguments, whose result is integral, real or a string. `temporary` names an instruction of the first block of this function, whose result is the value when the row is a part of the expression; without it, the value is what the function returns. `effects` says that reading the expression changes something. These three were added on 2026-12-25 under the maintainer's standing approval ([proposal](../notes/vpi-values-proposal.md), V8a). For coverage (40.5, added the same day the same way), `coverable` marks a row that is one statement or one state of a machine, `point` is the index in `codePoints` of the `line` or `fsm` row that counts it, and `outcomes` that of the first of an assertion's six rows; each is absent when nothing counts it. A link is a relation with its target rows in source order; relation 0 is an arrow without a label. `copies` says that its one row stands for that many like objects, such as the bits of a continuous assignment. Execution does not read the rows. The verifier checks that every reference is in range, that no relation is empty, that a link with copies has one row, that no two rows stand for one call site, that `overrides` names override processes, that `scope` and `reads` lead to an end, that `evaluator` names such a function and `temporary` an instruction of its first block, that `point` is on a `coverable` row and names a row of its kind, that `outcomes` names six rows of an assertion, and that the list is empty when reflection is off. Format-1 designs without the list are accepted and have an empty model.

**Executions of the rows (2026-12-24, amended the same day with part V7b).** The list `modelExecutions` says where the rows of the object model are in the bodies, for the callbacks on statements and for threads and frames ([VPI_SPEC](VPI_SPEC.md#callbacks-on-statements)). It has one entry for each row that is in a body, in the order of the rows. A place is a body, a block and the index of an instruction.

| Field | Of | Names |
| --- | --- | --- |
| `places` | A statement | The instructions before which it is about to execute. `start` stands for the start of the simulation, at which a process waits at an event control that is its list of triggers |
| `ends` | An event trigger, `assign`, `deassign`, `force` or `release` | The instructions before which it has executed |
| | A `disable` | The instruction that ends the block or task |
| | A block with a name or declarations | The instructions at which it is left |
| `resumes` | A statement | The instructions at which it goes on after another inside it has executed, or in a new block |
| `begins` | A procedure, a routine or a block | The instruction at which its declarations are initialized |
| `calls` | A call | The instructions that call its routine |
| `homes` | An automatic variable | The frame variable that holds it, for each body |

The places are those after `Lowerer::finishLexical` has inserted the entries and exits of scopes. The verifier checks that the rows ascend, and that every instruction and variable exists. Execution reads the list only when an application asks for one of these objects or callbacks.

**Classes of the rows (2026-12-25).** The list `modelClasses` says which storage of an object the rows of a class stand for ([VPI_SPEC](VPI_SPEC.md#objects-of-classes)). It has an entry for each class of the design that has a `vpiClassTypespec` row, in the order of the classes: the class, that row, the row and field number of each property that is not static, and the row and block number of each constraint. The constraints are listed at the class that first declares their name, since that class holds the bit of `constraint_mode` (18.9); rows of derived classes that declare the constraint again are there too. A property without one storage of its own, such as an unpacked structure, is left out. A mailbox that keeps its messages in one queue has a row without a name for this queue, of type `vpiArrayVar`, which the class gives by the relation `vpiMessages`, and its `field` entry. The text form writes a line `foreign.class <row> c<class>` with `field` and `constraint` lists of `<row>:<number>`. The verifier checks that the classes ascend and that every row, field and block exists.

A named foreign object row of a variable, and a foreign argument row, may carry the declared type of the variable as one of `logic`, `bit`, `byte`, `shortint`, `int`, `longint`, `integer`, `time`, `real`, `shortreal`, `enum`, `struct`, `union` and `packed array` (VPI_SPEC, "Objects and iteration"; the last three, and the type of a net, since 2026-12-24). The text form writes it as `var <type>` after the shape. The verifier checks that `real` and `shortreal` go with a real slot type and the others with an integral one, four-state for `logic`, `integer` and `time` and two-state for `bit`, `byte`, `shortint`, `int` and `longint`, and that `byte`, `shortint`, `int`, `longint`, `integer` and `time` have widths of 8, 16, 32, 64, 32 and 64. A row without the field keeps its original meaning.

A structure or tagged union that is not packed has no slot of its own (4.2). Its named foreign object row (2026-12-24) has `members`, the numbers of the rows of its members in the order of the declaration, with a mark for one that holds nothing, and `dims`, the dimensions of the array whose elements it is, those of arrays around it included. The text form writes a line `foreign.members "<name>"` with these dimensions and the name of each member, or `-`. The verifier checks that a member's row comes after that of its structure, belongs to one structure and has the same scope, that the dimensions of the structure are the first of the member's, and that a row has members, a slot or a scope kind but not two of them.

A structure or tagged union that dynamic arrays, queues or associative arrays hold is a container for each of its members (4.2). Its row (2026-12-25) has `containers`, how many of these arrays stand around it, those around a structure that it is a member of included, as `dims` the fixed-size arrays around the outermost of them (amended 2026-12-28, approved under the maintainer's standing approval, #299), and as its slot that of its last member with a value, the last that an operation on the whole changes. The text form writes `foreign.members "<name>" in <containers>` before the members. The verifier checks that each member has the same `dims` and at least as many containers, the outer ones of the same kinds and with the same indices, and that the slot is that of the last member.

The first character `T` in a `$dpi.call` signature denotes an imported SV task. It has no SIR result. The host consumes the C integer as disable status. The argument codes and optional declaration scope are the same as for an import function. The verifier distinguishes task and function signatures sharing a C linkage name.

An externally callable subroutine records three optional fields: `dpiExport` for the C name, `dpiScope` for its declaration scope, and `dpiSignature` for the C call shape. Ordinary bodies omit all three. Bodies in different scopes that share a C name agree on the C call shape. Verification rejects duplicate (scope, C name) pairs, invalid linkage names and mismatches with the body’s parameters or result.

Function exports use the same scalar and packed argument codes and lowercase directions as imports. The verifier checks each direction against its SV formal, the widths of packed arguments across bodies sharing a C name, and whether each formal has scalar or packed storage. A string or chandle return uses the corresponding scalar result code.

A task export starts its signature with `T`. Its SV body has task kind and a void result. The synchronous form requires a body whose verified wait flag is clear. A function export cannot use `T`. Argument direction and type codes have the same meaning as in a function export.

A named constraint block may carry an optional `orders` list of pairs of random-variable rows. A block's items and ordering pairs share its mode bit and inheritance rules. Inline and variable sets store their pairs on the set. In previously saved format-1 designs, class set-level pairs did not record a declaring block. Those pairs retain their original set-wide meaning. Verification rejects circular pairs within a block or a set and rejects an ordering endpoint that does not name a random variable.

### Line and branch instrumentation in format 1 (P12 M1)

Append three optional Design fields after `assertionSites`. `codeKinds` is
the list of selected strings in `line`, `branch` order. `codeScopes` lists
the selected roots in instance preorder with duplicates and descendants
of selected ancestors removed. Omission of a scope option selects every
root. `codePoints` is an ordered list of `CodePoint` records, tag
`codePoint`, with fields `kind` (string), `instance` (path string), `loc`
(SourceLoc), `ordinal` (uint32), `arm` (string) and `reason` (string).
Use the definitions in ASSERTION_COVERAGE_SPEC, “Code points in the
coverage file”. An empty reason means measured. With code coverage off,
all three lists are empty and omitted and no probes are emitted. The
canonical bytes of every prior design remain unchanged.

Append `CodeHit` (`code.hit`, None, Next, Custom, Other, Local). Its one
operand is a known unsigned two-state 32-bit constant indexing the point
table from zero. Increment that counter at the original execution point.
For a conditional expression the three-operand form takes the true and
false point indices followed by the existing one-bit integral condition.
Count the selected arm or both on unknown. Never re-evaluate an
expression. The instruction has no result, consumes no simulated time
and yields no event. A probe on entry must precede a suspension and
must not repeat on resumption. Store counts in the Context, never in SIR.

Verify the selection, source references, point kinds, names, arms,
reasons and uniqueness of the identities. Reject probes without a
selected kind, out-of-range indices, unmeasured targets, malformed
constants or a predicate of the wrong type. A pair must name distinct
true and false branches of the same expression in the same instance.
Keep probes as observable effects through lowering and optimization.
Update the format-1 contract inventory with the implementation.

### Toggle bindings in format 1 (P12 M3)

When `toggle` is selected, append it after any `line` and `branch` in
`codeKinds`. The front end creates toggle points from source declarations
before optimization. Append the optional Design list `codeToggles` after
`codePoints`. Omit it when empty. Each `codeToggle` contains a `slot`
(SlotId) and `first` (uint32 index into `codePoints`), in that order.
At width W it binds 2W consecutive measured rows starting at `first` to
the W bits of that slot, in the order in ASSERTION_COVERAGE_SPEC.

Verify selection, integral signal storage without unpacked dimensions,
instance, location common to a pair sequence, arm text, reason and
bounds. Require strictly increasing, nonoverlapping ranges covering
all and only measured toggle rows. Reject overflow and any `code.hit`
targeting a toggle. Preserve all prior canonical bytes without toggles.
Update the format inventory with the implementation.

### Expression instrumentation in format 1 (P12 M4)

When `expression` is selected, append it after any `line`, `branch` and
`toggle` in `codeKinds`. Append the
optional Design list `codeExpressions` after `codeToggles`; omit it when
empty. Each record gives the expression's shape in postfix over its
terms, one flag set per term (constant, four-state, may be skipped) and
`first`, the index of its first row in `codePoints`. Append `CodeExpr`
(`code.expr`): its first operand is a known unsigned two-state 32-bit
constant indexing `codeExpressions`, followed by one one-bit integral
truth value per term. A term that the program did not evaluate receives
any constant. The instruction counts at the original evaluation point,
has no result, consumes no time and yields no event. Verify shapes,
flags, row ranges, arm texts, operand count and types. Keep probes as
observable effects. Preserve all prior canonical bytes without
expressions.

Write `shape`, `terms` and `first` in that order in each `codeExpression`.
In `shape`, `t` consumes the next term and `!`, `&`, `|`, `>` and `=` stand
for logical `!`, `&&`, `||`, `->` and `<->` respectively. The list `terms`
holds one `codeTerm` per term from left to right, with the booleans
`constant`, `fourState` and `maySkip` in that order. A term may be skipped
exactly when it occurs in a right operand of a short-circuit operator.
Binding ranges must cover the corresponding rows, including constant
terms, without overlap. A whole unmeasured expression has no binding.
Reject `code.hit` on expression rows.

### FSM bindings in format 1 (P12 M5)

When `fsm` is selected, append it last in `codeKinds`. Append the
optional Design list `codeFsms` after `codeExpressions`; omit it when
empty. Each `codeFsm` contains `slot` (SlotId), `first` (uint32 index
into `codePoints`), `states` (strictly increasing known constants of the
slot's width), `arcs` (strictly increasing pairs of distinct state
indices) and the flags `other` and `unknown`, in that order. Its rows
follow `first` in the order of ASSERTION_COVERAGE_SPEC "FSM points".
Verify selection, integral storage without unpacked dimensions,
instance, a location common to the rows, arm texts, reasons, bounds and
flags against the type, and that the ranges cover all and only the
measured `fsm` rows. Reject overflow and any `code.hit` targeting an
`fsm` row. Preserve all prior canonical bytes without FSM bindings.

A state that is not one whole slot (ASSERTION_COVERAGE_SPEC, "State
machine pragmas") has the optional list `parts` after `unknown`, and
`slot` names none. Each `codeFsmPart` has a `slot`, an `offset` and a
`width` in bits; the first part is the most significant one. The states
have the sum of the widths, `unknown` is set when a slot has four
states, and all slots are in one instance.

Write each member of `states` as a `ConstId` into the design's constant
table, ordered by the unsigned value of the bits. Each member of
`arcs` is a `codeArc` record with fields `from` and `to` in that order.
Both are zero-based uint32 indices into `states`. Sort the pairs first
by `from`, then by `to`.

### Assertion points and coverage functions in format 1 (approved 2026-12-25)

When `assertion` is selected, append it last in `codeKinds`. Append the optional
Design list `codeAssertions` after `codeFsms`; omit it when empty. Each
`codeAssertion` contains `site`, an index into `assertionSites`, and `first`,
the index in `codePoints` of the first of the six consecutive rows of its
statement, in the order of ASSERTION_COVERAGE_SPEC, "Assertion points". The list
ascends strictly by `site`; several sites can have the same `first`. A statement
that is never lowered has rows without a site. With `assertion`, `front` writes
`$assert.result` for each immediate assertion, also without `foreignReflection`.
Verify the rows, the indices and the order, and reject any `code.hit` targeting
such a row.

The optional unsigned 64-bit Design field `omittedConcurrentAssertions` follows
`coverageDefinitions`. It records the number of concurrent sites omitted by
the front end. Zero is the default and is omitted from format 1.

A design that calls a coverage function (IEEE 1800-2023 40.3) has the optional
Design list `coverageDefinitions` after `codeAssertions`: a
`coverageDefinition` for each module, interface, program and package, in
ascending order of `name`, with `instances`, the rows of its instances in
ascending order. A package, and a definition that nothing instantiates, has an
empty list. The functions are system
tasks with the result `s2<32>`:

| Task | Operands |
| --- | --- |
| `$coverage.control` | control, type, extent, scope |
| `$coverage.items` | `u2<1>`, 1 for the covered items and 0 for all; type, extent, scope |
| `$coverage.save`, `$coverage.merge` | type, a `string` |

Control, type and extent are `s2<32>`. The scope is a `string`, or a constant
`u2<32>`: a row of `instances`, or `kNone` for `$root`. A design without a call has
neither the list nor the tasks, and all prior canonical bytes are preserved.

### Sampled inputs of real types

A `sampledInput` may bind a whole `real` or `shortreal` slot, or a whole fixed unpacked array of them (added 2026-12-28 under the maintainer's standing approval, #465). All range fields are zero, and the private slots, `initial` and `elementInitials` have the type of the source. `$stable` and `$changed` compare such values with `eq` and `ne`.

### Fixed unpacked arrays in sampled inputs

A `sampledInput` may bind a whole fixed unpacked array of integral elements. All four range fields following the source slot are zero in this case. The private current and history slots have the same element type and declared dimensions as the source. Copy every element before any new sample is published. A guard selects from these slots with `load.elem`. The optional format 1 list `elementInitials` after `clock` holds one constant ID per element in declaration order, with the same type as `initial` and the first ID equal to `initial`. When omitted, repeat `initial` for all elements. Scalar bindings omit the list and keep their existing representation.

### Samples of containers

`sampledInput` may bind a whole container of integral elements in static storage: a queue, a dynamic array or, since 2026-12-27, an associative array (approved under the maintainer's standing approval). A slot with dimensions and a container of rows or of containers are not bound. A predicate loads the private slot and reads it with `container.size`, `container.read` and `assoc.find`, on loaded values only; a bit-stream cast to an integral type as wide as one element is lowered to these too. All range fields are zero. The current and history slots have the same container type and are private. Use the empty container constant for `initial`. For a constant declaration initializer, `elementInitials` lists the element constant IDs in index order. An absent list means empty. An associative array has no such list.

A function that a predicate calls may load integral slots, elements of them and containers of integral elements; these are read as they are when the predicate runs (16.5.1, 16.6). `front` gives a `const` cast in a predicate such a function, named `$current.N`.

Capture a value in Preponed. Later changes to the source elements or length leave the current and historical values intact. When the guard evaluates the cast, check for exactly one element with `container.size`, read it with `container.read` and convert to the result type. Any other length raises the same `design.error` as a procedural cast. A cast that is never evaluated raises no size error. This excludes associative arrays, fixed rows, nested containers and mutation. IEEE 1800-2023 6.22.4, 6.24.3, 16.5.1, 16.8.1 and 16.12.18.

### History clock conditions in format 1 (P16 M1)

After `earlier`, `sampleClock` has the optional list `guards`. Omit an empty
list to preserve existing bytes. List at most two subroutine IDs, the event
`iff` condition and the third argument of `$past`, in that order, leaving
out absent conditions. Verify each ID names a one-bit guard in the same
instance, uses only static integral condition operations and depends on
neither a caller's frame nor internal sample storage.

### Indices of clocking inputs in event-controlled NBAs (P16 M1)

In format 1 an `nbaWatchEvent` may have `indices` after `guard`, a list of
`NbaValueId` ordinals into the containing layout. Omit an empty list.
At registration copy each named integral value, including all X/Z bits.
Supply the same values to each invocation of the watch as input arguments
in list order. The watch is an automatic, nonwaiting function with no
enclosing activation. Require one integral input of the exact captured
type per ordinal and reject invalid ordinals. Guards still take no
arguments. The pending registration owns the copies until its existing
callback release point (SCHEDULER_SPEC, 14.15 event controls).

### History event lists in format 1 (P16 M1)

The first term retains the `range`, `edge` and `guards` of `sampleClock`.
Append the optional list `alternatives` of `sampleEvent` records in source
order, each with `range, edge, guards`. Omit empty lists. Use the same
verification for every term, including the first. Require a valid static
integral scalar or packed range, no unpacked dimensions, one of the four
event kinds and at most two guards following the rule above. All terms
use the same previous and earlier samples.

### A clocking event slot in format 1 histories (P16 M1)

A `sampleClock` or `sampleEvent` can also refer to the entire event slot
of a declared clocking block. Require a zero element and bit offset,
zero counts, and the unqualified edge kind. Resolve the event at setup.
Keep the same guards, verification of conditions and sharing rules.
Reject any other event slot as a history clock.
