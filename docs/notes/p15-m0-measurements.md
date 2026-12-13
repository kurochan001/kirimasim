# P15 M0 measurements

[日本語](p15-m0-measurements.ja.md)

The [P15 plan](p15-fewer-events-plan.md) calls for the four censuses
agreed on November 29 and the dynamic split of generated-body instructions.
The censuses use the two-state native diagnostic build at `5e41c1d1`.
The generated-body measurements use the P4 release source at `407bc84e`.
[Counts, inputs, compiler flags and receipts](../measurements/2026-12-11/p15-m0.json)

## The four censuses

| Workload | Closed slots | Candidate evaluations in closed slots | Evaluations at density ≥80% | Evaluations of pure members | Eligible pure-copy evaluations | Eligible pure-copy writes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Ibex | 0 / 866,397 | 0.000% | 5.515% | 75.763% | 11.955% | 3.659% |
| CVA6 synthesis view | 1,051,804 / 2,103,611 | 0.133% | 15.476% | 79.600% | 9.747% | 4.589% |
| Fixed daily set, 24 successful two-state runs | 6,410,000 / 7,320,004 | 96.381% | 54.721% | 69.976% | 0.000% | — |

For the census runs, the diagnostic and original builds agree on the exit
status, standard output and every counter. Ibex and CVA6 run one iteration
of CoreMark, with matching CRCs and final cycles 433,198 and 1,051,805.
The two-state run of `fourstate_arith` exits with code 1 and its four-state
control completes. The Ibex clock gate is the first operation outside the
candidate region in 866,396 slots. Ibex reaches the reviewed C3 threshold
of 10% of evaluations or writes through its evaluation share.
[The census definitions](p4-onward-review-2026-11-29.md#rules)

## Generated-body instructions

Rebuild each generated module with the same compiler and options, adding
line tables. Compare its machine instructions with the ordinary module,
normalizing the linker's relocations. Instrument each basic block with a
counter and weight the original instructions by its measured execution count.
The ordinary and instrumented runs produce identical standard output and
logical counters across Ibex, CVA6 and the fixed 25. Fourteen of the fixed
25 execute generated code. `fourstate_arith` is measured in four-state mode.
These counts cover generated module bodies. Calls into the kernel count
as instructions in the body, and instructions in the callee are outside
the count.

| Workload | Dynamic instructions | Attributed slot access | Attributed value operations | Control transfers separated from ambiguous buckets | Instructions still ambiguous |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 21,485,356,163 | 5,466,250,807 | 592,200,198 | 1,725,488,341 | 5,742,803,380 |
| CVA6 | 3,235,575,359 | 836,145,686 | 168,352,723 | 169,883,117 | 622,782,022 |

The table counts address preparation in slot access when its source is
identifiable. Work with mixed source statements or missing line
attribution is still unresolved after counting the branch and call
opcodes in those buckets. The values for slot access and value operations
are the attributed portions. Each of the 27 cases has its own counts in the record.

<a id="second-pass"></a>

## Rechecking the generated bodies on December 14

The [new counts](../measurements/2026-12-14/p15-m0-attribution.json) use the same P4 executions. We checked the instrumented assembly and block counts against the December 11 hashes for all 16 modules and 42,007 blocks. Replaying the classification twice reproduced the previous totals for all 27 cases and gave identical new counts. Only the two ambiguous groups were subdivided. Branches and calls already counted as control transfers kept that classification.

| Workload | Slot access | Value operations | Other identified work | Unclassified |
| --- | ---: | ---: | ---: | ---: |
| Ibex | 5,899,244,560 | 2,195,959,041 | 13,318,817,241 | 71,335,321 (0.33%) |
| CVA6 | 862,351,234 | 182,781,839 | 2,184,006,168 | 6,436,118 (0.20%) |

**Slot access accounts for more instructions than value operations on both CPUs.** The ordering holds even if all the remaining unclassified instructions go to value operations. These shares count instructions executed in the generated module. They do not measure elapsed time or include the work inside kernel calls.

### Rules for the second pass

- Count the instructions in each original arm64 block with its recorded execution count. Use the innermost source location, including locations in `w4ops.h`, and the column when a generated line contains several operations. For example, the write and the subsequent end check often share one line. Preparing the end check alone accounted for 1,026,970,944 Ibex instructions and 137,542,140 CVA6 instructions in the previously ambiguous groups.
- Identify arguments and service calls from the register moves and loads leading to the call. We checked the offsets in the [P4 kernel API](https://github.com/kurochan001/kirimasim/blob/407bc84e/src/kernel/include/kirimasim/kernel/abi.h) with `offsetof`. Write, NBA issue, end check and direct read were at 56, 64, 112 and 128 bytes. For calls without a usable source location, require the two dependent pointer loads, the argument setup and the indirect call through the loaded register in the same block to assign a specific service.
- Add reads for the unchanged-value check, reads through the returned slot pointer and argument setup for direct reads and writes to slot access. Add value helpers, index selection and the shifts, masks and tests used to prepare a field write to value operations. The JSON lists the exact keys under `role_keys`.
- Other work includes call frames, stack guards, return status, scheduling, conversions, counter updates, comparisons for unchanged writes and helper-call setup. Keep an instruction unclassified when the evidence does not establish its role. The record gives the remaining counts by opcode. Attribution from optimized code remains an estimate.
