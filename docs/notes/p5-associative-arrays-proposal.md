# P5.1 proposal: associative arrays

[日本語](p5-associative-arrays-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `b99046f3`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is the proposal for the first blocker of P5.1 ([P5 plan](p5-plan.md#p5-1), work order step 5): the rule, the one place that implements it, and the matrix. It amends SIR_SPEC as given in "Specification changes".

## Why

Every short-set test of kirimasim-uvm-tests stops first at an associative array (`uvm_policy.svh:51`), and associative arrays are 62 of the 176 unsupported places that the short sets reach ([bring-up ledger](p5-uvm-bringup.md#everything-each-stage-meets)). The library declares them with integral, string and class-handle keys, with integral, string, class-handle and container elements, almost all as class properties, and calls their methods throughout.

## What exists

SIR_SPEC 5.8, "P2 associative arrays with structure keys": keys that are packed or unpacked structures, integral or string elements, indexed write, read with a warning for a missing entry or an X/Z key, and `foreach`, in kernel storage owned by the Context. Built-in methods give an "unsupported" diagnostic, and so do every other key type, class properties of container type and class handles as keys or elements.

## Plan in three slices

1. **Integral and string keys, and the methods** (this proposal implements it). Keys of every integral type (two-state and four-state, signed and unsigned, enumerations) and `string`, besides the structure keys; elements as today. The built-in methods of 7.9: `num` and `size`, `delete` with and without an index, and `exists` for every key kind; `first`, `last`, `next` and `prev` for every key kind but unpacked structures.
2. **Containers as class properties, and class handles as keys and elements.** A class property of a dynamic container type (associative array, queue, dynamic array), and class handles as associative keys and as elements of any container. The collector then has to trace object handles held in containers and container handles held in objects; that is an amendment of RUNTIME_ABI 6 and needs its own proposal. UVM's first blocker, `uvm_object m_extensions[uvm_object_wrapper]` as a class property, closes with this slice.
3. **The rest of 7.8 and 7.9.** The wildcard index (`[*]`), default values (`'{default: ...}`) and associative literals (7.9.11), elements that are themselves containers or unpacked structures, and `first`, `last`, `next` and `prev` with unpacked structure keys (the index variable is then a whole unpacked structure).

## Slice 1: the rules

- **Keys (7.8.4, 7.8.2).** An integral key is compared numerically, signed or unsigned as its declared type is; a string key by unsigned byte order, a shorter string before a longer one that begins with it; an enumeration by its value. A key with X or Z in a four-state type is invalid. Each entry keeps an independent copy of its key. A key argument of a method is converted to the key type.
- **`num()` and `size()` (7.9.1)** return the number of entries as `int`.
- **`delete()` (7.9.2)** removes every entry; `delete(index)` removes that entry and does nothing when it does not exist.
- **`exists(index)` (7.9.3)** returns 1 when the entry exists and 0 otherwise.
- **`first`, `last`, `next`, `prev` (7.9.4–7.9.7)** with a `ref` index variable: when there is such an entry they assign its key to the variable and return 1; otherwise they return 0 and leave the variable unchanged. `next` and `prev` read the variable's current value, converted to the key type, as the index to start from.
- **A narrower index variable (7.9.8).** When the variable is integral and narrower than the key type, the assigned key is truncated to it and the method returns −1 instead of 1. This is implemented, but slang at the pinned commit rejects such an argument ("connects to 'ref' port of inequivalent type"), although 7.9.8 asks only that it be assignment compatible; kirimasim does not loosen slang's diagnostic, so the case is not reached or tested yet. A report to slang is drafted for the maintainer.
- **An invalid key in a method (kirimasim's rule).** The standard gives a warning and the default for a read with an X or Z key (7.8.6), and says nothing for the methods. kirimasim treats such a key in a method as absent, with the same warning as a read: `exists` returns 0, `delete(index)` does nothing, and `next` and `prev` return 0 and leave the variable unchanged.

## Where it is implemented

- `front`: `Lowerer::associativeType` accepts integral and string keys; `Lowerer::lowerAssociativeMethod`, which `Lowerer::lowerContainerMethod` calls for an associative receiver, lowers the methods from the instructions below and the existing `container.size`, `container.clear` and `container.read` (the key at a position, as `foreach` already uses).
- `sir`: four instructions in the container range of `ops.def`, checked by the verifier.
- `vm`: `assoc.find`, `assoc.next` and `assoc.prev` on the existing `Heap::locateKey` (the lower bound of a key), and `assoc.erase` on `Heap::erase`.
- `codegen`: nothing. A body with a container instruction stays on the VM, as today (`HeapValue`).

## Specification changes

SIR_SPEC 5.8 gains a subsection "P5.1 associative arrays with integral and string keys", with the rules above, and four instructions:

| Instruction | Operands and result |
| --- | --- |
| `assoc.find` | An associative value and the key parts; result `s2<64>`: the position of the entry with this key, or −1 when there is none or the key is invalid |
| `assoc.next` | The same; the position of the first entry whose key is greater, or −1 |
| `assoc.prev` | The same; the position of the last entry whose key is less, or −1 |
| `assoc.erase` | `!T`, captured `ref<!T>` and an integral position; removes the entry there; a position that is no entry's does nothing; no result |

SIR_SPEC 1 (the paragraph on `sir::formatVersion()`) gains a rule for format 1: an instruction may be added to format 1 when no existing document changes in its bytes or its interpretation; a reader that does not know it rejects the document before execution, as it rejects any unknown instruction. The four instructions above are the first such additions.

## Tests

A generated matrix (`tools/gen_associative_methods_matrix.py`) in `tests/suite/`: the key kind (two-state and four-state integral types of several widths, signed and unsigned, an enumeration, a string, a packed structure) × the method (each of the above, and `foreach`) × the place of the array (a module variable, a static and an automatic local of a task) × the cases (an empty array, a missing key, the smallest and largest keys, an X/Z key in a four-state type). The expected output is computed in the generator from the rules above, without kirimasim. Mutants: `next` that also returns an equal key, and `delete(index)` that removes the neighbouring entry.

## Recommendation

Implement slice 1 now; write slice 2's proposal next, with the collector's amendment of RUNTIME_ABI 6.
