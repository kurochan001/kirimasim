# Member defaults in containers of structures — proposal

[日本語](struct-container-defaults-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `c6069a43`. Status: **approved on 2026-12-12**, all five items as recommended. Issue #203: queues, dynamic arrays and associative arrays whose elements are unpacked structures with member defaults (7.2.2) are rejected by the front end, and UVM 1800.2-2020.3.2 needs them. The [P5.1 design](p5-struct-containers-proposal.md) left member defaults unsupported. The maintainer chose design A: each member container carries its member's default as its own element default, and every place that makes an element without a given value, or reads one that does not exist, takes it from there. This note gives where the default lives, the paths that use it, the first slice and the change of SIR_SPEC.

## What the code shows

- **Front.** `structContainerSlots` and `structContainerFrameVars` (`src/front/lower_struct.cpp`) and the container-of-structures branch of class lowering (`src/front/lower_class.cpp`) report "container of unpacked structures with member defaults" when `hasMemberDefaults` holds. Each member container's type comes from `wrapLevels` (`src/front/lower_container.cpp`), which has six callers: those three, `ref` formals (`src/front/lower_sub.cpp`), virtual-slot parameters (`lower_class.cpp`) and the `%p` layout (`lower_pattern.cpp`). The last three do not check for defaults: the formal of UVM's `order(ref uvm_reg_bus_op q[$])` gets its rows without one, while its actual is rejected.
- `structLeaves` (`src/front/lower.cpp`) already marks a leaf whose value a member declaration supplies (`Leaf::initialized`), and slots and frame variables use that mark to keep `--init-values` off such leaves. slang's `UnpackedStructType::getDefaultValue` gives each member its folded initializer, and `assignAggregate` already flattens that value to leaves for the `?:` merge (11.4.11).
- **Kernel.** Each word of a heap layout has an `initial` value (`HeapWord`, `src/kernel/include/kirimasim/kernel/heap.h`). `Heap::defaults` fills from it, and it is what `Heap::clone` gives the cells after a copied prefix (`new[n]`, `new[n](a)`), what `Heap::readCell` gives for no cell (out-of-range reads through `Heap::read`, new associative entries in the VM's `associativeCell`), and what `Heap::pop` gives on an empty queue. `Heap::addLayout` accepts any integral or real `initial` within the word's mask, refuses a nonzero one on string, object, event and nested-container words, and counts `initial` when it decides that two layouts are equivalent, which `Heap::copy` and `Heap::construct` require. The C ABI already carries it (`kirima_heap_word.initial`, `container_abi.cpp`).
- **Heap plan.** `HeapPlan::compile` (`src/vm/heap_plan.cpp`) builds each container row's layout with `words`, which sets `initial` from the value type alone: x for four-state, 0 otherwise.
- **VM.** Four places use the value type's default (`fillDefault`) instead of the layout's: a missing or X-keyed associative read (`associativeAccess`), a container instruction whose receiver is a missing parent (the null-receiver branch of `executeContainer`, which gives a pop its result), a load through a null element reference (`executeHeapRef`), and a `rand` queue grown by `randomizeObject`. With `--init-values` other than `x`, `container.new` has `Heap::construct` replace the fresh four-state words of every row (`freshHeapWord`).
- **Generated code.** None: a process that touches a heap value stays on tier 1 (CODEGEN_SPEC, `heap-value`).

## Where an element is made or read without a value

| Path | Rule | Today | Default used |
| --- | --- | --- | --- |
| `d = new[n]`, and the padding of `new[n](a)` | 7.5.1 | `lowerAssignment` → one `container.new` per member → `Heap::construct` | layout |
| An associative entry made by a write through another member | 7.8.7 | `storagePlace` → `assoc.cell` on each sibling → `associativeCell` | layout |
| An entry made by an increment or compound assignment | 7.8.7 | `allocateEntry` → `assoc.cell` | layout |
| An invalid index on a queue or dynamic array | 7.4.5, 7.10.1 | `loadStorage`, `loadPlace` → `container.read` → `Heap::read` | layout |
| `pop_front` or `pop_back` of an empty queue | 7.10.2.4, 7.10.2.5 | `structContainerPop`, `lowerStructQueueMethod` → `Heap::pop` | layout |
| A missing or X-keyed associative entry | 7.8.6 | `container.read` → `associativeAccess` | value type |
| A pop through a missing parent | 7.4.5 | null-receiver branch of `executeContainer` | value type |
| A load through a null element reference | 7.4.5 | `executeHeapRef`; members have no such references yet | value type |
| A `rand` queue grown by `randomize` | 18.4 | `randomizeObject`; containers of structures are never `rand` | value type |

`push_back`, `push_front` and `insert` of whole structures, whole-element writes (a queue write at its size appends), whole-container assignment, copies, assignment patterns and locator results all carry given values (7.10.2.7 for `push_back`), so no default is involved.

## Where the default lives

- **(a) On the container row (recommended).** `sir::TypeEntry` gains `ConstId elementDefault` (`kNone` for none), on dynamic-array, queue and associative rows whose element is not itself a container. The heap plan puts it in the layout's `initial`, so every kernel path above takes it with no kernel change. It follows the row into nested containers, copies, snapshots and `ref` bindings, as the capacity does. A row already holds constants (`EnumItem::value`).
- (b) Only in the kernel layout: the heap plan reads nothing but SIR, so SIR must say it somewhere anyway.
- (c) On the slot, frame variable or class field: an inner container of a nested one is made by the kernel from the inner row, with no declaration in reach, and a `ref` formal's row must match its actual's.

Member defaults are constant expressions (7.2.2), so a constant suffices. The rules of the row:

- **When it is recorded.** For a leaf with `Leaf::initialized`, and only where it changes what an element holds: when the value differs from the type's own default (Table 7-1), or when the leaf is four-state, whose own default `--init-values` replaces while a declared one it does not (CLI.md 2.2). So handle members (whose only constant is null), `""`, and UVM's two-state `data = 0` record none, and the last keeps today's rows exactly.
- **Identity and equivalence.** The front does not intern constants, so rows are interned by the default's value: `containerRow`, `associativeRow`, `unboundedContainerType` and `sequenceBufferType` compare it. `sir::equivalentValueTypes` compares it at every level as it compares `fixedRow` (capacities still do not count), which matches the kernel, whose layout equivalence counts `initial`. Every row the front makes for a member's elements is therefore made from the member's row: the per-member buffers of `structLocator` (`src/front/lower_array.cpp`) today come from `sequenceBufferType` of the bare element type, and their `container.copy` into the member container would then be rejected by the verifier, or by `Heap::copy` with `InvalidHandle`. The alternative, equivalence that ignores defaults as it ignores capacities, needs a change of `Heap::addLayout` and turns a missed row into a silent difference; it is not recommended.
- **Verifier.** `checkOwnData` allows the field only on these three kinds; the constant exists, has the row's element value type exactly, is integral, real or shortreal, and is not the type's own default unless the element is four-state.
- **Text and format.** The diagnostic text adds ` default=<constant>` to the row. Format 1 gains the optional field `elementDefault`, written only when present, so no existing document changes in its bytes and a reader that does not know it rejects a document that has it (SIR_SPEC 1, as for 5.11's fields); `docs/spec/sir-v1-contract.txt` marks it `?`. Optional fields are new for a kind-tagged record (not confirmed below).

## The one place in each tier

- **Front:** `structLeaves` gives each leaf its default value together with `initialized`, taken from slang's default value of the structure (the value `assignAggregate` flattens), and `wrapLevels` takes the leaf, so all six callers make the same rows. The three rejections go.
- **Heap plan:** `words` takes the row's constant for the element words of `HeapPlan::compile`.
- **VM:** one helper gives a heap type's element default from its layout (`Heap::readCell` of no cell, the element words after the key words of an associative cell); the four value-type places above use it. `container.new` passes no `--init-values` words for a row with a default.

## First slice

Every leaf type that the kernel layout can hold: two-state and four-state integral (packed values and enumerations included), real and shortreal, in queues, dynamic arrays, associative arrays and nests of them, held as module variables, automatic variables, class properties and arguments. The issue's example passes as soon as its declaration lowers, since each element it makes has a given value; the matrix below tests the default itself.

Unsupported with a diagnostic after it: a string member's default other than `""`, whose word in a layout can hold no string (a later slice, changing `Heap::addLayout` and string rooting); a default on a member that is an unpacked array or a dynamic container (array members are already unsupported in these containers, and SIR has no nonempty container constant); a member initializer that slang has not folded to a constant, since its default value would then silently fall back to the type's own. The user default of 7.9.11 (`'{default: ...}`) is separate and stays unsupported.

## Class properties

- A container-of-structures property with member defaults is covered by the same change: its fields' types come from `wrapLevels`, and its containers start empty.
- The second rejection in `lower_class.cpp` is for a single structure as a property ("class property of a structure with member defaults"), not for an array; arrays of structures as properties are rejected regardless, just before it. That case holds no container: it needs the object's construction to apply the defaults. `beginClassConstructor` calls the same `memberDefaults` that slots and frames use, for a property without an initializer, and issues `object.init` for the leaves with a default; those leaves are marked `hasInitializer`, as the construction checks of `src/sir/classes.cpp` require. Recommended as a separate commit with its own matrix rows.

## The change of SIR_SPEC

**1.** In 4.2, at the end of the bullet "Dynamic containers whose elements are unpacked structures":

> **Member defaults (approved <date>, [proposal](../notes/struct-container-defaults-proposal.md)):**
> the container of a member that has a default (7.2.2), or that lies inside a
> member that has one, carries that default as the element default of its
> innermost row (4.3), at every nesting. An element that the container makes
> without a given value takes it: those of `new[n]` and the padding of
> `new[n](a)` (7.5.1), and an associative entry made by a write through a
> select or by a read-modify-write (7.8.7). A read of an element that does not
> exist takes it too: an invalid index (7.4.5), a missing associative entry
> (7.8.6) and a pop of an empty queue (7.10.2). Values written into the
> container keep theirs. A string member's default other than `""` stays
> unsupported.

**2.** In 4.3, a bullet after the table:

> - **Element defaults (approved <date>):** a dynamic-array, queue or
>   associative-array row whose element is not a container may hold an element
>   default, a constant of its element value type, integral, real or shortreal,
>   that a new or missing element takes instead of its type's default (4.2). It
>   is held only where it changes an element: when it differs from the type's
>   default, or when the element is four-state, since `--init-values` does not
>   replace a declared default. Two rows are the same only with equal defaults,
>   and equivalent element types (5.8) have equal defaults at every level.
>   Format 1 has it as the optional field `elementDefault` (section 1); the
>   text form writes ` default=<constant>`.

**3.** VALUE_SEMANTICS 3.11, at the end of the bullet on invalid indices: "When the element is an unpacked structure, a member that has a default (7.2.2) reads as that default (Table 7-1)."

## Tests

- A generated matrix, `tools/gen_struct_container_default_matrix.py` (VERSION 1), in `tests/suite/containers/`: the container (queue, dynamic array, associative array by `int` and by `string`, an associative array of associative arrays) × the operation (`new[n]`, growing and shrinking `new[n](a)`, an invalid index read whole and by member, pops of an empty queue, a missing associative read whole and by member, a member write that makes an entry as in 7.8.7's example, `++` and `+=` on a missing entry, delete then a new entry, a copy of the whole container, and push, insert and whole writes as controls that keep their values) × the place (a module variable, an automatic variable of a task, a class property) — plus the container given to a `ref` formal of a function and of a virtual method that does the operations, UVM's shape. One structure holds every member type: a two-state member with a default, a four-state member whose default has x and z bits, a four-state member without one, an enumeration, a nested structure with an inner default and one whose outer initializer overrides it, a real member (not in associative arrays, whose elements cannot be real), a class handle and a string without defaults.
- Rows with `:args: --init-values=zero`: the four-state member without a default reads 0 in elements of `new[n]`, the declared defaults keep their values, and invalid reads still give Table 7-1 (CLI.md 2.2).
- Expected outputs are written from 7.2.2, 7.4.5, 7.5.1, 7.8.6, 7.8.7, 7.10.2 and Table 7-1, never from kirimasim's output; a missing read's warning is checked with `:expected_stderr_regex:`. Unit tests cover the verifier's rules, the text and format 1 round trip, the heap plan's `initial` and `associativeAccess` on hand-built SIR.
- A mistake in `tools/mutants.py`: `HeapPlan::compile` builds the element words without the row's default. The `new[n]`, pop, invalid-read and new-entry rows catch it.
- No existing expectation changes: no test expects the rejection, and no existing row gets a default.

## Overlap with the other agent

When read, the other agent's two working copies (one at `main`'s `c6069a43`, one at `da750929`, already in `main`) had no uncommitted changes. The last five commits on `main` that touch `src/vm/vm.cpp` and `src/kernel/heap.cpp` (`f43e934e` to `c6069a43`) are heap tracing and root reuse: `Heap::addLayout`'s typed-word index, marking, and the VM's `collectRoots` and `rootWords`. `design.h` and `types.cpp` changed on 2026-12-11 for range propagation (`b91a7117`), in other functions. The first slice needs no change of `heap.cpp`; in `vm.cpp` it touches `associativeAccess`, `executeContainer`, `executeHeapRef` and `randomizeObject`, away from the root code.

Recommended order, one commit per purpose: (1) now, the SIR field with verifier, text form, equivalence, contract, unit tests and the specification text; (2) after Codex's `vm.cpp` and `heap.cpp` work is on `main`, the heap plan and the VM, which read the field, tested on hand-built SIR; (3) the front, which makes the field, with the matrix, the mistake and a CHANGELOG line; (4) the class property of a structure; (5) later, string defaults, which change `heap.cpp`, after Codex's tracing work.

## Not confirmed

- That 7.5.1's "default value for their type" includes member defaults. Table 7-1 gives them for nonexistent entries and 7.8.7's example for new associative entries; the issue reads 7.5.1 the same way. Running Icarus Verilog 13.0 and Verilator on the `new[n]` rows would show how others read it, as a reference only.
- Whether slang folds every member initializer to a constant: `UnpackedStructType::getDefaultValue` falls back to the type's default without one. A unit test with a parameter and a constant function in a default would show it.
- UVM 2020.3.2's source is not on this machine. The issue gives `data = 0`; in 2020.3.1, `uvm_reg_data_t` is a two-state `bit [63:0]` and `uvm_reg_map::do_bus_access` passes `accesses` to `policy.order`, whose formal is `ref uvm_reg_bus_op q[$]`. Whether 2020.3.2 keeps both is checked by reading its `uvm_reg_map.svh` and `uvm_reg_model.svh`.
- Whether format 1's writer and `tests/tools/check_sir_schema_drift.py` treat an optional field of the kind-tagged `typeEntry` as they treat those of untagged records; a round-trip unit test shows it.
- Whether every null heap reference that `executeHeapRef` loads carries its layout. If not, that path keeps the value type's default; no construct of the first slice reaches it.
- A member write at a queue's size, `q[q.size()].m = v`, appends nothing today (`container.cell` gives no cell there), while 7.10.1 makes a write to `Q[$+1]` legal. Whether such a write should append an element whose other members take their defaults is a separate question for its own issue.

## What it changes

- SIR_SPEC 4.2 and 4.3 and VALUE_SEMANTICS 3.11 in both languages; `docs/spec/sir-v1-contract.txt`.
- `src/sir` (`design.h`, `records.def`, `verify.cpp`, `types.cpp`, `text.cpp`), `src/vm` (`heap_plan.cpp`, `vm.cpp`), `src/front` (`lower.cpp`, `lowerer.h`, `lower_struct.cpp`, `lower_container.cpp`, `lower_array.cpp`, `lower_class.cpp`, `lower_sub.cpp`, `lower_pattern.cpp`); `src/kernel`, `src/codegen` and the C ABI unchanged.
- New tests, the generator and the mistake; the CHANGELOG.

## Approvals this note needs

1. Design A with the default on the container row, recorded only where it changes an element, and part of row identity and equivalence (recommended).
2. The change of SIR_SPEC 4.2 and 4.3 and of VALUE_SEMANTICS 3.11, in both languages (recommended).
3. The first slice, with nonempty string defaults later (recommended).
4. The single structure as a class property, as a separate commit (recommended).
5. The matrix, the mistake and the order of the commits (recommended).
