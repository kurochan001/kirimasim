# slang patches

[日本語](slang-patches.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

The patches applied to the pinned slang while they wait for upstream, under the rules approved on 2026-12-02 ([proposal](slang-fork-proposal.md); CLAUDE.md, "Patches to slang"). Each pin update brings this ledger up to date.

**Current pin (2026-12-04).** Upstream base `8970e0b1e3a9a142817e62079ea3c3b22ac3def0` plus one fix. Tag [`kirimasim-8970e0b1-1`](https://github.com/kurochan001/slang/releases/tag/kirimasim-8970e0b1-1).

Upstream commit `54666003` of 2026-12-03 diagnoses writes through tasks called by other processes to variables assigned by `always_comb`, `always_latch` and `always_ff`. The current pin accepts these designs. The upstream Nightly profile expects `-Wmultiple-always-assigns`. In `--compat=all`, parsing succeeds and both execution and SIR emission diagnose conflicting drivers. [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## Patches in the pin

| # | Fork commit | Ground (clause or crash) | kirimasim issue and test | Upstream issue and pull request | Entered | State | Deadline (90 days) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103) | §§6.22.1, 8.25.1. Matching type arguments share a specialization and its nested enum. | [#185](https://github.com/kurochan001/kirimasim/issues/185) · [`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) | [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) | 2026-12-04 | Awaiting upstream | 2027-03-04 |

## Patches kept after a decline or past their deadline

At most 5, each by the maintainer's decision, with both readings of the standard when they differ. Now 0 of 5.

| # | Fork commit | Why it stays | Decided |
| --- | --- | --- | --- |
| — | None | | |

## Patches dropped

| # | Upstream outcome | Pin update that dropped it |
| --- | --- | --- |
| — | None | |
