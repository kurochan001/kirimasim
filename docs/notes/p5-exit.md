# P5 exit: testbench features, their evidence and the measurements

[日本語](p5-exit.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

2026-12-05, exit candidate `7ce341c4`. This record gathers the evidence for the exit of P5 ([plan, section 2](p5-plan.md#exit), and its "P5 exit"); the maintainer judges P5 complete on it, as for [P4](p4-exit.md). It changes nothing under `docs/spec/` by itself; the rows of UNSPECIFIED_BEHAVIOR and SCHEDULER_SPEC that it settles change in the same commit, with the maintainer's approval.

## The conditions

| Condition (plan, section 2) | Evidence | State |
| --- | --- | --- |
| Each milestone's evidence and measurements | [Milestones](#milestones) and [measurements](#measurements) below | Met |
| P5.1 exits at checkpoint C | In 0.4.1 (2026-12-04) the 31 short-set tests of kirimasim-uvm-tests, the tests of checkpoints A, B and C among them, matched at seeds 1 and 73 on both tiers: 124 runs on each of macOS and Linux arm64 ([record](../measurements/2026-12-04/p5-uvm-sensitivity-platforms.json)). On 2026-12-05 they still match, 124 of 124 on macOS ([record](../measurements/2026-12-05/p5-uvm-rtl-and-short-sets.json)) | Met |
| Every required test passes, including `cb/input_sample_1step` and `context_resume_thread` | TEST_SUITE's list runs in CI on Linux and macOS. `context_resume_thread` is a CTest test since P5.2 (`tests/context`); `cb/input_sample_1step` runs in the suite and gave its expected output on the native tier as well (checked at `7ce341c4`). Local CI on macOS and GitHub CI on Linux and macOS run them for the commit that adds this record; 0.5.0 is tagged only after that run passes | Met when that run passes |
| UVM: correctness, time with each feature enabled and disabled, time per transaction | Correctness: the short sets, 12 of the 14 RTL tests (the other two print what the pinned library computes), 57 of the 61 DPI-C fixtures ([bring-up note](p5-uvm-bringup.md)). Time: the [measurements](#measurements) | Measured; a gate only in P7 (PERFORMANCE 2) |
| RTL tracking | Ibex, CVA6 and the fixed 25 in [RTL tracking](#rtl-tracking) | Reported; the targets are not P5 conditions |
| sv-tests against Verilator | [Decision 12](#decisions): of 344 tests on macOS, kirimasim 283, Icarus 210, Verilator 321; 316 for kirimasim given the define that Verilator gets | Settled: recorded, not a condition |

The plan's list for the exit:

1. **Every required test passes on Linux and macOS:** the third row above.
2. **The sv-tests count against Verilator, as decision 12 settles it:** [decision 12](#decisions).
3. **The measurements in one table, and the UVM workloads with their licences checked:** [measurements](#measurements) and [decision 16](#decisions).
4. **The README, the manuals and the CHANGELOG in both languages, and release 0.5.0:** with the commit of this record and the release that follows it.

<a id="milestones"></a>

## Milestones

| Milestone | Done when (plan, section 4) | Evidence |
| --- | --- | --- |
| P5.0 · Inventory | The note with its ledger on `main` in both languages; the matrix passes in CI; the licence line filled; the order confirmed or a change proposed | [Bring-up note](p5-uvm-bringup.md) with the ledger, now "none: every short-set test matches". `tools/gen_static_reach_matrix.py` with `--check` in CTest and its cells in `tests/suite/`. External test use of uvm-core 2020.3.1 under Apache-2.0 approved on 2026-12-03. The order amended on 2026-12-02 (P5.3 before P5.2) |
| P5.1 · Minimal UVM | The checkpoint-C tests at seeds 1 and 73, after A and B; the ledger shows the first blocker of stages 2 to 4 | 0.4.1, above. The ledger has no blocker left in the short sets of any stage |
| P5.2 · DPI-C | The round-trip matrix on Linux and macOS; `context_resume_thread`; the DPI-C tests of kirimasim-uvm-tests, apart from those tracked for P5.6; the measurements | On each of macOS and Linux arm64: 61 designs of exported functions, 488 runs and 12,192 calls from C; 32 designs of exported tasks, 256 runs; 30 designs of import tasks (status, copy-out and scope), 240 runs ([exports](p5-uvm-bringup.md#exports-and-ordering), [tasks](p5-uvm-bringup.md#coverage-and-export-tasks), [imports](p5-uvm-bringup.md#foreign-integration)). `context_resume_thread` passes. 57 of the 61 DPI-C fixtures match on both tiers and both systems; kirimasim-uvm-tests gives the other four library causes in its known differences (a vendor's force marker, a regular expression in a field name, an error for a path it cannot read, a quit count) |
| P5.3 · Randomization | The distribution tests of RANDOMIZE_SPEC with fixed seeds on Linux and macOS and both tiers; the stage 4 short set no longer stops at randomization; the measurements | The distribution fixtures at seeds 1 and 73 on both tiers, 64 runs on each system, with the same output on both ([record](../measurements/2026-12-04/p5-random-distribution-platforms.json)). Stage 4 matches with the other stages |
| P5.4 · Assertions | The CVA6 constructs of the inventory run; the operator matrices pass on both tiers; the measurements | All 22 CVA6 sites (59 properties) lowered and ran over six clocks on both tiers, from source and saved SIR, with the same counts ([plan, P5.4](p5-plan.md#p5-4)). The operator matrix (497 cells, `tools/gen_sva_operator_matrix.py`) and the clocking-block matrix (787 designs, `tools/gen_clocking_matrix.py`) pass on the VM, on the native tier and from saved SIR |
| P5.5 · Coverage | The coverage matrices pass on both tiers; the merge rule is tested; the measurements | The bin-form, cross-form and value-resolution matrices run on the VM, on the native tier and from saved SIR; `tests/cli/run_coverage_file_tests.py` merges real result files with `tools/merge_coverage.py` |
| P5.6 · VPI | The VPI matrices pass, with callbacks in every region they name; cocotb agrees with Icarus 13.0 apart from recorded exclusions; with an idle VPI library the fixed 25 stay within the 10% triage rule; the measurements | Time callbacks in every region (259 cases), values and delay modes (117), objects and iteration, nets, releases, packed bits and parameters (`tools/gen_vpi_*`). cocotb 2.1.0: all 60 runs per system agreed with Icarus 13.0 on macOS and Linux arm64 (decision 13: the nightly job). The idle-library runs are triaged in [BENCHMARKS](../BENCHMARKS.md#vpi-after-p56-2026-12-05): `resolved_bus` follows from the held net-write rule, and the native cases from two-version switching |

<a id="measurements"></a>

## Measurements

Apple M5 Max (18 logical CPUs), macOS 27.2.1 arm64, Release, unless a row says otherwise. Each record gives its build, its method and the load of the machine.

| Milestone | What | Result | Record |
| --- | --- | --- | --- |
| P5.1 | Compiling the checkpoint-C test with the UVM package from source; running it from saved SIR | 48.3 s and 341 MiB; 0.27 s and 197 MiB | [FIFO timing](../measurements/2026-12-04/p5-uvm-fifo-timing.json) |
| P5.1 | Time per transaction (analysis FIFO write and get, 10,000 pairs, VM) | 3.83 µs | same |
| P5.1 | Self share of the VM interpreter (sampled) | 26.8% of the transaction run's time | [Profile](../measurements/2026-12-04/p5-uvm-fifo-profile.json) |
| P5.1 | Bytecode pilot (decision 7) | At most 1.9% faster end to end, below the 10% threshold | [Comparison](../measurements/2026-12-04/p5-uvm-bytecode-comparison.json) |
| P5.2 | DPI-C calls per CPU second, VM and native | 4.59 and 4.50 million; `pure` 4.65 and 4.70 million | [BENCHMARKS](../BENCHMARKS.md#dpi-c-concurrent-assertions-and-functional-coverage-2026-12-04) |
| P5.2 | The same work in SV, without DPI-C and with an idle library | 14.50 and 14.35 million; 13.62 and 13.48 million | same |
| P5.2 | One suspend and resume of an import task (fiber backend, decision 9) | kirimasim's own switch 18.9 ns; Boost.Context 26.1 ns; a thread handoff 129.5 ns | [Handoff](../measurements/2026-12-04/p5-fiber-handoff.json) |
| P5.3 | `randomize() with` of the stage 4 test, solves per second, seed 73 | 957 on both tiers; peak RSS 208 to 217 MiB | [Constraints](../measurements/2026-12-04/p5-uvm-constraint-throughput.json) |
| P5.3 | Building Z3 (decision 11) | 101.6 s at 8 jobs, peak RSS 559 MiB, archive 94.8 MB | [Z3 build](../measurements/2026-12-04/p5-z3-build.json) |
| P5.4 | CVA6 cycles per CPU second, without and with the 59 properties | 12,600 and 10,897 (load 68 to 91) | [Throughput](../measurements/2026-12-04/p5-dpi-assertion-coverage-throughput.json) |
| P5.4 | Clock events per CPU second with one property, VM | none 2.86 million; Boolean 1.41 million; `##[1:4]` 1.14 million; `\|-> ##[1:$]` 1.15 million | [SVA throughput](../measurements/2026-12-05/p5-sva-throughput.json) |
| P5.4 | Drives and samples of a clocking block per CPU second (eight outputs, eight inputs) | 6.90 million on the VM, 7.30 million native | [Clocking](../measurements/2026-12-05/p5-clocking-rate.json) |
| P5.4 | kirimasim-uvm-tests' RTL tests before and after virtual interfaces and clocking blocks | 0 and 12 of 14 | [RTL tests](p5-uvm-bringup.md#rtl-tests) |
| P5.5 | `sample()` iterations per CPU second, collection off and on, VM | 10.69 million and 1.86 million; median peak RSS 17.6 and 17.8 MiB | [Coverage](../measurements/2026-12-05/p5-coverage-sampling-throughput.json) |
| P5.5 | Clock cycles per CPU second of a covergroup sampled on an edge, off and on, VM | 2.99 million and 1.44 million | same |
| P5.6 | `cbAfterDelay` chains, callbacks per second | 2.7 to 3.3 million at 1,000 to 100,000 callbacks | [Callback rates](../measurements/2026-12-04/p5-vpi-callback-rate.json) |
| P5.6 | The fixed 25 with an idle VPI library, geometric mean of the ratios | 1.05 on the VM, 1.16 native; the cases above 10% triaged | [Idle runs](../measurements/2026-12-05/p5-vpi-idle.json) |

<a id="rtl-tracking"></a>

## RTL tracking

- **Ibex/CoreMark** (2026-12-04, at `82056b45`): four-state native 0.992× the P4 entry build's time; two-state **0.903%** of single-threaded Verilator 5.054, below the 1.40% target ([record](../measurements/2026-12-04/p5-ibex-tracking.json)).
- **CVA6** toward 0.30% in two-state: not measured against Verilator in P5; its throughput with and without the properties is in the table above.
- **The fixed 25.** On 2026-12-04, seven of them took from 1.16 to 2.08 times as long as on the entry build, 0.4.0, on both tiers ([record](../measurements/2026-12-04/p5-rtl-fixed25.json)), and a comparison of the same sources with and without the change of allocator traced all of it to the allocator ([comparison](../measurements/2026-12-04/p5-rtl-allocator-comparison.json)): since `7847213c`, a macOS build with Z3 used the system's malloc, because Z3's static destructors ran after mimalloc's end of process. `7ce341c4` frees Z3's process memory when the run ends and lets mimalloc replace malloc again. In a rough comparison on the VM under a one-minute load near 10, `wide_arith`, `func_call` and `dyn_queue` then took 0.48, 0.57 and 0.88 times as long as with the system's malloc. The fixed 25 against 0.4.0 are measured again by the method of 2026-12-04 when the machine is quiet; until then the seven stand as reported above.

<a id="decisions"></a>

## Decisions settled at the exit

- **Decision 7, the bytecode pilot.** The interpreter's self share passed the 25% threshold, so the pilot ran; its end-to-end gain stayed below 10%, and the VM keeps interpreting SIR directly. The decision is reopened only when a UVM workload's measurements change.
- **Decision 12, sv-tests.** "As many as Verilator or more" is not made a condition of P5; it stays the goal that PERFORMANCE 2 tracks. On 2026-12-05 at `7ce341c4` on macOS, of the 344 simulation tests kirimasim passed 283, Icarus 14.0 devel (`04cc493`) 210 and Verilator 5.054 321; the nightly of the same day gave kirimasim 283 on Linux as well ([record](../measurements/2026-12-05/p5-svtests-comparison.json)). The UVM chapter accounts for 28 of the 38: sv-tests' Verilator runner defines `UVM_NO_DPI` for every test, while TEST_SUITE gives kirimasim only the defines of each test, so UVM's DPI-C imports stay unresolved and the run ends with code 2. Given the same define, kirimasim passes 33 of the 37 UVM tests, 316 in all. Of the 21 tests that Verilator then passes and kirimasim does not, nine use `randsequence` (18.17); three expect the `$error` of a failed assertion to end the run with a nonzero code, which kirimasim gives only with `--fail-on-error`; and nine stop at forms not supported yet: assignment patterns of associative arrays, the array method `index`, `shuffle` of an unpacked array, unpacked and tagged unions, a member access in a parameter of a class, an event control on a sequence, `$dumpports`, and a sampled operand with a side effect. Giving kirimasim the same define for the tests of the UVM library is an amendment of TEST_SUITE's invocation, left for later.
- **Decision 16, the UVM workloads of PERFORMANCE 2.** Three AVIPs of mbits-mirafra, each under the MIT licence as its `LICENSE` file states: `apb_avip` (`main` at `b9e0f885`, 2025-06-02), `spi_avip` (`main` at `04d4c3ad`, 2025-06-03) and `i3c_avip` (`production` at `1b0637b2`, 2026-05-28). `axi4Lite_avip` of the same group has no licence file and is not used. Whether they run on kirimasim is not confirmed; P7 measures them. No other simulator's figures for them are compared (clean room).

<a id="left-for-later"></a>

## Left for later

None of these is a P5 exit condition. The proposals placed the forms outside P5 in P6; the [P6 plan](p6-parallel-execution-plan.md), proposed and not yet approved, holds parallel execution only, so each form below needs a proposal of its own, and the maintainer places them when that plan is approved.

- **Assertions (P5.4):** asynchronous `accept_on` and `reject_on`, recursive properties, multiply clocked sequences and properties, concurrent assertions inside procedures, the inferred clocking functions, `expect`, the global clocking functions, and the gating expression of `$past` ([proposal](p5-sva-proposal.md)).
- **Clocking blocks and virtual interfaces (P5.4):** edge skews; global clocking and `$global_clock`; clocking events other than one signal event without `iff`, also through a virtual interface; clockvars of nonintegral types or of dynamic or automatic storage; modport expressions; the lint warning `kirima-comb-dynamic-read`; and `##` on a member select of a clockvar, which the pinned slang rejects ([proposal](p5-clocking-vif-proposal.md)).
- **Coverage (P5.5):** real coverpoints and tolerance ranges; `type_option.strobe = 1` and `distribute_first = 1`; bins, `with` clauses and set expressions that read variables other than constructor arguments; constructor arguments that bins read without a constant actual or that a sampling event reads; the block events of a sampling event; `$load_coverage_db`; embedded covergroups that extend a base class's; and `default` and transition bins of coverpoints wider than 64 bits ([proposal](p5-coverage-proposal.md)).
- **VPI (P5.6):** the statement, force, assign, disable, class-object, size-change, frame and thread callbacks; the action and save/restart callbacks other than start, end and end of compilation; `vpi_get_delays`, `vpi_put_delays`, `vpi_get_data`, `vpi_put_data` and timing checks; class objects, queues and dynamic and associative arrays through VPI; the interfaces of clauses 39 and 40; typespecs (P8 M2) and one elaboration shared with introspection (P8 M1b); deposits on a net in a switch network; ports, part-selects, `vpi_handle_by_multi_index`, string variables, members of structures and unions, interface and package scopes, subroutines that the design does not call, and `shortreal` variables and arguments; the members and dimensions of packed aggregates, which keep their vector's type, also as subroutine arguments ([VPI_SPEC](../spec/VPI_SPEC.md)). With a VPI library loaded, the native tier compiles static islands only; generated code that reports its writes to VPI would remove that cost.
- **Randomization (P5.3):** `randsequence` (18.17) and the array method `shuffle` (7.12.2), which the plan's work item 2 listed.
- **Events and the class runtime:** `suspend` and `resume` of `process`; mailboxes without a type parameter; `wait_order`, events used as values (merging, comparison) (UNSPECIFIED_BEHAVIOR D9; SCHEDULER_SPEC); GC counts and pause times in `--stats=json` (J1); the chain of calls and the name in a null-reference error (J2); the rule for a virtual call inside a constructor (J4: on 2026-12-05 such a call reached the derived class's override, which read its own property's default; the rule and its test are not written); `std::weak_reference` in `front` (J6; [done](weak-reference-proposal.md) on 2026-12-25); the DPI-C seed function (K6).
- **UVM:** the four DPI-C fixtures and the two RTL tests whose differences come from the fixture or the pinned library, listed in kirimasim-uvm-tests' known differences; the register layer and the long sets beyond the short sets.
- **sv-tests:** giving kirimasim the `UVM_NO_DPI` define that the Verilator runner gives, for the tests of the UVM library (an amendment of TEST_SUITE's invocation; [decision 12](#decisions)).
- **slang:** upstream's `main` now rejects `bins t[] = (1 => 2[->1]);` with a new diagnostic, so `cli/coverage_bin_forms` follows the next update of the pin (the nightly `slang-main` job, which may fail).
- **Human checks:** the 145 checks move to P6 or later (TEST_SUITE, amended 2026-12-03); 0 of 145 are done.
- **Targets:** Ibex two-state toward 1.40% and CVA6 toward 0.30%.
