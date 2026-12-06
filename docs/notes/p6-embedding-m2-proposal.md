# P6 embedding M2: proposal

[日本語](p6-embedding-m2-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Status: approved the same day under the maintainer's standing approval of the recommended options, recorded with the commit that adds this note. M2 of the [embedding plan](p6-embedding-plan.md) (in P7) writes the wrapper module W and runs the matrix of LIB_EXPORT_SPEC 7 with kirimasim as the host. [Execution record](p6-embedding-m2-execution.md).

## What the code and a prototype show

- M1 makes the header and the two libraries, and its C hosts call the entries directly ([execution record](p6-embedding-m1-execution.md)). The generator knows each port's path, width, state and whether it is a scalar (`embed::PortShape`); it knows nothing yet of signedness, parameters or time scales.
- A wrapper written by hand for `tests/embed/counter.sv`, as LIB_EXPORT_SPEC 3 describes it, run by kirimasim as the host with `-sv_lib`, prints what the direct run prints, on both tiers of the host, for a design without time scales and for one under `` `timescale 1ns/1ps `` (2026-12-07). DPI-C passes `chandle`, `longint`, `string` and the port forms as the header declares them; an elaboration-time `$fatal` in a generate condition stops elaboration with its message, and `type(P) == type(real)` and string comparisons work there.
- Three points of LIB_EXPORT_SPEC 3 do not hold as written:
  1. **Time scales.** W "declares `timeunit` and `timeprecision`". When neither the top nor H declares a time scale, a W that does makes H's design an error (IEEE 1800-2023 3.14.2.3 makes a design in which some elements have a time unit and others have none an error; slang reports it), where a direct run of H with the top in W's place runs.
  2. **Port types.** W's ports have "the same types" as the top's. A port whose type comes from a package, or a typedef of the top's own, cannot be written in W: H compiles W, not the model's sources, so the type is not there.
  3. **The first call.** W's process waits for a `bit` that an `initial` block sets at time 0. No order is implied between `initial` and `always` procedures (9.2): if the `initial` block runs first, the process misses the change and creates M only when an input changes.
- **`%m` in W** names W only outside named blocks: the call that creates M must not sit in a named block, or the root of M's names (rule 1) would include the block's name.
- **Names.** A port or parameter of the top may have a name that must be escaped (5.6.1): a keyword, or characters outside a simple identifier. W must write it so.

## Proposal 1: the text of W

`embed::wrapperSource` (beside `entrySource` in `src/embed/generate.cpp`) writes `<name>.sv`, and `lib-create` writes it to the output directory. W, a module named like the top, with every name written as source text writes it (escaped where it must be):

- **Ports** in the top's order, each a packed vector of the top's width and signedness, or a scalar for a scalar port, of `logic` for a four-state type and `bit` for a two-state one (`bit` for every port with `--state=2`); a packed structure or array is passed as its bits, as LIB_EXPORT_SPEC 2 says.
- **Time.** If the top's definition has a time unit (its own, or from a `` `timescale `` or `--timescale`), W declares `timeunit` and `timeprecision` both as the model's global precision; otherwise it declares none, so that W joins H's design exactly when the top would (proposal 2).
- **Parameters** (proposal 3).
- **The entries** as `import "DPI-C"` functions with the forms of LIB_EXPORT_SPEC 5: `chandle` for M, `longint` for t, `string` for the scope, the port forms, `output bit [n-1:0]` for the two masks of n outputs.
- **The process.** Module-level variables, with a prefix that no name of the top begins with, hold M, the state and one value per output. One `always` procedure with no event control at its head: it creates M on its first run, at time 0, after checking `<p>_abi()` (1), with `$sformatf("%m")`, W's name; each run calls `<p>_eval` with `$time` and the inputs, writes each output of the mask *now* with a blocking assignment and each of the mask *after NBA* with a nonblocking one, acts on the state (`$finish` for 1, `$stop` for 2, `$fatal` for 3, naming the library, after M's message; nothing for 0 and 4), and then waits for a change of any input. With no input, an `initial` procedure makes the one call.
- **The end.** A `final` block calls `<p>_finish` and `<p>_destroy`.

## Proposal 2: amend LIB_EXPORT_SPEC 3 for time scales, port types and the first call

- *Time:* "Its `timeunit` and `timeprecision` are the model's global precision when the top has a time unit; when it has none, W declares none, and joins H's design exactly when the top would in a direct run."
- *Types:* "with its ports in the same order and of the same widths and signedness, as packed vectors or scalars of `logic` or `bit`, as the top's types may not exist in H's design." Section 6 and UNSPECIFIED_BEHAVIOR gain it as M13: H sees the ports of W as vectors, so a hierarchical reference from H to a member of a structure port does not resolve.
- *The process:* "one process that creates M and makes its first call when it starts at time 0, then one call each time an input port changes", in place of the `bit` and its `initial` block.

## Proposal 3: parameters

The top's value parameters (not its local parameters) of integral, real and string types are declared in W with the values that elaboration gave, written as literals that keep every bit (`<width>'b...` with `x` and `z`, `$bitstoreal` of the bits of a real, a string literal with escapes). After them, a generate condition for each refuses any other value with `$fatal`, comparing with `===` or the bits of a real, so that `x`, `z`, NaN and the sign of zero are kept. A parameter whose type comes from its value (no data type and no range, 6.20.2) is declared that way in W, and its check also refuses a value of another width or signedness, or of another type for a real or a string, since that value would give the top another type.

Type parameters and value parameters of other types (an unpacked array, a class handle and the like) have no literal W can write. W does not declare them, so H cannot set them: H's elaboration refuses any value it gives them. This keeps LIB_EXPORT_SPEC 2 ("nothing dropped in silence") without refusing the design at `lib-create`; a comment in W names them.

## Proposal 4: the front and `lib-create`

The front's facts of the top grow by the spelling and signedness of each port, and by the definition: its spelling, whether it has a time unit, its value parameters with their values and where their types come from, and the names of the parameters W does not declare (`front::TopModule`). `PortShape`, `ParameterShape` and `WrapperShape` carry them to the generator. The global precision is already in the design.

## Proposal 5: M2's steps and tests

1. W's generator and `lib-create`'s fourth product, with unit tests of the front's facts and of W's text.
2. `tests/embed/run_wrapper_matrix.py` generates designs and testbenches and compares, for each, H with the top's sources (the direct run) against H with W and the library, by H's printed values after each change:
   - **Ports:** widths 1, 31, 32, 33, 63, 64, 65, 127, 128, 129, as scalars, vectors, signed vectors and packed structures, in and out, all in one design per clock form, so that one library serves every width.
   - **Clocks and resets:** one clock; two clocks of unrelated periods; an asynchronous reset; a combinational path from inputs to outputs.
   - **Timing of the inputs:** all at one time; several at one time in separate processes, with `#0`, and by nonblocking assignments; at a clock edge.
   - **State mode** (four-state and `--state=2`) × **tier inside** (vm, native) × **tier of the host** (vm, native); time scales present and absent; parameters accepted and refused.
   - The ends: `$finish`, `$stop` and `$fatal` in M, and the end of H's run with W's `final` block.

The rows whose results differ by a limit of LIB_EXPORT_SPEC 6 check that limit instead of equality. M2 is done when the matrix passes on Linux and macOS in CI.

## Not confirmed

- Whether H's order of events within a time slot keeps every row equal beyond rule 4 (LIB_EXPORT_SPEC 6, M8): the matrix shows it.
- How Verilator (M3) reads W: a W without time scales takes the implementation's default time unit (3.14.2.3), and whether it accepts `type(P) == type(real)` in a generate condition is not checked.

## Approvals this note needs

1. Proposal 1: W's text and where it is generated (recommended).
2. Proposal 2: the amendment of LIB_EXPORT_SPEC 3 and 6 and of UNSPECIFIED_BEHAVIOR (recommended).
3. Proposal 3: parameters, and leaving undeclared those W cannot write (recommended).
4. Proposal 4: the front's facts (recommended).
5. Proposal 5: the steps, and the matrix as M2's exit (recommended).
6. Starting M2 while M1's step 4, its record of sizes and times, waits for a quiet machine and the measurement on Linux. The plan keeps one milestone in work at a time unless the maintainer chooses otherwise; M2 changes nothing that step 4 measures, as W is SystemVerilog beside the libraries (recommended).
