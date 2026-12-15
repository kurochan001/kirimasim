# slang patches

[日本語](slang-patches.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

The patches applied to the pinned slang while they wait for upstream, under the rules approved on 2026-12-02 ([proposal](slang-fork-proposal.md); CLAUDE.md, "Patches to slang"). Each pin update brings this ledger up to date.

**Current pin (2026-12-15).** Upstream base `ee345d4253afc7ffa4e3be0b84169d5af0c17780` (master of 2026-12-14) plus one fix, whose report the maintainer holds (CLAUDE.md, "Patches to slang", amended 2026-12-15). Tag [`kirimasim-ee345d42-1`](https://github.com/kurochan001/slang/releases/tag/kirimasim-ee345d42-1). The [update record](slang-ee345d42-update.md) lists what changed.

Upstream commit `54666003` of 2026-12-03, in this pin, diagnoses writes through tasks called by other processes to variables assigned by `always_comb`, `always_latch` and `always_ff` (SCHEDULER_SPEC.md 6.4). In `--compat=all`, parsing succeeds and both execution and SIR emission diagnose conflicting drivers. [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## Patches in the pin

| # | Fork commit | Ground (clause or crash) | kirimasim issue and test | Upstream issue and pull request | Entered | State | Deadline (90 days) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019) | §21.3.4.3. Excess arguments of `$fscanf` and `$sscanf` are ignored, so they are not diagnosed. | [#244](https://github.com/kurochan001/kirimasim/issues/244) · [`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) | Held (2026-12-15) | 2026-12-15 | Report held | 90 days after the report |

## Patches kept after a decline or past their deadline

At most 5, each by the maintainer's decision, with both readings of the standard when they differ. Now 0 of 5.

| # | Fork commit | Why it stays | Decided |
| --- | --- | --- | --- |
| — | None | | |

## Patches dropped

| # | Upstream outcome | Pin update that dropped it |
| --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103) (#185; §§6.22.1, 8.25.1): upstream fixed [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) its own way in [`3b19131c`](https://github.com/MikePopoloski/slang/commit/3b19131c7) and closed it on 2026-12-05; the [`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) matrix passes on upstream | [`ee345d42`](slang-ee345d42-update.md), 2026-12-15 |
