# P5.1 proposal: associative arrays as values, and read-modify-write of entries

[日本語](p5-associative-values-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `2dd87233`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It completes part of slice 3 of the [associative-array proposal](p5-associative-arrays-proposal.md) and amends SIR_SPEC 5.8 as given in "Specification changes".

## Why

After the static properties of parameterized classes, 16 of the 73 places that UVM's short sets reach are associative arrays, 15 of them used as whole values or with an increment or compound assignment of an entry ([ledger](p5-uvm-bringup.md)): `m_total_count[obj] += count` (`uvm_objection`), `seed_table[type_id] = ...; count[type_id]++` (`uvm_misc`), `begin_node.m_predecessors = with_phase.m_predecessors` (`uvm_phase`), `get_connected_to(list1)` with an output argument (`uvm_port_base`), and the like. kirimasim reports all three forms.

## The rules

What the standard says (1800-2023 7.8.7, 7.9.9, 7.9.10, 13.5):

- **Read-modify-write (7.8.7).** An increment, a decrement or a compound assignment of a missing entry makes the entry first, with the element's default, before it is read; the read therefore finds it and gives no warning.
- **Assignment (7.9.9).** Assigning an associative array to another of a compatible type with the same index type (slang checks the types) clears the target and then copies every entry of the source into it. An element that is itself a container is copied as a value, so the two arrays stay apart.
- **Arguments (7.9.10, 13.5).** By value, the formal is a local copy. By `ref`, it is the actual array. An `output` formal starts empty and its entries replace the actual's on return; an `inout` formal starts as a copy of the actual and is copied back.

## Where it is implemented

`front` only; SIR, kernel and VM already have what is needed (`container.assign` and `assoc.cell` take associative rows, SIR_SPEC 5.8):

- `Lowerer::allocateEntry`, called by the increment and decrement operators and by compound assignments, emits `assoc.cell` for a missing entry and does not keep the reference; the read and the write then go through the key as for any element.
- `Lowerer::lowerAssignment` assigns a whole associative array as it assigns the other containers (`container.assign` of a snapshot of the source).
- `Lowerer::refOf` passes a whole associative array to a `ref` formal as it passes the other containers (`ref.make` of the variable). By-value, `output` and `inout` arguments already copy containers.

What stays unsupported, with a diagnostic: assignment patterns and `'{default: ...}` (7.9.11), parts of an element (`a[k][3] = 1`), read-modify-write of an element of a class type (no operator applies to it), and a whole associative array held by a class property as a `ref` actual, as for the other containers.

## Specification changes

SIR_SPEC 5.8 gains, after the paragraph on entries by reference: "An increment, a decrement or a compound assignment of an element makes a missing entry first with `assoc.cell`, whose reference it does not keep, and then reads and writes the element through its key (7.8.7). A whole associative array is assigned with `container.assign` and passed to a `ref` formal with `ref.make`, as the other containers are (7.9.9, 7.9.10)."

## Tests

A generated matrix (`tools/gen_associative_values_matrix.py`, in `tests/suite/containers/`): the key (int, string, class handle) × the place of the array (module variable, automatic variable, class property). Each design increments and compound-assigns missing and existing entries, assigns whole arrays and changes the copy, copies an array of queues and changes the copy's queues, and passes arrays by value, by `ref`, as `output` and as `inout` (by value only for a class property); every design expects no warning. The CLI test of structure keys moves its copy, increment and compound cases from the rejected ones to an accepted one. Mutants: a read-modify-write that reads before making the entry, and a whole associative array that is no `ref` actual.

## Recommendation

Implement as described.
