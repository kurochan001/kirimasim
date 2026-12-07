# P6 embedding M0: evidence and proposals

[日本語](p6-embedding-m0.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `caa37581` (0.6.0). Status: **approved on 2026-12-06**, all as recommended: proposals A to D went into the specifications, and Verilator in CI is decided when M3 ends. This is M0 of the [embedding plan](p6-embedding-plan.md): which hosts can load a library and its wrapper, what a call across the boundary costs, and the proposals of approval item 4 (LIB_EXPORT_SPEC, RUNTIME_ABI 7, CLI.md and UNSPECIFIED_BEHAVIOR). Nothing in `docs/spec/` or the code changes with this note; the texts below go into the specifications only after a person approves them.

**Moved to P7 (2026-12-06) and back to P6 (2026-12-07).** The maintainer judged P6 complete with its timing plan, and this part moved to P7; it returned to P6 on 2026-12-07, as it was written for P6, and it is complete in 0.6.1.

## Evidence

### 1. Which hosts load a DPI-C library

A probe library in C (`svdpi.h` of kirimasim) adds one to a 129-bit four-state value and counts calls. A probe module imports it, passes `{1'b1, 64'h0123_4567_89ab_cdef, 64'hffff_ffff_ffff_ffff}`, then the same value with its low four bits set to `x1z0`, and calls a function with no arguments 1,000 times.

| Host | Loads the library | How | What the library received |
| --- | --- | --- | --- |
| kirimasim 0.6.0, VM | Yes | `-sv_lib <path>`, without the suffix: kirimasim adds `.dylib` or `.so` (IEEE 1800-2023 Annex J) | 5 words, least significant first; `x` as `aval` 1, `bval` 1 and `z` as `aval` 0, `bval` 1 (Annex H). Results printed as expected |
| kirimasim 0.6.0, native | Yes | The same | The same |
| Verilator 5.054 | Yes | Linked when the model is built (`verilator --binary … -LDFLAGS <library>`) | The same layout for 0 and 1 bits; `bval` is always 0, as Verilator has two states |
| Icarus 13.0 | No | `import "DPI-C"` is a syntax error (`syntax error`, `Invalid module item`) | — |

- Icarus 13.0 cannot host a DPI-C wrapper. It could host only through VPI, with a system task in place of the imports: a second wrapper, which this note does not propose (approval item 5 below).
- One observation on Verilator 5.054, not investigated (its source is not read): in an `initial` block that assigns a constant to a 129-bit variable, prints it, and then assigns `4'bx1z0` to its low bits, the first print shows 0; with `4'b0110` in place of the `x` and `z` bits, it shows the constant. The probe that passes the constant alone gives the right words. M3's matrix therefore uses no `x` or `z` literals on Verilator, and compares Verilator's runs with kirimasim's two-state runs.

### 2. What a call costs

Each probe runs a loop of N iterations in an `initial` block: the loop alone with one addition (`base`), a call of a `void` function with no arguments (`tick`), and a call that passes the 129-bit four-state value in and out (`probe`). Each command ran 5 times with N = 1,000,000 and 11,000,000, in an order that alternated; the cost of one iteration is the difference of the medians divided by 10,000,000 (PERFORMANCE 5.3, the method for short workloads).

- **Host:** Apple M5 Max, 18 cores, 128 GiB, macOS 27.2.1, Apple clang 21.0.0. The load was 2.76 before and 2.31 after, below half the cores, so the times are not exploratory.
- **Versions:** kirimasim release build of `3910ddfc` (the DPI path is the same at `caa37581`); Verilator 5.054 with `-O3`; the library built with `-O2`.

| Host | `base` (ns per iteration) | `tick` (ns per iteration) | `probe` (ns per iteration) |
| --- | --- | --- | --- |
| Verilator 5.054 | 0.0 (the loop is optimized away) | 0.5 | 4.4 |
| kirimasim VM | 85.6 | 73.8 | 226.8 |
| kirimasim native | 85.3 | 73.6 | 225.9 |

**Readings.**

- On Verilator, a call costs a few nanoseconds, even with a 129-bit four-state argument each way.
- On kirimasim, a loop iteration with a call costs 74 to 227 ns, the same on both tiers: an `initial` block with a loop runs on the VM on both. The call itself is part of that; the rest is the loop and the assignment.
- A model's work for one input change is a time slot of the model: the processes that the change wakes, its NBAs, and its outputs read back. Even a small design spends more than a few hundred nanoseconds there (the measurement of that is M1's, with the library). So one call for each input change is affordable on both hosts, and the calling rules below make no batching of calls.

### 3. What exists, and what M1 adds

`vm::Model` already creates a model with its own Context, binds names, drives an input, reads a value, advances to a time inclusively (settling the present time slot when given the present time), and finishes once. (Correction, the same day: a settle at the present time runs a whole new pass of the time slot, its Preponed and Postponed regions included; the [M1 proposal](p6-embedding-m1-proposal.md) splits it.) The calling rules below need four more things from it, all inside the kernel and the VM, with no change of meaning for a direct run:

1. For each output, whether its last change in a call came before or after the model ran an NBA region in that call (the groups of rule 4).
2. The model's Postponed region of a time held until the host's time passes it (rule 5).
3. The root of the model's hierarchical names replaced by the wrapper's (rule 8).
4. The model's output written through C's `stdout` and `stderr` and flushed at the end of each call (rule 9).

## Proposal A: LIB_EXPORT_SPEC

The proposed text of LIB_EXPORT_SPEC, in place of its headings. In it, H is the host simulator, W an instance of the wrapper, M the model that W owns, and t H's present time.

### A.1 What a library holds

- `kirimasim lib-create` compiles one top module and its hierarchy into a library: a wrapper module, a header and two libraries (CLI.md 1).
- The library holds the kernel, the VM, the SIR loader and verifier, the verified design of the top, and, with `--tier=native`, its generated bodies. It is a direct run of the same SIR on the same kernel: the wrapper and the C entries move values and calls across the boundary and decide nothing that a direct run does not (CLAUDE.md, "Decide meaning in one place").
- It holds no introspection model (P8 preparation 6a, approved on 2026-12-06). 6b comes with M4.

### A.2 Which designs are accepted

- **Ports:** the top's ports are `input` and `output` ports of integral types: scalars, packed vectors, packed structures and packed arrays (passed as their bits), signed or not, of any width. `inout` and `ref` ports, interface ports, unpacked arrays, `real`, `string` and other types are errors at `lib-create`.
- **Time:** the design must never schedule an event at a later time than the present. A delay control, a delay of a continuous assignment, a gate, a net or a module path, a timing check, and a wait on time are errors at `lib-create`; a constant `#0` is accepted, as it does not leave the time slot. A time that the model reaches only from a value known at run time (`#d` with `d` a variable) is an error too.
- **Foreign calls:** DPI-C imports and exports and VPI inside the design are errors at `lib-create` in P6.
- **Parameters:** the top's parameters keep the values that elaboration gives them (kirimasim has no option to override them). The wrapper declares the same parameters with those values, and an elaboration-time check refuses any other value that H gives.
- **Everything else** that kirimasim runs directly is accepted, at the same level of support as a direct run, and nothing is dropped in silence.

### A.3 The wrapper

`lib-create` writes `<name>.sv`, a module named like the top, with its ports in the same order and of the same types (`logic` for a four-state library, `bit` for a two-state one, with `--state=2`). Its `timeunit` and `timeprecision` are the model's global precision, so that `$time` in W is H's time in the model's ticks. Its body, generated for each design:

- the DPI-C imports of the entries of A.5;
- a `chandle` for M and a `bit` that its `initial` block sets to 1 at time 0;
- one `always` process sensitive to that bit and to every input port, which creates M on its first run, then makes one call (rule 2) and applies what it returns (rule 4). Only this process calls M during the run, so M is never called by two processes, even on a host that runs processes on several threads;
- a `final` block that ends M (rule 10).

### A.4 Calling rules

1. **Creation.** W's process creates M on its first run, at H's time 0, with W's hierarchical name (`%m`) and the seed of the library (CLI.md, `--seed`, given at `lib-create`). Each instance of W has its own M and its own Context.
2. **One call per wake-up.** Each time W's process wakes, it makes one call with t and the present values of all inputs.
3. **What a call does.** If t is later than M's time, M first runs the Postponed region it held (rule 5) and advances to t. M then drives every input whose value differs from the value it last drove, all of them before any process of M runs, and runs the time slot at t until nothing is left at t but its Postponed region. It reads every output and returns those whose values differ from the values it last returned.
4. **Two groups of outputs.** An output whose last change in the call came before M ran an NBA region in that call is returned in the group *now*; any other changed output is returned in the group *after NBA*. W writes the first group with blocking assignments and the second with nonblocking ones. Once an output has gone out in the group *after NBA* in a time slot of H, its later changes in the same time slot go out in that group too, so that H's NBA region applies them in order. This is what keeps a synchronous design the same as in a direct run: H's flip-flops that sample an output of M at a clock edge see its value from before the edge, and an output that follows an input combinationally changes in H's Active region.
5. **Postponed.** M's Postponed region of a time (`$strobe`, `$monitor`) runs when H's time passes it: at the first call at a later time, or at the end (rule 10). Its values are the final values of that time slot of M.
6. **Ends from M.** A call returns M's state with its outputs. On `$finish`, W calls `$finish` in H; on `$stop`, `$stop`; on `$fatal` or a run-time error of M, M writes its message, and W calls `$fatal` in H. A library has no exit code of its own (RUNTIME_ABI 9.3.9).
7. **Time.** `$time`, `$realtime` and `$stime` in M give H's time; M's own time units apply as in a direct run.
8. **Names.** M's hierarchical names begin with W's hierarchical name in place of the top's name, so `%m`, messages and the like read as they do in a direct run of H's design with the top in place of W.
9. **Output.** M writes its design's output and messages through C's `stdout` and `stderr`, and flushes them at the end of each call, so its lines come in the order of the calls among H's own lines when H also writes through C's streams.
10. **The end.** W's `final` block ends M: M runs its held Postponed region and its final procedures once, at H's time, and is destroyed. A call after the end does nothing and returns the state *ended*.
11. **Threads.** M runs on the thread that calls it and starts no thread. Calls of one M come one at a time (rule A.3); different Ms may be called on different threads at once.

### A.5 The C entries

The header `<name>.h` declares, with `<p>` = `km_<name>`:

| Entry | Use |
| --- | --- |
| `int <p>_abi(void)` | The version of these entries (1 for P6) |
| `void* <p>_create(const char* scope)` | Rule 1; a null result is an error, with a message on `stderr` |
| `int <p>_eval(void* m, long long t, <inputs>, <outputs>, <masks>)` | Rules 2 to 6. Inputs and outputs as DPI-C passes the port types (`svLogicVecVal` or `svBitVecVal` for vectors, `svLogic` or `svBit` for scalars); two masks with a bit per output for the groups of rule 4; the result is the state of rule 6 |
| `void <p>_finish(void* m)` | Rule 10 |
| `void <p>_destroy(void* m)` | Frees M |

No other symbol of the library is visible (RUNTIME_ABI 7). No C++ type and no exception crosses these entries.

### A.6 Limits at the boundary

What may differ from a direct run of H's design with the top in place of W, all listed in UNSPECIFIED_BEHAVIOR (M8 to M12):

- The order of events within a time slot across the boundary, beyond what rule 4 keeps (M8).
- A combinational loop through the boundary converges, if it does, by repeated calls, and H's own limits apply to it (M9).
- The order of M's Postponed output among H's output (M10).
- Only values cross: an output reaches H as a variable's value, with strong strength, and the strengths of M's port nets do not cross (M11).
- On a two-state host, or with a two-state library, `x` and `z` become 0 as DPI-C converts them (M12).

### A.7 Tests

Each test runs H's design directly on kirimasim and the same design with W and its library, and compares the outputs: port shape × width (1, 31, 32, 33, 63, 64, 65, 127, 128, 129) × state mode × clocks and resets × timing of the inputs × tier inside × tier of the host (M2), and the same matrix with Verilator 5.054 as the host (M3).

## Proposal B: RUNTIME_ABI 7

> A library made by `kirimasim lib-create` holds the kernel, the VM and a verified design, and its C entries are those of LIB_EXPORT_SPEC A.5. Only those entries are visible symbols: on Linux through hidden visibility and a version script, on macOS through hidden visibility and an export list. No C++ type, exception or object of the standard library crosses them. Each instance owns one Context, set as the current Context around each entry (9.6), so instances of libraries made from different designs, or by different kirimasim versions, live in one process. The shared library links the C++ runtime of the platform as a shared library; the static library is one relocatable object with only the entries global. Whether both keep two versions apart in one process is checked in M1.

## Proposal C: CLI.md

In section 1, in place of the line on `lib-create`:

```text
kirimasim lib-create [options] --top=<name> --out-dir=<dir> <file>...
```

- `lib-create` compiles one top module as a direct run does, checks it against LIB_EXPORT_SPEC A.2, and writes `<dir>/<name>.sv`, `<dir>/<name>.h`, `<dir>/lib<name>.so` on Linux or `<dir>/lib<name>.dylib` on macOS, and `<dir>/lib<name>.a`.
- It takes the input options of 2.1, `--state`, `--tier=vm|native`, `--seed`, and `--lib-name=<name>` (the top's name by default). The other options of 2.2 are not accepted, as there is no run.
- Exit codes are those of a compile (section 5): 0 when the files are written, 2 for an error in the design or a construct that A.2 refuses, with its position.

## Proposal D: UNSPECIFIED_BEHAVIOR

Five rows for 6.13, "M: VPI and DPI":

| ID | Handling | Diagnostics and options | Clause | Phase |
| --- | --- | --- | --- | --- |
| M8 | An embedded model's outputs reach the host at once or in its NBA region, by LIB_EXPORT_SPEC A.4 rule 4; other orders of events within a time slot across the boundary may differ from a direct run | — | 4.7, 35 | P6 |
| M9 | A combinational loop through the boundary of an embedded model is evaluated by repeated calls, under the host's own limits | — | 4.7 | P6 |
| M10 | An embedded model's Postponed region of a time runs when the host's time passes it, so its lines may come after the host's lines of a later time | — | 4.4.2.9, 21.2 | P6 |
| M11 | Only values cross the ports of an embedded model; its outputs are strong | — | 28.11 | P6 |
| M12 | On a two-state host or with a two-state library, `x` and `z` at the ports become 0 | — | H.7, H.8 | P6 |

## Approval item 5: Verilator in CI

- Ubuntu 24.04 ships Verilator 5.020 (package `5.020-1` in universe; none in noble-updates or noble-backports, looked up on 2026-12-06), older than the 5.054 of the plan. Linux runners would have to build 5.054 from source; the time that takes is not measured.
- Homebrew's stable Verilator is 5.054, with bottles for macOS on Apple Silicon (looked up on 2026-12-06), so a macOS runner installs it without building; its time is not measured either.
- **Recommended:** M3 runs on the maintainer's machine as the plan says, and CI is decided when M3 ends, from the time of a Homebrew install measured in one nightly run on macOS. Per-push CI installs nothing new.

## Not confirmed

- Whether vm::Model's settle at the present time can be repeated many times in one time slot without a cost that grows with the count. M1 measures it.
- Whether a static library made as one relocatable object keeps two kirimasim versions apart in one program, on both platforms. M1 checks it.
- Whether Verilator 5.054 accepts the wrapper's elaboration-time check of parameters, and calls the wrapper's process at time 0 when its bit is set by an `initial` block. M3 checks both.
- Why Verilator 5.054 printed 0 in the probe of evidence 1. Not investigated; M3 avoids the case.
- The cost of a model's time slot for one input change, through the library. M1 measures it.

## Approvals this note needs

1. Proposal A, the text of LIB_EXPORT_SPEC (recommended as written).
2. Proposal B, RUNTIME_ABI 7 (recommended as written).
3. Proposal C, CLI.md (recommended as written).
4. Proposal D, UNSPECIFIED_BEHAVIOR M8 to M12 (recommended as written).
5. Verilator in CI: decided when M3 ends, as recommended above, or now.

**Approved on 2026-12-06:** items 1 to 4 as written, and item 5 as recommended (decided when M3 ends). The specifications were amended in one commit that names this note, and M1 comes next.
