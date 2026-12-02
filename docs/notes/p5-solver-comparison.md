# P5 constraint solver: comparison and the P5.2 prototype

[日本語](p5-solver-comparison.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Status: **the maintainer approved on 2026-12-02 adding Z3 as a dependency of the P5.2 prototype.** Whether P5.3 adopts it is still [decision 11 of the P5 plan](p5-plan.md), taken from the prototype's measurements before P5.3's work item 4.

The order of P5 was amended later on 2026-12-02: P5.3 comes before P5.2, so this prototype runs at the start of P5.3 ([P5 plan, order](p5-plan.md#3-order)). Its approval and plan are unchanged.

## Why

P5.3 (constrained randomization) needs a constraint solver behind `solver_adapter`, and the P5 plan compares candidates during P5.2. The plan's condition is that no GPL or LGPL library becomes a dependency. Seven of the 11 places that UVM's short sets still reach are `randomize` and `rand_mode` ([ledger](p5-uvm-bringup.md)).

## The three SMT libraries

Read on 2026-12-02 at each project's latest release tag, from the files named:

| | Z3 | Bitwuzla | cvc5 |
| --- | --- | --- | --- |
| Release read | `z3-5.3.3` (2026-10-29, commit `430d19e6`) | `0.11.0` (2026-11-21) | `cvc5-1.4.2` (2026-10-08) |
| Licence of the solver | MIT (`LICENSE.txt`) | MIT (`COPYING`) | modified BSD, 3 clauses (`COPYING`) |
| GMP | optional: `option(Z3_USE_LIB_GMP ... OFF)` in `CMakeLists.txt`; off, the build defines `_MP_INTERNAL` and uses Z3's own big integers | required: `dependency('gmp', version: '>=6.3', required: true)` in `src/meson.build` | required: `find_package(GMP 6.3 REQUIRED)` in `CMakeLists.txt`, under every option, `USE_CLN` included |
| MPFR | not used | required: `dependency('mpfr', version: '>=4.2.1', required: true)` | optional: `option(USE_MPFR ...)`; `configure.sh` turns it on by default and `--no-mpfr` turns it off |
| Other required dependencies | Python 3 at build time, threads | CaDiCaL (MIT; the `cadical` option is on by default) | CaDiCaL (MIT), SymFPU (GPL v3 or BSD, 3 clauses, at the user's choice) |
| GPL dependencies | none found in the files read | the other SAT solvers (Kissat and others) are off by default; their licences were not read | CLN, glpk-cut-log, CoCoALib, Normaliz; optional, off by default (`--no-gpl`) |

GMP and MPFR are LGPL v3 as cvc5's `COPYING` states; their own distributions were not read. Under the plan's condition, Bitwuzla and cvc5 are out, as each requires GMP; Z3 meets it when built through CMake with `-DZ3_USE_LIB_GMP=OFF`. That flag is given explicitly: `src/util/mpz.h` chooses `_MP_GMP` on systems other than Windows when neither macro is defined, so a build that bypasses Z3's CMake could link GMP.

Not compared here: a solver of kirimasim's own for the supported subset, and solvers based on BDDs (no BDD library's licence was read).

## What a solver alone does not give

- **Uniformity.** 18.5.9 requires that, without `solve ... before` and `dist`, every legal combination of values has the same probability. An SMT solver returns one model, and changing its random seed does not make the models uniform. Choosing the value bit by bit from SplitMix64 and asking the solver only whether a partial choice can still be completed makes the result depend on nothing but the constraints and the seed, but it favours branches with fewer solutions, so it is not uniform either. Exact uniformity needs the number of solutions of each branch: enumeration for small domains, or a BDD. Where neither applies, what kirimasim does is a question for RANDOMIZE_SPEC, answered before P5.3's work item 4.
- **Repeatability (K4).** The same seed gives the same values on every OS and tier. To be checked in the prototype: Z3 runs with one thread, and its searches are bounded by a resource limit, not by time, since a time limit could end the same search at different points.

## The P5.2 prototype

1. **Dependency.** Z3 at commit `430d19e6` (`z3-5.3.3`), fetched with `FetchContent` as slang is, built through its CMake with `-DZ3_USE_LIB_GMP=OFF`, and linked only to `solver_adapter`; the kernel sees only the adapter's C++ interface (CLAUDE.md, library table). The licence goes into `THIRD_PARTY_NOTICES.md` in the commit that adds it to the build.
2. **The boundary.** `front` lowers constraints to SIR that names no solver; `solver_adapter` turns them into Z3 terms of fixed-width bit-vectors with SystemVerilog's widths, signedness and overflow.
3. **Value choice.** SplitMix64 (SYSTEM_TASKS 13) makes every random choice; Z3 answers satisfiability. Exact counting where the domain allows it; the rest as RANDOMIZE_SPEC will say.
4. **The first distribution test.** With a 1-bit `a`, a 2-bit `b` and the constraint `a -> (b == 0)`, there are five legal combinations, one with `a == 1`: `a == 1` has probability 1/5, and 1/2 with `solve a before b` (18.5.9). A test that only checks that every value meets the constraints cannot tell the two apart. The test runs a fixed number of seeds and checks the frequencies within bounds that RANDOMIZE_SPEC will fix.
5. **Measurements.** Solves per second, peak RSS, and Z3's build time and size, on the UVM cases with `randomize() with` (stage 4 of the short sets); the same seed on Linux and macOS and on both tiers.

## Not confirmed

kirimasim's speed, distributions and repeatability with Z3 have not been measured. The names of Z3's parameters for one thread and for resource limits are to be read from its documentation in the prototype.
