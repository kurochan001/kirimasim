# P4 proposal: four censuses of regions

[日本語](p4-region-censuses-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `33930e7d`. Status: **approved on 2026-11-29**, with way A for the diagnostic build (a patch on a pinned base) and the thresholds of "Reading the results" as proposed. Nothing is implemented yet. This note implements nothing and changes nothing under `docs/spec/`, in `CLAUDE.md` or in the code. It answers the first request of the [review of the way forward from P4](p4-onward-review-2026-11-29.md#rules), whose censuses were approved on 2026-11-29 as diagnostic runs.

## What the censuses decide

Each census gives the evidence for one of the three rules that the review left to be decided (C1, C2, C3). None of them changes a rule: a rule changes only through its own proposal.

| Census | Rule it informs | Question |
| --- | --- | --- |
| 1. Closed slots | C1, a region that ends at the NBA boundary | In how many clock-edge time slots could one generated call carry a region through commit and settle, because nothing else can interleave? |
| 2. Dirty density | C2, the members visited inside an active range | When a region is active, what share of its members is dirty? |
| 3. Pure members | C2 | For what share of evaluations would an extra evaluation be invisible in values? |
| 4. Pure copies | C3, every slot keeps its storage | What share of evaluations and writes belongs to members that only copy one signal? |

## What exists at the base

Read in `src/kernel/sim.cpp` and `src/driver/` at the base; names are functions and members there.

- `Scheduler::runRegion` takes the events of one region's queue (`regions_`) in order and calls `execute`. An entry of kind `Island` names a batch. A run of consecutive NBAs of one issuer is one entry whose `following` counts the further updates.
- `Scheduler::wakeIslandMember` puts a member on the dirty heap of the batch at the back of the Active queue, or starts a new batch when the island or the phase differs.
- `Scheduler::evaluateIsland` pops the dirty members of a batch in level order, counts `island.member_evals` and calls `executeMember`.
- `Scheduler::deliverSubscriptions` and `notify` find the waits that a change of a slot wakes.
- `--report-islands` writes, per process, its island or its reason codes. `--report-tier` writes, per process, the generated calls and the VM entries. `--report-fusion` writes, per fused region, its physical counts.

What none of these gives: how many members one batch evaluated; what else was queued when a batch ended; whom the NBAs of an island woke; which members only copy.

## Definitions

- **Region candidate.** For one time slot, a clocked island (members of kind `ff` or `ff-plain`) together with the islands, and the ordinary CombAt processes that already run generated bodies, that the application of its NBAs wakes in that slot. The set is found at run time from the wakes that happen; nothing is assumed from the static graph.
- **Outside event.** An event that `execute` runs in the Active, Inactive or NBA region of that slot, after the candidate's first batch has started, and that belongs neither to a member of the candidate nor to an NBA that a member issued.
- **Closed slot.** A time slot in which, from the start of the candidate's first batch to the end of the slot's last Active region, no outside event runs and no wait of a process outside the candidate is woken by a write of the candidate.
- **Activation.** One batch of an island that `evaluateIsland` runs.
- **Pure member.** A member with no side effect (it meets the island candidates' rules of CODEGEN_SPEC), whose sensitivity covers every range it reads, with the form of its first evaluation recorded (evaluated at time zero or only after a first trigger).
- **Pure copy.** A member of kind `cont` whose body loads one whole slot and stores it to one whole slot of the same type, with no conversion, selection or strength.

## Census 1: closed slots

**Counters**, kept per clocked island and reported per island and in total:

| Counter | Counted where | Meaning |
| --- | --- | --- |
| `slots` | `evaluateIsland`, first batch of a clocked island in a time slot | Time slots in which the island ran |
| `queue_clear_at_batch_end` | End of that batch | Slots in which the Active and Inactive queues held no entry of another process when the batch ended |
| `nba_only_own` | Same point | Slots in which every entry of the NBA queue was issued by a member of the island |
| `no_outside_wake` | `deliverSubscriptions`, for writes made by the island's NBAs and by the candidate's members | Slots in which no wait of a process outside the candidate was woken |
| `closed` | End of the slot | Slots that meet the definition above |
| `member_evals_closed`, `member_evals_all` | `evaluateIsland` | Member evaluations of the candidate in closed slots, and in all slots |
| `kernel_entries` | `runRegion`, per executed event of the candidate | Events the kernel ran for the candidate; one generated call per closed slot would replace them |
| `first_outside` (a small table) | First outside event or outside wake of a slot that is not closed | The count per kind: an ordinary process by SIR process number, a monitor, a VPI callback, an NBA of an outside issuer, a waveform or foreign observer |

**Report rows:** one object per clocked island with the counters above, the member count of the island, and the ten most frequent rows of `first_outside` with the process names.

**Why the reasons are kept.** A slot that is not closed because of one testbench process that reads at the clock edge points to a different change (admitting that process, or ordering it before the commit) than a slot that is not closed because of a monitor.

## Census 2: dirty density

**Counters**, per island: a histogram with eleven bins of the share of members evaluated in one activation (0 to 10%, ..., 90 to 100%, and exactly 100%), counted at the end of `evaluateIsland`; beside it the number of activations and the sum of members evaluated, so that the mean can be checked against `island.member_evals`.

For the two large islands the same histogram is also taken per level range of 16 consecutive ranks, because F7 would test activity per range and not per island.

**Report rows:** one object per island with its member count, activations, evaluated members and the histogram; for islands 0 and 4 of the Ibex SIR, the histograms per range.

## Census 3: pure members

This census is static, joined with counts that exist.

- **Static part**, from the analysis tables: for every island member and every ordinary CombAt process, three facts: no side effect; sensitivity equal to the ranges read (for an explicit sensitivity list, whether every read is in the list); the form of the first evaluation. A process that reads through a called function is pure only when the reads of the function are in its sensitivity.
- **Counts**, from `--report-tier` of the same run: generated calls and VM entries per process.

**Report rows:** per process, the three facts and its evaluations; in total, the share of evaluations by processes that meet all three, split into island members and ordinary CombAt processes.

## Census 4: pure copies

- **Static part:** every member that meets the definition of a pure copy, with its source and destination slots, whether it is a port connection (the SIR process came from a port) or an ordinary continuous assignment, and the flags of the destination that bar sharing storage: an observation or preservation reason (`--public`, `--preserve`, waveform, foreign, force), a second writer, or a different net kind.
- **Counts:** evaluations per process from `--report-tier`; in the diagnostic build, also the changes per process, since one evaluation of a copy is one write.

**Report rows:** per copy, its kind, flags, evaluations and changes; in total, the share of member evaluations and of `slot.writes` by pure copies, and the same share for the copies whose destination has no barring flag.

## The diagnostic build

The review's approval says the censuses "ship nothing". The rules of the island 4 experiment apply: no runtime option, no environment variable and no hidden selector on `main`. Two ways meet them; the choice is a person's. Way A was chosen on 2026-11-29.

| | A. A patch on a pinned base (recommended) | B. A compile-time option on `main` |
| --- | --- | --- |
| Where the code is | `tools/census/region-census.patch`, applied to the base commit named in the measurement record | In `src/`, compiled only with a new CMake option that is off by default, as `KIRIMASIM_DEEP_CHECKS` is |
| How the report is asked for | An option that exists only in the patched build | The same question arises on `main`: an option in CLI.md, which needs approval, or none |
| What `main` ships | Nothing | Dead code in every build without the option, and a new option to keep building |
| Cost | The patch applies to one base only; a later census needs it refreshed | The code stays current, at the price of the row above |

With A, the measurement record names the base commit, the SHA-256 of the patch and of the built executable. With either, the counters belong to the Context's scheduler (no global state), and the census build is never the build that is timed.

**The census must not change the run.** For every input, the standard output, the exit code and every counter of `--stats=json` of the census build equal those of the unpatched build of the same base, and for the CoreMark inputs the five CRCs and the final cycle count match. A census whose run differs is discarded.

## Inputs and conditions

- **Inputs:** Ibex with the saved SIR and firmware of the P4 gate; the CVA6 synthesis view with its saved SIR; the fixed 25 of the daily manifest. The [P4 profile](p4-performance-profile.md) names the inputs and their hashes.
- **Modes:** `--tier=native --state=2` as the main run. One run with the VM and one with `--state=4` on Ibex confirm that the counters of censuses 1 and 2, which count scheduling and not execution, are the same; a difference is reported and explained before the numbers are used.
- **Recorded with every run:** the base commit, the patch's and the executable's SHA-256, the compiler and flags, the options, the input hashes, the equality checks above, and the date. No timing is taken, so the quiet-host rule does not apply.
- **Where:** `docs/measurements/<date>/region-census-<input>.json`, with a note in `docs/notes/` that gives the tables and the reading.

## Report format

One JSON file per run, schema `kirimasim.census/1`. It is the format of a diagnostic build and not a specification: it is described in the note that records the measurement.

```json
{
  "schema": "kirimasim.census/1",
  "base": "<commit>", "patch_sha256": "<hex>", "input": "ibex", "state": 2, "tier": "native",
  "closed_slots": [
    {"island": 0, "members": 78, "slots": 0, "queue_clear_at_batch_end": 0,
     "nba_only_own": 0, "no_outside_wake": 0, "closed": 0,
     "member_evals_closed": 0, "member_evals_all": 0, "kernel_entries": 0,
     "first_outside": [{"kind": "process", "process_id": 0, "name": "", "count": 0}]}
  ],
  "density": [
    {"island": 4, "members": 417, "activations": 0, "evaluated": 0,
     "histogram": [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0], "ranges": []}
  ],
  "pure_members": {"island_evals": 0, "island_evals_pure": 0,
                   "combat_evals": 0, "combat_evals_pure": 0, "processes": []},
  "pure_copies": {"member_evals": 0, "copy_evals": 0, "copy_evals_shareable": 0,
                  "writes": 0, "copy_writes": 0, "copies": []}
}
```

The zeros stand for measured values; the member counts shown are those of the Ibex SIR in the [Ibex island plan](p4-ibex-island-plan.md).

## Reading the results

The thresholds below were approved as proposed on 2026-11-29. They are the performance budget's kind of decision, so a person sets them (AI_POLICY, "What humans hold"). Each compares what a rule's change could save with the budget of the review's ladder; the kernel-side numbers are the estimates of the [review's table](p4-onward-review-2026-11-29.md#speed).

| Rule | Write its proposal when | Close the question when | Otherwise |
| --- | --- | --- | --- |
| C1 | On Ibex, at least 75% of the candidate's member evaluations are in closed slots | Fewer than 25% are, and no single reason explains half of the slots that are not closed | Take the most frequent rows of `first_outside`: if admitting or ordering one or two processes would close the slots, propose that first and repeat the census |
| C2 | Not from this census alone: it is reopened when R3 has been measured. The census then needs at least 50% of evaluations in activations whose density is 80% or more, and at least 80% of evaluations by pure members | Fewer than 10% of evaluations are in activations whose density is 80% or more, on Ibex and on CVA6 | Keep F7 as approved, with a test per member |
| C3 | Pure copies whose destination has no barring flag account for at least 10% of member evaluations or of `slot.writes`, on Ibex or on CVA6 | They account for less than 3% on both | Record the number with the series and look again at R3 |

Why these numbers:

- **C1.** One generated call per closed slot replaces the dispatch and wait re-arm, the wake and enqueue and the NBA issue of the candidate: 156,635 estimated instructions per cycle for the three large scopes. At a closed share of 25% the most it could save is about 39,000, less than a tenth of today's count, which does not justify an amendment of SCHEDULER_SPEC. At 75% it is the largest single term on the way to R2.
- **C2.** Evaluating a clean member costs its body and saves the test and dispatch for that member. With a body of about 106 instructions per evaluation (island 4: 18,172 over 172 evaluations per cycle) and a test whose cost after fusion is not measured yet, the extra work pays only where nearly every member is dirty. The balance moves when R3 makes the bodies smaller, which is why the decision waits for R3.
- **C3.** A member evaluation of island 4 costs about 976 estimated instructions with its kernel-side work (167,920 over 172). Ten per cent of the evaluations of the two large islands is therefore of the order of 25,000 instructions per cycle; three per cent is below what one series can resolve.

## Work

1. The patch (or, with B, the option and the code), with a unit test per counter on small designs: a clock with and without a testbench process that reads at the edge, an NBA from outside, a monitor, a sparse and a dense island, a copy with and without an observer.
2. The equality checks against the unpatched build on the fixed 25.
3. The runs, the measurement files and the note with the tables and the reading against the thresholds.

## Approvals this proposal needs

Decided on 2026-11-29: way A, and the thresholds as proposed. Item 3 does not apply.

1. This proposal, with way A or way B for the diagnostic build.
2. The thresholds of "Reading the results", as proposed or changed.
3. With B only: the CMake option, and how the report is asked for.
