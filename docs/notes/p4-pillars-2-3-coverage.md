# P4 pillars 2 and 3 against the existing tests

[日本語](p4-pillars-2-3-coverage.ja.md) · 2026-12-01, a reading of the code and tests at `6703a5b0`; nothing was run for this note

The [P4 acceptance cases](p3-p7-roadmap-revision.md#new-p4-scope-and-acceptance-tests) 2a, 2b and 3a–3c are compared here with the tests that exist. Unless another file is named, the tests are functions of [the static-island CLI regression](../../tests/cli/run_static_islands_tests.py).

## How fusion is chosen today

- **At binding** (`prepareCombGroup` in `src/vm/vm.cpp`) the VM declines fusion for the whole design when it has VPI, glitch waveforms, subroutines, strength nodes, module paths or foreign objects; more than one island or an SCC member; any process other than the island's `comb` members, `initial` and static initialization; an `initial` that names an intermediate; fewer than 2 or more than 64 members; or an output that is not a whole integral variable of at most 64 bits.
- **For each batch** (`src/kernel/sim.cpp`) the kernel returns to the ordinary path on VPI, glitch recording, live event NBAs, a held (forced) slot, clocking, a changed observation generation, monitors or module paths (`observer_fallbacks`), and on queue, phase or race conditions (`scheduling_fallbacks`). `--max-wall-time` disables fusion.
- **Grouped NBA issue does not exist yet.** `--report-fusion` writes `nba_runs` as 0, and fused members are `comb` processes only.

The specification states these conditions as categories (CODEGEN_SPEC, P4 section; SCHEDULER_SPEC; RUNTIME_ABI 4.2; CLI.md `--report-fusion`). The concrete gates above (one island, `comb` and `initial` only, the wall-time limit, any forced slot) were not found in the specification.

## Acceptance cases

| Case | Tests | Verdict | Gap |
| --- | --- | --- | --- |
| 2a observer present or absent | `combinational_group` (both state modes): outputs of vm, native and `--tier-check` equal, six counters equal; without an observer `fused_calls > 0` and `fused_member_evals > fused_calls`; with `always @(posedge mid[0])` no fused call | Partly | The observer is a non-`comb` process, so binding declines the whole design and the "observed" assertion holds on an empty region list. `mid[0]` changes once, so no X/Z transition reaches the observer. No `$monitor`, `iff`, clocking or `initial` reader of the intermediate. No `--report-fusion` case for an ineligible shape. |
| 2b force/release or VPI on an intermediate | None with fusion. `run_vpi_tests.py` runs on the VM only. `emitted_island.cpp` "force-sites" forces a generated output through service 20, without fusion | Not covered | A force/release and a VPI read/write of an intermediate during a fused run, on native and `--tier-check`, against the VM. The per-batch held-slot check is never reached. |
| 3a fused acyclic region | `combinational_group` (a middle input alone, fan-out, a consumer of two bits, X/Z), `fusion_repeated_writes` (repeated and equal writes, eight counters, `fused_calls > 0` on native and `--tier-check`), `fusion_check_cache` (corrupted generated code fails with a write-order or overflow message) | Mostly | Time 0 is checked only through the output; nothing states whether the first batch was fused. Only one fused region per design is possible. |
| 3b observation and ending | `combinational_group` with an observer added at 2 ns: `observer_fallbacks` set only then, fused calls before it, counters equal | Partly | The late observer watches `result`, the last output, not an intermediate. No `iff` or `$monitor` during a fused run. No `$finish`, `--max-steps` or interrupt inside a fused batch. |
| 3c NBAs in contiguous issue runs | `mixed_wait_order` (island and outside NBAs on one edge give the same final values on three paths; no counters), `aligned_clocked_writes` (one member), kernel NBA payload tests in `tests/unit/nba_payload_test.cpp` | Not covered | The grouped issue itself (CODEGEN_SPEC: "Group zero-delay NBA issue from clocked members only in contiguous runs") is not implemented; issue and apply order, the observation position on native tiers, overlapping slices across members and an outside NBA inside a run have no test. |

Across the cases: counters and `--tier-check` are compared for 2a, 3a and 3b, but not in the tests related to 3c. SCC components are tested on all three paths (`scc_iterations`, `scc_equal_writes`) but never fused, since binding declines them. No test runs fusion in two independent Contexts. Generated-cache reuse is covered by `fusion_check_cache`, with `comb_chain` in two-state mode only.

## What closing the cases needs

1. 2a and 3b: an observer of an intermediate that leaves the design otherwise eligible, with X/Z transitions; `iff` and `$monitor` variants; `$finish`, `--max-steps` and an interrupt inside a fused batch; a `--report-fusion` case for each declining shape.
2. 2b: `force`/`release` of an intermediate from an `initial`, and VPI reads and writes, on native and `--tier-check` against the VM.
3. 3a: an assertion on the time-0 batch.
4. 3c: implement grouped NBA issue for clocked members, then its matrix of issue order, apply order and observation position.
5. Across the cases: fusion in two Contexts, and cache reuse in four-state mode.

The tests in items 1–3 and 5 check the existing paths. Item 4 is new work, and its scope should be agreed before it starts.
