# P4 pillars 2 and 3 against the tests

[日本語](p4-pillars-2-3-coverage.ja.md) · 2026-12-01. The first version read the code and tests at `6703a5b0`; this version adds the tests written to close the gaps and what they showed.

The [P4 acceptance cases](p3-p7-roadmap-revision.md#new-p4-scope-and-acceptance-tests) 2a, 2b and 3a–3c are compared here with the tests. Unless another file is named, the tests are functions of [the static-island CLI regression](../../tests/cli/run_static_islands_tests.py). The new checks are in [`check_p4_comb_observation.py`](../../tests/cli/check_p4_comb_observation.py) and [`check_p4_nba_issue.py`](../../tests/cli/check_p4_nba_issue.py), which that regression runs, and in the `fusion-host` mode of [the emitted-island host](../../tests/context/emitted_island.cpp).

## How fusion is chosen today

- **At binding** (`prepareCombGroup` in `src/vm/vm.cpp`) the VM declines fusion for the whole design when it has VPI, glitch waveforms, subroutines, strength nodes, module paths or foreign objects; more than one island or an SCC member; any process other than the island's `comb` members, `initial` and static initialization; an `initial` that names an intermediate; fewer than 2 or more than 64 members; or an output that is not a whole integral variable of at most 64 bits. A member whose body could exceed `--max-steps` is not generated, so the region is not bound either.
- **For each batch** (`src/kernel/sim.cpp`) the kernel returns to the ordinary path on VPI, glitch recording, live event NBAs, a held (forced) slot, clocking, a changed observation generation, monitors or module paths (`observer_fallbacks`), and on queue, phase or race conditions (`scheduling_fallbacks`). `--max-wall-time` disables fusion.
- **NBAs are grouped per issuing process, not across processes.** The kernel already gives consecutive zero-delay NBAs of one process, with consecutive issue numbers, one queue entry (`Scheduler::addSlotNba`); the NBA region applies each record of it separately, in issue order (`Scheduler::runRegion`). Race exploration expands such entries. Fused members are `comb` processes only, so the fusion service registers no NBA run, and `--report-fusion` writes `nba_runs` as 0.

The specification states these conditions as categories (CODEGEN_SPEC, P4 section; SCHEDULER_SPEC; RUNTIME_ABI 4.2; CLI.md `--report-fusion`). The concrete gates above (one island, `comb` and `initial` only, the wall-time limit, any forced slot) were not found in the specification.

## What the new tests showed

`check_p4_comb_observation.py` runs one four-member region (a middle input, fan-out, a consumer of two bits, X and Z) on the VM, natively and natively with `--tier-check`, in both state modes. Every case compares the output, the exit code, the VCD of every signal and nine logical counters with the VM, and checks the path `--report-fusion` reports.

- **Static observers of an intermediate keep the whole design on the ordinary path.** That holds for `always @(mid)`, `always @(mid iff gate)`, `always @(edge mid[3])`, `initial forever @(mid)`, an `initial` that starts waiting on an intermediate at 2 ns, and `$monitor` (a `postponed` process). The observer prints every transition, including X in four-state mode, in the VM's order.
- **Force and release from the design, and any VPI plugin, also decline at binding.** That covers a force of an intermediate, of the last output and of the input; each force is an `override` process, not a `comb` member. A VPI plugin that prints every change of an intermediate, then forces and releases it, sees the VM's values on every path.
- **Waveforms keep fusion.** With `$dumpvars` at time 0 or at 2 ns the region is fused, and the VCD equals the VM's: the direct stores leave the intermediates with the values an end-of-slot sample expects.
- **Observers attached at run time fall back per batch.** `@(posedge result[0])` and `forever @(result)` started at 2 ns raise `observer_fallbacks` after fused batches. An `iff` guard is a guard subroutine, so `@(result iff gate)` declines at binding instead.
- **The time-zero batch takes the ordinary path** (one scheduling fallback). A later batch of the same stimulus is fused. A batch in the step where a process ends also takes the ordinary path, because the ended process's notifications are pending.
- **Termination.** `$finish` in the step that changes the input ends before the batch; `$finish` after `#0` ends after exactly one fused batch. `--max-steps` bounds one activation (CLI.md 2.6). At every limit below the first one all activations meet, the VM stops with code 5 and binding has declined the region; from that limit on, the region is fused. No step limit can end inside a fused batch.
- **An interrupt during a fused batch.** The generated batch checks the driver's flag after each member, the boundaries of the per-member path (SCHEDULER_SPEC 16.2). A compiler wrapper raises the flag as the first fused batch starts. The run ends with code 130 after exactly one fused member: the waveform holds that member's change, and the VM's waveform continues it with the changes of the three members that did not run.
- **A host force during a fused run.** The `fusion-host` mode drives a fused model and a VM model through `vm::Model`, and forces and releases an intermediate through `Scheduler::vpiForce`, the entry VPI uses. While the slot is held, batches take the ordinary path and every member output equals the VM's word for word. A second fused model in another Context keeps fusing throughout. **After the release, the first Context does not fuse again:** `heldOf_` is sized at the first force and is never emptied, so the per-batch check stays true. The results are still correct; the cost is the rest of the run on the ordinary path.
- **NBAs of one edge (3c).** `check_p4_nba_issue.py` runs 12 designs: one island member, two island members, or an island member and a process outside the island issue the NBAs of one clock edge, to whole values, overlapping slices, repeated whole writes or bits at run-time (possibly X) indices, and each edge also writes `p <= 1; p <= d[0]`. Each always_ff runs in generated code at all four edges. Counting observers of the rises and falls of `p` and of changes of the targets, a `#0` sample before the NBA region and a `$strobe` after it agree on the VM, natively and under `--tier-check` in both state modes, with the waveform and the logical counters. `--race-check=3`, which applies every record from its own queue entry, reports no difference and prints the same output on the VM and natively. The strobes count a rise of `p` at every edge; writing only the final value would hide three of the four.
- **Cache reuse.** For `comb_chain` each state mode builds its regular and checking binaries once and reuses them, both modes fuse, and neither mode rebuilds the other's.

Mutants confirm four of the checks (`tools/mutants.py`): a fused batch that ignores an observer attached at run time loses the observer's line, a fused batch that ignores a held slot gives the host model a member output that differs from the VM, a batch that takes the interrupt only after its last member publishes all four members, and a queued NBA run that applies only its first record loses the rises of `p`.

## Acceptance cases

| Case | Tests | Verdict | Remaining |
| --- | --- | --- | --- |
| 2a observer present or absent | `combinational_group`; the static-observer, waveform and VPI cases of `check_p4_comb_observation.py` | Covered | `--report-fusion` shows a declined design as an empty region list; it does not name the reason. |
| 2b force/release or VPI on an intermediate | The force and VPI cases of `check_p4_comb_observation.py`; `fusion-host` | Covered | After the first force, the Context does not fuse again (a cost, not a wrong result). |
| 3a fused acyclic region | `combinational_group`, `fusion_repeated_writes`, `fusion_check_cache`; the time-zero cases | Covered | The time-zero batch is not fused. The specification asks to "preserve time-zero entry"; it does not say whether that batch must be fused. One fused region per design. |
| 3b observation and ending | `combinational_group`; the attachment, `$finish`, `--max-steps` and interrupt cases | Covered | None found. |
| 3c NBAs in contiguous issue runs | `check_p4_nba_issue.py`; `mixed_wait_order`, `aligned_clocked_writes`, `tests/unit/nba_payload_test.cpp` | Covered, per issuing process (decision below) | Runs across processes (F3) are not implemented; see below. |

Across the cases: fusion in two independent Contexts is covered by `fusion-host`, and cache reuse in four-state mode by the cache case. SCC components are tested on all three paths (`scc_iterations`, `scc_equal_writes`) but never fused, since binding declines them.

## Decision on 3c (2026-12-01)

The maintainer chose to close 3c with the grouping the kernel already has: runs of NBAs from one issuing process, applied one record at a time, compared with per-assignment records under race exploration. Grouping the NBAs of several fused clocked members into one run (F3 of the [performance proposal](p4-performance-proposal.md#f3-nba-runs-at-the-original-positions)) is not a P4 acceptance condition. As that approved proposal says, it is assessed separately on NBA-heavy workloads. This reads "grouped NBA issue" in 3c as the per-process runs; it is an interpretation, recorded here.

## What remains

Nothing in 2a–3c. Two optional improvements remain: a reason for each declined design in `--report-fusion`, and fusing again after a release. Neither is needed for correct results.
