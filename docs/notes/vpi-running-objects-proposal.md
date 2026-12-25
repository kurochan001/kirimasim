# Running objects in VPI (part V7)

[日本語](vpi-running-objects-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved 2026-12-24** under the maintainer's standing approval of recommended options. V7 is complete (2026-12-25, [V7a](#what-v7a-found), [V7b](#what-v7b-found), [V7c](#what-v7c-found), [V7d](#what-v7d-found), [V7e](#what-v7e-found)). This is part V7 of the [object model of VPI](vpi-object-model-proposal.md) and plans [#265](https://github.com/kurochan001/kirimasim/issues/265) and the rest of [#267](https://github.com/kurochan001/kirimasim/issues/267). Clauses are those of IEEE 1800-2023.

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

## What V7b found

The rules are in [VPI_SPEC, "Threads and frames"](../spec/VPI_SPEC.md#threads-and-frames).

| Point | Result |
| --- | --- |
| Where the statement of a frame is | The last place at or before the instruction is not enough. After a statement inside it, a loop or a block goes on without a new start, so the rows have a third list, `resumes` |
| What identifies a thread and a frame | Numbers of their own that are never used again. The numbers of the VM's records and variables are used again |
| Blocks | They have no activation of their own in the VM, which knows only calls. The VM notes the frames while an application looks, from the places where blocks begin and end. The first request in the middle of a run finds them from where each thread stands |
| Variables that were removed as unused | None are, with a library loaded. Every automatic variable of a type that VPI can show has its storage |
| Memory of the rows | The places are now a list of their own. 16,000 of the 128,000 rows of a small UVM test are in a body, and the others paid for six empty lists each |
| Handles | The objects of threads, frames and iterators gave their memory back only at the end of the run. Their places are now used again, and their handles are numbers that are not |

The matrix `cli/vpi_threads` compares 867 designs with a model of the scheduler, in both tiers and from a saved design. It found these faults before the part was finished.

| Found | Cause |
| --- | --- |
| A second frame for each iteration of a `for` | The scope of its variable begins again at the step |
| A `shortreal` variable read as a nonsense value | Only variables with static storage were converted |
| The wrong origin of a thread whose first block is named elsewhere | The first row of a body was taken, not the outermost |
| A waiting thread shown at the `fork` before the wait | A place of resumption was hidden behind the end of a scope |
| The first statement of a block shown as executing while its frame begins | A frame that begins or ends had no rule of its own |
| Automatic variables, arguments and results missing among the variables of their scope and from the search by name | Only declarations with static storage were listed (37.12) |

The cost, against V7a, in instructions retired on an Arm machine:

| Run | Change |
| --- | ---: |
| Five circuits on the VM, no library, for each cycle | +0.04% to +0.7% |
| A small UVM test, no library | −0.5%, and 10 MB less memory |
| The same with a library that does nothing | +1.7%, and 6 MB less memory |

## What V7c found

The rules are in [VPI_SPEC, "Objects of classes"](../spec/VPI_SPEC.md#objects-of-classes).

| Point | Result |
| --- | --- |
| What identifies an object | Its handle in the heap, which has a generation and is never used again. `vpiObjId` is the number that the heap gives each object |
| Telling of the end of an object | The callback must run while the members can still be read, and a collection must not run user code. A collection asks an observer about each object that nothing reaches. One with a callback stays, with all that it reaches, until the next collection, and the callback runs in between |
| Handles that do not keep an object | When a collection releases an object, its handles and those of its parts end. A run that never asked for an object has no observer |
| Members behind a class variable | They had the path of a declaration, such as `top.p.f`, so a handle would have stayed with the object of the first request. A row behind a class variable or a virtual interface now has no path, and says what is before it (`vpiPrefix`) |
| Which storage a row is | The names of a derived class can hide those of its base, so names do not tell. The design has a list of the fields and constraint blocks by row |

The matrix `cli/vpi_class_objects` compares 1,293 designs with a model of the classes, in both tiers and from a saved design. It found these faults before the part was finished.

| Found | Cause |
| --- | --- |
| An input of a clocking block as an argument stopped with an internal error ([#370](https://github.com/kurochan001/kirimasim/issues/370)) | The argument was bound to the storage of a variable, which such an input does not let anyone write |
| `vpiDecompile` of `b0.d[2]` gave `d[2]` ([#371](https://github.com/kurochan001/kirimasim/issues/371)) | Only the last part of a hierarchical name was used |
| `top.p.id` as an argument had a full name | A member of an object has none (37.17, detail 25) |
| The constraints of two objects compared as the same object | Only their declaration was compared |
| A task called through a virtual interface was a method call | Anything called through an object was |

The cost, against V7b, in instructions retired on an Arm machine:

| Run | Change |
| --- | ---: |
| A small UVM test, no library | −0.4% |
| The same with a library that does nothing | −0.3% |

## What V7d found

The rules are in [VPI_SPEC, "Waiting processes"](../spec/VPI_SPEC.md#waiting-processes).

| Point | Result |
| --- | --- |
| Where the waiting threads are known | The scheduler has the waiters of each event. A semaphore and a mailbox have theirs in the VM: a queue of `get` calls, and one event that every change of a mailbox triggers. All three are read only when an application asks, so a run without such a request does nothing more |
| What the messages are | A mailbox is lowered as a class with one field, a queue. The object model has a row without a name for it, which only `vpiMessages` of an object reaches. The kernel therefore compares no name of a class while a design runs |
| Handles of messages | One for each place in the mailbox, so an application that asks at each clock makes no new objects |

The matrix `cli/vpi_waiting` has 193 designs, in both tiers and from a saved design: 13 ways to wait × 9 places of an event, the calls of a semaphore and a mailbox × 6 places of the object, three ways to end a thread that waits, and 12 types of messages.

| Found | Cause |
| --- | --- |
| The elements at the same place of two queues of an object compared as the same object | Their index was compared, but not the queue |

## What V7e found

The rules are in [VPI_SPEC, "Paths between modules"](../spec/VPI_SPEC.md#paths-between-modules).

| Point | Result |
| --- | --- |
| How a path is found | By a search over the rows of the connections that part V6 made. It starts when an application asks for a path, and the design keeps no list of paths |
| What the delays are | The load points that `$sdf_annotate` uses. SDF and VPI share the rule that says which sources a delay is for, and the rule that a delay also reaches the loads inside a port |
| When writing works | With `--vpi-path-delays` (`--vpi-delays` since V8d, before any release), as decided, and also in a design that calls `$sdf_annotate`. The nets of such a design have these delays already, so a refusal would save nothing |

The matrix `cli/vpi_paths` has 157 designs, in both tiers and from a saved design. In 60 random hierarchies, a search written apart from the simulator says which of all pairs of ports have a path. The delay cases run twice, once with the delays written by `INTERCONNECT` and once by `vpi_put_delays`, against one reference. `cli/vpi_path_delay_option` runs the 2,000 designs of the test suite that have ports with the option and without it, and compares the results.

| Found | Cause |
| --- | --- |
| A signal named through a modport was an object that does not exist (#372) | The object model took the port of the modport as the signal, not the member of the interface behind it |
| Internal error for two kinds of ports in a design with load points (#373) | A port inside that joins a net of another kind changes the kind of the net, and this was not looked at. The nets of a port of several names had no name as ports |
