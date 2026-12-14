# P15 M3 storage and access counts in two-state mode

[日本語](summary.ja.md) · [Counts and input hashes](results.json)

2026-12-14, `b88a32a6`. We measured the current storage and kernel API
use to inform F5. A one-plane layout awaits approval. Its effect on
speed is unconfirmed.

## Capacity

Even in two-state mode, a four-state slot has an A plane for the value
and a B plane to distinguish X/Z. We counted 64-bit words in each
`Store` domain at the end of CoreMark. The B column bounds the value
bytes we could save by removing that plane. This excludes descriptors,
spare vector capacity and the rest of the process.

| CPU | Slots | Value bytes | B bytes | B in arrays | Array share of B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 901 | 1,065,064 | 532,512 | 525,072 | 98.60% |
| CVA6 | 6,092 | 1,186,280 | 592,968 | 529,488 | 89.29% |

Here an array is a slot with more than one element in storage. On both
CPUs the largest array occupies 1,048,576 bytes across A and B. Every B
bit was clear at all 31 two-state checkpoints. Values between those
checkpoints remain unconfirmed.

## Accesses

We classified each call to `slot_words`, `write` and `schedule_nba` by
the physical slot read or targeted. We subtracted one cycle from the full
run. The middle three columns cover four-state storage. The last column
covers slots already using two-state storage.

| CPU | Calls | One element, ≤64 bits | One element, >64 bits | Arrays | Two-state slots |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 690,015,722 | 675,272,020 (97.86%) | 8,649,861 (1.25%) | 3,239,507 (0.47%) | 2,854,334 (0.41%) |
| CVA6 | 2,620,400,655 | 1,360,493,461 (51.92%) | 1,204,257,632 (45.96%) | 27,413,382 (1.05%) | 28,236,180 (1.08%) |

Arrays account for most B bytes. Most calls target single elements.
Widths up to 64 bits dominate on Ibex. Wider single elements account
for 45.96% of the calls on CVA6. One `slot_words` pointer can serve
multiple word accesses. Direct accesses such as those in fused regions
bypass these calls. Neither memory traffic in bytes nor a speedup can
be inferred from these counts alone.

## Checks

- Release, native, islands on, one thread, saved SIR. Diagnostic builds
  counted words just before final procedures and kept per-Context
  counters in the three ABI functions. The regular binary stayed intact.
- We ran the fixed 25 at `+n=200` and both CPUs at 1 and 2,000 cycles.
  Two runs agreed in all 58 two- and four-state storage cases and all
  29 two-state call counts. Eleven fixed inputs had zero such calls.
- Two-state full runs ended at 433,198 cycles on Ibex and 1,051,805 on
  CVA6 with CRCs and final cycles checked. The combined diagnostic build
  also reproduced both short CPU checkpoints. Design output and the
  original counters matched the regular binary in every call-count
  comparison. We made no timing comparison.
