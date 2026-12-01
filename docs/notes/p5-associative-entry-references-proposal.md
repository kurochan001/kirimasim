# P5.1 proposal: references to associative-array entries

[日本語](p5-associative-entry-references-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `1b8ab156`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is the first part of slice 3 of the [associative-array proposal](p5-associative-arrays-proposal.md): entries whose element is itself a container, and entries passed by reference. It amends SIR_SPEC and RUNTIME_ABI as given in "Specification changes".

## Why

After slices 1 and 2, the first diagnostic of the UVM stage 0 test is a nested associative array, `uvm_policy::recursion_state_e m_recur_states[uvm_object][uvm_recursion_policy_enum]` (`uvm_printer.svh:150`), and 5 of its 22 diagnostics are associative arrays whose elements are associative arrays (`uvm_printer`, `uvm_recorder`, `uvm_copier`, `uvm_comparer`, `uvm_component`). The short sets also index associative arrays of queues (`uvm_resource_pool`'s `table_q_t rtab[string]`). Writing `aa[k1][k2] = v` or `aa[k].push_back(x)` changes the container held by the entry `aa[k1]`, which needs a reference to that entry; kirimasim makes none ("reference to an associative array element").

## The rules

1. **Container elements.** An element of an associative array may be a dynamic array, a queue or an associative array of the kinds already supported. A read of a missing entry gives an empty container, with the warning of 7.8.6.
2. **Allocation by reference (7.8.7).** An entry that does not exist is created, with the default value of its element, when it is the target of an assignment through a select (`aa[k1][k2] = v`), the receiver of a method that changes its container (`aa[k].push_back(x)`, `aa[k].delete()`), or the actual of a `ref` argument. A key with X or Z creates nothing, gives the warning of 7.8.6, and the write through it is ignored.
3. **Out of scope.** Elements that are unpacked structures, the read-modify-write operators on entries (`aa[k]++`, `aa[k] += v`) and a whole associative array as a `ref` argument stay unsupported.

## Where it is implemented

- `sir`: `%r:ref<...> = assoc.cell !T, <receiver ref>, <key parts>...` gives a reference to the element of the entry with this key, creating the entry first when it does not exist. Its result type is that of `container.cell` for the same element type. The verifier checks the row, the receiver, the key parts and the result type.
- `front`: `Lowerer::referencePlace` makes `assoc.cell` for an element of an associative array, where it now reports "reference to an associative array element"; `Lowerer::associativeType` accepts container elements. `Lowerer::refOf` no longer rejects an element of an associative array as a `ref` actual.
- `kernel`: an entry cell holds the key words and then the element words. A cell reference can name a word of its cell: `Heap::storeNested` gains a form that takes the word, and the existing form keeps its single-word rule.
- `vm`: a heap reference carries the word where its target starts (bits 33 to 59 of the reference's second word; 0 for every existing reference). The four places that read a heap reference (`receiverType`, `readReceiver`, `storeReceiver`, and loads and stores through element references) add it. `assoc.cell` uses `Heap::locateKey`, inserts the entry with the element's default when it is missing, and returns the reference.
- `codegen`, the collector: nothing. A heap reference is published as the root of its cell, whatever word it names.

## Specification changes

- SIR_SPEC 5.8: container elements and `assoc.cell`, added to format 1 by the rule of section 1.
- RUNTIME_ABI 6: a cell reference may name a word inside its cell; `Heap::storeNested` at a word.

## Tests

A generated matrix (`tools/gen_associative_entry_matrix.py`) in `tests/suite/`: the element container (associative array, queue, dynamic array) × the outer key (integral, string, class) × the operation (element write through the entry, each changing method, `delete` of the inner and the outer entry, reads of missing entries, `foreach` over both levels) × the place (module variable, class property). A `ref` argument to an entry of integral elements, both existing and missing (7.8.7). Mutants: `assoc.cell` that names the key word instead of the element, and one that does not insert a missing entry.

## Recommendation

Implement as described; unpacked-structure elements and the read-modify-write operators come with containers of unpacked structures generally.
