# P5.3 proposal: constrained randomization, first slice

[日本語](p5-randomization-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `d40251c0`. Status: **approved by the maintainer on 2026-12-02**: the value choice (option B) first, then the scope, the boundary and the random state, as recommended. RANDOMIZE_SPEC's four sections and UNSPECIFIED_BEHAVIOR K2, K4, K5 and K7 now say it; SIR_SPEC gets the encoding with step 2.

## Why

After P5.1's mechanisms, every place that UVM's short sets still reach is `randomize()` or `rand_mode` (9 places; [ledger](p5-uvm-bringup.md)), and the P5 plan now puts P5.3 before P5.2 so that the package compiles and P5.1's checkpoints can be judged ([plan, order](p5-plan.md)). `randomize()` is virtual (18.5): a call through a base handle randomizes the object's own class, with the constraints of every class in its chain, so the library's constrained classes (`uvm_sequence_library`, `uvm_reg_field`, `uvm_mem_mam_policy`) are reached by its plain calls. RANDOMIZE_SPEC has headings only; this proposal fills its four sections for a first slice and names what later slices add.

## What the first slice covers

**Random variables (18.4).** `rand` class properties of integral types (packed vectors, enumerations, packed structures) and `rand` handles of class type, whose objects are randomized with the one that holds them (18.4.1); `rand_mode` of a variable and of all of an object's (18.8); `constraint_mode` (18.9); `pre_randomize` and `post_randomize`, called around the solve, through the object's class (18.6.2); `randomize()` and `randomize() with {...}` (18.7), and `std::randomize(v...) with {...}` of variables (18.12).

**Constraints (18.5).** Expressions of integral operands with SystemVerilog's widths and signedness (11.6, 11.8); `inside` of values and ranges; `dist` with `:=` and `:/`; implication `->` and `if`/`else`; `solve ... before`; `soft`. State variables, and any expression that reads no random variable, are values taken when `randomize()` starts (18.5.11 for functions comes later).

**Later slices.** `randc` (K4's cycles), random arrays, queues and their sizes, `foreach` and array reductions in constraints, `unique`, functions in constraints, `randomize(v...)` of a subset, `shuffle`, the broader `randcase` and `randsequence`. A constraint outside the slice is a compile-time error, `kirima-constraint-unsupported` (K4), at its place, so a design never runs with a constraint dropped.

## The two-stage boundary (work item 4)

- **SIR.** Each class with random variables or constraints gets a *constraint set*: its random variables (the leaf fields, with `rand`), and its constraint blocks, each a list of expressions in a typed expression table: constants, random variables, state operands, and the operators of the slice at fixed widths. `front` makes every width and sign explicit (extensions, the context width of 11.6), so the table has no implicit conversion and names no solver. A derived class's set lists its base's.
- **The instruction.** `%r:s2<32> = randomize !kN, <handle>, <state values>...` evaluates `pre_randomize`, solves, applies, evaluates `post_randomize`; `with` adds an inline set to the call; `std::randomize` takes references to the variables.
- **The kernel side.** The kernel declares a C++ interface for solving a constraint set; `solver_adapter` implements it with Z3, as the [prototype](p5-solver-comparison.md) plans; the driver links the adapter. The VM gathers the set of the object's dynamic class and calls the interface. Generated code keeps such bodies on the VM.

## The random state (work item 1)

Each object gets a SplitMix64 generator when it is made, its state the next seed of the generator of the process that runs `new`, or of the instance's or package's initialization generator outside a process (18.14.3; SYSTEM_TASKS 13). `obj.srandom(seed)`, `get_randstate()` and `set_randstate()` work as the process's do, with the state as 16 lowercase hexadecimal digits (I10).

## Value choice (decided 2026-12-02: option B)

18.5.9 requires that, without `solve ... before` and `dist`, every legal combination of the random variables has the same probability. A solver gives one solution, so the value choice is kirimasim's. Every option draws from the object's generator and asks the solver only whether a partial choice can be completed, so the result depends on the constraints and the seed only, on every OS and tier, and with any version of Z3 (K4).

| Option | Uniform over legal combinations | Cost |
| --- | --- | --- |
| A. Variable by variable: in `solve ... before` order, then declaration order, each variable uniform among the values that can still be completed, found by bisection | No: favours branches with fewer solutions; `a -> (b == 0)` gives `a == 1` with 1/2, not 1/5 | About 2×width solver calls per variable |
| B. Exact count where small: when the random bits total at most a bound (proposed: 16), enumerate the combinations with kirimasim's own evaluation of the expression table (no solver call), and choose one of the legal ones uniformly; above it, option A, documented as an approximation in UNSPECIFIED_BEHAVIOR | Yes up to the bound | At most 2^16 evaluations of the table, a few milliseconds |
| C. Exact count with a BDD library for every set it can represent within a node budget, option A beyond it | Yes up to the budget | A new dependency (CUDD, Sylvan; licences not confirmed) |

**Recommendation: B.** It is exact where the standard's examples and most testbench fields with small domains live, needs no new dependency, and keeps the approximation visible as a documented rule. C can replace the bound later without changing the boundary.

## Failure (work item 5)

A contradiction makes `randomize()` return 0 and leave every variable unchanged (K5), with a warning naming the constraint blocks of the set, or an error under `--randomize-fail=error` (CLI.md 2.3, approved 2026-10-19). Soft constraints are dropped, lowest priority first (18.5.13), before a contradiction is reported.

## Tests (the oracle of RANDOMIZE_SPEC)

- **Mechanism matrices** in `tests/suite/`: the variable (integral, enumeration, packed structure, handle) × the constraint form × where the call is (a method, through a handle, through a base handle, `with`, `std::randomize`) × `rand_mode` and `constraint_mode`; each checks that every value meets the constraints and that a contradiction returns 0 and leaves the values.
- **Distribution tests**: fixed seeds, a fixed number of calls, and bounds on the counts computed from the standard's rule (binomial bounds at a fixed false-failure probability), never from kirimasim's outputs; the first is `a -> (b == 0)` with 1/5 and, with `solve a before b`, 1/2.
- **Repeatability**: the same seed gives the same values on Linux and macOS and on both tiers.

## Specification changes

RANDOMIZE_SPEC's four sections as above; SIR_SPEC (constraint sets, the expression table, `randomize`); SYSTEM_TASKS 13 (objects' generators and their methods); UNSPECIFIED_BEHAVIOR K1, K2, K4, K5 (and, with option B, the bound and the approximation beyond it); CLI.md (`--randomize-fail` as implemented).

## Order of work

1. Random state of objects (work item 1), with its matrix.
2. Lowering of random variables and constraint sets to SIR, with the verifier and text form; `kirima-constraint-unsupported` for the rest.
3. `solver_adapter` with Z3 (the prototype), the kernel interface, value choice, `randomize()` and its hooks. After steps 2 and 3, UVM's package compiles, and P5.1's checkpoints can be judged.
4. Distribution and repeatability tests; measurements.

## Recommendation

Approve the scope, the boundary and the random state as written, and option B for the value choice.
