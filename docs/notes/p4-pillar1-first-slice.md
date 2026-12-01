# First implementation step for P4 suspending calls

[日本語](p4-pillar1-first-slice.ja.md) · Cases 1a, 1b and 1c and generated ordinary-process waits verified on 2026-11-30; per-entry tiers on 2026-12-01

Start with case **1a**. A generated caller invokes a VM `automatic` task. The task suspends, resumes with its local value intact, issues an NBA, and returns to the instruction after the call. Exercise both a fixed delay and a simple edge wait. Use the VM run on the same saved SIR as the reference. [P4 acceptance cases](p3-p7-roadmap-revision.md) · [Resume functions and frames](../spec/RUNTIME_ABI.md#43-resume-functions-and-frames)

1. **Establish the reference.** Capture the caller's entry, the task's local value before and after the wait, simulation time, the value observed in Active before the NBA takes effect, the value after NBA, and the caller's return point. Use a second overlapping NBA so reversing issue order produces a visible difference. Identify the caller in the tier report to verify a real generated resumption after the wait.
2. **Connect one call and return.** Inspect the existing host-owned model activation, its continuation and disposer, and the VM's stack of suspended task calls. Identify which state each side owns at call, wait, wake and return. Only values live across suspension need durable storage. Before emitting the mixed path, determine whether the existing ABI can make the transfer, including cleanup if the process is killed. If a new service, status or descriptor is needed, present its layout, lifetime, cache identity and failure handling in a separate bilingual diff for review. [Model activation](../../src/kernel/include/kirimasim/kernel/model_abi.h) · [VM task frames and dispatch](../../src/vm/vm.cpp)
3. **Verify the first slice.** Compare VM and native output, logical counters, wake time and NBA order in both state modes. Include a strict four-state case carrying X/Z across the wait. Verify that comparison executes each visible effect once. Record actual native entries and VM instructions by process in separate diagnostic runs. An unsupported frame must select the VM path before publishing effects.

Then cover **1b** with two concurrent calls to the same task, resumed in reverse order, and **1c** with both named disable and `disable fork` during a wait. Check wait cancellation, live frame release, and that a killed activation cannot wake later. Complete the pillar's ordinary-process acceptance with a generated delay loop and a simple event wait. Measure the fixed `proc_wait` and `comb_chain` inputs, with `fork_join` and `func_call` as controls. Report verified resumptions, VM instruction counts and warm timings separately. [Code generation requirements](../spec/CODEGEN_SPEC.md) · [Timing protocol](../spec/PERFORMANCE.md)

## Case 1a reference on 76a4d6af

The caller enters at time zero. At 1 ns the observer changes its source to
`ff` while the task is suspended. Both tasks retain the argument captured
at entry. The delayed task returns at 3 ns, the edge-waiting task at 5 ns.
The caller reads the old `q=00111001` in Active. Its later partial NBA
overlaps the VM task's full-width NBA. At 4 ns and 6 ns respectively the
committed value is `10xz0101` in strict four-state mode and `10000101` in
two-state mode. In a temporary delay control issuing the partial NBA first,
the final values were `10xz1010` and `10001010`. The low nibble distinguishes
the two orders.

Two waits, two state modes, two endpoints (stop at 1 ns or run to completion)
and three modes (VM, native, native with tier-check) gave 24 matching traces.
Each trace was replayed separately with diagnostics. All tier-neutral
counters matched VM, including two NBA issues and two NBA events per full run.
The SIR identifies `top.initial0` as the caller. Under native its VM entry
count rises from 1 at the prefix to 2 at completion, and its attributed VM
instructions from 9 to 19. Its native calls and comparison-native calls both
stay at zero. All eight tests for an actual generated entry followed by
resumption therefore fail on this revision. This established the VM reference before the mixed implementation. [Fixture](../../tests/cli/p4_waiting_task.sv) · [Counts and SIR digests](../measurements/2026-11-30/p4-waiting-task-reference.json)

Reproduce from the repository root with the Release build. Omit
`--reference-only` to require the generated caller both before and after the
wait. Each wait variant uses one saved format-1 SIR across all runs.

```sh
python3 tests/cli/check_p4_waiting_task.py build/release/src/driver/kirimasim \
  --reference-only --output build/p4-task-reference.json
```

Apple M5 Max, arm64, macOS 27.2.1, AppleClang 21.0.0.21000334, Release
`76a4d6af9c71`. Load averages (1/5/15 min) were 2.89/2.67/6.21 before the
repeat and 2.98/2.69/6.20 after. The two independent captures produced
identical JSON. These runs measure simulation behavior and counts.

## Generated caller results on 919bce49

Service 22, version 1 was approved in `1b2203d2` and implemented in
`919bce49`. At the verified call site the generated caller hands converted
input cells to the VM. The VM owns the automatic task frame and registers
the wait on the current process. After the deepest frame returns, the
generated caller resumes in the same scheduler dispatch. A compatible
module uses the existing descriptor's required-service list. Unsupported
signatures select the VM during binding. [ABI contract](../spec/RUNTIME_ABI.md#43-resume-functions-and-frames) · [Code generation contract](../spec/CODEGEN_SPEC.md#first-generated-caller-of-an-interpreted-waiting-task-case-1a)

The two saved SIR digests, all observable traces and all tier-neutral
counters matched the pre-implementation reference. All **24** semantic
comparisons passed. All **8** checks for real generated execution across
suspension passed. In each wait and state mode the prefix recorded one
generated invocation of `top.initial0`, and the full run recorded two.
Interpreted instructions attributed to the process fell from **19 to 11**
in normal native execution. The remaining 11 execute the VM task. In check
mode the reference also interpreted the eight caller instructions while the
shadow made two generated invocations. Full runs scheduled and applied two
NBAs. Process wakeups stayed at six for the delay and eight for the edge.
[Machine-readable results](../measurements/2026-11-30/p4-waiting-task-mixed.json)

The CLI controls also exercise a caller-local X/Z value across two calls,
no-argument tasks, a call that returns before reaching a wait, and a task
with an output formal that uses VM copy-out. The ABI host checks invalid
sites, return tokens, counts and process IDs. It cancels one of two
suspended processes in independent Contexts and allows the other to finish.
Apple M5 Max, arm64, macOS 27.2.1, AppleClang 21.0.0.21000334, Release.
Load averages (1/5/15 min) were 10.90/10.03/6.89 before the semantic
capture and 11.23/10.11/6.93 after.

```sh
python3 tests/cli/check_p4_waiting_task.py build/release/src/driver/kirimasim
ctest --test-dir build/release --output-on-failure -R '^context_kernel_abi$'
```

The full Release run passed all 14,048 CTest cases. The ABI host and the
CLI acceptance replay also passed with AddressSanitizer.

## Case 1b — two live invocations of one fork child

At `691861c9`, two instances of the same `fork ... join_none` child call one
VM `automatic` task. Each has its own generated return token and private
caller and task locals. The parent forks at 0 and 1 ns. At 3 ns the observer
overwrites the original input and releases the **second** call. The first
remains asleep until a different edge at 4 ns. The parent leaves `wait fork`
only after both children have returned. This uses the existing service 22 v1
and the kernel process allocated by the fork. [Test circuit](../../tests/cli/p4_waiting_task_fork.sv)

| Observation | Generated entries for the child row, cumulative | Completed children | Parent passed `wait fork` | Four-state `q` |
| --- | ---: | ---: | --- | --- |
| 3 ns, before the first edge | 2 | 0 | No | `00111001` |
| 4 ns, after the second child returned | 3 | 1 | No | `01zx1010` |
| 5 ns, after the first child returned | 4 | 2 | Yes | `10xz0101` |

Each returning task issues a full-width NBA. Its generated caller first
reads the old value in Active and then issues an overlapping low-nibble NBA.
Both invocations retain their own X/Z input across the wait. VM, native and
native with tier checking agree on the traces and all scheduling, process,
slot, wait, NBA and termination counters in both state modes. The full run
records two edge subscriptions, 13 wakeups and four NBA issues and applications.
The fork-child row interpreted 64 SIR instructions in the old native build
and 30 in the new one. The latter are the two VM task invocations. The
generated caller executed four times, and comparison mode checked four
segments. A control that also reads a captured parent local took the VM
path at all three observation points. These are functional checks and
instruction counts. [Baseline](../measurements/2026-11-30/p4-fork-wait-reference.json) · [Mixed execution](../measurements/2026-11-30/p4-fork-wait-mixed.json)

Reproduce on the Release build with the following command. Each of the 36
conditions also runs once without diagnostics.

```sh
python3 tests/cli/check_p4_fork_wait.py build/release/src/driver/kirimasim
```

Release passed 14,048/14,048 CTest cases. AddressSanitizer and
UndefinedBehaviorSanitizer each passed the 36-condition replay. Both
captures used an Apple M5 Max, macOS 27.2.1, AppleClang 21.0.0.21000334
and the Release preset. Load averages (1/5/15 min) were
17.81/15.55/23.97 before and after the baseline capture and
17.81/15.55/23.97 to 16.78/15.38/23.85 for the mixed capture.

## Case 1c — cancellation while suspended

On the same Release build (`691861c9`), a parent cancels eight consecutive
fork children while they are inside a VM task called from generated C++.
The test crosses two cancellation forms (named `disable group` and
`disable fork`) with two waits (a slot edge and a fixed delay), twice each.
After every cancellation the parent pulses the slot and lets the original
delay deadline pass. An independent caller waiting in the same task at the
first edge must survive. [Test circuit](../../tests/context/model/cancel_waiting_task.sv)

At 59 ns, nine task invocations had started. Only the independent caller
resumed and issued its NBA. The cancelled children entered generated code
eight times in total and never ran their return segments. The survivor
entered generated code twice. Its NBA produced `10xz0101` in four-state
mode and `10000101` in two-state mode. VM, native and native with
`--tier-check` agreed on the trace and tier-neutral counters in both modes.
All 11 process records finished, with at most three kept at once. A separate
ABI-host test binds a disposer to the fork-child descriptor. In execution
and check modes it observes one disposal per round **before shutdown**,
eight disposals in total and an empty wait list after the final round.
[CLI replay data](../measurements/2026-11-30/p4-cancel-wait.json) · [ABI-host check](../../tests/context/kernel_waiting_task_check.cpp)

```sh
python3 tests/cli/check_p4_cancel_wait.py build/release/src/driver/kirimasim
ctest --test-dir build/release --output-on-failure -R '^context_kernel_abi$'
```

## Ordinary bodies that wait in generated code

The rules were approved in `3992ace5` and implemented in `9232eedf` ([code generation](../spec/CODEGEN_SPEC.md),
“Ordinary bodies that wait in generated code”; [RUNTIME_ABI 4.3](../spec/RUNTIME_ABI.md#43-resume-functions-and-frames)).
An `initial`, a top-level `always` or a fork branch runs in generated C++
when every cycle of its control flow passes through a constant delay or one
fixed slot event. The body registers the wait through the base table, stores
one plus its continuation block and returns. The host records that block as
the resume position and later resumes the same activation. Branches take the
interrupt checkpoint, as tier 1 does.

The baseline came first. The Release build of `4f29ce63` was copied before
any change, and each input was saved once as form-1 SIR for every run. The
replay test has five candidates: a delay loop in an `initial` holding an X/Z
local, `always #2`, an edge loop in an `initial`, an `always @(posedge)`
followed by `#0`, and a change wait on a vector. Before the change all five
stayed on the VM, and the 12 behaviour comparisons (both state modes, an
early and a full stop, three paths) already agreed. After the change they
still agree, and all 30 generated-entry checks pass. Each candidate enters
generated code before and after its waits in separate normal and comparison
runs, and runs no VM instruction in native mode. At 2 ns the overlapping
NBAs from one process and from two processes give `0z1x0000`. The `#0`
continuations run in Inactive (four Inactive events). The X/Z local held
across a wait gives `diff=01xx0101`. [Test circuit](../../tests/cli/p4_process_wait.sv)

A control circuit keeps a named event, an `iff` guard, two items, a variable
delay, a level wait and a cycle without a wait on the VM, with the same
markers on all paths. Front turns `#(1'bx)` into zero steps, so that body is
generated. Two generated fork branches are cancelled by `disable fork` while
they wait: each enters generated code once and never resumes. A generated
program `initial` ends the run at 16 ns, as on the VM. A delay past the
largest time reports the VM's design error at the same line and time on
every path. The ABI-host check rejects a token outside the body and a block
that no wait continues to, before time advances, with one disposal. With two
Contexts, killing one waiting process leaves the other to complete.
[Controls](../../tests/cli/p4_process_wait_controls.sv) · [ABI-host check](../../tests/context/kernel_waiting_task_check.cpp)

The 1a–1c replays pass unchanged. On the fixed inputs, results and
tier-independent counters equal the earlier build on all three paths in both
state modes. Counts are for the bench counts and native runs:

| Input | VM instructions before | after | Generated entries | Not generated, with reason |
| --- | ---: | ---: | ---: | --- |
| `proc_wait` | 302,353,882 | 107,668,122 | 24,335,768 | 64 `wait.named` loops (outside the slice); the event source, `instruction trigger` |
| `comb_chain` | 96,000,027 | 96,000,027 | 8 (islands) | its `initial`, `instruction syscall` (`$value$plusargs`, `$display`, `$finish`) |
| `fork_join` (control) | 156,000,026 | 116,000,026 | 8,000,000 | one branch, `instruction trigger`; parent and others wait for named events or forks |
| `func_call` (control) | 186,000,022 | 186,000,022 | 0 | no waits |

Warm timing alternated both builds over five rounds with their own caches;
the value is median T(N) − median T(1) in seconds. The 1-minute load was
4.25 at the start and 1.97 at the end, on 18 logical CPUs.

| Input | VM, 4 / 2 state | native before, 4 / 2 | native after, 4 / 2 |
| --- | --- | --- | --- |
| `proc_wait` | 2.734 → 2.727 / 2.731 → 2.754 | 2.730 / 2.739 | 2.341 / 2.334 (0.858× / 0.852×) |
| `comb_chain` | 1.937 → 1.921 / 1.936 → 1.918 | 0.731 / 0.726 | 0.723 / 0.718 |
| `fork_join` | 2.753 → 2.740 / 2.758 → 2.742 | 2.748 / 2.772 | 2.661 / 2.659 (0.968× / 0.960×) |
| `func_call` | 2.257 → 2.283 / 2.316 → 2.305 | 2.264 / 2.284 | 2.291 / 2.317 |

Each wake still passes through the scheduler, so `proc_wait` gains about
14%. `comb_chain` needs a tier choice per wait segment before its loop can
run in generated code. [Reference](../measurements/2026-11-30/p4-process-wait-reference.json) ·
[After the change](../measurements/2026-11-30/p4-process-wait-mixed.json) ·
[Fixed inputs](../measurements/2026-11-30/p4-process-wait-benches.json)

```sh
python3 tests/cli/check_p4_process_wait.py build/release/src/driver/kirimasim
python3 tests/cli/check_p4_process_wait.py <earlier build> --reference-only
```

Apple M5 Max, arm64, macOS 27.2.1, AppleClang 21.0.0.21000334, Release.

## Entries of a body that waits on different tiers

The rules were approved in `85931baa` and implemented in `d7700a67`
([code generation](../spec/CODEGEN_SPEC.md), “Ordinary bodies that wait in generated code”, entries;
[RUNTIME_ABI 4.3](../spec/RUNTIME_ABI.md#43-resume-functions-and-frames)). The tier is now chosen per
entry: the body's entry and each wait's continuation. An entry runs the
segment of blocks it reaches without passing a wait. A segment that reaches
a system task, a named-event trigger, a function call, a cycle without a
wait or a wait the generated code cannot register runs on the VM; the others
are generated. Temporaries never cross a wait (SIR_SPEC 5.1), so the tiers
hand over only the frame and the resume block. Scope markers, `disable`,
`disable fork`, fork, `wait.fork` and task calls still keep the whole
process on the VM. `--report-tier` lists the entries kept on the VM, with
their first block and reason, in `vm_segments`.

The replay covers ten bodies on the VM, natively and natively with
`--tier-check` in both state modes: an `initial` whose entry (a plusarg
read) and exit (a report) stay on the VM while its loop is generated, with
an X/Z local handed across each change of tier; an `always` whose delay is
registered on the VM and continues in generated code, and whose edge wait is
registered in generated code and continues on the VM; a named-event wait and
its continuation; a trigger; a function call; a loop without a wait; wide
temporaries in generated segments next to a string one in a VM segment; and
two fork branches cancelled by `disable fork` while they wait after a VM
segment. Output and tier-independent counters equal the VM's, and every
process enters generated code and the VM exactly as often as its entries
predict. [Test circuit](../../tests/cli/p4_wait_segments.sv) · [Replay](../../tests/cli/check_p4_wait_segments.py)

Other tests named a whole design where they meant one process: an `initial`
whose entry is a lone delay now runs that entry in generated code. Eleven
assertions were aimed at their own process in `594de157`; three counts of
generated bodies grew by that entry. Five new mutants and the two earlier
ones that follow the changed code are caught. The 1a–1c and earlier pillar 1
replays pass unchanged.

On the fixed inputs, results and tier-independent counters equal the
earlier build on all three paths in both state modes. Native runs with the
bench counts:

| Input | VM instructions before → after | Generated entries before → after | Kept on the VM (reason) |
| --- | ---: | ---: | --- |
| `comb_chain` | 96,000,027 → 27 | 8 → 3,000,008 | its `initial`'s entry and exit (`instruction syscall`) |
| `fork_join` | 116,000,026 → 112,000,026 | 8,000,000 → 12,000,000 | one branch's trigger segment (`instruction trigger`) |
| `proc_wait` | 107,668,122 → 107,668,120 | 24,335,768 → 24,335,769 | the trigger segment; the 64 `wait.named` loops end every segment at a wait the generated code does not register |
| `func_call` (control) | 186,000,022 → 186,000,022 | 0 → 0 | no waits |

Warm timing alternated both builds over five rounds with their own caches;
the value is median T(N) − median T(1) in seconds. The 1-minute load was
3.15 at the start and 3.26 at the end, on 18 logical CPUs.

| Input | Native before, 4 / 2 | Native after, 4 / 2 |
| --- | --- | --- |
| `comb_chain` | 0.725 / 0.729 | 0.474 / 0.474 (0.654× / 0.650×) |
| `fork_join` | 2.683 / 2.697 | 2.640 / 2.653 (0.984× / 0.984×) |
| `proc_wait` | 2.339 / 2.342 | 2.342 / 2.331 |
| `func_call` | 2.354 / 2.353 | 2.297 / 2.319 (no generated code; noise) |

VM times changed by less than 1%, except `func_call` in four-state mode
(−2.3%), whose path the change does not touch. [Fixed inputs](../measurements/2026-12-01/p4-wait-segments-benches.json)

```sh
python3 tests/cli/check_p4_wait_segments.py build/release/src/driver/kirimasim
```

Apple M5 Max, arm64, macOS 27.2.1, AppleClang 21.0.0.21000334, Release.
