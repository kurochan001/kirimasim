# RANDOMIZE_SPEC: constrained randomization

[日本語](RANDOMIZE_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Pseudorandom system functions and constraint-based object
randomization are separate capabilities; check the [implemented query and random
functions](../REFERENCE_MANUAL.md#queries-mathematics-and-random-values) before using
this plan.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; constrained randomization moves to P5 ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

Priority: P5. The four sections below were written on 2026-12-02 for the first slice of P5.3.

## The constraints supported

Approved 2026-12-02 for the first slice ([proposal](../notes/p5-randomization-proposal.md)); later slices add to it.

- **Random variables (18.4).** `rand` class properties of integral types (packed vectors, enumerations, packed structures), and `rand` handles of class type, whose objects are randomized with the one that holds them (18.4.1). `rand_mode` of one variable and of all of an object's (18.8); `constraint_mode` (18.9); `pre_randomize` and `post_randomize`, called around the solve through the object's class (18.6.2).
- **Calls.** `randomize()`, which is virtual: it randomizes the object's own class with the constraints of every class in its chain (18.5, 18.6); `randomize() with {...}` (18.7); `std::randomize(v...) with {...}` of variables (18.12).
- **Constraints (18.5).** Expressions of integral operands with SystemVerilog's widths and signedness (11.6, 11.8); `inside` of values and ranges; `dist` with `:=` and `:/`; implication `->` and `if`/`else`; `solve ... before`; `soft`. State variables, and any expression that reads no random variable, are values taken when the call starts.
- **Not yet:** `randc`, random arrays and queues and their sizes, `foreach` and array reductions in constraints, `unique`, functions in constraints, `randomize(v...)` of a subset, `shuffle`, the broader `randcase` and `randsequence`. Such a constraint is a compile-time error at its place, `kirima-constraint-unsupported` (UNSPECIFIED_BEHAVIOR K4): a design never runs with a constraint dropped.
- **Value choice (UNSPECIFIED_BEHAVIOR K7).** Without `solve ... before` and `dist`, 18.5.9 gives every legal combination of the random variables the same probability. When the random bits of a call total at most 16, kirimasim enumerates the combinations with its own evaluation of the constraints and chooses one of the legal ones uniformly, with the object's generator. Beyond that it chooses variable by variable, in `solve ... before` order and then declaration order, each uniformly among the values that can still be completed: an approximation, not uniform over the combinations. Either way the choice depends on the constraints and the seed only.
- **Failure (18.6.3; K5).** A contradiction makes the call return 0 and leave every variable unchanged; soft constraints are dropped, lowest priority first (18.5.13), before a contradiction is reported; a warning names the constraint blocks, or an error under `--randomize-fail=error` (CLI.md 2.3).

## The two-stage boundary of the solver

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- **In SIR.** Each class with random variables or constraints has a constraint set: its random variables and its constraint blocks, each a list of expressions in a typed table of constants, random variables, state operands and operators at fixed widths. `front` makes every width and sign explicit, so the table has no implicit conversion and names no solver. A derived class's set lists its base's. An instruction `randomize` takes the set, the object (or references to the variables for `std::randomize`) and the state values, and gives 1 or 0. SIR_SPEC gives the encoding.
- **In the kernel.** The kernel declares a C++ interface for solving a set; `solver_adapter` implements it, with Z3 behind a bit-vector problem that answers whether an assignment of some variables can be completed. The VM gathers the set of the object's dynamic class and calls the interface. Bodies with `randomize` stay on the VM.
- **Repeatability (K4).** The solver is asked only whether partial choices can be completed, and the values come from kirimasim's generators, so the same seed gives the same values on every OS and tier and with any version of the solver. The solver runs with one thread and a limit on its own steps, never on time.

## The format of the random state

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- Every process and every object has a SplitMix64 generator (SYSTEM_TASKS 13.1). An object's starts, when the object is made, as the next seed of the generator of the process that runs `new`, or of the instance's or package's initialization generator outside a process (18.14.3; SYSTEM_TASKS 13.2). A shallow copy (`new obj`) gets a copy of the original's state.
- `srandom(seed)` gives the generator the state of the seed's low 32 bits as an unsigned number; `get_randstate()` gives the state as 16 lowercase hexadecimal digits, and `set_randstate()` takes such a string, warning and changing nothing for any other (UNSPECIFIED_BEHAVIOR I10), for processes and objects alike.

## Tests of the distributions

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- **Mechanism matrices** in `tests/suite/`: the variable × the constraint form × where the call is (a method, through a handle, through a base handle, `with`, `std::randomize`) × `rand_mode` and `constraint_mode`; each checks that every value meets the constraints and that a contradiction returns 0 and leaves the values.
- **Distributions.** Fixed seeds and a fixed number of calls; the counts are checked against bounds computed from the standard's rule (binomial bounds at a fixed false-failure probability), never from kirimasim's outputs. The first case is a 1-bit `a`, a 2-bit `b` and `a -> (b == 0)`: `a == 1` with probability 1/5, and 1/2 with `solve a before b` (18.5.9).
- **Repeatability.** The same seed gives the same values on Linux and macOS and on both tiers.

## Approved P1 execution amendments (2026-10-25)

The following operative contracts are normative amendments to the sections
identified in each contract. They supersede earlier incomplete or excluded
forms only as explicitly specified. Evidence sections retain their original
provenance and do not claim implementation. The
[approval record](../notes/p1-execution-contracts-2026-10-25.md) fixes scope and
preserves existing expectations and external ABI versions.

- [Class identity, initialization, ownership and execution, sections 1–10](../notes/class-runtime-proposal.md).
