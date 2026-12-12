# P7 W4: faster propagation of what subroutines write — proposal

[日本語](p7-w4-write-propagation-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `c90d52c1`. Status: **approved on 2026-12-12**, question 1 (a) and question 2 (a). Implemented the same day ([Implementation](#implementation)). Item W4 of the [baseline note](p7-uvm-baseline.md) (finding F3), approved on 2026-12-12 as the fourth of five, to come back as its own proposal before any code. This note measures where the time goes, finds that the change the baseline note named would save little, and proposes another change with the same SIR.

## What happens now

`Lowerer::finishDesign` gives each subroutine what it writes, with the functions it calls, and each always_comb what it reads through the functions it calls, by a fixpoint over the call graph. A virtual call takes every override of its method in the design as a callee.

- The callers are visited in a fixed order, pass after pass, until a pass adds nothing. A caller is visited when one of its callees has ranges it has not taken yet.
- At each visit the caller's ranges are indexed by slot again. Then each new range of each callee is offered to the caller, which adds it unless a range it already holds covers it (`sir::covers`).
- The order in which ranges are added reaches the SIR: it becomes the order of a process's `writes` and of an always_comb's implicit triggers.

The baseline note counted the work: 3,727 callers, 165,719 call edges, 14 passes, 12.9 million ranges indexed again. It proposed to keep each caller's index across passes and visit only callers whose callees grew, expecting to save most of the 0.47 s that propagation took.

## Where the time goes

A scratch build of `c90d52c1`, not committed, counted and timed the steps of the propagation of writes on `SpiBaseTest`. The timers slow it down, so the times are shares rather than costs.

| Step | Count | Time in one run (s) |
| --- | --- | --- |
| Passes / caller visits / callers checked | 14 / 25,211 / 52,178 | 0.005 (checking) |
| Ranges indexed again at visits | 12,881,196 | 0.070 |
| Callee ranges offered to callers | 95,840,921 | 0.531 |
| of which the caller already held the same range | 93,806,779 | |
| of which added | 2,034,142 | |
| Distinct ranges among all subroutines | 1,191 | |

- **Offering, not indexing, is the cost.** Each call edge offers the whole final list of its callee once, so the offers are the sum over edges of the callees' sizes. They do not depend on how often a caller is visited.
- **Every offer that adds nothing is an exact duplicate.** All 93.8 million rejected offers were rejected by a range equal to the offered one. None needed coverage by a wider range.
- **So the baseline note's change would save at most about 0.075 s,** the re-indexing and the checking, out of about 0.6 s.

## The change

Give each distinct range taking part a number when the propagation starts, and keep beside each subroutine's list the numbers of its ranges. The propagation copies ranges and never makes new ones, so the numbers are fixed at the start.

- At a visit, the caller marks the numbers of the ranges it holds, as it indexes them now.
- An offered range whose number is marked is skipped.
- Any other offered range goes through the coverage test as now; it is added if not covered, and its number is marked either way.

**Why the SIR is the same.** A marked number is a range the caller holds, or one this visit already found covered. The coverage test would reject it too: a range covers itself, and the caller's list only grows within a visit. Every other offer takes the path it takes now. So each offer has the same outcome in the same order, and every list ends the same.

**The one place.** It is the `propagate` step of `Lowerer::finishDesign`. The reads that always_comb takes through functions go through the same step, so they gain the same.

**The cost.** One 4-byte number beside each range held, about 8 MB on `spi_avip`, and an array of marks with one entry per distinct range.

## The experiment

The change was made in a scratch build of `c90d52c1`.

- **Its steps.** The propagation's loop took 0.18 s in three runs (0.176 to 0.184): 0.07 s to index and mark, 0.10 s to offer. Of the offers, exactly the 2,034,142 that are added went through the coverage test.
- **The time.** W1's tool timed it against `c90d52c1` unchanged, in one series on the cloud host. The load stayed from 0.61 to 0.96, so the series is not exploratory ([record](../measurements/2026-12-12/p7-w4-numbered-ranges/summary.md)). Every run ended as the manifest expects, with the same standard output from both builds.

| From source | Now (s) | Numbered (s) | Ratio | Peak RSS now → numbered |
| --- | --- | --- | --- | --- |
| `lower` (no run) | 1.988 | 1.596 | 0.80 | 332 → 340 MiB |
| `SpiBaseTest` | 2.377 | 1.904 | 0.80 | 333 → 341 MiB |
| `SpiSimpleFd8BitsTest` | 2.325 | 2.035 | 0.88 | 335 → 341 MiB |

- **The SIR.** On `spi_avip`, `--dump-sir=0` gives the same 13,347,222 bytes from both builds. Format 1 is refused for this design over 64 MiB until W5.
- **The SIR over the tests.** Over the suite, `tests/dump_sir/` and the CLI tests, a scratch wrapper took the place of the executable. At every run of kirimasim the tests make, it compared the two builds' dumps of both formats, or, for a run that dumps already, that dump. All 64,567 comparisons were the same, exit codes included. One CLI test, `cli/result`, fails under the wrapper, whose extra runs it does not expect; it passes with the build itself.

## Tests

- **The same SIR.** Before the commit, the dumps of both formats are compared between the base and the new build over the suite, `tests/dump_sir/` and the CLI tests, as above, and format 0 of `spi_avip`. Once W5 is in, format 1 of `spi_avip` too.
- **The order, pinned.** A new test in `tests/dump_sir/`. It has a virtual method with several overrides, mutual recursion, a callee range that a wider range of the caller covers, and an equal one, and an always_comb reading through a function. Its expected text is new, so it may come with the change (CLAUDE.md, "Changes of expected values go in separate PRs"). It is written and its expected text taken at the base, before the change, so the change must reproduce it.
- **Unchanged.** No existing expected value changes; the suite and the rest of ctest run once before the commit. `spi_avip` is timed before and after on the maintainer's host.

## Commits

1. The new test in `tests/dump_sir/`, with its expected text from the base.
2. The numbered ranges in `propagate`, with the record of the comparison and the timing.

No new dependency, and nothing in the specifications changes.

## Questions for the maintainer

1. **Which change.**
   - (a) The numbered ranges (recommended: 12 to 20% of a run from source on `spi_avip` in the experiment, with the same SIR by construction).
   - (b) The change the baseline note named: each caller's index kept across passes, and only callers whose callees grew visited. At most about 0.075 s.
   - (c) Both. The marks would then be kept per caller too, which costs memory in proportion to callers times distinct ranges, for at most a further 0.07 s.
2. **The comparison of SIR between builds.**
   - (a) A scratch check, as above, recorded in this note, with the new test pinning the order (recommended: the check is needed once, and W5 will need its own).
   - (b) A tool under `tools/` that runs two builds over the suite and compares the dumps, for W4, W5 and later work that must keep the SIR.

**Answered on 2026-12-12:** 1 (a), the numbered ranges; 2 (a), a scratch check recorded here, with the new test pinning the order.

## Implementation

Two commits, as planned:

- "Pin the order of writes found through calls": `tests/dump_sir/subroutine_write_order.sv`, with its expected text taken at the base. The initial process there writes `a`, `b` and `arr[2]` through a virtual call, but not `v[3:0]`, which its caller's `v` covers; it writes `w[1:0]` and then `w` through the cycle of `ping` and `pong`; and the always_comb is sensitive to `w` and `v` through `pick` and `low`.
- "Number the ranges that subroutine calls propagate": the numbered ranges in the `propagate` step of `Lowerer::finishDesign`, as the prototype above, with a comment giving why the outcome of each offer is the same.

The checks, on the cloud host with the release preset:

- **The same SIR.** The scratch wrapper of the experiment, now running the new build after its comparisons, took the place of the executable for all of ctest. All 69,333 comparisons of the dumps of both formats with the base were the same, exit codes included. On `spi_avip`, `--dump-sir=0` gives the same 13,346,647 bytes from both builds.
- **The tests.** All 19,326 ctest tests pass on the new build, the suite and the new dump test among them. `cli/result`, which fails under the wrapper, passes with the build itself. The static steps of `tools/local_ci.py` pass. The dev, asan and ubsan presets and clang-tidy were not run.
- **The time.** W1's tool timed the base (A) against the change (B) in one series ([record](../measurements/2026-12-12/p7-w4-implemented/summary.md)). Both version strings name `9ca4e89c`, the commit at which the build directory was configured: A is the code of the test commit, which adds no code, and B is the change, built before it was committed. The load stayed from 0.48 to 0.97, so the series is not exploratory. Every run ended as the manifest expects, with the same standard output from both builds.

| Condition | A (s) | B (s) | B/A | Peak RSS A → B |
| --- | --- | --- | --- | --- |
| lower | 1.902 | 1.713 | 0.90 | 332 → 340 MiB |
| source/SpiBaseTest | 2.367 | 1.927 | 0.81 | 333 → 339 MiB |
| source/SpiSimpleFd8BitsTest | 2.312 | 2.039 | 0.88 | 333 → 341 MiB |
| source/SpiSimpleFd16BitsTest | 2.340 | 2.083 | 0.89 | 333 → 341 MiB |
| source/SpiSimpleFd32BitsTest | 2.549 | 2.128 | 0.83 | 333 → 341 MiB |
| source/SpiSimpleFd64BitsTest | 2.513 | 2.134 | 0.85 | 333 → 341 MiB |

The tests from source took 11 to 19% less time; `lower` 10% less, where the experiment's series gave 20%. The ranges of single runs overlap, as is usual on the cloud host, so the maintainer's host will give the figure to keep. Parsing does not reach the propagation and took 0.448 and 0.452 s.

## Not confirmed

- **RTL designs.** How much the propagation costs on Ibex and CVA6, which have few virtual calls.
- **Designs where coverage matters.** On `spi_avip` no range was covered by a wider one. A design with many partial writes would send more offers through the coverage test; the change keeps that path as it is.
- **The maintainer's host.** The ratios above are from the cloud host.
