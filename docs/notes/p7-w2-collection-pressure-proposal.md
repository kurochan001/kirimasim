# P7 W2: collecting at safe points only when the heap has grown — proposal

[日本語](p7-w2-collection-pressure-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `8bfd7a47`. Status: **approved on 2026-12-12**, all three questions (a); the amendments below are in RUNTIME_ABI, UNSPECIFIED_BEHAVIOR and CLI.md. Item W2 of the [baseline note](p7-uvm-baseline.md), approved on 2026-12-12 as the second of five. This note gives the rule, the amendments of RUNTIME_ABI, UNSPECIFIED_BEHAVIOR and CLI.md that carry it, and the tests.

## What happens now

- **Every safe point collects.** The scheduler calls the VM's safe-point hook after an outer region drains and after the time slot's NBA arena is cleared (RUNTIME_ABI 6, "Container implementation status"). `Interpreter::collectSafePoint` then calls `collectRoots`, which:
  - publishes the complete typed roots;
  - collects the event registry;
  - traces the heap and the strings unless the roots and both stores are unchanged since the last trace.
- **The pressure test exists but is not used there.** `Heap::underPressure` (the entries allocated since the last collection reach twice the survivors, and at least 1024) and `Strings::underPressure` (twice the live objects or bytes, at least 256 objects or 64 KiB) are checked only on the instruction-boundary path, `collectAtInstruction`, under the transient-value amendment.
- **The cost.** In the baseline (F4), every safe point of `spi_avip` collected: 9,982 times in `SpiSimpleFd64BitsTest`, 0.56 s of its 1.10 s of simulation, and two thirds to four fifths of what each transfer adds.

## The experiment

A scratch build of `8d627413`, not committed, returned from the hook before `collectRoots` unless the heap or the strings were under pressure. The event registry was left to the collection it already has before physical growth. W1's tool timed it against the same code unchanged, in one series, alternating, five runs of each condition. This was on the cloud host, and the series is labelled exploratory: the load reached 1.01 on 2 logical CPUs. [Record](../measurements/2026-12-12/p7-w2-pressure/summary.md); in it, B's version line names the commit the build tree was configured at, while its code is `8d627413`'s with the change.

| From source | Now (s) | Under pressure only (s) | Ratio |
| --- | --- | --- | --- |
| `SpiBaseTest` | 2.41 | 2.30 | 0.955 |
| `SpiSimpleFd8BitsTest` | 2.52 | 2.27 | 0.900 |
| `SpiSimpleFd16BitsTest` | 2.58 | 2.27 | 0.882 |
| `SpiSimpleFd32BitsTest` | 2.72 | 2.28 | 0.838 |
| `SpiSimpleFd64BitsTest` | 2.92 | 2.27 | 0.778 |

- **Speed.** The time per transfer fell from 22 to 102 ms to within the noise of zero (−3 to −7 ms): what each transfer added was the collections.
- **Output and memory.** Every run of both builds ended as the manifest expects, with the same standard output test by test. The median peak RSS rose by 1.7 MiB, from 489 to 491 MiB.
- **The unit tests.** The same scratch change fails 38 of the 1,185 tests of `kirimasim_unit_tests` ([list](../measurements/2026-12-12/p7-w2-pressure/unit-tests.json)); the 22 of `kirimasim_class_vm_execution_tests` pass. The failing tests check that the roots published at a safe point are right: a value survives while a frame, a pending NBA, a reference or a retained activation holds it, and is reclaimed at the next safe point once nothing does. By suite:

| Suite | Failing tests |
| --- | --- |
| `VmContainer` | 10 |
| `VmEvent` | 9 |
| `VmEventGc` | 8 |
| `StructEvent` | 5 |
| `Activation` | 2 |
| `StructArrayMember`, `VmActivation`, `VmNbaEvent`, `VmNbaOrigin` | 1 each |

  With collection under pressure only, these small designs never reach the threshold, so the reclamation they expect does not happen. Nothing they check is wrong; they need collections to happen in order to check them.

## What can observe when collection happens

- **Not observable.** Object identity, the numbers that `%p` prints, the order of class keys and the numbers of events and chandles do not depend on when objects are reclaimed:
  - `object.id` is a Context-wide counter that is never reused ([class runtime](class-runtime-proposal.md), 8);
  - `%p` counts the objects of each class in creation order (SYSTEM_TASKS);
  - class keys are ordered by creation (UNSPECIFIED_BEHAVIOR J8);
  - reused table entries are checked by generation (RUNTIME_ABI 6).
- **No counters.** `--stats=json` has no collection counts (J1 is left for later), and PerfCount counts no collection.
- **`weak_reference`.** `get()` returns null once its object is reclaimed (8.30, J6). This is the one language construct that can see the time of a collection. `front` does not lower `std::weak_reference` yet, so no source design can see it today.
- **Memory.** Under pressure only, the heap may reach twice its live entries plus the minimum before a collection. A design close to the memory of the machine runs out sooner, with resource_limit (exit code 6).

## The rule

- **Collect under pressure.** At the scheduler's safe points, the VM collects only when the heap or the strings are under pressure, by the same measure the instruction-boundary path uses.
- **Deterministic.** The measure counts entries and bytes, not time, so the same input collects at the same points on every run and host.
- **Events.** The event registry is collected with them, and before physical growth as now.
- **Already in the specification.** RUNTIME_ABI 6 already requires that "allocation pressure and thresholds are deterministic and proportional to the previous live set", and that a bounded live set in a zero-time loop does not grow with the iterations. This rule applies the same measure at the safe points.
- **A second mode.** `--collect=every-safe-point` keeps today's behaviour. It is for the tests above, and for anyone looking for a missing root.

The one place that implements it is `Interpreter::collectSafePoint`; `collectAtInstruction` already uses the same measure.

## The amendments

**RUNTIME_ABI 6, a paragraph after "Container implementation status":**

> **Collection at safe points (P7 W2, approved <date>):** at the scheduler's safe points the VM collects the container heap, the strings and the event registry when the heap or the strings are under pressure (`Heap::underPressure`, `Strings::underPressure`). The thresholds are those of the transient-value amendment: deterministic, and twice the previous live set with a fixed minimum. The event registry also collects before physical growth, as before. Under `--collect=every-safe-point` (CLI.md 2.2) the VM collects at every safe point whose roots or stores changed, as it did before this amendment. A Context records the mode it was given, and the driver gives it the option's value.

In the implementation status, the sentence "The interpreter also compares the typed root set, so dropping the last reference triggers collection without another heap write" gains "under `--collect=every-safe-point`".

**UNSPECIFIED_BEHAVIOR 6.10, a new row:**

> | J10 | When collection happens: at a safe point once the heap or the strings have grown to twice what survived the last collection, with a fixed minimum; the same input collects at the same points. `weak_reference` (J6) and memory use are the only ways to see it | `--collect=every-safe-point` | 8.29, 8.30 | P7 | approved <date> |

**CLI.md 2.2, a new row:**

> | `--collect=pressure\|every-safe-point` | When the VM collects the heap: when it has grown to twice what survived the last collection (`pressure`, the default), or at every safe point whose roots or stores changed (`every-safe-point`, slower; for tests and for finding a missing root). RUNTIME_ABI.md 6 (approved <date>) | P7 W2 |

## Tests

- **The 38 tests.** They set the mode `every-safe-point` on their Context and keep every expectation. That is a change of setup, not of an expected value; question 2 asks whether to treat it so.
- **A new test of the bound.** A design allocates unreachable containers, strings and objects across many time slots and in a zero-time loop. Under `pressure`, the live entries stay below twice the survivors plus the minimum; under both modes, the output is the same.
- **A new test of determinism.** Two runs of the same design give the same sequence of collection points, counted by a test hook on the Context. The hook is not an option.
- **The suite.** It runs in both modes once before the commit; the outputs are the same.
- **W1's tool.** Before and after on `spi_avip`, on the maintainer's host.

## Commits

1. The amendments, with `Approved-by`.
2. The mode in the Context and the driver, the rule in `Interpreter::collectSafePoint`, the setup of the 38 tests and the two new tests.
3. The before and after of `spi_avip` on the maintainer's host, with the tool.

No new dependency.

## Questions for the maintainer

1. **The trigger.**
   - (a) Pressure, by the measure the instruction-boundary path already uses (recommended: one measure for both paths, already required to be deterministic and proportional to the live set).
   - (b) Every N safe points.
   - (c) Every safe point, with root publication made incremental. The trace already skips unchanged roots; what remains is the publication itself, and making it incremental is a larger change.
2. **The 38 tests.**
   - (a) A CLI option `--collect=every-safe-point`, listed in CLI.md, whose Context setting the tests use (recommended: no hidden knob, the tests keep checking every safe point, and the option doubles as a stress mode for missing roots).
   - (b) The Context setting only, with no CLI option.
   - (c) Change their expectations, in a pull request of expected values.
3. **The event registry.**
   - (a) Collected with the heap and the strings, and before physical growth as now (recommended: as in the experiment).
   - (b) Still collected at every safe point. Its share of the cost was not measured on its own.

**Answered on 2026-12-12:** (a) to all three. Two points of "Not confirmed" were then checked: a heap allocation that fails reports resource_limit at its instruction (`Interpreter::heapStatus`) without collecting first, which RUNTIME_ABI 6 now states for both modes; and the text of 8.29 and 8.30 was not at hand, so J10 keeps the clause numbers that J1 and J6 already use and states kirimasim's rule, not the standard's.

## Implementation (2026-12-12)

- **The code.** `Context::setCollection` holds the mode and the driver sets it from `--collect`. `Interpreter::collectSafePoint` returns before `collectRoots` under `pressure` unless the heap or the strings are under pressure. The 38 tests set `every-safe-point`: the 32 that build their own Context after building it, and the 6 of `StructEvent` and `StructArrayMember` in their files' shared helper. None of their expectations changed. `VmContainer.PressureCollectionBoundsTheHeapAndRepeatsItsPoints` is the new test of the bound and of determinism, over time slots and `#0` waits.
- **The tests, on the cloud host, release preset.**
  - `kirimasim_unit_tests` passes all 1,190 tests and `kirimasim_class_vm_execution_tests` all 22.
  - The suite passes all 16,589 tests under `pressure`, and all 16,589 again under `every-safe-point`, through a wrapper that adds the option to each run.
  - The other 2,210 tests of ctest pass too.
- **`spi_avip`.** The same binary was timed in one series, under `every-safe-point` (A, through the same wrapper) and under the default (B). Every run ended as the manifest expects, and the standard output was the same test by test. The series is exploratory, as the load reached 1.07. [Record](../measurements/2026-12-12/p7-w2-implemented/summary.md).

| From source | `every-safe-point` (s) | `pressure` (s) | Ratio |
| --- | --- | --- | --- |
| `SpiBaseTest` | 2.55 | 2.45 | 0.961 |
| `SpiSimpleFd8BitsTest` | 2.79 | 2.46 | 0.882 |
| `SpiSimpleFd64BitsTest` | 3.22 | 2.63 | 0.816 |

  The time per transfer fell from 47 to 134 ms to 2 to 35 ms. The maintainer's host gives the before and after that count.

## Not confirmed

- What 8.29 and 8.30 of IEEE 1800-2023 say about when an object is reclaimed. To be read before the amendment's clause numbers are final.
- Whether a heap allocation that fails collects before it reports resource_limit. If it does not, a run that today fits in memory could run out under `pressure`.
- The native tier: the hook above is the VM's. Whether generated code collects on another path, and how often, is to be read in the implementation.
- The unit-test executables other than the two above, `kirimasim_class_front_tests` among them, under the scratch change. With the implementation, all of ctest passes (above).
- The same series on the maintainer's host, and the effect on designs that use neither the heap nor strings. Those install no hook and should not change.
