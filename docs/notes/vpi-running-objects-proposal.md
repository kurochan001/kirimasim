# Running objects in VPI (part V7)

[日本語](vpi-running-objects-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved 2026-12-24** under the maintainer's standing approval of recommended options. V7a is implemented (2026-12-24, [what it found](#what-v7a-found)); the other steps are not. This is part V7 of the [object model of VPI](vpi-object-model-proposal.md) and plans [#265](https://github.com/kurochan001/kirimasim/issues/265) and the rest of [#267](https://github.com/kurochan001/kirimasim/issues/267). Clauses are those of IEEE 1800-2023.

## What is missing

The rows that parts V1 to V6 made describe the design as it is written. This part adds what exists only while the design runs.

| Objects | What an application asks | Tests of kirimasim-tests | Clauses |
| --- | --- | ---: | --- |
| Callbacks on statements | `cbStmt` on a statement, a process, a scope or an instance, called just before a statement runs | 7 | 38.36.1 |
| Threads and frames | The running thread, its parent and children; its frames, their automatic variables and current statement; callbacks when one starts, resumes or ends | 11 | 37.43, 37.44 |
| Objects of classes | The object that a variable holds, its identity, its class and its properties; callbacks when one is made or reclaimed | 8 | 37.31 to 37.33 |
| Waiting processes | Who waits on an event, a mailbox or a semaphore | 3 | 37.27, 37.33 |
| Paths between modules | The path from a driver to a load, and its delays | 8 | 37.37, 38.10, 38.32 |

## The design

**The VM answers; the kernel keeps no copy.** The VM already holds all of this: a record for each process with its parent and children, the stack of its task and function calls with their variables, and the heap. The kernel gets one more interface, beside the one that gives the rows of the model, and asks it when the application asks.

```
application ─▶ vpi_handle, vpi_iterate, vpi_get_value ─▶ kernel: one reader ─▶ RunView (VM): threads, frames, sites, waiters
                                                                         └──▶ heap: objects of classes
```

| Object | What identifies it | When it ends |
| --- | --- | --- |
| Thread (`vpiThread`) | The process record and the number of its use, as records are used again | The process ends |
| Frame (`vpiFrame`) | The number that each activation already has for its references | The call returns |
| Class object (`vpiClassObj`) | The object token of the heap, which is never used twice | It is reclaimed. A handle does not keep it alive (37.3.8) |

An operation on a handle whose object has ended fails with a reason. `vpi_release_handle` and `vpi_compare_objects` keep working.

**A statement has a place in the code.** The front end records, for each statement row, the body, the block and the first instruction it made for the statement. `Lowerer::lowerStatement` is the one place through which every statement goes, in processes, routines, methods and fork branches, so the record is made there. A loop has a second place, where its condition is evaluated again (Table 38-6). The verifier checks that each place exists. The table answers two questions:

- *Which statement is this frame at?* The last place at or before the frame's instruction.
- *Where must a callback stop?* At the place of the statement.

**A callback costs nothing until it is registered.** Without a statement callback the VM runs the loop that it runs today. With one, the VM uses a second copy of the loop that compares each instruction with the places that have a callback. Generated code has no such check. A body that has a callback therefore runs in the VM from its next activation, or from the wait where it stands, through the entry that generated code and the VM already use to continue each other's waits (P4). A process that is running at the moment of the registration is the caller itself, and a caller of VPI is in the VM already.

**A callback on a scope or an instance** is one callback on each statement in it, behind one handle (38.36.1.3).

## Decisions

| Question | Recommended | Reason |
| --- | --- | --- |
| Places as a table or as an instruction in each body? | **Table** | An instruction would cost a step for each statement as soon as a library is loaded |
| A callback on a statement that generated code runs | **Its body moves to the VM** | The other way is a test before each statement in the generated code |
| `vpiAutomatics` of a frame whose variables were removed as unused | **Give those with storage; the others have no value** | Keeping every variable would slow designs that load a library and never ask |
| Do handles keep an object of a class alive? | **No** | 37.3.8 describes the object as transient, and a VPI program must not change when memory is reclaimed |
| Delays of paths between modules | **Read always; write only with a new option `--vpi-path-delays`** | A net whose loads have delays of their own is a slower kind of net. Today only `$sdf_annotate` asks for it. Without the option the write fails, and the reason names it |

## The order

| Step | Content | Done when |
| --- | --- | --- |
| V7a | Places of statements, `cbStmt` and the other callbacks on statements | A matrix of the kinds of statement × containers × the object of the callback, in both tiers and from a saved design |
| V7b | Threads and frames with their callbacks, `vpiStmt` of a frame | A matrix of forks, tasks, functions and methods × relations; handles after the end |
| V7c | Objects of classes | A matrix of the kinds of property × inheritance × the place of the variable; reclaiming with and without a handle |
| V7d | Waiting processes | Events, mailboxes, semaphores × one or several waiters × killed waiters |
| V7e | Paths between modules | The matrix of `$sdf_annotate INTERCONNECT` read and written through VPI |

Each step measures Ibex with an idle library, as parts V2 to V6 did. A step that adds more than 1% to the instructions of a run without a callback stops and comes back here.

## Not confirmed

- That the first instruction of a statement survives the passes that run on SIR after lowering. V7a begins by checking each pass. A pass that moves or removes instructions must update the table, in one function.
- That a fused static island can leave one process to the VM after the start of the simulation. If not, the processes of a design with a library that registers `cbStmt` at run time must not be fused, and the cost of that has to be measured.
- The number of tests that will match: some of the 37 also ask for objects of other parts.

## What V7a found

The rules are in [VPI_SPEC, "Callbacks on statements"](../spec/VPI_SPEC.md#callbacks-on-statements). These points differ from the plan above or settle its questions.

| Point | Result |
| --- | --- |
| Passes after lowering | One edits bodies: it inserts the entries and exits of scopes. `Lowerer::finishLexical` moves the places with them. Every body passes through it, and the assertion actions that did not were a bug of their own ([#368](https://github.com/kurochan001/kirimasim/issues/368)) |
| A second copy of the VM's loop | Not needed. The VM marks the instruction itself, and the loops ask nothing new: a marked instruction takes a path that already existed for instructions that need more |
| Leaving one process of a fused island to the VM | All generated code leaves the run together at the first of these callbacks. This is simpler, and a design with such a callback runs at the speed of the VM |
| After a statement | `cbForce` and the others need the place after the statement, so a row has a second list of places, `ends` |

The cost was measured against the version before, in instructions retired on an Arm machine:

| Run | Change |
| --- | ---: |
| Four circuits on the VM, no library, for each cycle | −0.9% to +0.1% |
| A small UVM test, no library | −3.2% |
| The same with a library that does nothing | +8.3%, and 35 MB more memory |

The last row is the time to list the places of about 16,000 statements of UVM and does not grow with the length of the run.
