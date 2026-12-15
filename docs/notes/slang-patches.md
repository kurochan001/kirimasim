# slang patches

[日本語](slang-patches.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

The patches applied to the pinned slang while they wait for upstream, under the rules approved on 2026-12-02 ([proposal](slang-fork-proposal.md); CLAUDE.md, "Patches to slang"). Each pin update brings this ledger up to date.

**Current pin (2026-12-16).** Upstream base `ee345d4253afc7ffa4e3be0b84169d5af0c17780` (master of 2026-12-14) plus eleven fixes, whose reports the maintainer holds (CLAUDE.md, "Patches to slang", amended 2026-12-15). Tag [`kirimasim-ee345d42-2`](https://github.com/kurochan001/slang/releases/tag/kirimasim-ee345d42-2). The [update record](slang-ee345d42-update.md) lists what changed.

Upstream commit `54666003` of 2026-12-03, in this pin, diagnoses writes through tasks called by other processes to variables assigned by `always_comb`, `always_latch` and `always_ff` (SCHEDULER_SPEC.md 6.4). In `--compat=all`, parsing succeeds and both execution and SIR emission diagnose conflicting drivers. [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## Patches in the pin

| # | Fork commit | Ground (clause or crash) | kirimasim issue and test | Upstream issue and pull request | Entered | State | Deadline (90 days) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019) | §21.3.4.3. Excess arguments of `$fscanf` and `$sscanf` are ignored, so they are not diagnosed. | [#244](https://github.com/kurochan001/kirimasim/issues/244) · [`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) | Held (2026-12-15) | 2026-12-15 | Report held | 90 days after the report |
| 2 | [`a8e5b1ff`](https://github.com/kurochan001/slang/commit/a8e5b1ffc71200917025791e9a4d8c2ef027d166) | §12.7.3. A `foreach` that names no loop variable runs no iteration in constant evaluation, as it does at run time. | [#126](https://github.com/kurochan001/kirimasim/issues/126) · [`foreach_no_loop_variable`](../../tools/gen_foreach_no_loop_variable_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 3 | [`1adfea82`](https://github.com/kurochan001/slang/commit/1adfea82d9d3a482d6e3b660bdbd122e5bdb1a6b) | §7.12. An index argument may follow an omitted iterator argument of an array method. | [#175](https://github.com/kurochan001/kirimasim/issues/175) · [`array_method_index_argument`](../../tools/gen_array_method_index_argument_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 4 | [`e38052fc`](https://github.com/kurochan001/slang/commit/e38052fcd702b37f44d450c09c0a0d34fd14c4ff) | §7.9.8. The argument of `first`, `last`, `next` and `prev` may be an integral variable of another size than the index type. | [#245](https://github.com/kurochan001/kirimasim/issues/245) · [`assoc_traversal_argument_width`](../../tools/gen_assoc_traversal_argument_width_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 5 | [`2f762886`](https://github.com/kurochan001/slang/commit/2f7628863a5c82aa30461d241732cc4dec03eec0) | §20.7. An array query with a constant dimension out of range gives `'x`, not an error. | [#75](https://github.com/kurochan001/kirimasim/issues/75) · [`array_query_dimension_range`](../../tools/gen_array_query_dimension_range_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 6 | [`a1b88593`](https://github.com/kurochan001/slang/commit/a1b8859357b524b2fc02e96a3d1d01b87acc4482) | §33.4.1 (A.1.5). A `use` clause may give named parameter assignments without `#( )`. | [#174](https://github.com/kurochan001/kirimasim/issues/174) · [`config_use_named_parameters`](../../tools/gen_config_use_named_parameters_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 7 | [`d71ab250`](https://github.com/kurochan001/slang/commit/d71ab250a89d9ff0d0442eea4e96862292af60b8) | §33.4.3. `use #()` resets every parameter, also one that a `defparam` sets. | [#188](https://github.com/kurochan001/kirimasim/issues/188) · [`config_reset_defparam`](../../tools/gen_config_reset_defparam_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 8 | [`890b675d`](https://github.com/kurochan001/slang/commit/890b675d8ee19109525fdb52bca456d7cfb6e737) | §25.7. A call through a modport takes the default arguments of the modport's prototype. | [#120](https://github.com/kurochan001/kirimasim/issues/120) · [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 9 | [`a32e6995`](https://github.com/kurochan001/slang/commit/a32e6995eabdfa507711c59e16471f1a4ba6ce65) | §10.11, A.8.5. The members of an alias are net lvalues, assignment patterns included, so none is dropped. | [#206](https://github.com/kurochan001/kirimasim/issues/206) · [`alias_pattern`](../../tools/gen_alias_pattern_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 10 | [`8826cdf3`](https://github.com/kurochan001/slang/commit/8826cdf315e311cbf203003746edf4cb5cca4fe4) | §§6.22.6, 28.8. A switch may connect nets of a nettype and of its alias, which match. | [#173](https://github.com/kurochan001/kirimasim/issues/173) · [`switch_nettype_alias`](../../tools/gen_switch_nettype_alias_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |
| 11 | [`f905ac4c`](https://github.com/kurochan001/slang/commit/f905ac4ccc9d8b910ebcecdd06c8f2c99d82bb01) | §19.4.1. A derived covergroup's cross replaces the base's cross of the same name. | [#95](https://github.com/kurochan001/kirimasim/issues/95) · [`covergroup_cross_override`](../../tools/gen_covergroup_cross_override_matrix.py) | Held (2026-12-16) | 2026-12-16 | Report held | 90 days after the report |

## Patches kept after a decline or past their deadline

At most 5, each by the maintainer's decision, with both readings of the standard when they differ. Now 0 of 5.

| # | Fork commit | Why it stays | Decided |
| --- | --- | --- | --- |
| — | None | | |

## Patches dropped

| # | Upstream outcome | Pin update that dropped it |
| --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103) (#185; §§6.22.1, 8.25.1): upstream fixed [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) its own way in [`3b19131c`](https://github.com/MikePopoloski/slang/commit/3b19131c7) and closed it on 2026-12-05; the [`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) matrix passes on upstream | [`ee345d42`](slang-ee345d42-update.md), 2026-12-15 |
