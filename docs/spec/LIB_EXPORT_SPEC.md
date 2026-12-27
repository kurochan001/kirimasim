# LIB_EXPORT_SPEC: DPI library output

[日本語](LIB_EXPORT_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Exporting a model as a library is an embedding interface distinct
from loading a VPI plugin; the [interface
reference](../REFERENCE_MANUAL.md#unimplemented-interfaces) identifies unavailable
driver forms.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; DPI library export moves to P6 ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

Priority: P6 (moved to P7 on 2026-12-06, when P6 was judged complete, and returned to P6 on 2026-12-07; complete in 0.6.1). Status: **approved (2026-12-06)**, as proposal A of [P6 embedding M0](../notes/p6-embedding-m0.md), which gives the evidence behind it. Sections 2 and 3 amended, and M13 added to section 6, on 2026-12-07 ([M2 proposal](../notes/p6-embedding-m2-proposal.md) proposals 2 and 3); section 2 and rule 6 amended, and M14 added to section 6, the same day ([M3 proposal](../notes/p6-embedding-m3-proposal.md) proposal 2). Implemented in part: M1 of the [embedding plan](../notes/p6-embedding-plan.md) implements sections 1, 2, 4 and 5, and M2 section 3; the tests of section 7 come with M2 and M3.

In this document, H is the host simulator, W an instance of the wrapper, M the model that W owns, and t H's present time.

## 1. What a library holds

- `kirimasim lib-create` compiles one top module and its hierarchy into a library: a wrapper module, a header and two libraries (CLI.md 1).
- The library holds the kernel, the VM, the SIR loader and verifier, the verified design of the top, and, with `--tier=native`, its generated bodies. It is a direct run of the same SIR on the same kernel: the wrapper and the C entries move values and calls across the boundary and decide nothing that a direct run does not (CLAUDE.md, "Decide meaning in one place").
- It holds no introspection model (P8 preparation 6a, approved on 2026-12-06).
- The name `<dir>/<name>.kdb` is reserved for the saved database of P8 preparation 6b. `lib-create` writes nothing there before P8, and no other product takes that name; P8 sets its contents ([M4 proposal](../notes/p6-embedding-m4-proposal.md) proposal 6, approved on 2026-12-07).
- It keeps `lib-create`'s waveform options and the version of kirimasim that made it, for the dumps of its instances (WAVEFORM.md 8).
- It holds no constraint solver: a `randomize()` that needs one ([RANDOMIZE_SPEC](RANDOMIZE_SPEC.md), "Without Z3") fails at run time, as in a build with `-DKIRIMASIM_WITH_Z3=OFF` ([M1 proposal](../notes/p6-embedding-m1-proposal.md) proposal 3, approved on 2026-12-06).

## 2. Which designs are accepted

- **Ports:** the top's ports are `input` and `output` ports of integral types: scalars, packed vectors, packed structures and packed arrays (passed as their bits), signed or not, of any width. `inout` and `ref` ports, interface ports, unpacked arrays, `real`, `string` and other types are errors at `lib-create`.
- **Time:** the design must never schedule an event at a later time than the present. A delay control, a delay of a continuous assignment, a gate, a net or a module path, a timing check, and a wait on time are errors at `lib-create`; a constant `#0` is accepted, as it does not leave the time slot. A time that the model reaches only from a value known at run time (`#d` with `d` a variable) is an error too.
- **Foreign calls:** DPI-C imports and exports and VPI inside the design are errors at `lib-create` in the P6 embedding model.
- **Parameters:** the top's parameters keep the values that elaboration gives them (kirimasim has no option to override them). The wrapper declares the top's value parameters of integral, real and string types, not the local ones, with those values, and an elaboration-time check refuses any other value that H gives them; for a parameter whose type comes from its value (IEEE 1800-2023 6.20.2), it also refuses a value of another width, signedness or type, which would give the top another type. The wrapper does not declare type parameters and value parameters of other types, which it cannot write as literals, so H cannot set them (amended 2026-12-07). The checks are elaboration severity tasks (IEEE 1800-2023 20.10.1): a host that reports them as warnings refuses a value only while those warnings end its elaboration, as Verilator 5.054 does with its warning `USERFATAL` unless warnings are made non-fatal (amended 2026-12-07, [M3 proposal](../notes/p6-embedding-m3-proposal.md)).
- **Everything else** that kirimasim runs directly is accepted, at the same level of support as a direct run, and nothing is dropped in silence.

## 3. The wrapper

`lib-create` writes `<name>.sv`, a module named like the top, with its ports in the same order and of the same widths and signedness, as packed vectors or scalars of `logic` for a four-state type and `bit` for a two-state one (`bit` for every port of a two-state library, with `--state=2`), since the top's own types may not exist in H's design. Its names are the top's, escaped where they must be (5.6.1). When the top has a time unit, its own or one from a `` `timescale `` or `--timescale`, W's `timeunit` and `timeprecision` are the model's global precision, so that `$time` in W is H's time in the model's ticks; when the top has none, W declares none, and joins H's design exactly when the top would in a direct run (3.14.2.3). Its body, generated for each design (amended 2026-12-07, [M2 proposal](../notes/p6-embedding-m2-proposal.md)):

- the elaboration-time checks of its parameters (section 2);
- the DPI-C imports of the entries of section 5;
- a `chandle` for M;
- one process, which creates M and makes its first call when it starts at time 0, then makes one call (rule 2) each time an input port changes, and applies what each call returns (rule 4); with no input port, it makes only the first call. It waits for no variable that an `initial` block sets, as no order is implied between `initial` and `always` procedures (9.2). Only this process calls M during the run, so M is never called by two processes, even on a host that runs processes on several threads;
- a `final` block that ends M (rule 10).

## 4. Calling rules

1. **Creation.** W's process creates M on its first run, at H's time 0, with W's hierarchical name (`%m`) and the seed of the library (CLI.md, `--seed`, given at `lib-create`). Each instance of W has its own M and its own Context.
2. **One call per wake-up.** Each time W's process wakes, it makes one call with t and the present values of all inputs.
3. **What a call does.** If t is later than M's time, M first runs the Postponed region it held (rule 5) and advances to t. M then drives every input whose value differs from the value it last drove, all of them before any process of M runs, and runs the time slot at t until nothing is left at t but its Postponed region. It reads every output and returns those whose values differ from the values it last returned.
4. **Two groups of outputs.** An output whose last change in the call came before M ran an NBA region in that call is returned in the group *now*; any other changed output is returned in the group *after NBA*. W writes the first group with blocking assignments and the second with nonblocking ones. Once an output has gone out in the group *after NBA* in a time slot of H, its later changes in the same time slot go out in that group too, so that H's NBA region applies them in order. This is what keeps a synchronous design the same as in a direct run: H's flip-flops that sample an output of M at a clock edge see its value from before the edge, and an output that follows an input combinationally changes in H's Active region.
5. **Postponed.** M's Postponed region of a time (`$strobe`, `$monitor`) runs when H's time passes it: at the first call at a later time, or at the end (rule 10). Its values are the final values of that time slot of M.
6. **Ends from M.** A call returns M's state with its outputs. On `$finish`, W calls `$finish` in H; on `$stop`, `$stop`; on `$fatal` or a run-time error of M, M writes its message, and W calls `$fatal` in H. A library has no exit code of its own (RUNTIME_ABI 9.3.9). M's held Postponed region and its final procedures wait for the end of rule 10, so they run when and if the top's would in a direct run on H; the Postponed region of the time slot in which M ended does not run, as after `$finish` in a direct run (amended 2026-12-07).
7. **Time.** `$time`, `$realtime` and `$stime` in M give H's time; M's own time units apply as in a direct run.
8. **Names.** M's hierarchical names begin with W's hierarchical name in place of the top's name, so `%m`, messages and the like read as they do in a direct run of H's design with the top in place of W. Types keep the top's name: `$typename` of a type declared in the design and the name of a class in a message about its constraints read as in a direct run of the top alone; a waveform that M writes keeps its scopes' own names (approved 2026-12-06, [note](../notes/p6-embedding-m1-names.md)).
9. **Output.** M writes its design's output and messages through C's `stdout` and `stderr`, and flushes them at the end of each call, so its lines come in the order of the calls among H's own lines when H also writes through C's streams.
10. **The end.** W's `final` block ends M: M runs its held Postponed region and its final procedures once, at H's time, and is destroyed. A call after the end does nothing and returns the state *ended*.
11. **Threads.** M runs on the thread that calls it and starts no thread. Calls of one M come one at a time (section 3); different Ms may be called on different threads at once.

## 5. The C entries

The header `<name>.h` declares, with `<p>` = `km_<name>`:

| Entry | Use |
| --- | --- |
| `int <p>_abi(void)` | The version of these entries (1 since 0.6.1) |
| `void* <p>_create(const char* scope)` | Rule 1; a null result is an error, with a message on `stderr` |
| `int <p>_eval(void* m, long long t, <inputs>, <outputs>, <masks>)` | Rules 2 to 6. Inputs and outputs as DPI-C passes the port types (`svLogicVecVal` or `svBitVecVal` for vectors, `svLogic` or `svBit` for scalars); two masks with a bit per output for the groups of rule 4; the result is the state of rule 6 |
| `void <p>_finish(void* m)` | Rule 10 |
| `void <p>_destroy(void* m)` | Frees M |

No other symbol of the library is visible (RUNTIME_ABI 7). No C++ type and no exception crosses these entries.

## 6. Limits at the boundary

What may differ from a direct run of H's design with the top in place of W, all listed in UNSPECIFIED_BEHAVIOR (M8 to M14):

- The order of events within a time slot across the boundary, beyond what rule 4 keeps (M8).
- A combinational loop through the boundary converges, if it does, by repeated calls, and H's own limits apply to it (M9).
- The order of M's Postponed output among H's output (M10).
- Only values cross: an output reaches H as a variable's value, with strong strength, and the strengths of M's port nets do not cross (M11).
- On a two-state host, or with a two-state library, `x` and `z` become 0 as DPI-C converts them (M12).
- H sees W's ports as vectors and scalars of the top's widths: a hierarchical reference from H to a member of a structure port or an element of an array port does not resolve; and H cannot set the parameters that W does not declare (section 2) (M13).
- When M ends the run (rule 6), H writes its own lines for that end in its own form, naming W's position, and M writes its message in kirimasim's form; what H's end then does, such as whether final procedures run after `$stop` or `$fatal`, is H's, as for the top in a direct run on H (M14).

## 7. Tests

Each test runs H's design directly on kirimasim and the same design with W and its library, and compares the outputs: port shape × width (1, 31, 32, 33, 63, 64, 65, 127, 128, 129) × state mode × clocks and resets × timing of the inputs × tier inside × tier of the host (M2), and the same matrix with Verilator 5.054 as the host (M3).
