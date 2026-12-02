# P5.1 proposal: dynamic containers of unpacked structures

[日本語](p5-struct-containers-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `c915c5d9`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is slice 3's remaining part of the [associative-array proposal](p5-associative-arrays-proposal.md) ("elements that are themselves ... unpacked structures") together with the same for queues and dynamic arrays. It amends SIR_SPEC 4.2 as given in "Specification changes".

## Why

After the morning's P5.1 work, the 5 diagnostics left in UVM's stage 0, and 7 of the places the short sets reach, are dynamic containers of unpacked structures: `state_info_t m_recur_states[uvm_object][uvm_object][uvm_recursion_policy_enum]` (`uvm_comparer`), `access_t access[string]` (`uvm_resource_debug`), `m_inst_typename_alias_t m_inst_aliases[$]` (`uvm_factory`) and `T queue[$]` of `uvm_queue #(T)` for a structure `T`.

The same run then stops at `uvm_queue::get`, a virtual function returning `T`: virtual methods that return an unpacked structure or array were reported as unsupported, as their slot (SIR_SPEC 8) had no place for the hidden `$return` arguments. That is the second part of this proposal.

## The rule

SIR_SPEC 4.2 keeps an unpacked structure as one storage unit per innermost member, and a fixed array of structures as one array per member. A dynamic container of structures follows the same rule: **one container per innermost member**, of the same kind (queue with its bound, dynamic array, associative array with its key), nested as deeply as the declared containers, whose elements are that member's values. All member containers of one variable always hold the same indices or keys.

What the standard says of the container (7.5, 7.8, 7.9, 7.10) then holds member by member:

- An element select `c[i]`, or `c[k1][k2]` for nested containers, selects the same element of every member container; `c[i].m` is element `i` of member `m`'s container. A read of a missing associative entry gives each member's default with the warning of 7.8.6, and creates nothing; a write through a select creates the entry in every member container (7.8.7).
- A whole element is read and written member by member, as a whole structure is.
- `size`, `num`, `exists`, `first`, `last`, `next`, `prev` and `foreach` answer from the first member's container, which has the same indices or keys as the others. `delete`, `push_back`, `push_front`, `insert`, `pop_front` and `pop_back` apply to every member's container, with the members of the element.
- Whole-container assignment, and passing by value, copy every member's container.

Members that are unpacked arrays, member defaults (7.2.2), the array methods with `with` (7.12), `%p` of such a container, containers of structures as subroutine arguments and returns, and unpacked unions stay unsupported, with a diagnostic.

A read of a whole missing associative element reads every member, and so gives the warning of 7.8.6 once for each member.

## Virtual methods that return aggregates

SIR_SPEC 8 returns an unpacked array or structure in hidden output arguments named `$return`, and makes the function's return type void. A virtual method's slot lists those arguments after its other parameters, as output parameters, so that every override, whose own subroutine has them, matches the slot, and a call through the slot passes the places that receive the value, as a direct call does. Pure virtual methods and methods of interface classes are slots of the same kind. The place is `Lowerer::virtualSlotOf`; calls go through `Lowerer::lowerCallTo` as before.

## Where it is implemented

- `front`, only. A variable, frame variable or class property of such a type gets one slot, frame variable or field per member, named `<name>.<member>`, as a structure does (`Lowerer::structSlots`, `structFrameVars`, `classOf`), whose type is the member's type wrapped in the declared containers. A `Storage` of such a variable carries the dynamic selects applied to it; `Lowerer::storagePlace` makes, for a write, the places of the member elements through `assoc.cell` or `container.cell` (which create associative entries as 7.8.7 asks), and reads of member elements go through `container.read` values, which create nothing. The container methods are applied per member in `Lowerer::lowerContainerMethod` and `lowerAssociativeMethod`.
- `sir`, `kernel`, `vm`, `codegen`: nothing. Every member container is an ordinary container of a supported element type.

## Specification changes

SIR_SPEC 8, the rule of hidden `$return` arguments, gains: "A virtual method's slot lists these arguments after its other parameters, as output parameters, so that every override has them."

SIR_SPEC 4.2 gains a paragraph after the one on fixed arrays of structures: "**Dynamic containers whose elements are unpacked structures (approved 2026-12-02):** one container per innermost member, of the same kind, bound and keys, nested as the declared containers are; the member containers of one variable always hold the same indices or keys. `c[i].m` is element `i` of member `m`'s container. Reads create no associative entry; writes through a select create it in every member container (7.8.7)."

## Tests


A generated matrix (`tools/gen_struct_container_matrix.py`) in `tests/suite/`: the container (queue, dynamic array, associative array indexed by int, string and class handle, nested associative arrays) × the place (module variable, automatic local, class property) × the operation (whole-element write and read, member write and read, a read of a missing entry creating nothing, `exists`, `num`/`size`, `delete` of one element and of all, `push_back`/`pop_front`/`insert` for queues, `foreach`), with members of integral, string and class-handle types and a nested structure. A second matrix (`tools/gen_virtual_aggregate_return_matrix.py`, in `tests/suite/proc/`): the returned type (a structure, a fixed array, a fixed array of structures) × the declaration (a virtual method that a subclass overrides, a pure virtual method, a method of an interface class), each called through a handle of the base type, assigned, selected from, passed on and compared. Mutants: a member write that creates the entry only in its own member container, a read that creates the entry, a method that changes only the first member container, and a slot without the `$return` arguments.

## Recommendation

Implement as described.
