# P7 exit: the conditions for judging P7 complete — proposal

[日本語](p7-exit-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-15. Base `fd26ab6a`. Status: **approved on 2026-12-15**, all seven questions as recommended. The same day, at the maintainer's request, gate G12 (no open bug issue) and section 4 were added before the approval. Written at the maintainer's request of 2026-12-15, after the question of how long P7 still needs showed that no document fixes the conditions of its exit. Nothing in `docs/spec/`, `CLAUDE.md` or the code changes with this note; the amendments it needs are listed in "Approvals this proposal needs" and are made only after a person approves them.

## Why

The [roadmap](p3-p7-roadmap-revision.md) gives P7 three parts: UVM and testbench performance, the final tuning of RTL speed, and parallel execution with what the P9 and P11 plans ask of it. None of the documents says when P7 is done:

- [PERFORMANCE 2](../spec/PERFORMANCE.md#2-goals-draft) leaves "the formal P7 pass ratios" to be decided after the measurements of P5 and P6, and lists it again in section 6 as not yet written.
- The [P15 plan](p15-fewer-events-plan.md#order-and-dependencies) places its M4 "before P7's final tuning", and the [P12 plan](p12-code-coverage-plan.md) asks that its M3 to M5 be finished before that tuning. P7's end thus waits for two other phases, with no bound.
- Other plans ask things of P7 ([P8 preparation](p8-preparation.md) 7a and 7b, the [P13 plan](p13-waveform-viewer-plan.md), and the P9 and P11 plans through the roadmap), some of them in plans not yet approved.
- On 2026-12-13 the maintainer decided that P7 can close before Ibex/CoreMark reaches 1.40% of Verilator in two-state mode (`c6a56e6b`); that target goes to P15 and later phases.

## Where P7 stands (2026-12-15)

| Part | State |
| --- | --- |
| UVM work W1–W5 | Complete, marked so by the maintainer on 2026-12-14 ([baseline](p7-uvm-baseline.md)). All five `spi_avip` tests run from saved SIR with the same output as from source |
| UVM timing against another simulator | Pending. The initial candidate, Normal Computing's CIRCT fork, returned HTTP 404 (`c52e6bc4`); PERFORMANCE 2 then evaluates an open-source replacement, and records the comparison as pending if none runs equivalently |
| Parallel execution | M0–M4 implemented (`--sim-threads=N`); [the M5 scaling report](p6-parallel-execution-plan.md#implementation) is pending |
| RTL final tuning | Not started; by the current order it starts after P15 M4 |
| P15 (feeds the tuning) | M0 published; M1 and M2 in progress; M3 started (F4); M4 not started |
| P12 (asked to precede the tuning) | M1–M3 implemented; the rules of M4 and M5 approved on 2026-12-14, their code not written |

The latest measurements on the maintainer's measurement host (Apple M5 Max; [P15 M1 series](../BENCHMARKS.md#p15-coremark-2026-12-13), `1dfb0c6b`, 2026-12-13; [daily series](../BENCHMARKS.md#p7-daily-2026-12-12) and [SPI series](../BENCHMARKS.md#p7-spi-avip), 2026-12-12):

| Measure | Now | P3 floor or tracked target |
| --- | --- | --- |
| Ibex/CoreMark, four-state native, against Icarus 14.0 devel | 5.07× | 3.0× (P3 exit) |
| Ibex/CoreMark, two-state native, against single-threaded Verilator 5.054 | 1.0655% | 1% (P3 exit); 1.40% moved to P15 |
| CVA6 synthesis view, two-state native, against Verilator 5.054 | 0.3790% | 0.30% (tracked) |
| The fixed 25, four-state, native against the VM (geometric mean) | 1.24× | — |
| `spi_avip`, five tests, median per test | 0.863–0.933 s from source, 0.435–0.481 s from saved SIR | — |

## The proposal

### 1. P7 closes on its own gates, without waiting for P15 M2–M4 or P12 M4–M5

P7's "final tuning" becomes the work that makes the gates of section 2 hold on the exit commit. P15 and P12 continue as their own phases, with their own exits:

- P15 keeps M2–M4, the rungs R1–R4 and the Ibex 1.40% target. The line "Before P7's final tuning: M4" of its order table is replaced by "After P7, in P15's own order".
- P12 keeps M4 and M5. Its item "M3 to M5 … finished before P7's final tuning" is replaced by "M4 and M5 after P7". Their cost is measured by the sections "P12 M4 expression cost" and "P12 M5 FSM cost" of PERFORMANCE, as they are written now. Code coverage is released after P7, as decided on 2026-12-14.
- What P12 asked P7 for, the cost of coverage on the UVM environments, is measured in P7 for the kinds that exist at its exit (gate G6).

### 2. The gates

Every gate is measured on the exit commit on the maintainer's measurement host, under PERFORMANCE 5.3 (quiet host, at least five runs per condition, medians, the order of conditions alternated). "The reference series" is the P15 M1 series of 2026-12-13 (`1dfb0c6b`) for Ibex and CVA6, the daily series of 2026-12-12 for the fixed 25, and the W5 series of 2026-12-12 for `spi_avip`.

| Gate | Condition |
| --- | --- |
| G1. Results | Ibex and CVA6 match the five CRCs and the final cycle in every engine and state mode measured; the fixed 25 match their expected output; the five `spi_avip` tests give the same output from source and from saved SIR, with the transfers and scoreboard results of the reference series |
| G2. Ibex four-state | Native at least 3.0× Icarus 14.0 devel (the P3 floor), and its full-run median at most 1.05× that of the reference series |
| G3. Ibex two-state | Native at least 1.0% of single-threaded Verilator 5.054 (the P3 floor), and its full-run median at most 1.05× that of the reference series. The 1.40% target and R1–R4 are reported, not gated |
| G4. CVA6 two-state | Native at least 0.30% of single-threaded Verilator 5.054 (the tracked target) |
| G5. The fixed 25 | The geometric mean of native speed against the VM at least 0.95× that of the reference series; every workload slower than in the reference series by more than 10% is triaged, as PERFORMANCE 2 asks |
| G6. UVM | The median of each `spi_avip` test, from source and from saved SIR, at most 1.05× that of the reference series. The time with functional coverage and with line, branch and toggle coverage, each on and off, is recorded (P12's request) |
| G7. UVM reference | Verilator 5.054 and Xezim 0.11.7 dev, the builds the project already runs for RTL, are tried on `spi_avip` with the same unmodified AVIP and uvm-core revisions. One that passes the checks of PERFORMANCE 2 is timed beside kirimasim; otherwise the comparison is recorded as pending, with what each candidate did. Whether either runs this UVM testbench is not confirmed. The long-term candidate, 100× the reference, is not a gate |
| G8. Parallel scaling | The M5 report of the parallel plan: times for 1 to 8 threads on the M0 workload (two-state CVA6), and the throughput of one-thread runs side by side, with results identical for every thread count. No speedup is required |
| G9. Name table (P8 preparation 7a) | A test, registered with CTest, that every declared net and variable of the fixed 25 and Ibex is found by name with `--tier=native` and islands on, as with the VM; an optimization that removes storage records it in the name table. No such check was found in the repository at the base, so P7 writes it |
| G10. CI | `ci.yml` passes on Linux and macOS at the exit commit, and `tools/local_ci.py` passes there; nightly failures, if any, are recorded with their cause |
| G11. Record | An exit record, `docs/notes/p7-exit.md` and `.ja.md`, with the series and the decisions; the README, STATUS_HISTORY and CHANGELOG updated; the maintainer's judgment; release 0.7.0 |
| G12. Bug issues | No issue labelled `bug` is open in this repository, as section 4 defines (added 2026-12-15 at the maintainer's request) |

If a gate fails on the exit series, the tuning goes on until it holds, or the maintainer decides otherwise in the exit record.

### 3. What moves out of P7

| Item | Where it goes | Why |
| --- | --- | --- |
| Ibex 1.40% in two-state, R1–R4 | P15 and later | Decided on 2026-12-13 |
| The long-term candidates of PERFORMANCE 2: 10× Icarus in four-state, 0.5×–1× Verilator in two-state, 100× the UVM reference | Stay long-term candidates | No phase reaches them yet; the roadmap already calls them long-term |
| P15 M2–M4 | P15 | Section 1 |
| P12 M4, M5 | P12, after P7 | Section 1 |
| 7b, the saved design database measured on the UVM environments | P8 M1b | The database does not exist yet; M1b makes it |
| The cost of pause checks (P9), checkpoint measurements on UVM (P11), the parallel barrier for pauses and snapshots | P9 and P11 | Their plans are not approved and nothing of them is implemented, so there is nothing to measure |
| The cost of a connected viewer (P13) | P13 M4 | No bridge exists yet; with none connected, ordinary runs execute no viewer code |
| The 145 human checks | Stay as TEST_SUITE says: P6 or later, deadline open | Not a P7 condition today |
| UVM breadth (kirimasim-uvm-tests; `apb_avip` and `i3c_avip`, which need a UVM 1.2 library) | Not P7 | P7 is about speed; breadth is followed as issues |

### 4. Bug issues (G12)

At the base, 94 issues labelled `bug` are open. By their titles (a rough reading, not confirmed issue by issue):

| Group | Issues | How each is closed |
| --- | ---: | --- |
| Fixed on `main`, waiting for CI | 8 (#201, #202, #208, #209, #211, #212, #224, #234) | Closed with their drafted comments when the CI run of their commits passes |
| In kirimasim | 49, among them the triage issues #124 and #126, the tier 1 speed issue #28 and #97 | Fixed by mechanism, as CLAUDE.md asks: where three or more share a mechanism, its matrix first (for example SDF `INTERCONNECT` #219–#221 and #223; randomization #182–#184, #210 and #213–#216; coverage #192, #193, #196 and #204; assertions #190, #191 and #194; sensitivity #140, #141, #165 and #166) |
| Marked `(slang)` | 37: about 12 a missing diagnostic or warning, about 25 legal input rejected or a value computed wrongly | A patch through the fork `kurochan001/slang`, under the [slang patch policy](slang-patches.md), which already holds one patch (#185): a missing diagnostic is added to slang as an error by default, and legal input is accepted only where the standard makes it legal. Each patch has its ground (the clause), a kirimasim test that fails without it and an upstream issue; the maintainer reads every patch and gives the go for each upstream issue, and is asked before patches enter the pin and before the pin update, which can carry many patches at once. One that the reading of the standard shows is not a slang bug is closed as not a bug |

What counts and how an issue may close:

- **Counted:** every open issue labelled `bug` when the exit series starts (the freeze). One opened after the freeze blocks the exit only if it breaks a gate workload or is a regression from 0.6.1; the others go to the next phase, listed in the exit record.
- **Fixed:** closed as CLAUDE.md says: the symptoms the issue lists equal the check points of its tests, and the closing comment gives what the matrix showed for the neighbouring shapes.
- **Not a bug:** closed with the clause of the standard and the reason. Where the reading is a decision (for example #235 against O14, or #238, which needs a new UNSPECIFIED_BEHAVIOR choice), the maintainer decides first.
- **Not a defect but a missing feature:** relabelled `enhancement` only with the maintainer's agreement for that issue, and listed in the exit record.
- **Duplicates** are closed with a pointer to the issue they repeat.

### 5. Time

Not confirmed: an estimate from the pace of 2026-12-06 to 12-14, when W1–W5 took about a week, and of 2026-12-14 and 15, when about five bug issues a day were fixed with their matrices. With section 1 as proposed, G1–G11 need G9's check, G7's candidate runs, G8's report, one measurement series and the exit record: about one to two weeks. G12 adds the 49 kirimasim issues, about three to four weeks of work, and the about 37 slang issues, about two to four weeks, which can run beside them but wait on the maintainer's reading of patches and on the upstream issues. **With G12, about five to eight weeks**, if no gate fails on the exit series and the decisions come without waiting. Keeping the current order (P7 after P15 M4 and P12 M5) adds P15 M2–M4 and P12 M4–M5 to that.

## Questions for the maintainer

1. **Order.** (a) P7 closes on its own gates; P15 M2–M4 and P12 M4–M5 continue after it (section 1). (b) Keep the current order: P7's tuning after P15 M4 and P12 M5. **Recommended: (a)**, because P15 and P12 each have their own exit, and P7's RTL targets beyond the P3 floors were already moved to P15.
2. **Gates.** (a) G1–G11 as written: floors and no regression. (b) Progress gates as well, such as Ibex two-state at 1.40%. **Recommended: (a)**, as 1.40% was moved to P15 on 2026-12-13.
3. **UVM reference.** (a) Try Verilator 5.054 and Xezim 0.11.7 dev, which the project already runs, and record pending if neither qualifies. (b) Also look for other candidates, which would need approval to install a new tool. **Recommended: (a).**
4. **What moves out** (section 3). **Recommended: as listed.**
5. **Release.** (a) 0.7.0 at P7's exit, as 0.5.0 and 0.6.0 were. (b) No release. **Recommended: (a).**
6. **The `(slang)` issues.** (a) All 37 through the fork, missing diagnostics included (section 4). (b) Only those that need a change in slang through the fork; missing diagnostics as kirimasim's own checks in `front`. (c) Report them upstream, move them to a label `upstream` that G12 does not count, and list them in the exit record. **Recommended: (a)**, asked by the maintainer on 2026-12-15: one place for every slang defect, and each fix leaves the fork when upstream takes it, where a check in `front` would stay in kirimasim. It costs the maintainer the reading of the patches and the go for each upstream issue. If upstream declines patches or does not answer within 90 days, at most 5 may stay, by the maintainer's decision; a sixth reopens the policy first.
7. **The freeze.** (a) Count the bug issues open when the exit series starts; later ones block only for gate workloads or regressions from 0.6.1 (section 4). (b) No open bug issue at the moment of judgment, whenever it was opened. **Recommended: (a)**, as reports keep arriving from the test repository, and (b) may never reach zero.

## Approvals this proposal needs

1. This proposal (questions 1–7).
2. After approval, in one commit with `Approved-by`: PERFORMANCE 2 states the P7 gates (G2–G6) in place of "formal P7 pass ratios are decided after P5 and P6 measurements", and section 6 drops that item; the order table of the P15 plan and item 3 of the P12 plan's order change as section 1 says; the roadmap and [P8 preparation](p8-preparation.md) (7a, 7b) point here.
