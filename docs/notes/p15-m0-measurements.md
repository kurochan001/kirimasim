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
are the attributed portions. The final split requires resolving those
instructions. Each of the 27 cases has its own counts in the record.
