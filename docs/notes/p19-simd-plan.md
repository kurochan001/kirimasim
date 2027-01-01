# P19 proposal for SIMD acceleration

[日本語](p19-simd-plan.ja.md) · The English text governs if the two editions differ.

Proposed on 2027-01-01 against `3ef4fc37ed78`. No implementation or change to a specification is approved here.

## Scope

Can one CPU instruction operate on several 64-bit words of a packed value and shorten a complete simulation? Start with one thread and the existing event order. Measure both the VM and native execution. They can spend time in different loops.

P19 is independent of the [C++26 proposal](https://github.com/kurochan001/kirimasim/issues/482). Keep the current compiler requirements, the C++20 public headers and generated code, and the existing `W4` layout. No step requires `<simd>`, a new dependency or a new command-line option.

## Milestones and decisions

| Step | Work | Evidence for the decision |
| --- | --- | --- |
| M0 · Measure | Profile the existing [kernel operations](../../src/kernel/wide.cpp) and the loops emitted by [`wideLogic`](../../src/codegen/model.cpp) separately. Count calls by operator, width and presence of X/Z. Check which loops the release compilers already vectorize. | Report the share of run time, copies and dispatch cost for each candidate on Linux x86-64 and macOS arm64. Stop with a measurement report if no candidate has a measurable effect on a full run. |
| M1 · One packed value | Compare the current optimized build with portable loops and, where justified, an AVX2 or NEON variant. Start with AND, OR, XOR and X/Z detection. Keep the scalar path for short inputs, unsupported CPUs and unsafe overlap. | Identify the width at which each variant pays for itself on each host. Include tail handling and selection overhead. A kernel improvement alone says nothing about native code that bypasses it. |
| M2 · Detect changes | For one signal, compare both words of each `W4` and produce exactly the existing set of changed word positions. Leave stores, notifications, NBA order and counters on their existing paths. | Check sparse and dense changes, including X to Z with the same unknown mask. Check VPI callbacks, `force` and `release`, coverage and waveforms. Keep the existing path wherever the order could change. |
| M3 · Decide what to keep | Repeat full runs and report cost, gain, regressions and unsupported hosts for each candidate. | Retain a path only where it improves a representative full run beyond run-to-run variation without a reproducible regression elsewhere. Record rejected trials too. |

## Correctness and measurement

- Compare with [value semantics](../spec/VALUE_SEMANTICS.md) and `valsem`. Cover all 16 input pairs for each binary bit operation, randomized mixed words, widths 1 and 63/64/65, and one bit below, at and above 128, 256, 512 and 1,024 bits. Check padding, aliasing, unaligned inputs and the last partial vector. Never read past an operand.
- Compare the ordinary and candidate paths with identical inputs in two-state and four-state modes. Use the VM, native execution, `--tier-check` and runs without islands. Require equal values, event order, waveforms, logical counters, diagnostics and exit codes. Exercise the fallback on a CPU without the selected instructions. Keep generated objects compatible with the target and cache rules of [RUNTIME_ABI §2](../spec/RUNTIME_ABI.md).
- Use [PERFORMANCE §5.3](../spec/PERFORMANCE.md). Alternate conditions and take at least five warm samples each. Record flags, revisions, inputs, median and spread. Separate cold build, cached build and execution. Include `fourstate_mix`, `word_boundary`, `wide_arith`, the daily set and Ibex and CVA6 CoreMark. Check CRCs and final cycles before comparing times. Report isolated operator timings separately.

## Separate review for multiple outputs

The [P15 exit record](p15-exit.md) left [matrix products with SIMD](p15-fewer-events-plan.md#gemm) open. Sharing code between identical instances does not establish that their inputs are stable or that their outputs can be evaluated together. A later proposal would have to show independence, simultaneous readiness and identical observable order. It would also need to measure packing and ordered writeback. P19 can finish without that proposal. Grouping instances, generating SIMD across processes and changing scheduling are outside M0–M3.

Before prototyping each new path, review the specific design against relevant patent claims and current rights in the intended countries of use and distribution. Include the full path from HDL through SIR to execution when code generation is involved. Revisit the review before distribution if the design or target countries change. Keep unresolved paths on hold for specialist review. Follow the [clean-room policy](../spec/AI_POLICY.md) throughout. This plan makes no finding of patent clearance.
