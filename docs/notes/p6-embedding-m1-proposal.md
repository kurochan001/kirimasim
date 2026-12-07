# P6 embedding M1: proposal

[日本語](p6-embedding-m1-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `03e6ddc1`. Status: **approved on 2026-12-06**, all four items as recommended. M1 of the [embedding plan](p6-embedding-plan.md) makes a library that runs on its own, by the approved [LIB_EXPORT_SPEC](../spec/LIB_EXPORT_SPEC.md) and RUNTIME_ABI 7 ([M0](p6-embedding-m0.md)). Implementing it needs a new library, a change to how the kernel runs a time slot of an embedded model, and choices of how the library is built. This note proposes them. They were approved, and went into CLAUDE.md, SCHEDULER_SPEC and LIB_EXPORT_SPEC the same day.

**Moved to P7 (2026-12-06) and back to P6 (2026-12-07).** The maintainer judged P6 complete with its timing plan, and this part moved to P7; it returned to P6 on 2026-12-07, as it was written for P6, and it is complete in 0.6.1.

## What the code shows

Read on `03e6ddc1`:

1. **A settle repeats a whole time slot.** `vm::Model::advanceTo(time())` calls `Scheduler::runThrough`, which runs `runSlot` again for the same time: the Preponed region and the sampling of clocking blocks and sampled values, then the loop of the regions, then the Postponed region, the monitors and the end of the slot for waveforms. LIB_EXPORT_SPEC 4 needs one time slot at t across several calls: sampled once, settled at each call, and closed once (rules 3 and 5). So M0's reading that `vm::Model` "settles the present time slot" was too broad: it opens and closes a new pass of the slot each time.
2. **Output goes through C's streams already.** The kernel writes the design's output and messages with `std::fwrite` to the `FILE*` its Context was given (standard output and standard error by default). Rule 9 needs only a flush at the end of each call.
3. **The NBA region is moved in one place.** In `runSlot`, the loop moves the first non-empty region from Inactive to Post-Observed into Active (`moveFirst`); the first time it moves the NBA region in a call is the point of rule 4.
4. **No solver in a library.** The VM sees only the interface of `solver_adapter`; the executable links Z3 behind it. Its archive is 95 MB in the release build, against 2.9 MB for the kernel, 1.5 MB for the VM and 2.4 MB for SIR.
5. **No install.** kirimasim runs from its build tree; the native tier finds its headers through paths fixed at build time (`native_headers.h.in`). `lib-create` can find the archives the same way.
6. **Position-independent code.** The archives are built as ordinary static libraries. On macOS on Apple Silicon all code is position-independent; whether Linux's default compilers make code that links into a shared library is not confirmed (Ubuntu's compilers make position-independent executables by default, which is not the same).

## Proposal 1: a library `embed`

A new library `embed` (`src/embed/`, namespace `kirimasim::embed`), which may depend on `sir`, `kernel` and `vm`:

- the core of the C entries: it loads the design's saved SIR from bytes, verifies it, makes the model with its own Context, and implements calls by LIB_EXPORT_SPEC 4 over the kernel API of proposal 2;
- the generator of a design's entries: from a verified design, the C source of `<p>_abi`, `<p>_create`, `<p>_eval`, `<p>_finish` and `<p>_destroy`, with the port table that `<p>_eval` uses to move DPI-shaped values to and from the core, and the header `<name>.h`.

The driver's `lib-create` uses the generator and builds the products. CLAUDE.md's table of libraries gains the row:

| Library | Content | May depend on | State |
| --- | --- | --- | --- |
| `embed` | The library that `lib-create` makes: its C entries over the model, and their generator | `sir`, `kernel`, `vm` | Made in P6 (embedding M1) |

**Alternative:** the core in `vm` and the generator in `driver`. Not recommended: the core is a boundary, not tier 1, and the generator must be tested apart from the executable.

## Proposal 2: the time slot of an embedded model

`Scheduler::runSlot` is split into three parts, which a direct run calls in a row as it does today, so that a direct run executes the same code in the same order:

- **open** (the Preponed and Pre-Active regions, and sampling);
- **settle** (the loop of the regions through Pre-Postponed);
- **close** (the final assertions, the monitors, the Postponed region and the end of the slot for waveforms).

An embedded model opens the slot at t on the first call at t, settles it at each call, and closes it when the host's time passes t or at the end. SCHEDULER_SPEC gains a short section:

> **An embedded model's time slot** (LIB_EXPORT_SPEC 4). In a model embedded in another simulator, the regions of a time slot run as in section 3, but the slot stays open across the calls of the host at that time: its Preponed and Pre-Active regions run once, at the first call; each call drives its inputs and runs the loop of the regions through Pre-Postponed until nothing is left; its Postponed region runs once, when the host's time passes the slot or the model ends.

The kernel gains two things for the core, which a direct run does not use:

- a hook called the first time a settle moves the NBA region into Active, so that the core reads the outputs there (rule 4: an output whose value at the end differs from its value at the hook went out after NBA);
- the root of the hierarchical names, given at creation: the kernel's formatting of `%m` and of the scope of messages takes it in place of the top's name (rule 8).

## Proposal 3: how `lib-create` builds the libraries

- **The design** goes into the library as its saved SIR (format 1, the text that `--dump-sir=1` writes), as a constant array; the core reads and verifies it at `<p>_create`. Using the text keeps one format for saved designs.
- **The native tier.** With `--tier=native`, the generated bodies are compiled into the library and linked with it, in place of the `model.so` that a direct run loads; the core registers their module table itself.
- **Linking.** The generated entries, the archives of `embed`, `vm`, `kernel`, `sir` and `valsem`, and the bodies are linked into `lib<name>.so` or `lib<name>.dylib` with an export list: on macOS `-exported_symbols_list`, on Linux a version script whose `local: *` hides the rest. The C++ runtime is the platform's shared one. The static library `lib<name>.a` holds one relocatable object (`ld -r`) with only the entries global.
- **Position-independent archives.** The five archives are built position-independent in every configuration. A direct run's code changes on Linux only, so M1 measures the fixed 25 on Linux before and after; if a time moves beyond the noise of PERFORMANCE 5.3, the archives are built a second time, position-independent, for `lib-create` only.
- **No solver.** The library holds no constraint solver: `randomize()` beyond the VM's own bound fails at run time as in a build with `-DKIRIMASIM_WITH_Z3=OFF`. LIB_EXPORT_SPEC 1 gains that sentence.
- **The compiler** is the one the native tier uses, with its flags (`-O2`, no exceptions or RTTI in the generated entries); kirimasim's own `-ffp-contract=off` holds for every part.

## Proposal 4: M1's steps and tests

M1 makes the products of `lib-create` except the wrapper module, which is M2's: the header, the shared and the static library. `lib-create` refuses what LIB_EXPORT_SPEC 2 refuses. Steps, each with its tests:

1. `embed`'s core over the kernel changes of proposal 2, tested in C++ against direct runs: the groups of rule 4 at clock edges and combinational paths, several calls at one time, the Postponed region held, the names, the ends.
2. The generator and `lib-create`'s products, with the checks of LIB_EXPORT_SPEC 2.
3. The exit test: a C program (C11) loads two instances of one library and one instance of a library made from another design, with `dlopen` and `RTLD_LOCAL`, drives them through their entries, and compares their outputs with direct runs of the same stimulus; it runs on both tiers inside, on Linux and macOS. A tool test reads the symbol tables (`nm`) and accepts only the five entries. Two instances on two threads at once run under ThreadSanitizer (rule 11), and the test runs under AddressSanitizer.
4. The record: the size of the libraries, the time of `<p>_create`, the cost of a call against the number of calls at one time, and the fixed 25 on Linux (proposal 3).

## Not confirmed

- Whether the archives link into a shared library on Linux without position-independent code. M1 checks it first.
- Whether `ld -r` with an export list keeps only the entries global on both platforms.
- Whether two libraries from different kirimasim versions stay apart in one process. M1 checks two libraries from different designs (each holds its own copy of kirimasim) and the symbol tables; a test with two versions needs a second build and is left to M4's record.
- The size of a library and the time of `<p>_create`. M1 measures them.

## Approvals this note needs

1. Proposal 1: the library `embed` and its row in CLAUDE.md (recommended).
2. Proposal 2: the split of `runSlot`, the section of SCHEDULER_SPEC, and the hook and the root of names (recommended).
3. Proposal 3: the saved SIR inside, the native bodies linked in, the export lists, position-independent archives in every configuration if the fixed 25 shows no cost, and no solver, with its sentence in LIB_EXPORT_SPEC 1 (recommended).
4. Proposal 4: M1 without the wrapper, in the four steps above (recommended).
