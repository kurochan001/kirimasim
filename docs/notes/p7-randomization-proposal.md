# Randomization: seeds, ordering, uniformity and dist ranges (P7, G12)

[日本語](p7-randomization-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Proposed 2026-12-15; approved by the maintainer on 2026-12-15, questions 1 to 4 as recommended (#215 under its measurement condition). This note covers four bug issues in the randomization group of G12 ([P7 exit](p7-exit-proposal.md)): #210, #214, #215 and #216. Each one disagrees with an approved rule of the specification: UNSPECIFIED_BEHAVIOR K1 for #210, and K7 for the other three. So each needs an amendment before the fix (CLAUDE.md, "Changes that disagree with the specification"). #182 was fixed on 2026-12-04 (`23dd7ae5`). #213 was fixed on 2026-12-15 (`ec9af1c7`). #183 and #184 are missing diagnostics in slang, and they go through the fork with the other `(slang)` issues.

## 1. #210: every initialization RNG starts from the default seed (K1)

**The standard.** IEEE 1800-2023 18.14.1 gives every module instance, interface instance, program instance and package an initialization RNG. Each of them is seeded with the default seed. The default seed is one implementation-dependent value.

**kirimasim now.** SYSTEM_TASKS 13.2 (approved 2026-10-21) starts each initialization RNG from the default seed XOR the FNV-1a hash of its hierarchical name. As a result, two instances of one module draw different numbers. The rule read "the default seed is implementation-dependent" as allowing a different seed for each instance. The clause says "the default seed", one value for all of them, so that reading does not hold. Interface and program instances have no initialization RNG of their own.

**Proposal.** Every initialization RNG starts as `--seed` itself. Peer instances, interface and program instances, and packages then draw the same numbers, as the clause gives. A procedure and an object made by a static initializer still take the next seed of their instance's RNG, in the order of SYSTEM_TASKS 13.2, which stays as it is.

**Cost.** This changes the numbers of every run that draws random values, also with a single instance: the hash of `top` is no longer XORed in. K1 makes a change of how seeds are given out a change of the major version. While the version is 0.x, CONTRIBUTING.md lets a minor version break compatibility, so 0.7.0 carries it, with a line under "Changed". The existing expected values that change go in their own commit with `Approved-by`. They are counted when the fix is made; not measured yet.

## 2. #214: `solve ... before` makes sets, solved together (K7)

**The standard.** 18.5.9 says three things about ordering:
- The variables of one list are not ordered among themselves.
- A variable that is not ordered at all is solved with the last set.
- A partially ordered variable is solved with the latest set that still meets every ordering.

**kirimasim now.** It chooses each variable that comes first in some pair alone, in topological order. So `solve a, b before c` orders `a` against `b`. And `v` in `x → v → z` is chosen in a step of its own, not with `y`.

**Proposal.** The variables of a group are placed in levels:
- A variable that must come before no other one is on the last level.
- Any other variable is on the level just before the earliest level of the variables it must come before.

The variables on one level are chosen together. Within the bound, each tuple of their values that some legal combination left has is equally likely, apart from those variables' own `dist` items. Then the next level is chosen among the combinations with the values chosen so far. Beyond the bound, the levels are taken in order, and the variables within a level in declaration order.

A single chain (`a` before `b` before `c`) gives the levels it gives now, and draws the same numbers.

**Addendum, 2026-12-15.** The levels alone leave the third case of #214 approximate: its orderings join `x`, `y`, `z`, `v` and `w` into one group of 33 random bits, past the bound, where the descent chooses `y` before `v`. So the groups are joined by constraint items only. A `solve ... before` pair between two groups changes no value (18.5.9). Within a group, a pair counts with the pairs it implies through other groups, so an ordering through a variable of another group still orders. Then `y` and `v` are a group of 16 bits, chosen together exactly. This amends K7's grouping too. It was approved under the maintainer's standing approval of the recommended options, and is recorded in the specification with `Approved-by`.

## 3. #215: the exact choice by the narrowed ranges, not the declared bits (K7)

**The standard.** 18.5.9 asks for a uniform distribution over the legal combinations.

**kirimasim now.** The choice is exact when a group has at most 16 random bits. Beyond that, the descent of K7 is an approximation, and K7 says so. `rand int len` with `len` in 0 to 9 is 33 bits with `mode`, so it takes the approximation. `mode == 1` then comes in half the calls, not 2 in 7.

**Options.**
- **(a) Recommended.** Beyond 16 bits, the solver first narrows each variable of the group to the least and greatest values that some legal combination has. This takes a binary search, one solver check per bit. After the least value, one check asks whether the range would pass the bound. When the product of the narrowed ranges is at most 2^16, the exact choice runs over those ranges, as within the bound now. Otherwise the descent runs as now.
  - The extra cost is at most about the width plus 17 checks per variable, up to the first wide one. The descent already takes about the width in checks per variable.
  - The cost is measured on the UVM examples (spi_avip and the others of W5) before the fix is pushed.
- **(b)** Enumerate the legal combinations with the solver, blocking each one found, up to a cap. This is exact for few combinations whatever their spread, but it pays the whole cap on every call that has more. That cost falls on the many calls of wide, loosely constrained fields.
- **(c)** Keep K7 as it is, and move #215 to an `enhancement` issue outside G12, as #239 was.

**Measurement, 2026-12-15.** spi_avip, the one W5 workload with a manifest (`bench/uvm/spi_avip.json`), was timed with `tools/uvm_workload_timing.py`: 5 runs of each of its 13 conditions (parse, lower, save, and its five tests from source and from saved SIR), the build without the change (A) against the build with it (B), in one series. The medians add up to 6.039 s for A and 6.048 s for B, a ratio of 1.002. No condition differs by more than 0.7%, and every test prints the same output on both builds. That is within the 5% of question 3, so (a) is adopted. Whether these calls reach the narrowed exact choice was not counted: the statistics have no counter for it.

## 4. #216: a `dist` range's weight belongs to the range as a whole (K7)

**The standard.** 18.5.3 (2023) says what a range's weight is:
- `:=` on a range gives the range the weight times its full size, counting values that other constraints remove.
- `:/` gives the range the stated weight.

In both cases the weight belongs to the range as a whole. So with `x > 101`, `[100:102] := 1` and `103 := 1` give 102 and 103 in the ratio 3:1.

**kirimasim now.** The exact choice gives each value its share: `:=` the weight itself, `:/` the weight over the range's size. A range that loses values therefore loses weight.

**Proposal.** In the exact choice, a value's weight from a range is the range's weight over the number of its values that some legal combination has. Weights still add over the items that hold the value. The descent beyond the bound already chooses a range by its whole weight among the ranges with a completable value, so it stays.

## 5. Questions

1. #210: every initialization RNG starts from `--seed`, in 0.7.0 as a change under "Changed". **Recommended: yes.**
2. #214: the levels of section 2. **Recommended: yes.**
3. #215: (a), (b) or (c). **Recommended: (a)**, adopted only if the measurement on the W5 examples shows no more than 5% more time in total. Otherwise (c).
4. #216: the weights of section 4. **Recommended: yes.**

## 6. Tests

- #210: a matrix over modules, interfaces, programs and packages; peers and nesting; procedures, static initializers and objects; and `--seed`.
- #214: comma lists, partial orders, chains and unordered variables, checked against the distributions the levels give, with binomial bounds as RANDOMIZE_SPEC's tests use.
- #215: wide variables with narrow legal ranges, signed and unsigned, with `dist` and `solve ... before`, against the uniform distribution.
- #216: `:=` and `:/` ranges with values removed by other constraints, with overlapping items and with zero weights.

Each fix comes with its mutants.
