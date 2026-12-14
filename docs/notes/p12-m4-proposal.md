# P12 M4: expression coverage — proposal

[日本語](p12-m4-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-14. Base `84430350`. Status: **approved on 2026-12-14**, with the recommended answer to each question. This is item A4 of the [handoff of 2026-12-14](claude-code-handoff-2026-12-14.md). It covers milestone M4 of the [P12 plan](p12-code-coverage-plan.md), whose approval item 7 asks for a separate proposal on the expression rule. This note leaves `docs/spec/`, the code and the tests unchanged. The wording proposed below goes into `docs/spec/` with the specification commit of M4, before its code. M5 has not started.

**What ran.** The survey used three tools:

- kirimasim 0.6.1, built at the base with the release preset. `--version` reports commit `84430350b381` and AppleClang 21.0.0. The SHA-256 of the binary begins `4250eb92`.
- slang 12.2.0+1340a98f4, the pinned commit, for the syntax trees.
- Python scripts in a scratch directory. They are not committed. Their method is described here.

The host was an Apple M5 Max with macOS 27.2. Other work held its load between 6 and 9, so **no timing was taken**. Every number below is a count, or comes from a measurement already recorded.

## Summary

- **Rule.** The recommendation is the logical operators only: `!`, `&&`, `||`, `->` and `<->`.
  - Points come from every expression evaluated at run time that has two or more terms.
  - At each evaluation, each term gets exactly one of six arms: `true` or `false` when its value decided the result, `true-masked` or `false-masked` when it was known but did not decide, `unknown`, or `skipped` when short-circuit evaluation did not examine it.
  - The rule is not MC/DC, and the file does not claim MC/DC.
- **File.** The new kind is `expression`. It uses `code-3` when selected. Files without it keep `code-1` and `code-2` byte for byte.
  - Ibex gains 425 measured rows and CVA6 6,168. At M2 they had 3,916 and 24,463 rows.
- **Cost.**
  - Ibex evaluates multi-term expressions 1.2% as often as it records line and branch hits.
  - CVA6 evaluates them 19.9% as often, 63% of them in continuous assignments.
  - The time was not measured. The measurement plan follows the M2 protocol.
- **K1 and K4.**
  - K1 is not answered at the base: no source table is in the file. It should get its own proposal, because it touches every kind and the functional rows.
  - This proposal states K4 for expressions.
- **P10 M2b.** P5.5 delivered M2b before M2a. Its text is stale and should record that.

## 1. The rule: what the standard fixes and the choices

### What IEEE 1800-2023 says

The following are paraphrases of the clauses named. Nothing here quotes the standard.

- **Clause 40 (code coverage control and API).** 40.2.1 names four kinds of coverage that the API supports at least: statement, toggle, FSM, and assertion coverage. It lets a tool add more kinds. 40.2.2 defines only those four. The constants of 40.3.1 and the VPI properties of 40.5.1 have no expression kind and no branch kind.
  - So the standard leaves the expression rule to kirimasim, and no rule here contradicts clause 40.
  - This settles the P12 plan's "not confirmed" item on the clause number and what the clause fixes.
  - 40.4 recognizes FSMs through comments in the source. That bears on M5, because P12 decision 10 reads no pragmas.
- **11.3.5.** `&&`, `||`, `->` and `?:` evaluate short-circuit. The side effects of an operand that is not evaluated do not happen. A tool may leave out other evaluations only when the result is as if it had followed the rules.
- **11.4.7.**
  - The logical operators give 1, 0 or x. `!` of an ambiguous value gives x.
  - `a -> b` means `!a || b`. `a <-> b` means `(a -> b) && (b -> a)`, but each operand is evaluated exactly once.
  - The first operand is always evaluated. For `&&` and `->`, a false first operand means the second is not evaluated. For `||`, a true first operand means the same.
- **11.6.1, Table 11-21.** The operands of `&&`, `||`, `->` and `<->` are self-determined, and the result is one bit.
- **11.4.11.** A `?:` whose condition is ambiguous evaluates both arms and combines them.
- **12.4 and 12.7.1.** An `if` condition or loop condition that is 0, x or z is false.
- **11.4.8.** The bitwise operators work bit by bit. The standard gives them neither a truth value nor short-circuit evaluation.
- **12.4.2 and 12.5.3.** These are the extra checks of `unique`, `unique0` and `priority`.

kirimasim's [VALUE_SEMANTICS](../spec/VALUE_SEMANTICS.md) 3.5 already decides the truth of a wide or unknown operand. A 1 in any bit makes it true, all zeros make it false, and otherwise it is unknown. If the left side is unknown, the right side is evaluated.

### The choices

| Question | Options | Recommended |
| --- | --- | --- |
| Operators | **A**: `!`, `&&`, `\|\|`, `->`, `<->`. **B**: A plus the one-bit bitwise `&`, `\|`, `^`, `~^`, `~` | A |
| What a point is | Each term of an expression of two or more terms. A term is a largest operand that is not an operator of the rule. The expressions are either (a) every expression evaluated at run time or (b) conditions only | (a); see question 2 |
| What is counted | **R1**: the values of each term (true, false, unknown, skipped). **R2**: how often each term decided the result (the plan's starting point). **R3**: rows of the short-circuit truth table for each expression. **MC/DC pairs** | R2 together with R1: six disjoint arms per term |
| A term that short-circuit evaluation did not examine | Its own arm, or treated as false, or not counted | Its own arm `skipped`, decided by the language rule |
| x, z and wide operands | Truth by 3.5 with an `unknown` arm, or points for each bit | Truth by 3.5; `unknown` arm only for a term of a four-state type |
| When to count | At each evaluation, or by sampling at the end of the time slot | Each evaluation, as line and branch do |

**Grounds.**

1. **Operators.**
   - The standard defines truth and short-circuit evaluation only for the logical operators (11.4.7 against 11.4.8). Under rule A, "decided the result" and "skipped" have the standard's meaning.
   - Rule B would also need a truth rule for the bitwise operators, and those would never skip.
   - Rule B has five times as many expressions and seven times as many rows in CVA6 (section 2).
2. **R2 together with R1.**
   - The plan's row asks for "the times the term decided the result" (R2).
   - kirimasim-unr's U4b asks to tell apart a term that short-circuit evaluation did not examine from one that was evaluated and found false.
   - Six disjoint arms give both. The sum of `true` and `true-masked` is how often the term was true, so R1 follows by addition.
   - In every evaluation each term adds to exactly one arm. All terms of an expression therefore have the same total, which is a check that can be tested.
3. **Why not R3 or MC/DC pairs.**
   - R3 grows with the shape of the expression. CVA6's largest expression, of 14 terms, needs 150 short-circuit rows against 16,384 for the full truth table.
   - MC/DC pairs relate two evaluations. They are not counts that add, so they cannot be merged by adding, and the plan's merge rule is to add counts.
   - A reader can still ask for both decided arms of a term to be nonzero. For a term that occurs once, under `!`, `&&`, `||` and `->` only, this is argued to match "masking MC/DC" for that term. That form is named in the FAA report DOT/FAA/AR-01/18 (Chilenski, 2001). The match is **not confirmed** against the report's own definition, and the simulator does not use the name.
4. **Each evaluation.**
   - Line and branch already count actual visits for a given schedule (P12 decision 7).
   - Sampling at the end of the time slot would need the expression evaluated again, and a probe never evaluates anything (SIR_SPEC, `code.hit`).
   - Island members keep the VM's evaluation counts (CODEGEN_SPEC, island execution), so continuous assignments stay the same on every tier within one schedule.

## 2. Survey: the expressions in Ibex and CVA6

**Inputs.**

- The views are those of the [M2 measurements](../measurements/2026-12-13/p12-m2/summary.md): 37 Ibex files with the Ibex adapter, and the 165-file synthesis view of CVA6 with its adapter.
- Each file's SHA-256 matches the [input inventory](../measurements/2026-11-27/p4-coremark-profile.json).
- SIR saved at the base, with and without `--code-coverage=line,branch`, gives the same normalized hashes as M2: Ibex `329a15f9` and `6dba920d`, CVA6 `60e6dace` and `26666e08`. The source names are replaced by ordinals.
- Native runs over 8,192 cycles gave coverage files byte-identical to M2's. So did full CoreMark runs, Ibex `8825f9d2` and CVA6 `51d962c5`.

**Method.**

- slang (pinned) wrote the elaborated syntax tree as JSON with source positions and detailed types, from the same files and arguments.
- A script walked the instance tree and resolved the shared instance bodies. It visited:
  - procedural blocks, subroutines, continuous assignments, net declarations, variable initializers and port connections;
  - assertions, apart from the rest.
- For each expression whose root is an operator of the rule, it recorded:
  - the terms;
  - each term's width, whether it is four-state, whether it is constant after elaboration, and whether a short-circuit operator can skip it;
  - the mixing of operators and repeated operands.
- **Why the count is faithful.** The `if` and procedural `?:` decisions the script finds, adapters included, equal the decisions behind kirimasim's branch rows:
  - Ibex: 468, which is 403 measured plus 65 `constant-folded`, two rows each.
  - CVA6: 2,142 with an instance, which is 2,136 measured plus 6 folded.
  - CVA6 also has 65 decisions without an instance, which give 130 `true` and `false` rows.

**Rule A, per instance, design without its adapter.** "Multi-term" means two or more terms.

| Place | Ibex: sites / multi-term / terms | CVA6: sites / multi-term / terms |
| --- | --- | --- |
| Conditions of `if` and procedural `?:` | 456 / 29 / 71 | 2,180 / 514 / 1,344 |
| Conditions of `?:` in continuous assignments | 87 / 3 / 7 | 1,927 / 40 / 83 |
| Other logical expressions in continuous assignments and net declarations | 2 / 2 / 6 | 201 / 197 / 414 |
| Other logical expressions in procedural code | 0 | 57 / 53 / 138 |
| Port connections | 0 | 1 / 1 / 2 |
| Loop conditions | 5 / 0 / 0 | 166 / 0 / 0 |
| **All multi-term expressions** | **34 with 84 terms** | **805 with 1,981 terms** |

| Shape of the multi-term expressions | Ibex | CVA6 |
| --- | ---: | ---: |
| Most terms in one expression | 5 | 14 |
| Terms that a short-circuit operator can skip | 50 | 1,176 |
| Terms of a four-state / two-state type | 84 / 0 | 1,383 / 598 |
| Terms wider than one bit | 0 | 0 |
| Terms constant after elaboration | 4 | 499 |
| Expressions constant at the root | 3 | 225 |
| Expressions without an instance (package code) | 0 | 16 |
| Expressions mixing `&&` and `\|\|` | 6 | 105 |
| Expressions with an operand written twice | 0 | 27 |
| Operators `&&` / `\|\|` / `!` | 27 / 23 / 14 | 970 / 206 / 206 |
| Uses of `->` and `<->` | 0 | 0 |

**Other observations.**

- Conditions of a single term under `!` get no expression rows, since the branch rows already count them. There are 81 in Ibex and 162 in CVA6.
- No multi-term expression has a term wider than one bit. Five single-term CVA6 conditions are 32-bit.
- Of the measured expressions, 2 in Ibex and 11 in CVA6 are nested where they can be skipped: inside a term that a short-circuit operator can skip, or inside a `?:` arm.
- Expressions in event controls, `wait`, `&&&`, assertions, covergroups and constraints were **not counted**.

**Rule B.** Ibex has 178 multi-term expressions with 473 terms, and CVA6 4,033 with 10,074. Of these, continuous right-hand sides account for 124 expressions with 338 terms in Ibex, and 3,289 with 8,142 in CVA6.

**Rows in the file, per instance (design).** Under the recommended arms, a term that is not constant has four arms. It has one more when its type is four-state, and one more when it can be skipped.

| | Ibex | CVA6 |
| --- | ---: | ---: |
| Measured expressions / measured rows | 31 / 425 | 564 / 6,168 |
| Unmeasured: `constant-folded` expressions / `no-instance` expressions / `constant` terms | 3 / 0 / 1 | 225 / 16 / 237 |
| R1 with only `true` and `false` per term, for comparison | 152 | 2,194 |
| Rule B with the recommended arms, for comparison | 2,370 | 44,416 |
| Rows at M2 (line and branch, measured + unmeasured) | 3,169 + 747 | 14,232 + 10,231 |

slang finds 152 Ibex decision conditions constant, but the branch kind folds only 65 of them. **Not confirmed** why. The expression rule below defines "constant" by the language, so that it does not depend on what lowering folds.

**The fixed 25** ([kirimasim-tests `befffe90`](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json); sources checked against their hashes):

- Under rule A, only two designs have multi-term expressions:
  - `bus_fabric`: 8 expressions with 16 terms, 4 continuous and 4 `if`;
  - `fifo_stream`: 3 expressions with 6 terms.
- Rule B adds one expression each to `casez_struct`, `mem_rw` and `nba_shift`.
- `comb_chain` is the only daily design that fuses, and it has none.

## 3. The same counts on every tier

**How.** The M2 mechanism carries over unchanged:

- one probe per evaluation, at the original position, never evaluated again;
- probes kept as observable effects through lowering, generation and fusion;
- fallback before any effect;
- `--tier-check` compares the ordered probes;
- P7 parallel execution charges coverage once, for committed execution.

Expressions add one rule. The state of each term comes from the values by the language rule, never from what a tier happened to compute:

- 11.3.5 lets a tier evaluate a side-effect-free right operand. kirimasim already lowers such trees to `land` and `lor` without branches, and the generator may turn them into bitwise operations.
- A term is `skipped` exactly when the left operand decided by 3.5: false for `&&` and `->`, true for `||`.
- The kernel derives this from the values of the terms to the left. The probe needs only the truth value of each evaluated term.

**Can the 98 conditions of M2 check it?** Partly.

- The method, byte-identical files at each island setting plus the comparison of schedules, applies unchanged.
- Only 12 of the 98 conditions would have expression rows under rule A:
  - Ibex and CVA6 in both state modes;
  - `bus_fabric` and `fifo_stream` in both state modes at both stimulus sizes.
- All 12 ran generated code. At the manifest size in two-state mode, M2 recorded 8,418,446 and 2,159,643 generated calls for these two daily designs.
- **None of the 98 has an expression in a fused region, and none drives x or z into a term on purpose.** So the 98 conditions remain the regression check. Correctness and fused regions need the generated matrix (section "Tests").

**A difference from M2 at the base.**

- In the full CVA6 run in two-state mode, the base recorded 753,172,677 generated calls and 84,423,475 VM entries.
- At `7576f3bf`, M2 recorded 36,251,061 and 801,345,091.
- The totals are equal (837,596,152), and the coverage file is byte-identical.
- So most CVA6 processes now run as generated code. P15 work since M2 probably caused this; **not confirmed**.
- Ibex is unchanged, with 156,024,923 generated calls.
- M2's CVA6 timings therefore no longer describe the base, and the M4 measurement must time its own baseline.

## 4. Cost before the kind is promised

The proxy uses counts from runs at the base, in two-state mode, native, from saved SIR with `line,branch`.

- **E** joins each multi-term expression to the rows or processes that give its evaluations:
  - an `if` gives the sum of its two branch rows;
  - a procedural `?:` gives the branch rows at its `?`;
  - another procedural expression gives the line row of its statement;
  - a continuous expression gives the entries, VM plus generated, of the continuous-assignment processes at its position, from `--report-tier`.
- **T = E × terms** bounds the term states that the kernel would classify.
- Unmatched sites:
  - CVA6: 24 procedural sites (16 package functions without an instance, and 8 `?:` spread over several lines), whose evaluations are missing;
  - Ibex: none.

| Rule A | Ibex 8,192 cycles | Ibex CoreMark (433,198 cycles) | CVA6 8,192 cycles | CVA6 CoreMark (1,051,805 cycles) |
| --- | ---: | ---: | ---: | ---: |
| Line and branch hits | 10,352,627 | 555,892,751 | 20,526,394 | 2,757,534,427 |
| E, procedural | 114,695 | 5,912,385 | 1,526,007 | 207,116,764 |
| E, continuous | 11,669 | 646,273 | 2,556,403 | 333,702,101 |
| E (share of hits) | 126,364 (1.22%) | 6,558,658 (1.18%) | 4,082,410 (19.9%) | 540,818,865 (19.6%) |
| T at most (share of hits) | 310,447 (3.0%) | 16,125,248 (2.9%) | 9,139,593 (44.5%) | 1,213,498,829 (44.0%) |
| E under rule B (share of hits) | 657,124 (6.35%) | 35,568,234 (6.40%) | 6,096,422 (29.7%) | 811,622,957 (29.4%) |

The full runs printed the CoreMark CRCs `e9f5 e714 1fd7 8e3a e714` and firmware exit 0.

**Converted to time (an assumption, not a measurement).**

- In M2, line and branch added about 4.0 ns per hit on Ibex and 21.7 ns on CVA6. That is the difference of medians divided by hits, in two-state mode.
- If one expression probe cost as much as one hit, rule A would add about 0.2% on Ibex and 3% on CVA6.
- Two things make this weak:
  - the CVA6 figure predates the shift to generated code described in section 3;
  - a probe with several operands may keep generation or fusion from doing what they do now, and counts cannot show that.
- So the kind is promised only after the measurement in "Measurement", below.

**Bytes.** At the mean row size of the M2 files, about 116 bytes for Ibex and 148 for CVA6, the new rows would add roughly 50 KB and 1.0 MB. These are estimates.

## 5. K1 and K4 of kirimasim-unr

Read at kirimasim-unr `749e2ab`, its handoff note at `b9e2bd5`.

- **K1 (a source table, or a stated rule for file numbers): not answered at the base.**
  - Code rows, functional bin rows and directive rows all give `source` as an index into the design's source-name table.
  - Neither the coverage file nor the result file holds that table. A probe file confirmed this, and joining in this survey needed the SIR dump.
  - The design digest replaces the names by ordinals, so the names are deliberately out of the identity.
  - kirimasim-unr matches by kind, hierarchical name, line and column, and treats the number as opaque (its IN-04).
  - **Recommendation: a separate small proposal.** K1 concerns every kind and the functional rows, not only expressions. It also needs rules this proposal should not decide:
    - names as given on the command line (they can be absolute host paths);
    - names that differ between two machines when files are merged;
    - names that stay out of the digest.
- **K4 (point names, definition version, counting rule, unmeasured reasons).** kirimasim-unr checked it as sufficient for M1–M3 on 2026-12-14. For expressions this proposal states all four:
  - the names `<outcome>@<term>`;
  - the version `code-3`;
  - the counting rule (VALUE_SEMANTICS text below);
  - the reasons `constant`, `constant-folded`, `no-instance` and `timing-control`.
- **Readers in the series.**
  - kirimasim-unr accepts only `code-1` and `code-2`, and requires `code-2` exactly when `toggle` is selected (`coverage.py`, `targets.py`). Its reader also rejects fields it does not know in the coverage file and in code rows. The P10 plan says instead that readers ignore unknown fields.
  - So kirimasim-unr must add `code-3` and `expression` before it reads an M4 file. A K1 field would also break it until it updates.
  - kirimasim-regress has no reader of `kirimasim.coverage/1` yet. Its note of 2026-12-14, at `1ecc11f`, asks for an adapter that lists expressions and FSMs as not measured until kirimasim writes them.

## 6. P10 M2b at the base

The [P10 plan](p10-regression-outputs-plan.md) still lists M2b as a proposal. It describes M2b as the functional kinds in the same file without raising the schema number, with an exit check that merging two runs equals one run that covers both. Its text, and the README, describe an order that did not happen.

- P5.5 shipped in 0.5.0, before M2a. It already writes `kirimasim.coverage/1` with `definitions` `functional-1`: bins, unmeasured items, instances and the rows of concurrent cover statements. It merges them with `tools/merge_coverage.py` (ASSERTION_COVERAGE_SPEC, "The JSON format of coverage", "Merging functional coverage", "Cover statements in the file").
- `tests/cli/run_coverage_file_tests.py` checks that merging two runs gives the file of one run that covers both, for covergroups. `tests/cli/run_coverage_results_tests.py` checks that directive rows add. The [P5 exit record](p5-exit.md) names the first.
- M2a then added the `code` section to that file without raising the number, the reverse of the plan's order.
- **What differs.**
  - Immediate `cover` statements have no rows, a P5.5 decision. M2b's "the `cover` statements of assertions" did not say which.
  - The plans still describe the old order: P10 plan lines 5, 21 and 29; P12 plan lines 17, 42, 106, 113 and 118; README's P10 row.
- The corrected M2b is in "Corrected P10 M2b". It is documentation only.

## 7. The handoff note at the base

There are four commits since `5ddda733`: the handoff and the tooling for rerunning tests. The A4 state holds except for these points:

- **The note says M3 measured the toggle cost.** No record of that is in `docs/measurements`, BENCHMARKS or the history at the base. PERFORMANCE, "P12 M3 toggle cost", asks for it before M3 is declared complete, yet the README says M1–M3 are implemented. **Not confirmed** whether it was done elsewhere.
- **M2's CVA6 generated-call figures no longer describe the base** (section 3).
- The README and the P10 plan still call M2b a proposal (section 6).

## The rule proposed

1. **Expressions.** An expression of the rule is a tree:
   - Its inner nodes are `!`, `&&`, `||`, `->` and `<->`.
   - Its leaves, the **terms**, are the largest operands that are not such operators. They are numbered from zero, left to right.
   - A parenthesized subexpression of the rule is part of the tree.
   - A term may contain other expressions of the rule, which are points of their own.
   - Only trees of two or more terms are points.
2. **Where.** In every expression evaluated at run time, in every container: processes, subroutines, fork branches, interfaces, active generate blocks, continuous assignments, net declaration assignments, port connections, variable initializers, conditions of `if`, `?:`, loops and `case` items, and immediate assertions.
   - Expressions evaluated only at elaboration have no rows. These are parameters, generate conditions and ranges.
   - Expressions of concurrent assertions, sequences, properties, covergroups and constraints have no rows. They belong to the assertion and functional results.
   - Expressions of event controls and `wait` conditions are listed unmeasured with `timing-control`.
   - Package and class code gets `no-instance`, as in M1.
3. **Counting.** At each evaluation of the root, each term that is not constant adds to exactly one of these arms:

   | Arm | When |
   | --- | --- |
   | `true` / `false` | The term is true / false, and its value decided the result |
   | `true-masked` / `false-masked` | The term is true / false, and its value did not decide the result |
   | `unknown` | The term is unknown by 3.5 (x or z) |
   | `skipped` | The language did not evaluate the term (11.4.7) |

   "Decided" means two things:
   - The result is known.
   - At every operator on the path from the term to the root, changing the truth of the operand on that path changes the operator's three-valued result. The other operand keeps its observed state, and a skipped operand counts as unknown.

   An evaluation made only for the check of `unique`, `unique0` or `priority` does not count, as for branch.
4. **Arms present.** Every term that is not constant has the four known arms. `unknown` is present when the term's type is four-state. `skipped` is present when the term lies in the right operand of `&&`, `||` or `->`.
5. **Constants.** Constancy follows the language: a constant expression after elaboration (11.2.1).
   - A constant term takes part in the decision with its value. It has one unmeasured row, reason `constant`.
   - An expression constant at its root has one unmeasured row, reason `constant-folded`.
6. **Names.**
   - `source` is the start of the root expression. With macros and included text, the M1 rule applies.
   - Each arm is `<outcome>@<term>`, for example `true@0`, `skipped@2`.
   - Rows go by term, then in the arm order of the table. An unmeasured constant term has the arm `<term>`. A whole-expression row has the empty arm.
   - Ordinals follow M1: from zero per kind, instance and position.
7. **Wide and real terms.**
   - A term's truth is that of 3.5, so a wide term reduces to one truth value and gets no rows per bit.
   - A term of a type without unknown values has no `unknown` arm. Such types are two-state integral, real, `chandle` and class handles.
8. **Not MC/DC.** The file and the specification never call the count MC/DC. Goals, such as both decided arms of a term being nonzero, stay with the readers (P12 decision 10).

## What the coverage file gains

- `code.kinds` may contain `expression`. It comes after `line`, `branch` and `toggle`.
- **`code.definitions`:**

  | Selection | Version |
  | --- | --- |
  | `expression` selected | `code-3` |
  | `toggle` without `expression` | `code-2` |
  | otherwise | `code-1` |

  `code-3` defines all four kinds.
- A file without `expression` stays byte-identical to the base, and the merge rule (identical versions and point metadata) applies unchanged.
- The rows keep the existing form `kind`, `instance`, `source`, `ordinal`, `arm` and `count` or `reason`, so no field is added.
- **For the readers.**
  - The schema number `kirimasim.coverage/1` and the functional section do not change.
  - A reader that knows `code-1` and `code-2` meets an unknown version only when `expression` is selected.
  - kirimasim-unr needs `code-3` and the arm pattern before it reads such a file. That is its own work, which this proposal only reports.
  - If the next release carries lines, branches and toggles before M4 (handoff question 2), the readers already written keep working, because `code-1` and `code-2` are unchanged.

## Implementation outline

This is for the size of the work. The specification text follows.

- **`front`** makes the expression table and one probe per evaluation:
  - **The table** is a SIR list `codeExpressions` after `codeToggles`. It holds each expression's shape in postfix over its terms, its term flags (constant, four-state, can be skipped) and the index of its first row in `codePoints`.
  - **The probe** is a `code.expr` instruction at the original evaluation point. Its operands are the expression's index and the truth values of its terms.
  - Terms that a branch skipped arrive as a constant through the block parameters of the join. The kernel ignores them.
- **`valsem`** holds the reference classification. **`kernel`** applies the same rule in a fast form, and tests cross-check the two. **`vm`** and **`codegen`** only pass values.
- **The runtime service.** Generated code uses service 23 version 2. It appends `expr` to the version 1 prefix, as service 10 did. The term values are packed two bits each.
- **`--tier-check`** compares the ordered expression indices and term states.
- **With expressions off,** nothing is emitted, and the canonical SIR bytes and PerfCount stay unchanged.

## Tests

A generator, `tools/gen_expression_coverage_matrix.py`, makes the matrix. Its expected counts come from a small model of the rule in the generator. That model is independent of `valsem`, and a unit test cross-checks the two. The matrix covers:

- **Operators and shapes:**
  - every tree of two and three terms over `&&`, `||`, `->` and `<->`, with and without `!` on each node and term;
  - chains of 4 and 14 terms;
  - mixed `&&` and `||`;
  - an operand written twice;
  - nested expressions inside terms and inside `?:` arms.
- **Term values:** every combination of 0, 1, x and z for two and three terms, so that x and z reach both sides of each operator.
- **Widths and types:**
  - 1, 2, 63, 64, 65 and 129 bits, including a wide term whose bits mix 1 and x;
  - `bit` and `logic`, signed and unsigned, a packed structure, `real`, and a class handle.
- **Short-circuit evaluation:**
  - a right term with a side effect (a function that counts its calls), showing it does not run and counts `skipped`;
  - the same tree with side-effect-free terms, which lowering computes, showing the same counts;
  - an unknown left operand, which evaluates the right.
- **Containers:**
  - `always_comb`, `always_ff`, `initial`, function, task, fork branch, interface, active and inactive generate;
  - two instances with different parameters, and a package function and a class method (`no-instance`);
  - continuous assignment, net declaration assignment, port connection and variable initializer;
  - loop condition, `case` item, `?:` condition, immediate and deferred assertions, `unique if`;
  - event control and `wait` (`timing-control`), and concurrent assertions, covergroups and constraints (no rows).
- **Constants:** a parameter term (`constant`) and a constant root (`constant-folded`).
- **Tiers:**
  - VM, `--tier=native` and `--tier-check`, with islands on and off;
  - a fused region of continuous assignments with logical operators;
  - from source and from saved SIR;
  - `--sim-threads=2`;
  - both state modes.
  - Files are byte-identical within each schedule. Differences between schedules are explained as TEST_SUITE "P12 M2 tier comparisons" requires.
- **Merging:** two runs merged equal one run that covers both, and saturation holds.
- **Mutants:** exchange decided and masked arms, report a skipped term as false, run a skipped side effect, renumber the terms, count tier checking twice, and drop the probe from a fused member.

The M2 comparison is rerun with `line,branch,expression` on the 98 conditions, Ibex and the CVA6 synthesis view included.

## Proposed specification text

### ASSERTION_COVERAGE_SPEC: new section after "Toggle points (P12 M3)"

> ### Expression points (P12 M4)
>
> Use `code-3` for `definitions` when `expression` is selected; otherwise keep `code-2` or `code-1` as above. Keep the envelope, identity, ordering, merge and saturation rules of "Code points in the coverage file".
>
> An expression of this kind is a tree of the operators `!`, `&&`, `||`, `->` and `<->` with at least two terms. A term is a largest operand that is not one of these operators, numbered from zero left to right. A term may contain further expressions, which are points of their own. Make points for every expression evaluated at run time in the containers of "Code points in the coverage file" and in continuous assignments, net declaration assignments, port connections, variable initializers, loop conditions and `case` items. Elaboration-time expressions, concurrent assertions, sequences, properties, covergroups and constraints have no rows. List expressions of event controls and `wait` with reason `timing-control`.
>
> Use the start of the root expression as `source`. For each term that is not constant emit, in this order, `true@<i>`, `false@<i>`, `true-masked@<i>`, `false-masked@<i>`, then `unknown@<i>` for a four-state term and `skipped@<i>` for a term in the right operand of `&&`, `||` or `->`. At each evaluation add one to exactly one arm of each such term, by the rule of VALUE_SEMANTICS "Expression coverage". An evaluation made only to check `unique`, `unique0` or `priority` does not count. A term that is a constant expression after elaboration has one unmeasured row with arm `<i>` and reason `constant`. An expression that is constant at the root has one unmeasured row with an empty arm and reason `constant-folded`. A non-instance body uses `no-instance` once per expression. These counts are not MC/DC.

### VALUE_SEMANTICS: new section after "Toggle coverage (P12 M3)"

> ## Expression coverage (P12 M4)
>
> Give each term of an evaluated expression one state: true, false or unknown by 3.5 when the language evaluated it, or skipped when the short-circuit rule of 3.5 left it unevaluated. Derive skipped from the values of the terms to its left, never from what a tier computed. A term with a known state decides the evaluation when the result is known and, at every operator on the path from the term to the root, changing the truth of the operand on that path, with the other operand in its observed state and a skipped operand taken as unknown, changes that operator's three-valued result. A known term that decides counts `true` or `false`; one that does not counts `true-masked` or `false-masked`; otherwise it counts `unknown` or `skipped`. For `a && b`: a false `a` decides and `b` is skipped; a true `a` decides only with a true `b`; an unknown `a` with a false `b` leaves `b` deciding. The reference operation belongs to `valsem`.

### SIR_SPEC: new section after "Toggle bindings in format 1 (P12 M3)"

> ### Expression instrumentation in format 1 (P12 M4)
>
> When `expression` is selected, append it last in `codeKinds`. Append the optional Design list `codeExpressions` after `codeToggles`; omit it when empty. Each record gives the expression's shape in postfix over its terms, one flag set per term (constant, four-state, may be skipped) and `first`, the index of its first row in `codePoints`. Append `CodeExpr` (`code.expr`): its first operand is a known unsigned two-state 32-bit constant indexing `codeExpressions`, followed by one one-bit integral truth value per term. A term that the program did not evaluate receives any constant. The instruction counts at the original evaluation point, has no result, consumes no time and yields no event. Verify shapes, flags, row ranges, arm texts, operand count and types. Keep probes as observable effects. Preserve all prior canonical bytes without expressions.

### RUNTIME_ABI: after service 23 version 1

> #### Expression coverage (P12 M4, service 23, version 2)
>
> Version 2 appends `kirima_status (*expr)(kirima_context*, uint32_t expression, const uint64_t* states)` to the version 1 prefix. `states` packs two bits per term from the least significant end: 0 false, 1 true, 2 unknown; the value for a term that was not evaluated is ignored. The kernel classifies and increments with saturation, and returns `KIRIMA_DONE`, or `KIRIMA_ERROR` without a count for an invalid index. Require version 2 only in modules emitting `code.expr`. A check replay adds only to its isolated record.

### CODEGEN_SPEC: new section after "Toggle observation (P12 M3)"

> ## Expression coverage (P12 M4)
>
> Execute each `code.expr` once at its original position in the VM, islands, generated bodies and fused regions, with the term values the program computed. A probe alone does not exclude a body from generation or fusion. Turning a logical operation into a bitwise one stays allowed; the kernel derives skipped terms by the language rule. Fall back before any effect; never replay a prefix. With `--tier-check` compare the ordered expression indices and term states. When disabled, emit nothing.

### CLI 2.10

> Retitle to "Code coverage (P12 M1–M4, P10 M2a)". The kinds are `line`, `branch`, `toggle` and `expression`. With `--tier-check` also compare expression probes in order, number and term states.

### TEST_SUITE: new section after "P12 M3 toggle matrix"

> ### P12 M4 expression matrix
>
> Generate the matrix of operators and shapes, term values 0, 1, x and z, widths 1, 2, 63, 64, 65 and 129, two-state, real and handle terms, short-circuit evaluation with and without side effects, the containers and exclusions of ASSERTION_COVERAGE_SPEC "Expression points", constants and instances. Derive expected counts from a model in the generator and cross-check the model with `valsem`. Compare source and saved SIR, every tier of "P12 M2 tier comparisons" under each fixed schedule, a fused region and `--sim-threads=2`, in both state modes. Include merging, saturation and mutants that exchange decided and masked arms, report skipped as false, run a skipped side effect or count tier checking twice.

### PERFORMANCE: new section after "P12 M3 toggle cost"

> ### P12 M4 expression cost
>
> Before the kind is declared complete, use the P12 measurements with `line,branch` against `line,branch,expression`, and with `expression` alone against off, for Ibex/CoreMark and the CVA6 synthesis view in both state modes. Measure a fresh baseline at the same revision. Record points and unmeasured rows by reason, output bytes, expression evaluations, generated calls, VM entries, fused members and fallbacks. Track the ratio of medians with and without expressions for each CPU and state mode, together with the generated calls with and without. No new performance gate is set; a human decides any budget.

### Notes on approval

- Update the P12 plan:
  - the M4 row;
  - "Not confirmed" on clause 40 (answered in section 1);
  - the functional row and the order text (section 6).
- Update the P10 plan and README as in "Corrected P10 M2b".
- CHANGELOG gets its line with the implementation.

## Measurement

The protocol is that of M2:

- native, warm cache, saved SIR, the first 8,192 cycles;
- one warm-up, then five alternating pairs, taking medians;
- a load limit of 9, in both state modes, at one revision.

| Mode | Selection |
| --- | --- |
| off | none |
| B | `line,branch` |
| C | `line,branch,expression` |
| X | `expression` |

**Recorded:** the counts in the PERFORMANCE text above. The proxy of section 4 is recomputed from the real evaluation counts.

**Tracked number:** the ratio of medians C/B, and X/off, for each CPU and state mode, together with the generated calls in C and B. The second number shows whether probes cost the design its generation or fusion.

## Corrected P10 M2b

- **Replace the M2b row of the P10 plan with:**

  > | M2b | The functional kinds in the same file: covergroups and the concurrent `cover` statements of assertions, without raising the schema number (added 2026-11-30) | **Delivered by P5.5 in 0.5.0, before M2a.** ASSERTION_COVERAGE_SPEC "The JSON format of coverage", "Merging functional coverage" and "Cover statements in the file"; `tools/merge_coverage.py`; `tests/cli/run_coverage_file_tests.py` (merging two runs equals one run that covers both) and `tests/cli/run_coverage_results_tests.py` (directive rows add). Immediate `cover` statements have no rows (P5.5 decision) |

- **Status line:** "M1, M2a and M2b are implemented on main (M2b with P5.5). M3 remains a proposal."
- **README, P10 row:** "M2b came with P5.5."
- **P12 plan:**
  - Change the functional row and decision 9 to the order that happened: functional first, code kinds added by M2a.

## Questions for the maintainer

**Answered on 2026-12-14:** 1 (a), rule A with the six arms, counted at each evaluation; 2 (a), every expression evaluated at run time, continuous assignments, net declaration assignments and port connections included; 3 (a), the corrected M2b approved now as documentation (applied to the P10 and P12 plans and the README), and K1 as its own small proposal that lands before M4's code.

1. **The expression rule.**
   - (a) Rule A with the six arms, counted at each evaluation. **Recommended.**
   - (b) R1, term values only: four arms, no notion of deciding.
   - (c) R3, short-circuit rows per expression.
   - (d) Rule B, the bitwise operators too.

   Grounds: section 1. (a) answers the plan's row and U4b with additive counts. It keeps the language's meaning of truth and skipping. In CVA6 it costs about a seventh of rule B's rows.
2. **Where expression points are.**
   - (a) Every expression evaluated at run time, continuous assignments, net declaration assignments and port connections included. **Recommended.**
   - (b) Procedural code only, like line and branch.

   (a) keeps the container from changing the meaning: the same `a && b` in `assign` and in `always_comb` is measured alike. In CVA6 it covers 238 of the 805 multi-term expressions, the 197 + 40 + 1 above, that (b) would miss. (b) removes 63% of CVA6's evaluations over 8,192 cycles (section 4) but lists those expressions as unmeasured `continuous`.
3. **Order with K1 and M2b.**
   - (a) Approve the corrected M2b now, as documentation. Take K1 as its own small proposal that lands before M4's code, so the readers update once. **Recommended.**
   - (b) Fold K1 into M4.
   - (c) Leave M2b as it is.

   Answers handoff question 3.

## Not proposed now

- Rule B (bitwise operators) as a later kind or arm set, measured on its own.
- MC/DC pairs, or any goal or percentage, in the simulator.
- Term positions in the file. They could be added later as an optional field without changing identities.
- Branch rows for `?:` in continuous assignments. At the base they have neither rows nor unmeasured rows of their own. Only the line row `continuous` of the assignment stands for them.
- Expressions of assertions, covergroups and constraints, and sampling at the end of the time slot.
- M5 (FSM) and M6 (access during a run; clause 40 has no expression type).

## Not confirmed

- That two nonzero decided arms match masking MC/DC for a single-occurrence term under `!`, `&&`, `||` and `->`. It is argued, but not checked against DOT/FAA/AR-01/18's own definition.
- The time and memory cost.
  - The numbers are counts and a conversion that assumes one probe costs one M2 hit.
  - No timing was taken, under host load 6–9.
  - The runs were two-state only.
- Whether probes with several operands keep generation and fusion eligible.
- Why CVA6 at the base runs 753,172,677 generated calls against 36,251,061 at M2 (probably P15 work).
- Why the branch kind folds 65 of the 152 Ibex conditions that slang finds constant.
- How many expressions sit in event controls, `wait`, `&&&`, assertions, covergroups and constraints. The survey script did not count them.
- How `front` lowers the checks of `unique if`. That decides where "only for the check" applies.
- CVA6's evaluations at 24 unmatched procedural sites.
- The M3 toggle-cost record named in the handoff (section 7).
- Readers of the coverage file other than kirimasim-unr and kirimasim-regress.
- The byte estimates of section 4.
