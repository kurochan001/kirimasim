# P5.1 proposal: the process class

[日本語](p5-process-class-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `24e6c8b6`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is the P5.1 mechanism "The `process` class: `self`, `status`, `kill`, `await`, `suspend` and `resume`" ([P5 plan](p5-plan.md#p5-1)), first part. It amends SIR_SPEC, SCHEDULER_SPEC 10.6 and UNSPECIFIED_BEHAVIOR as given in "Specification changes".

## Why

After the associative-array and structure work, the 31 short-set tests of kirimasim-uvm-tests reach 145 unsupported places, 119 of them uses of `std::process` (UVM's report messages, phases, objections, sequences, the transaction database). UVM calls `process::self()` (42 places), `get_randstate` and `set_randstate` (37), `kill` (17), `srandom` (5), `status` (5) and `await` (3), and never `suspend` or `resume`.

## What exists

SCHEDULER_SPEC 10.6 states the semantics of the class (approved). The VM keeps, for each process, a frame with its kernel process, its parent and children, whether it has ended, and its random-number generator (SYSTEM_TASKS 13). `disable` and `disable fork` already end processes and their descendants through one function per frame, `ended`.

## The rules

1. **Handles.** `process::self()` returns the handle of the process that runs, the same handle each time while that process lives. Outside a process (static initializers, continuous assignments, the arguments of `$strobe` and `$monitor`) it returns null (kirimasim's rule: the standard defines self only for a process). A handle stays valid after its process ends.
2. **`status()`** returns RUNNING for the process that calls it, WAITING for another process that has not ended, FINISHED for one that reached its end, and KILLED for one ended by `kill()` or `disable` (10.6).
3. **`kill()`** ends the process and all its descendants before it returns; on an ended process it still ends its descendants (10.6). Killing the process that runs ends it at once, as `disable` of its own outermost block does.
4. **`await()`** waits until the process ends, normally or by force; on an ended process it returns at once. Awaiting the process that runs is a run-time error (10.6).
5. **Random state (18.13.3, 18.13.4).** `get_randstate()` returns the state of the process's generator as a string; `set_randstate(s)` restores a state that `get_randstate` returned; `srandom(seed)` gives the generator the state of the seed's low 32 bits, as `$urandom(seed)` does (SYSTEM_TASKS 13.3). kirimasim's string is the 64-bit SplitMix64 state as 16 lowercase hexadecimal digits; any other string leaves the state unchanged with a run-time warning. On an ended process, `get_randstate` returns the state it ended with and the others do nothing.
6. **Not yet.** `suspend()` and `resume()` stay unsupported, with a diagnostic at the call.

## Where it is implemented

- `front`: `std::process` becomes a class descriptor with no fields; its built-in methods are lowered to the instructions below where the call is; `discoverClasses` and `typeOf` accept it while `mailbox` and `semaphore` stay unsupported.
- `sir`: seven instructions after the object instructions: `%r = process.self`, `%r:s2<32> = process.status <handle>` (the position of the state in the standard's enumeration: FINISHED 0, RUNNING 1, WAITING 2, SUSPENDED 3, KILLED 4), `process.kill <handle>`, `process.await <handle>, bbNext` (a wait), `%r:string = process.randstate <handle>`, `process.randstate.set <handle>, <string>` and `process.srandom <handle>, <seed>`. The verifier checks that the handle has the process class.
- `vm`: a frame keeps the object that `process.self` made for it; a table from object identity to its frame, or to the status and generator state it ended with, answers the others. `ended` records the status (KILLED when a kill or disable ended the frame) and wakes the processes that await it.
- `codegen`: nothing; bodies with these instructions stay on the VM.

## Specification changes

- SIR_SPEC: the seven instructions, added to format 1 by the rule of section 1; `std::process` as a class descriptor.
- SCHEDULER_SPEC 10.6: rules 1, 3 (killing oneself), 4 (on an ended process) and 5, and that suspend and resume are not implemented yet.
- UNSPECIFIED_BEHAVIOR: I9, `self()` outside a process returns null; I10, the format of the random-state string.

## Tests

A generated matrix (`tools/gen_process_class_matrix.py`) in `tests/suite/`: the process (an initial procedure, a fork branch, an always procedure) × the method (self twice and compared, status before, while waiting and after ending normally, by kill and by disable; kill of a waiting process and of one with forked descendants; kill of oneself; await of a process that ends later and of one that has ended; get and set of the random state restoring the sequence of `$urandom`; srandom repeating a sequence), and self in a static initializer. Mutants: status reporting FINISHED for a killed process, and await returning before the process ends.

## Recommendation

Implement as described; `suspend` and `resume`, which UVM does not use, come later in P5.1.
