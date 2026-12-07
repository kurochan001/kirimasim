# Embedding M1: execution record

[日本語](p6-embedding-m1-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This note records the implementation of the [approved M1 proposal](p6-embedding-m1-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 4). Embedding moved from P6 to P7 the same day, when the maintainer judged P6 complete, and returned to P6 on 2026-12-07. Step 1 is split in two, both done: 1a, the core, and 1b, the names of rule 8, which needed a design of its own ("Step 1b"). Step 2 is done in four parts: 2a to 2c with `--tier=vm`, and 2d, the native tier inside a library; step 3, the exit test, runs on both tiers.

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1a. The core over the split time slot | The commit of this note | The kernel runs a time slot in three parts, which a direct run calls in a row. The core `embed::Instance` loads a saved design (SIR text format 1), drives the inputs that changed, settles the time slot at the host's time, and returns the outputs that changed in the two groups of rule 4. It holds the Postponed region until the host's time passes, and returns the ends of the model as its state. C++ tests compare it with direct runs. There are no C entries and no `lib-create` yet |
| 1b. The names of rule 8 | `9a32ea64`, `f4a4af3d` and the commit that adds this row | The front writes every scope it gives an operand, and each `%m` of a constant format, as a `name` operand (SIR_SPEC 5.14). At creation the core gives the design's names W's hierarchical name as their root, in one place (`sir::renameRoot`), and verifies the design again, so that every message, `%m`, `$stacktrace` and `$urandom` seed of M reads as in a direct run with the top at W's place |
| 2a. The C entries and their generator | `4e07cca6` | The internal entries `kirima_embed_*` (`src/embed/include/kirimasim/embed/entry_abi.h`) convert the DPI-C forms of the ports to the kernel's values and back, and check at creation that the generated entries' shapes are the design's ports. The generator writes the C source of the entries `km_<name>_*` of LIB_EXPORT_SPEC 5, holding the saved design, and the header |
| 2b. The checks of LIB_EXPORT_SPEC 2 | `03e81446` | `embed::designRefusals` and `embed::portShapes` refuse, each at its position, what a library cannot hold, read from the SIR; the front gives the facts of the top's ports. After each call the core checks that M has no event at a later time |
| 2c. `kirimasim lib-create` | `27bfd9da` | The driver compiles the design as a direct run does, keeping the top's ports, runs the checks of 2b, and writes `<name>.h`, the shared library and `lib<name>.a` from the generated entries and kirimasim's archives, with `--state`, `--seed` and `--lib-name`. Only the five entries are visible |
| 2d. The binding and `--tier=native` | The commit that adds this row | A library holds, beside its design, what a direct run gives its VM: the island members of the analysis, the limits of a direct run without options and, with `--tier=native`, the facts of the generated modules, which are compiled as a direct run compiles them and linked into the library. The core reads them back, and `vm` attaches and binds the modules in the one place that a direct run uses too |
| 3. The exit test | `a89537db` | A C host loads the libraries of two designs with `dlopen` and `RTLD_LOCAL`, each with its own copy of kirimasim, drives two instances of one and one of the other, and prints what a direct run of the same stimulus prints, with libraries of either tier; two instances run on two threads at once. It runs in every build of CI, so under ThreadSanitizer and AddressSanitizer too. M1's exit is met: it passed on Linux (GCC 13, Clang) and macOS in CI run 47716352531 at `bb8eb664` (2026-12-07), with `cli/lib_create`'s check of the symbol table after `a8a74185` |
| 4. The record | The commit that adds `embed_measure.py`, and the commit that adds the Linux records | On macOS and on the maintainer's Linux machine (2026-12-07): the size of the libraries, the time of `lib-create` and of `km_<name>_create`, the cost of a call, and on Linux 12 of the fixed 25 before and after M1. The cost of a call on Linux led to `c8f94d47` |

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
- **The products** (CLI.md 1): `driver::libCreate` in `src/driver/lib_create.cpp` runs the compilers; the checks and the generated text are embed's.
- **What a direct run gives its VM beside the design** (LIB_EXPORT_SPEC 1, step 2d): the island members with their sensitivities (`driver::islandMembers`, which the direct run calls too), the limits of CLI.md 2.6 at their defaults, and with `--tier=native` the generated modules. `embed` may depend only on `sir`, `kernel` and `vm`, so `lib-create` computes them with the analysis and the generator, as a direct run does, on the design read back from its saved text, and writes them into the library as text, the binding (`embed::bindingText`, `src/embed/binding.cpp`). The core reads it back (`embed::parseBinding`), checks that every process, slot and subroutine it names is one of the design (`embed::checkBinding`), and gives it to the run (`applyBinding` in `src/embed/core.cpp`).
- **The generated modules** come from `driver::IslandModules::emit`, which a direct run's `prepare` now calls before it builds and loads, so a library with `--tier=native` holds the modules that a direct run with `--tier=native` loads: the module of the eligible bodies and, without `--state=2`, the module of known two-state values with its guards. `lib-create` compiles them with the flags of a direct run (`driver::nativeFlags`) into objects, with the build's compiler and its runtime flags, and renames the query of each table (`kirima_embed_regular_table`, `kirima_embed_known_table`) so that one library can hold both; the export list hides them.
- **Attaching and binding a module** moved from the driver to `vm`: `vm::attachModule` checks a module's table against the design (its identity, frame layouts, services, fusion and variable sites), and `vm::bindModules` binds its bodies to the processes (`src/vm/native_module.cpp`). A direct run and a library both call them. The check that every frame field is one that the generator supports stays in the driver, as it is the generator's knowledge.

### Readings

- **A delay is accepted when it stays in the time slot.** A delay operand is accepted only when it is a constant whose value as a delay, as `kernel::delayValue` reads it, is 0; so a delay with x or z bits counts as 0, as IEEE 1800-2023 9.4.1 has it. A MOS gate's constant delay sits in a private slot that only a constant is stored into, and counts as that constant. A variable of the design, which has a name, holds what is written at run time, so `#d` with `d` a variable is refused even when `d` is never written.
- **Other refusals:** a `trireg` net whose charge decays, module paths, timing checks, a clocking block's output skew that is not 0 (an input skew reads a value from the past and is accepted), `$sdf_annotate`, DPI-C imports and exports, and VPI calls.
- **The guard after each call:** if M still has an event at a later time after a call, which the checks should make impossible, M writes an internal error naming the host's time and ends with the state of `$fatal`.
- **The compilers** (CLI.md 1): the proposal (proposal 3) named the native tier's compiler. A library holds kirimasim's own C++ archives, so it must be linked against the C++ runtime they were built with; `lib-create` therefore uses the C and C++ compilers that built kirimasim and its flags for the C++ runtime and the sanitizers, recorded when kirimasim is configured, and does not take `--cxx`. The generated entries are C and need no runtime.
- **The static library:** one relocatable object of the entries and the archives. On macOS the linker keeps the export list in the relocatable link; on Linux `objcopy --keep-global-symbols` makes the other symbols local, with the objcopy that CMake found.
- **A call after the end** runs nothing and returns the state *ended*; it still writes the outputs' last values, with no change in either group, so that the host never reads an output that was not written.
- **`--state=2`** runs the model as a direct run with `--state=2` does, and every port crosses as `svBit` or `svBitVecVal`.
- **A library with `--tier=vm`** now gets the island members and the limits too, as a direct run with `--tier=vm` does; before step 2d it ran the VM without them. The lines of step 3 did not change.
- **The identity of a generated module** is checked against the digest that `lib-create` computed on the saved design, and its frame layouts against the design that the library loads.

### Tests

`tests/unit/embed_entry_test.cpp` (4 tests): the generated source and header, the values of every port shape through the internal entries in both state modes, and the refusal of an entry whose shape differs from its port. `tests/unit/embed_check_test.cpp` (6 tests): 24 statements in 5 containers (`always`, a task, a class method, a fork branch, a generate block), 27 module items, a MOS gate's private slot, the ports, an explicit port expression, and the guard after a call. `tests/cli/run_lib_create_tests.py` (`cli/lib_create`): the products, their visible symbols (`nm`), a C host linked with the shared and with the static library giving the same expected output, `--lib-name` and `--state=2`, a top without ports, the refusals at their positions with exit code 2 and no files, and the options that `lib-create` does not take. 31 of 33 mutants of the checks were caught by the unit tests (run by hand); the other two are equivalent to the code. For step 2d, `tests/unit/embed_binding_test.cpp` (3 tests): the text of a binding reads back as it was written, text that `bindingText` does not write is refused, and every id must be one of the design; `cli/lib_create` makes, checks and runs the libraries of both tiers, in both state modes. On macOS under lldb, the generated bodies of the counter's library of step 3 were called from the host: one body of the module of known two-state values 4040 times and one of the regular module 6 times (run by hand).

## Step 3: the exit test

`tests/embed/run_exit_test.py` (`embed/exit`) makes libraries from `tests/embed/counter.sv` (a flip-flop with an asynchronous reset) and `tests/embed/mix.sv` (ports of 65 and 128 bits, a combinational output and a registered one), and builds `tests/embed/exit_host.c` with the build's sanitizers. The host loads both libraries with `dlopen` and `RTLD_LOCAL`, includes both headers, and drives two counters and one `mix` for 40 times with the inputs of `tests/embed/tb.sv`, x and z bits among them; its lines equal the lines of a direct run of `tb.sv` on the same designs. A call after the end returns the state *ended*, and two counters on two threads at once return what they return one after the other (rule 11). The symbol tables are checked by `cli/lib_create`.

- **The headers of several libraries** name the same states, so the generated header guards their `enum` with one macro, `KM_STATES`; the test includes two headers in one file.
- **Both tiers:** the test makes the libraries with `--tier=vm` and with `--tier=native` and compares each with the direct run. With `--tier=native` the counter's processes run generated code; `mix`'s ports of 65 and 128 bits are beyond what the generator takes, so its processes stay on the VM, as in a direct run.
- **Not yet covered:** Linux, where the test runs in CI.

## Step 1b: names (rule 8)

Rule 8 asks that M's hierarchical names begin with W's name in place of the top's name. The proposal (proposal 2) put this in the kernel's formatting of `%m` and of the scope of messages. Reading the code showed that `%m` never reached the kernel in a constant format: the front wrote the calling scope's name into the format text (`withScope`), where a rename at run time cannot tell it from the user's own text, and the names reach output by about 18 groups of sites, and `$urandom` seeds too. The [design of step 1b](p6-embedding-m1-names.md), approved on 2026-12-06, replaces that part of the proposal.

### Where the rules live

- **Names in SIR** (SIR_SPEC 5.14): `Lowerer::scopeOperand` gives the calling scope as a `name` operand, or as a text in a package or in `$unit`, whose bare name can be the top's; `lowerFormatArgs` writes each `%m` of a constant format as `%s` with that operand among the values (`takeNames`), and `$printtimescale` does the same. The VM prints a name as its text (`formatValue`). Where a scope stands, the verifier takes a name or a text, so SIR saved before loads and runs as before.
- **The root** (rule 8): `sir::renameRoot` renames, in the top's subtree, the names of slots, the name table, instances, processes, subroutines and gates, the paths of the dump table, the DPI-C scopes of subroutines of instances, foreign objects and every `name` operand; `sir::renamed` is the rule for one name, which the core uses for the paths of the ports. `embed::Instance::create` calls it with the scope that `<p>_create` is given and verifies the renamed design again; a null or empty scope keeps the names.

### Readings

- **Types keep the top's name.** `$typename` of a type declared in the design and the name of a class in a message about its constraints are texts that the front fixes from the types; they read as in a direct run of the top alone. Changing them needs type names built at run time.
- **Waveforms keep their scopes' own names.** A waveform that M writes has the top's own name at its root, as the dump table gives the names that a VCD writes; the paths of the dump table are renamed.
- **The cost** is one more verification of the design at each creation, when the scope differs from the top's name.

### Tests

`cli/scope_names` checks that every way the front writes a scope, and `%m` in several places with an escaped name holding `%`, prints the same through `--dump-sir=1` and `--load-sir` on both tiers, and that SIR whose scopes are texts loads and prints the same. `tests/unit/sir_rename_test.cpp` (5 tests) checks each table, what is left as it is (a package with the top's name and what is declared in it, `$unit`, a name that only begins with the top's characters, the user's texts), the top's own name as root, and the errors. `embed/names` makes one library of a design that prints its names in every place (initial, always, task, function, named block, fork branch, generate block, a method of a class declared in the module, a child instance) by every way (`%m` in `$display`, in `$sformatf` and in a format given at run time, a severity task, `$stacktrace`, a `unique case` violation, `$urandom`, and a run-time error that ends M), on both tiers, creates it with three roots (two levels, four through generate blocks, and an escaped name holding `%`), and compares its lines with direct runs of testbenches that have the design there.

## Step 4: the record on macOS

`tools/embed_measure.py` made the record [embed-m1-macos.json](../measurements/2026-12-07/embed-m1-macos.json), as proposal 4 says, for the two designs of the exit test.

- **The machine.** An Apple M5 Max (18 cores, 128 GiB) on macOS 27.2.1; the load average was 2.4 before and 2.45 after.
- **The build.** kirimasim 0.6.0 at 11984850 in the release configuration, with Apple clang 21.0.0.
- **The runs.** Every time is the median of 5 runs. A run of `km_<name>_create` is the mean of 200 creations, each followed by its destruction. A run of calls is the mean over 200,000 times of the host.

| Design | Tier | Shared library | Static library | `lib-create` | `km_<name>_create` |
| --- | --- | ---: | ---: | ---: | ---: |
| counter | VM | 4,531,024 B | 5,284,040 B | 0.10 s | 39 µs |
| mix | VM | 4,530,992 B | 5,283,648 B | 0.10 s | 36 µs |
| counter | native | 4,531,712 B | 5,287,152 B | 0.34 s | 38 µs |
| mix | native | 4,530,992 B | 5,283,648 B | 0.10 s | 27 µs |

The cost of a call is measured on the counter. At each time the host makes 1, 2 or 4 calls; the first moves the clock, and each call drives a new value, so that each call settles a change.

| Calls at one time | VM inside | Native inside |
| ---: | ---: | ---: |
| 1 | 172 ns | 163 ns |
| 2 | 129 ns | 120 ns |
| 4 | 105 ns | 104 ns |

### Readings

- **The size is kirimasim's.** A library is about 4.5 MB shared and 5.3 MB static, almost all of it the kernel, the VM and the loader; the counter's generated code adds 688 bytes. The library of Ibex in M4 is 8.0 MB with the VM inside and 8.9 MB with native code.
- **`mix` on the native tier is its VM library.** The two shared libraries are the same bytes: the generator does not take `mix`'s ports of 65 and 128 bits, so its processes stay on the VM, as step 3 says.
- **Creation** takes 27 to 39 µs, including reading and verifying the saved design.
- **A call** costs 104 to 172 ns, and less when a time holds more calls: the cost of the time itself is shared. The two tiers are within 10 ns, as the counter's own code is small beside the entry and the time slot.
- **Against M4's record.** Ibex inside kirimasim as the host took about 7 µs more a cycle than its direct run, and inside Verilator about the same time as its direct run. A few calls a cycle at these costs explain well under 1 µs, so most of that time is spent outside the model's calls. Where is not confirmed.
- **The checks.** For each number of calls, the outputs that the host sums are the same on both tiers and in every run.

## Step 4: the record on Linux

The maintainer's Linux machine made the Linux part on 2026-12-07: Ubuntu 24.04 on WSL2, an AMD Ryzen 9 7950X (32 logical CPUs), kirimasim built with Clang 23.1.6. The records are [embed-m1-linux.json](../measurements/2026-12-07/embed-m1-linux.json) and the four runs of `tools/bench.py` in [m1-linux-fixed12](../measurements/2026-12-07/m1-linux-fixed12/).

- **The libraries** are 5.2 MB shared and 7.6 MB static. `km_<name>_create` takes 80 to 95 µs, and `lib-create` 0.41 to 0.58 s. The outputs that the host sums are those of macOS.
- **A call cost about 83 µs**, the same with 1, 2 or 4 calls at one time and on both tiers. `strace` and `gdb` there found the cause: `vm::Model`'s `enter` and `settle` read the calling thread's stack range from the system on every call, and glibc builds the main thread's range from `/proc/self/maps` each time. `c8f94d47` keeps the range while the same thread calls with its frame inside it. After it, measured at `e603a8f1` ([embed-m1-linux-after.json](../measurements/2026-12-07/embed-m1-linux-after.json)), a call costs 266, 179 and 137 ns on the VM and 215, 153 and 122 ns native, for 1, 2 and 4 calls at one time: 1.2 to 1.6 times the Mac's, with the same outputs. `km_<name>_create` stays at 87 to 94 µs, against 27 to 39 µs on macOS; what makes up the difference is not confirmed.
- **GCC.** CI's GCC 13 job found inline variables left global in `lib<name>.a`, which GCC makes `STB_GNU_UNIQUE`; `a8a74185` compiles the archives without them. CI's `cli/lib_create` passed with GCC 13 in run 47716352531, and GCC 15.2.0 on this machine passes `cli/lib_create`, `embed/exit` and `embed/names`, with the five entries of `libcounter.a` its only global symbols.
- **The fixed 25, before and after M1.** M1 built the archives position-independent and split the time slot (`runSlot`), which both change a direct run's code. `tools/bench.py` ran the 12 designs of `bench/` on the default tier, four times in turn: `71c51074` (before), `91eec165` (after), before, after. The load stayed between 0.6 and 1.2 of 32 CPUs.
  - After against before, the geometric mean is 1.007, from 0.990 to 1.032.
  - Seven designs are slower in both runs after than in both runs before, by 0.2 to 3.2%. gate_udp (+2.0%), mem_rw (+2.6%) and proc_wait (+1.8%) moved more than the spread of their own runs.
  - The other 13 of the fixed 25, from the test repository, and the native tier were not measured.
- **Proposal 3's choice.** Proposal 3 builds the archives a second time, for `lib-create` only, if a time moves beyond the noise of PERFORMANCE 5.3. These moves are below 3.3%, far below the 10% at which PERFORMANCE 2 looks into a slowdown, and the runs cannot tell the position-independent code from the split time slot. Under the maintainer's standing approval of 2026-12-07, the archives stay position-independent in every configuration, as built.

## Not confirmed

- The cost of the split and of the position-independent archives on the 13 designs of the fixed 25 that step 4 did not run, and on the native tier.
- What makes `km_<name>_create` take about 90 µs on Linux, against 27 to 39 µs on macOS.
- The generated modules as objects in the libraries on Linux, and with gcc's sanitizers: the tests check them in CI, which had not run on step 2d when this was written.
- An installed kirimasim: `lib-create` reads the archives from kirimasim's build tree, and the project has no install rules yet.
