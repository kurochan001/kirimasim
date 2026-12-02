# P5.1 proposal: waits on fields of objects

[日本語](p5-object-field-waits-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `fc2a32d0`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends SCHEDULER_SPEC 9.5 as given in "Specification changes".

## Why

Eleven of the places that UVM's short sets reach are waits on fields of objects: `wait (m_queue.size() != 0)` in the phase hopper, `@on` and `wait ((state & m_state) != 0)` in `uvm_event`, `wait (m_killing_process == null)` in a fork branch of a sequence, and the like. kirimasim reports them as "instance class property outside a method" (the condition's body had no receiver), and any observer that reads an object as "dependency observation ... with class objects". Without them no phase, objection or event of UVM can run.

## The rules

1800-2023 9.4.2 and 9.4.3: an event expression is evaluated again when what it reads changes, and the operands of `wait` are re-evaluated when they change; 9.4.2 counts fields of objects and elements of containers among them. SCHEDULER_SPEC 9.5 plans this for P5: monitor records that capture the fields and containers they read on each evaluation, and re-evaluate when one of them changes.

The kernel and the VM already have that capture for containers: the heap reports every read of a cell or container to the monitor being evaluated and every change to the monitors watching it, and the field of an object is a cell. kirimasim's rule, for SCHEDULER_SPEC 9.5: the guards and watches of waits in procedural code — `wait (...)`, an event control `@(...)` of a statement, of an `always` body and of a fork branch, in methods and in processes — may read fields of objects, which they capture as they capture containers. Observers that choose their dependencies statically keep the boundary: the `iff` guards of process triggers, event controls of nonblocking assignments, `$monitor` and `$strobe`, and the implicit sensitivity of `always_comb` and continuous assignments.

## Where it is implemented

- `front`: the body of a guard or watch takes the receiver of the method that waits (`Lowerer::waiterOf`), so a condition may name the fields of `this`.
- `sir`: `monitorReads` counts a read of an object field as a heap dependency, as it counts container reads; `classExecutionShapeSupported` rejects object reads only in the observers that choose their dependencies statically.
- `kernel`, `vm`: nothing.

## Specification changes

SCHEDULER_SPEC 9.5, the row of fields of objects, gains: "In effect (approved 2026-12-02) for the guards and watches of waits in procedural code (`wait`, statement event controls, in methods, processes and fork branches), which capture the object fields they read as they capture containers. The `iff` guards of process triggers, event controls of nonblocking assignments, `$monitor`, `$strobe` and implicit sensitivity still reject object reads."

## Tests

A generated matrix (`tools/gen_object_wait_matrix.py`, in `tests/suite/sched/`): the wait (`wait` on a field, `wait` on a container property's size, an event control on a field, an event control on an edge of a field) × where it is (a task of the object reading `this`, a fork branch inside that task, a process reading through a handle) × what changes (the field, through the same handle; the field, through another handle to the object; another object's field, which must not wake it). The unit tests of the boundary move to the observers that keep it. Mutant: object reads that are no heap dependency of a monitor.

## Recommendation

Implement as described.
