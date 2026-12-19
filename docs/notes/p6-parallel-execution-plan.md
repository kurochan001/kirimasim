# P6 plan: parallel execution

[日本語](p6-parallel-execution-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `4133d0df`. Status: **approved on 2026-12-07** ([approvals](#approvals-this-plan-needs)): the maintainer approved the plan (item 1); items 2 to 4 come back with M0, M1 and M2. Written at the maintainer's request of 2026-12-02. The maintainer asked whether speeding up a simulation with several threads should become a new phase, P16; the answer was that P6 already holds parallel execution and lacks only a plan, which this note gives. It covers the parallel part of P6; switch-level work and embedding (`lib-create`) keep their own scope. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this plan needs" and are made only after a person approves them.

**Moved to P7 (2026-12-06).** The maintainer judged P6 complete with its timing plan, and this part moved to P7. The note keeps its name and its wording of P6.

## Implementation

**M5 complete (2026-12-19).** The [scaling report](../measurements/2026-12-19/p7-exit/README.md) measures two-state CVA6 over 1,051,805 cycles. 1 thread 211.81 s, 8 threads 212.40 s. Four independent runs at one thread each completed 59.79 runs/h. All thread counts produced identical output.

On 2026-12-14 the maintainer selected two-state CVA6 for the first scaling study. Its [M0 estimate](../measurements/2026-12-14/p7-parallel-m0/summary.md) of the serial kernel share was 37.54%, below the 50% threshold for starting M1. The [scheduler](../spec/SCHEDULER_SPEC.md), [worker boundary](../spec/RUNTIME_ABI.md) and [CLI](../spec/CLI.md) now define the M1 contract.

M2 adds `--sim-threads=N`. For example, `kirimasim --tier=native --enable-pass=islands --sim-threads=2 top.sv` allows one worker alongside the simulation thread. At binding, the VM selects acyclic generated bodies with scalar inputs and a single blocking write or NBA. The scheduler groups consecutive ready members only while their reads and writes are independent. Each task receives a copy of its inputs. Only the simulation thread applies the effects, in the original order. If a notification changes which member is next, the scheduler discards the pending results and resumes from that position.

The VM, tier checking and unproven cases stay serial. The logical counters retain their meaning. A larger thread limit does not guarantee a speedup. The M0 measurements were single-threaded.

M3 adds continuous assignments to variables and independent portions of a fused combinational region. A run starting with a continuous assignment needs at least 16 independent members to dispatch. This avoids waking workers for short runs of copies. In a fused region each worker evaluates its assigned members on a private copy of the relevant slot words. The simulation thread rechecks the next member after each write and honours the original interrupt checks. One Active queue entry belongs to one island, so separate entries remain ordered.

For M4, [the generated-model test](../../tests/context/run_parallel_islands.py) requires worker commits on a multi-core host. [The CLI test](../../tests/cli/run_sim_threads_tests.py) checks coverage with one and four threads, including a change reversed within the same time slot. All seven P4 replay groups and both code coverage groups passed with limits of 2 and 18 threads. P9 pauses and P11 snapshots have no implementation to test yet. Their behaviour remains unconfirmed. The M5 scaling report is pending.

## Purpose

Use several CPU cores for one simulation, with results identical to a run on one thread: the same output, waveforms, exit status, order of every observable effect and logical counters, whatever the number of threads. A run that cannot be divided safely runs as it does today.

## What is decided already

- **Scope.** The roadmap gives P6 "broader switch-level, parallel execution and embedding", and says that P6 measures parallel scaling ([roadmap](p3-p7-roadmap-revision.md)).
- **When the parallel part starts (approved 2026-11-29).** When the share of the kernel-owned serial path, on the workload chosen for the scaling measurement, is below a threshold that a person sets once rung R2 has been measured. Switch-level work and embedding do not wait for it ([review, section 4](p4-onward-review-2026-11-29.md#4-p6)).
- **What a parallel task must prove.** A fused region becomes one parallel task only after its slot writers are shown disjoint and its read dependencies, side effects and runtime observers are certified. Its outputs and its ordered NBA interval need a deterministically ordered kernel commit between dependent work. Parallel execution has a separately reviewed scheduler contract and uses Context-owned scratch and wait state ([P4 proposal](p4-performance-proposal.md), "P6").
- **Where parallelism may go.** RUNTIME_ABI 8 (approved 2026-10-19): only static islands with no side effects run in parallel, and processes with `$display`, DPI-C, random numbers or `$finish` run on the main thread in the default order, so that results do not change with the number of threads; UNSPECIFIED_BEHAVIOR Q1 records it against clause 4.5. RUNTIME_ABI 5 also requires that VPI and DPI-C calls be made only from the execution kernel's thread. RUNTIME_ABI 5 (draft) limits future multithreaded execution to parallelism inside static islands, with the form of the boundary unchanged.
- **What other plans ask of P6.** P9: every thread stops at a time-slot boundary before a pause (a barrier). P11: a snapshot is taken only after that barrier, with every thread parked holding no lock that the child of `fork()` needs, or an in-process snapshot is refused. P12: coverage counts do not depend on the number of threads. P8 preparation 6a and 6b concern embedding, not this plan.
- **Targets.** [PERFORMANCE 2](../spec/PERFORMANCE.md#2-goals-draft) defines the P7 gates approved on 2026-12-15. The Verilator comparison uses one thread.

## Why it waits for P15

Parallel threads can only divide the work that is not serial. On Ibex at `a07f2d66`, the kernel-side path that one thread owns (writes and notifications, wakes and enqueues, dispatch and wait re-arm, NBA issue) held 65.7% of the host instructions per cycle, and the generated bodies with their slot access 17.8% ([review 1.1](p4-onward-review-2026-11-29.md#speed)). If the share that stays serial is 65.7%, no number of threads makes the run more than 1 / 0.657 = 1.52 times faster (arithmetic, Amdahl's law), before any cost of synchronization. That is a loose bound: under the approved rule only work inside static islands may run in parallel, and of the rest outside the three scopes (16.6%: other islands, the testbench and memory, the progression of regions), only the other islands could join. If only the generated bodies and their slot access ran in parallel, the bound would be 1 / (1 − 0.178) = 1.22 times. [P15](p15-fewer-events-plan.md) reduces that serial path; its M2 is the rung R2 that the approved entry criterion names. So the parallel part follows P15's M2.

## Rules every milestone keeps

- **One result for every thread count.** The output, waveforms, exit status, order of every observable effect and the logical counters of PERFORMANCE 3 are those of the same run on one thread. Thread count is never a source of nondeterminism; race exploration keeps its own rules (SCHEDULER_SPEC 11).
- **Serial where not proven.** A region with an observer the proof does not cover, a side effect, a shared writer or an unproven order runs on the calling thread, as P4's pillar 2 falls back to the event path.
- **State belongs to the Context.** Worker threads, their scratch and their wait state are owned by the Context; nothing is global or static (CLAUDE.md). Two Contexts in one process run independently, each with its own workers.
- **The kernel thread keeps the kernel.** VPI and DPI-C calls stay on the execution kernel's thread (RUNTIME_ABI 5). A generated body reaches the kernel through the base table (writes, NBA issue, interrupt checkpoints); inside a parallel task those calls go to the task's scratch for the ordered commit, or the body is not eligible. A task allocates nothing on the Context's heap, and collection happens only at a barrier (RUNTIME_ABI 6).
- **One thread unless asked.** The default is one thread. A model embedded through `lib-create` runs on its host simulator's thread and starts no workers unless the host asks (LIB_EXPORT_SPEC, written in P6).
- **Checked the same way as P4 and P15.** VM, native and native with `--tier-check`, in both state modes, with one thread and with several; the thread sanitizer job of CI; mutants for each new decision; measurements under PERFORMANCE 5.3.

## Milestones

| Milestone | Content | Exit criteria |
| --- | --- | --- |
| M0 | Evidence. On Ibex, the CVA6 synthesis view, the fixed 25 and a UVM environment from P5: the share of serial kernel work, and the share of island work that is independent within one batch (no shared writer, no order between them). The bound by Amdahl's law for 2, 4 and 8 threads, and the work per time slot against the measured cost of one barrier | A report on those workloads, and a proposal for the threshold of the entry criterion |
| M1 | The scheduler contract, as specification proposals: which tasks may run in parallel within one Active entry, how their certification is made at binding, the deterministic order of the commit, how interrupts, `$finish`, limits and errors inside a task end the run, the barrier at time-slot boundaries for P9 and P11, the counters under threads, and an option to choose the number of threads (default one) | The amendments of SCHEDULER_SPEC, RUNTIME_ABI 5 and CLI.md approved |
| M2 | Workers and the ordered commit. A pool of worker threads owned by the Context; tasks write to their own scratch, and the calling thread commits them in the order of a single-thread run; every unproven case stays serial | Results equal for 1, 2 and the host's number of threads on the P4 and P15 matrices; the thread sanitizer job passes |
| M3 | Parallel islands and regions. Independent islands and fused regions of one batch run on workers; a large island is split into independent ranges where the proof allows | Measured scaling on M0's workloads, with results unchanged |
| M4 | Pause, checkpoints and coverage under threads. The barrier serves P9's pause and P11's snapshots; P12's counts are those of one thread | The tests of P9, P11 and P12 that exist by then pass with several threads |
| M5 | Scaling report. Times for 1 to 8 threads on M0's workloads, beside the single-thread times of P15, as an input for P7's targets. Also the throughput of a regression: many one-thread runs side by side, as kirimasim-regress runs them, against fewer runs with several threads each, on the same cores | A report under PERFORMANCE 5.3, with the hosts' cores by kind and simultaneous multithreading recorded |

## Order and dependencies

- Switch-level work and embedding, the rest of P6, do not wait for this plan (approved 2026-11-29).
- The December 14 M0 measurement on two-state CVA6 met the entry criterion. M1–M4 followed. The [P7 exit criteria](p7-exit-proposal.md) require the M5 report without waiting for P15 M2–M4.
- P15's M3 and M4 change the generated bodies that M3 divides; whichever lands second adapts to the first.

## What this plan does not promise

- **A speedup on Ibex.** Ibex is small: about two clock edges per simulated cycle, with little work in each. Whether the work in one time slot is larger than the cost of a barrier is what M0 measures; designs with more independent logic, such as CVA6, may gain where Ibex does not.
- **A comparison with multithreaded Verilator.** The references of P3 and P4 are single-threaded Verilator. Measuring against Verilator with several threads is a separate decision for P7's targets.
- **Faster regressions.** A regression of many tests can already use every core by running one simulation per core (kirimasim-regress). Threads inside one run help a long single run; M5 measures which uses the cores better.
- **Parallel testbenches.** The plan divides RTL inside static islands. Threads of a UVM testbench keep the scheduling of SCHEDULER_SPEC on one thread.

## Not confirmed

- The share of island work that is independent within one batch, on any design: no census has measured it.
- The cost of one barrier and of the ordered commit on the measurement hosts.
- How P15's single kernel entry per clock edge (M2) changes what can run in parallel: one entry per domain may leave fewer, larger tasks.
- How cores of different kinds (the measurement Mac reports two performance levels, of 6 and 12 cores) and simultaneous multithreading (the Linux host has two threads per core) change the scaling; macOS offers no way to pin a thread to a core.

## The rest of P6

This plan covers only the parallel part. The first item below has a plan, approved on 2026-12-05 ([P6 plan: switch-level modeling, module paths and timing checks](p6-timing-plan.md)); embedding has one, approved on 2026-12-06 ([P6 plan: embedding](p6-embedding-plan.md)). Each part needs its own plan before it starts; none of them waits for the parallel part (approved 2026-11-29):

- **Switch-level modeling beyond the matrices, the remaining specify paths, pulse controls and timing checks** (P1_SCOPE), and switches at `inout` connections (UNSPECIFIED_BEHAVIOR N7).
- **Embedding (`lib-create`).** LIB_EXPORT_SPEC has headings only; RUNTIME_ABI 7 describes the library for other simulators, with only its DPI entries visible; P8 preparation 6a and 6b ask whether it exposes the introspection model and where the saved database goes.

## Approvals this plan needs

**Approved on 2026-12-07:** item 1, this plan, by the maintainer. The README mentions it in the P7 row, where it moved on 2026-12-06. Items 2 to 4 come back for approval with M0, M1 and M2. The maintainer approved the [P15 plan](p15-fewer-events-plan.md) on 2026-12-12. This P7 study starts after P15 M2 measures R2.

1. This plan, and the mention of it in the README's P6 row.
2. After M0, the threshold of the approved entry criterion.
3. For M1, the amendments of SCHEDULER_SPEC (parallel tasks, ordered commit, barrier), RUNTIME_ABI 5 (from draft to a contract, consistent with the approved rule of RUNTIME_ABI 8) and CLI.md (the option for the number of threads).
4. For M2, any change to PERFORMANCE 3 if a counter cannot keep its meaning under threads.
