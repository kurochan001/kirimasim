# P5.1 proposal: class handles in associative arrays, and containers held by objects

[日本語](p5-associative-class-handles-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `81339c10`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is slice 2 of the [associative-array proposal](p5-associative-arrays-proposal.md), whose slice 1 (integral and string keys, and the methods) is implemented. It amends SIR_SPEC, RUNTIME_ABI and UNSPECIFIED_BEHAVIOR as given in "Specification changes".

## Why

UVM's first blocker, `uvm_object m_extensions[uvm_object_wrapper]` (`uvm_policy.svh:51`), is a class property indexed by a class handle with class-handle elements. Of the 62 associative arrays that the short sets reach ([record](../measurements/2026-12-02/uvm-unsupported-places.json)), 41 have keys other than `string`, `int` and `int unsigned`, 34 of them class handles, and 26 have elements of class types or of other types that are not integral or string; almost all are class properties. After slice 1, an associative array held by a class property can be read, searched and iterated (`num`, `exists`, `first` to `prev`, `foreach`, element reads), as these read its value; an element write or `delete` cannot, because they change the container through a reference to the place that holds it, and kirimasim makes no reference to a class property ("reference to a class property", "whole class array property"). The same holds for queues and dynamic arrays held by objects (`o.q.push_back(x)`, `o.d[i] = v`), which UVM uses throughout.

## What exists

- A class property of a container type: its declaration, whole assignment and reads. The object's field is a heap cell holding the container's handle (RUNTIME_ABI 6).
- Queues and dynamic arrays of class handles. The cell layout marks the words that hold object handles, and the collector traces them.
- A reference to a heap cell as a container receiver (`container.cell`, for nested containers), used by the same receiver operations as a reference to a variable.

## The rules

1. **Class keys (7.8.3).** A key is a handle of the index class or of a class derived from it; null is a valid key. The standard leaves the order to the implementation, deterministic but arbitrary. kirimasim orders the keys by the order in which their objects were created, the identity that `object.id` gives, with null first. An entry holds its key's object as it holds its element.
2. **Class-handle elements.** An element may be of a class type. A read of a missing entry gives null, with the warning of 7.8.6.
3. **Containers held by class properties, as receivers.** An element write, `delete` with or without an index, and the queue methods that change the queue (`push_back`, `push_front`, `insert`, `pop_front`, `pop_back`), on an associative array, queue or dynamic array held by a class property, change the container that the property holds, as for a variable. This covers `o.p` and an unqualified `p` inside a method of the class, and nested selects such as `o.q[i].push_back(x)`. It does not cover a `ref` argument that names a class property (P5.1 C, H4), whose reference can outlive the statement; that stays unsupported.

## Where it is implemented

- `front`: `Lowerer::associativeType` accepts class-handle keys and elements. `Lowerer::containerReference`, which the receiver of every container operation goes through, makes `object.ref` for a place in an object; `Lowerer::referencePlace` for other uses (`ref` arguments and the like) keeps the diagnostic.
- `sir`: `object.ref !cN.fieldK, <receiver>, <index>...` gives `ref<!T>` to a field of container type `!T`, with an index for each fixed dimension of the field. The verifier checks the field, its type and the indices, and that the result is used only as the receiver of container instructions or by `load.ref`; with the rule that temporaries do not cross waits (SIR_SPEC 5.1), the reference never outlives the step of the process that makes it, which is what keeps `ref` arguments out.
- `kernel`: `Heap::objectCell` gives the cell of a field (or of one element of a fixed array field) that holds a container. `KeyPart` gains a kind for object handles, which `Heap::locateKey` compares by identity (`Heap::objectId`), null first.
- `vm`: `object.ref` gives the same kind of heap-cell reference as `container.cell`, so the receiver operations do not change. Key and element words of class type go through the same object-word conversion as the elements of queues.
- `codegen`: nothing. Bodies with container or object instructions stay on the VM.
- The collector: nothing. Handles in keys and elements are object words of the cell layout, traced as queue elements are. Collection may run between completed VM instructions, with references among the roots (RUNTIME_ABI 6, transient-value amendment); the reference that `object.ref` gives is a heap-cell reference like that of `container.cell`, so it is published and keeps its cell alive in the same way.

## Specification changes

- SIR_SPEC 5.8, "P5.1 associative arrays with integral and string keys", gains class-handle keys and elements, and `object.ref`, added to format 1 by the rule of section 1.
- RUNTIME_ABI 6 states that an object field holding a container is a cell that a receiver reference may name, within one process step.
- UNSPECIFIED_BEHAVIOR 6.10 gains J8: the order of class keys, with the "approved" status of this proposal.

## Tests

- A generated matrix (`tools/gen_associative_class_matrix.py`) in `tests/suite/`: the key (a class, a derived class's objects in a base-class index, null) × the element (integral, string, class handle) × the place of the array (a module variable, a class property used inside a method, a class property used through a handle from outside) × the operations (write, read, read of a missing entry, `num`, `exists`, `delete` with and without an index, `first` to `prev`, `foreach`). These print only what does not depend on the order (counts, values by key, that iteration visits each key once), so their oracle is the standard.
- The order (J8): designs that print the order of iteration over keys created in a known order and written in another, with the oracle `spec choice` (TEST_SUITE: the `.expected` set has every order, `.choice` kirimasim's).
- Receivers held by objects: a matrix of the container (queue, dynamic array, associative array) × the operation (element write, each changing method) × how the property is named (`o.p`, `p` in a method, `o.q[i]` nested).
- Mutants: null ordered after the other class keys, and `object.ref` naming the next field.

## Recommendation

Implement in this order: class keys and elements (rules 1 and 2), then receivers held by objects (rule 3).
