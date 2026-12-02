# P5.1 proposal: events as class properties

[日本語](p5-event-properties-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `3d303457`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is the first part of the P5.1 mechanism "Events as class members" ([P5 plan](p5-plan.md#p5-1)), checkpoint B; level-sensitive waits on class properties and `wait_order` are not part of it. It amends RUNTIME_ABI 6 as given in "Specification changes".

## Why

After the semaphores and mailboxes, the 31 short-set tests reach 7 event properties of classes (`uvm_event_base::m_event`, `uvm_objection_events::raised`, `dropped` and `all_dropped`, and others), and 4 of the 9 diagnostics left in stage 0. UVM triggers them (`->m_event`), waits on them (`@m_event`, `@(m_events[obj].raised)`), reads `m_event.triggered`, and assigns one to another (`m_event = e.m_event`).

## The rules (15.5)

1. An event property is an event variable of each object: each object made gets an event of its own for it (6.8, 15.5).
2. Triggering, waiting and `triggered` work on it as on any event variable, through a handle, unqualified inside a method, or under a select of a container of handles.
3. Assigning one event variable to another makes both refer to one event (15.5.5); a shallow copy of an object (`new h`) copies the reference, so both objects then share the event.
4. Arrays of events and structures with event members, as class properties, stay unsupported.

## Where it is implemented

- `front`: `Lowerer::classOf` accepts a scalar event property; the constructor's declaration part gives each such property without an initializer a new event (`event.new`), as an automatic event variable gets one.
- `vm`: the heap plan marks an event field's word as an event word; at each safe point the VM publishes every event word that a cell of the heap holds as a root of the event registry.
- `kernel`: `HeapWord::event` marks such a word, and `Heap::visitEventWords` gives the event words of every cell, live or not yet collected.
- `codegen`: nothing; bodies with object instructions stay on the VM.

## Specification changes

RUNTIME_ABI 6 gains: an object field of event type is a typed event word of its cell; the roots of the event registry include the event words of every cell of the heap, a superset of those that reachable objects hold, so an event lives at least as long as an object that holds it; collecting the heap frees no event, and the next collection of the event registry frees those no root names any more.

## Tests

A generated matrix (`tools/gen_event_property_matrix.py`) in `tests/suite/`: the access (unqualified inside a method, through a handle, through an associative array of handles, through a chain of handles) × the operation (trigger then wait in another process, `triggered` in the same time slot, two objects' events being distinct, assignment sharing one event, a shallow copy sharing it), and a design that makes and drops many objects with events while a process waits on the event of one it keeps. Mutants: an object made without an event of its own, and the VM leaving the heap's event words out of the roots.

## Recommendation

Implement as described.
