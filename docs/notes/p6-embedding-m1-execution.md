# Embedding M1: execution record

[日本語](p6-embedding-m1-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved M1 proposal](p6-embedding-m1-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 4). Embedding moved from P6 to P7 the same day, when the maintainer judged P6 complete; the notes keep their P6 names. Step 1 is split in two: 1a, the core, is done; 1b, the names of rule 8, waits, for the reason in "Step 1b". Step 2 is done in three parts with `--tier=vm`, and step 3, the exit test, runs with `--tier=vm`; 2d, the native tier inside a library, comes next, and step 3 then runs on it too.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1a. The core over the split time slot | The commit of this note | The kernel runs a time slot in three parts, which a direct run calls in a row. The core `embed::Instance` loads a saved design (SIR text format 1), drives the inputs that changed, settles the time slot at the host's time, and returns the outputs that changed in the two groups of rule 4. It holds the Postponed region until the host's time passes, and returns the ends of the model as its state. C++ tests compare it with direct runs. There are no C entries and no `lib-create` yet |
| 2a. The C entries and their generator | `4e07cca6` | The internal entries `kirima_embed_*` (`src/embed/include/kirimasim/embed/entry_abi.h`) convert the DPI-C forms of the ports to the kernel's values and back, and check at creation that the generated entries' shapes are the design's ports. The generator writes the C source of the entries `km_<name>_*` of LIB_EXPORT_SPEC 5, holding the saved design, and the header |
| 2b. The checks of LIB_EXPORT_SPEC 2 | `03e81446` | `embed::designRefusals` and `embed::portShapes` refuse, each at its position, what a library cannot hold, read from the SIR; the front gives the facts of the top's ports. After each call the core checks that M has no event at a later time |
| 2c. `kirimasim lib-create` | `27bfd9da` | The driver compiles the design as a direct run does, keeping the top's ports, runs the checks of 2b, and writes `<name>.h`, the shared library and `lib<name>.a` from the generated entries and kirimasim's archives, with `--state`, `--seed` and `--lib-name`. Only the five entries are visible |
| 3. The exit test, with `--tier=vm` | The commit that adds this row | A C host loads the libraries of two designs with `dlopen` and `RTLD_LOCAL`, each with its own copy of kirimasim, drives two instances of one and one of the other, and prints what a direct run of the same stimulus prints; two instances run on two threads at once. It runs in every build of CI, so under ThreadSanitizer and AddressSanitizer too |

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

## Step 2: the entries, the checks and `lib-create`

### Where the rules live

- **Values across the entries** (LIB_EXPORT_SPEC 5): `toKernel` and `toDpi` in `src/embed/entry_abi.cpp`, through `kernel::fromCVector` and `kernel::toCVector`, the conversions that DPI-C calls use, so that a value crosses a library's entries as it crosses a DPI-C call. A two-state form takes x and z as 0 (UNSPECIFIED_BEHAVIOR M12).
- **What a library accepts** (LIB_EXPORT_SPEC 2): `embed::designRefusals` and `embed::portShapes` in `src/embed/check.cpp`. Every container of a construct (a module's process, a task, a class method, a fork branch, a generate block) has become the same SIR instructions, so one reading of the instructions covers them all. The run-time guard after each call is in `embed::Instance::eval`.
- **The products** (CLI.md 1): `driver::libCreate` in `src/driver/lib_create.cpp` only runs the compilers; the checks and the generated text are embed's.

### Readings

- **A delay is accepted when it stays in the time slot.** A delay operand is accepted only when it is a constant whose value as a delay, as `kernel::delayValue` reads it, is 0; so a delay with x or z bits counts as 0, as IEEE 1800-2023 9.4.1 has it. A MOS gate's constant delay sits in a private slot that only a constant is stored into, and counts as that constant. A variable of the design, which has a name, holds what is written at run time, so `#d` with `d` a variable is refused even when `d` is never written.
- **Other refusals:** a `trireg` net whose charge decays, module paths, timing checks, a clocking block's output skew that is not 0 (an input skew reads a value from the past and is accepted), `$sdf_annotate`, DPI-C imports and exports, and VPI calls.
- **The guard after each call:** if M still has an event at a later time after a call, which the checks should make impossible, M writes an internal error naming the host's time and ends with the state of `$fatal`.
- **The compilers** (CLI.md 1): the proposal (proposal 3) named the native tier's compiler. A library holds kirimasim's own C++ archives, so it must be linked against the C++ runtime they were built with; `lib-create` therefore uses the C and C++ compilers that built kirimasim and its flags for the C++ runtime and the sanitizers, recorded when kirimasim is configured, and does not take `--cxx`. The generated entries are C and need no runtime.
- **The static library:** one relocatable object of the entries and the archives. On macOS the linker keeps the export list in the relocatable link; on Linux `objcopy --keep-global-symbols` makes the other symbols local, with the objcopy that CMake found.
- **A call after the end** runs nothing and returns the state *ended*; it still writes the outputs' last values, with no change in either group, so that the host never reads an output that was not written.
- **`--state=2`** runs the model as a direct run with `--state=2` does, and every port crosses as `svBit` or `svBitVecVal`.
- **`--tier=native`** is refused as not implemented yet; step 2d adds it.

### Tests

`tests/unit/embed_entry_test.cpp` (4 tests): the generated source and header, the values of every port shape through the internal entries in both state modes, and the refusal of an entry whose shape differs from its port. `tests/unit/embed_check_test.cpp` (6 tests): 24 statements in 5 containers (`always`, a task, a class method, a fork branch, a generate block), 27 module items, a MOS gate's private slot, the ports, an explicit port expression, and the guard after a call. `tests/cli/run_lib_create_tests.py` (`cli/lib_create`): the products, their visible symbols (`nm`), a C host linked with the shared and with the static library giving the same expected output, `--lib-name` and `--state=2`, a top without ports, the refusals at their positions with exit code 2 and no files, and the options that `lib-create` does not take. 31 of 33 mutants of the checks were caught by the unit tests (run by hand); the other two are equivalent to the code.

## Step 3: the exit test

`tests/embed/run_exit_test.py` (`embed/exit`) makes libraries from `tests/embed/counter.sv` (a flip-flop with an asynchronous reset) and `tests/embed/mix.sv` (ports of 65 and 128 bits, a combinational output and a registered one), and builds `tests/embed/exit_host.c` with the build's sanitizers. The host loads both libraries with `dlopen` and `RTLD_LOCAL`, includes both headers, and drives two counters and one `mix` for 40 times with the inputs of `tests/embed/tb.sv`, x and z bits among them; its lines equal the lines of a direct run of `tb.sv` on the same designs. A call after the end returns the state *ended*, and two counters on two threads at once return what they return one after the other (rule 11). The symbol tables are checked by `cli/lib_create`.

- **The headers of several libraries** name the same states, so the generated header guards their `enum` with one macro, `KM_STATES`; the test includes two headers in one file.
- **Not yet covered:** a library with `--tier=native` (step 2d), and Linux, where the test runs in CI.

## Step 1b: names (rule 8), waiting

Rule 8 asks that M's hierarchical names begin with W's name in place of the top's name. The proposal (proposal 2) put this in the kernel's formatting of `%m` and of the scope of messages. Reading the code for step 1 showed that `%m` never reaches the kernel in a constant format: the front writes the hierarchical name of the calling scope into the format text when it lowers the call (`withScope` in `src/front/lower_expr_helpers.h`), so `$display("%m")` in `top.u` is the text `"top.u"` in SIR. A rename at run time cannot tell that text from the user's own text. Step 1b therefore needs the front to leave `%m` for the kernel in a design that `lib-create` saves, and the kernel to give one name to the root in every place where M prints a hierarchical name (`%m`, the scope of severity tasks and of run-time messages, timing violations, `$stacktrace`, waveforms). Its design is written with step 1b, with the amendment of SIR_SPEC it needs.

## Not confirmed

- The cost of the split on the time of a direct run: `runSlot` makes three calls where it ran one body. The fixed 25 of step 4 measures it.
- The cost of the position-independent archives on Linux (proposal 3): step 4 measures it.
- Whether `objcopy --keep-global-symbols` leaves only the entries global in `lib<name>.a` on Linux: the test `cli/lib_create` checks it in CI, which had not run on it when this was written.
- An installed kirimasim: `lib-create` reads the archives from kirimasim's build tree, and the project has no install rules yet.
