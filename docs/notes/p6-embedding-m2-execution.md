# Embedding M2: execution record

[日本語](p6-embedding-m2-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. This note records the implementation of the [approved M2 proposal](p6-embedding-m2-proposal.md) of the [embedding plan](p6-embedding-plan.md), step by step (proposal 5).

## What runs

| Step | Commits | What runs |
| --- | --- | --- |
| 1. W's generator | The commit of this note | `kirimasim lib-create` writes its fourth product, the wrapper module `<name>.sv` of LIB_EXPORT_SPEC 3: the top's name, its value parameters with the values that elaboration gave them and their checks, its ports as vectors and scalars of their widths and signedness, a time unit exactly when the top has one, the DPI-C imports of the entries, one process that calls M, and a `final` block. kirimasim as the host runs W with `-sv_lib` on both of its tiers |
| 2. The matrix | The commit of this note | `embed/wrapper_matrix` runs the matrix of LIB_EXPORT_SPEC 7 with kirimasim as the host: 76 rows, each the same as its direct run on macOS (2026-12-07). M2 ends when it passes on Linux and macOS in CI, which it did in run 47716352531 at `bb8eb664` (2026-12-07): M2's exit is met |

## Step 1: W's generator

### Where the rules live

- **What W repeats of the top** is read in the front, which alone sees slang: `front::TopModule` (`topModule` in `src/front/lower.cpp`) gives the definition's spelling, whether it has a time unit (`DefinitionSymbol::timeScale`, set by its own declarations, a `` `timescale `` or `--timescale`), and its value parameters other than local ones, with the bits of their values and whether their types come from their values (an implicit type with no packed dimension, 6.20.2); `front::TopPort` gains each port's spelling and signedness. A name is written as it is when it is a simple identifier that is no keyword of IEEE 1800-2023, and escaped otherwise (`sourceIdentifier`).
- **W's text** is written in one place, `embed::wrapperSource` in `src/embed/generate.cpp`, from `PortShape` and `WrapperShape`, as mechanically as the entries: it decides nothing that the calling rules decide, which stay in the core (LIB_EXPORT_SPEC 4).
- **`lib-create`** converts the front's facts to the shapes (`wrapperShape` in `src/driver/lib_create.cpp`) and writes `<name>.sv` beside the header and the libraries.

### Readings

- **The process.** W's `always` procedure has no event control at its head: it makes its first call when it starts, at time 0, and then waits for a change of any input. A wrapper that waits for a variable set by an `initial` block, as section 3 first said, may miss it, as no order is implied between `initial` and `always` procedures (9.2). With no input, an `initial` procedure makes the one call.
- **W's own names** (the handle, the state, the values of the outputs and the masks) begin with `km_`, or with `km1_`, `km2_` and so on when a port or a parameter of the top begins with `km_`, so that they never hide a name of the top.
- **The checks.** A parameter's check compares with `===` (an integral value, with its `x` and `z`) or the bits of a real (`$realtobits`, which tells NaN and the sign of zero), so that only the value that the library was made with passes. For a parameter whose type comes from its value, W declares it the same way, and the check also asks for the width (`$bits`) and the signedness of an integral value, read as whether `(P & 0) - 1` is negative, which holds whatever its bits are, and for the type of a real or a string value (`type(P) == type(real)`). The messages pass names and values as arguments, so a `%` in them is no conversion.
- **What W does not declare** (type parameters, and values of types W cannot write as literals) is named in a comment; H's elaboration refuses any value that H gives them (LIB_EXPORT_SPEC 2, M13).
- **Time.** W's time unit is the model's global precision, as `timeExponentText` writes it, so `$time` in W is the t of the entries.

### Tests

- `kirimasim_embed_check_tests`: the front's facts of a top with every kind of parameter (from a declaration and from its value, `signed` and `unsigned` without a range, real, shortreal, string, a type parameter and an unpacked array, a local parameter), an escaped name, a keyword as a port name, a signed port, and a top without a time unit.
- `kirimasim_embed_entry_tests`: W's text from given shapes: the header, the time unit, each kind of check, the comment of what is not declared, the imports in the order of the entries, the process with the two groups of rule 4 and the ends of rule 6, the `final` block; the prefix that moves when a port begins with `km_`; a top with no input and with no port.
- `cli/lib_create`: `<name>.sv` among the products (its expectation changes in its own commit, right after the commit of this note).
- `embed/wrapper_matrix` (step 2).
- By hand, 2026-12-07, kirimasim as the host on both tiers: the counter of `tests/embed`, four-state and two-state, a design under `` `timescale 1ns/1ps `` with every kind of parameter, escaped and signed ports and a port that begins with `km_`, and a design with no input and a `final` block, each printing what its direct run prints. H's overrides that differ in value, width, signedness or type were refused with W's messages; equal ones were accepted; a value for an undeclared parameter was refused by H's elaboration. The matrix of step 2 makes these checks a test.

## Step 2: the matrix

### What it runs

`tests/embed/run_wrapper_matrix.py` generates each design and its testbench H, runs H with the design's sources (the direct run), makes the library with `--tier=vm` and `--tier=native`, and runs H with W and `-sv_lib` on both tiers of the host; the lines that H and the design print, in order, and the exit code must be those of the direct run on the same tier of the host.

- **Four designs, one per clock form:** one clock under `` `timescale 1ns/1ps ``; two clocks of unrelated periods without a time scale; an asynchronous reset under a time scale; combinational paths only. Each has, for every width 1, 31, 32, 33, 63, 64, 65, 127, 128 and 129, an unsigned and a signed input and output; a scalar, a two-state vector and a packed structure of a package, in and out; and combinational outputs beside the flip-flops. Signed outputs reach H through wider signed nets, so W's signedness shows.
- **The timing of the inputs,** in four phases of one testbench, three times each: all inputs in one process; in two processes of a `fork`; changed again after `#0`; by nonblocking assignments at a clock edge. Some cycles put `x` and `z` in the inputs.
- **Rule 4:** H's flip-flops sample outputs at the first clock's edges, in the Active region and again after `#0`, in the Inactive region, which comes after W's call whatever the order of the Active region and before the NBA region; after phase 0, H reads the combinational outputs after `#0`.
- **State mode,** four-state and `--state=2` for the library, the direct run and the host; **tier inside** and **tier of the host**, vm and native.
- **The ends:** a model that calls `$finish`, `$stop` or `$fatal` when an input rises, and one that H ends, with a `final` block in the model and H's own `final` blocks before and after the instance; the model's message must reach H's standard error.
- **Parameters:** H gives none, the library's values (accepted), or another value, width, real, string or bits (refused: H's run ends with exit code 2 and W's message, while the direct run takes it).

### Readings

- **No line depends on an order the standard leaves open (4.7):** inputs change at even times and clock edges are at odd times; H prints with `$strobe`, and the design with `$display` only at its clock edges; nothing changes at time 0 that a process could miss by starting later (9.2): the reset falls at time 4, and the combinational design counts its input's changes only after time 0.
- **M's final procedures wait for H's end (rule 10).** With H's own `final` blocks added, the matrix showed that M ran its final procedures in the call in which it ended (`$finish`, `$stop`, `$fatal`), before H's, where rule 10 runs them in W's `final` block and a direct run runs the top's among H's. `vm::Model` now keeps the end of a design that ends in `enter` or `settle` for `finish` (`Model::Impl::stop`), which `embed::Instance::finish` calls also after such an end (2026-12-07). The Postponed region of the time slot in which M ended does not run, as that region does not run after `$finish` in a direct run. A call that does not fit M, and an event at a later time, still end M at once, as boundary errors.
- **The matrix sees a broken wrapper.** Wrappers changed by hand on 2026-12-07 fail it: with the group *after NBA* written by blocking assignments, the Inactive samplers of the three clocked designs differ; with the group *now* written by nonblocking assignments, the `#0` reads differ in every design; with W's ports unsigned, the wider nets differ.

## Not confirmed

- Whether every row is equal on Linux, which CI runs.
- A two-state library in a four-state host, and the reverse: M12 says how they differ from a direct run; the matrix runs only rows whose library, direct run and host have the same state mode.
- How Verilator (M3) reads W: its default time unit for a W without one, and `type(P) == type(real)` in a generate condition.
