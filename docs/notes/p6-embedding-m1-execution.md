# Embedding M1: execution record

[日本語](p6-embedding-m1-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved M1 proposal](p6-embedding-m1-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 4). Embedding moved from P6 to P7 the same day, when the maintainer judged P6 complete; the notes keep their P6 names. Step 1 is split in two: 1a, the core, is done; 1b, the names of rule 8, comes next, for the reason in "Step 1b".

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1a. The core over the split time slot | The commit of this note | The kernel runs a time slot in three parts, which a direct run calls in a row. The core `embed::Instance` loads a saved design (SIR text format 1), drives the inputs that changed, settles the time slot at the host's time, and returns the outputs that changed in the two groups of rule 4. It holds the Postponed region until the host's time passes, and returns the ends of the model as its state. C++ tests compare it with direct runs. There are no C entries and no `lib-create` yet |

## Step 1a: the core over the split time slot

### Where the rules live

- **The time slot** (SCHEDULER_SPEC, "Approved embedded time slot"): `Scheduler::runSlot` now calls `openSlot` (sampling, the Preponed and Pre-Active regions), `settleSlot` (the loop of the regions through Pre-Postponed) and `closeSlot` (the final assertions, the monitors, the Postponed region and the end of the slot for waveforms) in a row, with the same code in the same order as before. An embedded model calls `Scheduler::enterEmbedded(t)`, which closes the open slot if t is later, runs the model's own slots before t whole and opens the slot at t; `settleEmbedded` at each call; and `closeEmbedded` once at the end. `vm::Model::enter` and `vm::Model::settle` carry them, and `vm::Model::finish` closes the open slot before the final procedures run.
- **The point of rule 4:** `settleSlot` calls the hook it was given, once, right before the NBA region is first moved into the Active region in that settle. Which region moves is found by `Scheduler::firstOccupied`, the same function that `moveFirst` uses, so the hook and the move cannot disagree.
- **The calling rules** (LIB_EXPORT_SPEC 4, rules 2 to 6, 9 and 10): `embed::Instance::eval` and `embed::Instance::finish` in `src/embed/core.cpp`. A call enters the slot at t, drives the inputs that differ from the values last driven, settles with the hook, reads the outputs, and flushes the model's `stdout` and `stderr`.

### Readings

- **The groups are decided by values.** An output that changed since the last call goes out after NBA when its value at the end of the call differs from its value at the hook, or when it already went out after NBA in this time slot of H; otherwise it goes out now. An output whose value returns, after the NBA region, to the value it had at the hook goes out now with that value: H cannot see the change and its return. A call with no NBA region returns every change now.
- **The first values.** The values last returned start as M's outputs are after it is made, the default values of their types, as W's outputs are; so an output whose first value is that default (x for a four-state output) does not go out at the first call. The first call drives every input.
- **A call that does not fit M** (t earlier than M's time, or values of the wrong size) writes a message, ends M with its final procedures and returns the state of `$fatal`. The generated entries of step 2 make the second case impossible.
- **`$stop`** ends M as `$finish` does, with its own state, so that W can call `$stop` in H (rule 6); later calls return the state *ended*. Whether M should go on when H goes on after `$stop` is not settled; M2, which writes W, comes back to it.

### Tests

`tests/unit/embed_core_test.cpp` (7 tests): the two groups at a clock edge, with a second call at the same time keeping an output in the group *after NBA*; 40 times of random calls (1 to 3 calls per time, the clock moving only in the first) whose last values at each time equal a direct run of a testbench that changes the same inputs at the same times, with `#0` between the calls; the Postponed region held across calls and run when the host's time passes and at the end; one sampling per time slot across calls (`$sampled`); `$finish`, `$fatal` and `$stop`, and a call before M's time; and ports that are not integral slots of the design. Sixteen mutants of the rules, in the core, the kernel and the VM, are each caught by these tests (run by hand).

## Step 1b: names (rule 8), next

Rule 8 asks that M's hierarchical names begin with W's name in place of the top's name. The proposal (proposal 2) put this in the kernel's formatting of `%m` and of the scope of messages. Reading the code for step 1 showed that `%m` never reaches the kernel in a constant format: the front writes the hierarchical name of the calling scope into the format text when it lowers the call (`withScope` in `src/front/lower_expr_helpers.h`), so `$display("%m")` in `top.u` is the text `"top.u"` in SIR. A rename at run time cannot tell that text from the user's own text. Step 1b therefore needs the front to leave `%m` for the kernel in a design that `lib-create` saves, and the kernel to give one name to the root in every place where M prints a hierarchical name (`%m`, the scope of severity tasks and of run-time messages, timing violations, `$stacktrace`, waveforms). Its design is written with step 1b, with the amendment of SIR_SPEC it needs.

## Not confirmed

- The cost of the split on the time of a direct run: `runSlot` makes three calls where it ran one body. The fixed 25 of step 4 measures it.
