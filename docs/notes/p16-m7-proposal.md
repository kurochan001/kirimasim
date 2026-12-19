# P16 M7: the rest of `randsequence`, and `shuffle` — proposal

[日本語](p16-m7-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-19. Base `d7873163a`. Status: **approved on 2026-12-19**, with the recommended answer to each question. It covers milestone M7 of the [P16 plan](p16-assertions-language-plan.md), which the [plan to reduce the Unsupported results](unsupported-reduction-plan.md) moved to right after 0.7.0 together with [M2](p16-m2-proposal.md). This note leaves `docs/spec/`, the code and the tests unchanged. The wording proposed below goes into `docs/spec/` with the specification commit of M7, before its code. Clauses are those of IEEE 1800-2023, in our own words.

**What ran.**

- kirimasim 0.7.0 (`2171f3d25`) for today's behaviour, and programs written by hand in the shape that the lowering proposed here would give. **The lowering itself was not prototyped.**
- Verilator 5.054, by running it only. Icarus Verilog 14.0 (devel) has no `randsequence`.

All runs were on macOS (arm64). Linux was not run.

## Summary

- **`randsequence`:** everything in 18.17 runs: productions with arguments, return values and recursion; `if`, `case` and `repeat` items; `rand join`; code blocks that declare variables, wait, `break` and `return`; weights computed at run time.
- **Lowering:** productions stay in place in the calling procedure, as today. Only productions that call themselves, directly or through others, become automatic subroutines.
- **`rand join`:** at each step one of the unfinished sequences is chosen. The bias 0.0 chooses among the shortest, 1.0 among the longest and 0.5 among all. This gives exactly the sets that the example of 18.17.5 lists.
- **`shuffle`:** the usual exchange from the last element down, with one draw of the process's generator for each exchange.
- **Reproducible:** every draw is written down in SYSTEM_TASKS 13.3, so a seed gives the same sequence in every tier and version.
- **No new SIR instruction and no new kernel entry.**
- **Tests let go on:** 33 of kirimasim-tests (18 `randsequence`, 15 `shuffle`) and 10 of sv-tests.

## 1. What the standard says

### `randsequence` (18.17)

- A production has one or more rules. One is chosen at random by weight, 1 where none is written. Weights are non-negative integers; the weight of a production's only rule has no effect.
- A rule is a list of items: other productions, code blocks, `if`/`else`, `case` and `repeat`. The repeat count is a non-negative integer.
- Each code block is an automatic scope, and the statement is one too. Productions may be recursive.
- `rand join` interleaves two or more productions at random and keeps the order inside each. An optional real number from 0.0 to 1.0 says how the length of a sequence, the productions it has left, affects its choice: 0.0 prefers the shortest, 1.0 the longest, and 0.5, the default, none. Interleaving goes one level deep.
- `break` ends the whole `randsequence`, or the innermost loop around it. `return` ends the current production.
- Arguments are passed as to a task. A production with a return type gives its value through `return`. The rule that called it reads the value under the production's name. A production that the rule names n times gives an array from 1 to n, in written order.
- The random numbers are those of the thread that runs the statement (18.14.2).

### `shuffle` (7.12.2)

It puts the elements of an unpacked array in a random order. It applies to every unpacked array except associative ones, and takes no `with`.

## 2. Today

`randsequence` runs for acyclic productions without arguments or return values, whose items are productions and code blocks that do not wait, with constant positive weights (SYSTEM_TASKS 13.3). Every other form is refused at its place. `shuffle` is refused on every array.

3 of the 12 positive `randsequence` tests of sv-tests pass, and 4 of the 24 of kirimasim-tests ([survey](p16-survey.md)).

## 3. Productions

### In place, or as subroutines

Today the body of a production is compiled once inside the calling procedure. A variable of the frame remembers where to go back to. This shape cannot recurse. Three ways were compared:

| Way | For | Against |
| --- | --- | --- |
| A. In place; productions in a cycle become automatic subroutines | Designs that run today keep their SIR and their speed. Any recursion works | Two forms of the same body, from one generator |
| B. Every production an automatic subroutine | One form | Slower by the cost of a call at each production (below); today's SIR changes |
| C. In place, with a stack of saved variables | No calls | A stack of every type a production may declare, which is a second frame mechanism |

**Recommended: A.** Time for 3,000,000 passes over three weighted choices, in seconds of user time (median of 3, each within 0.04; Apple M5 Max, load average about 5 on 18 CPUs):

| Form | Time |
| --- | ---: |
| `randsequence` of 0.7.0, in place | 0.23 |
| The same choice by hand in the `initial` procedure | 0.25 |
| `randcase` | 0.32 |
| One automatic task with a `ref` argument per pass | 0.73 |
| Two such calls per pass, as B would need | 1.07 |

For a production in a cycle, the variables of the enclosing procedure that its code uses are passed by `ref`. A program written by hand in this shape ran correctly: a recursive task that waits, with a structure, a queue, an associative array, a real and a fixed array passed on by `ref`. Passing a class handle on in this way stops with an internal error today, [#291](https://github.com/kurochan001/kirimasim/issues/291), which is fixed first.

Recursion is limited by `--max-call-depth`, as for other calls.

### Code blocks

- **A code block is an ordinary block.** It may declare variables, wait, fork and call tasks. Its variables are made anew at each entry, except those declared `static`. This follows from CLAUDE.md: the container does not change meaning.
- `break` outside a loop goes to the end of the `randsequence`, from any depth of productions. `return` goes to the end of the production that holds the code block.
- A `randsequence` that may wait counts as waiting where that matters, for example in the choice of the tier.

### Arguments and return values

- Arguments follow the rules of task calls, with defaults, names and every direction.
- The variables that hold return values belong to one run of a rule. They start with the default value of their type. So a production that an `if` did not choose reads as the default. A production inside `repeat` is written once and keeps its last value.

### Weights, counts and biases

- **One rule:** its weight is not evaluated and no number is drawn, as today.
- **Several rules:** the weights are evaluated in written order each time the production is chosen, and added as unsigned numbers, with x and z bits as 0. The draw is the one of today. Constant and run-time weights give the same sequence.
- **A sum of 0** generates nothing and gives no warning, as `randcase` does.
- **Values the standard does not allow:** a negative weight, a negative repeat count, or a bias outside 0.0 to 1.0. slang reports constant weights and biases. At run time each is a run-time error of the design at its place.
- **A repeat count with x or z bits** counts as 0, as in a `repeat` statement.

## 4. `rand join`

18.17.5 gives the direction of the bias and no probabilities. The rule proposed:

1. A rule is chosen for each production of the `rand join`, in written order, with its arguments and draws. The items of the rule are its sequence.
2. The **length** of a sequence is the number of its items left. A `repeat`, `if` or `case` is one item. A code block goes with the item before it, or with the first item when it stands at the front, and is not counted. A sequence that has only code blocks has length 1.
3. At each step one unfinished sequence is chosen, and its next item runs to its end:
   - with a bias of 0.5, each unfinished sequence is equally likely;
   - with 0.0, each of the shortest is equally likely, and with 1.0 each of the longest;
   - between, with the bias b: one draw takes the shortest (b below 0.5) or the longest (above) with the probability |2b − 1|, and otherwise all.
4. A choice with one candidate draws nothing.
5. `return` in a code block of a sequence ends that sequence. The others go on. `break` ends the `randsequence`.

For the example of 18.17.5, two sequences A B and C D, this gives:

| Order | 0.0 | 0.5 | 1.0 |
| --- | ---: | ---: | ---: |
| A B C D, C D A B | 1/2 each | 1/4 each | 0 |
| A C B D, A C D B, C A B D, C A D B | 0 | 1/8 each | 1/4 each |

The standard names the first row as preferred at 0.0 and the second at 1.0.

Verilator gave all six orders at every bias. In 6,000 runs the first row came out 4,505 times at 0.5, 2,981 times at 0.0 and 4,484 times at 1.0. So its 0.0 makes the first row rarer than its 0.5 does, against the wording of the standard. Its counts are not used as a reference.

The other reading of "does not prioritize any length" makes all interleavings equally likely: here 1/6 for each order. It chooses a sequence in proportion to its length. Question 2 asks for it.

## 5. `shuffle`

For an array of n elements, for i from n − 1 down to 1: draw j from 0 to i with `$urandom_range(i)`, and exchange the elements i and j. Elements are counted in index order from the left bound.

- This makes n − 1 draws, and none for 0 or 1 elements. Every order is equally likely, up to the rounding of `$urandom_range`.
- It exchanges values in the existing cells, as `reverse` and the sorts do (VALUE_SEMANTICS 7.9). A `ref` to an element keeps its place.
- It applies to the fixed arrays, dynamic arrays and queues that `reverse` accepts. Arrays of structures stay refused for every ordering method, and belong to P17.

## Proposed specification text

### SYSTEM_TASKS 13.3: in place of the last three bullets

> - **`randsequence` (18.17; P16 M7):** starts at the named production, or at the first one. The items of the chosen rule run from left to right. Draws come from the generator of the process that runs the statement, in this order.
>   - **Choosing a rule:** a production with one rule draws nothing, and its weight is not evaluated. Otherwise the weights are evaluated in written order, 1 where none is given, as unsigned numbers with x and z bits as 0, and added. With a sum of 0 nothing is generated. Otherwise draw once with `$urandom_range(total - 1)` and take the first rule whose cumulative weight is greater than the draw. A total wider than 32 bits is an error.
>   - **`rand join`:** choose the rule of each production in written order. Then, until all sequences are finished, choose one of the unfinished sequences and run its next item. The length of a sequence is the number of its items left. A `repeat`, `if` or `case` counts as one; a code block belongs to the item before it, or to the first item, and is not counted; a sequence of code blocks only has length 1. Let b be the bias, 0.5 when not given, and let G be the shortest unfinished sequences when b is below 0.5 and the longest when it is above. When b is 0.5 or G holds every unfinished sequence, choose among all. When b is 0.0 or 1.0, choose within G. Otherwise draw r with `$urandom`, and choose within G when r is less than floor(|2b - 1| × 2^32) and among all when it is not. Choosing among k sequences in written order draws `$urandom_range(k - 1)`, and nothing when k is 1.
>   - **Values that are not allowed:** a negative weight, a negative `repeat` count and a bias outside 0.0 to 1.0 are run-time errors of the design. A `repeat` count with x or z bits is 0.
>   - **Return values:** the variables that hold them are made at each run of a rule, with the default value of their type.
> - **`shuffle` (7.12.2; P16 M7):** for i from n - 1 down to 1, draw j with `$urandom_range(i)` and exchange elements i and j, counted from the left bound or from index 0.
> - The order and the number of draws are rules of this document, kept across versions.

### Other documents

> **UNSPECIFIED_BEHAVIOR K**, new rows (P16): the order of draws of `randsequence` and the probabilities of `rand join`, 18.17, "in force (SYSTEM_TASKS.md 13.3)"; the order of draws of `shuffle`, 7.12.2, the same.
>
> **RANDOMIZE_SPEC, "The constraints supported"**, "Not yet" item: remove `shuffle` and `randsequence`.
>
> **VALUE_SEMANTICS 7.9:** `shuffle` exchanges values in the existing cells, as `reverse` does, in the order of SYSTEM_TASKS 13.3.
>
> **SIR_SPEC 5 or 8:** no change. Productions in a cycle are subroutines like any other.
>
> **TEST_SUITE**, new section "P16 M7 matrix": the generator of "Tests" below.

TEST_SUITE, "90% of our own tests", leaves `randsequence` out of its population. The plan listed it here. It is better left as it is: that population judged P1, which is closed.

## Tests

`gen_randsequence_matrix.py`, with `--check` in CTest. Every cell runs in the VM, with `--tier=native` and from saved SIR.

- **Items:** production, code block, `if`, `case`, `repeat` with 0, 1 and n, `rand join` with two and three sequences and with biases 0.0, 0.25, 0.5, 1.0 and one computed at run time, `break`, `return`.
- **Weights:** none, constant, 0, all 0, computed at run time, a sum of 32 bits.
- **Values:** arguments of each direction, defaults, return values read once and as an array, under an `if` that is not taken.
- **Recursion:** none, direct, through two productions, with a wait, with variables of the enclosing procedure of each type that `ref` takes.
- **Places:** module, class method, automatic task, function (without waits), program, fork branch.
- **`shuffle`:** fixed arrays with rising and falling bounds, dynamic arrays and queues, of 0, 1, 2 and n elements, of integral, real, string and class types.
- **Refused:** the three values that are not allowed, constant and at run time.

**Oracle:** a Python model of 18.17 and 7.12.2 that has its own SplitMix64 and gives the exact output for a seed. It walks the grammar as a tree, while the implementation makes jumps and calls. A second check counts orders over many seeds against the table of section 4, so that a mistake in the rule itself would show.

Many refusals that `tests/cli/run_randsequence_tests.py` expects become accepted forms. They change in a commit of their own that needs `Approved-by`.

## Speed

- `randsequence` with n choices against `randcase` with n choices, in the VM and natively, for n of 3 and 30.
- The time of 0.7.0 for the program of section 3, 0.23 s, must not rise by more than the noise of the measurement.
- `shuffle` of 1,000 elements against the same exchange written by hand.
- The counts of PerfCount and the benchmarks of PERFORMANCE 5 stay as they are.

## Steps

1. [#291](https://github.com/kurochan001/kirimasim/issues/291), with a matrix of `ref` arguments passed on.
2. The specification commit, with the text above.
3. `shuffle`: it is small, and 15 tests wait for it.
4. Control items, run-time weights, code blocks with declarations and waits, `break` and `return`.
5. Arguments and return values.
6. `rand join`.
7. Recursion.
8. The counts of kirimasim-tests and sv-tests before and after, the reference manual and P1_SUPPORT, which says wrongly that `randsequence` is not implemented at all.

The matrix grows with each step, and each step is a commit that passes it.

## Result (2026-12-19)

- Of the 51 tests of kirimasim-tests that use `randsequence` or `shuffle`, 50 pass where 17 did. The last one needs a concurrent assertion of another milestone. The [proposal of M2](p16-m2-proposal.md#result-2026-12-19) has the count of all tests.
- Six more tests of 18.17 in sv-tests pass. Four stay refused: they initialize a static variable without the keyword `static`, which 6.21 forbids.
- The median user time of seven runs (macOS arm64, release build). With `--tier=native` the times are the same, as these processes run in the VM:

| Program | With the form | Compared with |
| --- | ---: | ---: |
| `randsequence` of 3 choices, 3,000,000 times | 0.228 s | `randcase`: 0.316 s |
| `randsequence` of 30 choices, 1,000,000 times | 0.318 s | `randcase`: 0.392 s |
| The program of section 3, 3,000,000 times | 0.232 s | 0.7.0: 0.231 s |
| `shuffle` of 1,000 elements, 3,000 times | 0.212 s | the same exchange by hand: 0.307 s |
| A production that generates itself 30 times, 100,000 times | 0.776 s | a recursive function: 0.389 s |

- The programs of `bench/` take 0.992 to 1.014 times the user time of 0.7.0, which is the noise of the measurement. The counts of PerfCount did not change.
- **Choices this text left open:** a rule that is itself a `rand join` counts as one item inside another `rand join`. A production with a `ref` argument becomes a subroutine too.
- **Still refused, with the position:** a process that is not waited for and uses an automatic variable around a production that generates itself; a `rand join` of a production with a `ref` argument, or of itself; in a function, a `disable` of a block around a production that generates itself; `shuffle` and `reverse` of a fixed array that is a class property (P17).

## Questions for the maintainer

**Answered on 2026-12-19:** (a) to all five.

1. **How productions are lowered.**
   - (a) In place, with subroutines for productions in a cycle. **Recommended.**
   - (b) Every production a subroutine.

   Grounds: the times of section 3. With (b) the program there would take more than four times as long.
2. **The probabilities of `rand join` at 0.5.**
   - (a) Each unfinished sequence is equally likely at each step. **Recommended.**
   - (b) Each interleaving is equally likely.

   Grounds: "does not prioritize any sequence length" reads most simply as (a). (b) prefers the longer sequence at each step.
3. **The bias between the named values.**
   - (a) A mix in proportion, as in section 4. **Recommended.**
   - (b) Only three behaviours: below 0.5 as 0.0, above 0.5 as 1.0.

   Grounds: the standard calls the number a degree, which (b) ignores.
4. **A negative weight or count, or a bias outside the range, at run time.**
   - (a) A run-time error of the design. **Recommended.**
   - (b) Count it as 0 (a bias as the nearest end), with a warning.

   Grounds: the standard requires these ranges. Verilator takes a count of −1 as 0.
5. **All weights 0.**
   - (a) Nothing is generated, without a message, as `randcase` does. **Recommended.**
   - (b) Also give a run-time warning.

   Grounds: 18.16 makes the warning of `randcase` optional, and the two statements should agree. Verilator reports an error message and goes on.

## Not proposed now

- `shuffle` and the other ordering methods on arrays of structures: P17.
- Production subroutines compiled natively in a special way. They take the path of any other subroutine.

## Not confirmed

- The effort and the speed of the lowering: it was not prototyped.
- That every type a production's code can use can be passed by `ref` in SIR. Eight kinds were tried and work; class handles do not yet (#291).
- Whether sv-tests and kirimasim-tests hold a test that expects a certain distribution of `rand join` at 0.5. One test of kirimasim-tests compares three biases, and its order agrees with section 4.
- The results on Linux.

## Approvals this proposal needs

1. The specification text above, with the answers to the questions.
2. The change of the expected refusals in `tests/cli/run_randsequence_tests.py`.
