# Direct marks for wide signals and arrays — proposal and result

[日本語](wide-slot-marks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Status: **approved on 2026-12-26**. The maintainer asked for this order of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It follows [level functions](level-functions-proposal.md) and [locals, loops and wide values](native-body-locals-proposal.md), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** a level function stored a signal of at most 64 bits by itself and marked the members that read it. A wider signal or an array element went through the general write path of the kernel, which looks at every wait on the signal.
- **Now:** the kernel keeps a table of the members that read each word of such a signal. When only level functions of the running island read it, the kernel stores the value and marks them at once.
- **Gain:** CVA6 takes 26.8% fewer host instructions per cycle in four-state mode and 27.8% fewer in two-state mode, and Ibex 3.9% and 4.1% fewer. Output, order and every logical counter are the same.
- **Cost:** no measured design became slower. The generated code and its interface do not change.

## 1. What it cost before

On CVA6 the level functions wrote 346 wide values or array elements per cycle that changed something. Each took about 870 host instructions in the kernel. For 299 of these writes nothing outside the island waited for the signal or looked at it.

```mermaid
flowchart LR
    store["A level function<br/>writes a wide value"] --> only{"Do only level functions<br/>of this island read it,<br/>with nothing queued?"}
    only -->|"yes (new)"| table["Store the words that change<br/>and mark their readers<br/>from the table"]
    only -->|no| general["General write path:<br/>every wait, monitor,<br/>waveform and VPI callback"]
```

## 2. The rule

The [rule for direct stores](../spec/CODEGEN_SPEC.md#level-functions-in-a-static-island-p15-m1) had three conditions: one element of at most 64 bits, an empty Active queue, and no reader outside the level functions of the island. The kernel may now do the same without the first condition. The other two stay, and so does everything that keeps an island on the ordinary path, such as a value held by `force`.

- **The table.** At the start the kernel sorts the registered waits of each such signal by word. A row names a range of elements, the bits that a reader waits for in that word, and the members of one function.
- **A store.** The kernel compares each word that the value covers, writes those that differ, and marks the members of the rows whose element and bits changed. In two-state mode it turns X and Z into 0 first, as before.
- **Nonblocking assignments.** The same store applies a recorded assignment to a wide register or an array, under the conditions that already hold for narrow registers.
- **Observers.** When a monitor, an event control, a waveform or a VPI application begins to look at the signal, the general path takes over from then on.

## 3. Checks

- **Random designs:** the unit test compares islands with and without level functions. It now draws signals of 8 to 179 bits with up to three elements, reads and writes of parts that cross words, and constants with unknown bits. 400,000 designs agreed in order, values and counters.
- **Matrix:** 102 cells cross nine kinds of wide destinations with three bodies, or are loops and run-time selects, each at three places in its level. Each cell runs with eight readers, on the VM, in generated code and with `--tier-check`, in both state modes.
- **Mutants:** 14 new known mistakes are each caught by the random designs.

## 4. Measurements

Host instructions per simulated cycle in native execution, on top of [parts of locals](native-body-locals-proposal.md#parts-of-locals). Ibex runs 443,198 cycles of CoreMark, and CVA6 is measured from cycle 1,000 to 3,000.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 4 | 1,158,114 | 848,273 | −26.8% |
| CVA6 | 2 | 1,201,818 | 867,150 | −27.8% |
| Ibex | 4 | 96,891 | 93,150 | −3.9% |
| Ibex | 2 | 90,154 | 86,435 | −4.1% |

The 28 daily circuits change by −6.9% in the geometric mean. Five gain: `large_hierarchy` −49.6%, `stream_pipeline` −47.9%, `nba_shift` −37.4%, `event_fanout` −9.7% and `bus_fabric` −8.2%. All five keep registers or nets in arrays. The others stay within 0.2%.

## Next

- **Functions with wide arguments or loops.** Processes that call them hold most of what CVA6 still runs on the VM. Done the same day: [functions](native-functions-proposal.md).
- **Clocks that are bits of a wide signal.** Their flip-flops stay on the ordinary path. Neither processor has one.

## Questions

1. **The kernel finds the readers, not the generated code.** *Recommended:* yes. The generated code stays as small as it is, and existing modules gain without a new build.
2. **The same conditions as for narrow signals.** *Recommended:* yes. One rule decides for both, so an observer added to it covers both.
