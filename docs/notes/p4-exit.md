# P4 exit: acceptance and the Ibex/CoreMark measurement

[日本語](p4-exit.ja.md) · 2026-12-01, exit candidate `d7700a67`. This record gathers the evidence for the P4 exit conditions; on it, the maintainer judged P4 complete the same day.

The [approved roadmap](p3-p7-roadmap-revision.md#new-p4-scope-and-acceptance-tests) ends P4 when the three pillars' acceptance cases pass and the Ibex/CoreMark four-state native runtime is at most **1.05×** the pinned P4 entry build's on the same host. The two-state target, **1.40%** of single-threaded Verilator 5.054, is reported as progress and does not hold P4 back ([performance specification](../spec/PERFORMANCE.md)).

## Acceptance cases

| Pillar | Case | State | Record |
| --- | --- | --- | --- |
| 1 Suspending calls across VM and native code | 1a generated caller of a waiting VM task | Passed | [Pillar 1](p4-pillar1-first-slice.md#case-1a-reference-on-76a4d6af) |
| | 1b two live invocations of one fork child | Passed | [Pillar 1](p4-pillar1-first-slice.md#case-1b--two-live-invocations-of-one-fork-child) |
| | 1c cancellation while suspended | Passed | [Pillar 1](p4-pillar1-first-slice.md#case-1c--cancellation-while-suspended) |
| | Ordinary `initial` and `always` bodies across delays and simple event waits | Passed; per-entry tiers since `d7700a67` | [Pillar 1](p4-pillar1-first-slice.md#ordinary-bodies-that-wait-in-generated-code) · [entries](p4-pillar1-first-slice.md#entries-of-a-body-that-waits-on-different-tiers) |
| 2 Observability and fallback | 2a observer present or absent | Covered | [Pillars 2 and 3](p4-pillars-2-3-coverage.md#acceptance-cases) |
| | 2b force/release or VPI on an intermediate | Covered | [Pillars 2 and 3](p4-pillars-2-3-coverage.md#acceptance-cases) |
| 3 Fused evaluation | 3a fused acyclic region | Covered | [Pillars 2 and 3](p4-pillars-2-3-coverage.md#acceptance-cases) |
| | 3b observation and ending | Covered | [Pillars 2 and 3](p4-pillars-2-3-coverage.md#acceptance-cases) |
| | 3c NBAs in contiguous issue runs | Covered per issuing process (maintainer's decision of 2026-12-01) | [Decision on 3c](p4-pillars-2-3-coverage.md#decision-on-3c-2026-12-01) |

## Ibex/CoreMark exit measurement

The arms run one saved SIR and firmware: the pinned entry build (`b1ad0cb9`, the 0.3.0 sources) and the exit candidate in four-state native mode, the exit candidate in two-state native mode, and Verilator 5.054. Each of six blocks runs every arm at the full limit and at one cycle, in rotated order, after one warm-up of each cache. A block counts only while the one-minute load stays at or below 9 on 18 logical CPUs (PERFORMANCE 5.3); all six counted, with loads from 2.64 to 3.23. Every full run reached the final cycle 433,198 with the expected CRCs, and all kirimasim runs printed the same output.

| Arm | Median of full runs (s) | Median retired instructions |
| --- | ---: | ---: |
| Entry build, four-state | 9.670 | 220,673,066,819 |
| Exit candidate, four-state | 9.458 | 207,301,096,090 |
| Exit candidate, two-state | 9.326 | 204,357,143,426 |
| Verilator 5.054, one thread | 0.101 | 2,811,780,749 |

- **Four-state:** the exit candidate takes **0.978×** the entry build's time (0.978× also after subtracting the one-cycle runs). The condition, at most 1.05×, is met.
- **Two-state progress:** **1.083%** of Verilator's speed (0.921% after subtracting the one-cycle runs), below the 1.40% target. It continues to be measured alongside P5.
- An interim series earlier the same day, at the sources of `d40be856` before per-entry tiers and with loads from 4.5 to 7.1, gave 0.967× and 1.09%.

[Samples and summaries](../measurements/2026-12-01/p4-exit-ibex.json) · [Script](../measurements/2026-12-01/p4-exit-ibex.py) · [Earlier Ibex plan and measurements](p4-ibex-island-plan.md)

Apple M5 Max, arm64, macOS 27.2.1, AppleClang 21.0.0.21000334, Release.

## Left for later

None of these is a P4 exit condition:

- Named-event waits (`wait.named`) and other waits the generated code does not register keep their segments on the VM; `proc_wait`'s 64 named-event loops therefore stay interpreted.
- `--report-fusion` does not name the reason a design declines fusion, and a Context does not fuse again after its first force ([pillars 2 and 3](p4-pillars-2-3-coverage.md#what-remains)).
- NBA runs across fused clocked members (F3) are assessed separately on NBA-heavy workloads.
- The two-state target of 1.40% of Verilator.
