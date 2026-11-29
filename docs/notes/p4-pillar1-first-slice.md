# First implementation step for P4 suspending calls

[日本語](p4-pillar1-first-slice.ja.md) · Case 1a verified on 2026-11-30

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

Case 1b still needs concurrent calls to the same task returning in reverse
order. Case 1c still needs the language-level named disable and
`disable fork` tests on the mixed path.
