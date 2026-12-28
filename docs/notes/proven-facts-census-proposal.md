# Proposal: count what a proof can tell the simulator (does formal verification pay for speed?)

[日本語](proven-facts-census-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-28. Base `463ff9f6`. Status: **approved on 2026-12-28, with all four decisions as recommended** ([section 10](#10-what-was-decided)). The count has not started. This note continues [why two-state runs are slower than Verilator](two-state-verilator-gap.md). Like the [four censuses of regions](p4-region-censuses-proposal.md), it only counts. It changes nothing under `docs/spec/`, in `CLAUDE.md` or in `src/`.

## Summary

- **The question.** Formal verification can prove facts about a design before it runs, such as "this signal is always 0" or "these two signals are always equal". Do simulations become faster when such facts are used to optimize?
- **On Ibex, a first measurement expects little on today's event path.** Changes of signals that only a proof can save are 1.9% of all changes with CoreMark. Tidying the structure, which needs no proof, saves 7.4%.
- **Apparent feedback loops needed no proof.** Seen signal by signal, Ibex has no combinational loop at all.
- **With a fixed order of evaluation, there may be a gain.** With the proven facts put in, the word-level operations fall by 16%. This holds when the test bench ties the debug and interrupt inputs to constants. With free inputs it is 0.6%.
- **The proposal.** Make the same count on CVA6 and XuanTie E902, and decide with the thresholds of section 5 whether to go on or to stop. Ibex alone does not decide, because a larger design may keep more functions that a run never uses (a guess).

## 1. Kinds of facts, and what each can save

| What is proven | Saved on today's event path | Saved with a fixed order |
| --- | --- | --- |
| A signal is always constant | Almost nothing: a signal that does not change wakes no reader | The logic that makes the signal, at every edge |
| Two signals are always equal | One evaluation, one store and the notices to its readers | One evaluation |
| A feedback loop is only apparent | Repeated evaluation of the members of the loop | A condition for putting the logic in a fixed order |
| No X or Z arrives | Not counted here. The difference of `--state=2` is the limit, and it is [less than 5% on most circuits](two-state-verilator-gap.md#summary) | The same |

Constants do not help today's path, however many there are. The count therefore keeps three things apart: the number of facts, their weight in a run, and the number of operations in a fixed order.

## 2. Definitions

- **Signal.** A net or variable with a name in the source. Names that port connections make for the same signal count once.
- **Input condition.** "Free" lets every input except the clock, the reset and `test_en_i` take any value. "Tied" gives an input its constant where the test bench connects a constant to the port.
- **Three layers.** Facts are sorted by the work they need. A fact found in one layer is not counted again in a later one.

| Layer | Method | Prover |
| --- | --- | --- |
| A. Structure | Propagate constants, share equal operations, remove logic that nobody reads | Not needed |
| B. Combinational proof | Take any value of the registers, and decide with SAT whether signals are equal | Needed |
| C. Sequential proof | Prove by induction from the state after reset | Needed |

Only what B and C add is a reason to bring formal verification in for speed.

## 3. A first measurement on Ibex

### 3.1 Setup

| Item | Content |
| --- | --- |
| Design | The RTL and parameters of `ibex_coremark` in [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) `4dcde25` |
| Proof | Yosys 0.72 (the YoWASP build) and the ABC inside it. `ifraig` is layer B, and `scorr` (induction over one step) is layer C |
| Check | Icarus Verilog 12.0, running the original RTL in four states |
| Clock gate | The gated clock becomes an enable of the flip-flops |
| Initial values | The reset value for a register with a reset, any value for one without |
| Host | Virtual machine with 2 CPUs, Intel Xeon 2.1 GHz, Ubuntu 24.04.5 |

The prover took less than 6 seconds under each condition.

### 3.2 Number of signals

Of 433 signals (93 registers, 340 combinational), these can be saved. Signals that were constants or other names from the start are not included.

| Layer | Free inputs | Tied inputs |
| --- | ---: | ---: |
| A. Structure | 54 | 80 |
| B. Added by the combinational proof | 6 | 6 |
| C. Added by the sequential proof | 0 | 40 |
| Signals left | 373 | 307 |

Most of the 40 in layer C follow from the fact that no debug request arrives. Examples are `debug_mode` (always 0), `dcsr_q` (keeps its reset value), and `pc_id` with `exception_pc` (always equal).

### 3.3 Weight in a run

The share of all changes of signals, over the first 400,000 cycles of CoreMark, with tied inputs.

| Saved by | Constants | Equal signals |
| --- | ---: | ---: |
| A. Structure | 0% | 7.4% |
| B. Combinational proof | 0% | 0.35% |
| C. Sequential proof | 0% | 1.55% |

These are shares of changes, not of instructions or time.

### 3.4 Number of word-level operations

The facts were put into the circuit, the same tidying ran again, and the combinational operation cells were counted.

| Circuit | Free inputs | Tied inputs |
| --- | ---: | ---: |
| A. Structure only | 1,243 | 1,108 |
| With the facts of B | 1,235 (−0.6%) | 1,100 (−0.7%) |
| With the facts of C as well | No further facts | 931 (−16.0%) |

Counted in single-bit AND gates, layer B alone saves 13 to 14%. In words it is less than 1%. kirimasim computes in words, so **a saving in bits must not be used to estimate the gain.**

The [expected result](two-state-verilator-gap.md#52-the-step-that-closes-the-gap-a-fixed-order-for-a-closed-region) of the fixed order on Ibex is about 13,000 instructions per cycle, 4,400 to 5,600 of them in the function of the region. If the cost follows the number of operations, 16% is 700 to 900 instructions, or 5 to 7% of the whole (an estimate).

### 3.5 Are the facts true?

The 47 facts that B and C gave with tied inputs were checked in every cycle while the original RTL ran.

| Run | Cycles | Violations |
| --- | ---: | ---: |
| The start of CoreMark | 400,000 | 0 |
| Random instructions, 8 seeds (one of them went to sleep early) | 20,000 each | 0 |
| A second reset in the middle | 20,000 | 0 |
| A broken assumption: debug requests arrive | 20,000 | Found on 14 of the 47 facts |

The last row shows that the checker finds violations, and that the facts fall when their assumption does.

### 3.6 What else the first measurement showed

- **A light analysis without SAT does not replace the proof.** A fixed point over 0, 1 and unknown, started from the reset state, found none of the constants that layer C added. It cannot follow correlations, such as "the address of the CSR matches and does not match".
- **Replacing a signal by an equal one can make a combinational loop.** When the signal that stays was picked in the order of names, two loops appeared. When it was the one with the shallower logic, there were none.

## 4. What is counted

The designs are Ibex (measured again), the synthesis view of CVA6, and XuanTie E902. Small circuits with known answers check the tools.

| Count | Content | Output |
| --- | --- | --- |
| 1. Number of facts | The table of 3.2, for both input conditions, with the number of candidates whose proof was cut off | Per signal: the layer, the kind and the signal that stands for it |
| 2. Weight in a run | Map the facts to SIR processes, and weigh them with the evaluation counts of `--report-tier`. This counts evaluations of processes instead of changes of signals | Per process: the number of evaluations, and whether they can be saved |
| 3. Number of operations | The table of 3.4 | Word-level operations per layer |
| 4. Feedback loops | The loops that are left when processes are split by output. Only for these, a proof whether the loop is only apparent | Per loop: its members and the verdict |
| 5. Cost of the proof | Time and memory of the proof, with a limit of 10 minutes and 4 GB per design | Also whether a limit was reached |

**Checks.** The small circuits contain one each of: a signal that is always 0, two equal registers, two registers that are not equal, a register without a reset, a clock gate, an apparent loop and a real loop. Every fact is checked against a run, as in 3.5. A single violation makes the results of that design unusable.

## 5. Reading the results

The thresholds were approved on 2026-12-28.

| Use | Go on | Stop | In between |
| --- | --- | --- | --- |
| Today's event path | B and C save at least 10% of the evaluations on CVA6 or on E902 | Less than 3% on all three designs | Record it, and look again after the fixed order |
| Fixed order | With tied inputs, B and C save at least 15% of the operations on two of the three designs or more | Less than 5% on two or more | Measure with a prototype of the fixed order, then decide |
| Proof of feedback loops | Loops are left after the split by output, and can be proven to be only apparent | None is left, or none can be proven | None |

- **10% and 3%** are the values that the [censuses of regions](p4-region-censuses-proposal.md) use for C3. Ibex has 1.9% (of the changes of signals), which is on the side of "stop".
- **15%** is 5 to 6% of the whole on Ibex, with the assumption of 3.4. This was taken as the least that pays for the upkeep of a prover and a cache.
- **"Go on" does not approve an implementation.** It is the condition for writing the next proposal.

## 6. What an implementation would have to respect

This count does not decide these points, but a later proposal starts from them.

- **Only complete proofs are used.** A bounded check (BMC) without a counterexample is not a fact.
- **Not before reset.** The facts of layer C do not hold until the first reset has ended.
- **Four states need a proof of their own.** The proof here uses a two-state model. Two signals that it calls equal may differ when a value is X. The runs of 3.5 showed no difference from X, but that is not a proof.
- **With writes by `force`, VPI or DPI-C, the usual path is taken**, because values then change from outside the assumptions.
- **Signals in a waveform, a monitor or coverage stay** in a form that gives their value back.
- **Nobody waits for a proof.** The first run goes as usual. Proven facts are stored under a digest of the design and the input condition, and the next compilation uses them.

## 7. Tools

A was chosen on 2026-12-28.

| | A. External tools | B. A checker of the series |
| --- | --- | --- |
| Content | Yosys (ISC) and ABC run as separate programs | The k-induction of kirimasim-formal-native (experimental) gets a search that finds and narrows candidates for equal signals |
| For | It worked in the first measurement and can start at once | It uses slang and Z3 as they are, and is easier to extend to four states |
| Against | It reads the RTL in another way than kirimasim, so the facts must be mapped to SIR | Today it proves properties that are given to it. Its README shows no search for many candidates. More has to be built |

With A, no source of either tool is taken in, and neither becomes a dependency of kirimasim or a part of its releases. The scripts for conversion and counting go in `tools/census/`, the results in `docs/measurements/<date>/`. B is looked at only if a gain is found.

## 8. Work

1. The scripts for conversion, proof, checking and counting, tested with the small circuits.
2. Ibex again, to confirm the values of section 3.
3. The counts on CVA6 and XuanTie E902.
4. The measurement files, and a note that reads them against section 5.

After 1 and 2, the work stops and reports.

## 9. Not confirmed

| Item | How to find out |
| --- | --- |
| Whether Yosys reads CVA6 and E902. For SystemVerilog, the plan is the slang inside Yosys (`read_slang`) | At the start of step 3, try only to read them |
| Whether the proof of a design as large as CVA6 stays within the limits of time and memory | Count 5. If it does not, split by module |
| How far the share of evaluations differs from the share of changes of signals | Count 2 on Ibex, compared with 3.3 |
| Whether the shares are the same in the other 730,000 or so cycles of CoreMark | Run it to the end in step 2 |
| Whether the number of operations in Yosys stands for the instructions of the generated code | Put the facts into a saved SIR, and measure the instructions of a native run |

## 10. What was decided

The maintainer decided on 2026-12-28:

1. **The count is made.** Steps 1 to 3 of the [suggested order](two-state-verilator-gap.md#6-suggested-order) come first, and the count goes together with step 4, the count of closed regions, because both look at the same designs under the same conditions.
2. **The tools are A of section 7.** This includes installing Yosys and ABC where the measurement runs.
3. **The thresholds are those of section 5.**
4. **Tidying the structure (layer A) is looked at first, apart from this count.** On today's path of Ibex it saves more than the proof does, and it needs no prover. It overlaps with C3 of P15, one place for equal signals, which is [still open](p15-exit.md#what-stays-open).

This does not approve steps 1 to 4 of the suggested order themselves. Each is decided on its own. Tidying the structure also starts with a proposal of its own.
